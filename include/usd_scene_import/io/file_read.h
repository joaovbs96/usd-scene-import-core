// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The one place that reads files from disk by path. Local regular files only:
// network and device paths are refused on the text of the path, before any
// file system call, and anything that exists and is not a regular file
// (folder, device, pipe, socket) is refused from its metadata, so a read can
// never block on a device. No OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_FILE_READ_H
#define USD_SCENE_IMPORT_IO_FILE_READ_H

#include <cstddef>
#include <string>

namespace usd_scene_import {

// The reason a path must not be touched, or empty when it may be (pure, no
// I/O). Refused: UNC paths, Windows device and verbatim paths, and on Windows
// drive-relative paths (C:name) and DOS device names (CON, NUL, COM1, ...).
std::string NetworkPathRefusal(const std::string& path);

// The reason an existing file must not be read, or empty when it may be.
// `path` has passed NetworkPathRefusal. A missing file is not refused here.
std::string LocalFileRefusal(const std::string& path);

// Reads a local regular file (UTF-8 path) into `bytes`. Returns false and
// sets `error` (which names the path, never file content) when the path is
// refused, the file is missing or unreadable, or it is larger than
// `max_bytes`.
bool ReadLocalFile(const std::string& path, size_t max_bytes, std::string* bytes,
                   std::string* error);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_FILE_READ_H
