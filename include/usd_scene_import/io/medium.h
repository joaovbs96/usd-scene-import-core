// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// A homogeneous participating medium inside a dielectric, as OpenPBR's
// transmission volume. No OpenUSD here.
//
// OpenPBR defines the interior medium of a transmissive surface with
// `transmission_color` T, `transmission_depth` d, `transmission_scatter` S and
// `transmission_scatter_anisotropy` g (Henyey-Greenstein):
//
//   extinction  mu_t = -ln(T) / d
//   scattering  mu_s = S / d
//   absorption  mu_a = mu_t - mu_s
//
// (OpenPBR specification, "Transmission"). Renderers give the medium as
// coefficients per unit length instead; this inverts the relation. The depth is
// a free choice: d = 1 / max(sigma_t) keeps T in [1/e, 1] and S in [0, 1] and
// gives back the coefficients exactly (up to float precision).
//
// Units: the coefficients are per scene unit, so the depth is written in scene
// units. OpenPBR says a length without unit metadata is in centimetres; hosts
// commonly read it in scene units, which is what is authored here.

#ifndef USD_SCENE_IMPORT_IO_MEDIUM_H
#define USD_SCENE_IMPORT_IO_MEDIUM_H

#include "usd_scene_import/io/math.h"
#include "usd_scene_import/io/surface_spec.h"

namespace usd_scene_import {

// The OpenPBR inputs of an interior medium.
struct OpenPbrInteriorMedium {
  // False when the medium has no extinction in any channel (a clear
  // interior): nothing is authored then.
  bool present = false;
  Vec3 transmission_color{1, 1, 1};
  double transmission_depth = 0;  // scene units
  Vec3 transmission_scatter{0, 0, 0};
  double transmission_scatter_anisotropy = 0;
};

// From absorption and scattering coefficients (per scene unit, linear RGB)
// and the Henyey-Greenstein asymmetry `g`. Negative or non-finite
// coefficients count as 0; `g` is clamped to [-1, 1].
OpenPbrInteriorMedium InteriorMediumFromCoefficients(const Vec3& sigma_a, const Vec3& sigma_s,
                                                     double g);

// From the extinction coefficient (per scene unit) and the single-scattering
// albedo (clamped to [0, 1]): sigma_s = albedo sigma_t, sigma_a = sigma_t -
// sigma_s.
OpenPbrInteriorMedium InteriorMediumFromExtinction(const Vec3& sigma_t, const Vec3& albedo,
                                                   double g);

// Sets transmission_color and transmission_depth on `surface`, and
// transmission_scatter and transmission_scatter_anisotropy when the medium
// scatters. A medium that is not `present` changes nothing. The caller keeps
// transmission_weight (the medium only matters where light is transmitted).
void ApplyInteriorMedium(const OpenPbrInteriorMedium& medium, SurfaceSpec* surface);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_MEDIUM_H
