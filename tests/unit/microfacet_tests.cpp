// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Roughness conversions between microfacet alphas and OpenPBR, the dielectric Fresnel term and OpenPBR's dielectric albedo (no OpenUSD).

#include <cmath>

#include "test_support.h"
#include "usd_scene_import/io/microfacet.h"

using namespace usd_scene_import;

TEST(AlphaAndRoughnessAreSquareRootsOfEachOther) {
  // OpenPBR: alpha = roughness^2.
  CHECK_NEAR(AlphaToRoughness(0.01), 0.1, 1e-12);
  CHECK_NEAR(AlphaToRoughness(0.25), 0.5, 1e-12);
  CHECK_NEAR(AlphaToRoughness(0), 0, 0);
  CHECK_NEAR(AlphaToRoughness(4), 1, 0);  // clamped
  CHECK_NEAR(AlphaToRoughness(-1), 0, 0);
  CHECK_NEAR(RoughnessToAlpha(0.5), 0.25, 1e-12);
  CHECK_NEAR(RoughnessToAlpha(AlphaToRoughness(0.09)), 0.09, 1e-12);
}

TEST(IsotropicAlphaGivesRoughnessAsItsSquareRoot) {
  // MaterialX: alpha = roughness^2, so alpha 0.04 is roughness 0.2.
  const OpenPbrRoughness r = OpenPbrRoughnessFromAlphas(0.04, 0.04);
  CHECK_NEAR(r.roughness, 0.2, 1e-12);
  CHECK_NEAR(r.anisotropy, 0.0, 1e-12);
  CHECK(!r.swapped_axes);
}

// OpenPBR's mapping (MaterialX's open_pbr_anisotropy node).
static void OpenPbrAlphas(const OpenPbrRoughness& r, double* ax, double* ay) {
  const double b = 1 - r.anisotropy;
  *ax = r.roughness * r.roughness * std::sqrt(2 / (1 + b * b));
  *ay = b * *ax;
}

TEST(AnisotropicAlphasRoundTripThroughOpenPbrsFormula) {
  // alpha_x = r^2 sqrt(2 / (1 + (1 - a)^2)), alpha_y = (1 - a) alpha_x.
  const OpenPbrRoughness r = OpenPbrRoughnessFromAlphas(0.4, 0.1);
  double ax, ay;
  OpenPbrAlphas(r, &ax, &ay);
  CHECK_NEAR(ax, 0.4, 1e-12);
  CHECK_NEAR(ay, 0.1, 1e-12);
  CHECK_NEAR(r.anisotropy, 0.75, 1e-12);
  CHECK_NEAR(r.roughness, std::pow((0.16 + 0.01) / 2, 0.25), 1e-12);
  // pbrt's anisotropic gold (alpha 0.447 / 0.224) keeps both alphas.
  OpenPbrAlphas(OpenPbrRoughnessFromAlphas(0.447, 0.224), &ax, &ay);
  CHECK_NEAR(ax, 0.447, 1e-12);
  CHECK_NEAR(ay, 0.224, 1e-12);
  CHECK(!r.swapped_axes);
  // A rougher v axis gives the same numbers and is flagged.
  const OpenPbrRoughness s = OpenPbrRoughnessFromAlphas(0.1, 0.4);
  CHECK_NEAR(s.roughness, r.roughness, 1e-12);
  CHECK_NEAR(s.anisotropy, r.anisotropy, 1e-12);
  CHECK(s.swapped_axes);
}

TEST(AlphaEdgeCases) {
  CHECK_NEAR(OpenPbrRoughnessFromAlphas(0, 0).roughness, 0.0, 1e-12);
  CHECK_NEAR(OpenPbrRoughnessFromAlphas(0, 0).anisotropy, 0.0, 1e-12);
  // One axis smooth: full anisotropy, the other axis keeps its alpha.
  const OpenPbrRoughness smooth_v = OpenPbrRoughnessFromAlphas(1, 0);
  CHECK_NEAR(smooth_v.anisotropy, 1.0, 1e-12);
  double ax, ay;
  OpenPbrAlphas(smooth_v, &ax, &ay);
  CHECK_NEAR(ax, 1.0, 1e-12);
  CHECK_NEAR(ay, 0.0, 1e-12);
  // Alphas above 1 are clamped.
  CHECK_NEAR(OpenPbrRoughnessFromAlphas(4, 4).roughness, 1.0, 1e-12);
}

TEST(DielectricFresnelLimits) {
  CHECK_NEAR(DielectricFresnel(1, 1.5), 0.04, 1e-12);
  CHECK_NEAR(DielectricFresnel(0, 1.5), 1.0, 1e-12);
  // Light inside glass beyond the critical angle (asin(1 / 1.5) = 41.8 degrees).
  CHECK_NEAR(DielectricFresnel(0.5, 1 / 1.5), 1.0, 1e-12);
  // The same value from both sides at normal incidence.
  CHECK_NEAR(DielectricFresnel(1, 1 / 1.5), 0.04, 1e-12);
}

TEST(DielectricAlbedoIsTheCosineAverageOfTheDirectionalAlbedo) {
  // A smooth interface of index 1.5 reflects about 4% at normal incidence and more
  // at grazing angles; the diffuse albedo lies between and rises with the alpha
  // only slightly. The directional albedo itself stays in [0, 1].
  for (double x : {0.05, 0.3, 0.7, 1.0}) {
    const double d = OpenPbrDielectricDirAlbedo(x, 1.5, 0.2);
    CHECK(d >= 0 && d <= 1);
  }
  const double hemi = OpenPbrDielectricAlbedo(1.5, 0.2);
  CHECK(hemi > OpenPbrDielectricDirAlbedo(1.0, 1.5, 0.2));
  CHECK(hemi < OpenPbrDielectricDirAlbedo(0.05, 1.5, 0.2));
  // The same average evaluated by hand.
  double sum = 0;
  for (int i = 0; i < 1000; ++i) {
    const double mu = (i + 0.5) / 1000;
    sum += OpenPbrDielectricDirAlbedo(mu, 1.5, 0.2) * 2 * mu;
  }
  CHECK_NEAR(hemi, sum / 1000, 1e-4);
}

TEST(BeckmannMapsToAGgxWithTheSameShareOfNormalsBelowTheAlphaSlope) {
  CHECK_EQ(BeckmannToGgxAlpha(0), 0.0);
  CHECK_EQ(BeckmannToGgxAlpha(-1), 0.0);
  for (double a : {0.01, 0.1, 0.25, 0.6}) {
    const double g = BeckmannToGgxAlpha(a);
    CHECK(g < a);
    // Share of normals with slope below s: Beckmann 1 - exp(-s^2 / a^2), GGX
    // s^2 / (g^2 + s^2). At s = a they agree.
    const double beckmann = 1 - std::exp(-1.0);
    const double ggx = a * a / (g * g + a * a);
    CHECK_NEAR(ggx, beckmann, 1e-12);
  }
  // Linear in alpha.
  CHECK_NEAR(BeckmannToGgxAlpha(0.2), 2 * BeckmannToGgxAlpha(0.1), 1e-15);
  CHECK_NEAR(BeckmannToGgxAlpha(1.0), 0.7629, 1e-4);
}

TEST(CoatAlbedoFollowsTheFresnelReflectanceOfItsIor) {
  // A smooth coat reflects the Fresnel reflectance itself.
  CHECK_NEAR(OpenPbrCoatDirAlbedo(0.3, 1.5, 0), DielectricFresnel(0.3, 1.5), 1e-15);
  double fresnel_average = 0;
  const int n = 4096;
  for (int i = 0; i < n; ++i) {
    const double mu = (i + 0.5) / n;
    fresnel_average += DielectricFresnel(mu, 1.01) * 2 * mu / n;
  }
  CHECK_NEAR(OpenPbrCoatAlbedo(1.01, 0), fresnel_average, 1e-4);
  CHECK(OpenPbrCoatAlbedo(1.01, 0) < 0.004);
  // MaterialX's analytic fit ignores most of the IOR: 0.048 at IOR 1.01.
  CHECK(OpenPbrDielectricAlbedo(1.01, 0) > 0.04);
  // At IOR 1.5 the coat reflects about 0.092 on average, the fit 0.086.
  CHECK_NEAR(OpenPbrCoatAlbedo(1.5, 0), 0.0918, 5e-4);
  // A slightly rough coat stays near the smooth one, and roughness lowers the
  // grazing reflection the hemisphere averages over.
  CHECK_NEAR(OpenPbrCoatAlbedo(1.5, 0.01), OpenPbrCoatAlbedo(1.5, 0), 2e-3);
  CHECK(OpenPbrCoatAlbedo(1.5, 0.3) < OpenPbrCoatAlbedo(1.5, 0.1));
  CHECK(OpenPbrCoatAlbedo(1.5, 0.3) > 0.04);
  CHECK(OpenPbrCoatAlbedo(1.01, 0.3) < 0.002);
  // Head-on a rough coat reflects a little less than F0 (0.04): shadowing
  // and microfacets that reflect away from the mirror direction.
  CHECK(OpenPbrCoatDirAlbedo(1, 1.5, 0.3) < 0.04);
  CHECK(OpenPbrCoatDirAlbedo(1, 1.5, 0.3) > 0.033);
}

int main() { return RUN_ALL_TESTS(); }
