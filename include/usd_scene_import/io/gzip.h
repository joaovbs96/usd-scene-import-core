// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// gzip decompression through zlib, when the build found it. No OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_GZIP_H
#define USD_SCENE_IMPORT_IO_GZIP_H

#include <cstddef>
#include <string>
#include <string_view>

namespace usd_scene_import {

// True for bytes that start with the gzip magic number.
bool IsGzip(std::string_view bytes);

// True when this build can decompress (zlib was found at configure time).
bool GzipAvailable();

// Decompresses gzip data. `max_bytes` bounds the output (a small file can
// expand a thousandfold). Returns false and sets `error` when zlib is not in
// the build, the data is corrupt or truncated, or the output would exceed the
// bound.
bool Gunzip(std::string_view in, size_t max_bytes, std::string* out, std::string* error);

// Decompresses one zlib stream (the format of Mitsuba .serialized meshes).
// Data after the end of the stream is ignored. Same bound and errors as
// Gunzip.
bool Unzlib(std::string_view in, size_t max_bytes, std::string* out, std::string* error);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_GZIP_H
