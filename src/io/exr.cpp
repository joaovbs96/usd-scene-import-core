// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/exr.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <vector>

#include "tinyexr.h"
#include "usd_scene_import/io/file_read.h"

namespace usd_scene_import {

namespace {

namespace fs = std::filesystem;

// The `compression` attribute as OpenEXR stores it: name, type, a size of one
// (little-endian int) and the code.
const char kCompressionAttribute[] = "compression\0compression\0\x01\0\0\0";
constexpr size_t kCompressionAttributeSize = sizeof(kCompressionAttribute) - 1;

// tinyexr refuses a header whose compression it cannot decode. To still read
// such a header (its chromaticities, channels and size), the code of every
// compression attribute it would refuse is replaced by NONE in a copy of the
// bytes; the original code of the first one is returned (-1: none replaced).
int MaskUndecodableCompression(const std::string& bytes, std::string* masked) {
  const std::string pattern(kCompressionAttribute, kCompressionAttributeSize);
  int first = -1;
  for (size_t pos = bytes.find(pattern); pos != std::string::npos && pos + kCompressionAttributeSize < bytes.size();
       pos = bytes.find(pattern, pos + 1)) {
    const size_t at = pos + kCompressionAttributeSize;
    const int code = static_cast<unsigned char>(bytes[at]);
    if (ExrCompressionDecodable(code)) continue;
    if (masked->empty()) *masked = bytes;
    (*masked)[at] = static_cast<char>(kExrNone);
    if (first < 0) first = code;
  }
  return first;
}

std::string TinyexrError(int code) {
  switch (code) {
    case TINYEXR_ERROR_INVALID_MAGIC_NUMBER:
      return "the file is not an OpenEXR image";
    case TINYEXR_ERROR_INVALID_EXR_VERSION:
      return "the OpenEXR version is not supported";
    case TINYEXR_ERROR_INVALID_HEADER:
      return "the OpenEXR header is not well formed";
    case TINYEXR_ERROR_UNSUPPORTED_FORMAT:
    case TINYEXR_ERROR_UNSUPPORTED_FEATURE:
      return "the OpenEXR image uses a feature this reader does not support";
    case TINYEXR_ERROR_DATA_TOO_LARGE:
      return "the OpenEXR image is too large";
    default:
      return "the OpenEXR image is damaged or truncated";
  }
}

float HalfToFloat(std::uint16_t h) {
  const std::uint32_t sign = static_cast<std::uint32_t>(h & 0x8000u) << 16;
  const std::uint32_t exponent = (h >> 10) & 0x1fu;
  std::uint32_t mantissa = h & 0x3ffu;
  std::uint32_t bits;
  if (exponent == 0) {
    if (mantissa == 0) {
      bits = sign;
    } else {  // subnormal: normalise the mantissa
      std::uint32_t shift = 0;
      while (!(mantissa & 0x400u)) {
        mantissa <<= 1;
        ++shift;
      }
      bits = sign | ((113u - shift) << 23) | ((mantissa & 0x3ffu) << 13);
    }
  } else if (exponent == 31) {
    bits = sign | 0x7f800000u | (mantissa << 13);
  } else {
    bits = sign | ((exponent + 112u) << 23) | (mantissa << 13);
  }
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}

float Sample(const unsigned char* plane, int type, size_t i) {
  if (type == TINYEXR_PIXELTYPE_HALF) {
    std::uint16_t h;
    std::memcpy(&h, plane + i * 2, 2);
    return HalfToFloat(h);
  }
  if (type == TINYEXR_PIXELTYPE_FLOAT) {
    float f;
    std::memcpy(&f, plane + i * 4, 4);
    return f;
  }
  std::uint32_t u;
  std::memcpy(&u, plane + i * 4, 4);
  return static_cast<float>(u);
}

void CopyHeader(const EXRHeader& in, int compression, ExrHeader* out) {
  *out = ExrHeader();
  // 0 for a window whose size does not fit an int.
  const int64_t width = int64_t(in.data_window.max_x) - in.data_window.min_x + 1;
  const int64_t height = int64_t(in.data_window.max_y) - in.data_window.min_y + 1;
  out->width = width >= 1 && width <= INT32_MAX ? static_cast<int>(width) : 0;
  out->height = height >= 1 && height <= INT32_MAX ? static_cast<int>(height) : 0;
  out->compression = compression;
  out->tiled = in.tiled != 0;
  out->tile_width = in.tile_size_x;
  out->tile_height = in.tile_size_y;
  out->deep = in.non_image != 0;
  out->multipart = in.multipart != 0;
  for (int c = 0; c < in.num_channels; ++c) {
    ExrChannel channel;
    channel.name = in.channels[c].name;
    channel.type = static_cast<ExrPixelType>(in.channels[c].pixel_type);
    channel.x_sampling = in.channels[c].x_sampling;
    channel.y_sampling = in.channels[c].y_sampling;
    out->channels.push_back(channel);
  }
  for (int a = 0; a < in.num_custom_attributes; ++a) {
    const EXRAttribute& attribute = in.custom_attributes[a];
    if (std::strcmp(attribute.name, "chromaticities") == 0 &&
        std::strcmp(attribute.type, "chromaticities") == 0 && attribute.size == 32) {
      std::memcpy(out->chromaticities, attribute.value, 32);
      out->has_chromaticities = true;
      break;
    }
  }
}

// Multi-part headers, freed on scope exit.
struct PartHeaders {
  EXRHeader** headers = nullptr;
  int count = 0;
  ~PartHeaders() {
    for (int i = 0; i < count; ++i) {
      FreeEXRHeader(headers[i]);
      std::free(headers[i]);
    }
    std::free(headers);
  }
};

bool CheckLimits(const ExrHeader& h, const ExrLimits& limits, size_t* decoded, std::string* error) {
  if (!ExrCompressionDecodable(h.compression)) {
    const std::string name = ExrCompressionName(h.compression);
    *error = "the OpenEXR image uses " +
             (name == "unknown" ? "an unknown compression (code " + std::to_string(h.compression) + ")"
                                : name + " compression") +
             ", which this reader cannot decode";
    return false;
  }
  if (h.deep) {
    *error = "the OpenEXR image is a deep image, which this reader does not read";
    return false;
  }
  if (h.width < 1 || h.height < 1) {
    *error = "the OpenEXR image has an empty data window";
    return false;
  }
  if (h.width > limits.max_side || h.height > limits.max_side) {
    *error = "the OpenEXR image is larger than the size limit of " + std::to_string(limits.max_side) +
             " pixels a side";
    return false;
  }
  // tinyexr allocates whole tiles, so the tiles must also fit the limits.
  if (h.tiled && (h.tile_width < 1 || h.tile_height < 1 || h.tile_width > limits.max_side ||
                  h.tile_height > limits.max_side)) {
    *error = "the OpenEXR image has tiles beyond the size limit";
    return false;
  }
  if (h.channels.empty()) {
    *error = "the OpenEXR image has no channels";
    return false;
  }
  if (static_cast<int>(h.channels.size()) > limits.max_channels) {
    *error = "the OpenEXR image has more than " + std::to_string(limits.max_channels) + " channels";
    return false;
  }
  for (const ExrChannel& c : h.channels)
    if (c.x_sampling != 1 || c.y_sampling != 1) {
      *error = "the OpenEXR image has subsampled channels, which this reader does not read";
      return false;
    }
  size_t w = static_cast<size_t>(h.width), ht = static_cast<size_t>(h.height);
  if (h.tiled) {  // the image rounded up to whole tiles
    const size_t tw = static_cast<size_t>(h.tile_width), th = static_cast<size_t>(h.tile_height);
    w = (w + tw - 1) / tw * tw;
    ht = (ht + th - 1) / th * th;
  }
  const size_t bytes = w * ht * h.channels.size() * sizeof(float);
  if (bytes > limits.max_decoded_bytes || *decoded > limits.max_decoded_bytes - bytes) {
    *error = "the OpenEXR image is larger than the size limit";
    return false;
  }
  *decoded += bytes;
  return true;
}

// The pixels of one decoded part, as float planes.
void CopyPixels(const EXRHeader& header, const EXRImage& in, ExrImage* out) {
  const int w = out->header.width, h = out->header.height;
  const size_t pixels = static_cast<size_t>(w) * static_cast<size_t>(h);
  out->planes.assign(static_cast<size_t>(header.num_channels), std::vector<float>(pixels, 0.0f));
  for (int c = 0; c < header.num_channels; ++c) {
    const int type = header.pixel_types[c];
    std::vector<float>& plane = out->planes[static_cast<size_t>(c)];
    if (!header.tiled) {
      for (size_t i = 0; i < pixels; ++i) plane[i] = Sample(in.images[c], type, i);
      continue;
    }
    for (int t = 0; t < in.num_tiles; ++t) {
      const EXRTile& tile = in.tiles[t];
      const size_t x0 = static_cast<size_t>(tile.offset_x) * static_cast<size_t>(header.tile_size_x);
      const size_t y0 = static_cast<size_t>(tile.offset_y) * static_cast<size_t>(header.tile_size_y);
      for (int j = 0; j < tile.height; ++j)
        for (int i = 0; i < tile.width; ++i) {
          const size_t x = x0 + static_cast<size_t>(i), y = y0 + static_cast<size_t>(j);
          if (x >= static_cast<size_t>(w) || y >= static_cast<size_t>(h)) continue;
          plane[y * static_cast<size_t>(w) + x] = Sample(
              tile.images[c], type,
              static_cast<size_t>(j) * static_cast<size_t>(header.tile_size_x) + static_cast<size_t>(i));
        }
    }
  }
}

// Scanlines per chunk, as tinyexr counts them.
int LinesPerChunk(int compression) {
  switch (compression) {
    case kExrZip:
    case kExrPxr24: return 16;
    case kExrPiz:
    case kExrB44:
    case kExrB44a: return 32;
    default: return 1;
  }
}

// The size of a level of a tiled image, as tinyexr computes it.
int64_t LevelSize(int64_t top, int level, int rounding) {
  const int64_t b = int64_t(1) << level;
  int64_t size = top / b;
  if (rounding == TINYEXR_TILE_ROUND_UP && size * b < top) ++size;
  return size < 1 ? 1 : size;
}

int LevelCount(int64_t size, int rounding) {
  int floor = 0;
  while ((int64_t(1) << (floor + 1)) <= size) ++floor;
  const bool exact = (int64_t(1) << floor) == size;
  return (rounding == TINYEXR_TILE_ROUND_DOWN || exact ? floor : floor + 1) + 1;
}

uint64_t ReadLe(const std::string& bytes, size_t at, int n) {
  uint64_t v = 0;
  for (int i = n - 1; i >= 0; --i) v = v << 8 | static_cast<unsigned char>(bytes[at + static_cast<size_t>(i)]);
  return v;
}

int32_t ReadInt(const std::string& bytes, size_t at) {
  return static_cast<int32_t>(static_cast<uint32_t>(ReadLe(bytes, at, 4)));
}

// tinyexr sizes its offset tables from the header before it reads them, reads
// the offsets of a multi-part file without bounds checks, and places each chunk
// where the chunk's own coordinates say, without checking that every scanline
// block or tile is written; the rest of its buffers stay uninitialised. So the
// offset tables are checked here first: each part has exactly the chunks its
// header implies, every offset points at a chunk inside the file, and the
// chunks' coordinates cover every block once (scanline chunks in the order of
// the table). Missing offsets, which tinyexr would try to reconstruct, are
// refused. `table` is where the offset
// tables start. Tiled images also bound the tiles tinyexr allocates, one whole
// tile per tile of every level.
bool CheckChunks(const std::string& bytes, const std::vector<const EXRHeader*>& parts, size_t table,
                 bool multipart, const ExrLimits& limits, std::string* error) {
  struct Level {
    int lx, ly;
    uint64_t nx, ny, first;
  };
  struct Part {
    std::vector<Level> levels;  // tiled
    uint64_t blocks = 0;
  };
  std::vector<Part> layout(parts.size());
  uint64_t total = 0;
  uint64_t tile_memory = 0;  // of every tiled part
  const uint64_t max_blocks = bytes.size() / 8;
  for (size_t p = 0; p < parts.size(); ++p) {
    const EXRHeader& h = *parts[p];
    Part& part = layout[p];
    const int64_t w = int64_t(h.data_window.max_x) - h.data_window.min_x + 1;
    const int64_t ht = int64_t(h.data_window.max_y) - h.data_window.min_y + 1;
    if (!h.tiled) {
      const int64_t lines = LinesPerChunk(h.compression_type);
      part.blocks = static_cast<uint64_t>((ht + lines - 1) / lines);
    } else {
      const int rounding = h.tile_rounding_mode;
      const auto tw = static_cast<uint64_t>(h.tile_size_x), th = static_cast<uint64_t>(h.tile_size_y);
      auto add = [&](int lx, int ly) {
        const auto lw = static_cast<uint64_t>(LevelSize(w, lx, rounding));
        const auto lh = static_cast<uint64_t>(LevelSize(ht, ly, rounding));
        part.levels.push_back({lx, ly, (lw + tw - 1) / tw, (lh + th - 1) / th, part.blocks});
        part.blocks += part.levels.back().nx * part.levels.back().ny;
      };
      if (h.tile_level_mode == TINYEXR_TILE_ONE_LEVEL) {
        add(0, 0);
      } else if (h.tile_level_mode == TINYEXR_TILE_MIPMAP_LEVELS) {
        const int n = LevelCount(w > ht ? w : ht, rounding);
        for (int l = 0; l < n; ++l) add(l, l);
      } else if (h.tile_level_mode == TINYEXR_TILE_RIPMAP_LEVELS) {
        const int nx = LevelCount(w, rounding), ny = LevelCount(ht, rounding);
        for (int ly = 0; ly < ny; ++ly)
          for (int lx = 0; lx < nx; ++lx) add(lx, ly);
      } else {
        *error = "the OpenEXR header is not well formed";
        return false;
      }
      const uint64_t tile_bytes = tw * th * static_cast<uint64_t>(h.num_channels) * sizeof(float);
      const uint64_t budget = limits.max_decoded_bytes - tile_memory;
      if (part.blocks > budget / tile_bytes) {
        *error = "the OpenEXR image is larger than the size limit";
        return false;
      }
      tile_memory += part.blocks * tile_bytes;
    }
    if (h.chunk_count != 0 || multipart) {
      if (h.chunk_count < 0 || static_cast<uint64_t>(h.chunk_count) != part.blocks) {
        *error = "the OpenEXR image is damaged or truncated";
        return false;
      }
    }
    total += part.blocks;
    if (total > max_blocks) {
      *error = "the OpenEXR image is damaged or truncated";
      return false;
    }
  }
  if (table > bytes.size() || total * 8 > bytes.size() - table) {
    *error = "the OpenEXR image is damaged or truncated";
    return false;
  }
  const size_t chunks = table + static_cast<size_t>(total) * 8;
  size_t entry = table;
  for (size_t p = 0; p < parts.size(); ++p) {
    const EXRHeader& h = *parts[p];
    const Part& part = layout[p];
    const size_t head = (multipart ? 4 : 0) + (h.tiled ? 20 : 8);
    std::vector<bool> seen(static_cast<size_t>(part.blocks), false);
    for (uint64_t c = 0; c < part.blocks; ++c, entry += 8) {
      const uint64_t offset = ReadLe(bytes, entry, 8);
      if (offset < chunks || offset > bytes.size() || bytes.size() - offset < head) {
        *error = "the OpenEXR image is damaged or truncated";
        return false;
      }
      size_t at = static_cast<size_t>(offset);
      if (multipart) {
        if (ReadInt(bytes, at) != static_cast<int32_t>(p)) {
          *error = "the OpenEXR image is damaged or truncated";
          return false;
        }
        at += 4;
      }
      int64_t block = -1;
      if (!h.tiled) {
        const int64_t lines = LinesPerChunk(h.compression_type);
        const int64_t y = int64_t(ReadInt(bytes, at)) - h.data_window.min_y;
        // The table lists scanline chunks from the top; tinyexr places
        // uncompressed ones by their place in it, the others by their y.
        if (y >= 0 && y % lines == 0 && static_cast<uint64_t>(y / lines) == c) block = y / lines;
      } else {
        const int32_t tx = ReadInt(bytes, at), ty = ReadInt(bytes, at + 4);
        const int32_t lx = ReadInt(bytes, at + 8), ly = ReadInt(bytes, at + 12);
        for (const Level& l : part.levels)
          if (l.lx == lx && l.ly == ly && tx >= 0 && ty >= 0 && static_cast<uint64_t>(tx) < l.nx &&
              static_cast<uint64_t>(ty) < l.ny)
            block = static_cast<int64_t>(l.first + static_cast<uint64_t>(ty) * l.nx + static_cast<uint64_t>(tx));
      }
      if (block < 0 || seen[static_cast<size_t>(block)]) {
        *error = "the OpenEXR image is damaged or truncated";
        return false;
      }
      seen[static_cast<size_t>(block)] = true;
    }
  }
  return true;
}

// tinyexr parses every header of a multi-part file as if it had the bytes
// from that header to the end of the file plus the lengths of the headers
// before it, so an attribute of a later header can lead it past the end. The
// headers are walked here first: each attribute's name, type, length and
// value, and the empty header that ends the list, must lie inside the file.
bool MultipartHeadersFit(const std::string& bytes) {
  size_t pos = 8;
  for (;;) {  // a header
    if (pos >= bytes.size()) return false;
    if (bytes[pos] == '\0') return true;  // the empty header after the last one
    for (;;) {  // an attribute
      if (pos >= bytes.size()) return false;
      if (bytes[pos] == '\0') {
        ++pos;
        break;
      }
      for (int text = 0; text < 2; ++text) {  // name and type
        const size_t end = bytes.find('\0', pos);
        if (end == std::string::npos) return false;
        pos = end + 1;
      }
      if (bytes.size() - pos < 4) return false;
      const uint64_t length = ReadLe(bytes, pos, 4);
      pos += 4;
      if (length > bytes.size() - pos) return false;
      pos += static_cast<size_t>(length);
    }
  }
}

}  // namespace

const char* ExrCompressionName(int compression) {
  switch (compression) {
    case kExrNone: return "NONE";
    case kExrRle: return "RLE";
    case kExrZips: return "ZIPS";
    case kExrZip: return "ZIP";
    case kExrPiz: return "PIZ";
    case kExrPxr24: return "PXR24";
    case kExrB44: return "B44";
    case kExrB44a: return "B44A";
    case kExrDwaa: return "DWAA";
    case kExrDwab: return "DWAB";
    case kExrHtj2k256: return "HTJ2K256";
    case kExrHtj2k32: return "HTJ2K32";
    default: return "unknown";
  }
}

bool ExrCompressionDecodable(int compression) {
  return compression >= kExrNone && compression <= kExrB44a;
}

bool ReadExrHeader(const std::string& bytes, ExrHeader* header, std::string* error) {
  const auto* data = reinterpret_cast<const unsigned char*>(bytes.data());
  EXRVersion version;
  if (ParseEXRVersionFromMemory(&version, data, bytes.size()) != TINYEXR_SUCCESS) {
    *error = "the file is not an OpenEXR image";
    return false;
  }
  std::string masked;
  const int masked_code = MaskUndecodableCompression(bytes, &masked);
  const std::string& parsed = masked.empty() ? bytes : masked;
  EXRHeader exr;
  InitEXRHeader(&exr);
  const char* err = nullptr;
  const int rc = ParseEXRHeaderFromMemory(&exr, &version, reinterpret_cast<const unsigned char*>(parsed.data()),
                                          parsed.size(), &err);
  if (err) FreeEXRErrorMessage(err);
  if (rc != TINYEXR_SUCCESS) {
    FreeEXRHeader(&exr);
    // tinyexr does not parse every deep header; the version field marks them.
    *error = version.non_image ? "the OpenEXR image is a deep image, which this reader does not read"
                               : TinyexrError(rc);
    return false;
  }
  CopyHeader(exr, masked_code >= 0 ? masked_code : exr.compression_type, header);
  FreeEXRHeader(&exr);
  return true;
}

bool ReadExrHeaderFile(const std::string& path, size_t max_bytes, ExrHeader* header,
                       std::string* error) {
  std::string why = NetworkPathRefusal(path);
  if (why.empty()) why = LocalFileRefusal(path);
  if (!why.empty()) {
    *error = why;
    return false;
  }
  std::error_code ec;
  if (!fs::is_regular_file(fs::u8path(path), ec)) {
    *error = "the file does not exist";
    return false;
  }
  std::ifstream in(fs::u8path(path), std::ios::binary);
  if (!in) {
    *error = "the file cannot be opened";
    return false;
  }
  std::string bytes(max_bytes, '\0');
  in.read(&bytes[0], static_cast<std::streamsize>(bytes.size()));
  bytes.resize(static_cast<size_t>(in.gcount()));
  return ReadExrHeader(bytes, header, error);
}

bool ReadExr(const std::string& bytes, const ExrLimits& limits, ExrImage* image, std::string* error) {
  *image = ExrImage();
  ExrHeader first;
  if (!ReadExrHeader(bytes, &first, error)) return false;
  size_t decoded = 0;
  if (!CheckLimits(first, limits, &decoded, error)) return false;

  const auto* data = reinterpret_cast<const unsigned char*>(bytes.data());
  EXRVersion version;
  ParseEXRVersionFromMemory(&version, data, bytes.size());
  const char* err = nullptr;
  int rc;
  if (version.multipart) {
    // tinyexr decodes every part of a multi-part file; each is checked first.
    PartHeaders parts;
    if (!MultipartHeadersFit(bytes)) {
      *error = TinyexrError(TINYEXR_ERROR_INVALID_HEADER);
      return false;
    }
    rc = ParseEXRMultipartHeaderFromMemory(&parts.headers, &parts.count, &version, data, bytes.size(), &err);
    if (err) FreeEXRErrorMessage(err);
    err = nullptr;
    if (rc != TINYEXR_SUCCESS || parts.count < 1) {
      *error = TinyexrError(rc);
      return false;
    }
    for (int i = 1; i < parts.count; ++i) {
      ExrHeader part;
      CopyHeader(*parts.headers[i], parts.headers[i]->compression_type, &part);
      if (!CheckLimits(part, limits, &decoded, error)) {
        *error = "another part of the multi-part file cannot be read: " + *error;
        return false;
      }
    }
    std::vector<const EXRHeader*> headers(parts.headers, parts.headers + parts.count);
    size_t table = 8 + 1;
    for (const EXRHeader* h : headers) table += h->header_len;
    if (!CheckChunks(bytes, headers, table, true, limits, error)) return false;
    std::vector<EXRImage> images(static_cast<size_t>(parts.count));
    for (EXRImage& i : images) InitEXRImage(&i);
    rc = LoadEXRMultipartImageFromMemory(images.data(), const_cast<const EXRHeader**>(parts.headers),
                                         static_cast<unsigned int>(parts.count), data, bytes.size(), &err);
    if (err) FreeEXRErrorMessage(err);
    if (rc == TINYEXR_SUCCESS) {
      image->header = first;
      CopyPixels(*parts.headers[0], images[0], image);
    }
    for (EXRImage& i : images) FreeEXRImage(&i);
  } else {
    EXRHeader header;
    InitEXRHeader(&header);
    rc = ParseEXRHeaderFromMemory(&header, &version, data, bytes.size(), &err);
    if (err) FreeEXRErrorMessage(err);
    err = nullptr;
    if (rc == TINYEXR_SUCCESS &&
        !CheckChunks(bytes, {&header}, 8 + size_t(header.header_len), false, limits, error)) {
      FreeEXRHeader(&header);
      return false;
    }
    if (rc == TINYEXR_SUCCESS) {
      EXRImage exr;
      InitEXRImage(&exr);
      rc = LoadEXRImageFromMemory(&exr, &header, data, bytes.size(), &err);
      if (err) FreeEXRErrorMessage(err);
      if (rc == TINYEXR_SUCCESS) {
        image->header = first;
        CopyPixels(header, exr, image);
      }
      FreeEXRImage(&exr);
    }
    FreeEXRHeader(&header);
  }
  if (rc != TINYEXR_SUCCESS) {
    *error = TinyexrError(rc);
    *image = ExrImage();
    return false;
  }
  return true;
}

}  // namespace usd_scene_import
