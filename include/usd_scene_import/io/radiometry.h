// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Radiometry and colour of light: the conversions that turn a renderer's
// light description into UsdLux values, and the colour of spectra. No
// OpenUSD here (usd/lights.h authors the prims, usd/emission.h the emissive
// material).
//
// UsdLux with `normalize` false defines a light by its radiance L =
// color * intensity * 2^exposure. The conversions below target that
// definition, so a value means the same in any renderer that follows the
// schema. Units: radiance is power per unit projected area and solid angle,
// radiant intensity is power per solid angle, irradiance is power per unit
// area facing a distant light.
//
// The CIE 1931 colour matching functions are the multi-lobe Gaussian fit of
// Wyman, Sloan and Shirley (2013), within about 1 % of the CIE tables over
// the visible range: the colour of a spectrum is good to a few thousandths in
// xy, not to the precision of the tables.

#ifndef USD_SCENE_IMPORT_IO_RADIOMETRY_H
#define USD_SCENE_IMPORT_IO_RADIOMETRY_H

#include <vector>

#include "usd_scene_import/io/math.h"

namespace usd_scene_import {

// --- Light quantities --------------------------------------------------------

// Radiance of a sphere light of `radius` that has radiant intensity
// `intensity`. A sphere light of radius r and radiance L has radiant
// intensity I = L * pi * r^2 along any direction, so a point light of
// intensity I is a small sphere of radiance I / (pi r^2); authored with
// `treatAsPoint`, renderers that support point lights drop the radius and
// keep I. The radius of the stand-in sphere is the caller's choice.
double SphereRadianceForIntensity(double intensity, double radius);

// `shaping:cone:softness` that makes UsdLux's falloff span the angles from
// `beam_degrees` (full intensity) to `cutoff_degrees` (black). 0 when the
// beam is not narrower than the cutoff.
double ConeSoftness(double beam_degrees, double cutoff_degrees);

// Emission as OpenPBR takes it: `emission_luminance` (nits, a scalar) times
// `emission_color`. The colour has luminance 1, so the scalar is the
// luminance of the emitted radiance. False (and zero outputs) for black,
// negative or non-finite radiance.
bool EmissionFromRadiance(const Vec3& radiance, double* luminance, Vec3* color);

// --- Colour ------------------------------------------------------------------

struct Xyz {
  double x = 0, y = 0, z = 0;
};

// Rec. 709 luminance of linear RGB.
double Luminance(const Vec3& rgb);

// Scales a colour to luminance 1, for formats that scale the light separately
// from its colour. False (and the colour unchanged) when the luminance is not
// positive and finite. The RGB form uses Rec. 709 luminance, whose rounded
// coefficients differ from the Y that the XYZ form uses by about 1e-5 in
// relative terms; which one a format uses, and whether before or after
// clamping to the gamut, is the caller's choice.
bool NormalizeLuminance(Vec3* rgb);
bool NormalizeLuminance(Xyz* xyz);

// The sRGB transfer function's inverse, per channel.
Vec3 SrgbToLinear(const Vec3& srgb);

// Linear Rec. 709 RGB (D65) of an XYZ colour.
Vec3 XyzToLinearSrgb(const Xyz& xyz);

// The same, with negative channels (colours outside the gamut) set to 0.
// This changes the luminance of such a colour: call NormalizeLuminance after
// it when the colour must have luminance 1.
Vec3 XyzToLinearSrgbClamped(const Xyz& xyz);

// XYZ with Y = 1 of a chromaticity (x, y). False when y <= 0 or not finite.
bool XyzFromChromaticity(double x, double y, Xyz* out);

// CIE 1931 2-degree colour matching functions at a wavelength in nanometres.
Xyz CieXyzBar(double wavelength_nm);

// Planck's law, spectral radiance up to a constant factor (not normalised),
// for a wavelength in nanometres and a temperature in kelvin.
double PlanckRadiance(double wavelength_nm, double kelvin);

// XYZ with Y = 1 of a blackbody radiator. False for a temperature that is not
// finite and positive, or too low to emit visible light in double precision.
// The temperature range a format accepts is the caller's to check.
bool BlackbodyXyz(double kelvin, Xyz* out);

// What a sampled spectrum is outside its first and last wavelength.
enum class SpectrumEdge {
  kZero,  // no emission (a spectrum that is defined only where it is sampled)
  kHold,  // the first and last values continue
};

// XYZ of a piecewise linear spectrum given as wavelengths in nm (strictly
// increasing) and values, scaled so that a flat spectrum of value v has Y = v.
// For a colour of luminance 1, convert and call NormalizeLuminance. No
// chromatic adaptation, as for an emitter seen by a sensor. False for mismatched sizes, unsorted
// wavelengths, a negative or non-finite value, or fewer than two samples
// (one with kHold).
bool SpectrumToXyz(const std::vector<double>& wavelengths, const std::vector<double>& values,
                   SpectrumEdge edge, Xyz* out);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_RADIOMETRY_H
