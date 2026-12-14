// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// An ArAsset that serves bytes held in memory, for package resolvers that
// generate a file on demand (an image made from another image, say) instead of
// writing it to disk.

#ifndef USD_SCENE_IMPORT_USD_MEMORY_ASSET_H
#define USD_SCENE_IMPORT_USD_MEMORY_ASSET_H

#include <memory>
#include <string>

#include <pxr/pxr.h>
#include <pxr/usd/ar/asset.h>

namespace usd_scene_import {

// The asset shares `bytes` with its owner (a cache, usually): opening the same
// content twice copies nothing, and the bytes stay alive for as long as any
// asset or buffer handed out still uses them. Null `bytes` gives a null asset.
// GetFileUnsafe returns (nullptr, 0): there is no file.
std::shared_ptr<PXR_NS::ArAsset> MakeMemoryAsset(std::shared_ptr<const std::string> bytes);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_USD_MEMORY_ASSET_H
