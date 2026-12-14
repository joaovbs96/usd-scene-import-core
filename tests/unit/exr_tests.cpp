// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The OpenEXR reader: headers, chromaticities, the codecs it decodes and the
// ones it refuses, half and unsigned samples, limits and damaged files. The
// files in tests/data/exr were written by OpenEXR (through oiiotool); others
// are built in memory, uncompressed.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "test_support.h"
#include "usd_scene_import/io/exr.h"

using namespace usd_scene_import;

namespace {

std::string Data(const std::string& name) {
  std::ifstream in(std::string(USD_SCENE_IMPORT_EXR_DATA) + "/" + name, std::ios::binary);
  std::ostringstream s;
  s << in.rdbuf();
  return s.str();
}

struct Channel {
  std::string name;
  int type;  // 0 uint, 1 half, 2 float
};

// An uncompressed scanline OpenEXR file. `channels` must be sorted by name, as
// OpenEXR stores them; value(x, y, c) is the raw sample (bits for half).
std::string WriteExr(int x0, int y0, int w, int h, const std::vector<Channel>& channels,
                     const std::function<std::uint32_t(int, int, size_t)>& value,
                     bool decreasing = false, std::int64_t chunk_count = -1) {
  std::string out;
  auto put = [&](const void* p, size_t size) { out.append(static_cast<const char*>(p), size); };
  auto put_int = [&](std::int32_t v) { put(&v, 4); };
  auto put_text = [&](const char* s) { out.append(s, std::strlen(s) + 1); };
  auto attribute = [&](const char* name, const char* type, const std::string& bytes) {
    put_text(name);
    put_text(type);
    put_int(static_cast<std::int32_t>(bytes.size()));
    out += bytes;
  };
  const unsigned char magic[4] = {0x76, 0x2f, 0x31, 0x01};
  put(magic, 4);
  put_int(2);
  std::string list;
  int pixel_bytes = 0;
  for (const Channel& c : channels) {
    list.append(c.name.c_str(), c.name.size() + 1);
    const std::int32_t fields[4] = {c.type, 0, 1, 1};
    list.append(reinterpret_cast<const char*>(fields), 16);
    pixel_bytes += c.type == 1 ? 2 : 4;
  }
  list.push_back('\0');
  attribute("channels", "chlist", list);
  attribute("compression", "compression", std::string(1, '\0'));
  const std::int32_t window[4] = {x0, y0, x0 + w - 1, y0 + h - 1};
  attribute("dataWindow", "box2i", std::string(reinterpret_cast<const char*>(window), 16));
  attribute("displayWindow", "box2i", std::string(reinterpret_cast<const char*>(window), 16));
  attribute("lineOrder", "lineOrder", std::string(1, decreasing ? '\1' : '\0'));
  const float one = 1.0f, zeros[2] = {0, 0};
  attribute("pixelAspectRatio", "float", std::string(reinterpret_cast<const char*>(&one), 4));
  attribute("screenWindowCenter", "v2f", std::string(reinterpret_cast<const char*>(zeros), 8));
  attribute("screenWindowWidth", "float", std::string(reinterpret_cast<const char*>(&one), 4));
  if (chunk_count >= 0) {
    const auto count = static_cast<std::int32_t>(chunk_count);
    attribute("chunkCount", "int", std::string(reinterpret_cast<const char*>(&count), 4));
  }
  out.push_back('\0');
  const size_t table = out.size();
  out.resize(table + static_cast<size_t>(h) * 8);
  for (int i = 0; i < h; ++i) {
    const int y = decreasing ? h - 1 - i : i;
    const std::uint64_t offset = out.size();
    std::memcpy(&out[table + static_cast<size_t>(y) * 8], &offset, 8);
    put_int(y0 + y);
    put_int(w * pixel_bytes);
    for (size_t c = 0; c < channels.size(); ++c)
      for (int x = 0; x < w; ++x) {
        const std::uint32_t v = value(x, y, c);
        put(&v, channels[c].type == 1 ? 2 : 4);
      }
  }
  return out;
}

// The value of a half by its definition, as a reference.
double HalfValue(std::uint16_t h) {
  const int sign = (h & 0x8000) ? -1 : 1;
  const int exponent = (h >> 10) & 0x1f;
  const int mantissa = h & 0x3ff;
  if (exponent == 0) return sign * std::ldexp(mantissa, -24);
  if (exponent == 31) return mantissa ? NAN : sign * INFINITY;
  return sign * std::ldexp(mantissa | 0x400, exponent - 25);
}

bool SamePlanes(const ExrImage& a, const ExrImage& b) {
  if (a.planes.size() != b.planes.size()) return false;
  for (size_t c = 0; c < a.planes.size(); ++c) {
    if (a.planes[c].size() != b.planes[c].size()) return false;
    if (std::memcmp(a.planes[c].data(), b.planes[c].data(), a.planes[c].size() * 4) != 0) return false;
  }
  return true;
}

bool Read(const std::string& bytes, ExrImage* image, std::string* error,
          const ExrLimits& limits = ExrLimits()) {
  return ReadExr(bytes, limits, image, error);
}

std::string WithCompression(std::string bytes, int code) {
  const std::string pattern("compression\0compression\0\x01\0\0\0", 28);
  const size_t at = bytes.find(pattern);
  if (at != std::string::npos) bytes[at + 28] = static_cast<char>(code);
  return bytes;
}

}  // namespace

TEST(TheHeaderListsChannelsSizeAndCompression) {
  ExrHeader h;
  std::string error;
  CHECK(ReadExrHeader(Data("rgb_half_piz.exr"), &h, &error));
  CHECK_EQ(h.width, 32);
  CHECK_EQ(h.height, 16);
  CHECK_EQ(h.compression, static_cast<int>(kExrPiz));
  CHECK(!h.tiled && !h.deep && !h.multipart && !h.has_chromaticities);
  CHECK_EQ(h.channels.size(), size_t(3));
  if (h.channels.size() == 3) {
    CHECK_EQ(h.channels[0].name, std::string("B"));
    CHECK_EQ(h.channels[2].name, std::string("R"));
    CHECK(h.channels[1].type == ExrPixelType::kHalf);
  }
  CHECK(ReadExrHeader(Data("rgb_half_tiled_piz.exr"), &h, &error));
  CHECK(h.tiled);
  CHECK(ReadExrHeader(Data("rgba_float_zip.exr"), &h, &error));
  CHECK_EQ(h.compression, static_cast<int>(kExrZip));
  CHECK_EQ(h.channels.size(), size_t(4));
  if (!h.channels.empty()) CHECK(h.channels[0].type == ExrPixelType::kFloat);
}

TEST(PizZipAndTiledFilesDecodeToTheUncompressedPixels) {
  std::string error;
  ExrImage none, piz, zip, tiled;
  CHECK(Read(Data("rgb_half_none.exr"), &none, &error));
  CHECK(Read(Data("rgb_half_piz.exr"), &piz, &error));
  CHECK(Read(Data("rgb_half_zip.exr"), &zip, &error));
  CHECK(Read(Data("rgb_half_tiled_piz.exr"), &tiled, &error));
  CHECK_EQ(none.planes.size(), size_t(3));
  CHECK(SamePlanes(none, piz));
  CHECK(SamePlanes(none, zip));
  CHECK(SamePlanes(none, tiled));
  // The pattern's top left corner (R 0.1, G 0.2, B 0.3) plus noise below 0.01.
  if (none.planes.size() == 3) {
    CHECK(none.planes[2][0] >= 0.0999f && none.planes[2][0] < 0.111f);
    CHECK(none.planes[0][0] >= 0.2999f && none.planes[0][0] < 0.311f);
  }
  ExrImage fnone, fzip;
  CHECK(Read(Data("rgba_float_none.exr"), &fnone, &error));
  CHECK(Read(Data("rgba_float_zip.exr"), &fzip, &error));
  CHECK_EQ(fnone.planes.size(), size_t(4));
  CHECK(SamePlanes(fnone, fzip));
}

TEST(ALuminanceFileHasOneYChannel) {
  ExrImage image;
  std::string error;
  CHECK(Read(Data("y_half_piz.exr"), &image, &error));
  CHECK_EQ(image.header.channels.size(), size_t(1));
  if (image.header.channels.size() == 1) CHECK_EQ(image.header.channels[0].name, std::string("Y"));
  CHECK_EQ(image.planes.size(), size_t(1));
  if (!image.planes.empty()) CHECK_EQ(image.planes[0].size(), size_t(32 * 16));
}

TEST(ChromaticitiesAreReadAlsoWhenThePixelsAreNot) {
  const float aces[8] = {0.7347f, 0.2653f, 0.0f, 1.0f, 0.0001f, -0.077f, 0.32168f, 0.33767f};
  for (const char* name : {"aces_half_piz.exr", "aces_half_dwaa.exr"}) {
    ExrHeader h;
    std::string error;
    CHECK(ReadExrHeader(Data(name), &h, &error));
    CHECK(h.has_chromaticities);
    for (int i = 0; i < 8; ++i) CHECK_EQ(h.chromaticities[i], aces[i]);
  }
  ExrHeader h;
  std::string error;
  CHECK(ReadExrHeader(Data("aces_half_dwaa.exr"), &h, &error));
  CHECK_EQ(h.compression, static_cast<int>(kExrDwaa));
  ExrImage image;
  CHECK(Read(Data("aces_half_piz.exr"), &image, &error));
  CHECK(image.header.has_chromaticities);
  CHECK(!Read(Data("aces_half_dwaa.exr"), &image, &error));
  CHECK(error.find("DWAA compression") != std::string::npos);
  CHECK(image.planes.empty());
}

TEST(UndecodableCompressionsAreNamedInTheError) {
  const std::string none = Data("rgb_half_none.exr");
  const struct {
    int code;
    const char* text;
  } cases[] = {{kExrDwaa, "DWAA"}, {kExrDwab, "DWAB"}, {kExrHtj2k256, "HTJ2K256"},
               {kExrHtj2k32, "HTJ2K32"}, {77, "unknown compression (code 77)"},
               {128, "unknown compression (code 128)"}};
  for (const auto& c : cases) {
    const std::string bytes = WithCompression(none, c.code);
    ExrHeader h;
    std::string error;
    CHECK(ReadExrHeader(bytes, &h, &error));
    CHECK_EQ(h.compression, c.code);
    CHECK_EQ(h.width, 32);
    ExrImage image;
    CHECK(!Read(bytes, &image, &error));
    CHECK(error.find(c.text) != std::string::npos);
    CHECK(!ExrCompressionDecodable(c.code));
  }
  for (int code = kExrNone; code <= kExrB44a; ++code) CHECK(ExrCompressionDecodable(code));
  CHECK_EQ(std::string(ExrCompressionName(kExrB44a)), std::string("B44A"));
}

TEST(HalfSamplesConvertExactly) {
  // Every half value, 256 x 256, as one channel.
  const std::string bytes = WriteExr(0, 0, 256, 256, {{"Y", 1}},
                                     [](int x, int y, size_t) { return std::uint32_t(y * 256 + x); });
  ExrImage image;
  std::string error;
  CHECK(Read(bytes, &image, &error));
  CHECK_EQ(image.planes.size(), size_t(1));
  if (image.planes.size() != 1) return;
  int wrong = 0;
  for (std::uint32_t h = 0; h < 65536; ++h) {
    const float got = image.planes[0][h];
    const double want = HalfValue(static_cast<std::uint16_t>(h));
    if (std::isnan(want) ? !std::isnan(got) : static_cast<double>(got) != want) ++wrong;
    if (!std::isnan(want) && std::signbit(got) != std::signbit(want)) ++wrong;
  }
  CHECK_EQ(wrong, 0);
}

TEST(MixedPixelTypesKeepEachChannelsValues) {
  // A as unsigned int, B half, G float, R half; a data window away from the origin.
  const float g = 0.123456789f;
  std::uint32_t g_bits;
  std::memcpy(&g_bits, &g, 4);
  const std::string bytes = WriteExr(-3, 5, 4, 3, {{"A", 0}, {"B", 1}, {"G", 2}, {"R", 1}},
                                     [&](int x, int y, size_t c) -> std::uint32_t {
                                       if (c == 0) return std::uint32_t(1000 + x + 10 * y);
                                       if (c == 1) return 0x3c00;  // 1.0
                                       if (c == 2) return g_bits;
                                       return std::uint32_t(0x3800 + x + 4 * y);  // 0.5 and up
                                     });
  ExrImage image;
  std::string error;
  CHECK(Read(bytes, &image, &error));
  CHECK_EQ(image.header.width, 4);
  CHECK_EQ(image.header.height, 3);
  CHECK_EQ(image.planes.size(), size_t(4));
  if (image.planes.size() != 4) return;
  CHECK(image.header.channels[0].type == ExrPixelType::kUint);
  CHECK_EQ(image.planes[0][2 + 4 * 1], 1000.0f + 2 + 10);
  CHECK_EQ(image.planes[1][5], 1.0f);
  CHECK_EQ(image.planes[2][7], g);
  CHECK_EQ(image.planes[3][3 + 4 * 2], static_cast<float>(HalfValue(0x3800 + 3 + 8)));
}

TEST(DecreasingLineOrderGivesRowsFromTheTop) {
  auto value = [](int x, int y, size_t) { return std::uint32_t(0x3c00 + x + 16 * y); };
  ExrImage up, down;
  std::string error;
  CHECK(Read(WriteExr(0, 0, 5, 4, {{"Y", 1}}, value, false), &up, &error));
  CHECK(Read(WriteExr(0, 0, 5, 4, {{"Y", 1}}, value, true), &down, &error));
  CHECK(SamePlanes(up, down));
  if (!up.planes.empty()) CHECK_EQ(up.planes[0][5 * 3 + 1], static_cast<float>(HalfValue(0x3c00 + 1 + 48)));
}

TEST(LimitsAreCheckedBeforeDecoding) {
  const std::string bytes = Data("rgb_half_piz.exr");
  ExrImage image;
  std::string error;
  ExrLimits side;
  side.max_side = 31;
  CHECK(!Read(bytes, &image, &error, side));
  CHECK(error.find("31 pixels a side") != std::string::npos);
  ExrLimits channels;
  channels.max_channels = 2;
  CHECK(!Read(bytes, &image, &error, channels));
  CHECK(error.find("more than 2 channels") != std::string::npos);
  ExrLimits decoded;
  decoded.max_decoded_bytes = 32 * 16 * 3 * 4 - 1;
  CHECK(!Read(bytes, &image, &error, decoded));
  decoded.max_decoded_bytes = 32 * 16 * 3 * 4;
  CHECK(Read(bytes, &image, &error, decoded));
}

TEST(HugeTilesAreRefusedBeforeDecoding) {
  // The tiledesc of the tiled file declares 8 x 8 tiles; make them 32768 a side.
  std::string bytes = Data("rgb_half_tiled_piz.exr");
  const std::string pattern("tiles\0tiledesc\0\x09\0\0\0", 19);
  const size_t at = bytes.find(pattern);
  CHECK(at != std::string::npos);
  if (at == std::string::npos) return;
  const std::uint32_t side = 32768;
  std::memcpy(&bytes[at + 19], &side, 4);
  std::memcpy(&bytes[at + 23], &side, 4);
  ExrImage image;
  std::string error;
  CHECK(!Read(bytes, &image, &error));
  CHECK(error.find("tiles beyond the size limit") != std::string::npos);
  // 4096 a side passes the side limit but not the decoded size of 64 MiB.
  const std::uint32_t big = 4096;
  std::memcpy(&bytes[at + 19], &big, 4);
  std::memcpy(&bytes[at + 23], &big, 4);
  ExrLimits limits;
  limits.max_decoded_bytes = size_t(64) << 20;
  CHECK(!Read(bytes, &image, &error, limits));
  CHECK(error.find("larger than the size limit") != std::string::npos);
}

TEST(DamagedFilesGiveAnError) {
  ExrImage image;
  ExrHeader h;
  std::string error;
  CHECK(!Read("", &image, &error));
  CHECK(!ReadExrHeader("", &h, &error));
  CHECK(!Read("not an image at all", &image, &error));
  CHECK_EQ(error, std::string("the file is not an OpenEXR image"));
  // Every prefix of a PIZ file, and the file with damaged bytes, fails cleanly or decodes.
  const std::string piz = Data("rgb_half_piz.exr");
  for (size_t n = 0; n < piz.size(); n += 7) {
    CHECK(!Read(piz.substr(0, n), &image, &error));
    CHECK(!error.empty());
  }
  for (size_t at = 0; at < piz.size(); at += 13) {
    std::string damaged = piz;
    damaged[at] = static_cast<char>(damaged[at] ^ 0x5a);
    Read(damaged, &image, &error);
  }
}

TEST(OffsetTablesMustPointAtEveryChunkOnce) {
  // 4 x 3, one float channel: three chunks of one scanline, 24 bytes each,
  // after the table of three offsets.
  auto value = [](int x, int y, size_t) {
    const float v = static_cast<float>(x + 4 * y);
    std::uint32_t bits;
    std::memcpy(&bits, &v, 4);
    return bits;
  };
  const std::string good = WriteExr(0, 0, 4, 3, {{"Y", 2}}, value);
  const size_t table = good.size() - 3 * 24 - 3 * 8;
  ExrImage image;
  std::string error;
  CHECK(Read(good, &image, &error));
  // Every offset at the first chunk: rows 1 and 2 would never be written.
  std::string same = good;
  std::memcpy(&same[table + 8], &same[table], 8);
  std::memcpy(&same[table + 16], &same[table], 8);
  CHECK(!Read(same, &image, &error));
  CHECK_EQ(error, std::string("the OpenEXR image is damaged or truncated"));
  CHECK(image.planes.empty());
  // The table lists the chunks from the top: swapped, an uncompressed image
  // would come out with its rows swapped.
  std::string swapped = good;
  std::memcpy(&swapped[table], &good[table + 8], 8);
  std::memcpy(&swapped[table + 8], &good[table], 8);
  CHECK(!Read(swapped, &image, &error));
  std::string outside = good;
  const std::uint64_t past = good.size();
  std::memcpy(&outside[table + 16], &past, 8);
  CHECK(!Read(outside, &image, &error));
  // A chunkCount that does not match the data window, as large as an int, is
  // refused before tinyexr sizes its table from it.
  CHECK(Read(WriteExr(0, 0, 4, 3, {{"Y", 2}}, value, false, 3), &image, &error));
  for (std::int64_t count : {std::int64_t(2), std::int64_t(0x7fffffff)}) {
    CHECK(!Read(WriteExr(0, 0, 4, 3, {{"Y", 2}}, value, false, count), &image, &error));
    CHECK_EQ(error, std::string("the OpenEXR image is damaged or truncated"));
  }
  // A tiled file whose second tile offset repeats the first.
  std::string tiled = Data("rgb_half_tiled_piz.exr");
  ExrHeader h;
  CHECK(ReadExrHeader(tiled, &h, &error));
  const size_t tiles = static_cast<size_t>((h.width + h.tile_width - 1) / h.tile_width) *
                       static_cast<size_t>((h.height + h.tile_height - 1) / h.tile_height);
  size_t at = 0;
  for (size_t p = 8; p + 8 <= tiled.size() && !at; ++p) {
    std::uint64_t first;
    std::memcpy(&first, &tiled[p], 8);
    if (first == p + tiles * 8) at = p;
  }
  CHECK(at != 0);
  CHECK(Read(tiled, &image, &error));
  std::memcpy(&tiled[at + 8], &tiled[at], 8);
  CHECK(!Read(tiled, &image, &error));
  CHECK_EQ(error, std::string("the OpenEXR image is damaged or truncated"));
}

TEST(MultiPartAndMipmappedFilesGiveTheirFirstPartAndLevel) {
  ExrImage image, zip;
  std::string error;
  const std::string parts = Data("two_parts_zip_piz.exr");
  CHECK(Read(parts, &image, &error));
  CHECK(image.header.multipart);
  CHECK(Read(Data("rgb_half_zip.exr"), &zip, &error));
  CHECK(SamePlanes(image, zip));
  // Every prefix fails cleanly: tinyexr reads the offset tables of a
  // multi-part file without bounds checks.
  for (size_t n = 0; n < parts.size(); n += 5) CHECK(!Read(parts.substr(0, n), &image, &error));
  // The chunkCount of the second part, as large as an int.
  const std::string pattern("chunkCount\0int\0\x04\0\0\0", 19);
  const size_t first = parts.find(pattern);
  const size_t second = parts.find(pattern, first + 1);
  CHECK(second != std::string::npos);
  if (second == std::string::npos) return;
  std::string huge = parts;
  const std::int32_t count = 0x7fffffff;
  std::memcpy(&huge[second + 19], &count, 4);
  CHECK(!Read(huge, &image, &error));
  CHECK_EQ(error, std::string("the OpenEXR image is damaged or truncated"));
  // An attribute of the second header whose length reaches past the end:
  // tinyexr would read past the bytes.
  std::string past = parts;
  const auto length = static_cast<std::uint32_t>(parts.size());
  std::memcpy(&past[second + 15], &length, 4);
  CHECK(!Read(past, &image, &error));
  CHECK_EQ(error, std::string("the OpenEXR header is not well formed"));
  // 40 x 16 in 8 x 8 tiles, with five more levels down to 1 x 1.
  CHECK(Read(Data("rgb_half_mipmap_zip.exr"), &image, &error));
  CHECK_EQ(image.header.width, 40);
  CHECK_EQ(image.planes.size(), size_t(3));
  CHECK_EQ(image.planes[0].size(), size_t(40 * 16));
  ExrLimits limits;  // the tiles of every level count
  limits.max_decoded_bytes = 40 * 16 * 3 * 4;
  CHECK(!Read(Data("rgb_half_mipmap_zip.exr"), &image, &error, limits));
}

TEST(DeepImagesAreRefused) {
  ExrImage image;
  std::string error;
  CHECK(!Read(Data("deep_zips.exr"), &image, &error));
  CHECK(error.find("deep image") != std::string::npos);
}

TEST(TheHeaderOfAFileIsReadFromItsStart) {
  ExrHeader h;
  std::string error;
  const std::string path = std::string(USD_SCENE_IMPORT_EXR_DATA) + "/aces_half_piz.exr";
  CHECK(ReadExrHeaderFile(path, size_t(1) << 20, &h, &error));
  CHECK(h.has_chromaticities);
  CHECK(!ReadExrHeaderFile(path + ".missing", size_t(1) << 20, &h, &error));
  CHECK(!ReadExrHeaderFile(std::string(USD_SCENE_IMPORT_EXR_DATA), size_t(1) << 20, &h, &error));
}

int main() { return RUN_ALL_TESTS(); }
