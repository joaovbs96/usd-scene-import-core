// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The OBJ, PLY and Radiance .hdr readers on the cases their parsers must
// agree on: index forms, polygon sizes, missing values, byte orders, extra
// attributes, run-length scanlines and the rounding of the writer.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "test_support.h"
#include "usd_scene_import/io/float_image.h"
#include "usd_scene_import/io/mesh.h"
#include "usd_scene_import/io/mesh_file.h"
#include "usd_scene_import/io/ply.h"
#include "usd_scene_import/io/problems.h"
#include "usd_scene_import/io/rgbe.h"

using namespace usd_scene_import;

namespace {

bool HasProblem(const Problems& problems, Severity severity, const std::string& text) {
  for (const Problem& p : problems)
    if (p.severity == severity && p.message.find(text) != std::string::npos) return true;
  return false;
}

// ---- PLY bytes -----------------------------------------------------------------

struct Writer {
  bool little = true;
  bool ascii = false;
  std::string out;

  template <typename T>
  void Put(T v) {
    if (ascii) {
      out += std::to_string(v) + " ";
      return;
    }
    unsigned char b[sizeof(T)];
    std::memcpy(b, &v, sizeof(T));
    for (size_t i = 0; i < sizeof(T); ++i) out += static_cast<char>(b[little ? i : sizeof(T) - 1 - i]);
  }
  void EndRow() {
    if (ascii) out += "\n";
  }
};

// Five vertices with uv, an 8-bit colour, a two-component and a one-component
// attribute, then a quad, a triangle and a pentagon.
std::string Ply(const char* format) {
  Writer w;
  w.ascii = std::strcmp(format, "ascii") == 0;
  w.little = std::strcmp(format, "binary_big_endian") != 0;
  w.out = std::string("ply\nformat ") + format +
          " 1.0\nelement vertex 5\nproperty float x\nproperty float y\nproperty float z\n"
          "property float u\nproperty float v\nproperty uchar red\nproperty uchar green\n"
          "property uchar blue\nproperty float flow_x\nproperty float flow_y\n"
          "property short weight\nelement face 3\nproperty list uchar int vertex_indices\n"
          "property float quality\nend_header\n";
  const float pts[5][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {2, 0.5f}};
  for (int i = 0; i < 5; ++i) {
    w.Put(pts[i][0]);
    w.Put(pts[i][1]);
    w.Put(0.0f);
    w.Put(pts[i][0] * 0.5f);
    w.Put(pts[i][1] * 0.25f);
    w.Put(static_cast<uint8_t>(51 * i));
    w.Put(static_cast<uint8_t>(255));
    w.Put(static_cast<uint8_t>(0));
    w.Put(1.5f * static_cast<float>(i));
    w.Put(-static_cast<float>(i));
    w.Put(static_cast<int16_t>(-7 * i));
    w.EndRow();
  }
  const std::vector<std::vector<int>> faces = {{0, 1, 2, 3}, {1, 4, 2}, {0, 1, 4, 2, 3}};
  for (size_t f = 0; f < faces.size(); ++f) {
    w.Put(static_cast<uint8_t>(faces[f].size()));
    for (int k : faces[f]) w.Put(static_cast<int32_t>(k));
    w.Put(0.25f * static_cast<float>(f));
    w.EndRow();
  }
  return w.out;
}

void CheckPly(const MeshData& m) {
  CHECK_EQ(m.points.size(), size_t(5));
  CHECK_EQ(m.face_vertex_counts.size(), size_t(3));
  if (m.face_vertex_counts.size() != 3) return;
  CHECK_EQ(m.face_vertex_counts[0], 4);
  CHECK_EQ(m.face_vertex_counts[1], 3);
  CHECK_EQ(m.face_vertex_counts[2], 5);
  CHECK_EQ(m.face_vertex_indices.size(), size_t(12));
  CHECK_EQ(m.face_vertex_indices[5], 4);
  CHECK_EQ(m.face_vertex_indices[9], 4);
  CHECK_NEAR(m.points[4][0], 2, 0);
  CHECK_NEAR(m.points[4][1], 0.5, 0);
  // Per corner: corner 5 is vertex 4.
  CHECK_EQ(m.uvs.size(), size_t(12));
  CHECK_NEAR(m.uvs[5][0], 1, 0);
  CHECK_NEAR(m.uvs[5][1], 0.125, 0);
  CHECK_EQ(m.corner_colors.size(), size_t(12));
  CHECK_NEAR(m.corner_colors[5][0], 204 / 255.0, 1e-7);
  CHECK_NEAR(m.corner_colors[5][1], 1, 0);
  CHECK(m.normals.empty());
  CHECK_EQ(m.attributes.size(), size_t(2));
  if (m.attributes.size() == 2) {
    CHECK_EQ(m.attributes[0].name, std::string("flow"));
    CHECK_EQ(m.attributes[0].components, 2);
    CHECK_NEAR(m.attributes[0].values[10], 6, 0);
    CHECK_NEAR(m.attributes[0].values[11], -4, 0);
    CHECK_EQ(m.attributes[1].name, std::string("weight"));
    CHECK_NEAR(m.attributes[1].values[5], -28, 0);
  }
  CHECK_EQ(m.face_attributes.size(), size_t(1));
  if (m.face_attributes.size() == 1) {
    CHECK_EQ(m.face_attributes[0].name, std::string("quality"));
    CHECK_EQ(m.face_attributes[0].values.size(), size_t(3));
    CHECK_NEAR(m.face_attributes[0].values[2], 0.5, 0);
  }
}

// ---- HDR helpers -----------------------------------------------------------------

std::string HdrHeader(int w, int h) {
  return "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " + std::to_string(h) + " +X " +
         std::to_string(w) + "\n";
}

float Decoded(int mantissa, int exponent) {
  return exponent == 0 ? 0.0f
                       : static_cast<float>(mantissa) * std::ldexp(1.0f, exponent - 136);
}

}  // namespace

// ---- OBJ -------------------------------------------------------------------------

TEST(ObjNegativeIndicesCountBackFromTheLastElementRead) {
  const std::string obj =
      "v 0 0 0\nv 1 0 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 1 1\nvn 0 0 1\n"
      "f -3/-3/-1 -2/-2/-1 -1/-1/-1\n"
      "v 0 1 0\nvt 0 1\nf -4/-4/1 -2/-2/1 -1/-1/1\n";
  MeshData m;
  std::string error;
  CHECK(ReadObj(obj, &m, &error));
  CHECK_EQ(m.points.size(), size_t(4));
  CHECK_EQ(m.face_vertex_indices.size(), size_t(6));
  if (m.face_vertex_indices.size() != 6) return;
  const int want[6] = {0, 1, 2, 0, 2, 3};
  for (int i = 0; i < 6; ++i) CHECK_EQ(m.face_vertex_indices[static_cast<size_t>(i)], want[i]);
  CHECK_EQ(m.uvs.size(), size_t(6));
  CHECK_NEAR(m.uvs[5][1], 1, 0);
  CHECK(m.normals_per_corner);
  CHECK_EQ(m.normals.size(), size_t(6));
}

TEST(ObjPolygonsAreKeptAsWritten) {
  const std::string obj =
      "v 0 0 0\nv 1 0 0\nv 1.5 0.5 0\nv 1 1 0\nv 0 1 0\nv -0.5 0.5 0\n"
      "f 1 2 3 4 5 6\nf 1 2 4 5\nf 2 3 4\n";
  MeshData m;
  std::string error;
  CHECK(ReadObj(obj, &m, &error));
  CHECK_EQ(m.face_vertex_counts.size(), size_t(3));
  if (m.face_vertex_counts.size() != 3) return;
  CHECK_EQ(m.face_vertex_counts[0], 6);
  CHECK_EQ(m.face_vertex_counts[1], 4);
  CHECK_EQ(m.face_vertex_counts[2], 3);
  CHECK_EQ(m.face_vertex_indices[5], 5);
  CHECK_EQ(m.face_vertex_indices[9], 4);
}

TEST(ObjNormalsAndUvsAreKeptOnlyWhenEveryCornerHasThem) {
  // The second face has no normals and the third no texture coordinates.
  const std::string obj =
      "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 1 1\nvn 0 0 1\n"
      "f 1/1/1 2/2/1 3/3/1\nf 1/1 3/3 4/1\nf 1//1 2//1 4//1\n";
  MeshData m;
  std::string error;
  CHECK(ReadObj(obj, &m, &error));
  CHECK_EQ(m.face_vertex_counts.size(), size_t(3));
  CHECK(m.normals.empty());
  CHECK(!m.normals_per_corner);
  CHECK(m.uvs.empty());

  // Without any normal, the plugins' smooth normals start from none.
  MeshData plain;
  CHECK(ReadObj("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n", &plain, &error));
  CHECK(plain.normals.empty());
  CHECK(plain.uvs.empty());
}

TEST(ObjObjectsAndGroupsBecomeOneMeshWithMaterialsPerFace) {
  const std::string obj =
      "# two objects\nmtllib scene.mtl\no first\ng a b\nv 0 0 0\nv 1 0 0\nv 1 1 0\n"
      "usemtl red\nf 1 2 3\no second\ng c\ns 1\nv 0 0 1\nv 1 0 1\nv 1 1 1\n"
      "usemtl blue\nf 4 5 6\nl 1 4\np 2\nf 4 6 5\n";
  MeshData m;
  std::string error;
  CHECK(ReadObj(obj, &m, &error));
  CHECK_EQ(m.points.size(), size_t(6));
  CHECK_EQ(m.face_vertex_counts.size(), size_t(3));
  CHECK_EQ(m.material_libraries.size(), size_t(1));
  if (!m.material_libraries.empty()) CHECK_EQ(m.material_libraries[0], std::string("scene.mtl"));
  CHECK_EQ(m.face_materials.size(), size_t(3));
  if (m.face_materials.size() == 3) {
    CHECK_EQ(m.face_materials[0], std::string("red"));
    CHECK_EQ(m.face_materials[1], std::string("blue"));
    CHECK_EQ(m.face_materials[2], std::string("blue"));
  }
  CHECK_NEAR(m.max[2], 1, 0);
}

TEST(ObjCrlfTabsAndCommentsAreRead) {
  const std::string obj = "v\t0 0 0\r\nv 1\t0 0\r\nv 1 1 0  \r\n# c\r\nf\t1 2 3 # tail\r\n";
  MeshData m;
  std::string error;
  CHECK(ReadObj(obj, &m, &error));
  CHECK_EQ(m.face_vertex_counts.size(), size_t(1));
  CHECK_NEAR(m.points[1][0], 1, 0);
}

TEST(ObjBadFacesAreErrorsWithoutQuotingContent) {
  const std::string secret = "SECRETWORD";
  MeshData m;
  std::string error;
  CHECK(!ReadObj("v 0 0 0\nv 1 0 0\nv 1 1 0\nf 1 2 9\n", &m, &error));
  CHECK(error.find("bad vertex index in face corner 3") != std::string::npos);
  CHECK(!ReadObj("v 0 0 0\nv 1 0 0\nv 1 1 0\nf 1 2 -4\n", &m, &error));
  CHECK(!ReadObj("v 0 0 0\nv 1 0 0\nv 1 1 0\nvt 0 0\nf 1/2 2/1 3/1\n", &m, &error));
  CHECK(error.find("bad texture index") != std::string::npos);
  CHECK(!ReadObj("v 0 0 0\nv 1 0 0\nv 1 1 0\nf 1//1 2//1 3//1\n", &m, &error));
  CHECK(error.find("bad normal index") != std::string::npos);
  CHECK(!ReadObj("v 0 0 0\nv 1 0 0\nf 1 2\n", &m, &error));
  CHECK(error.find("fewer than 3") != std::string::npos);
  CHECK(!ReadObj("v 0 0 0\nv 1 0 0\nf " + secret + " 1 2\n", &m, &error));
  CHECK(error.find(secret) == std::string::npos);
  CHECK(!ReadObj("v 0 0 0\n" + secret + "\n", &m, &error));
  CHECK(error.find("no faces") != std::string::npos);
}

TEST(ObjValuesOutsideTheFloatRangeAndMalformedVerticesAreErrors) {
  MeshData m;
  std::string error;
  const std::string face = "v 1 0 0\nv 0 1 0\nf 1 2 3\n";
  CHECK(!ReadObj("v 0 0 inf\n" + face, &m, &error));
  CHECK(error.find("vertex 1 has a value outside the float range") != std::string::npos);
  CHECK(!ReadObj("v 0 0 1e39\n" + face, &m, &error));
  CHECK(!ReadObj("v 0 0 0\nvn 0 -inf 0\n" + face, &m, &error));
  CHECK(error.find("normal 1") != std::string::npos);
  CHECK(!ReadObj("v 0 0 0\nvt 1e300 0\n" + face, &m, &error));
  CHECK(error.find("texture coordinate 1") != std::string::npos);
  // A vertex that stops the parser must not leave a mesh of the faces before it.
  CHECK(!ReadObj("v 0 0 0\n" + face + "v 1 SECRETWORD 0\nf 1 2 3\n", &m, &error));
  CHECK(error.find("SECRETWORD") == std::string::npos);
  CHECK(ReadObj("v 0 0 3.4e38\n" + face, &m, &error));
}

// ---- PLY -------------------------------------------------------------------------

TEST(PlyAsciiAndBothBinaryByteOrdersGiveTheSameMesh) {
  for (const char* format : {"ascii", "binary_little_endian", "binary_big_endian"}) {
    MeshData m;
    Problems problems;
    CHECK(ReadPly(Ply(format), &m, &problems));
    CHECK(problems.empty());
    CheckPly(m);
  }
}

TEST(PlyGzipWrappedBytesGoThroughTheDispatcher) {
  // The dispatcher picks PLY by content whatever the name says.
  MeshData m;
  Problems problems;
  CHECK(ReadMeshBytes(Ply("binary_big_endian"), "mesh.bin", &m, &problems));
  CheckPly(m);
}

TEST(PlyOtherTypesAndNamesAreRead) {
  // double positions, s t coordinates, float colours (kept as written), uint
  // indices with an int count, and an extra element that is skipped.
  Writer w;
  w.out =
      "ply\nformat binary_little_endian 1.0\nelement vertex 3\nproperty double x\n"
      "property double y\nproperty double z\nproperty float s\nproperty float t\n"
      "property float r\nproperty float g\nproperty float b\nelement edge 1\n"
      "property int vertex1\nproperty int vertex2\nelement face 1\n"
      "property list int uint vertex_index\nend_header\n";
  const double pts[3][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
  for (int i = 0; i < 3; ++i) {
    for (double c : pts[i]) w.Put(c);
    w.Put(static_cast<float>(pts[i][0]));
    w.Put(static_cast<float>(pts[i][1]));
    w.Put(2.5f);
    w.Put(0.5f);
    w.Put(0.25f * static_cast<float>(i));
  }
  w.Put(int32_t(0));
  w.Put(int32_t(1));
  w.Put(int32_t(3));
  for (uint32_t k : {0u, 1u, 2u}) w.Put(k);
  MeshData m;
  Problems problems;
  CHECK(ReadPly(w.out, &m, &problems));
  CHECK_EQ(m.face_vertex_counts.size(), size_t(1));
  CHECK_EQ(m.uvs.size(), size_t(3));
  CHECK_NEAR(m.uvs[1][0], 1, 0);
  CHECK_EQ(m.corner_colors.size(), size_t(3));
  CHECK_NEAR(m.corner_colors[2][0], 2.5, 0);
  CHECK_NEAR(m.corner_colors[2][2], 0.5, 0);
}

TEST(PlyBinaryBodiesThatEndEarlyAreRefused) {
  const std::string good = Ply("binary_little_endian");
  MeshData m;
  Problems problems;
  CHECK(ReadPly(good, &m, &problems));
  for (size_t cut : {size_t(1), size_t(7), size_t(30)}) {
    problems.clear();
    CHECK(!ReadPly(good.substr(0, good.size() - cut), &m, &problems));
    CHECK(HasError(problems));
  }
  // A list length far beyond the data must fail without allocating it.
  std::string huge =
      "ply\nformat binary_little_endian 1.0\nelement vertex 3\nproperty float x\n"
      "property float y\nproperty float z\nelement face 1\n"
      "property list uint int vertex_indices\nend_header\n";
  huge += std::string(36, '\0');
  huge += std::string("\xf0\xff\xff\xff", 4);
  huge += std::string(16, '\0');
  problems.clear();
  CHECK(!ReadPly(huge, &m, &problems));
  CHECK(HasError(problems));
}

TEST(PlyHeaderErrorsKeepTheirLines) {
  MeshData m;
  Problems problems;
  CHECK(!ReadPly("ply\nelement vertex 3\nproperty float x\nend_header\n", &m, &problems));
  CHECK(HasProblem(problems, Severity::kError, "no 'format' line"));
  problems.clear();
  CHECK(!ReadPly("ply\nformat ascii 1.0\nelement vertex three\nend_header\n", &m, &problems));
  CHECK(!problems.empty() && problems[0].line == 3);
  problems.clear();
  CHECK(!ReadPly("ply\nformat ascii 1.0\nelement vertex 1\nproperty list float int v\nend_header\n0\n",
                 &m, &problems));
  CHECK(!problems.empty() && problems[0].line == 4);
}

TEST(PlyHeadersWithEntriesThatShareABufferAreRefused) {
  // tinyply keys buffers by element name + property name: entries with one key
  // would write into a buffer sized for one of them.
  const std::string xyz = "property float x\nproperty float y\nproperty float z\n";
  const std::string face =
      "element face 1\nproperty list uchar int vertex_indices\nend_header\n";
  const std::string body = "0 0 0\n1 0 0\n0 1 0\n3 0 1 2\n";
  const std::string head = "ply\nformat ascii 1.0\n";
  MeshData m;
  Problems problems;
  CHECK(ReadPly(head + "element vertex 3\n" + xyz + face + body, &m, &problems));
  problems.clear();
  CHECK(!ReadPly(head + "element vertex 3\n" + xyz + "element vertex 1\n" + xyz + face + body,
                 &m, &problems));
  CHECK(HasProblem(problems, Severity::kError, "repeats an element name"));
  problems.clear();
  CHECK(!ReadPly(head + "element vertex 3\nproperty list uchar float x\n" + xyz + face + body,
                 &m, &problems));
  CHECK(HasProblem(problems, Severity::kError, "repeats a property name"));
  problems.clear();
  // "verte" + "xx" and "vertex" + "x" are one key.
  CHECK(!ReadPly(head + "element verte 1\nproperty float xx\nelement vertex 3\n" + xyz + face +
                     "7\n" + body,
                 &m, &problems));
  CHECK(HasProblem(problems, Severity::kError, "collide"));
  problems.clear();
  CHECK(!ReadPly("ply\nformat binary_big_endian 1.0\nformat ascii 1.0\nelement vertex 3\n" + xyz +
                     face + body,
                 &m, &problems));
  CHECK(HasProblem(problems, Severity::kError, "second 'format'"));
}

TEST(PlyAsciiWordsThatAreNotOneNumberAreRefused) {
  // tinyply counts the words of an ASCII body to size its buffers, then reads
  // numbers: "0+200" is one word but two numbers, and the second read would
  // take +200 as a list length.
  const std::string head =
      "ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\n"
      "property float z\nelement face 2\nproperty list uchar int vertex_indices\nend_header\n";
  const std::string vertices = "0 0 0\n1 0 0\n0 1 0\n";
  std::string many;
  for (int i = 0; i < 200; ++i) many += "1 ";
  MeshData m;
  Problems problems;
  CHECK(ReadPly(head + vertices + "3 0 1 2\n3 +2 1 0\n", &m, &problems));
  CHECK(m.face_vertex_counts.size() == 2);
  for (const std::string& faces :
       {"1 0+200\n1 1\n" + many + "\n", std::string("3 0 1 2\n3 0 1 2.5\n"),
        std::string("3 0 1 2\n3 0 1 0x2\n"), std::string("3 0 1 2\n256 0 1 2\n"),
        std::string("3 0 1 2\n-1 0 1 2\n"), std::string("3 0 1 2\n3 0 1\n")}) {
    problems.clear();
    CHECK(!ReadPly(head + vertices + faces, &m, &problems));
    CHECK(HasProblem(problems, Severity::kError, "PLY body is truncated or malformed"));
  }
  // A vertex word that splits in two shifts every later word the same way.
  for (const std::string& v :
       {std::string("0 0 0\n1-2 0\n0 1 0\n"), std::string("0 0 0\n1 0 0\n0 1 1e\n"),
        std::string("0 0 0\n1 0 0\n0 1 nan\n")}) {
    problems.clear();
    CHECK(!ReadPly(head + v + "3 0 1 2\n3 0 1 2\n", &m, &problems));
    CHECK(HasProblem(problems, Severity::kError, "PLY body is truncated or malformed"));
  }
  problems.clear();
  CHECK(ReadPly(head + "0 0 0\n1. .5 0\n-0 1e-3 +1E+2\n3 0 1 2\n3 0 1 2\n", &m, &problems));
}

// ---- Radiance .hdr ---------------------------------------------------------------

TEST(HdrRunLengthScanlinesWithRunsAndLiteralsAreDecoded) {
  // Width 10: red is a run of 6 then 4 literals; the other channels one run each.
  std::string bytes = HdrHeader(10, 1) + std::string("\x02\x02\x00\x0a", 4);
  bytes += static_cast<char>(128 + 6);
  bytes += static_cast<char>(200);
  bytes += static_cast<char>(4);
  for (int v : {1, 2, 3, 4}) bytes += static_cast<char>(v);
  for (int v : {64, 0, 130}) {
    bytes += static_cast<char>(128 + 10);
    bytes += static_cast<char>(v);
  }
  FloatImage image;
  std::string error;
  CHECK(DecodeRadianceHdr(bytes, 100, &image, &error));
  CHECK_EQ(image.width, 10);
  CHECK_NEAR(image.Pixel(0, 0)[0], Decoded(200, 130), 0);
  CHECK_NEAR(image.Pixel(9, 0)[0], Decoded(4, 130), 0);
  CHECK_NEAR(image.Pixel(5, 0)[1], Decoded(64, 130), 0);
  CHECK_NEAR(image.Pixel(5, 0)[2], 0, 0);
  // One literal byte short: the data ends early.
  CHECK(!DecodeRadianceHdr(bytes.substr(0, bytes.size() - 1), 100, &image, &error));
}

TEST(HdrFlatScanlinesAreDecodedAtAnyWidth) {
  for (int w : {3, 12}) {
    std::string bytes = HdrHeader(w, 2);
    for (int i = 0; i < w * 2; ++i)
      for (int c : {10 + i, 20, 128 + (i % 100), 120 + (i % 30)}) bytes += static_cast<char>(c);
    FloatImage image;
    std::string error;
    CHECK(DecodeRadianceHdr(bytes, 100, &image, &error));
    CHECK_EQ(image.width, w);
    CHECK_EQ(image.height, 2);
    const int i = w + 1;  // pixel (1, 1)
    CHECK_NEAR(image.Pixel(1, 1)[0], Decoded(10 + i, 120 + (i % 30)), 0);
    CHECK_NEAR(image.Pixel(1, 1)[2], Decoded(128 + (i % 100), 120 + (i % 30)), 0);
    CHECK(!DecodeRadianceHdr(bytes.substr(0, bytes.size() - 4), 100, &image, &error));
  }
}

TEST(HdrOnlyTheTopDownLayoutAndRgbeFormatAreRead) {
  FloatImage image;
  std::string error;
  const std::string pixels(16, '\x80');
  CHECK(DecodeRadianceHdr(HdrHeader(2, 2) + pixels, 100, &image, &error));
  CHECK(!DecodeRadianceHdr("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n+Y 2 +X 2\n" + pixels, 100, &image, &error));
  CHECK(error.find("-Y +X") != std::string::npos);
  CHECK(!DecodeRadianceHdr("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 -X 2\n" + pixels, 100, &image, &error));
  CHECK(!DecodeRadianceHdr("#?RADIANCE\nFORMAT=32-bit_rle_xyze\n\n-Y 2 +X 2\n" + pixels, 100, &image, &error));
  // stb_image would end this header at the NUL line and read another size.
  const std::string nul_line("\0\n", 2);
  CHECK(!DecodeRadianceHdr("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n" + nul_line +
                               "-Y 9000 +X 9000\n\n-Y 2 +X 2\n" + pixels,
                           100, &image, &error));
  CHECK(error.find("NUL") != std::string::npos);
}

TEST(HdrWriterRoundsToTheNearestMantissa) {
  // 1 + 1.6/128 is 129.6 / 128: rounded to mantissa 130, where a truncating
  // writer would store 129. Zero stays zero, negatives and NaN become zero.
  FloatImage image;
  image.width = 9;  // run-length layout
  image.height = 1;
  image.rgb.assign(27, 0.0f);
  image.rgb[0] = 1.0f + 1.6f / 128.0f;
  image.rgb[1] = 0.5f;
  image.rgb[3] = -2.0f;
  image.rgb[4] = std::nanf("");
  image.rgb[6] = 1.0e38f;
  FloatImage back;
  std::string error;
  const std::string bytes = EncodeRadianceHdr(image);
  CHECK(DecodeRadianceHdr(bytes, 100, &back, &error));
  CHECK_NEAR(back.rgb[0], Decoded(130, 129), 0);
  CHECK_NEAR(back.rgb[1], Decoded(64, 129), 0);
  CHECK_NEAR(back.rgb[3], 0, 0);
  CHECK_NEAR(back.rgb[4], 0, 0);
  CHECK_NEAR(back.rgb[6] / 1.0e38f, 1, 0.004);
  CHECK_NEAR(back.rgb[26], 0, 0);
}

int main() { return RUN_ALL_TESTS(); }
