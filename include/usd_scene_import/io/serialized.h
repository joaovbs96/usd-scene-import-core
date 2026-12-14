// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Reader for Mitsuba .serialized mesh files (format versions 3 and 4). No
// OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_SERIALIZED_H
#define USD_SCENE_IMPORT_IO_SERIALIZED_H

#include <cstddef>
#include <string_view>

#include "usd_scene_import/io/mesh.h"
#include "usd_scene_import/io/problems.h"

namespace usd_scene_import {

// Limits for untrusted input: the decompressed size of one mesh and its vertex
// and triangle counts.
constexpr size_t kMaxSerializedBytes = size_t(1) << 29;
constexpr size_t kMaxSerializedElements = size_t(1) << 24;

// Reads mesh number `shape_index` of a .serialized file held in `bytes`.
//
// Layout (little endian): a 16-bit format id 0x041C and a 16-bit version (3 or
// 4); the meshes, each one zlib compressed; an offset table with one entry per
// mesh (32-bit in version 3, 64-bit in version 4) and a 32-bit mesh count at
// the very end. The first mesh follows the header; the others start at their
// table entry, behind a copy of the header. A decompressed mesh holds 32-bit
// flags (vertex normals, texture coordinates, vertex colours, face normals,
// single or double precision), a null-terminated name (version 4 only), 64-bit
// vertex and triangle counts, then positions, normals, texture coordinates,
// colours and 32-bit triangle indices.
//
// Normals, texture coordinates and vertex colours (`corner_colors`, as
// stored) come out per face corner. Tangents are not stored. With the face-normals flag the
// mesh gets one flat normal per face. Counts and sizes are bounded by the
// constants above and every index is checked. Returns false with an error in
// `problems` (never quoting file content) when the data is malformed, too
// large, `shape_index` is out of range or the build has no zlib.
bool ReadSerialized(std::string_view bytes, size_t shape_index, MeshData* mesh,
                    Problems* problems);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_SERIALIZED_H
