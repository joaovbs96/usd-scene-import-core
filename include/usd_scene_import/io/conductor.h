// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Conductors: the Fresnel reflectance of a complex index of refraction and
// the OpenPBR inputs that reproduce it, and a table of named metals (no
// OpenUSD).
//
// OpenPBR describes a metal by its reflectance at normal incidence F0
// (`base_color`) and an edge tint (`specular_color`) that scales the Schlick
// value at cos = 1/7 to the real Fresnel value there (the "F82" model). The
// tint cannot exceed 1; where the real value is above Schlick's, F0 is fitted
// to the hemispherical albedo instead (ConductorOpenPbrInputs).

#ifndef USD_SCENE_IMPORT_IO_CONDUCTOR_H
#define USD_SCENE_IMPORT_IO_CONDUCTOR_H

#include <string_view>

#include "usd_scene_import/io/math.h"

namespace usd_scene_import {

struct ComplexIor {
  Vec3 eta{1, 1, 1};  // real part per RGB channel
  Vec3 k{0, 0, 0};    // imaginary part (absorption)
};

// Reflectance at normal incidence, ((n-1)^2 + k^2) / ((n+1)^2 + k^2), per channel.
Vec3 ConductorF0(const ComplexIor& ior);

// Unpolarised Fresnel reflectance of one channel at cosine `cos_i` against a
// vacuum (eta and k are relative to the outside medium).
double ConductorFresnel(double cos_i, double eta, double k);

// OpenPBR's F82 tint: the exact Fresnel value at cos = 1/7 divided by
// Schlick's value there, clamped to [0, 1].
Vec3 ConductorF82Tint(const ComplexIor& ior);

// The hemispherical albedo of a smooth conductor of one channel: the
// cosine-weighted mean of its unpolarised Fresnel reflectance,
// 2 * integral of F(mu) mu dmu over [0, 1]. It is what the conductor reflects
// under uniform light.
double ConductorAlbedo(double eta, double k);

// The F0 whose Schlick curve has hemispherical albedo `albedo`
// (F0 + (1 - F0) / 21 = albedo), clamped to [lower, 1].
double SchlickF0ForAlbedo(double albedo, double lower);

// The OpenPBR metal inputs for a conductor whose Fresnel reflectance is
// scaled per channel by `scale` at every angle (Mitsuba's
// `specular_reflectance`, pbrt's `reflectance` mix-ins).
// `base_color` alone cannot do it: it sets F0 but the reflectance still rises
// to 1 at grazing angles. `specular_weight` scales the whole curve, so the
// mean of `scale` goes there, the colour left over scales F0, and the edge
// tint is solved so the curve is exact at cos = 1/7. In a channel where that
// tint would exceed 1 (the blue of Au, Ag, CuZn; an index below 1 with a small
// k, which reflects almost totally beyond a critical angle), the tint is 1 and
// F0 is fitted so that the curve's albedo is the exact albedo times the
// channel's share of `scale` (SchlickF0ForAlbedo): the F82 model cannot raise
// the edge above Schlick's curve, and the albedo is what renders under broad
// light. F0 is then not exact at normal incidence.
struct ConductorInputs {
  Vec3 base_color{1, 1, 1};
  Vec3 specular_color{1, 1, 1};
  double specular_weight = 1;
};
ConductorInputs ConductorOpenPbrInputs(const ComplexIor& ior, const Vec3& scale);

// The extinction coefficient of a conductor of index 1 whose normal-incidence
// reflectance is `reflectance` (clamped to [0, 1)): k = 2 sqrt(r) / sqrt(1 - r).
Vec3 ExtinctionFromReflectance(const Vec3& reflectance);

// Looks up a metal by its exact, case-sensitive name in the table (see
// conductor.cpp); k is clamped to be non-negative. False for any other text.
bool FindNamedMetal(std::string_view name, ComplexIor* out);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_CONDUCTOR_H
