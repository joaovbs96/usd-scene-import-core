// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Smooth reflectance spectra for RGB colours, the way spectral renderers
// (pbrt-v4 among them) turn an RGB reflectance into a spectrum: a sigmoid of a
// quadratic in the wavelength whose colour under the D65 illuminant is the RGB
// value. Needed where a model multiplies a reflectance with itself (layered
// materials): the products of the spectrum are not the products of the RGB
// channels. No OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_SPECTRUM_UPLIFT_H
#define USD_SCENE_IMPORT_IO_SPECTRUM_UPLIFT_H

#include <functional>

#include "usd_scene_import/io/math.h"

namespace usd_scene_import {

// s(l) = sigmoid(c0 t^2 + c1 t + c2) with t = (l - 380 nm) / 400 nm, in (0, 1).
struct SigmoidSpectrum {
  double c0 = 0, c1 = 0, c2 = 0;
  double operator()(double wavelength_nm) const;
};

// Linear Rec. 709 colour of a reflectance spectrum under D65, scaled so that a
// reflectance of 1 gives (1, 1, 1). Integrated over 380 to 780 nm with the CIE
// matching functions of CieXyzBar. Channels may be negative for a spectrum
// outside the Rec. 709 gamut.
Vec3 ReflectanceToLinearSrgb(const std::function<double(double)>& reflectance);

// Fits the sigmoid spectrum whose colour under D65 is `rgb` (linear Rec. 709,
// each channel in [0, 1]) with damped Gauss-Newton steps. False, with the best
// spectrum found in `out`, when the colour is not reached within 1e-3 per
// channel (colours at the edge of what a reflectance can be, or out of range).
bool FitSigmoidSpectrum(const Vec3& rgb, SigmoidSpectrum* out);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_SPECTRUM_UPLIFT_H
