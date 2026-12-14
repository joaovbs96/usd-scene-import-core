// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Conversions between the plain maths types (io/math.h) and Gf.

#ifndef USD_SCENE_IMPORT_USD_CONVERT_H
#define USD_SCENE_IMPORT_USD_CONVERT_H

#include <pxr/base/gf/matrix4d.h>
#include <pxr/base/gf/vec3d.h>
#include <pxr/pxr.h>

#include "usd_scene_import/io/math.h"

namespace usd_scene_import {

// The 16 numbers are the same: a column-major column-vector matrix is a
// GfMatrix4d in row-vector convention (translation in the last row).
PXR_NS::GfMatrix4d ToGf(const Mat4& m);
Mat4 FromGf(const PXR_NS::GfMatrix4d& m);

PXR_NS::GfVec3d ToGf(const Vec3& v);

// look-at matrices as GfMatrix4d; false when degenerate.
bool MitsubaLookAtGf(const PXR_NS::GfVec3d& origin, const PXR_NS::GfVec3d& target,
                     const PXR_NS::GfVec3d* up, PXR_NS::GfMatrix4d* out);
bool PbrtLookAtGf(const PXR_NS::GfVec3d& eye, const PXR_NS::GfVec3d& look,
                  const PXR_NS::GfVec3d& up, PXR_NS::GfMatrix4d* cameraFromWorld);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_USD_CONVERT_H
