// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Microfacet maths used to map one renderer's surface model onto OpenPBR: GGX
// alpha to OpenPBR roughness and anisotropy, the dielectric Fresnel term and
// OpenPBR's dielectric albedo. No OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_MICROFACET_H
#define USD_SCENE_IMPORT_IO_MICROFACET_H

#include "usd_scene_import/io/math.h"

namespace usd_scene_import {

// OpenPBR's `specular_roughness` r relates to a microfacet alpha by
// alpha = r^2. The roughness is clamped to [0, 1] and so is the alpha.
double AlphaToRoughness(double alpha);
double RoughnessToAlpha(double roughness);

// The GGX alpha that stands in for a Beckmann distribution of alpha
// `alpha_beckmann` (D = exp(-tan^2 / alpha^2) / (pi alpha^2 cos^4)). The two
// shapes cannot be equal: GGX has a lower shoulder and a longer tail. The
// mapping keeps the share of microfacet normals whose slope is below the
// Beckmann alpha: the Beckmann share is 1 - exp(-1) there and GGX holds
// s^2 / (alpha^2 + s^2) of its normals below slope s, which gives
// alpha_ggx = alpha_beckmann / sqrt(e - 1) (about 0.76). The core of the
// highlight then carries the same energy; with the same alpha GGX would be too
// wide in it. Negative values give 0.
double BeckmannToGgxAlpha(double alpha_beckmann);

// GGX roughness along the two tangent directions, as OpenPBR takes it.
struct OpenPbrRoughness {
  double roughness = 0;   // OpenPBR `specular_roughness`: alpha = roughness^2 (quadratic mean)
  double anisotropy = 0;  // OpenPBR `specular_roughness_anisotropy`, 0 to 1
  // The rougher axis is the second tangent (v), but OpenPBR puts the larger
  // alpha along the first (u): the anisotropy then points the wrong way.
  bool swapped_axes = false;
};

// Converts the GGX alphas (alpha_u along the surface tangent, alpha_v along
// the bitangent) to OpenPBR's roughness and anisotropy, with the mapping of
// the OpenPBR specification (MaterialX's open_pbr_anisotropy, not standard
// surface's mx_roughness_anisotropy): alpha_x = r^2 sqrt(2 / (1 + (1 - a)^2))
// and alpha_y = (1 - a) alpha_x, so a = 1 - alpha_y / alpha_x and
// r^4 = (alpha_x^2 + alpha_y^2) / 2 for alpha_x >= alpha_y. Alphas are clamped
// to [0, 1].
OpenPbrRoughness OpenPbrRoughnessFromAlphas(double alpha_u, double alpha_v);

// Unpolarised Fresnel reflectance of a dielectric interface for light arriving
// at the cosine `cos_i`; `eta` is the index of the far side relative to the
// near side (below 1 for light leaving glass). Total internal reflection gives 1.
double DielectricFresnel(double cos_i, double eta);

// Directional albedo of OpenPBR's dielectric specular layer at view cosine `x`,
// as MaterialX renders it (its analytic GGX albedo times the energy
// compensation); 1 minus this is the throughput of a layer on top of a base.
double OpenPbrDielectricDirAlbedo(double x, double eta, double alpha);

// The cosine-weighted hemispherical average of OpenPbrDielectricDirAlbedo
// (the layer's albedo under diffuse illumination).
double OpenPbrDielectricAlbedo(double eta, double alpha);

// Directional albedo of OpenPBR's coat at view cosine `x`, as the OpenPBR
// specification defines it: the GGX reflection of the coat's dielectric
// interface with the exact Fresnel reflectance (DielectricFresnel), times the
// energy compensation OpenPbrDielectricDirAlbedo applies. A smooth coat gives
// the Fresnel reflectance itself. Unlike the analytic fit of
// OpenPbrDielectricDirAlbedo, its Fresnel term follows the IOR at every angle.
// 1 minus this is the throughput of the coat on top of the base.
double OpenPbrCoatDirAlbedo(double x, double eta, double alpha);

// The cosine-weighted hemispherical average of OpenPbrCoatDirAlbedo.
double OpenPbrCoatAlbedo(double eta, double alpha);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_MICROFACET_H
