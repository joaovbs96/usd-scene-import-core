// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Conductor Fresnel, the F82 tint, the reflectance scale and the metal table (no OpenUSD).

#include <cmath>

#include "test_support.h"
#include "usd_scene_import/io/conductor.h"
#include "usd_scene_import/io/microfacet.h"

using namespace usd_scene_import;

#define CHECK_VEC3(a, b, eps)                    do {                                             for (int i_ = 0; i_ < 3; ++i_) CHECK_NEAR((a)[i_], (b)[i_], eps);   } while (0)

TEST(ConductorF0IsTheNormalIncidenceFresnel) {
  // A dielectric of index 1.5: (0.5 / 2.5)^2 = 0.04.
  ComplexIor glass;
  glass.eta = {1.5, 1.5, 1.5};
  glass.k = {0, 0, 0};
  CHECK_NEAR(ConductorF0(glass)[0], 0.04, 1e-12);
  // The exact Fresnel at cos = 1 is the same number.
  CHECK_NEAR(ConductorFresnel(1.0, 1.5, 0), 0.04, 1e-12);
  CHECK_NEAR(ConductorFresnel(1.0, 0.2004376970, 3.9129485033),
             ConductorF0({{0.2004376970, 0.2004376970, 0.2004376970},
                          {3.9129485033, 3.9129485033, 3.9129485033}})[0],
             1e-12);
  // Copper's red: ((0.2004 - 1)^2 + 3.9129^2) / ((0.2004 + 1)^2 + 3.9129^2) = 0.9521.
  ComplexIor cu;
  CHECK(FindNamedMetal("Cu", &cu));
  CHECK_NEAR(ConductorF0(cu)[0], 0.9521, 1e-3);
}

TEST(ConductorFresnelGoesToOneAtGrazingIncidence) {
  CHECK_NEAR(ConductorFresnel(1e-6, 0.2, 3.9), 1.0, 1e-4);
  CHECK_NEAR(ConductorFresnel(1e-6, 1.5, 0.0), 1.0, 1e-4);
}

TEST(ConductorF0OfAMirrorIsOne) {
  ComplexIor mirror;
  mirror.eta = {0, 0, 0};
  mirror.k = {50, 50, 50};
  CHECK_NEAR(ConductorF0(mirror)[1], 1.0, 1e-3);
}

TEST(ConductorFresnelHasTheKnownLimits) {
  const double eta = 0.2, k = 3.9;
  ComplexIor ior;
  ior.eta = {eta, eta, eta};
  ior.k = {k, k, k};
  const double f0 = ConductorF0(ior)[0];
  CHECK_NEAR(ConductorFresnel(1.0, eta, k), f0, 1e-9);  // normal incidence is F0
  CHECK_NEAR(ConductorFresnel(0.0, eta, k), 1.0, 1e-9);  // grazing incidence reflects all
  // Reflectance is above F0 close to grazing incidence.
  CHECK(ConductorFresnel(0.05, eta, k) > f0);
}

TEST(ConductorFresnelWithoutAbsorptionIsTheDielectricOne) {
  for (double c : {0.9, 0.5, 0.2, 0.05})
    CHECK_NEAR(ConductorFresnel(c, 1.5, 0.0), DielectricFresnel(c, 1.5), 1e-9);
}

TEST(ReflectanceToExtinctionGivesBackTheReflectance) {
  // A conductor `reflectance` r as eta = 1 and k = 2 sqrt(r) / sqrt(1 - r), whose
  // normal-incidence reflectance is r.
  const Vec3 r{0.9, 0.5, 0.1};
  ComplexIor ior;
  ior.k = ExtinctionFromReflectance(r);
  const Vec3 f0 = ConductorF0(ior);
  for (size_t i = 0; i < 3; ++i) CHECK_NEAR(f0[i], r[i], 1e-9);
}

TEST(F82TintIsTheExactToSchlickRatioAtOneSeventh) {
  ComplexIor cu;
  CHECK(FindNamedMetal("Cu", &cu));
  const Vec3 tint = ConductorF82Tint(cu);
  const Vec3 f0 = ConductorF0(cu);
  const double mu = 1.0 / 7.0;
  for (int i = 0; i < 3; ++i) {
    const double schlick = f0[i] + (1 - f0[i]) * std::pow(1 - mu, 5);
    CHECK_NEAR(tint[i] * schlick, ConductorFresnel(mu, cu.eta[i], cu.k[i]), 1e-12);
    CHECK(tint[i] >= 0 && tint[i] <= 1);
  }
  // A perfect-ish mirror (huge k) is Schlick-like with a tint close to 1.
  ComplexIor mirror;
  mirror.eta = {1, 1, 1};
  mirror.k = {1000, 1000, 1000};
  CHECK_NEAR(ConductorF82Tint(mirror)[0], 1.0, 1e-3);
}

TEST(ReflectanceScaleGoesToSpecularWeightSoGrazingAnglesAreScaledToo) {
  ComplexIor cu;
  CHECK(FindNamedMetal("Cu", &cu));
  // Grey scale 0.3: the weight is 0.3, F0 and the tint are the unscaled ones.
  const ConductorInputs grey = ConductorOpenPbrInputs(cu, {0.3, 0.3, 0.3});
  CHECK_NEAR(grey.specular_weight, 0.3, 1e-12);
  CHECK_VEC3(grey.base_color, ConductorF0(cu), 1e-12);
  CHECK_VEC3(grey.specular_color, ConductorF82Tint(cu), 1e-9);
  // No scale: the plain F0 / F82 pair with weight 1.
  const ConductorInputs plain = ConductorOpenPbrInputs(cu, {1, 1, 1});
  CHECK_NEAR(plain.specular_weight, 1, 0);
  CHECK_VEC3(plain.base_color, ConductorF0(cu), 1e-12);
  // A coloured scale: the weight is the mean and weight * F0' reproduces scale * F0
  // where the scaled tint stays at most 1, so the normal-incidence reflectance is
  // exact. Blue (scale 0.7 over a weight of 0.4) would need a tint above 1: there
  // the curve's albedo is the scaled exact albedo.
  const Vec3 scale{0.2, 0.3, 0.7};
  const ConductorInputs c = ConductorOpenPbrInputs(cu, scale);
  CHECK_NEAR(c.specular_weight, 0.4, 1e-12);
  const Vec3 f0 = ConductorF0(cu);
  for (int i = 0; i < 2; ++i) CHECK_NEAR(c.specular_weight * c.base_color[i], scale[i] * f0[i], 1e-12);
  CHECK_NEAR(c.specular_color[2], 1, 0);
  CHECK_NEAR(c.specular_weight * (c.base_color[2] + (1 - c.base_color[2]) / 21),
             scale[2] * ConductorAlbedo(cu.eta[2], cu.k[2]), 1e-12);
  // A zero scale reflects nothing.
  CHECK_NEAR(ConductorOpenPbrInputs(cu, {0, 0, 0}).specular_weight, 0, 0);
}

TEST(ConductorAlbedoIsTheCosineWeightedFresnel) {
  // A mirror reflects everything; a dielectric of index 1.5 reflects about
  // 9.2% of uniform light.
  CHECK_NEAR(ConductorAlbedo(1, 1e4), 1.0, 1e-3);
  CHECK_NEAR(ConductorAlbedo(1.5, 0), 0.0918, 5e-4);
  // F0 + (1 - F0) / 21 inverts to F0 = (21 A - 1) / 20, clamped below.
  CHECK_NEAR(SchlickF0ForAlbedo(0.5, 0), 0.475, 1e-12);
  CHECK_NEAR(SchlickF0ForAlbedo(0.01, 0.2), 0.2, 0);
  CHECK_NEAR(SchlickF0ForAlbedo(2, 0), 1, 0);
}

TEST(ConductorWhoseEdgeTintWouldExceedOneMatchesTheAlbedo) {
  // eta 0.24873, k 0.3074 (Mitsuba's polarisation tutorial metal): F0 0.398,
  // but the reflectance is above 0.9 beyond about 60 degrees and the tint
  // would be 1.39. The tint is 1 and F0 gives the exact albedo, 0.658 (the
  // exact F0 would give 0.427).
  const double eta = 0.24873, k = 0.30740;
  const ComplexIor low{{eta, eta, eta}, {k, k, k}};
  const double albedo = ConductorAlbedo(eta, k);
  CHECK_NEAR(albedo, 0.65774, 2e-4);
  const ConductorInputs in = ConductorOpenPbrInputs(low, {1, 1, 1});
  CHECK_NEAR(in.specular_color[0], 1, 0);
  CHECK_NEAR(in.base_color[0] + (1 - in.base_color[0]) / 21, albedo, 1e-12);
  CHECK_NEAR(in.base_color[0], 0.6406, 2e-4);
  // A scale still goes to specular_weight and scales the albedo matched.
  const ConductorInputs half = ConductorOpenPbrInputs(low, {0.5, 0.5, 0.5});
  CHECK_NEAR(half.specular_weight, 0.5, 1e-12);
  CHECK_NEAR(half.base_color[0], in.base_color[0], 1e-12);
  // Gold: red and green keep the exact F0 and tint; blue's tint would exceed 1.
  ComplexIor au;
  CHECK(FindNamedMetal("Au", &au));
  const ConductorInputs gold = ConductorOpenPbrInputs(au, {1, 1, 1});
  const Vec3 f0 = ConductorF0(au), tint = ConductorF82Tint(au);
  for (int i = 0; i < 2; ++i) {
    CHECK_NEAR(gold.base_color[i], f0[i], 1e-12);
    CHECK_NEAR(gold.specular_color[i], tint[i], 1e-12);
  }
  CHECK(gold.base_color[2] > f0[2]);
  CHECK_NEAR(gold.base_color[2] + (1 - gold.base_color[2]) / 21, ConductorAlbedo(au.eta[2], au.k[2]),
             1e-12);
}

TEST(NamedMetalsComeFromTheTable) {
  ComplexIor m;
  CHECK(FindNamedMetal("Au", &m));
  CHECK_NEAR(m.eta[0], 0.1431189557, 1e-9);
  CHECK_NEAR(m.k[2], 1.6032152899, 1e-9);
  CHECK(FindNamedMetal("V", &m));
  CHECK(FindNamedMetal("Na", &m));
  for (const char* name : {"Ag", "Al", "Cu", "CuZn", "MgO", "TiO2"}) CHECK(FindNamedMetal(name, &m));
  CHECK(!FindNamedMetal("Unobtainium", &m));
  CHECK(!FindNamedMetal("", &m));
  CHECK(!FindNamedMetal("au", &m));  // names are case sensitive
  CHECK(!FindNamedMetal("Au_palik", &m));  // exact names only
  // TiO2 has tiny negative k values in the source; they are clamped.
  CHECK(FindNamedMetal("TiO2", &m));
  CHECK(m.k[1] == 0);
  // Copper is more reflective than the others in red, silver more than copper in blue.
  ComplexIor cu, ag;
  CHECK(FindNamedMetal("Cu", &cu));
  CHECK(FindNamedMetal("Ag", &ag));
  const Vec3 f0 = ConductorF0(cu);
  CHECK_NEAR(f0[0], 0.952, 0.005);
  CHECK_NEAR(f0[1], 0.620, 0.005);
  CHECK_NEAR(f0[2], 0.511, 0.005);
  CHECK(ConductorF0(ag)[2] > f0[2]);
  // CuZn (brass) has its blue below its red.
  ComplexIor brass;
  CHECK(FindNamedMetal("CuZn", &brass));
  CHECK(ConductorF0(brass)[0] > ConductorF0(brass)[2]);
}

int main() { return RUN_ALL_TESTS(); }
