// Copyright 2025-2026 João Vítor Silva
// Portions derived from pbrt-v4: pbrt is Copyright(c) 1998-2020 Matt Pharr,
// Wenzel Jakob, and Greg Humphreys.
// SPDX-License-Identifier: Apache-2.0
//
// The mapping and the wrap follow pbrt-v4 (Apache 2.0): EqualAreaSquareToSphere
// and EqualAreaSphereToSquare in util/math.cpp, which come from Clarberg's
// "Fast Equal-Area Mapping of the (Hemi)Sphere using SIMD", and the octahedral
// branch of RemapPixelCoords in util/image.h. The inverse uses std::atan where
// pbrt uses a polynomial fit of atan(x) * 2 / pi.

#include "usd_scene_import/io/equal_area.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace usd_scene_import {

Vec3 EqualAreaSquareToSphere(double px, double py) {
  const double u = 2 * px - 1, v = 2 * py - 1;
  const double up = std::fabs(u), vp = std::fabs(v);
  const double signed_distance = 1 - (up + vp);
  const double d = std::fabs(signed_distance);
  const double r = 1 - d;
  const double phi = (r == 0 ? 1 : (vp - up) / r + 1) * kPi / 4;
  const double z = std::copysign(1 - r * r, signed_distance);
  const double cos_phi = std::copysign(std::cos(phi), u);
  const double sin_phi = std::copysign(std::sin(phi), v);
  const double s = r * std::sqrt(std::max(0.0, 2 - r * r));
  return {cos_phi * s, sin_phi * s, z};
}

void EqualAreaSphereToSquare(const Vec3& d, double* out_u, double* out_v) {
  const double x = std::fabs(d[0]), y = std::fabs(d[1]), z = std::fabs(d[2]);
  const double r = std::sqrt(std::max(0.0, 1 - z));
  const double a = std::max(x, y);
  const double b = a == 0 ? 0 : std::min(x, y) / a;
  double phi = std::atan(b) * 2 / kPi;
  if (x < y) phi = 1 - phi;
  double v = phi * r;
  double u = r - v;
  if (d[2] < 0) {
    // Southern hemisphere: mirror across the square's anti-diagonal.
    const double t = u;
    u = 1 - v;
    v = 1 - t;
  }
  u = std::copysign(u, d[0]);
  v = std::copysign(v, d[1]);
  *out_u = 0.5 * (u + 1);
  *out_v = 0.5 * (v + 1);
}

void OctahedralPixel(int* px, int* py, int w, int h) {
  int x = *px, y = *py;
  if (x < 0) {
    x = -x;
    y = h - 1 - y;
  } else if (x >= w) {
    x = 2 * w - 1 - x;
    y = h - 1 - y;
  }
  if (y < 0) {
    x = w - 1 - x;
    y = -y;
  } else if (y >= h) {
    x = w - 1 - x;
    y = 2 * h - 1 - y;
  }
  // A single wrap can still land outside for positions far past the border
  // (and for one-pixel-wide images): clamp.
  *px = std::clamp(x, 0, w - 1);
  *py = std::clamp(y, 0, h - 1);
}

Vec3 LatLongDirection(double u, double v) {
  const double phi = u * 2 * kPi;  // longitude is pi - phi
  const double theta = v * kPi;    // from the +Y pole
  const double s = std::sin(theta);
  return {std::sin(phi) * s, std::cos(theta), -std::cos(phi) * s};
}

void LatLongCoordinates(const Vec3& d, double* u, double* v) {
  const double len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
  const double y = len > 0 ? std::clamp(d[1] / len, -1.0, 1.0) : 1.0;
  *v = std::acos(y) / kPi;
  double phi = std::atan2(d[0], -d[2]);  // sin(phi) ~ x, -cos(phi) ~ z
  if (phi < 0) phi += 2 * kPi;
  *u = phi / (2 * kPi);
}

int DefaultLatLongWidth(int n) {
  const long wanted = 2L * n;
  return static_cast<int>(std::min(4096L, std::max(1024L, wanted)));
}

bool EqualAreaToLatLong(const FloatImage& map, int out_width, bool flip_z, FloatImage* out,
                        std::string* error) {
  if (map.width < 1 || map.width != map.height ||
      map.rgb.size() != map.PixelCount() * 3) {
    *error = "the equal-area map must be a non-empty square image";
    return false;
  }
  if (out_width < 2 || out_width > 16384 || out_width % 2 != 0) {
    *error = "the lat-long width must be even and between 2 and 16384";
    return false;
  }
  const int n = map.width;
  const int W = out_width, H = out_width / 2;
  FloatImage result;
  result.width = W;
  result.height = H;
  result.rgb.assign(static_cast<size_t>(W) * H * 3, 0.0f);

  std::vector<double> sin_phi(static_cast<size_t>(W)), cos_phi(static_cast<size_t>(W));
  for (int i = 0; i < W; ++i) {
    const double phi = (i + 0.5) / W * 2 * kPi;
    sin_phi[static_cast<size_t>(i)] = std::sin(phi);
    cos_phi[static_cast<size_t>(i)] = std::cos(phi);
  }
  const double z_sign = flip_z ? -1.0 : 1.0;
  for (int j = 0; j < H; ++j) {
    const double theta = (j + 0.5) / H * kPi;
    const double st = std::sin(theta), ct = std::cos(theta);
    for (int i = 0; i < W; ++i) {
      const Vec3 d = {sin_phi[static_cast<size_t>(i)] * st, ct,
                      z_sign * -cos_phi[static_cast<size_t>(i)] * st};
      double s, t;
      EqualAreaSphereToSquare(d, &s, &t);
      const double fx = s * n - 0.5, fy = t * n - 0.5;
      const double flx = std::floor(fx), fly = std::floor(fy);
      const double ax = fx - flx, ay = fy - fly;
      const int x0 = static_cast<int>(flx), y0 = static_cast<int>(fly);
      const float* taps[4];
      const int dx[4] = {0, 1, 0, 1}, dy[4] = {0, 0, 1, 1};
      for (int k = 0; k < 4; ++k) {
        int tx = x0 + dx[k], ty = y0 + dy[k];
        OctahedralPixel(&tx, &ty, n, n);
        taps[k] = map.Pixel(tx, ty);
      }
      float* dst = result.Pixel(i, j);
      for (int c = 0; c < 3; ++c) {
        const double top = taps[0][c] * (1 - ax) + taps[1][c] * ax;
        const double bottom = taps[2][c] * (1 - ax) + taps[3][c] * ax;
        dst[c] = static_cast<float>(top * (1 - ay) + bottom * ay);
      }
    }
  }
  *out = std::move(result);
  return true;
}

EqualAreaStatistics ComputeEqualAreaStatistics(const FloatImage& map) {
  EqualAreaStatistics stats;
  const size_t count = map.PixelCount();
  if (count == 0 || map.rgb.size() != count * 3) return stats;
  double sum[3] = {0, 0, 0};
  double illuminance = 0;
  for (int y = 0; y < map.height; ++y) {
    const double v = (y + 0.5) / map.height;
    for (int x = 0; x < map.width; ++x) {
      const float* c = map.Pixel(x, y);
      for (int k = 0; k < 3; ++k) sum[k] += c[k];
      const double u = (x + 0.5) / map.width;
      const Vec3 dir = EqualAreaSquareToSphere(u, v);
      if (dir[2] > 0) illuminance += (0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]) * dir[2];
    }
  }
  for (int k = 0; k < 3; ++k) stats.mean[k] = std::max(0.0, sum[k] / static_cast<double>(count));
  // pbrt-v4's own constant: 2 pi over the pixel count, not 4 pi.
  stats.upper_illuminance = illuminance * 2 * kPi / static_cast<double>(count);
  return stats;
}

}  // namespace usd_scene_import
