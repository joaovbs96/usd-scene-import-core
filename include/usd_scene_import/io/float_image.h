// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// A float RGB image in memory and a PFM reader. No OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_FLOAT_IMAGE_H
#define USD_SCENE_IMPORT_IO_FLOAT_IMAGE_H

#include <cstddef>
#include <string>
#include <vector>

namespace usd_scene_import {

// Linear RGB floats, three per pixel, rows from the top.
struct FloatImage {
  int width = 0;
  int height = 0;
  std::vector<float> rgb;

  size_t PixelCount() const { return static_cast<size_t>(width) * static_cast<size_t>(height); }
  float* Pixel(int x, int y) { return &rgb[(static_cast<size_t>(y) * width + x) * 3]; }
  const float* Pixel(int x, int y) const { return &rgb[(static_cast<size_t>(y) * width + x) * 3]; }
};

// Reads the bytes of a PFM file ("PF" rgb or "Pf" grey; a negative scale marks
// little-endian samples and |scale| multiplies them, as pbrt does; rows are
// stored bottom to top). Greys are repeated into three channels. False and
// `error` (which never quotes file bytes) for anything that is not a
// well-formed PFM of finite samples, or whose width or height exceeds
// `max_side` or pixel count exceeds `max_pixels`; the size is checked before
// any allocation.
bool ReadPfm(const std::string& bytes, int max_side, size_t max_pixels, FloatImage* image,
             std::string* error);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_FLOAT_IMAGE_H
