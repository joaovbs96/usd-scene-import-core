// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/usd/lights.h"

#include <algorithm>

#include <pxr/usd/usdGeom/xformable.h>
#include <pxr/usd/usdLux/lightAPI.h>
#include <pxr/usd/usdLux/shapingAPI.h>

PXR_NAMESPACE_USING_DIRECTIVE

namespace usd_scene_import {

namespace {

void SetInputs(const UsdPrim& prim, const LightInputs& in) {
  UsdLuxLightAPI api(prim);
  api.CreateColorAttr().Set(in.color);
  api.CreateIntensityAttr().Set(in.intensity);
  api.CreateExposureAttr().Set(in.exposure);
  api.CreateNormalizeAttr().Set(in.normalize);
}

void SetLocal(const UsdPrim& prim, const GfMatrix4d* local) {
  if (local && *local != GfMatrix4d(1.0)) UsdGeomXformable(prim).AddTransformOp().Set(*local);
}

}  // namespace

UsdLuxDomeLight DefineDomeLight(const UsdStagePtr& stage, const SdfPath& path,
                                const DomeLightDesc& desc, const GfMatrix4d* local) {
  UsdLuxDomeLight dome = UsdLuxDomeLight::Define(stage, path);
  if (!dome) return dome;
  SetInputs(dome.GetPrim(), desc.inputs);
  if (!desc.texture.empty()) {
    dome.CreateTextureFileAttr().Set(SdfAssetPath(desc.texture));
    dome.CreateTextureFormatAttr().Set(UsdLuxTokens->latlong);
  }
  SetLocal(dome.GetPrim(), local);
  return dome;
}

UsdLuxDistantLight DefineDistantLight(const UsdStagePtr& stage, const SdfPath& path,
                                      const LightInputs& inputs, double angle,
                                      const GfMatrix4d* local) {
  UsdLuxDistantLight light = UsdLuxDistantLight::Define(stage, path);
  if (!light) return light;
  SetInputs(light.GetPrim(), inputs);
  light.CreateAngleAttr().Set(static_cast<float>(angle));
  SetLocal(light.GetPrim(), local);
  return light;
}

UsdLuxSphereLight DefineSphereLight(const UsdStagePtr& stage, const SdfPath& path,
                                    const LightInputs& inputs, double radius, bool treat_as_point,
                                    const ConeShaping& cone, const GfMatrix4d* local) {
  UsdLuxSphereLight light = UsdLuxSphereLight::Define(stage, path);
  if (!light) return light;
  SetInputs(light.GetPrim(), inputs);
  light.CreateRadiusAttr().Set(static_cast<float>(radius));
  light.CreateTreatAsPointAttr().Set(treat_as_point);
  if (cone.angle > 0) {
    UsdLuxShapingAPI shaping = UsdLuxShapingAPI::Apply(light.GetPrim());
    shaping.CreateShapingConeAngleAttr().Set(static_cast<float>(cone.angle));
    shaping.CreateShapingConeSoftnessAttr().Set(
        static_cast<float>(std::clamp(cone.softness, 0.0, 1.0)));
  }
  SetLocal(light.GetPrim(), local);
  return light;
}

UsdLuxRectLight DefineRectLight(const UsdStagePtr& stage, const SdfPath& path,
                                const LightInputs& inputs, double width, double height,
                                const GfMatrix4d* local) {
  UsdLuxRectLight light = UsdLuxRectLight::Define(stage, path);
  if (!light) return light;
  SetInputs(light.GetPrim(), inputs);
  light.CreateWidthAttr().Set(static_cast<float>(width));
  light.CreateHeightAttr().Set(static_cast<float>(height));
  SetLocal(light.GetPrim(), local);
  return light;
}

UsdLuxDiskLight DefineDiskLight(const UsdStagePtr& stage, const SdfPath& path,
                                const LightInputs& inputs, double radius,
                                const GfMatrix4d* local) {
  UsdLuxDiskLight light = UsdLuxDiskLight::Define(stage, path);
  if (!light) return light;
  SetInputs(light.GetPrim(), inputs);
  light.CreateRadiusAttr().Set(static_cast<float>(radius));
  SetLocal(light.GetPrim(), local);
  return light;
}

}  // namespace usd_scene_import
