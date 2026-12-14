// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/usd/render_settings.h"

#include <pxr/base/gf/vec2i.h>
#include <pxr/base/tf/token.h>
#include <pxr/base/vt/value.h>
#include <pxr/usd/sdf/valueTypeName.h>
#include <pxr/usd/usdGeom/scope.h>
#include <pxr/usd/usdRender/product.h>
#include <pxr/usd/usdRender/tokens.h>
#include <pxr/usd/usdRender/var.h>

PXR_NAMESPACE_USING_DIRECTIVE

namespace usd_scene_import {

UsdRenderSettings DefineRenderSettings(const UsdStagePtr& stage, const SdfPath& scope,
                                       const RenderSettingsDesc& desc) {
  UsdGeomScope::Define(stage, scope);
  const SdfPath products = scope.AppendChild(TfToken("Products"));
  UsdGeomScope::Define(stage, products);
  UsdRenderSettings settings =
      UsdRenderSettings::Define(stage, scope.AppendChild(TfToken("Settings")));
  settings.CreateResolutionAttr().Set(GfVec2i(desc.width, desc.height));
  settings.CreatePixelAspectRatioAttr().Set(static_cast<float>(desc.pixel_aspect));
  if (!desc.camera.IsEmpty()) settings.CreateCameraRel().SetTargets({desc.camera});
  if (desc.max_depth > 0) {
    settings.GetPrim()
        .CreateAttribute(TfToken("prism:paths:maxDepth"), SdfValueTypeNames->Int, true)
        .Set(desc.max_depth);
  }

  // One colour variable, so a renderer that writes the products has an image to write.
  const SdfPath vars = scope.AppendChild(TfToken("Vars"));
  UsdGeomScope::Define(stage, vars);
  UsdRenderVar color = UsdRenderVar::Define(stage, vars.AppendChild(TfToken("color")));
  color.CreateDataTypeAttr().Set(TfToken("color3f"));
  color.CreateSourceNameAttr().Set(std::string("color"));

  SdfPathVector product_paths;
  for (const RenderProductDesc& p : desc.products) {
    const SdfPath path = products.AppendChild(TfToken(p.name));
    UsdRenderProduct product = UsdRenderProduct::Define(stage, path);
    product.CreateResolutionAttr().Set(GfVec2i(p.width, p.height));
    if (!p.camera.IsEmpty()) product.CreateCameraRel().SetTargets({p.camera});
    product.CreateProductNameAttr().Set(TfToken(p.file_name));
    product.CreateOrderedVarsRel().SetTargets({color.GetPath()});
    product_paths.push_back(path);
  }
  settings.CreateProductsRel().SetTargets(product_paths);
  stage->SetMetadata(UsdRenderTokens->renderSettingsPrimPath,
                     VtValue(settings.GetPath().GetString()));
  return settings;
}

}  // namespace usd_scene_import
