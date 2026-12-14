// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// UsdLux lights from plain descriptions. Every light authors `color`,
// `intensity`, `exposure` and `normalize` explicitly. With `normalize` false
// (the default of these helpers) the radiance is color * intensity *
// 2^exposure; see io/radiometry.h for the conversions from a renderer's
// quantities.

#ifndef USD_SCENE_IMPORT_USD_LIGHTS_H
#define USD_SCENE_IMPORT_USD_LIGHTS_H

#include <string>

#include <pxr/base/gf/matrix4d.h>
#include <pxr/pxr.h>
#include <pxr/usd/sdf/path.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdLux/distantLight.h>
#include <pxr/usd/usdLux/diskLight.h>
#include <pxr/usd/usdLux/domeLight.h>
#include <pxr/usd/usdLux/rectLight.h>
#include <pxr/usd/usdLux/sphereLight.h>

namespace usd_scene_import {

// The inputs every light has. `color` is linear Rec. 709.
struct LightInputs {
  PXR_NS::GfVec3f color{1.0f, 1.0f, 1.0f};
  float intensity = 1.0f;
  float exposure = 0.0f;
  bool normalize = false;
};

// A spot light's cone (UsdLuxShapingAPI): `angle` is the half-angle in
// degrees past which the light is black; `softness` in [0, 1] starts the
// falloff at angle * (1 - softness).
struct ConeShaping {
  double angle = 0;  // 0 or less: no cone is authored
  double softness = 0;
};

// A dome light. `texture` is an asset path (empty: uniform dome) read as a
// lat-long image. `local` places it (null: identity).
struct DomeLightDesc {
  LightInputs inputs;
  std::string texture;
};

PXR_NS::UsdLuxDomeLight DefineDomeLight(const PXR_NS::UsdStagePtr& stage,
                                        const PXR_NS::SdfPath& path, const DomeLightDesc& desc,
                                        const PXR_NS::GfMatrix4d* local = nullptr);

// A distant light shining along its local -Z. `angle` is the full opening
// angle in degrees (0 is perfectly collimated). With `inputs.normalize` the
// intensity is the irradiance on a surface facing the light, whatever the
// angle.
PXR_NS::UsdLuxDistantLight DefineDistantLight(const PXR_NS::UsdStagePtr& stage,
                                              const PXR_NS::SdfPath& path,
                                              const LightInputs& inputs, double angle,
                                              const PXR_NS::GfMatrix4d* local = nullptr);

// A sphere light. With `treat_as_point` renderers with point lights use the
// radiant intensity of the sphere (radiance * pi * radius^2) at its centre; the
// radius is then only the size of the stand-in sphere, and the intensity
// input is SphereRadianceForIntensity(radiant_intensity, radius). A cone with
// a positive angle makes it a spot light shining along local -Z; its softness
// is clamped to [0, 1].
PXR_NS::UsdLuxSphereLight DefineSphereLight(const PXR_NS::UsdStagePtr& stage,
                                            const PXR_NS::SdfPath& path,
                                            const LightInputs& inputs, double radius,
                                            bool treat_as_point, const ConeShaping& cone = {},
                                            const PXR_NS::GfMatrix4d* local = nullptr);

// Rect and disk lights emit from one face, towards local -Z. `width` and
// `height` span local X and Y; `radius` is the disk's.
PXR_NS::UsdLuxRectLight DefineRectLight(const PXR_NS::UsdStagePtr& stage,
                                        const PXR_NS::SdfPath& path, const LightInputs& inputs,
                                        double width, double height,
                                        const PXR_NS::GfMatrix4d* local = nullptr);

PXR_NS::UsdLuxDiskLight DefineDiskLight(const PXR_NS::UsdStagePtr& stage,
                                        const PXR_NS::SdfPath& path, const LightInputs& inputs,
                                        double radius, const PXR_NS::GfMatrix4d* local = nullptr);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_USD_LIGHTS_H
