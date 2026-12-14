// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Recomputed mesh normals with an angle threshold (the `meshSmoothAngle`
// format argument). No OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_NORMALS_H
#define USD_SCENE_IMPORT_IO_NORMALS_H

#include "usd_scene_import/io/mesh.h"

namespace usd_scene_import {

// Replaces the normals of `mesh` by one normal per face corner, computed
// from the geometry:
//
// - Positions are welded by value (exact equality of the three floats, -0
//   equal to 0), so a vertex that the file split to give each face its own
//   normal counts as one position.
// - A face has the normal of its winding (Newell's method, so polygons with
//   more than three corners work), turned round when it points against the
//   file's normals at its corners, which say which side is outside (some
//   meshes have faces wound against their neighbours). A face whose normal
//   cannot be computed (zero area, not finite) is ignored by the others; its
//   own corners get the normal the file had for them when it was a unit
//   vector, else +Z.
// - At a corner, the normals of the faces around the welded position are
//   averaged when the face normal is within `angle_degrees` of the normal of
//   this corner's face (the corner's own face always counts). Each face is
//   weighted by its interior angle at the position, so the result does not
//   depend on how a surface is cut into triangles or on the size of the
//   faces (area weights would let one large face dominate a fan). Edges
//   sharper than the angle stay hard.
//
// The mesh must be consistent, as the readers return it: the counts add up to
// the indices and every index is a point. `angle_degrees` must be in
// (0, 180]. The normals the file had are moved to `file_normals` (with
// `file_normals_per_corner`), so nothing is lost; the mesh then has
// `normals_per_corner` true. Returns the number of faces that were ignored as
// degenerate; `reoriented` (optional) receives the number of faces that were
// turned round by the file's normals.
int SmoothNormals(MeshData* mesh, double angle_degrees, int* reoriented = nullptr);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_NORMALS_H
