// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// OpenEXR images in memory, decoded with the vendored tinyexr. No OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_EXR_H
#define USD_SCENE_IMPORT_IO_EXR_H

#include <cstddef>
#include <string>
#include <vector>

namespace usd_scene_import {

// OpenEXR's compression codes (the `compression` attribute).
enum ExrCompression {
  kExrNone = 0,
  kExrRle = 1,
  kExrZips = 2,
  kExrZip = 3,
  kExrPiz = 4,
  kExrPxr24 = 5,
  kExrB44 = 6,
  kExrB44a = 7,
  kExrDwaa = 8,
  kExrDwab = 9,
  kExrHtj2k256 = 10,
  kExrHtj2k32 = 11,
};

// The name of a compression code ("PIZ", "DWAA", ...), or "unknown".
const char* ExrCompressionName(int compression);

// Whether ReadExr decodes the pixels of this compression: NONE, RLE, ZIPS,
// ZIP, PIZ, PXR24, B44 and B44A. DWAA, DWAB, HTJ2K256, HTJ2K32 and any other
// code are not decoded.
bool ExrCompressionDecodable(int compression);

enum class ExrPixelType { kUint = 0, kHalf = 1, kFloat = 2 };

struct ExrChannel {
  std::string name;
  ExrPixelType type = ExrPixelType::kHalf;
  int x_sampling = 1;
  int y_sampling = 1;
};

// The header of an OpenEXR file's first part.
struct ExrHeader {
  int width = 0;   // of the data window
  int height = 0;
  int compression = kExrNone;
  bool tiled = false;
  int tile_width = 0;  // tiled files
  int tile_height = 0;
  bool deep = false;
  bool multipart = false;
  std::vector<ExrChannel> channels;  // in the file's order (sorted by name)
  bool has_chromaticities = false;
  float chromaticities[8] = {};  // red, green, blue and white x, y
};

// Parses the header of the first part of an OpenEXR file from its bytes (a
// prefix that holds the whole header is enough). It also parses headers whose
// pixels ReadExr does not decode (other compressions, deep, tiled or multipart
// files). False and `error`, which never quotes file bytes, when the bytes are
// not a well-formed OpenEXR header.
bool ReadExrHeader(const std::string& bytes, ExrHeader* header, std::string* error);

// Reads at most the first `max_bytes` of a local file (see file_read.h for the
// paths that are refused) and parses its header as ReadExrHeader does.
bool ReadExrHeaderFile(const std::string& path, size_t max_bytes, ExrHeader* header,
                       std::string* error);

// Limits that ReadExr checks from the header, before it decodes any pixel.
struct ExrLimits {
  int max_side = 16384;                       // width and height of the data window
  int max_channels = 64;
  size_t max_decoded_bytes = size_t(1) << 30;  // the pixels of all channels, as floats
};

// The pixels of the first part: one plane of width * height floats per channel
// of header.channels, rows from the top of the data window. Half samples are
// converted exactly; unsigned integers become the float nearest to them.
struct ExrImage {
  ExrHeader header;
  std::vector<std::vector<float>> planes;
};

// Decodes a scanline or tiled (first level) OpenEXR image from its bytes;
// `image` is emptied first.
// False and `error`, which never quotes file bytes, for bytes that are not a
// well-formed OpenEXR file, a compression ExrCompressionDecodable refuses
// (the error names it), deep images, subsampled channels, a size beyond
// `limits`, offset tables that do not point at every chunk once, or data that
// cannot be decoded.
bool ReadExr(const std::string& bytes, const ExrLimits& limits, ExrImage* image,
             std::string* error);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_EXR_H
