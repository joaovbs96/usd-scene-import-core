// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The sigmoid-polynomial form and the idea of fitting it to an RGB colour
// under the D65 illuminant are those of Jakob and Hanika, "A Low-Dimensional
// Function Space for Efficient Spectral Upsampling" (2019), used by pbrt-v4.
// This fits one colour on demand instead of reading a precomputed table.

#include "usd_scene_import/io/spectrum_uplift.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "usd_scene_import/io/radiometry.h"

namespace usd_scene_import {

namespace {

constexpr double kFirst = 380, kLast = 780, kStep = 5;

// CIE standard illuminant D65, relative power every 10 nm from 380 to 780 nm.
constexpr double kD65[41] = {
    49.9755, 54.6482, 82.7549, 91.4860, 93.4318, 86.6823, 104.865, 117.008, 117.812, 114.861,
    115.923, 108.811, 109.354, 107.802, 104.790, 107.689, 104.405, 104.046, 100.000, 96.3342,
    95.7880, 88.6856, 90.0062, 89.5991, 87.6987, 83.2886, 83.6992, 80.0268, 80.2146, 82.2778,
    78.2842, 69.7213, 71.6091, 74.3490, 61.6040, 69.8856, 75.0870, 63.5927, 46.4182, 66.8054,
    63.3828};

double D65(double nm) {
  const double x = (nm - kFirst) / 10;
  const int i = std::min(39, std::max(0, static_cast<int>(std::floor(x))));
  const double f = x - i;
  return kD65[i] * (1 - f) + kD65[i + 1] * f;
}

double Sigmoid(double x) {
  if (std::isinf(x)) return x > 0 ? 1 : 0;
  return 0.5 + x / (2 * std::sqrt(1 + x * x));
}

// Sample table shared by every evaluation: wavelength, D65 times the matching
// functions, and the colour of a reflectance of 1 (the normalisation).
struct Table {
  static constexpr int kCount = static_cast<int>((kLast - kFirst) / kStep) + 1;
  std::array<double, kCount> nm;
  std::array<Vec3, kCount> weight;  // linear Rec. 709 weight of each sample
  Vec3 white{};
  Table() {
    double y_sum = 0;
    for (int i = 0; i < kCount; ++i) {
      nm[i] = kFirst + kStep * i;
      const Xyz bar = CieXyzBar(nm[i]);
      const double d = D65(nm[i]);
      y_sum += d * bar.y;
      // Linear in XYZ, so the matrix is applied to each sample's weight.
      weight[i] = XyzToLinearSrgb({d * bar.x, d * bar.y, d * bar.z});
    }
    for (int i = 0; i < kCount; ++i)
      for (int k = 0; k < 3; ++k) {
        weight[i][k] /= y_sum;
        white[k] += weight[i][k];
      }
    for (int i = 0; i < kCount; ++i)
      for (int k = 0; k < 3; ++k) weight[i][k] /= white[k];
  }
};

const Table& GetTable() {
  static const Table table;
  return table;
}

Vec3 ColourOf(const SigmoidSpectrum& s) {
  const Table& t = GetTable();
  Vec3 rgb{};
  for (int i = 0; i < Table::kCount; ++i) {
    const double v = s(t.nm[i]);
    for (int k = 0; k < 3; ++k) rgb[k] += v * t.weight[i][k];
  }
  return rgb;
}

// Solves the 3 x 3 system A x = b (Gaussian elimination with pivoting).
bool Solve3(double a[3][4], double x[3]) {
  for (int c = 0; c < 3; ++c) {
    int p = c;
    for (int r = c + 1; r < 3; ++r)
      if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
    if (std::fabs(a[p][c]) < 1e-300) return false;
    for (int k = 0; k < 4; ++k) std::swap(a[c][k], a[p][k]);
    for (int r = c + 1; r < 3; ++r) {
      const double f = a[r][c] / a[c][c];
      for (int k = c; k < 4; ++k) a[r][k] -= f * a[c][k];
    }
  }
  for (int r = 2; r >= 0; --r) {
    double s = a[r][3];
    for (int k = r + 1; k < 3; ++k) s -= a[r][k] * x[k];
    x[r] = s / a[r][r];
  }
  return true;
}

}  // namespace

double SigmoidSpectrum::operator()(double wavelength_nm) const {
  const double t = (wavelength_nm - 380) / 400;
  return Sigmoid((c0 * t + c1) * t + c2);
}

Vec3 ReflectanceToLinearSrgb(const std::function<double(double)>& reflectance) {
  const Table& t = GetTable();
  Vec3 rgb{};
  for (int i = 0; i < Table::kCount; ++i) {
    const double v = reflectance(t.nm[i]);
    for (int k = 0; k < 3; ++k) rgb[k] += v * t.weight[i][k];
  }
  return rgb;
}

bool FitSigmoidSpectrum(const Vec3& rgb, SigmoidSpectrum* out) {
  // Levenberg-Marquardt on the three channel errors, finite-difference Jacobian.
  double c[3] = {0, 0, 0};
  double lambda = 1e-3;
  auto residual = [&](const double p[3], double r[3]) {
    const Vec3 v = ColourOf({p[0], p[1], p[2]});
    for (int k = 0; k < 3; ++k) r[k] = v[k] - rgb[k];
  };
  auto norm2 = [](const double r[3]) { return r[0] * r[0] + r[1] * r[1] + r[2] * r[2]; };
  double r[3];
  residual(c, r);
  for (int iter = 0; iter < 500 && norm2(r) > 1e-16; ++iter) {
    double jac[3][3];
    for (int j = 0; j < 3; ++j) {
      double p[3] = {c[0], c[1], c[2]}, r2[3];
      const double h = 1e-5 * std::max(1.0, std::fabs(c[j]));
      p[j] += h;
      residual(p, r2);
      for (int k = 0; k < 3; ++k) jac[k][j] = (r2[k] - r[k]) / h;
    }
    double a[3][4];
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) {
        a[i][j] = 0;
        for (int k = 0; k < 3; ++k) a[i][j] += jac[k][i] * jac[k][j];
      }
      a[i][i] += lambda;
      a[i][3] = 0;
      for (int k = 0; k < 3; ++k) a[i][3] -= jac[k][i] * r[k];
    }
    double step[3];
    if (!Solve3(a, step)) {
      lambda *= 10;
      continue;
    }
    const double p[3] = {c[0] + step[0], c[1] + step[1], c[2] + step[2]};
    double r2[3];
    residual(p, r2);
    if (norm2(r2) < norm2(r)) {
      for (int k = 0; k < 3; ++k) c[k] = p[k], r[k] = r2[k];
      lambda = std::max(lambda * 0.3, 1e-12);
    } else {
      lambda *= 5;
      if (lambda > 1e12) break;
    }
  }
  *out = {c[0], c[1], c[2]};
  return std::fabs(r[0]) < 1e-3 && std::fabs(r[1]) < 1e-3 && std::fabs(r[2]) < 1e-3;
}

}  // namespace usd_scene_import
