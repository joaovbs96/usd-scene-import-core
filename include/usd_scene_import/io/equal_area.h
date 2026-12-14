// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The equal-area (octahedral) square map of the sphere that pbrt-v4 uses for
// image environment lights, and its resampling into a latitude-longitude
// image. No OpenUSD here.
//
// The square maps to the sphere so that every pixel covers the same solid
// angle; the centre of the square is +z, its corners are -z. Texture
// coordinates are (0, 0) at the top-left pixel. Outside the square the
// octahedral wrap applies: the image is continued by mirroring across the
// edges, which is what keeps the two hemispheres continuous at the borders.

#ifndef USD_SCENE_IMPORT_IO_EQUAL_AREA_H
#define USD_SCENE_IMPORT_IO_EQUAL_AREA_H

#include <string>

#include "usd_scene_import/io/float_image.h"
#include "usd_scene_import/io/math.h"

namespace usd_scene_import {

// The unit square [0, 1]^2 to the unit sphere.
Vec3 EqualAreaSquareToSphere(double u, double v);

// A unit vector to the unit square, the inverse of the above.
void EqualAreaSphereToSquare(const Vec3& d, double* u, double* v);

// The pixel an integer position stands for after the octahedral wrap, for an
// image of `width` x `height` pixels.
void OctahedralPixel(int* x, int* y, int width, int height);

// The direction of the centre of lat-long pixel column `u` and row `v` in
// [0, 1] (v counted from the top), in the convention of UsdLux dome lights
// with +Y up (the OpenEXR lat-long layout): the top row is +Y, the centre
// column (u = 0.5) is +Z and u = 0.25 is +X, so longitude decreases to the
// right.
Vec3 LatLongDirection(double u, double v);

// The inverse: the (u, v) of a unit direction.
void LatLongCoordinates(const Vec3& d, double* u, double* v);

// The width of the lat-long image made from an n x n equal-area map:
// min(4096, max(1024, 2 n)). The height is half of it.
int DefaultLatLongWidth(int n);

// Resamples a square equal-area map into a lat-long image of `out_width` x
// `out_width / 2` pixels: for each lat-long pixel the map is sampled
// bilinearly, with the octahedral wrap at the borders, at the direction of the
// pixel; with `flip_z` at the direction with its z negated (a mirror of the
// map across its xy plane, used to fold a handedness change into the image).
// False and `error` for a map that is empty or not square, or an `out_width`
// that is not even and between 2 and 16384.
bool EqualAreaToLatLong(const FloatImage& map, int out_width, bool flip_z, FloatImage* out,
                        std::string* error);

// What an equal-area map holds, for a light that is scaled by it: the mean RGB
// over all pixels (each covers the same solid angle) and pbrt's illuminance
// sum for the upper hemisphere (+z): the sum over the pixels facing +z of the
// luminance times the cosine, times 2 pi over the pixel count. Both are 0 for an
// empty image.
struct EqualAreaStatistics {
  double mean[3] = {0, 0, 0};
  double upper_illuminance = 0;
};
EqualAreaStatistics ComputeEqualAreaStatistics(const FloatImage& map);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_EQUAL_AREA_H
