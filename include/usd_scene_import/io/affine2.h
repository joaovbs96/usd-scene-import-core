// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// 2D maps of texture coordinates, the maps the surface description
// (io/surface_spec.h) applies before an image or checkerboard lookup. No
// OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_AFFINE2_H
#define USD_SCENE_IMPORT_IO_AFFINE2_H

#include "usd_scene_import/io/math.h"

namespace usd_scene_import {

// A 2D affine map of texture coordinates: u' = a u + c v + e, v' = b u + d v + f.
struct Affine2 {
  double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
};

bool IsIdentity(const Affine2& m);
// (u, v) -> (scale_u u + offset_u, scale_v v + offset_v).
Affine2 ScaleOffset(double scale_u, double scale_v, double offset_u, double offset_v);
// The map that applies `inner` first, then `outer`.
Affine2 Compose(const Affine2& outer, const Affine2& inner);
// The u and v rows of a 4x4 matrix (rows 0 and 1, columns 0, 1 and 3) as a 2D map.
Affine2 AffineFromMat4(const Mat4& m);
// (u, v) -> (u, 1 - v): the change between a coordinate system whose v = 0 is
// the top row of an image and one whose v = 0 is the bottom row.
Affine2 FlipV();

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_AFFINE2_H
