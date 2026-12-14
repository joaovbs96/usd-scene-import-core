// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The shared render settings structure, read back through UsdRender.

#include <string>

#include <pxr/base/gf/vec2i.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdRender/product.h>
#include <pxr/usd/usdRender/settings.h>
#include <pxr/usd/usdRender/var.h>

#include "test_support.h"
#include "usd_scene_import/usd/render_settings.h"

PXR_NAMESPACE_USING_DIRECTIVE
using namespace usd_scene_import;

TEST(SettingsProductsAndAColourVarAreAuthored) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  RenderSettingsDesc desc;
  desc.width = 640;
  desc.height = 360;
  desc.camera = SdfPath("/Scene/Cameras/Cam");
  RenderProductDesc a;
  a.name = "Cam";
  a.file_name = "Cam.exr";
  a.width = 640;
  a.height = 360;
  a.camera = desc.camera;
  desc.products.push_back(a);
  UsdRenderSettings settings = DefineRenderSettings(stage, SdfPath("/Scene/Render"), desc);
  CHECK(settings);

  GfVec2i res;
  CHECK(settings.GetResolutionAttr().Get(&res));
  CHECK_EQ(res[0], 640);
  CHECK_EQ(res[1], 360);
  float aspect = 0;
  CHECK(settings.GetPixelAspectRatioAttr().Get(&aspect));
  CHECK_NEAR(aspect, 1, 0);
  SdfPathVector targets;
  settings.GetCameraRel().GetTargets(&targets);
  CHECK_EQ(targets.size(), size_t(1));
  std::string primary;
  CHECK(stage->GetMetadata(TfToken("renderSettingsPrimPath"), &primary));
  CHECK_EQ(primary, std::string("/Scene/Render/Settings"));

  settings.GetProductsRel().GetTargets(&targets);
  CHECK_EQ(targets.size(), size_t(1));
  UsdRenderProduct product(stage->GetPrimAtPath(targets[0]));
  CHECK(product);
  TfToken name;
  CHECK(product.GetProductNameAttr().Get(&name));
  CHECK_EQ(name.GetString(), std::string("Cam.exr"));
  SdfPathVector vars;
  product.GetOrderedVarsRel().GetTargets(&vars);
  CHECK_EQ(vars.size(), size_t(1));
  UsdRenderVar color(stage->GetPrimAtPath(vars[0]));
  CHECK(color);
  std::string source;
  CHECK(color.GetSourceNameAttr().Get(&source));
  CHECK_EQ(source, std::string("color"));
  TfToken type;
  CHECK(color.GetDataTypeAttr().Get(&type));
  CHECK_EQ(type.GetString(), std::string("color3f"));
}

TEST(WithoutACameraNoCameraRelationshipIsAuthored) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  RenderSettingsDesc desc;
  desc.width = 8;
  desc.height = 8;
  desc.products.push_back({"Main", "Main.exr", 8, 8, SdfPath()});
  UsdRenderSettings settings = DefineRenderSettings(stage, SdfPath("/Render"), desc);
  CHECK(!settings.GetCameraRel().HasAuthoredTargets());
  SdfPathVector targets;
  settings.GetProductsRel().GetTargets(&targets);
  CHECK_EQ(targets.size(), size_t(1));
  UsdRenderProduct product(stage->GetPrimAtPath(targets[0]));
  CHECK(!product.GetCameraRel().HasAuthoredTargets());
  CHECK(product.GetOrderedVarsRel().HasAuthoredTargets());
}

TEST(MaxDepthIsAuthoredAsARendererHintOnlyWhenSet) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  RenderSettingsDesc desc;
  desc.width = 8;
  desc.height = 8;
  UsdRenderSettings none = DefineRenderSettings(stage, SdfPath("/None"), desc);
  CHECK(!none.GetPrim().HasAttribute(TfToken("prism:paths:maxDepth")));

  desc.max_depth = 6;
  UsdRenderSettings set = DefineRenderSettings(stage, SdfPath("/Set"), desc);
  int depth = 0;
  CHECK(set.GetPrim().GetAttribute(TfToken("prism:paths:maxDepth")).Get(&depth));
  CHECK_EQ(depth, 6);
}

int main() { return RUN_ALL_TESTS(); }
