// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Curves (hair, fibres) laid out the way UsdGeomBasisCurves stores them. No
// OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_CURVES_H
#define USD_SCENE_IMPORT_IO_CURVES_H

#include <array>
#include <string>
#include <vector>

namespace usd_scene_import {

// A batch of open (non-periodic) curves that share a basis.
//
// - kLinear: polylines, at least 2 points per curve.
// - kBspline: uniform cubic B-splines (USD `bspline`): a curve of n points has
//   n - 3 segments and does not pass through its end points; at least 4 points.
// - kBezier: cubic Beziers (USD `bezier`, vstep 3): 3k + 1 points, k >= 1.
// - kCatmullRom: cubic Catmull-Rom splines (USD `catmullRom`): at least 4 points.
//
// Widths are diameters in the curves' own space, one per point ("vertex"
// interpolation: cubic curves interpolate them with the basis, as they do the
// points); empty means none are authored.
struct CurvesData {
  enum class Basis { kLinear, kBspline, kBezier, kCatmullRom };
  Basis basis = Basis::kLinear;
  std::vector<std::array<float, 3>> points;
  std::vector<int> vertex_counts;  // points per curve, in order
  std::vector<float> widths;
};

// True when the counts add up to the number of points, every curve has enough
// points for the basis, the widths (if any) match the points and every value
// is finite. Otherwise false with a message in `error` that never quotes data.
bool ValidateCurves(const CurvesData& curves, std::string* error);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_CURVES_H
