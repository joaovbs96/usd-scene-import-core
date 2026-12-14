// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/mesh.h"

#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <locale>
#include <map>
#include <sstream>
#include <unordered_map>

#include "memory_stream.h"
#include "usd_scene_import/io/mesh_file.h"

// The OBJ parser (vendored, MIT). Its stream limit is the size limit of all
// mesh readers. Values are parsed as doubles, so that the callbacks can refuse
// those that do not fit a float before narrowing them.
#define TINYOBJLOADER_IMPLEMENTATION
#define TINYOBJLOADER_USE_DOUBLE
#define TINYOBJLOADER_STREAM_READER_MAX_BYTES ::usd_scene_import::kMaxMeshBytes
#include <tiny_obj_loader.h>

namespace usd_scene_import {

void MeshData::ComputeExtent() {
  if (points.empty()) {
    min = max = {0, 0, 0};
    return;
  }
  min = max = points[0];
  for (const auto& p : points) {
    for (int i = 0; i < 3; ++i) {
      if (p[i] < min[i]) min[i] = p[i];
      if (p[i] > max[i]) max[i] = p[i];
    }
  }
}

namespace {

struct PointHash {
  size_t operator()(const std::array<float, 3>& p) const {
    uint32_t b[3];
    std::memcpy(b, p.data(), sizeof(b));
    size_t h = b[0];
    h = h * 1000003u ^ b[1];
    h = h * 1000003u ^ b[2];
    return h;
  }
};

// Builds an indexed triangle mesh from a triangle soup.
void Weld(const std::vector<std::array<float, 3>>& soup, MeshData* mesh) {
  std::unordered_map<std::array<float, 3>, int, PointHash> index;
  index.reserve(soup.size());
  mesh->points.clear();
  mesh->face_vertex_indices.clear();
  mesh->face_vertex_indices.reserve(soup.size());
  for (const auto& p : soup) {
    // -0.0 and 0.0 must weld together.
    std::array<float, 3> key = p;
    for (float& c : key)
      if (c == 0.0f) c = 0.0f;
    auto [it, inserted] = index.emplace(key, static_cast<int>(mesh->points.size()));
    if (inserted) mesh->points.push_back(key);
    mesh->face_vertex_indices.push_back(it->second);
  }
  const size_t ntri = soup.size() / 3;
  mesh->face_vertex_counts.assign(ntri, 3);
  mesh->normals.clear();
  mesh->normals.reserve(ntri);
  for (size_t t = 0; t < ntri; ++t) {
    const auto& a = soup[3 * t];
    const auto& b = soup[3 * t + 1];
    const auto& c = soup[3 * t + 2];
    const double e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const double e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    double n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                   e1[0] * e2[1] - e1[1] * e2[0]};
    const double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (len > 0) {
      for (double& x : n) x /= len;
    }
    mesh->normals.push_back({static_cast<float>(n[0]), static_cast<float>(n[1]),
                             static_cast<float>(n[2])});
  }
  mesh->normals_per_corner = false;
  mesh->uvs.clear();
  mesh->ComputeExtent();
}

bool ReadBinaryStl(std::string_view bytes, MeshData* mesh, std::string* error) {
  uint32_t count = 0;
  std::memcpy(&count, bytes.data() + 80, 4);  // little-endian on all targets
  if (count == 0) {
    *error = "binary STL has no triangles";
    return false;
  }
  std::vector<std::array<float, 3>> soup;
  soup.reserve(static_cast<size_t>(count) * 3);
  const char* p = bytes.data() + 84;
  for (uint32_t t = 0; t < count; ++t, p += 50) {
    for (int v = 0; v < 3; ++v) {
      std::array<float, 3> q;
      std::memcpy(q.data(), p + 12 + 12 * v, 12);
      for (float c : q) {
        if (!std::isfinite(c)) {
          *error = "binary STL has a non-finite coordinate in triangle " +
                   std::to_string(t);
          return false;
        }
      }
      soup.push_back(q);
    }
  }
  Weld(soup, mesh);
  return true;
}

bool ReadAsciiStl(std::string_view text, MeshData* mesh, std::string* error) {
  std::istringstream in{std::string(text)};
  in.imbue(std::locale::classic());
  std::vector<std::array<float, 3>> soup;
  std::string word;
  while (in >> word) {
    if (word != "vertex") continue;
    std::array<float, 3> q;
    if (!(in >> q[0] >> q[1] >> q[2])) {
      *error = "ASCII STL: malformed vertex after " + std::to_string(soup.size()) +
               " vertices";
      return false;
    }
    soup.push_back(q);
  }
  if (soup.empty()) {
    *error = "ASCII STL has no vertices";
    return false;
  }
  if (soup.size() % 3 != 0) {
    *error = "ASCII STL vertex count " + std::to_string(soup.size()) +
             " is not a multiple of 3";
    return false;
  }
  Weld(soup, mesh);
  return true;
}

// Collects what tinyobjloader's callbacks report. Indices are resolved here
// (1-based, or negative counting back from the last element read so far).
struct ObjBuilder {
  struct Corner {
    int v, vt, vn;
  };
  std::vector<std::array<float, 3>> positions, normals;
  std::vector<std::array<float, 2>> texcoords;
  std::vector<std::vector<Corner>> faces;
  std::vector<std::string> face_materials;
  std::string current_material;
  std::string error;  // the first error; later faces are ignored

  // The values of one `v`, `vn` or `vt` statement as floats; false (and the
  // error set) for a value outside the float range, which includes inf
  // (tinyobjloader reads it as the largest double; it reads nan as 0).
  template <size_t N>
  bool Values(const double (&in)[N], const char* what, size_t index, std::array<float, N>* out) {
    if (!error.empty()) return false;
    for (size_t i = 0; i < N; ++i) {
      if (!(std::fabs(in[i]) <= static_cast<double>(std::numeric_limits<float>::max()))) {
        error = std::string("OBJ ") + what + " " + std::to_string(index + 1) +
                " has a value outside the float range";
        return false;
      }
      (*out)[i] = static_cast<float>(in[i]);
    }
    return true;
  }

  // Converts an index as written; -1 when absent (0 in tinyobjloader's raw
  // indices, which OBJ never uses as an index).
  static bool Resolve(int raw, size_t count, int* out) {
    if (raw == 0) {
      *out = -1;
      return true;
    }
    const long long r = raw > 0 ? static_cast<long long>(raw) - 1
                                : static_cast<long long>(count) + raw;
    if (r < 0 || r >= static_cast<long long>(count)) return false;
    *out = static_cast<int>(r);
    return true;
  }

  void AddFace(const tinyobj::index_t* indices, int count) {
    if (!error.empty()) return;
    // Messages name the face and the corner, never the text: a file read as
    // a mesh may be any local file a scene names, and its bytes are not quoted.
    auto fail = [&](const std::string& msg) {
      error = "OBJ face " + std::to_string(faces.size() + 1) + ": " + msg;
    };
    std::vector<Corner> face;
    face.reserve(static_cast<size_t>(count));
    for (int k = 0; k < count; ++k) {
      const std::string corner = "in face corner " + std::to_string(k + 1);
      Corner c;
      if (indices[k].vertex_index == 0 || !Resolve(indices[k].vertex_index, positions.size(), &c.v))
        return fail("bad vertex index " + corner);
      if (!Resolve(indices[k].texcoord_index, texcoords.size(), &c.vt))
        return fail("bad texture index " + corner);
      if (!Resolve(indices[k].normal_index, normals.size(), &c.vn))
        return fail("bad normal index " + corner);
      face.push_back(c);
    }
    if (face.size() < 3) return fail("face with fewer than 3 vertices");
    faces.push_back(std::move(face));
    face_materials.push_back(current_material);
  }
};

// Records the `mtllib` names instead of reading the files. Returning false
// makes tinyobjloader hand over every name of the statement.
class ObjLibraryNames : public tinyobj::MaterialReader {
 public:
  bool operator()(const std::string& name, std::vector<tinyobj::material_t>*,
                  std::map<std::string, int>*, std::string*, std::string*) override {
    names.push_back(name);
    return false;
  }
  std::vector<std::string> names;
};

}  // namespace

bool ReadStl(std::string_view bytes, MeshData* mesh, std::string* error) {
  if (bytes.size() >= 84) {
    uint32_t count = 0;
    std::memcpy(&count, bytes.data() + 80, 4);
    if (84 + 50ull * count == bytes.size()) return ReadBinaryStl(bytes, mesh, error);
  }
  size_t start = 0;
  while (start < bytes.size() && std::isspace(static_cast<unsigned char>(bytes[start])))
    ++start;
  if (bytes.substr(start, 5) == "solid") return ReadAsciiStl(bytes, mesh, error);
  *error = "not an STL file (neither a binary size match nor an ASCII 'solid' header)";
  return false;
}

bool ReadObj(std::string_view text, MeshData* mesh, std::string* error) {
  ObjBuilder b;
  tinyobj::callback_t cb;
  cb.vertex_cb = [](void* u, tinyobj::real_t x, tinyobj::real_t y, tinyobj::real_t z,
                    tinyobj::real_t) {
    auto* ob = static_cast<ObjBuilder*>(u);
    std::array<float, 3> p;
    if (ob->Values({x, y, z}, "vertex", ob->positions.size(), &p)) ob->positions.push_back(p);
  };
  cb.normal_cb = [](void* u, tinyobj::real_t x, tinyobj::real_t y, tinyobj::real_t z) {
    auto* ob = static_cast<ObjBuilder*>(u);
    std::array<float, 3> n;
    if (ob->Values({x, y, z}, "normal", ob->normals.size(), &n)) ob->normals.push_back(n);
  };
  cb.texcoord_cb = [](void* u, tinyobj::real_t x, tinyobj::real_t y, tinyobj::real_t) {
    auto* ob = static_cast<ObjBuilder*>(u);
    std::array<float, 2> t;
    if (ob->Values({x, y}, "texture coordinate", ob->texcoords.size(), &t))
      ob->texcoords.push_back(t);
  };
  cb.index_cb = [](void* u, tinyobj::index_t* indices, int count) {
    static_cast<ObjBuilder*>(u)->AddFace(indices, count);
  };
  cb.usemtl_cb = [](void* u, const char* name, int) {
    static_cast<ObjBuilder*>(u)->current_material = name;
  };
  // tinyobjloader hands each `mtllib` file name to the reader; reading MTL
  // files is the caller's job, so the names are only recorded.
  ObjLibraryNames libraries;
  MemoryStream in(text);
  std::string warn, err;
  const bool parsed = tinyobj::LoadObjWithCallback(in, cb, &b, &libraries, &warn, &err);
  // tinyobjloader's messages quote file content; a file read as a mesh may be
  // any local file a scene names, so only our own messages are reported.
  if (!b.error.empty()) {
    *error = b.error;
    return false;
  }
  if (!parsed) {
    // It stops at a malformed vertex or a file over the size limit.
    *error = "OBJ file is malformed or larger than the size limit";
    return false;
  }
  if (b.faces.empty()) {
    *error = "OBJ file has no faces";
    return false;
  }

  bool all_vn = true, all_vt = true;
  for (const auto& f : b.faces)
    for (const auto& c : f) {
      all_vn = all_vn && c.vn >= 0;
      all_vt = all_vt && c.vt >= 0;
    }

  mesh->points = std::move(b.positions);
  mesh->face_vertex_counts.clear();
  mesh->face_vertex_indices.clear();
  mesh->normals.clear();
  mesh->uvs.clear();
  for (const auto& f : b.faces) {
    mesh->face_vertex_counts.push_back(static_cast<int>(f.size()));
    for (const auto& c : f) {
      mesh->face_vertex_indices.push_back(c.v);
      if (all_vn) mesh->normals.push_back(b.normals[static_cast<size_t>(c.vn)]);
      if (all_vt) mesh->uvs.push_back(b.texcoords[static_cast<size_t>(c.vt)]);
    }
  }
  mesh->normals_per_corner = all_vn;
  mesh->material_libraries = std::move(libraries.names);
  mesh->face_materials = std::move(b.face_materials);
  mesh->ComputeExtent();
  return true;
}

}  // namespace usd_scene_import
