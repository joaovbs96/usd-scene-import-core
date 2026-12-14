// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/number.h"

#include <cctype>
#include <charconv>
#include <cmath>
#include <string>
#include <system_error>

#if defined(_WIN32)
#include <locale.h>
#include <stdlib.h>
#else
#include <locale.h>
#include <stdlib.h>
#if defined(__APPLE__)
#include <xlocale.h>
#endif
#endif

// Apple's libc++ has std::from_chars for floating point only from macOS 26.
// Builds for older systems read every number with strtod in the "C" locale,
// which takes the same syntax.
#if defined(__APPLE__) && defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__) && \
    __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__ < 260000
#define USD_SCENE_IMPORT_NUMBER_STRTOD 1
#endif

namespace usd_scene_import {
namespace {

// strtod in the "C" locale, whatever the process locale is. Returns the
// characters read (0: no number).
size_t StrtodC(const std::string& text, double* out) {
  char* end = nullptr;
#if defined(_WIN32)
  static const _locale_t c_locale = _create_locale(LC_NUMERIC, "C");
  *out = _strtod_l(text.c_str(), &end, c_locale);
#else
  static const locale_t c_locale = newlocale(LC_ALL_MASK, "C", static_cast<locale_t>(0));
  *out = strtod_l(text.c_str(), &end, c_locale);
#endif
  return static_cast<size_t>(end - text.c_str());
}

}  // namespace

bool ParseCNumber(std::string_view text, double* out, size_t* used) {
  size_t i = 0;
  while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
  bool negative = false;
  if (i < text.size() && (text[i] == '+' || text[i] == '-')) {
    negative = text[i] == '-';
    ++i;
  }
  std::chars_format format = std::chars_format::general;
  if (i + 1 < text.size() && text[i] == '0' && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
    format = std::chars_format::hex;
    i += 2;
  }
  // from_chars takes no sign of its own here (a second sign is not a
  // number for strtod either).
  if (i < text.size() && (text[i] == '+' || text[i] == '-')) return false;
  // Where strtod starts reading: at the "0x", as it reads the prefix itself.
  const size_t start = format == std::chars_format::hex ? i - 2 : i;
#if defined(USD_SCENE_IMPORT_NUMBER_STRTOD)
  // strtod would skip whitespace after the sign; from_chars does not.
  if (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) return false;
  double v = 0;
  const size_t read = StrtodC(std::string(text.substr(start)), &v);
  if (read == 0) return false;
  *out = negative ? -v : v;
  *used = start + read;
  return true;
#else
  double v = 0;
  const char* first = text.data() + i;
  const std::from_chars_result r = std::from_chars(first, text.data() + text.size(), v, format);
  if (r.ec == std::errc::invalid_argument) {
    if (format != std::chars_format::hex) return false;
    // "0x" with no hexadecimal digit: strtod reads the "0".
    v = 0;
    *out = negative ? -v : v;
    *used = i - 1;
    return true;
  }
  if (r.ec == std::errc::result_out_of_range) {
    // from_chars gives no value out of range: strtod's, which is HUGE_VAL
    // for an overflow and, for an underflow, the nearest subnormal number or
    // zero (callers reject non-finite numbers).
    StrtodC(std::string(text.substr(start, static_cast<size_t>(r.ptr - text.data()) - start)), &v);
  }
  *out = negative ? -v : v;
  *used = static_cast<size_t>(r.ptr - text.data());
  return true;
#endif
}

}  // namespace usd_scene_import
