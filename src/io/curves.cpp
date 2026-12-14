// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/curves.h"

#include <cmath>
#include <cstddef>

namespace usd_scene_import {

bool ValidateCurves(const CurvesData& curves, std::string* error) {
  if (curves.vertex_counts.empty()) {
    *error = "there are no curves";
    return false;
  }
  size_t total = 0;
  for (int n : curves.vertex_counts) {
    bool ok = false;
    switch (curves.basis) {
      case CurvesData::Basis::kLinear: ok = n >= 2; break;
      case CurvesData::Basis::kBspline:
      case CurvesData::Basis::kCatmullRom: ok = n >= 4; break;
      case CurvesData::Basis::kBezier: ok = n >= 4 && (n - 1) % 3 == 0; break;
    }
    if (!ok) {
      *error = "a curve has too few control points for its basis";
      return false;
    }
    total += static_cast<size_t>(n);
  }
  if (total != curves.points.size()) {
    *error = "the curve point counts do not add up to the number of points";
    return false;
  }
  if (!curves.widths.empty() && curves.widths.size() != curves.points.size()) {
    *error = "the number of widths is not the number of points";
    return false;
  }
  for (const auto& p : curves.points)
    for (float c : p)
      if (!std::isfinite(c)) {
        *error = "a curve point is not finite";
        return false;
      }
  for (float w : curves.widths)
    if (!std::isfinite(w) || w < 0) {
      *error = "a curve width is negative or not finite";
      return false;
    }
  return true;
}

}  // namespace usd_scene_import
