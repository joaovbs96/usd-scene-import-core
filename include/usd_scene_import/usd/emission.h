// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// An emissive MaterialX material: an open_pbr_surface that only emits. Bind
// it to geometry to make the geometry a light.

#ifndef USD_SCENE_IMPORT_USD_EMISSION_H
#define USD_SCENE_IMPORT_USD_EMISSION_H

#include <pxr/pxr.h>
#include <pxr/usd/sdf/path.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdShade/material.h>

#include "usd_scene_import/io/math.h"

namespace usd_scene_import {

// Defines `path` as a Material whose surface is open_pbr_surface with no
// reflection (base_weight and specular_weight 0) and the emission
// `luminance` (nits) times `color` (linear Rec. 709), so the radiance is
// color * luminance. EmissionFromRadiance (io/radiometry.h) splits a radiance
// into the two. The emission leaves the front face of the geometry the material
// is bound to, or both faces when `two_sided` (thin-walled).
PXR_NS::UsdShadeMaterial DefineEmissiveMaterial(const PXR_NS::UsdStagePtr& stage,
                                                const PXR_NS::SdfPath& path, const Vec3& color,
                                                double luminance, bool two_sided = false);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_USD_EMISSION_H
