// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Problems found while reading a file, returned as data. Readers never post
// diagnostics themselves and never quote bytes of the file in a message: a
// message names the construct (an element, a line number), not its content.
// No OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_PROBLEMS_H
#define USD_SCENE_IMPORT_IO_PROBLEMS_H

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace usd_scene_import {

// kNote is information for the user, not a problem: it is never refused and a
// plugin does not post it as a warning or list it among the dropped elements.
enum class Severity { kWarning, kError, kNote };

struct Problem {
  Severity severity = Severity::kWarning;
  int line = 0;  // 1-based; 0 when the position is not known
  std::string message;
  // The problem is an element that was dropped, a feature that is not
  // supported or a value that is not valid. Notes about settings that are not
  // imported are plain warnings. Only the first kind is refused under
  // ErrorPolicy::kRefuse.
  bool dropped = false;
};

using Problems = std::vector<Problem>;

// What a reader does with an element it does not support or that is not
// valid. The file format argument is `invalidValues`, with these values:
//   kDrop (`drop`, default): drop the element, record a warning, go on.
//   kRefuse (`refuse`): record an error and refuse the file.
enum class ErrorPolicy { kDrop, kRefuse };

// "drop" or "refuse" (any case, surrounding blanks ignored). False for any
// other text, which is an error for the caller to report.
bool ParseErrorPolicy(std::string_view text, ErrorPolicy* out);

// Records an unsupported element under `policy`. Returns true when the reader
// may go on (policy kDrop).
bool ReportUnsupported(Problems* problems, ErrorPolicy policy, int line, std::string message);

// Applies `policy` to the problems a conversion recorded from index `first`
// on: under kRefuse every warning marked `dropped` (see Problem) becomes an
// error and one more error says why the file is refused. Returns true when the
// file may be used: always under kDrop, and under kRefuse when no such warning
// was found.
bool ApplyErrorPolicy(Problems* problems, ErrorPolicy policy, size_t first = 0);

void AddWarning(Problems* problems, int line, std::string message);
// Information about what the conversion did (a setting carried over in another
// form, for example); not a problem.
void AddNote(Problems* problems, int line, std::string message);
// A warning for an element that is dropped, not supported or not valid.
void AddDropped(Problems* problems, int line, std::string message);
void AddError(Problems* problems, int line, std::string message);

bool HasError(const Problems& problems);

// "line N: message" (or just the message without a line), for logs.
std::string FormatProblem(const Problem& problem);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_PROBLEMS_H
