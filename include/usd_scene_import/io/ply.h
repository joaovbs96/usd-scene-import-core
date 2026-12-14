// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// PLY reader (ASCII, binary little endian and binary big endian): the header
// is validated here, the body is read by the vendored tinyply. No OpenUSD
// here.

#ifndef USD_SCENE_IMPORT_IO_PLY_H
#define USD_SCENE_IMPORT_IO_PLY_H

#include <string_view>

#include "usd_scene_import/io/mesh.h"
#include "usd_scene_import/io/problems.h"

namespace usd_scene_import {

// Reads a PLY file held in `bytes` into `mesh`.
//
// - Vertices: x, y, z; optional nx, ny, nz (normals); u, v, s, t, texture_u,
//   texture_v, texture_s, texture_t (texture coordinates, the first pair
//   found wins); red, green, blue or r, g, b (colours: 8-bit integers are
//   scaled to 0..1, floats are kept; an alpha is not kept).
// - Other scalar vertex properties become `attributes`: consecutive
//   `<prefix>_x/_y/_z/_w`, `_r/_g/_b/_a`, `_0.._3` or `_1.._4` properties
//   form one attribute `<prefix>` of up to four components (the grouping
//   Mitsuba 3 uses; a lone `_x`, `_0` or `_1` component is also named
//   `<prefix>`); any other property is an attribute of one component named
//   as the property. Values are kept as written, except 8-bit
//   `_r/_g/_b/_a` components, which are scaled to 0..1.
// - Faces: the list property `vertex_indices` or `vertex_index`, polygons of
//   any size (3 or more corners). Faces with fewer than 3 corners or an index
//   out of range are dropped with a warning.
// - Other face properties are per-face attributes (`face_attributes`), grouped
//   and scaled as the vertex ones; face list properties other than the vertex
//   list are skipped with a warning.
// - Normals, texture coordinates and colours are stored per face corner.
// - Other elements are skipped. Comments and `obj_info` are ignored.
//
// Returns false with an error in `problems` for a malformed or truncated file.
// Header messages name the element and the line of the header; a body that
// cannot be read is reported without a line. Messages never quote file content.
bool ReadPly(std::string_view bytes, MeshData* mesh, Problems* problems);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_PLY_H
