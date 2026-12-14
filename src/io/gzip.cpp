// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/gzip.h"

#include <cstring>
#include <string>

#ifdef USD_SCENE_IMPORT_HAVE_ZLIB
#include <zlib.h>
#endif

namespace usd_scene_import {

bool IsGzip(std::string_view bytes) {
  return bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0x1f &&
         static_cast<unsigned char>(bytes[1]) == 0x8b;
}

#ifdef USD_SCENE_IMPORT_HAVE_ZLIB

bool GzipAvailable() { return true; }

namespace {

// `window_bits` selects the wrapper: 15 + 16 gzip, 15 zlib. `what` names the
// format in messages.
bool InflateWrapped(int window_bits, const char* what, std::string_view in, size_t max_bytes,
                    std::string* out, std::string* error) {
  z_stream zs;
  std::memset(&zs, 0, sizeof(zs));
  if (inflateInit2(&zs, window_bits) != Z_OK) {
    *error = std::string("cannot start ") + what + " decompression";
    return false;
  }
  std::string result;
  unsigned char buffer[1 << 16];
  size_t offset = 0;
  int status = Z_OK;
  bool ok = true;
  while (status != Z_STREAM_END) {
    if (zs.avail_in == 0) {
      if (offset >= in.size()) {
        *error = std::string(what) + " data is truncated";
        ok = false;
        break;
      }
      const size_t chunk = in.size() - offset > (1u << 30) ? (1u << 30) : in.size() - offset;
      zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(in.data() + offset));
      zs.avail_in = static_cast<uInt>(chunk);
      offset += chunk;
    }
    zs.next_out = buffer;
    zs.avail_out = sizeof(buffer);
    status = inflate(&zs, Z_NO_FLUSH);
    if (status != Z_OK && status != Z_STREAM_END) {
      *error = std::string(what) + " data is corrupt";
      ok = false;
      break;
    }
    const size_t produced = sizeof(buffer) - zs.avail_out;
    if (result.size() + produced > max_bytes) {
      *error = std::string(what) + " data expands beyond the size limit";
      ok = false;
      break;
    }
    result.append(reinterpret_cast<char*>(buffer), produced);
  }
  inflateEnd(&zs);
  if (ok) *out = std::move(result);
  return ok;
}

}  // namespace

bool Gunzip(std::string_view in, size_t max_bytes, std::string* out, std::string* error) {
  return InflateWrapped(15 + 16, "gzip", in, max_bytes, out, error);
}

bool Unzlib(std::string_view in, size_t max_bytes, std::string* out, std::string* error) {
  return InflateWrapped(15, "zlib", in, max_bytes, out, error);
}

#else

bool GzipAvailable() { return false; }

bool Gunzip(std::string_view, size_t, std::string*, std::string* error) {
  *error = "this build has no zlib, so gzip files cannot be read";
  return false;
}

bool Unzlib(std::string_view, size_t, std::string*, std::string* error) {
  *error = "this build has no zlib, so compressed data cannot be read";
  return false;
}

#endif

}  // namespace usd_scene_import
