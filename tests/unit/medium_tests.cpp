// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// A homogeneous interior medium as OpenPBR's transmission volume (no OpenUSD).

#include <cmath>

#include "test_support.h"
#include "usd_scene_import/io/medium.h"

using namespace usd_scene_import;

namespace {

// OpenPBR's coefficients from its inputs: mu_t = -ln(T) / d, mu_s = S / d.
Vec3 Extinction(const OpenPbrInteriorMedium& m) {
  Vec3 out{};
  for (int i = 0; i < 3; ++i) out[i] = -std::log(m.transmission_color[i]) / m.transmission_depth;
  return out;
}

Vec3 Scattering(const OpenPbrInteriorMedium& m) {
  Vec3 out{};
  for (int i = 0; i < 3; ++i) out[i] = m.transmission_scatter[i] / m.transmission_depth;
  return out;
}

}  // namespace

TEST(ExtinctionAndAlbedoRoundTripThroughOpenPbrsInputs) {
  const OpenPbrInteriorMedium m = InteriorMediumFromExtinction({2, 4, 8}, {0.5, 0.25, 1}, 0.3);
  CHECK(m.present);
  // The depth is 1 / max(sigma_t), so the densest channel has T = 1/e.
  CHECK_NEAR(m.transmission_depth, 0.125, 1e-15);
  CHECK_NEAR(m.transmission_color[2], std::exp(-1.0), 1e-15);
  const Vec3 t = Extinction(m), s = Scattering(m);
  CHECK_NEAR(t[0], 2, 1e-12);
  CHECK_NEAR(t[1], 4, 1e-12);
  CHECK_NEAR(t[2], 8, 1e-12);
  CHECK_NEAR(s[0], 1, 1e-12);
  CHECK_NEAR(s[1], 1, 1e-12);
  CHECK_NEAR(s[2], 8, 1e-12);
  CHECK_NEAR(m.transmission_scatter_anisotropy, 0.3, 0);
}

TEST(CoefficientsGiveTheSameMediumAsExtinctionAndAlbedo) {
  const OpenPbrInteriorMedium a = InteriorMediumFromCoefficients({1, 0, 3}, {1, 2, 0}, -0.5);
  const OpenPbrInteriorMedium b = InteriorMediumFromExtinction({2, 2, 3}, {0.5, 1, 0}, -0.5);
  for (int i = 0; i < 3; ++i) {
    CHECK_NEAR(a.transmission_color[i], b.transmission_color[i], 1e-15);
    CHECK_NEAR(a.transmission_scatter[i], b.transmission_scatter[i], 1e-15);
  }
  CHECK_NEAR(a.transmission_depth, 1.0 / 3, 1e-15);
}

TEST(AClearOrPurelyAbsorbingMediumAuthorsOnlyWhatIsNeeded) {
  CHECK(!InteriorMediumFromExtinction({0, 0, 0}, {1, 1, 1}, 0).present);
  CHECK(!InteriorMediumFromExtinction({-1, NAN, 0}, {1, 1, 1}, 0).present);
  SurfaceSpec clear;
  ApplyInteriorMedium(InteriorMediumFromExtinction({0, 0, 0}, {1, 1, 1}, 0), &clear);
  CHECK(clear.inputs.empty());

  // Albedo 0: absorption only, no scatter inputs and no anisotropy.
  const OpenPbrInteriorMedium absorbing = InteriorMediumFromExtinction({1, 1, 1}, {0, 0, 0}, 0.7);
  CHECK_NEAR(absorbing.transmission_scatter_anisotropy, 0, 0);
  SurfaceSpec p;
  ApplyInteriorMedium(absorbing, &p);
  CHECK(p.Find("transmission_color") != nullptr);
  CHECK(p.Find("transmission_depth") != nullptr);
  CHECK(p.Find("transmission_scatter") == nullptr);
  CHECK(p.Find("transmission_scatter_anisotropy") == nullptr);

  SurfaceSpec q;
  ApplyInteriorMedium(InteriorMediumFromExtinction({1, 1, 1}, {0.9, 0.9, 0.9}, 2.0), &q);
  CHECK(q.Find("transmission_scatter") != nullptr);
  // g is clamped to OpenPBR's range.
  CHECK_NEAR(q.Find("transmission_scatter_anisotropy")->value.constant[0], 1, 0);
}

TEST(AlbedoAboveOneIsClamped) {
  const OpenPbrInteriorMedium m = InteriorMediumFromExtinction({1, 1, 1}, {2, 2, 2}, 0);
  CHECK_NEAR(Scattering(m)[0], 1, 1e-12);
  CHECK_NEAR(Extinction(m)[0], 1, 1e-12);
}

TEST(AnExtinctionWithoutAFiniteDepthIsClear) {
  CHECK(!InteriorMediumFromCoefficients({1e-310, 0, 0}, {0, 0, 0}, 0).present);
  CHECK(!InteriorMediumFromCoefficients({1e308, 0, 0}, {1e308, 0, 0}, 0).present);
}

int main() { return RUN_ALL_TESTS(); }
