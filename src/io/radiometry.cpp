// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/radiometry.h"

#include <algorithm>
#include <cmath>

namespace usd_scene_import {

namespace {

// Piecewise Gaussian lobe of the fit: sigma1 below the peak, sigma2 above.
double Lobe(double lambda, double mu, double sigma1, double sigma2) {
  const double t = (lambda - mu) / (lambda < mu ? sigma1 : sigma2);
  return std::exp(-0.5 * t * t);
}

constexpr int kMinNm = 360;
constexpr int kMaxNm = 830;

// Integrates `spectrum(lambda)` against the matching functions at 1 nm steps.
// `y_integral` receives the integral of the y function, the scale at which a
// flat spectrum of value v gives Y = v.
template <typename Fn>
Xyz Integrate(Fn spectrum, double* y_integral = nullptr) {
  Xyz sum;
  double norm = 0;
  for (int nm = kMinNm; nm <= kMaxNm; ++nm) {
    const double s = spectrum(static_cast<double>(nm));
    const Xyz bar = CieXyzBar(static_cast<double>(nm));
    sum.x += s * bar.x;
    sum.y += s * bar.y;
    sum.z += s * bar.z;
    norm += bar.y;
  }
  if (y_integral) *y_integral = norm;
  return sum;
}

}  // namespace

double SphereRadianceForIntensity(double intensity, double radius) {
  return intensity / (kPi * radius * radius);
}

double ConeSoftness(double beam_degrees, double cutoff_degrees) {
  if (!(cutoff_degrees > 0) || !(beam_degrees < cutoff_degrees)) return 0;
  return std::clamp(1.0 - std::max(0.0, beam_degrees) / cutoff_degrees, 0.0, 1.0);
}

bool EmissionFromRadiance(const Vec3& radiance, double* luminance, Vec3* color) {
  *luminance = 0;
  *color = {0, 0, 0};
  for (double c : radiance)
    if (!std::isfinite(c) || c < 0) return false;
  const double y = Luminance(radiance);
  if (!(y > 0)) return false;
  *luminance = y;
  *color = {radiance[0] / y, radiance[1] / y, radiance[2] / y};
  return true;
}

double Luminance(const Vec3& rgb) {
  return 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
}

bool NormalizeLuminance(Vec3* rgb) {
  const double y = Luminance(*rgb);
  if (!(y > 0) || !std::isfinite(y)) return false;
  for (double& c : *rgb) c /= y;
  return true;
}

bool NormalizeLuminance(Xyz* xyz) {
  if (!(xyz->y > 0) || !std::isfinite(xyz->y)) return false;
  xyz->x /= xyz->y;
  xyz->z /= xyz->y;
  xyz->y = 1;
  return true;
}

Vec3 SrgbToLinear(const Vec3& s) {
  Vec3 out;
  for (size_t i = 0; i < 3; ++i) {
    const double c = s[i];
    out[i] = c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
  }
  return out;
}

Vec3 XyzToLinearSrgb(const Xyz& c) {
  return {3.2404542 * c.x - 1.5371385 * c.y - 0.4985314 * c.z,
          -0.9692660 * c.x + 1.8760108 * c.y + 0.0415560 * c.z,
          0.0556434 * c.x - 0.2040259 * c.y + 1.0572252 * c.z};
}

Vec3 XyzToLinearSrgbClamped(const Xyz& xyz) {
  Vec3 rgb = XyzToLinearSrgb(xyz);
  for (double& c : rgb) c = std::max(0.0, c);
  return rgb;
}

bool XyzFromChromaticity(double x, double y, Xyz* out) {
  if (!(y > 0) || !std::isfinite(x) || !std::isfinite(y)) return false;
  out->x = x / y;
  out->y = 1;
  out->z = (1 - x - y) / y;
  return true;
}

Xyz CieXyzBar(double l) {
  Xyz bar;
  bar.x = 1.056 * Lobe(l, 599.8, 37.9, 31.0) + 0.362 * Lobe(l, 442.0, 16.0, 26.7) -
          0.065 * Lobe(l, 501.1, 20.4, 26.2);
  bar.y = 0.821 * Lobe(l, 568.8, 46.9, 40.5) + 0.286 * Lobe(l, 530.9, 16.3, 31.1);
  bar.z = 1.217 * Lobe(l, 437.0, 11.8, 36.0) + 0.681 * Lobe(l, 459.0, 26.0, 13.8);
  return bar;
}

double PlanckRadiance(double wavelength_nm, double kelvin) {
  // c2 = h c / k_B in metre kelvin; the wavelength in metres.
  constexpr double c2 = 1.4387769e-2;
  const double l = wavelength_nm * 1e-9;
  const double x = c2 / (l * kelvin);
  if (x > 700) return 0;  // exp overflows; the radiance is zero for any use here
  return 1.0 / (std::pow(l, 5) * std::expm1(x));
}

bool BlackbodyXyz(double kelvin, Xyz* out) {
  if (!(kelvin > 0) || !std::isfinite(kelvin)) return false;
  Xyz xyz = Integrate([&](double nm) { return PlanckRadiance(nm, kelvin); });
  if (!NormalizeLuminance(&xyz) || !std::isfinite(xyz.x) || !std::isfinite(xyz.z)) return false;
  *out = xyz;
  return true;
}

bool SpectrumToXyz(const std::vector<double>& w, const std::vector<double>& v, SpectrumEdge edge,
                   Xyz* out) {
  if (w.size() != v.size() || w.empty()) return false;
  if (w.size() < 2 && edge == SpectrumEdge::kZero) return false;
  for (size_t i = 0; i < w.size(); ++i) {
    if (!std::isfinite(w[i]) || !std::isfinite(v[i]) || v[i] < 0) return false;
    if (i > 0 && !(w[i] > w[i - 1])) return false;
  }
  auto sample = [&](double l) {
    if (l <= w.front()) return (l < w.front() && edge == SpectrumEdge::kZero) ? 0.0 : v.front();
    if (l >= w.back()) return (l > w.back() && edge == SpectrumEdge::kZero) ? 0.0 : v.back();
    const size_t i = static_cast<size_t>(std::lower_bound(w.begin(), w.end(), l) - w.begin());
    const double t = (l - w[i - 1]) / (w[i] - w[i - 1]);
    return v[i - 1] + t * (v[i] - v[i - 1]);
  };
  double norm = 0;
  const Xyz sum = Integrate(sample, &norm);
  *out = {sum.x / norm, sum.y / norm, sum.z / norm};
  return true;
}

}  // namespace usd_scene_import
