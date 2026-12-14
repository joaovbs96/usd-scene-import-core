// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Measured (tabulated) BSDFs of the RGL material database (Dupuy and Jakob
// 2018, "An Adaptive Parameterization for Efficient Material Acquisition and
// Rendering"), the files pbrt-v4's `measured` material and Mitsuba 3's
// `measured` plugin read. A file is a Mitsuba tensor file holding the
// microfacet distribution (`ndf`), the incident elevations (`theta_i`), the
// wavelengths and the reflectance (`spectra`) on a grid over the warped sample
// space of each incident direction. OpenPBR has no tabulated BSDF, so a file is
// reduced to one fitted OpenPBR lobe. No OpenUSD here.
//
// The reduction: the albedo spectrum per incident elevation is the mean of
// the `spectra` grid (the warped sample space's density cancels the cosine
// and the sampling density); it is taken at normal incidence and weighted by
// D65. The NDF, normalised to a unit projected integral, gives GGX alpha from
// its peak, D(0) = 1 / (pi alpha^2), and specular_roughness = sqrt(alpha).
// Alpha >= 0.4 is a diffuse lobe; a narrower distribution is a dielectric
// (base = (A - 0.04) / 0.96) when the albedo rises toward grazing, otherwise a
// metal (base = A). Colour shifts with angle, flakes, diffuse tails and the
// measured grazing behaviour are not kept.

#ifndef USD_SCENE_IMPORT_IO_MEASURED_BSDF_H
#define USD_SCENE_IMPORT_IO_MEASURED_BSDF_H

#include <string>
#include <string_view>
#include <vector>

#include "usd_scene_import/io/math.h"
#include "usd_scene_import/io/surface_spec.h"

namespace usd_scene_import {

// The numbers of a tabulated BSDF the reduction uses.
struct MeasuredBsdfSummary {
  std::vector<double> wavelengths;  // nm, increasing
  // The directional albedo spectrum per incident elevation (`theta_i`,
  // radians): the mean of the reflectance grid over the sample space and over
  // the incident azimuths.
  std::vector<double> theta_i;
  std::vector<std::vector<double>> albedo;  // [theta_i][wavelength]
  // GGX alpha with the peak density of the tabulated NDF, normalised so that
  // the integral of D cos(theta) over the hemisphere is 1: D(0) = 1 / (pi alpha^2).
  double alpha = 1;
};

// Reads the tensor file `bytes`. False with `error` set for a file that is not
// a tensor file, misses `theta_i`, `wavelengths`, `spectra` or `ndf`, or has
// tables of unexpected shapes or types (32- and 64-bit floats are read).
bool SummarizeMeasuredBsdf(std::string_view bytes, MeasuredBsdfSummary* out, std::string* error);

// The OpenPBR lobe a summary is reduced to.
struct MeasuredBsdfLobe {
  enum class Kind { kDiffuse, kDielectric, kMetal };
  Kind kind = Kind::kDiffuse;
  Vec3 albedo{0, 0, 0};      // at normal incidence, linear Rec. 709, in [0, 1]
  Vec3 base_color{0, 0, 0};  // OpenPBR base_color
  double alpha = 1;          // GGX alpha of the peak, clamped to [0, 1]
};

// Distributions as wide as GGX alpha 0.4 or wider are diffuse.
constexpr double kMeasuredBsdfDiffuseAlpha = 0.4;
// Normal-incidence reflectance of a dielectric's specular layer (index 1.5).
constexpr double kMeasuredBsdfDielectricF0 = 0.04;

MeasuredBsdfLobe FitMeasuredBsdfLobe(const MeasuredBsdfSummary& summary);

// OpenPBR inputs of a lobe: base_color, and specular_weight 0 (diffuse),
// specular_roughness (dielectric) or base_metalness 1 and specular_roughness
// (metal).
SurfaceSpec MeasuredBsdfSpec(const MeasuredBsdfLobe& lobe);

// SummarizeMeasuredBsdf, FitMeasuredBsdfLobe and MeasuredBsdfSpec in one call.
bool MeasuredBsdfToOpenPbr(std::string_view bytes, SurfaceSpec* spec, std::string* error,
                           MeasuredBsdfLobe* lobe = nullptr);

// The note a plugin reports for a converted measured material.
extern const char kMeasuredBsdfNote[];

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_MEASURED_BSDF_H
