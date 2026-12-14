// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Measured (RGL tabulated) BSDFs reduced to one OpenPBR lobe (no OpenUSD).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "test_support.h"
#include "usd_scene_import/io/measured_bsdf.h"

using namespace usd_scene_import;

namespace {

const double kPi = 3.14159265358979323846;

// A tensor file with two wavelengths, three incident elevations whose
// reflectance grids average `albedo[t]`, and an isotropic NDF of GGX width
// `alpha` (0: a constant distribution), stored unnormalised. A
// `spectra_shape` replaces the shape of the reflectance table, which then
// holds as many values as the product of its dimensions in 64-bit arithmetic.
std::string TensorFile(const std::vector<double>& albedo, double alpha,
                       std::vector<float> wavelengths = {360.0f, 830.0f},
                       const std::vector<uint64_t>& spectra_shape = {}) {
  struct F {
    std::string name;
    std::vector<uint64_t> shape;
    std::vector<float> values;
  };
  std::vector<F> fields;
  fields.push_back({"theta_i", {3}, {0.0f, 1.2f, 1.5707964f}});
  fields.push_back({"wavelengths", {2}, wavelengths});
  F spectra{"spectra", {1, 3, 2, 4, 4}, {}};
  for (size_t t = 0; t < 3; ++t)
    for (size_t i = 0; i < 2 * 16; ++i)
      spectra.values.push_back(static_cast<float>(albedo[t] * (i % 2 ? 1.5 : 0.5)));
  if (!spectra_shape.empty()) {
    uint64_t count = 1;
    for (uint64_t d : spectra_shape) count *= d;
    spectra.shape = spectra_shape;
    spectra.values.assign(static_cast<size_t>(count), 0.5f);
  }
  fields.push_back(spectra);
  F ndf{"ndf", {2, 64}, {}};
  for (size_t r = 0; r < 2; ++r)
    for (size_t i = 0; i < 64; ++i) {
      const double u = i / 63.0, th = std::min(u * u * kPi / 2, 1.5);
      double d = 1 / kPi;
      if (alpha > 0) {
        const double c = std::cos(th), t2 = std::tan(th) * std::tan(th);
        d = alpha * alpha / (kPi * std::pow(c, 4) * std::pow(alpha * alpha + t2, 2));
      }
      ndf.values.push_back(static_cast<float>(d * 3));
    }
  fields.push_back(ndf);
  auto le = [](std::string* s, uint64_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) s->push_back(static_cast<char>((v >> (8 * i)) & 0xff));
  };
  std::string header("tensor_file", 11);
  header.push_back('\0');
  header += std::string("\x01\x00", 2);
  le(&header, fields.size(), 4);
  size_t header_size = header.size();
  for (const F& f : fields) header_size += 2 + f.name.size() + 2 + 1 + 8 + 8 * f.shape.size();
  std::string data;
  for (const F& f : fields) {
    le(&header, f.name.size(), 2);
    header += f.name;
    le(&header, f.shape.size(), 2);
    header.push_back(10);  // float32
    le(&header, header_size + data.size(), 8);
    for (uint64_t s : f.shape) le(&header, s, 8);
    for (float v : f.values) {
      uint32_t bits;
      std::memcpy(&bits, &v, 4);
      le(&data, bits, 4);
    }
  }
  return header + data;
}

double Float(const SurfaceSpec& spec, const char* name) {
  const SurfaceInput* in = spec.Find(name);
  CHECK(in != nullptr);
  return in ? in->value.constant[0] : -1;
}

}  // namespace

TEST(TheAlbedoIsTheGridMeanAndAlphaTheNormalisedPeak) {
  MeasuredBsdfSummary s;
  std::string error;
  CHECK(SummarizeMeasuredBsdf(TensorFile({0.6, 0.65, 0.3}, 0.05), &s, &error));
  CHECK_EQ(s.albedo.size(), size_t(3));
  CHECK_NEAR(s.albedo[0][0], 0.6, 1e-6);
  CHECK_NEAR(s.albedo[1][1], 0.65, 1e-6);
  // The table was scaled by 3; the normalisation removes it.
  CHECK_NEAR(s.alpha, 0.05, 0.005);
  CHECK(SummarizeMeasuredBsdf(TensorFile({0.5, 0.5, 0.5}, 0), &s, &error));
  CHECK_NEAR(s.alpha, 1.0, 0.02);
}

TEST(AWideDistributionIsDiffuse) {
  SurfaceSpec spec;
  MeasuredBsdfLobe lobe;
  std::string error;
  CHECK(MeasuredBsdfToOpenPbr(TensorFile({0.6, 0.65, 0.3}, 0), &spec, &error, &lobe));
  CHECK(lobe.kind == MeasuredBsdfLobe::Kind::kDiffuse);
  for (int i = 0; i < 3; ++i) CHECK_NEAR(spec.Find("base_color")->value.constant[i], 0.6, 1e-3);
  CHECK_EQ(Float(spec, "specular_weight"), 0.0);
  CHECK(spec.Find("base_metalness") == nullptr);
}

TEST(AGlossyFallingAlbedoIsAMetal) {
  SurfaceSpec spec;
  MeasuredBsdfLobe lobe;
  std::string error;
  CHECK(MeasuredBsdfToOpenPbr(TensorFile({0.7, 0.6, 0.1}, 0.05), &spec, &error, &lobe));
  CHECK(lobe.kind == MeasuredBsdfLobe::Kind::kMetal);
  CHECK_NEAR(spec.Find("base_color")->value.constant[1], 0.7, 1e-3);
  CHECK_EQ(Float(spec, "base_metalness"), 1.0);
  CHECK_NEAR(Float(spec, "specular_roughness"), std::sqrt(0.05), 0.01);
}

TEST(AGlossyRisingAlbedoIsADielectricOverItsBody) {
  SurfaceSpec spec;
  MeasuredBsdfLobe lobe;
  std::string error;
  CHECK(MeasuredBsdfToOpenPbr(TensorFile({0.3, 0.5, 0.1}, 0.1), &spec, &error, &lobe));
  CHECK(lobe.kind == MeasuredBsdfLobe::Kind::kDielectric);
  CHECK_NEAR(spec.Find("base_color")->value.constant[0], (0.3 - 0.04) / 0.96, 1e-3);
  CHECK(spec.Find("base_metalness") == nullptr);
  CHECK(spec.Find("specular_weight") == nullptr);
  CHECK_NEAR(Float(spec, "specular_roughness"), std::sqrt(0.1), 0.01);
}

TEST(FilesThatCannotBeUsedAreRefused) {
  SurfaceSpec spec;
  std::string error;
  CHECK(!MeasuredBsdfToOpenPbr("not a tensor", &spec, &error));
  CHECK(error.find("not a tensor file") != std::string::npos);
  std::string truncated = TensorFile({0.5, 0.5, 0.5}, 0);
  truncated.resize(truncated.size() / 2);
  CHECK(!MeasuredBsdfToOpenPbr(truncated, &spec, &error));
  CHECK(!MeasuredBsdfToOpenPbr(TensorFile({0.5, 0.5, 0.5}, 0, {700.0f, 400.0f}), &spec, &error));
  CHECK(error.find("increasing") != std::string::npos);
}

TEST(ShapesWhoseSizeOverflowsAreRefused) {
  // (2^63 + 1) * 3 * 2 * 2 is 12 in 64-bit arithmetic: the table holds 12 values
  // but its shape claims far more.
  SurfaceSpec spec;
  std::string error;
  const std::string file = TensorFile({0.5, 0.5, 0.5}, 0.1, {360.0f, 830.0f},
                                      {(uint64_t(1) << 63) + 1, 3, 2, 2, 1});
  CHECK(!MeasuredBsdfToOpenPbr(file, &spec, &error));
}

int main() { return RUN_ALL_TESTS(); }
