// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Environment images without OpenUSD: the PFM reader, the equal-area mapping
// and its octahedral wrap, the lat-long resampler, Radiance RGBE encoding and
// the bounded byte cache.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <clocale>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "test_support.h"
#include "usd_scene_import/io/byte_cache.h"
#include "usd_scene_import/io/equal_area.h"
#include "usd_scene_import/io/float_image.h"
#include "usd_scene_import/io/mesh.h"
#include "usd_scene_import/io/number.h"
#include "usd_scene_import/io/rgbe.h"

using namespace usd_scene_import;

namespace {

double Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

double Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }

void CheckDir(const Vec3& got, const Vec3& want, double eps = 1e-9) {
  for (int i = 0; i < 3; ++i) CHECK_NEAR(got[static_cast<size_t>(i)], want[static_cast<size_t>(i)], eps);
}

// A deterministic stream of numbers in [0, 1).
struct Lcg {
  uint64_t state = 0x9e3779b97f4a7c15ull;
  double Next() {
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    return static_cast<double>(state >> 11) / 9007199254740992.0;
  }
};

Vec3 RandomDirection(Lcg* rng) {
  const double z = 2 * rng->Next() - 1, phi = 2 * kPi * rng->Next();
  const double s = std::sqrt(1 - z * z);
  return {s * std::cos(phi), s * std::sin(phi), z};
}

// A little-endian PFM with the rows given top to bottom.
std::string MakePfm(int w, int h, const std::vector<float>& top_down, bool gray, float scale,
                    bool big_endian = false) {
  std::string out = std::string(gray ? "Pf" : "PF") + "\n" + std::to_string(w) + " " +
                    std::to_string(h) + "\n" + std::to_string(big_endian ? scale : -scale) + "\n";
  const int channels = gray ? 1 : 3;
  for (int y = h - 1; y >= 0; --y)
    for (int x = 0; x < w * channels; ++x) {
      const float f = top_down[static_cast<size_t>(y * w * channels + x)];
      unsigned char b[4];
      std::memcpy(b, &f, 4);
      if (big_endian) std::reverse(b, b + 4);
      out.append(reinterpret_cast<char*>(b), 4);
    }
  return out;
}

FloatImage Constant(int w, int h, float r, float g, float b) {
  FloatImage image;
  image.width = w;
  image.height = h;
  image.rgb.resize(image.PixelCount() * 3);
  for (size_t i = 0; i < image.PixelCount(); ++i) {
    image.rgb[i * 3] = r;
    image.rgb[i * 3 + 1] = g;
    image.rgb[i * 3 + 2] = b;
  }
  return image;
}

// An equal-area map holding a smooth lobe around `axis`: max(0, cos)^power.
FloatImage Lobe(int n, const Vec3& axis, double power) {
  FloatImage map = Constant(n, n, 0, 0, 0);
  for (int y = 0; y < n; ++y)
    for (int x = 0; x < n; ++x) {
      const Vec3 d = EqualAreaSquareToSphere((x + 0.5) / n, (y + 0.5) / n);
      const float v = static_cast<float>(std::pow(std::max(0.0, Dot(d, axis)), power));
      float* p = map.Pixel(x, y);
      p[0] = p[1] = p[2] = v;
    }
  return map;
}

}  // namespace

// ---------------------------------------------------------------------------
// PFM

TEST(PfmIsReadTopRowFirstWithScaleAndEndianness) {
  // 2 x 2, rows top to bottom: (1 2 3) (4 5 6) / (7 8 9) (10 11 12).
  std::vector<float> v = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
  FloatImage image;
  std::string error;
  CHECK(ReadPfm(MakePfm(2, 2, v, false, 1), 64, 1000, &image, &error));
  CHECK_EQ(image.width, 2);
  CHECK_NEAR(image.Pixel(0, 0)[0], 1, 0);
  CHECK_NEAR(image.Pixel(1, 0)[2], 6, 0);
  CHECK_NEAR(image.Pixel(0, 1)[1], 8, 0);
  // |scale| multiplies the samples, as in pbrt.
  CHECK(ReadPfm(MakePfm(2, 2, v, false, 2), 64, 1000, &image, &error));
  CHECK_NEAR(image.Pixel(1, 1)[2], 24, 0);
  // Big-endian files (positive scale).
  CHECK(ReadPfm(MakePfm(2, 2, v, false, 1, true), 64, 1000, &image, &error));
  CHECK_NEAR(image.Pixel(1, 1)[0], 10, 0);
  // Grey images repeat their value.
  CHECK(ReadPfm(MakePfm(2, 1, {0.5f, 1.5f}, true, 1), 64, 1000, &image, &error));
  CHECK_NEAR(image.Pixel(1, 0)[0], 1.5, 0);
  CHECK_NEAR(image.Pixel(1, 0)[2], 1.5, 0);
}

TEST(NumbersInFilesAreReadTheSameUnderACommaDecimalLocale) {
  // A host may set a locale whose decimal separator is a comma (a Qt
  // application does); files still use the C locale's point.
  const char* names[] = {"de_DE.UTF-8", "de_DE.utf8", "de_DE", "German_Germany.1252", "de-DE"};
  bool comma = false;
  for (const char* name : names) {
    if (std::setlocale(LC_ALL, name) && std::localeconv()->decimal_point[0] == ',') {
      comma = true;
      break;
    }
  }
  if (!comma) {
    std::setlocale(LC_ALL, "C");
    std::printf("  (skipped: no comma-decimal locale is installed)\n");
    return;
  }
  double v = 0;
  size_t used = 0;
  CHECK(ParseCNumber("1.25", &v, &used));
  CHECK_NEAR(v, 1.25, 0);
  CHECK_EQ(used, size_t(4));
  // A PFM header with a fractional scale (written by hand: std::to_string
  // would use the locale too).
  std::string pfm = "Pf\n1 1\n-0.5\n";
  const float sample = 3;
  pfm.append(reinterpret_cast<const char*>(&sample), 4);
  FloatImage image;
  std::string error;
  CHECK(ReadPfm(pfm, 64, 1000, &image, &error));
  CHECK_NEAR(image.Pixel(0, 0)[0], 1.5, 0);
  MeshData mesh;
  CHECK(ReadObj("v 0.5 0 0\nv 1.5 0 0\nv 0 2.25 0\nf 1 2 3\n", &mesh, &error));
  CHECK_NEAR(mesh.points[2][1], 2.25, 0);
  std::setlocale(LC_ALL, "C");
}

TEST(BrokenOrOversizedPfmFilesAreRefusedBeforeAnyAllocation) {
  FloatImage image;
  std::string error;
  const std::string good = MakePfm(2, 2, std::vector<float>(12, 1.0f), false, 1);
  CHECK(ReadPfm(good, 64, 1000, &image, &error));
  CHECK(!ReadPfm(good.substr(0, good.size() - 1), 64, 1000, &image, &error));
  CHECK(!ReadPfm(good + "x", 64, 1000, &image, &error));
  CHECK(!ReadPfm("P6\n2 2\n255\n", 64, 1000, &image, &error));
  CHECK(!ReadPfm("PF\n0 2\n-1\n", 64, 1000, &image, &error));
  CHECK(!ReadPfm("PF\n100000 100000\n-1\n", 64, 1000, &image, &error));
  CHECK(!ReadPfm("", 64, 1000, &image, &error));
  CHECK(!ReadPfm(good, 1, 1000, &image, &error));  // side over the limit
  CHECK(!ReadPfm(good, 64, 3, &image, &error));    // pixel count over the limit
  std::vector<float> bad(12, 1.0f);
  bad[3] = std::nanf("");
  CHECK(!ReadPfm(MakePfm(2, 2, bad, false, 1), 64, 1000, &image, &error));
  CHECK(error.find("finite") != std::string::npos);
}

// ---------------------------------------------------------------------------
// Mapping

TEST(KnownPointsOfTheSquareAreKnownDirections) {
  CheckDir(EqualAreaSquareToSphere(0.5, 0.5), {0, 0, 1});     // centre: +z
  CheckDir(EqualAreaSquareToSphere(0, 0), {0, 0, -1});        // corners: -z
  CheckDir(EqualAreaSquareToSphere(1, 1), {0, 0, -1});
  CheckDir(EqualAreaSquareToSphere(1, 0.5), {1, 0, 0});       // edge midpoints: the equator
  CheckDir(EqualAreaSquareToSphere(0, 0.5), {-1, 0, 0});
  CheckDir(EqualAreaSquareToSphere(0.5, 1), {0, 1, 0});
  CheckDir(EqualAreaSquareToSphere(0.5, 0), {0, -1, 0});
}

TEST(TheTwoMappingsAreInverses) {
  Lcg rng;
  for (int i = 0; i < 2000; ++i) {
    const Vec3 d = RandomDirection(&rng);
    double u, v;
    EqualAreaSphereToSquare(d, &u, &v);
    CHECK(u >= 0 && u <= 1 && v >= 0 && v <= 1);
    const Vec3 back = EqualAreaSquareToSphere(u, v);
    CheckDir(back, d, 1e-9);
  }
  for (int i = 0; i < 2000; ++i) {
    const double u = rng.Next(), v = rng.Next();
    const Vec3 d = EqualAreaSquareToSphere(u, v);
    CHECK_NEAR(Length(d), 1, 1e-12);
    double u2, v2;
    EqualAreaSphereToSquare(d, &u2, &v2);
    CHECK_NEAR(u2, u, 1e-9);
    CHECK_NEAR(v2, v, 1e-9);
  }
  // The axes and the pole.
  for (const Vec3& d : {Vec3{0, 0, 1}, Vec3{0, 0, -1}, Vec3{1, 0, 0}, Vec3{0, -1, 0}}) {
    double u, v;
    EqualAreaSphereToSquare(d, &u, &v);
    CheckDir(EqualAreaSquareToSphere(u, v), d, 1e-9);
  }
}

TEST(TheMappingPreservesArea) {
  // Equal cells of the square hold equal numbers of uniformly random
  // directions: count them in a 4 x 4 grid.
  Lcg rng;
  const int cells = 4, samples = 64000;
  std::vector<int> count(cells * cells, 0);
  for (int i = 0; i < samples; ++i) {
    double u, v;
    EqualAreaSphereToSquare(RandomDirection(&rng), &u, &v);
    ++count[static_cast<size_t>(std::min(cells - 1, int(v * cells)) * cells +
                                std::min(cells - 1, int(u * cells)))];
  }
  const double expected = static_cast<double>(samples) / (cells * cells);
  for (int c : count) CHECK_NEAR(c, expected, expected * 0.1);
}

TEST(TheOctahedralWrapMirrorsAcrossTheEdges) {
  const int w = 8, h = 8;
  int x = -1, y = 2;
  OctahedralPixel(&x, &y, w, h);
  CHECK_EQ(x, 1);
  CHECK_EQ(y, 5);
  x = w;
  y = 3;
  OctahedralPixel(&x, &y, w, h);
  CHECK_EQ(x, 7);
  CHECK_EQ(y, 4);
  x = 3;
  y = -1;
  OctahedralPixel(&x, &y, w, h);
  CHECK_EQ(x, 4);
  CHECK_EQ(y, 1);
  x = 3;
  y = h;
  OctahedralPixel(&x, &y, w, h);
  CHECK_EQ(x, 4);
  CHECK_EQ(y, 7);
  x = 2;
  y = 2;  // inside: unchanged
  OctahedralPixel(&x, &y, w, h);
  CHECK(x == 2 && y == 2);
  x = 0;
  y = 0;
  OctahedralPixel(&x, &y, 1, 1);  // one-pixel image
  CHECK(x == 0 && y == 0);
}

TEST(TheWrapContinuesTheSphereAcrossTheBorders) {
  // The square's border is a glued edge: a direction on the border at (0, v)
  // is the same as the one at (0, 1 - v), and likewise on the other edges, so
  // sampling past the border and wrapping reaches the same points.
  for (double t : {0.1, 0.3, 0.45}) {
    CheckDir(EqualAreaSquareToSphere(0, t), EqualAreaSquareToSphere(0, 1 - t), 1e-9);
    CheckDir(EqualAreaSquareToSphere(1, t), EqualAreaSquareToSphere(1, 1 - t), 1e-9);
    CheckDir(EqualAreaSquareToSphere(t, 0), EqualAreaSquareToSphere(1 - t, 0), 1e-9);
    CheckDir(EqualAreaSquareToSphere(t, 1), EqualAreaSquareToSphere(1 - t, 1), 1e-9);
  }
  // Continuity of a smooth map over the edge: the lobe at the equator point
  // (-1, 0, 0), which sits on the left edge, is seen from both sides of it.
  const int n = 64;
  const FloatImage map = Lobe(n, {-1, 0, 0}, 16);
  FloatImage latlong;
  std::string error;
  CHECK(EqualAreaToLatLong(map, 256, false, &latlong, &error));
  double u, v;
  LatLongCoordinates({-1, 0, 0}, &u, &v);
  const int px = int(u * latlong.width), py = int(v * latlong.height);
  CHECK(latlong.Pixel(px, py)[0] > 0.95f);
  // Pixels a little to each side of the lobe centre are symmetric.
  CHECK_NEAR(latlong.Pixel(px - 3, py)[0], latlong.Pixel(px + 2, py)[0], 0.05);
}

TEST(LatLongDirectionsFollowTheOpenExrLayout) {
  CheckDir(LatLongDirection(0.5, 0.5), {0, 0, 1});
  CheckDir(LatLongDirection(0.25, 0.5), {1, 0, 0});
  CheckDir(LatLongDirection(0.75, 0.5), {-1, 0, 0});
  CheckDir(LatLongDirection(0.5, 0), {0, 1, 0});
  CheckDir(LatLongDirection(0.5, 1), {0, -1, 0});
  Lcg rng;
  for (int i = 0; i < 500; ++i) {
    const Vec3 d = RandomDirection(&rng);
    double u, v;
    LatLongCoordinates(d, &u, &v);
    CheckDir(LatLongDirection(u, v), d, 1e-9);
  }
}

TEST(TheLatLongWidthFollowsTheMapSize) {
  CHECK_EQ(DefaultLatLongWidth(100), 1024);
  CHECK_EQ(DefaultLatLongWidth(512), 1024);
  CHECK_EQ(DefaultLatLongWidth(1024), 2048);
  CHECK_EQ(DefaultLatLongWidth(2048), 4096);
  CHECK_EQ(DefaultLatLongWidth(8192), 4096);
}

// ---------------------------------------------------------------------------
// Resampling

TEST(AConstantMapStaysConstant) {
  const FloatImage map = Constant(16, 16, 0.25f, 0.5f, 2.0f);
  for (bool flip : {false, true}) {
    FloatImage out;
    std::string error;
    CHECK(EqualAreaToLatLong(map, 128, flip, &out, &error));
    CHECK_EQ(out.width, 128);
    CHECK_EQ(out.height, 64);
    for (size_t i = 0; i < out.PixelCount(); ++i) {
      CHECK_NEAR(out.rgb[i * 3], 0.25, 1e-6);
      CHECK_NEAR(out.rgb[i * 3 + 1], 0.5, 1e-6);
      CHECK_NEAR(out.rgb[i * 3 + 2], 2.0, 1e-6);
    }
  }
}

TEST(ABrightDirectionLandsAtItsLatLongPixel) {
  Vec3 axis = {0.3, 0.5, 0.8};
  const double len = Length(axis);
  for (double& c : axis) c /= len;
  const FloatImage map = Lobe(128, axis, 60);
  for (bool flip : {false, true}) {
    FloatImage out;
    std::string error;
    CHECK(EqualAreaToLatLong(map, 512, flip, &out, &error));
    // The brightest pixel.
    int bx = 0, by = 0;
    float best = -1;
    for (int y = 0; y < out.height; ++y)
      for (int x = 0; x < out.width; ++x)
        if (out.Pixel(x, y)[0] > best) {
          best = out.Pixel(x, y)[0];
          bx = x;
          by = y;
        }
    // Resampled with flip_z, the map is read at (x, y, -z): its lobe at `axis`
    // shows at the direction with z negated.
    const Vec3 shown = flip ? Vec3{axis[0], axis[1], -axis[2]} : axis;
    double u, v;
    LatLongCoordinates(shown, &u, &v);
    CHECK(std::abs(bx - u * out.width) <= 2.5);
    CHECK(std::abs(by - v * out.height) <= 2.5);
    CHECK(best > 0.85f);
  }
}

TEST(ResamplingKeepsTheTotalEnergy) {
  Vec3 axis = {-0.4, 0.2, 0.7};
  const double len = Length(axis);
  for (double& c : axis) c /= len;
  const int n = 128;
  const FloatImage map = Lobe(n, axis, 6);
  double map_energy = 0;
  for (size_t i = 0; i < map.PixelCount(); ++i) map_energy += map.rgb[i * 3];
  map_energy *= 4 * kPi / static_cast<double>(map.PixelCount());
  for (bool flip : {false, true}) {
    FloatImage out;
    std::string error;
    CHECK(EqualAreaToLatLong(map, 512, flip, &out, &error));
    double energy = 0;
    for (int y = 0; y < out.height; ++y) {
      const double theta = (y + 0.5) / out.height * kPi;
      const double solid_angle = std::sin(theta) * (kPi / out.height) * (2 * kPi / out.width);
      for (int x = 0; x < out.width; ++x) energy += out.Pixel(x, y)[0] * solid_angle;
    }
    CHECK_NEAR(energy, map_energy, map_energy * 0.02);
  }
}

TEST(ResamplingRefusesMapsThatAreNotSquare) {
  FloatImage out;
  std::string error;
  CHECK(!EqualAreaToLatLong(Constant(4, 2, 1, 1, 1), 64, false, &out, &error));
  CHECK(!EqualAreaToLatLong(FloatImage(), 64, false, &out, &error));
  CHECK(!EqualAreaToLatLong(Constant(4, 4, 1, 1, 1), 63, false, &out, &error));
  CHECK(!EqualAreaToLatLong(Constant(4, 4, 1, 1, 1), 100000, false, &out, &error));
}

TEST(TheStatisticsMatchPbrtsSums) {
  // A uniform map of radiance 1: the mean is 1 and pbrt's upper-hemisphere sum,
  // weighted by 2 pi / N, is pi / 2.
  const EqualAreaStatistics s = ComputeEqualAreaStatistics(Constant(64, 64, 1, 1, 1));
  CHECK_NEAR(s.mean[0], 1, 1e-6);
  CHECK_NEAR(s.upper_illuminance, kPi / 2, 0.01);
  CHECK_NEAR(ComputeEqualAreaStatistics(FloatImage()).mean[0], 0, 0);
}

// ---------------------------------------------------------------------------
// RGBE

namespace {

void CheckRoundTrip(int w, int h, uint64_t seed) {
  Lcg rng;
  rng.state ^= seed;
  FloatImage image = Constant(w, h, 0, 0, 0);
  for (size_t i = 0; i < image.rgb.size(); ++i)
    image.rgb[i] = static_cast<float>(std::pow(10.0, 6 * rng.Next() - 3) * rng.Next());
  const std::string bytes = EncodeRadianceHdr(image);
  FloatImage back;
  std::string error;
  CHECK(DecodeRadianceHdr(bytes, 1u << 24, &back, &error));
  CHECK_EQ(back.width, w);
  CHECK_EQ(back.height, h);
  for (size_t p = 0; p < image.PixelCount(); ++p) {
    float brightest = std::max({image.rgb[p * 3], image.rgb[p * 3 + 1], image.rgb[p * 3 + 2]});
    for (int c = 0; c < 3; ++c) {
      // A shared exponent: the error is relative to the brightest channel
      // (half a mantissa step out of 128 to 255).
      const float want = image.rgb[p * 3 + static_cast<size_t>(c)];
      const float got = back.rgb[p * 3 + static_cast<size_t>(c)];
      if (std::fabs(got - want) > brightest * 0.0041f + 1e-30f) {
        CHECK(false);
        return;
      }
    }
  }
}

}  // namespace

TEST(RgbeRoundTripsWithinItsPrecision) {
  CheckRoundTrip(3, 2, 1);     // flat layout (narrower than 8)
  CheckRoundTrip(8, 3, 2);     // run-length layout, one chunk
  CheckRoundTrip(300, 4, 3);   // more than 128 pixels: several chunks per channel
}

TEST(RgbeKeepsZeroNegativeAndBrightValues) {
  FloatImage image = Constant(2, 1, 0, 0, 0);
  image.Pixel(0, 0)[0] = -1;  // negative: written as 0
  image.Pixel(0, 0)[1] = std::nanf("");
  image.Pixel(1, 0)[0] = 65536;
  image.Pixel(1, 0)[1] = 1;
  std::string error;
  FloatImage back;
  CHECK(DecodeRadianceHdr(EncodeRadianceHdr(image), 100, &back, &error));
  CHECK_NEAR(back.Pixel(0, 0)[0], 0, 0);
  CHECK_NEAR(back.Pixel(0, 0)[1], 0, 0);
  CHECK_NEAR(back.Pixel(1, 0)[0], 65536, 65536 * 0.004);
  // The mean of many values stays unbiased: round to nearest, not floor.
  FloatImage ramp = Constant(512, 1, 0, 0, 0);
  for (int x = 0; x < 512; ++x) ramp.Pixel(x, 0)[0] = 1.0f + x / 512.0f;
  CHECK(DecodeRadianceHdr(EncodeRadianceHdr(ramp), 1000, &back, &error));
  double want = 0, got = 0;
  for (int x = 0; x < 512; ++x) {
    want += ramp.Pixel(x, 0)[0];
    got += back.Pixel(x, 0)[0];
  }
  CHECK_NEAR(got / want, 1.0, 0.001);
}

TEST(RgbeHeaderAndRunsAreDecoded) {
  // Header text a standard reader expects.
  FloatImage image = Constant(8, 2, 1, 1, 1);
  const std::string bytes = EncodeRadianceHdr(image);
  CHECK(bytes.rfind("#?RADIANCE\n", 0) == 0);
  CHECK(bytes.find("\nFORMAT=32-bit_rle_rgbe\n") != std::string::npos);
  CHECK(bytes.find("\n\n-Y 2 +X 8\n") != std::string::npos);
  // A hand-made file with a run in each channel.
  std::string run = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 8\n";
  run += std::string("\x02\x02\x00\x08", 4);
  for (int value : {128, 64, 32, 129}) {  // run of 8 equal bytes per channel
    run.push_back(static_cast<char>(128 + 8));
    run.push_back(static_cast<char>(value));
  }
  FloatImage back;
  std::string error;
  CHECK(DecodeRadianceHdr(run, 100, &back, &error));
  // 128 * 2^(129 - 136) = 1, 64 -> 0.5, 32 -> 0.25.
  CHECK_NEAR(back.Pixel(7, 0)[0], 1.0, 1e-6);
  CHECK_NEAR(back.Pixel(0, 0)[1], 0.5, 1e-6);
  CHECK_NEAR(back.Pixel(3, 0)[2], 0.25, 1e-6);
}

TEST(BrokenRgbeFilesAreRefused) {
  FloatImage back;
  std::string error;
  const std::string good = EncodeRadianceHdr(Constant(8, 2, 1, 1, 1));
  CHECK(DecodeRadianceHdr(good, 100, &back, &error));
  CHECK(!DecodeRadianceHdr(good.substr(0, good.size() - 5), 100, &back, &error));
  CHECK(!DecodeRadianceHdr(good, 4, &back, &error));  // over the pixel limit
  CHECK(!DecodeRadianceHdr("", 100, &back, &error));
  CHECK(!DecodeRadianceHdr("#?RADIANCE\n\n+Y 2 +X 2\n", 100, &back, &error));
  CHECK(!DecodeRadianceHdr("#?RADIANCE\n\n-Y 99999 +X 99999\n", 1u << 30, &back, &error));
}

// ---------------------------------------------------------------------------
// Cache

namespace {

CachedBytes Value(size_t size) {
  CachedBytes v;
  v.bytes = std::make_shared<const std::string>(size, 'x');
  return v;
}

}  // namespace

TEST(TheCacheKeepsTheLatestEntriesWithinItsByteBudget) {
  BoundedByteCache cache(100, 10);
  bool computed = false;
  cache.GetOrCreate("a", [] { return Value(40); }, &computed);
  CHECK(computed);
  cache.GetOrCreate("b", [] { return Value(40); });
  cache.GetOrCreate("a", [] { return Value(40); }, &computed);  // touches a
  CHECK(!computed);
  cache.GetOrCreate("c", [] { return Value(40); });  // over 100: the oldest (b) goes
  CHECK_EQ(cache.EntryCount(), size_t(2));
  CHECK(cache.TotalBytes() <= 100);
  cache.GetOrCreate("a", [] { return Value(40); }, &computed);
  CHECK(!computed);
  cache.GetOrCreate("b", [] { return Value(40); }, &computed);
  CHECK(computed);
}

TEST(TheCacheIsBoundedByEntryCountAndNeverKeepsAnOversizedValue) {
  BoundedByteCache cache(1000, 2);
  for (const char* key : {"a", "b", "c"}) cache.GetOrCreate(key, [] { return Value(1); });
  CHECK_EQ(cache.EntryCount(), size_t(2));
  bool computed = false;
  const CachedBytes big = cache.GetOrCreate("big", [] { return Value(5000); }, &computed);
  CHECK(computed);
  CHECK(big.bytes && big.bytes->size() == 5000);
  CHECK(cache.TotalBytes() <= 1000);
  cache.GetOrCreate("big", [] { return Value(5000); }, &computed);
  CHECK(computed);  // not kept
  cache.Clear();
  CHECK_EQ(cache.EntryCount(), size_t(0));
  CHECK_EQ(cache.TotalBytes(), size_t(0));
}

TEST(TheCacheRemembersFailures) {
  BoundedByteCache cache(100, 10);
  int calls = 0;
  auto make = [&] {
    ++calls;
    CachedBytes v;
    v.error = "no";
    return v;
  };
  CHECK(!cache.GetOrCreate("k", make).bytes);
  const CachedBytes again = cache.GetOrCreate("k", make);
  CHECK(!again.bytes);
  CHECK_EQ(again.error, std::string("no"));
  CHECK_EQ(calls, 1);
}

TEST(AKeyIsComputedOnceWhenThreadsAskTogether) {
  BoundedByteCache cache(1 << 20, 10);
  std::atomic<int> calls{0};
  std::vector<std::thread> threads;
  std::atomic<int> good{0};
  for (int i = 0; i < 8; ++i)
    threads.emplace_back([&] {
      const CachedBytes v = cache.GetOrCreate("shared", [&] {
        ++calls;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        return Value(10);
      });
      if (v.bytes && v.bytes->size() == 10) ++good;
    });
  for (std::thread& t : threads) t.join();
  CHECK_EQ(calls.load(), 1);
  CHECK_EQ(good.load(), 8);
}

TEST(AThrowingComputationDoesNotBlockTheKey) {
  BoundedByteCache cache(100, 10);
  bool threw = false;
  try {
    cache.GetOrCreate("k", []() -> CachedBytes { throw 1; });
  } catch (int) {
    threw = true;
  }
  CHECK(threw);
  CHECK(cache.GetOrCreate("k", [] { return Value(3); }).bytes != nullptr);
}

int main() { return RUN_ALL_TESTS(); }
