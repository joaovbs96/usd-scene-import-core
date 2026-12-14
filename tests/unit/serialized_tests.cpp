// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include <zlib.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "test_support.h"
#include "usd_scene_import/io/mesh_file.h"
#include "usd_scene_import/io/problems.h"
#include "usd_scene_import/io/serialized.h"

using namespace usd_scene_import;

namespace {

template <class T>
void Put(std::string* s, T v) {
  for (size_t i = 0; i < sizeof(T); ++i) s->push_back(static_cast<char>((v >> (8 * i)) & 0xff));
}

void PutFloat(std::string* s, float f, bool dbl) {
  if (dbl) {
    double d = f;
    uint64_t u;
    std::memcpy(&u, &d, 8);
    Put(s, u);
  } else {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    Put(s, u);
  }
}

std::string Deflate(const std::string& in) {
  uLongf n = compressBound(static_cast<uLong>(in.size()));
  std::string out(n, '\0');
  compress(reinterpret_cast<Bytef*>(&out[0]), &n, reinterpret_cast<const Bytef*>(in.data()),
           static_cast<uLong>(in.size()));
  out.resize(n);
  return out;
}

struct MeshSpec {
  uint32_t flags = 0;
  bool name = false;  // version 4
  std::vector<float> positions = {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0};
  std::vector<uint32_t> indices = {0, 1, 2, 2, 1, 3};
  std::vector<float> normals;
  std::vector<float> uvs;
  std::vector<float> colors;
};

// The decompressed payload of one mesh.
std::string Payload(const MeshSpec& m) {
  const bool dbl = (m.flags & 0x2000) != 0;
  std::string s;
  Put(&s, m.flags);
  if (m.name) s += std::string("quad") + '\0';
  Put(&s, static_cast<uint64_t>(m.positions.size() / 3));
  Put(&s, static_cast<uint64_t>(m.indices.size() / 3));
  for (float f : m.positions) PutFloat(&s, f, dbl);
  for (float f : m.normals) PutFloat(&s, f, dbl);
  for (float f : m.uvs) PutFloat(&s, f, dbl);
  for (float f : m.colors) PutFloat(&s, f, dbl);
  for (uint32_t i : m.indices) Put(&s, i);
  return s;
}

// A whole file: header, the meshes (each with its own header copy except the
// first, as Mitsuba writes them), the offset table and the count.
std::string File(const std::vector<MeshSpec>& meshes, int version) {
  std::string s;
  std::vector<uint64_t> offsets;
  for (size_t i = 0; i < meshes.size(); ++i) {
    offsets.push_back(s.size());
    Put(&s, uint16_t(0x041C));
    Put(&s, uint16_t(version));
    s += Deflate(Payload(meshes[i]));
  }
  for (uint64_t o : offsets) {
    if (version == 4) Put(&s, o);
    else Put(&s, static_cast<uint32_t>(o));
  }
  Put(&s, static_cast<uint32_t>(meshes.size()));
  return s;
}

bool HasProblem(const Problems& problems, const std::string& text) {
  for (const Problem& p : problems)
    if (p.severity == Severity::kError && p.message.find(text) != std::string::npos) return true;
  return false;
}

}  // namespace

TEST(Version3FileWithTwoMeshesSelectsByIndex) {
  MeshSpec a;
  MeshSpec b;
  b.positions = {5, 0, 0, 6, 0, 0, 5, 1, 0};
  b.indices = {0, 1, 2};
  const std::string file = File({a, b}, 3);
  MeshData m0, m1;
  Problems problems;
  CHECK(ReadSerialized(file, 0, &m0, &problems));
  CHECK(ReadSerialized(file, 1, &m1, &problems));
  CHECK_EQ(m0.points.size(), size_t(4));
  CHECK_EQ(m0.face_vertex_counts.size(), size_t(2));
  CHECK_EQ(m1.points.size(), size_t(3));
  CHECK_EQ(m1.points[1][0], 6.0f);
  CHECK_EQ(m1.face_vertex_indices.size(), size_t(3));
  CHECK(problems.empty());
}

TEST(Version4FileHasANameAnd64BitOffsets) {
  MeshSpec a;
  a.name = true;
  MeshSpec b = a;
  b.positions = {0, 0, 0, 2, 0, 0, 0, 2, 0};
  b.indices = {0, 1, 2};
  const std::string file = File({a, b}, 4);
  MeshData m;
  Problems problems;
  CHECK(ReadSerialized(file, 1, &m, &problems));
  CHECK_EQ(m.points.size(), size_t(3));
  CHECK_EQ(m.points[2][1], 2.0f);
  CHECK(ReadSerialized(file, 0, &m, &problems));
  CHECK_EQ(m.points.size(), size_t(4));
}

TEST(NormalsAndTextureCoordinatesComeOutPerCorner) {
  MeshSpec a;
  a.flags = 0x0001 | 0x0002;
  a.normals = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, -1};
  a.uvs = {0, 0, 1, 0, 0, 1, 1, 1};
  MeshData m;
  Problems problems;
  CHECK(ReadSerialized(File({a}, 3), 0, &m, &problems));
  CHECK_EQ(m.normals.size(), size_t(6));
  CHECK(m.normals_per_corner);
  CHECK_EQ(m.normals[5][2], -1.0f);  // corner 5 is vertex 3
  CHECK_EQ(m.uvs.size(), size_t(6));
  CHECK_EQ(m.uvs[5][0], 1.0f);
  CHECK_EQ(m.uvs[5][1], 1.0f);
}

TEST(VertexColoursComeOutPerCorner) {
  MeshSpec a;
  a.flags = 0x0008;
  a.colors = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0.5f, 0.5f, 0.5f};
  MeshData m;
  Problems problems;
  CHECK(ReadSerialized(File({a}, 3), 0, &m, &problems));
  CHECK_EQ(m.corner_colors.size(), size_t(6));
  CHECK_EQ(m.corner_colors[2][2], 1.0f);  // corner 2 is vertex 2
  CHECK_EQ(m.corner_colors[5][0], 0.5f);  // corner 5 is vertex 3
}

TEST(DoublePrecisionIsConvertedToFloat) {
  MeshSpec a;
  a.flags = 0x2000;
  a.positions = {0, 0, 0, 0.5f, 0, 0, 0, 0.25f, 0};
  a.indices = {0, 1, 2};
  MeshData m;
  Problems problems;
  CHECK(ReadSerialized(File({a}, 3), 0, &m, &problems));
  CHECK_EQ(m.points[1][0], 0.5f);
  CHECK_EQ(m.points[2][1], 0.25f);
}

TEST(FaceNormalsFlagGivesOneFlatNormalPerFace) {
  MeshSpec a;
  a.flags = 0x0010;
  MeshData m;
  Problems problems;
  CHECK(ReadSerialized(File({a}, 3), 0, &m, &problems));
  CHECK_EQ(m.normals.size(), size_t(2));
  CHECK(!m.normals_per_corner);
  CHECK_EQ(m.normals[0][2], 1.0f);
}

TEST(ReadMeshBytesPassesTheShapeIndex) {
  MeshSpec a;
  MeshSpec b;
  b.indices = {0, 1, 2};
  const std::string file = File({a, b}, 3);
  MeshData m;
  Problems problems;
  CHECK(ReadMeshBytes(file, "m.serialized", &m, &problems, 1));
  CHECK_EQ(m.face_vertex_counts.size(), size_t(1));
}

TEST(MalformedFilesAreRefusedWithoutQuotingContent) {
  MeshSpec a;
  MeshSpec bad_index;
  bad_index.indices = {0, 1, 9};
  const std::string good = File({a}, 3);
  MeshData m;
  Problems p;
  CHECK(!ReadSerialized(File({bad_index}, 3), 0, &m, &p));
  CHECK(HasProblem(p, "index out of range"));

  p.clear();
  CHECK(!ReadSerialized(good, 1, &m, &p));  // one mesh only
  CHECK(!p.empty());

  p.clear();
  CHECK(!ReadSerialized(good.substr(0, 20), 0, &m, &p));  // cut inside the stream
  CHECK(!p.empty());

  p.clear();
  CHECK(!ReadSerialized(std::string("\x1c\x04"), 0, &m, &p));
  CHECK(!ReadSerialized(std::string("\x1c\x04\x07\x00xxxx", 8), 0, &m, &p));

  // Counts beyond the limit, with data that is far too short for them.
  std::string big;
  Put(&big, uint32_t(0));
  Put(&big, uint64_t(1) << 40);
  Put(&big, uint64_t(1));
  std::string file = std::string("\x1c\x04\x03\x00", 4) + Deflate(big);
  p.clear();
  CHECK(!ReadSerialized(file, 0, &m, &p));
  CHECK(HasProblem(p, "limit"));

  // Counts inside the limit but more than the stream holds.
  std::string short_data;
  Put(&short_data, uint32_t(0));
  Put(&short_data, uint64_t(1000));
  Put(&short_data, uint64_t(1000));
  file = std::string("\x1c\x04\x03\x00", 4) + Deflate(short_data);
  p.clear();
  CHECK(!ReadSerialized(file, 0, &m, &p));
  CHECK(HasProblem(p, "truncated"));

  // An offset past the end of the file.
  std::string offsets = std::string("\x1c\x04\x03\x00", 4);
  Put(&offsets, uint32_t(0));
  Put(&offsets, uint32_t(0xfffffff0u));
  Put(&offsets, uint32_t(2));
  p.clear();
  CHECK(!ReadSerialized(offsets, 1, &m, &p));
  CHECK(HasProblem(p, "out of range"));
}

TEST(DecompressedSizeIsBounded) {
  // 0.75 GiB of zeros compresses to under a megabyte; the reader must stop at its
  // limit instead of allocating it.
  std::string zeros(size_t(1) << 20, '\0');
  z_stream zs;
  std::memset(&zs, 0, sizeof(zs));
  deflateInit(&zs, 9);
  std::string out;
  unsigned char buf[1 << 16];
  const int chunks = 768;
  for (int i = 0; i < chunks; ++i) {
    zs.next_in = reinterpret_cast<Bytef*>(&zeros[0]);
    zs.avail_in = static_cast<uInt>(zeros.size());
    do {
      zs.next_out = buf;
      zs.avail_out = sizeof(buf);
      deflate(&zs, i + 1 == chunks ? Z_FINISH : Z_NO_FLUSH);
      out.append(reinterpret_cast<char*>(buf), sizeof(buf) - zs.avail_out);
    } while (zs.avail_out == 0);
  }
  deflateEnd(&zs);
  const std::string file = std::string("\x1c\x04\x03\x00", 4) + out;
  MeshData m;
  Problems p;
  CHECK(!ReadSerialized(file, 0, &m, &p));
  CHECK(HasProblem(p, "size limit"));
}

int main() { return RUN_ALL_TESTS(); }
