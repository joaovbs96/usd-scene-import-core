// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/float_image.h"

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "usd_scene_import/io/number.h"

namespace usd_scene_import {

bool ReadPfm(const std::string& bytes, int max_side, size_t max_pixels, FloatImage* image,
             std::string* error) {
  size_t pos = 0;
  auto token = [&](std::string* out) {
    while (pos < bytes.size() && std::isspace(static_cast<unsigned char>(bytes[pos]))) ++pos;
    const size_t start = pos;
    while (pos < bytes.size() && !std::isspace(static_cast<unsigned char>(bytes[pos]))) ++pos;
    if (pos == start || pos - start > 32) return false;
    *out = bytes.substr(start, pos - start);
    return true;
  };
  auto fail = [&](const char* why) {
    *error = std::string("not a usable PFM image: ") + why;
    return false;
  };
  std::string magic, w_text, h_text, scale_text;
  if (!token(&magic) || !token(&w_text) || !token(&h_text) || !token(&scale_text))
    return fail("the header is incomplete");
  if (magic != "PF" && magic != "Pf") return fail("the magic number is not PF or Pf");
  const int channels = magic == "PF" ? 3 : 1;
  char* end = nullptr;
  const long w = std::strtol(w_text.c_str(), &end, 10);
  if (*end != 0) return fail("the width is not a number");
  const long h = std::strtol(h_text.c_str(), &end, 10);
  if (*end != 0) return fail("the height is not a number");
  // Not strtod: the header is in the C locale whatever the process locale is.
  double scale = 0;
  size_t used = 0;
  if (!ParseCNumber(scale_text, &scale, &used) || used != scale_text.size() || scale == 0 ||
      !std::isfinite(scale))
    return fail("the scale is not valid");
  if (w < 1 || h < 1) return fail("the size is not positive");
  if (w > max_side || h > max_side) return fail("the image is larger than the size limit");
  const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
  if (count > max_pixels) return fail("the image is larger than the size limit");
  ++pos;  // exactly one whitespace character ends the header
  if (bytes.size() < pos || bytes.size() - pos != count * channels * sizeof(float))
    return fail("the data size does not match the header");

  const bool little = scale < 0;
  const float multiplier = static_cast<float>(std::fabs(scale));
  const unsigned char* data = reinterpret_cast<const unsigned char*>(bytes.data()) + pos;
  const uint32_t probe = 1;
  const bool host_little = *reinterpret_cast<const unsigned char*>(&probe) == 1;
  auto read = [&](size_t index) {
    uint32_t bits;
    std::memcpy(&bits, data + index * sizeof(float), sizeof(bits));
    if (little != host_little)
      bits = (bits >> 24) | ((bits >> 8) & 0xff00u) | ((bits << 8) & 0xff0000u) | (bits << 24);
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
  };

  FloatImage out;
  out.width = static_cast<int>(w);
  out.height = static_cast<int>(h);
  out.rgb.resize(count * 3);
  for (long y = 0; y < h; ++y) {
    const size_t stored_row = static_cast<size_t>(h - 1 - y);
    for (long x = 0; x < w; ++x) {
      const size_t index = (stored_row * static_cast<size_t>(w) + static_cast<size_t>(x)) * channels;
      float* dst = out.Pixel(static_cast<int>(x), static_cast<int>(y));
      for (int k = 0; k < 3; ++k) {
        const float v = read(index + (channels == 3 ? static_cast<size_t>(k) : 0));
        if (!std::isfinite(v)) return fail("a sample is not a finite number");
        dst[k] = v * multiplier;
      }
    }
  }
  *image = std::move(out);
  return true;
}

}  // namespace usd_scene_import
