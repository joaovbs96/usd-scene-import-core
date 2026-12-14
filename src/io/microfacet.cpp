// Copyright 2025-2026 João Vítor Silva
// Portions derived from MaterialX: Copyright Contributors to the MaterialX
// Project.
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/microfacet.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <utility>

namespace usd_scene_import {

OpenPbrRoughness OpenPbrRoughnessFromAlphas(double alpha_u, double alpha_v) {
  alpha_u = std::clamp(alpha_u, 0.0, 1.0);
  alpha_v = std::clamp(alpha_v, 0.0, 1.0);
  OpenPbrRoughness out;
  out.swapped_axes = alpha_v > alpha_u;
  const double hi = std::max(alpha_u, alpha_v), lo = std::min(alpha_u, alpha_v);
  // OpenPBR: alpha_x = r^2 sqrt(2 / (1 + (1 - a)^2)) and alpha_y = (1 - a) alpha_x.
  out.anisotropy = hi > 0 ? 1 - lo / hi : 0.0;
  out.roughness = std::sqrt(std::sqrt(0.5 * (hi * hi + lo * lo)));
  return out;
}

double DielectricFresnel(double cos_i, double eta) {
  cos_i = std::clamp(cos_i, 0.0, 1.0);
  const double g2 = eta * eta + cos_i * cos_i - 1;
  if (g2 < 0) return 1;
  const double g = std::sqrt(g2);
  const double a = (g - cos_i) / (g + cos_i);
  const double b = ((g + cos_i) * cos_i - 1) / ((g - cos_i) * cos_i + 1);
  return 0.5 * a * a * (1 + b * b);
}

double BeckmannToGgxAlpha(double alpha_beckmann) {
  if (!(alpha_beckmann > 0)) return 0;
  return alpha_beckmann / std::sqrt(std::exp(1.0) - 1.0);
}

double AlphaToRoughness(double alpha) { return std::sqrt(std::clamp(alpha, 0.0, 1.0)); }

double RoughnessToAlpha(double roughness) {
  const double r = std::clamp(roughness, 0.0, 1.0);
  return r * r;
}

namespace {

// The polynomial fit of the directional albedo of a GGX dielectric in view
// cosine and alpha that MaterialX uses (mx_ggx_dir_albedo_analytic in
// libraries/pbrlib/genglsl/lib/mx_microfacet_specular.glsl).
const double kGgxAlbedoFit[4][9] = {
    {0.1003, -0.6303, 9.748, -2.038, 29.34, -8.245, -26.44, 19.99, -5.448},
    {0.9345, -2.323, 2.229, -3.748, 1.424, -0.7684, 1.436, 0.2913, 0.6286},
    {1, -1.765, 8.263, 11.53, 28.96, -7.507, -36.11, 15.86, 33.37},
    {1, 0.2281, 15.94, -55.83, 13.08, 41.26, 54.9, 300.2, -285.1},
};

// The fit's scale `a` of F0 and bias `b` (F90's weight) at view cosine x.
void GgxAlbedoTerms(double x, double alpha, double* a, double* b) {
  const double y = std::min(1.0, std::max(alpha, 1e-8)), y2 = y * y, x2 = x * x;
  double r[4];
  for (int i = 0; i < 4; ++i) {
    const double* c = kGgxAlbedoFit[i];
    r[i] = c[0] + c[1] * x + c[2] * y + c[3] * x * y + c[4] * x2 + c[5] * y2 + c[6] * x2 * y +
           c[7] * x * y2 + c[8] * x2 * y2;
  }
  *a = std::clamp(r[0] / r[2], 0.0, 1.0);
  *b = std::clamp(r[1] / r[3], 0.0, 1.0);
}

}  // namespace

double OpenPbrDielectricDirAlbedo(double x, double eta, double alpha) {
  const double f0 = std::pow((eta - 1) / (eta + 1), 2);
  double a, b;
  GgxAlbedoTerms(x, alpha, &a, &b);
  const double ab = a + b;
  if (ab <= 0) return 0;
  return (f0 * a + b) * (1 + DielectricFresnel(x, eta) * (1 - ab) / ab);
}

namespace {

// The analytic fit's albedo of a GGX lobe whose Fresnel term is 1 (a + b of
// OpenPbrDielectricDirAlbedo), for its energy compensation.
double GgxUnitAlbedo(double x, double alpha) {
  double a, b;
  GgxAlbedoTerms(x, alpha, &a, &b);
  return a + b;
}

double SmithLambda(double cos_t, double alpha) {
  const double c2 = std::max(cos_t * cos_t, 1e-12);
  return 0.5 * (-1 + std::sqrt(1 + alpha * alpha * (1 - c2) / c2));
}

// Single-scattering albedo of a GGX reflection lobe with the exact Fresnel
// reflectance, at view cosine x: a midpoint rule over the visible-normal
// sampling of the view (Heitz 2018), each sample weighted by F(o.h) G1(i).
double GgxFresnelAlbedo(double x, double eta, double alpha) {
  x = std::clamp(x, 1e-4, 1.0);
  const double ox = std::sqrt(1 - x * x), oz = x;
  double vx = alpha * ox, vz = oz;
  const double vl = std::sqrt(vx * vx + vz * vz);
  vx /= vl;
  vz /= vl;
  // Frame around the stretched view (vx, 0, vz): T1 = (0, 1, 0), T2 = vh x T1.
  const double t2x = -vz, t2z = vx;
  const int n = 64;
  const double lambda_o = SmithLambda(x, alpha);
  double sum = 0;
  for (int a = 0; a < n; ++a) {
    for (int b = 0; b < n; ++b) {
      const double u1 = (a + 0.5) / n, u2 = (b + 0.5) / n;
      const double r = std::sqrt(u1), phi = 2 * 3.14159265358979323846 * u2;
      const double p1 = r * std::cos(phi);
      const double s = 0.5 * (1 + vz);
      const double p2 = (1 - s) * std::sqrt(std::max(0.0, 1 - p1 * p1)) + s * r * std::sin(phi);
      const double pz = std::sqrt(std::max(0.0, 1 - p1 * p1 - p2 * p2));
      // The visible normal in the stretched space, unstretched to the microfacet normal.
      const double nx = p2 * t2x + pz * vx, ny = p1, nz = p2 * t2z + pz * vz;
      double hx = alpha * nx, hy = alpha * ny, hz = std::max(1e-7, nz);
      const double hl = std::sqrt(hx * hx + hy * hy + hz * hz);
      hx /= hl;
      hy /= hl;
      hz /= hl;
      const double oh = ox * hx + oz * hz;
      const double iz = 2 * oh * hz - oz;
      if (iz <= 0 || oh <= 0) continue;
      const double g1 = (1 + lambda_o) / (1 + lambda_o + SmithLambda(iz, alpha));
      sum += DielectricFresnel(oh, eta) * g1;
    }
  }
  return sum / (n * n);
}

}  // namespace

double OpenPbrCoatDirAlbedo(double x, double eta, double alpha) {
  if (alpha < 1e-4) return DielectricFresnel(x, eta);
  const double ab = GgxUnitAlbedo(x, alpha);
  if (ab <= 0) return 0;
  return GgxFresnelAlbedo(x, eta, alpha) * (1 + DielectricFresnel(x, eta) * (1 - ab) / ab);
}

double OpenPbrCoatAlbedo(double eta, double alpha) {
  static std::mutex mutex;
  static std::map<std::pair<double, double>, double> cache;
  const auto key = std::make_pair(eta, alpha);
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (auto it = cache.find(key); it != cache.end()) return it->second;
  }
  const int n = alpha < 1e-4 ? 512 : 64;
  double sum = 0;
  for (int i = 0; i < n; ++i) {
    const double mu = (i + 0.5) / n;
    sum += OpenPbrCoatDirAlbedo(mu, eta, alpha) * 2 * mu;
  }
  const double value = sum / n;
  std::lock_guard<std::mutex> lock(mutex);
  cache[key] = value;
  return value;
}

double OpenPbrDielectricAlbedo(double eta, double alpha) {
  const int n = 512;
  double sum = 0;
  for (int i = 0; i < n; ++i) {
    const double mu = (i + 0.5) / n;
    sum += OpenPbrDielectricDirAlbedo(mu, eta, alpha) * 2 * mu;
  }
  return sum / n;
}

}  // namespace usd_scene_import
