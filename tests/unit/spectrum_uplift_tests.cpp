// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include <cmath>

#include "test_support.h"
#include "usd_scene_import/io/spectrum_uplift.h"

using namespace usd_scene_import;

TEST(AReflectanceOfOneIsWhite) {
  const Vec3 w = ReflectanceToLinearSrgb([](double) { return 1.0; });
  for (int k = 0; k < 3; ++k) CHECK_NEAR(w[k], 1, 1e-9);
  const Vec3 half = ReflectanceToLinearSrgb([](double) { return 0.25; });
  for (int k = 0; k < 3; ++k) CHECK_NEAR(half[k], 0.25, 1e-9);
}

TEST(FittedSpectraReproduceTheirColour) {
  const Vec3 colours[] = {{0.5, 0.5, 0.5},       {0.8, 0.2, 0.1},     {0.1, 0.6, 0.3},
                          {0.05, 0.1, 0.9},      {0.9, 0.9, 0.05},    {0.378676, 0.2, 0.7},
                          {1.0, 0.378676, 0.013473}, {0.02, 0.02, 0.02}};
  for (const Vec3& c : colours) {
    SigmoidSpectrum s;
    CHECK(FitSigmoidSpectrum(c, &s));
    const Vec3 back = ReflectanceToLinearSrgb([&](double nm) { return s(nm); });
    for (int k = 0; k < 3; ++k) CHECK_NEAR(back[k], c[k], 2e-3);
    for (double nm = 380; nm <= 780; nm += 20) {
      CHECK(s(nm) > 0);
      CHECK(s(nm) < 1);
    }
  }
}

TEST(AGreyFitsAFlatSpectrum) {
  SigmoidSpectrum s;
  CHECK(FitSigmoidSpectrum({0.3, 0.3, 0.3}, &s));
  CHECK_NEAR(s(400), 0.3, 1e-3);
  CHECK_NEAR(s(700), 0.3, 1e-3);
}

TEST(ASaturatedColourSquaredIsMoreSaturatedThanItsChannelsSquared) {
  // The point of the spectrum: the square of the spectrum is not the square
  // of the channels. Red loses less than green and blue, and blue leaves the
  // gamut.
  SigmoidSpectrum s;
  CHECK(FitSigmoidSpectrum({1.0, 0.378676, 0.013473}, &s));
  const Vec3 sq = ReflectanceToLinearSrgb([&](double nm) { return s(nm) * s(nm); });
  CHECK(sq[0] < 1.0 - 0.05);          // red channel of the spectrum is below 1 somewhere
  CHECK(sq[2] < 0.013473 * 0.013473);  // blue goes negative or near zero
}

int main() { return RUN_ALL_TESTS(); }
