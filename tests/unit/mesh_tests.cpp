// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include <clocale>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "test_support.h"
#include "usd_scene_import/io/curves.h"
#include "usd_scene_import/io/file_read.h"
#include "usd_scene_import/io/gzip.h"
#include "usd_scene_import/io/mesh.h"
#include "usd_scene_import/io/mesh_file.h"
#include "usd_scene_import/io/normals.h"
#include "usd_scene_import/io/number.h"
#include "usd_scene_import/io/ply.h"
#include "usd_scene_import/io/problems.h"

using namespace usd_scene_import;

namespace {

const char kPlyHeader[] =
    "ply\nformat ascii 1.0\ncomment made by hand\n"
    "element vertex 4\nproperty float x\nproperty float y\nproperty float z\n"
    "property float nx\nproperty float ny\nproperty float nz\n"
    "property float u\nproperty float v\n"
    "property uchar red\nproperty uchar green\nproperty uchar blue\n"
    "element face 1\nproperty list uchar int vertex_indices\nend_header\n";

std::string BinaryPly(bool little) {
  std::string out = std::string("ply\nformat ") +
                    (little ? "binary_little_endian" : "binary_big_endian") +
                    " 1.0\nelement vertex 3\nproperty float x\nproperty float y\n"
                    "property float z\nelement face 1\n"
                    "property list uchar int vertex_indices\nend_header\n";
  auto put_float = [&](float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    for (int i = 0; i < 4; ++i) {
      const int shift = little ? 8 * i : 8 * (3 - i);
      out += static_cast<char>((u >> shift) & 0xff);
    }
  };
  auto put_int = [&](int32_t v) {
    const uint32_t u = static_cast<uint32_t>(v);
    for (int i = 0; i < 4; ++i) {
      const int shift = little ? 8 * i : 8 * (3 - i);
      out += static_cast<char>((u >> shift) & 0xff);
    }
  };
  const float pts[9] = {0, 0, 0, 1, 0, 0, 0, 2, 0};
  for (float f : pts) put_float(f);
  out += static_cast<char>(3);
  put_int(0);
  put_int(1);
  put_int(2);
  return out;
}

bool HasProblem(const Problems& problems, Severity severity, const std::string& text) {
  for (const Problem& p : problems)
    if (p.severity == severity && p.message.find(text) != std::string::npos) return true;
  return false;
}

}  // namespace

TEST(PlyAsciiQuadWithNormalsUvsAndColours) {
  std::string text = kPlyHeader;
  text += "0 0 0  0 0 1  0 0  255 0 0\n"
          "1 0 0  0 0 1  1 0  0 255 0\n"
          "1 1 0  0 0 1  1 1  0 0 255\n"
          "0 1 0  0 0 1  0 1  255 255 255\n"
          "4 0 1 2 3\n";
  MeshData mesh;
  Problems problems;
  CHECK(ReadPly(text, &mesh, &problems));
  CHECK(problems.empty());
  CHECK_EQ(mesh.points.size(), size_t(4));
  CHECK_EQ(mesh.face_vertex_counts.size(), size_t(1));
  CHECK_EQ(mesh.face_vertex_counts[0], 4);
  CHECK_EQ(mesh.face_vertex_indices.size(), size_t(4));
  CHECK(mesh.normals_per_corner);
  CHECK_EQ(mesh.normals.size(), size_t(4));
  CHECK_EQ(mesh.uvs.size(), size_t(4));
  CHECK_NEAR(mesh.uvs[2][0], 1, 1e-6);
  CHECK_EQ(mesh.corner_colors.size(), size_t(4));
  CHECK_NEAR(mesh.corner_colors[0][0], 1, 1e-6);
  CHECK_NEAR(mesh.corner_colors[1][1], 1, 1e-6);
  CHECK_NEAR(mesh.max[0], 1, 1e-6);
}

TEST(PlyExtraVertexPropertiesBecomeGroupedAttributes) {
  const std::string text =
      "ply\nformat ascii 1.0\nelement vertex 3\n"
      "property float x\nproperty float y\nproperty float z\n"
      "property float r\nproperty float g\nproperty float b\nproperty float a\n"
      "property float temperature\n"
      "property float flow_x\nproperty float flow_y\nproperty float flow_z\n"
      "property uchar tint_r\nproperty uchar tint_g\nproperty uchar tint_b\n"
      "property float lone_x\n"
      "element face 1\nproperty list uchar int vertex_indices\nend_header\n"
      "0 0 0  1 0 0 1  10  1 2 3  255 0 0  7\n"
      "1 0 0  0 1 0 1  20  4 5 6  0 255 0  8\n"
      "0 1 0  0 0 1 1  30  7 8 9  0 0 255  9\n"
      "3 2 1 0\n";
  MeshData mesh;
  Problems problems;
  CHECK(ReadPly(text, &mesh, &problems));
  // r g b are the colours (alpha dropped); the rest are attributes in order.
  CHECK_EQ(mesh.corner_colors.size(), size_t(3));
  CHECK_NEAR(mesh.corner_colors[0][2], 1, 0);  // corner 0 is vertex 2
  CHECK_EQ(mesh.attributes.size(), size_t(4));
  if (mesh.attributes.size() != 4) return;
  CHECK_EQ(mesh.attributes[0].name, std::string("temperature"));
  CHECK_EQ(mesh.attributes[0].components, 1);
  CHECK_EQ(mesh.attributes[0].values.size(), size_t(3));
  CHECK_NEAR(mesh.attributes[0].values[0], 30, 0);  // per corner: vertex 2 first
  CHECK_EQ(mesh.attributes[1].name, std::string("flow"));
  CHECK_EQ(mesh.attributes[1].components, 3);
  CHECK_NEAR(mesh.attributes[1].values[0], 7, 0);
  CHECK_NEAR(mesh.attributes[1].values[8], 3, 0);
  // 8-bit components of the _r _g _b scheme are scaled to 0..1.
  CHECK_EQ(mesh.attributes[2].name, std::string("tint"));
  CHECK_NEAR(mesh.attributes[2].values[2], 1, 1e-6);
  CHECK_NEAR(mesh.attributes[2].values[6], 1, 1e-6);
  // A lone _x component is an attribute of one component named by its prefix,
  // as Mitsuba 3 names it.
  CHECK_EQ(mesh.attributes[3].name, std::string("lone"));
  CHECK_EQ(mesh.attributes[3].components, 1);
}

TEST(CurvesAreValidatedPerBasis) {
  CurvesData c;
  std::string error;
  CHECK(!ValidateCurves(c, &error));
  c.basis = CurvesData::Basis::kBspline;
  c.points = {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {3, 0, 0}};
  c.vertex_counts = {4};
  c.widths = {0.1f, 0.1f, 0.1f, 0.1f};
  CHECK(ValidateCurves(c, &error));
  c.vertex_counts = {3, 1};
  CHECK(!ValidateCurves(c, &error));
  c.basis = CurvesData::Basis::kLinear;
  c.vertex_counts = {2, 2};
  CHECK(ValidateCurves(c, &error));
  c.vertex_counts = {2, 1};
  CHECK(!ValidateCurves(c, &error));
  c.vertex_counts = {4};
  c.basis = CurvesData::Basis::kBezier;
  CHECK(ValidateCurves(c, &error));
  c.widths.pop_back();
  CHECK(!ValidateCurves(c, &error));
  c.widths = {0.1f, -1.0f, 0.1f, 0.1f};
  CHECK(!ValidateCurves(c, &error));
}

TEST(PlyBinaryLittleAndBigEndianGiveTheSameMesh) {
  for (bool little : {true, false}) {
    MeshData mesh;
    Problems problems;
    CHECK(ReadPly(BinaryPly(little), &mesh, &problems));
    CHECK_EQ(mesh.points.size(), size_t(3));
    CHECK_NEAR(mesh.points[2][1], 2, 1e-6);
    CHECK_EQ(mesh.face_vertex_indices[2], 2);
    CHECK(mesh.normals.empty());
  }
}

TEST(PlyBadFilesAreErrorsWithoutQuotingContent) {
  const std::string secret = "SECRETWORD";
  MeshData mesh;
  Problems problems;
  CHECK(!ReadPly("not a ply " + secret, &mesh, &problems));
  CHECK(HasError(problems));
  for (const Problem& p : problems) CHECK(p.message.find(secret) == std::string::npos);

  problems.clear();
  CHECK(!ReadPly("ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\n", &mesh, &problems));
  CHECK(HasProblem(problems, Severity::kError, "end_header"));

  problems.clear();
  CHECK(!ReadPly("ply\nformat ascii 1.0\nbogus " + secret + "\nend_header\n", &mesh, &problems));
  CHECK_EQ(problems[0].line, 3);
  CHECK(problems[0].message.find(secret) == std::string::npos);
}

TEST(PlyTruncatedAndOversizedElementsAreRefused) {
  std::string bin = BinaryPly(true);
  bin.resize(bin.size() - 5);
  MeshData mesh;
  Problems problems;
  CHECK(!ReadPly(bin, &mesh, &problems));

  problems.clear();
  // A header that promises far more vertices than the file can hold must not allocate.
  const std::string huge =
      "ply\nformat binary_little_endian 1.0\nelement vertex 999999999\nproperty float x\n"
      "property float y\nproperty float z\nelement face 0\n"
      "property list uchar int vertex_indices\nend_header\n";
  CHECK(!ReadPly(huge, &mesh, &problems));
  CHECK(HasProblem(problems, Severity::kError, "larger than the file"));
}

TEST(PlyFacePropertiesBecomePerFaceAttributes) {
  // Face properties other than the vertex list are grouped like vertex ones
  // and kept once per face; dropped faces drop their values too.
  const std::string text =
      "ply\nformat ascii 1.0\nelement vertex 3\n"
      "property float x\nproperty float y\nproperty float z\n"
      "element face 4\nproperty list uchar int vertex_indices\n"
      "property float color_0\nproperty float color_1\nproperty float color_2\n"
      "property uchar tint_r\nproperty uchar tint_g\nproperty uchar tint_b\n"
      "property float weight_0\nproperty uchar k_r\nend_header\n"
      "0 0 0\n1 0 0\n0 1 0\n"
      "3 0 1 2  0.1 0.2 0.3  255 0 0  5  1\n"
      "2 0 1    9 9 9  9 9 9  9  9\n"
      "3 0 1 7  8 8 8  8 8 8  8  8\n"
      "3 2 1 0  0.4 0.5 0.6  0 0 255  6  2\n";
  MeshData mesh;
  Problems problems;
  CHECK(ReadPly(text, &mesh, &problems));
  CHECK_EQ(mesh.face_vertex_counts.size(), size_t(2));
  CHECK(!HasProblem(problems, Severity::kWarning, "ignored"));
  CHECK(mesh.attributes.empty());
  CHECK_EQ(mesh.face_attributes.size(), size_t(4));
  if (mesh.face_attributes.size() != 4) return;
  CHECK_EQ(mesh.face_attributes[0].name, std::string("color"));
  CHECK_EQ(mesh.face_attributes[0].components, 3);
  CHECK_EQ(mesh.face_attributes[0].values.size(), size_t(6));
  CHECK_NEAR(mesh.face_attributes[0].values[0], 0.1, 1e-6);
  CHECK_NEAR(mesh.face_attributes[0].values[5], 0.6, 1e-6);  // second kept face
  CHECK_EQ(mesh.face_attributes[1].name, std::string("tint"));
  CHECK_NEAR(mesh.face_attributes[1].values[0], 1, 1e-6);  // 8-bit _r _g _b scaled
  CHECK_NEAR(mesh.face_attributes[1].values[5], 1, 1e-6);
  CHECK_EQ(mesh.face_attributes[2].name, std::string("weight"));
  CHECK_EQ(mesh.face_attributes[2].values.size(), size_t(2));
  CHECK_NEAR(mesh.face_attributes[2].values[1], 6, 0);
  // A lone _r component keeps its full name.
  CHECK_EQ(mesh.face_attributes[3].name, std::string("k_r"));
  CHECK_NEAR(mesh.face_attributes[3].values[1], 2, 0);
}

TEST(PlyDropsDegenerateAndOutOfRangeFacesWithAWarning) {
  const std::string text =
      "ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\n"
      "property float z\nelement face 3\nproperty list uchar int vertex_indices\nend_header\n"
      "0 0 0\n1 0 0\n0 1 0\n3 0 1 2\n2 0 1\n3 0 1 9\n";
  MeshData mesh;
  Problems problems;
  CHECK(ReadPly(text, &mesh, &problems));
  CHECK_EQ(mesh.face_vertex_counts.size(), size_t(1));
  CHECK(HasProblem(problems, Severity::kWarning, "dropped"));
}

TEST(ObjAndStlThroughTheContentDispatcher) {
  const std::string obj = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvn 0 0 1\nf 1/1/1 2/1/1 3/1/1\n";
  MeshData mesh;
  Problems problems;
  CHECK(ReadMeshBytes(obj, "tri.obj", &mesh, &problems));
  CHECK_EQ(mesh.points.size(), size_t(3));
  CHECK_EQ(mesh.uvs.size(), size_t(3));

  const std::string stl = "solid t\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 1 0 0\n"
                          "vertex 0 1 0\nendloop\nendfacet\nendsolid t\n";
  problems.clear();
  CHECK(ReadMeshBytes(stl, "tri.stl", &mesh, &problems));
  CHECK_EQ(mesh.face_vertex_counts.size(), size_t(1));

  problems.clear();
  const std::string bad_obj = "v 0 0 0\nf 1 2 3\n";
  CHECK(!ReadMeshBytes(bad_obj, "bad.obj", &mesh, &problems));
  CHECK(HasError(problems));
}

TEST(GzipWrappedPlyIsReadWhenZlibIsAvailable) {
  static const unsigned char kGz[] = {
      0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x0a, 0x5d, 0x8d, 0xe1, 0x0a, 0xc3,
      0x20, 0x0c, 0x84, 0xff, 0xe7, 0x29, 0xee, 0x09, 0x86, 0xae, 0x0f, 0x54, 0x82, 0x46, 0x1a,
      0xb0, 0x2a, 0xea, 0x46, 0xdd, 0xd3, 0xcf, 0xf5, 0x47, 0x07, 0xe5, 0x20, 0x77, 0x7c, 0x09,
      0xb9, 0x12, 0x07, 0x85, 0x5c, 0x77, 0xee, 0xe0, 0xe6, 0x54, 0x61, 0x1f, 0x86, 0x24, 0xca,
      0x2e, 0xa9, 0xe3, 0x2d, 0xb5, 0xcb, 0x81, 0x85, 0x4a, 0xcd, 0x65, 0xe6, 0x81, 0x10, 0xf3,
      0xbc, 0x3c, 0xee, 0x60, 0xdc, 0xc1, 0xe7, 0xfa, 0x11, 0xd8, 0x09, 0xec, 0x7f, 0x1f, 0xb5,
      0x75, 0xbc, 0xdc, 0xc6, 0x15, 0x7a, 0x55, 0xac, 0x9a, 0xbc, 0x3a, 0x69, 0x24, 0xc9, 0xaf,
      0x9b, 0xb0, 0x97, 0x4a, 0x06, 0x53, 0x64, 0xcf, 0x69, 0x30, 0x9d, 0x16, 0xfc, 0xfc, 0x49,
      0x5f, 0xb1, 0x74, 0x78, 0xf9, 0xb4, 0x00, 0x00, 0x00};
  const std::string gz(reinterpret_cast<const char*>(kGz), sizeof(kGz));
  CHECK(IsGzip(gz));
  CHECK(!IsGzip("plain"));
  MeshData mesh;
  Problems problems;
  if (GzipAvailable()) {
    CHECK(ReadMeshBytes(gz, "scene.ply.gz", &mesh, &problems));
    CHECK_EQ(mesh.points.size(), size_t(3));
    std::string out, error;
    CHECK(!Gunzip(gz.substr(0, 40), 1 << 20, &out, &error));  // truncated
    CHECK(!Gunzip(gz, 10, &out, &error));                     // beyond the limit
  } else {
    CHECK(!ReadMeshBytes(gz, "scene.ply.gz", &mesh, &problems));
    CHECK(HasProblem(problems, Severity::kError, "no zlib"));
  }
}

TEST(SerializedMeshWithAnUnknownVersionIsRefused) {
  const std::string bytes("\x1c\x04\x09\x00 rest", 9);
  MeshData mesh;
  Problems problems;
  CHECK(!ReadMeshBytes(bytes, "shape.serialized", &mesh, &problems));
  CHECK(HasProblem(problems, Severity::kError, "version"));
}

TEST(UnknownBinaryDataIsNotAMesh) {
  std::string bytes(64, '\0');
  bytes[3] = 7;
  MeshData mesh;
  Problems problems;
  CHECK(!ReadMeshBytes(bytes, "noise.bin", &mesh, &problems));
  CHECK(HasProblem(problems, Severity::kError, "not recognised"));
}

TEST(SmoothNormalsAverageWeldedCorners) {
  // Two triangles of a flat quad sharing an edge: one smooth normal.
  MeshData mesh;
  mesh.points = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
  mesh.face_vertex_counts = {3, 3};
  mesh.face_vertex_indices = {0, 1, 2, 0, 2, 3};
  CHECK_EQ(SmoothNormals(&mesh, 30.0), 0);
  CHECK(mesh.normals_per_corner);
  CHECK_EQ(mesh.normals.size(), size_t(6));
  for (const auto& n : mesh.normals) CHECK_NEAR(n[2], 1, 1e-6);
}

TEST(NumbersParseInTheCLocale) {
  double v = 0;
  size_t used = 0;
  CHECK(ParseCNumber("  -1.5e2 rest", &v, &used));
  CHECK_NEAR(v, -150, 1e-9);
  CHECK_EQ(used, size_t(8));
  CHECK(!ParseCNumber("abc", &v, &used));
  CHECK(!ParseCNumber("--1", &v, &used));
}

// The edge cases of both implementations (std::from_chars, and strtod_l on
// Apple targets below macOS 26) give the same results, in any global locale.
void CheckNumberEdgeCases() {
  struct Case {
    const char* text;
    bool ok;
    double value;
    size_t used;
  };
  const double inf = HUGE_VAL;
  const Case cases[] = {
      {"+-1", false, 0, 0},           {"- 1", false, 0, 0},         {"", false, 0, 0},
      {" ", false, 0, 0},             {"+", false, 0, 0},           {".", false, 0, 0},
      {"0x1p3", true, 8, 5},          {"-0x1.8p1", true, -3, 8},    {"0X10", true, 16, 4},
      {"0x", true, 0, 1},             {"0xg", true, 0, 1},          {".5", true, 0.5, 2},
      {"5.", true, 5, 2},             {"1e", true, 1, 1},           {"1e+", true, 1, 1},
      {"1,5", true, 1, 1},            {"1e400", true, inf, 5},      {"-1e400", true, -inf, 6},
      {"0x1p-1074", true, 0x1p-1074, 9},
      // An underflow is the nearest subnormal number or zero, as strtod reads it.
      {"1e-400", true, 0, 6},         {"0x1p-1080", true, 0, 9},    {"0x1p-1075", true, 0, 9},
      {"5e-324", true, 0x1p-1074, 6}, {"4e-320", true, 0x1.fap-1062, 6},
      {"-1e-320", true, -0x1.fap-1064, 7},
      {"inf", true, inf, 3},          {"-infinity", true, -inf, 9},
  };
  for (const Case& c : cases) {
    double v = 0;
    size_t used = 0;
    const bool ok = ParseCNumber(c.text, &v, &used);
    CHECK_EQ(ok, c.ok);
    if (!ok || !c.ok) continue;
    CHECK_EQ(v, c.value);
    CHECK_EQ(std::signbit(v), std::signbit(c.value));
    CHECK_EQ(used, c.used);
  }
  // An underflow to zero keeps the sign.
  double zero = 1;
  size_t zero_used = 0;
  CHECK(ParseCNumber("-1e-400", &zero, &zero_used));
  CHECK_EQ(zero, 0.0);
  CHECK(std::signbit(zero));
  double v = 0;
  size_t used = 0;
  CHECK(ParseCNumber("nan(1)", &v, &used));
  CHECK(std::isnan(v));
  CHECK_EQ(used, size_t(6));
}

TEST(NumberEdgeCases) { CheckNumberEdgeCases(); }

TEST(NumberEdgeCasesInACommaDecimalLocale) {
  const std::string previous = std::setlocale(LC_ALL, nullptr);
  bool set = false;
  for (const char* name : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "fr_FR.utf8", "German_Germany.1252"}) {
    if (std::setlocale(LC_ALL, name)) {
      set = true;
      break;
    }
  }
  if (set) CheckNumberEdgeCases();  // otherwise the host has no such locale
  std::setlocale(LC_ALL, previous.c_str());
}

TEST(ProblemsPolicyDropsOrRefuses) {
  Problems problems;
  CHECK(ReportUnsupported(&problems, ErrorPolicy::kDrop, 7, "element dropped"));
  CHECK(problems[0].dropped);
  CHECK(!HasError(problems));
  CHECK(!ReportUnsupported(&problems, ErrorPolicy::kRefuse, 8, "element refused"));
  CHECK(HasError(problems));
  CHECK_EQ(FormatProblem(problems[0]), std::string("line 7: element dropped"));
  ErrorPolicy policy = ErrorPolicy::kRefuse;
  CHECK(ParseErrorPolicy("DROP", &policy));
  CHECK(policy == ErrorPolicy::kDrop);
  CHECK(ParseErrorPolicy(" refuse ", &policy));
  CHECK(policy == ErrorPolicy::kRefuse);
  // The old spellings and anything else are not values.
  policy = ErrorPolicy::kDrop;
  CHECK(!ParseErrorPolicy("warn", &policy));
  CHECK(!ParseErrorPolicy("error", &policy));
  CHECK(!ParseErrorPolicy("", &policy));
  CHECK(!ParseErrorPolicy("drop refuse", &policy));
  CHECK(policy == ErrorPolicy::kDrop);  // untouched on failure
}

TEST(RefusePolicyTurnsDroppedElementsIntoErrors) {
  Problems problems;
  AddDropped(&problems, 3, "first");
  AddDropped(&problems, 9, "second");
  // Under drop nothing changes.
  CHECK(ApplyErrorPolicy(&problems, ErrorPolicy::kDrop));
  CHECK(!HasError(problems));
  CHECK_EQ(problems.size(), size_t(2));
  // Under refuse a file with no warning still passes.
  Problems clean;
  CHECK(ApplyErrorPolicy(&clean, ErrorPolicy::kRefuse));
  CHECK(clean.empty());
  // Warnings before `first` are left as they are.
  Problems partial;
  AddDropped(&partial, 1, "old");
  CHECK(ApplyErrorPolicy(&partial, ErrorPolicy::kRefuse, 1));
  CHECK(!HasError(partial));
  // A note about settings that are not imported is not refused.
  Problems notes;
  AddWarning(&notes, 2, "the sampler is not imported");
  CHECK(ApplyErrorPolicy(&notes, ErrorPolicy::kRefuse));
  CHECK(!HasError(notes));
  CHECK(notes[0].severity == Severity::kWarning);
  // An informational note is not a problem and is never refused.
  Problems info;
  AddNote(&info, 3, "max_depth is carried over");
  CHECK(ApplyErrorPolicy(&info, ErrorPolicy::kRefuse));
  CHECK(!HasError(info));
  CHECK(info[0].severity == Severity::kNote);
  // Under refuse every dropped element becomes an error, plus one summary
  // error; notes next to them stay warnings.
  AddWarning(&problems, 11, "a note");
  CHECK(!ApplyErrorPolicy(&problems, ErrorPolicy::kRefuse));
  CHECK(HasError(problems));
  CHECK_EQ(problems.size(), size_t(4));
  CHECK(problems[0].severity == Severity::kError);
  CHECK(problems[1].severity == Severity::kError);
  CHECK(problems[2].severity == Severity::kWarning);
  CHECK_EQ(FormatProblem(problems[0]), std::string("line 3: first"));
  CHECK(problems[3].message.find("2 unsupported") != std::string::npos);
}

TEST(NetworkAndDevicePathsAreRefused) {
  CHECK(!NetworkPathRefusal("//server/share/a.ply").empty());
  CHECK(!NetworkPathRefusal("\\\\server\\share\\a.ply").empty());
  CHECK(!NetworkPathRefusal("\\\\?\\C:\\a.ply").empty());
  CHECK(NetworkPathRefusal("scenes/a.ply").empty());
#ifdef _WIN32
  CHECK(!NetworkPathRefusal("C:a.ply").empty());
  CHECK(!NetworkPathRefusal("meshes/CON.ply").empty());
  CHECK(!NetworkPathRefusal("nul").empty());
  CHECK(NetworkPathRefusal("C:/meshes/a.ply").empty());
#endif
}

TEST(ReadLocalFileReadsRegularFilesOnly) {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "usd_scene_import_file_read_test";
  fs::create_directories(dir);
  const fs::path file = dir / "data.bin";
  {
    std::ofstream out(file, std::ios::binary);
    out << "abc";
  }
  std::string bytes, error;
  CHECK(ReadLocalFile(file.generic_u8string(), 100, &bytes, &error));
  CHECK_EQ(bytes, std::string("abc"));
  CHECK(!ReadLocalFile(file.generic_u8string(), 2, &bytes, &error));  // over the limit
  CHECK(!ReadLocalFile(dir.generic_u8string(), 100, &bytes, &error));  // a folder
  CHECK(error.find("folder") != std::string::npos);
  CHECK(!ReadLocalFile((dir / "missing.bin").generic_u8string(), 100, &bytes, &error));
  CHECK(!ReadLocalFile("//server/share/x", 100, &bytes, &error));
  fs::remove_all(dir);
}

int main() { return RUN_ALL_TESTS(); }
