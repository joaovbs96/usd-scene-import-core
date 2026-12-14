// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// One mesh in, mesh data out, chosen by content. The caller decides what is
// opened and passes bytes. No OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_MESH_FILE_H
#define USD_SCENE_IMPORT_IO_MESH_FILE_H

#include <cstddef>
#include <string>
#include <string_view>

#include "usd_scene_import/io/mesh.h"
#include "usd_scene_import/io/problems.h"

namespace usd_scene_import {

enum class MeshFormat { kUnknown, kPly, kObj, kStl, kSerialized };

// Largest size a mesh reader accepts after decompression.
constexpr size_t kMaxMeshBytes = size_t(1) << 31;

// Tells the format from the content (PLY and Mitsuba serialized have magic
// numbers, STL is told by its size or "solid" header). OBJ has no signature:
// it is chosen when `name` ends in .obj, or when the bytes look like text.
// `bytes` must not be gzip-wrapped.
MeshFormat DetectMeshFormat(std::string_view bytes, std::string_view name);

// Reads one mesh. gzip-wrapped data (any name, for example scene.ply.gz) is
// decompressed first when the build has zlib. `name` is only a hint for the
// format and is never opened. Returns false with an error in `problems`:
// unknown format, corrupt data. `shape_index` picks the mesh of a Mitsuba
// .serialized file (see ReadSerialized) and is ignored by other formats.
bool ReadMeshBytes(std::string_view bytes, std::string_view name, MeshData* mesh,
                   Problems* problems, size_t shape_index = 0);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_MESH_FILE_H
