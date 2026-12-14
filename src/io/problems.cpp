// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/problems.h"

#include <cctype>
#include <cstddef>
#include <string>
#include <utility>

namespace usd_scene_import {

bool ParseErrorPolicy(std::string_view text, ErrorPolicy* out) {
  size_t begin = 0, end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
  std::string t;
  for (size_t i = begin; i < end; ++i)
    t += static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
  if (t == "drop") {
    *out = ErrorPolicy::kDrop;
    return true;
  }
  if (t == "refuse") {
    *out = ErrorPolicy::kRefuse;
    return true;
  }
  return false;
}

void AddWarning(Problems* problems, int line, std::string message) {
  if (problems) problems->push_back({Severity::kWarning, line, std::move(message)});
}

void AddNote(Problems* problems, int line, std::string message) {
  if (problems) problems->push_back({Severity::kNote, line, std::move(message)});
}

void AddDropped(Problems* problems, int line, std::string message) {
  if (problems) problems->push_back({Severity::kWarning, line, std::move(message), true});
}

void AddError(Problems* problems, int line, std::string message) {
  if (problems) problems->push_back({Severity::kError, line, std::move(message)});
}

bool ReportUnsupported(Problems* problems, ErrorPolicy policy, int line, std::string message) {
  if (policy == ErrorPolicy::kDrop) {
    AddDropped(problems, line, std::move(message));
    return true;
  }
  AddError(problems, line, std::move(message));
  return false;
}

bool ApplyErrorPolicy(Problems* problems, ErrorPolicy policy, size_t first) {
  if (policy == ErrorPolicy::kDrop || !problems) return true;
  size_t count = 0;
  for (size_t i = first; i < problems->size(); ++i) {
    Problem& p = (*problems)[i];
    if (p.severity == Severity::kWarning && p.dropped) {
      p.severity = Severity::kError;
      ++count;
    }
  }
  if (count == 0) return true;
  AddError(problems, 0,
           "invalidValues=refuse: the file has " + std::to_string(count) +
               " unsupported or invalid element(s) and is refused");
  return false;
}

bool HasError(const Problems& problems) {
  for (const Problem& p : problems)
    if (p.severity == Severity::kError) return true;
  return false;
}

std::string FormatProblem(const Problem& problem) {
  if (problem.line > 0) return "line " + std::to_string(problem.line) + ": " + problem.message;
  return problem.message;
}

}  // namespace usd_scene_import
