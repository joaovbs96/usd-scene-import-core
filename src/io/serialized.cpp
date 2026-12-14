// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The layout follows the public description of the format in the Mitsuba 3
// documentation and the loader in src/shapes/serialized.cpp of its sources.

#include "usd_scene_import/io/serialized.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

#include "usd_scene_import/io/gzip.h"

namespace usd_scene_import {

namespace {

constexpr uint16_t kFormatId = 0x041C;
constexpr uint32_t kHasNormals = 0x0001;
constexpr uint32_t kHasTexcoords = 0x0002;
constexpr uint32_t kHasColors = 0x0008;
constexpr uint32_t kFaceNormals = 0x0010;
constexpr uint32_t kDoublePrecision = 0x2000;

// Bounds-checked little-endian reads from a byte range.
class Reader {
 public:
  Reader(const unsigned char* data, size_t size) : data_(data), size_(size) {}
  size_t Remaining() const { return size_ - pos_; }
  bool Skip(size_t n) {
    if (n > Remaining()) return false;
    pos_ += n;
    return true;
  }
  template <class T>
  bool Read(T* v) {
    if (sizeof(T) > Remaining()) return false;
    T r = 0;
    for (size_t i = 0; i < sizeof(T); ++i) r |= static_cast<T>(static_cast<T>(data_[pos_ + i]) << (8 * i));
    pos_ += sizeof(T);
    *v = r;
    return true;
  }
  bool ReadFloat(bool dbl, float* f) {
    if (dbl) {
      uint64_t u;
      if (!Read(&u)) return false;
      double d;
      std::memcpy(&d, &u, 8);
      *f = static_cast<float>(d);
    } else {
      uint32_t u;
      if (!Read(&u)) return false;
      std::memcpy(f, &u, 4);
    }
    return true;
  }
  // Skips a null-terminated string; false when it does not end.
  bool SkipCString() {
    while (pos_ < size_) {
      if (data_[pos_++] == 0) return true;
    }
    return false;
  }

 private:
  const unsigned char* data_;
  size_t size_;
  size_t pos_ = 0;
};

uint64_t LoadLe(const unsigned char* p, int n) {
  uint64_t v = 0;
  for (int i = 0; i < n; ++i) v |= static_cast<uint64_t>(p[i]) << (8 * i);
  return v;
}

}  // namespace

bool ReadSerialized(std::string_view bytes, size_t shape_index, MeshData* mesh,
                    Problems* problems) {
  const unsigned char* b = reinterpret_cast<const unsigned char*>(bytes.data());
  if (bytes.size() < 4 || LoadLe(b, 2) != kFormatId) {
    AddError(problems, 0, "the serialized mesh file has no valid header");
    return false;
  }
  const uint64_t version = LoadLe(b + 2, 2);
  if (version != 3 && version != 4) {
    AddError(problems, 0, "the serialized mesh file has a version other than 3 or 4");
    return false;
  }
  if (!GzipAvailable()) {
    AddError(problems, 0, "this build has no zlib, so serialized meshes cannot be read");
    return false;
  }

  // The first mesh follows the header; the others start at their table entry,
  // behind a copy of the header.
  uint64_t start = 4;
  if (shape_index != 0) {
    const size_t entry = version == 4 ? 8 : 4;
    uint64_t count = 0;
    if (bytes.size() >= 8) count = LoadLe(b + bytes.size() - 4, 4);
    if (count == 0 || count > (bytes.size() - 4) / entry) {
      AddError(problems, 0, "the serialized mesh file has no valid offset table");
      return false;
    }
    if (shape_index >= count) {
      AddError(problems, 0, "shape_index is beyond the number of meshes in the serialized file");
      return false;
    }
    const size_t table = bytes.size() - 4 - entry * static_cast<size_t>(count);
    const uint64_t offset = LoadLe(b + table + entry * shape_index, static_cast<int>(entry));
    if (offset > bytes.size() || bytes.size() - offset < 4 + 2) {
      AddError(problems, 0, "a mesh offset of the serialized file is out of range");
      return false;
    }
    start = offset + 4;
  }

  std::string data, error;
  if (!Unzlib(bytes.substr(static_cast<size_t>(start)), kMaxSerializedBytes, &data, &error)) {
    AddError(problems, 0, "the serialized mesh cannot be decompressed: " + error);
    return false;
  }

  Reader r(reinterpret_cast<const unsigned char*>(data.data()), data.size());
  uint32_t flags = 0;
  uint64_t vertex_count = 0, triangle_count = 0;
  if (!r.Read(&flags) || (version == 4 && !r.SkipCString()) || !r.Read(&vertex_count) ||
      !r.Read(&triangle_count)) {
    AddError(problems, 0, "the serialized mesh is truncated");
    return false;
  }
  if (vertex_count > kMaxSerializedElements || triangle_count > kMaxSerializedElements) {
    AddError(problems, 0, "the serialized mesh has more vertices or triangles than the limit");
    return false;
  }
  const bool dbl = (flags & kDoublePrecision) != 0;
  const bool has_normals = (flags & kHasNormals) != 0;
  const bool has_uvs = (flags & kHasTexcoords) != 0;
  const bool has_colors = (flags & kHasColors) != 0;
  const size_t nv = static_cast<size_t>(vertex_count);
  const size_t nt = static_cast<size_t>(triangle_count);
  const size_t fsize = dbl ? 8 : 4;
  const size_t floats = 3 + (has_normals ? 3 : 0) + (has_uvs ? 2 : 0) + (has_colors ? 3 : 0);
  // Both counts are bounded, so this cannot overflow.
  if (nv * floats * fsize + nt * 12 > r.Remaining()) {
    AddError(problems, 0, "the serialized mesh is truncated");
    return false;
  }

  MeshData out;
  out.points.resize(nv);
  for (auto& p : out.points)
    for (int k = 0; k < 3; ++k) r.ReadFloat(dbl, &p[k]);
  std::vector<std::array<float, 3>> vertex_normals;
  if (has_normals) {
    vertex_normals.resize(nv);
    for (auto& n : vertex_normals)
      for (int k = 0; k < 3; ++k) r.ReadFloat(dbl, &n[k]);
  }
  std::vector<std::array<float, 2>> vertex_uvs;
  if (has_uvs) {
    vertex_uvs.resize(nv);
    for (auto& t : vertex_uvs)
      for (int k = 0; k < 2; ++k) r.ReadFloat(dbl, &t[k]);
  }
  std::vector<std::array<float, 3>> vertex_colors;
  if (has_colors) {
    vertex_colors.resize(nv);
    for (auto& c : vertex_colors)
      for (int k = 0; k < 3; ++k) r.ReadFloat(dbl, &c[k]);
  }
  for (const auto& p : out.points)
    for (float c : p)
      if (!std::isfinite(c)) {
        AddError(problems, 0, "the serialized mesh has a position that is not finite");
        return false;
      }

  out.face_vertex_counts.assign(nt, 3);
  out.face_vertex_indices.resize(nt * 3);
  for (size_t i = 0; i < nt * 3; ++i) {
    uint32_t index = 0;
    r.Read(&index);
    if (index >= nv) {
      AddError(problems, 0, "the serialized mesh has a triangle index out of range");
      return false;
    }
    out.face_vertex_indices[i] = static_cast<int>(index);
  }

  if ((flags & kFaceNormals) != 0) {
    // One flat normal per triangle; stored vertex normals are not used.
    out.normals.resize(nt);
    for (size_t f = 0; f < nt; ++f) {
      const auto& a = out.points[out.face_vertex_indices[3 * f]];
      const auto& c1 = out.points[out.face_vertex_indices[3 * f + 1]];
      const auto& c2 = out.points[out.face_vertex_indices[3 * f + 2]];
      const float e1[3] = {c1[0] - a[0], c1[1] - a[1], c1[2] - a[2]};
      const float e2[3] = {c2[0] - a[0], c2[1] - a[1], c2[2] - a[2]};
      float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                    e1[0] * e2[1] - e1[1] * e2[0]};
      const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
      if (len > 0) {
        for (float& v : n) v /= len;
      } else {
        n[0] = 0, n[1] = 0, n[2] = 1;
      }
      out.normals[f] = {n[0], n[1], n[2]};
    }
    out.normals_per_corner = false;
  } else if (has_normals) {
    out.normals.resize(nt * 3);
    for (size_t i = 0; i < nt * 3; ++i) out.normals[i] = vertex_normals[out.face_vertex_indices[i]];
    out.normals_per_corner = true;
  }
  if (has_uvs) {
    out.uvs.resize(nt * 3);
    for (size_t i = 0; i < nt * 3; ++i) out.uvs[i] = vertex_uvs[out.face_vertex_indices[i]];
  }
  if (has_colors) {
    out.corner_colors.resize(nt * 3);
    for (size_t i = 0; i < nt * 3; ++i)
      out.corner_colors[i] = vertex_colors[out.face_vertex_indices[i]];
  }
  out.ComputeExtent();
  *mesh = std::move(out);
  return true;
}

}  // namespace usd_scene_import
