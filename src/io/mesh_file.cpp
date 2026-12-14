// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/mesh_file.h"

#include <cctype>
#include <cstdint>
#include <cstring>
#include <string>

#include "usd_scene_import/io/gzip.h"
#include "usd_scene_import/io/ply.h"
#include "usd_scene_import/io/serialized.h"

namespace usd_scene_import {

namespace {

std::string Lower(std::string_view s) {
  std::string out;
  for (char c : s) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

bool EndsWith(const std::string& s, const char* suffix) {
  const size_t n = std::strlen(suffix);
  return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

bool LooksLikeBinaryStl(std::string_view bytes) {
  if (bytes.size() < 84) return false;
  const unsigned char* b = reinterpret_cast<const unsigned char*>(bytes.data() + 80);
  const uint32_t count = static_cast<uint32_t>(b[0]) | static_cast<uint32_t>(b[1]) << 8 |
          static_cast<uint32_t>(b[2]) << 16 | static_cast<uint32_t>(b[3]) << 24;
  return 84 + 50ull * count == bytes.size();
}

bool LooksLikeText(std::string_view bytes) {
  const size_t n = bytes.size() < 512 ? bytes.size() : 512;
  for (size_t i = 0; i < n; ++i)
    if (bytes[i] == '\0') return false;
  return n > 0;
}

}  // namespace

MeshFormat DetectMeshFormat(std::string_view bytes, std::string_view name) {
  if (bytes.size() >= 3 && bytes.substr(0, 3) == "ply") return MeshFormat::kPly;
  // Mitsuba serialized files start with the 16-bit format id 0x041C, little endian.
  if (bytes.size() >= 4 && static_cast<unsigned char>(bytes[0]) == 0x1c &&
      static_cast<unsigned char>(bytes[1]) == 0x04)
    return MeshFormat::kSerialized;
  if (LooksLikeBinaryStl(bytes)) return MeshFormat::kStl;
  size_t start = 0;
  while (start < bytes.size() && std::isspace(static_cast<unsigned char>(bytes[start]))) ++start;
  if (bytes.substr(start, 5) == "solid" && !EndsWith(Lower(name), ".obj")) return MeshFormat::kStl;
  if (EndsWith(Lower(name), ".obj") || EndsWith(Lower(name), ".obj.gz")) return MeshFormat::kObj;
  if (LooksLikeText(bytes)) return MeshFormat::kObj;
  return MeshFormat::kUnknown;
}

bool ReadMeshBytes(std::string_view bytes, std::string_view name, MeshData* mesh,
                   Problems* problems, size_t shape_index) {
  std::string unpacked;
  if (IsGzip(bytes)) {
    std::string error;
    if (!Gunzip(bytes, kMaxMeshBytes, &unpacked, &error)) {
      AddError(problems, 0, error);
      return false;
    }
    bytes = unpacked;
  }
  switch (DetectMeshFormat(bytes, name)) {
    case MeshFormat::kPly: return ReadPly(bytes, mesh, problems);
    case MeshFormat::kObj: {
      std::string error;
      if (!ReadObj(bytes, mesh, &error)) {
        AddError(problems, 0, error);
        return false;
      }
      return true;
    }
    case MeshFormat::kStl: {
      std::string error;
      if (!ReadStl(bytes, mesh, &error)) {
        AddError(problems, 0, error);
        return false;
      }
      return true;
    }
    case MeshFormat::kSerialized: return ReadSerialized(bytes, shape_index, mesh, problems);
    case MeshFormat::kUnknown: break;
  }
  AddError(problems, 0, "the mesh format is not recognised (PLY, OBJ and STL are supported)");
  return false;
}

}  // namespace usd_scene_import
