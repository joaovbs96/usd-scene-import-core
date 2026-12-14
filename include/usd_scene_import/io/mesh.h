// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The polygon mesh the readers produce, laid out the way UsdGeomMesh stores
// it, and the STL (binary and ASCII) and Wavefront OBJ readers. No OpenUSD
// here.

#ifndef USD_SCENE_IMPORT_IO_MESH_H
#define USD_SCENE_IMPORT_IO_MESH_H

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace usd_scene_import {

// A per-vertex value the file carries besides positions, normals, texture
// coordinates and colours: `components` floats (1 to 4) per face corner.
struct MeshAttribute {
  std::string name;  // as the file names it, without a component suffix
  int components = 1;
  std::vector<float> values;  // components * (number of face corners)
};

struct MeshData {
  std::vector<std::array<float, 3>> points;
  std::vector<int> face_vertex_counts;
  std::vector<int> face_vertex_indices;
  // Normals: one per face ("uniform") or one per face corner ("faceVarying");
  // empty when the file has none.
  std::vector<std::array<float, 3>> normals;
  bool normals_per_corner = false;
  // Set by SmoothNormals: the normals the file had, in the layout they had
  // (empty when the file had none or the normals were not recomputed).
  std::vector<std::array<float, 3>> file_normals;
  bool file_normals_per_corner = false;
  // Texture coordinates, one per face corner; empty when the file has none.
  std::vector<std::array<float, 2>> uvs;
  // Vertex colours (linear RGB as written), one per face corner; empty when
  // the file has none. Set by the PLY and .serialized readers.
  std::vector<std::array<float, 3>> corner_colors;
  // Other per-vertex values of the file (PLY properties the reader does not
  // interpret), one per face corner.
  std::vector<MeshAttribute> attributes;
  // Per-face values of the file (PLY face properties other than the vertex
  // list), one per face: `values` holds components * (number of faces).
  std::vector<MeshAttribute> face_attributes;

  // OBJ only: the `mtllib` file names as written (relative to the OBJ file)
  // and, per face, the name given by the last `usemtl` before it ("" when
  // none was given).
  std::vector<std::string> material_libraries;
  std::vector<std::string> face_materials;

  std::array<float, 3> min{0, 0, 0}, max{0, 0, 0};
  void ComputeExtent();
};

// Reads an STL file held in `bytes`. Binary and ASCII are told apart by
// content, not by the "solid" keyword alone. Equal vertices are merged;
// per-face normals are recomputed from the triangle winding (the normals
// stored in STL files are often wrong). Returns false and sets `error` on
// malformed input.
bool ReadStl(std::string_view bytes, MeshData* mesh, std::string* error);

// Reads a Wavefront OBJ file, parsed by the vendored tinyobjloader. Supports
// v, vt, vn and f (polygons, negative indices, v, v/vt, v//vn, v/vt/vn); all
// groups and objects become one mesh, polygons are kept as written. `mtllib`
// and `usemtl` are recorded (material_libraries, face_materials; names end at
// white space, and one `mtllib` may list several files); reading the MTL
// files is the caller's job. Texture V is kept as written (OBJ and USD both
// put the origin at the bottom left). A malformed `v` line or a value outside
// the float range is an error; tinyobjloader reads nan, and missing or
// malformed `vn` and `vt` values, as 0. Errors never quote file text.
bool ReadObj(std::string_view text, MeshData* mesh, std::string* error);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_MESH_H
