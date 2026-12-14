// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Locale-independent number parsing. No OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_NUMBER_H
#define USD_SCENE_IMPORT_IO_NUMBER_H

#include <cstddef>
#include <string_view>

namespace usd_scene_import {

// A number as C's strtod reads it in the "C" locale, whatever the process
// locale is (a host that sets LC_NUMERIC to a comma-decimal locale must not
// change what a file means): leading whitespace, an optional sign, decimal or
// 0x hexadecimal digits, inf and nan. `*used` gets the characters read; false
// when there is no number at the start.
bool ParseCNumber(std::string_view text, double* out, size_t* used);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_NUMBER_H
