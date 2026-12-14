// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The render settings the plugins author: the same structure for every file
// format, so a renderer that writes the stage's render products finds an
// image to write.

#ifndef USD_SCENE_IMPORT_USD_RENDER_SETTINGS_H
#define USD_SCENE_IMPORT_USD_RENDER_SETTINGS_H

#include <string>
#include <vector>

#include <pxr/pxr.h>
#include <pxr/usd/sdf/path.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdRender/settings.h>

namespace usd_scene_import {

struct RenderProductDesc {
  std::string name;       // prim name under <scope>/Products (a valid identifier)
  std::string file_name;  // productName, for example "camera.exr"
  int width = 0, height = 0;
  PXR_NS::SdfPath camera;  // empty: no camera relationship
};

struct RenderSettingsDesc {
  int width = 0, height = 0;
  double pixel_aspect = 1;
  PXR_NS::SdfPath camera;  // empty: no camera relationship
  std::vector<RenderProductDesc> products;
  // The source file's maximum path depth, as a hint for the renderer: the
  // number of path vertices after the camera ray, so 1 shows emission only and
  // 2 adds direct light. 0: the source has none, and nothing is authored.
  int max_depth = 0;
};

// Authors under `scope` (defined as a Scope):
//   Settings              UsdRenderSettings: resolution, pixel aspect ratio,
//                         camera, the products, and the stage's
//                         renderSettingsPrimPath metadata
//   Products/<name>       UsdRenderProduct: resolution, camera, productName and
//                         orderedVars = Vars/color
//   Vars/color            UsdRenderVar, color3f from the source "color"
// With `max_depth` set, Settings also carries the int attribute
// `prism:paths:maxDepth`: a renderer hint in PrismRT's namespace. Other
// renderers ignore it, and the scene is complete without it.
// The Vars scope and the colour variable are authored even without products.
PXR_NS::UsdRenderSettings DefineRenderSettings(const PXR_NS::UsdStagePtr& stage,
                                               const PXR_NS::SdfPath& scope,
                                               const RenderSettingsDesc& desc);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_USD_RENDER_SETTINGS_H
