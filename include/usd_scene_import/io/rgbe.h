// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Radiance RGBE (.hdr) images in memory, through the vendored stb_image and
// stb_image_write. No OpenUSD here.
//
// RGBE keeps three 8-bit mantissas and one shared 8-bit exponent per pixel: a
// relative precision of about 0.4 % of the brightest channel, no negative
// values and no alpha. Values are rounded to the nearest mantissa; readers that
// decode as `mantissa * 2^(exponent - 136)` (stb_image, which OpenUSD's Hio
// uses, and DecodeRadianceHdr) then get an unbiased result.

#ifndef USD_SCENE_IMPORT_IO_RGBE_H
#define USD_SCENE_IMPORT_IO_RGBE_H

#include <string>

#include "usd_scene_import/io/float_image.h"

namespace usd_scene_import {

// The bytes of a .hdr file ("#?RADIANCE", `FORMAT=32-bit_rle_rgbe`, `-Y h +X
// w`, scanlines in the run-length layout for widths of 8 to 32767 and flat
// otherwise). Negative and non-finite values are written as 0.
std::string EncodeRadianceHdr(const FloatImage& image);

// Decodes a .hdr file in the 32-bit_rle_rgbe format written with `-Y h +X w`
// (flat, or the new run-length layout). False and `error` (no file bytes
// quoted) for anything else, data that ends early, or an image above
// `max_pixels`.
bool DecodeRadianceHdr(const std::string& bytes, size_t max_pixels, FloatImage* image,
                       std::string* error);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_RGBE_H
