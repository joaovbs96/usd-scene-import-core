// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/usd/emission.h"

#include <pxr/base/gf/vec3f.h>
#include <pxr/usd/sdf/valueTypeName.h>

#include "usd_scene_import/usd/mtlx.h"

PXR_NAMESPACE_USING_DIRECTIVE

namespace usd_scene_import {

UsdShadeMaterial DefineEmissiveMaterial(const UsdStagePtr& stage, const SdfPath& path,
                                        const Vec3& color, double luminance, bool two_sided) {
  MaterialXNetwork network(stage, path);
  UsdShadeShader surface = network.AddOpenPbrSurface();
  network.SetInput(surface, "base_weight", SdfValueTypeNames->Float, VtValue(0.0f));
  network.SetInput(surface, "specular_weight", SdfValueTypeNames->Float, VtValue(0.0f));
  network.SetInput(surface, "emission_luminance", SdfValueTypeNames->Float,
                   VtValue(static_cast<float>(luminance)));
  network.SetColorInput(surface, "emission_color",
                        GfVec3f(static_cast<float>(color[0]), static_cast<float>(color[1]),
                                static_cast<float>(color[2])));
  if (two_sided)
    network.SetInput(surface, "geometry_thin_walled", SdfValueTypeNames->Bool, VtValue(true));
  network.SetSurface(surface);
  return network.material();
}

}  // namespace usd_scene_import
