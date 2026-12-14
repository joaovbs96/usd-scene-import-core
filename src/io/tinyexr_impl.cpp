// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The implementation of the vendored tinyexr (third_party/tinyexr), built
// once for exr.cpp. ZIP, ZIPS and PXR24 data are inflated by zlib when the
// build has it, otherwise by the miniz that comes with tinyexr.

#ifdef USD_SCENE_IMPORT_TINYEXR_ZLIB
#include <zlib.h>
#define TINYEXR_USE_MINIZ 0
#else
#define TINYEXR_USE_MINIZ 1
#endif
#define TINYEXR_USE_STB_ZLIB 0
#define TINYEXR_USE_NANOZLIB 0
#define TINYEXR_USE_PIZ 1
#define TINYEXR_USE_ZFP 0
#define TINYEXR_USE_THREAD 0
#define TINYEXR_USE_OPENMP 0
#define TINYEXR_IMPLEMENTATION
#include "tinyexr.h"
