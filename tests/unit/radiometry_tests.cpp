// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Light quantity conversions and the colour of blackbody radiators,
// chromaticities and sampled spectra (no OpenUSD).

#include <cmath>
#include <limits>
#include <vector>

#include "test_support.h"
#include "usd_scene_import/io/radiometry.h"

using namespace usd_scene_import;

TEST(PointLightIntensityRoundTripsThroughTheSphereRadiance) {
  // The intensity of a sphere light is its radiance times the projected disk,
  // whatever the radius of the stand-in sphere.
  for (double radius : {1e-3, 0.01, 0.5}) {
    const double radiance = SphereRadianceForIntensity(5.0, radius);
    CHECK_NEAR(radiance * kPi * radius * radius, 5.0, 1e-9);
  }
  CHECK_NEAR(SphereRadianceForIntensity(1.0, 1.0), 1.0 / kPi, 1e-12);
}

TEST(ConeSoftnessSpansBeamToCutoff) {
  // UsdLux ramps from cutoff * (1 - softness) to cutoff.
  CHECK_NEAR(ConeSoftness(15, 20), 0.25, 1e-12);
  CHECK_NEAR(ConeSoftness(0, 20), 1.0, 1e-12);
  CHECK_NEAR(ConeSoftness(20, 20), 0.0, 1e-12);
  CHECK_NEAR(ConeSoftness(30, 20), 0.0, 1e-12);
  CHECK_NEAR(ConeSoftness(-5, 20), 1.0, 1e-12);
  CHECK_NEAR(ConeSoftness(10, 0), 0.0, 1e-12);
  // Mitsuba's default beam width is 3/4 of the cutoff.
  CHECK_NEAR(ConeSoftness(0.75 * 20, 20), 0.25, 1e-12);
}

TEST(EmissionSplitsRadianceIntoLuminanceAndAUnitLuminanceColour) {
  double y = 0;
  Vec3 c{};
  CHECK(EmissionFromRadiance({17, 12, 4}, &y, &c));
  CHECK_NEAR(y, 0.2126 * 17 + 0.7152 * 12 + 0.0722 * 4, 1e-9);
  CHECK_NEAR(Luminance(c), 1.0, 1e-12);
  const Vec3 want{17, 12, 4};
  for (size_t i = 0; i < 3; ++i) CHECK_NEAR(y * c[i], want[i], 1e-9);
  CHECK(EmissionFromRadiance({7.5, 7.5, 7.5}, &y, &c));
  CHECK_NEAR(y, 7.5, 1e-12);
  CHECK_NEAR(c[0], 1.0, 1e-12);
  CHECK(!EmissionFromRadiance({0, 0, 0}, &y, &c));
  CHECK_EQ(y, 0.0);
  CHECK(!EmissionFromRadiance({-1, 1, 1}, &y, &c));
  CHECK(!EmissionFromRadiance({std::nan(""), 1, 1}, &y, &c));
  CHECK(!EmissionFromRadiance({INFINITY, 1, 1}, &y, &c));
}

TEST(SrgbDecodesToLinear) {
  const Vec3 l = SrgbToLinear({0.5, 1.0, 0.02});
  CHECK_NEAR(l[0], 0.21404, 1e-4);
  CHECK_NEAR(l[1], 1.0, 1e-9);
  CHECK_NEAR(l[2], 0.02 / 12.92, 1e-9);
}

namespace {

// xy chromaticity of an XYZ colour.
std::array<double, 2> Xy(const Xyz& c) {
  const double sum = c.x + c.y + c.z;
  return {c.x / sum, c.y / sum};
}

void CheckBlackbodyXy(double kelvin, double x, double y, double tolerance) {
  Xyz xyz;
  CHECK(BlackbodyXyz(kelvin, &xyz));
  CHECK_NEAR(xyz.y, 1, 1e-12);
  CHECK_NEAR(Xy(xyz)[0], x, tolerance);
  CHECK_NEAR(Xy(xyz)[1], y, tolerance);
}

// Linear sRGB of a spectrum scaled to luminance 1, clamped first.
bool UnitRgb(const std::vector<double>& w, const std::vector<double>& v, SpectrumEdge edge,
             Vec3* rgb) {
  Xyz xyz;
  if (!SpectrumToXyz(w, v, edge, &xyz)) return false;
  *rgb = XyzToLinearSrgbClamped(xyz);
  return NormalizeLuminance(rgb);
}

}  // namespace

TEST(BlackbodyChromaticityFollowsThePlanckianLocus) {
  // CIE 1931 chromaticities of the Planckian locus (Wyszecki and Stiles); the
  // colour matching functions are a fit, hence the tolerance of a few thousandths.
  CheckBlackbodyXy(2856, 0.4476, 0.4074, 0.005);  // standard illuminant A
  CheckBlackbodyXy(4000, 0.3805, 0.3768, 0.005);
  CheckBlackbodyXy(5000, 0.3451, 0.3516, 0.005);
  CheckBlackbodyXy(6500, 0.3135, 0.3237, 0.005);
  CheckBlackbodyXy(10000, 0.2807, 0.2884, 0.005);
}

TEST(BlackbodyRejectsBadTemperatures) {
  Xyz xyz;
  CHECK(!BlackbodyXyz(0, &xyz));
  CHECK(!BlackbodyXyz(-5, &xyz));
  CHECK(!BlackbodyXyz(std::numeric_limits<double>::quiet_NaN(), &xyz));
  CHECK(!BlackbodyXyz(std::numeric_limits<double>::infinity(), &xyz));
  CHECK(BlackbodyXyz(1000, &xyz));  // a very red but valid radiator
  CHECK(BlackbodyXyz(1e6, &xyz));
}

TEST(AWarmBlackbodyIsRedderThanACoolOne) {
  Xyz warm, cool;
  CHECK(BlackbodyXyz(2000, &warm));
  CHECK(BlackbodyXyz(9000, &cool));
  const Vec3 w = XyzToLinearSrgbClamped(warm), c = XyzToLinearSrgbClamped(cool);
  CHECK(w[0] > w[2] * 3);
  CHECK(c[2] > c[0]);
  for (int i = 0; i < 3; ++i) CHECK(w[i] >= 0 && c[i] >= 0);
}

TEST(ABlackbodyColourHasUnitLuminanceAfterClampingToTheGamut) {
  // Below about 1500 K the blue is negative in Rec. 709; clamping it removes
  // luminance, so the colour is scaled back after.
  for (double kelvin : {1000.0, 2700.0, 6500.0, 12000.0, 40000.0}) {
    Xyz xyz;
    CHECK(BlackbodyXyz(kelvin, &xyz));
    Vec3 rgb = XyzToLinearSrgbClamped(xyz);
    CHECK(NormalizeLuminance(&rgb));
    CHECK_NEAR(Luminance(rgb), 1.0, 1e-12);
    for (double c : rgb) CHECK(c >= 0);
  }
  Xyz w;
  CHECK(BlackbodyXyz(6500, &w));
  for (double c : XyzToLinearSrgb(w)) CHECK(c > 0.85 && c < 1.15);
}

TEST(AChromaticityHasUnitLuminanceAndD65IsWhite) {
  Xyz xyz;
  CHECK(XyzFromChromaticity(0.3127, 0.3290, &xyz));
  CHECK_NEAR(xyz.y, 1, 0);
  const Vec3 rgb = XyzToLinearSrgb(xyz);
  for (int i = 0; i < 3; ++i) CHECK_NEAR(rgb[i], 1, 0.01);
  // The luminance of the linear sRGB colour is 1 for any chromaticity.
  CHECK(XyzFromChromaticity(0.44757, 0.40745, &xyz));  // illuminant A
  const Vec3 a = XyzToLinearSrgb(xyz);
  CHECK_NEAR(Luminance(a), 1, 1e-3);
  CHECK(!XyzFromChromaticity(0.3, 0, &xyz));
  CHECK(!XyzFromChromaticity(0.3, -1, &xyz));
}

TEST(AFlatSpectrumHasItsValueAsLuminance) {
  for (SpectrumEdge edge : {SpectrumEdge::kZero, SpectrumEdge::kHold}) {
    Xyz xyz;
    CHECK(SpectrumToXyz({300, 900}, {2.0, 2.0}, edge, &xyz));
    CHECK_NEAR(xyz.y, 2.0, 0.05);
    const Vec3 rgb = XyzToLinearSrgb(xyz);
    CHECK_NEAR(Luminance(rgb), 2.0, 0.05);
    // An equal-energy spectrum is slightly pink in Rec. 709, not far from grey.
    CHECK(rgb[0] > rgb[1] && rgb[1] > rgb[2] * 0.9);
    for (double c : rgb) CHECK(c > 1.5 && c < 2.6);
  }
}

TEST(AFlatSpectrumIsTheEqualEnergyWhite) {
  Xyz xyz;
  CHECK(SpectrumToXyz({400, 700}, {2, 2}, SpectrumEdge::kHold, &xyz));
  CHECK_NEAR(Xy(xyz)[0], 1.0 / 3, 0.01);
  CHECK_NEAR(Xy(xyz)[1], 1.0 / 3, 0.01);
}

TEST(ASpectrumIsZeroOutsideItsSamplesWithTheZeroEdge) {
  Xyz xyz;
  CHECK(SpectrumToXyz({600, 700}, {1.0, 1.0}, SpectrumEdge::kZero, &xyz));
  const Vec3 rgb = XyzToLinearSrgbClamped(xyz);
  CHECK(rgb[0] > 10 * rgb[2]);  // red band: mostly red
  CHECK(rgb[0] > 0.03);
  Xyz off;
  CHECK(SpectrumToXyz({900, 1000}, {1.0, 1.0}, SpectrumEdge::kZero, &off));
  CHECK_EQ(off.x + off.y + off.z, 0.0);
}

TEST(ASpectrumContinuesPastItsSamplesWithTheHoldEdge) {
  // The same narrow band, held, is broadband and so close to the flat white.
  Xyz held, zero;
  CHECK(SpectrumToXyz({600, 700}, {1.0, 1.0}, SpectrumEdge::kHold, &held));
  CHECK(SpectrumToXyz({600, 700}, {1.0, 1.0}, SpectrumEdge::kZero, &zero));
  CHECK_NEAR(held.y, 1.0, 0.05);
  CHECK(zero.y < 0.5 * held.y);
  // A single sample is a flat spectrum with the hold edge only.
  Xyz one;
  CHECK(SpectrumToXyz({550}, {3.0}, SpectrumEdge::kHold, &one));
  CHECK_NEAR(one.y, 3.0, 0.05);
  CHECK(!SpectrumToXyz({550}, {3.0}, SpectrumEdge::kZero, &one));
}

TEST(ASpectrumColourDoesNotDependOnItsScaleOrSampling) {
  Vec3 a, b, c;
  CHECK(UnitRgb({500, 600, 700}, {1, 3, 5}, SpectrumEdge::kHold, &a));
  CHECK(UnitRgb({500, 600, 700}, {10, 30, 50}, SpectrumEdge::kHold, &b));
  for (size_t i = 0; i < 3; ++i) CHECK_NEAR(a[i], b[i], 1e-9);
  // The same piecewise linear function with an extra point on the line.
  CHECK(UnitRgb({500, 550, 600, 700}, {1, 2, 3, 5}, SpectrumEdge::kHold, &c));
  for (size_t i = 0; i < 3; ++i) CHECK_NEAR(a[i], c[i], 1e-9);
  // A spectrum that rises towards the red is warm.
  CHECK(a[0] > a[2]);
  CHECK_NEAR(Luminance(a), 1.0, 1e-12);
}

TEST(AnUnusableSpectrumIsRefused) {
  Xyz xyz;
  for (SpectrumEdge edge : {SpectrumEdge::kZero, SpectrumEdge::kHold}) {
    CHECK(!SpectrumToXyz({}, {}, edge, &xyz));
    CHECK(!SpectrumToXyz({500, 600}, {1}, edge, &xyz));  // sizes differ
    CHECK(!SpectrumToXyz({600, 500}, {1, 1}, edge, &xyz));  // not increasing
    CHECK(!SpectrumToXyz({500, 500}, {1, 1}, edge, &xyz));
    CHECK(!SpectrumToXyz({500, 600}, {1, -1}, edge, &xyz));
    CHECK(!SpectrumToXyz({500, 600}, {1, std::nan("")}, edge, &xyz));
    CHECK(!SpectrumToXyz({500, std::nan("")}, {1, 1}, edge, &xyz));
  }
  // A spectrum without luminance converts but cannot be given luminance 1.
  Vec3 rgb;
  CHECK(!UnitRgb({500, 600}, {0, 0}, SpectrumEdge::kHold, &rgb));
}

TEST(NormalizeLuminanceScalesToOne) {
  Vec3 rgb{4, 2, 1};
  CHECK(NormalizeLuminance(&rgb));
  CHECK_NEAR(Luminance(rgb), 1.0, 1e-12);
  CHECK_NEAR(rgb[0] / rgb[1], 2.0, 1e-12);
  Vec3 black{0, 0, 0};
  CHECK(!NormalizeLuminance(&black));
  CHECK_EQ(black[0], 0.0);
  Vec3 bad{std::nan(""), 1, 1};
  CHECK(!NormalizeLuminance(&bad));
  // The XYZ form sets Y to 1 and keeps the chromaticity.
  Xyz xyz{0.4, 0.5, 0.2};
  CHECK(NormalizeLuminance(&xyz));
  CHECK_EQ(xyz.y, 1.0);
  CHECK_NEAR(xyz.x, 0.8, 1e-12);
  CHECK_NEAR(xyz.z, 0.4, 1e-12);
  Xyz dark{0.1, 0.0, 0.1};
  CHECK(!NormalizeLuminance(&dark));
  CHECK_EQ(dark.x, 0.1);
}

TEST(ClampingRemovesOnlyNegativeComponents) {
  const Xyz saturated{0.1, 0.8, 0.0};  // outside the sRGB gamut: a negative red
  const Vec3 raw = XyzToLinearSrgb(saturated);
  CHECK(raw[0] < 0);
  const Vec3 clamped = XyzToLinearSrgbClamped(saturated);
  CHECK_EQ(clamped[0], 0.0);
  CHECK_NEAR(clamped[1], raw[1], 0);
}

int main() { return RUN_ALL_TESTS(); }
