// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/rgbe.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

namespace usd_scene_import {

namespace {

void ToRgbe(float r, float g, float b, unsigned char* out) {
  auto clean = [](float v) { return std::isfinite(v) && v > 0 ? v : 0.0f; };
  r = clean(r);
  g = clean(g);
  b = clean(b);
  const float m = std::max(r, std::max(g, b));
  if (!(m > 1e-32f)) {
    out[0] = out[1] = out[2] = out[3] = 0;
    return;
  }
  int e = 0;
  std::frexp(static_cast<double>(m), &e);              // m = f * 2^e with f in [0.5, 1)
  const double scale = std::ldexp(1.0, -e) * 256.0;    // the brightest mantissa is in [128, 256)
  auto mantissa = [&](float v) {
    return static_cast<unsigned char>(std::min(255.0, std::floor(v * scale + 0.5)));
  };
  out[0] = mantissa(r);
  out[1] = mantissa(g);
  out[2] = mantissa(b);
  out[3] = static_cast<unsigned char>(std::clamp(e + 128, 0, 255));
}

// The bytes stb_image reads, with a note when it asks for more than there is
// (it then reads zeros instead of failing).
struct ByteSource {
  const std::string& bytes;
  size_t pos = 0;
  bool overrun = false;

  static int Read(void* user, char* data, int size) {
    auto* s = static_cast<ByteSource*>(user);
    const size_t left = s->bytes.size() - s->pos;
    const size_t n = std::min(left, static_cast<size_t>(size > 0 ? size : 0));
    if (n == 0 && size > 0) s->overrun = true;
    std::memcpy(data, s->bytes.data() + s->pos, n);
    s->pos += n;
    return static_cast<int>(n);
  }
  static void Skip(void* user, int n) {
    auto* s = static_cast<ByteSource*>(user);
    const long long to = static_cast<long long>(s->pos) + n;
    s->pos = to < 0 ? 0 : std::min(static_cast<size_t>(to), s->bytes.size());
  }
  static int Eof(void* user) {
    auto* s = static_cast<ByteSource*>(user);
    return s->pos >= s->bytes.size();
  }
};

}  // namespace

std::string EncodeRadianceHdr(const FloatImage& image) {
  // stb_image_write truncates mantissas, which would bias the image down by
  // half a step. Each pixel is rounded to RGBE here and handed over as the
  // value its bytes decode to; the mantissa scale is a power of two, so
  // stb_image_write writes those bytes back exactly.
  std::vector<float> exact(image.rgb.size());
  for (size_t p = 0; p < image.PixelCount(); ++p) {
    unsigned char rgbe[4];
    ToRgbe(image.rgb[p * 3], image.rgb[p * 3 + 1], image.rgb[p * 3 + 2], rgbe);
    const float f = rgbe[3] ? std::ldexp(1.0f, static_cast<int>(rgbe[3]) - 136) : 0.0f;
    for (int c = 0; c < 3; ++c) exact[p * 3 + c] = rgbe[c] * f;
  }
  std::string out;
  out.reserve(image.PixelCount() * 4 + 128);
  auto append = [](void* context, void* data, int size) {
    static_cast<std::string*>(context)->append(static_cast<const char*>(data), static_cast<size_t>(size));
  };
  if (!stbi_write_hdr_to_func(append, &out, image.width, image.height, 3, exact.data())) return {};
  return out;
}

bool DecodeRadianceHdr(const std::string& bytes, size_t max_pixels, FloatImage* image,
                       std::string* error) {
  auto fail = [&](const char* why) {
    *error = std::string("not a usable Radiance .hdr image: ") + why;
    return false;
  };
  // The header and the size are checked here, before stb_image allocates.
  if (bytes.compare(0, 10, "#?RADIANCE") != 0 && bytes.compare(0, 6, "#?RGBE") != 0)
    return fail("the signature is missing");
  // The header ends at the first blank line; the resolution line follows.
  const size_t blank = bytes.find("\n\n");
  if (blank == std::string::npos) return fail("the header is incomplete");
  size_t pos = blank + 2;
  const size_t eol = bytes.find('\n', pos);
  if (eol == std::string::npos) return fail("the resolution line is missing");
  const std::string line = bytes.substr(pos, eol - pos);
  pos = eol + 1;
  // stb_image also ends the header at a line that starts with a NUL byte: the
  // header it reads must be the one checked here.
  if (std::memchr(bytes.data(), '\0', pos) != nullptr) return fail("the header holds a NUL byte");
  int h = 0, w = 0;
  char tail = 0;
  if (std::sscanf(line.c_str(), "-Y %d +X %d%c", &h, &w, &tail) != 2)
    return fail("only the -Y +X layout is supported");
  if (w < 1 || h < 1 || w > 32767 || h > 32767) return fail("the size is not valid");
  const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
  if (count > max_pixels) return fail("the image is larger than the size limit");
  // A flat file (no run-length scanlines) must hold all its pixels.
  auto at = [&](size_t i) { return static_cast<unsigned char>(bytes[i]); };
  const bool run_length = w >= 8 && w < 0x8000 && pos + 4 <= bytes.size() && at(pos) == 2 &&
                          at(pos + 1) == 2 && (at(pos + 2) & 0x80) == 0;
  if (!run_length && bytes.size() - pos < count * 4) return fail("the data ends early");
  if (bytes.size() > static_cast<size_t>(INT_MAX)) return fail("the file is too large");

  ByteSource source{bytes};
  const stbi_io_callbacks callbacks = {&ByteSource::Read, &ByteSource::Skip, &ByteSource::Eof};
  int x = 0, y = 0, channels = 0;
  float* pixels = stbi_loadf_from_callbacks(&callbacks, &source, &x, &y, &channels, 3);
  if (!pixels) return fail(stbi_failure_reason());  // fixed text, never file bytes
  std::unique_ptr<float, void (*)(void*)> owner(pixels, stbi_image_free);
  if (source.overrun) return fail("the data ends early");
  if (x != w || y != h) return fail("the size is not valid");

  FloatImage out;
  out.width = w;
  out.height = h;
  out.rgb.assign(pixels, pixels + count * 3);
  *image = std::move(out);
  return true;
}

}  // namespace usd_scene_import
