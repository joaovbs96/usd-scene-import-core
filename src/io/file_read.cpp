// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/file_read.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace fs = std::filesystem;

namespace usd_scene_import {

namespace {

bool StartsWith(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

#ifndef _WIN32
std::string Key(std::string s) {
  std::replace(s.begin(), s.end(), '\\', '/');
  while (!s.empty() && s.back() == '/') s.pop_back();
  return s;
}

bool Inside(const std::string& path, const std::string& root) {
  const std::string p = Key(path), r = Key(root);
  return p == r || p.rfind(r + "/", 0) == 0;
}
#endif

}  // namespace

std::string LocalFileRefusal(const std::string& path) {
  std::error_code ec;
  std::string real = path;
#ifndef _WIN32
  // Resolve symbolic links first: a link must not lead into kernel files.
  const fs::path canonical = fs::weakly_canonical(fs::u8path(path), ec);
  if (!ec) real = canonical.generic_u8string();
  // Kernel files are regular in name only (/proc/self/environ) or never end
  // (/dev/zero).
  for (const char* special : {"/proc", "/sys", "/dev"})
    if (Inside(real, special))
      return std::string("a file under ") + special +
             " is never read (/proc, /sys and /dev hold kernel and device files)";
#endif
  // Metadata only: status() does not open the file, so a FIFO or a device
  // cannot block here. It follows symbolic links.
  const fs::file_status st = fs::status(fs::u8path(real), ec);
  if (ec || !fs::exists(st)) return std::string();  // missing: the caller says so
  if (!fs::is_regular_file(st))
    return fs::is_directory(st)
               ? "it is a folder, not a file"
               : "it is not a regular file (a device, pipe or socket is never read)";
  return std::string();
}

std::string NetworkPathRefusal(const std::string& path) {
  std::string s = path;
  std::replace(s.begin(), s.end(), '\\', '/');
  if (s.size() >= 2 && s[0] == '/' && s[1] == '/') {
    if (s.size() >= 4 && (s[2] == '?' || s[2] == '.') && s[3] == '/')
      return "a Windows device or verbatim path (\\\\?\\, \\\\.\\) is never read";
    return "a network (UNC) path is never read";
  }
  // Two literals: "??/" in one would be a trigraph to compilers that still read them.
  if (StartsWith(s, "/?" "?/")) return "a Windows object path (\\??\\) is never read";
#ifdef _WIN32
  if (s.size() >= 2 && std::isalpha(static_cast<unsigned char>(s[0])) && s[1] == ':' &&
      (s.size() == 2 || s[2] != '/'))
    return "a drive-relative path (C:name) is never read";
  // DOS device names open a device in any folder ("meshes/CON.ply").
  size_t start = 0;
  while (start <= s.size()) {
    size_t end = s.find('/', start);
    if (end == std::string::npos) end = s.size();
    std::string name = s.substr(start, end - start);
    name = name.substr(0, name.find('.'));
    while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
    std::string upper;
    for (char c : name) upper += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    static const char* kDevices[] = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$", "CLOCK$"};
    bool device = false;
    for (const char* d : kDevices) device = device || upper == d;
    if (upper.size() == 4 && (StartsWith(upper, "COM") || StartsWith(upper, "LPT")) &&
        upper[3] >= '0' && upper[3] <= '9')
      device = true;
    if (device) return "'" + name + "' is a Windows device name and is never read";
    start = end + 1;
  }
#endif
  return std::string();
}

bool ReadLocalFile(const std::string& path, size_t max_bytes, std::string* bytes,
                   std::string* error) {
  std::string why = NetworkPathRefusal(path);
  if (why.empty()) why = LocalFileRefusal(path);
  if (!why.empty()) {
    *error = "cannot read '" + path + "': " + why;
    return false;
  }
  std::error_code ec;
  const fs::path p = fs::u8path(path);
  const std::uintmax_t size = fs::file_size(p, ec);
  if (ec) {
    *error = "cannot read '" + path + "': the file does not exist or cannot be opened";
    return false;
  }
  if (size > max_bytes) {
    *error = "cannot read '" + path + "': the file is larger than the size limit";
    return false;
  }
  std::ifstream in(p, std::ios::binary);
  if (!in) {
    *error = "cannot read '" + path + "': the file cannot be opened";
    return false;
  }
  std::string data(static_cast<size_t>(size), '\0');
  in.read(&data[0], static_cast<std::streamsize>(size));
  if (static_cast<std::uintmax_t>(in.gcount()) != size) {
    *error = "cannot read '" + path + "': the file ended early";
    return false;
  }
  *bytes = std::move(data);
  return true;
}

}  // namespace usd_scene_import
