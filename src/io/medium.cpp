// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/medium.h"

#include <algorithm>
#include <cmath>

namespace usd_scene_import {

namespace {

double NonNegative(double v) { return std::isfinite(v) && v > 0 ? v : 0.0; }

}  // namespace

OpenPbrInteriorMedium InteriorMediumFromCoefficients(const Vec3& sigma_a, const Vec3& sigma_s,
                                                     double g) {
  OpenPbrInteriorMedium m;
  Vec3 sa{}, ss{}, st{};
  double peak = 0;
  for (int i = 0; i < 3; ++i) {
    sa[i] = NonNegative(sigma_a[i]);
    ss[i] = NonNegative(sigma_s[i]);
    st[i] = sa[i] + ss[i];
    peak = std::max(peak, st[i]);
  }
  // A peak that overflows, or is so small that its depth would, is treated as clear.
  if (!(peak > 0) || !std::isfinite(peak) || !std::isfinite(1.0 / peak)) return m;
  m.present = true;
  m.transmission_depth = 1.0 / peak;
  bool scatters = false;
  for (int i = 0; i < 3; ++i) {
    m.transmission_color[i] = std::exp(-st[i] * m.transmission_depth);
    m.transmission_scatter[i] = ss[i] * m.transmission_depth;
    scatters = scatters || m.transmission_scatter[i] > 0;
  }
  if (scatters)
    m.transmission_scatter_anisotropy = std::isfinite(g) ? std::clamp(g, -1.0, 1.0) : 0.0;
  return m;
}

OpenPbrInteriorMedium InteriorMediumFromExtinction(const Vec3& sigma_t, const Vec3& albedo,
                                                   double g) {
  Vec3 sa{}, ss{};
  for (int i = 0; i < 3; ++i) {
    const double t = NonNegative(sigma_t[i]);
    const double a = std::isfinite(albedo[i]) ? std::clamp(albedo[i], 0.0, 1.0) : 0.0;
    ss[i] = a * t;
    sa[i] = t - ss[i];
  }
  return InteriorMediumFromCoefficients(sa, ss, g);
}

void ApplyInteriorMedium(const OpenPbrInteriorMedium& medium, SurfaceSpec* surface) {
  if (!medium.present) return;
  surface->SetColor("transmission_color", medium.transmission_color);
  surface->SetFloat("transmission_depth", medium.transmission_depth);
  const Vec3& s = medium.transmission_scatter;
  if (s[0] > 0 || s[1] > 0 || s[2] > 0) {
    surface->SetColor("transmission_scatter", s);
    if (medium.transmission_scatter_anisotropy != 0)
      surface->SetFloat("transmission_scatter_anisotropy", medium.transmission_scatter_anisotropy);
  }
}

}  // namespace usd_scene_import
