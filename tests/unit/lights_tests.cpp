// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The UsdLux and emissive-material authoring helpers, read back through the
// UsdLux and UsdShade APIs.

#include <cmath>

#include <pxr/base/gf/matrix4d.h>
#include <pxr/base/gf/rotation.h>
#include <pxr/base/gf/vec3f.h>
#include <pxr/usd/sdf/assetPath.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdGeom/xformable.h>
#include <pxr/usd/usdLux/lightAPI.h>
#include <pxr/usd/usdLux/shapingAPI.h>
#include <pxr/usd/usdShade/connectableAPI.h>
#include <pxr/usd/usdShade/output.h>
#include <pxr/usd/usdShade/shader.h>

#include "test_support.h"
#include "usd_scene_import/io/radiometry.h"
#include "usd_scene_import/usd/emission.h"
#include "usd_scene_import/usd/lights.h"

PXR_NAMESPACE_USING_DIRECTIVE
using namespace usd_scene_import;

namespace {

template <typename T>
T Get(const UsdAttribute& a) {
  T v{};
  CHECK(a.IsValid());
  CHECK(a.Get(&v));
  return v;
}

LightInputs Inputs() {
  LightInputs in;
  in.color = GfVec3f(0.25f, 0.5f, 1.0f);
  in.intensity = 4.0f;
  in.exposure = 1.0f;
  return in;
}

void CheckInputs(const UsdPrim& prim) {
  UsdLuxLightAPI api(prim);
  CHECK(Get<GfVec3f>(api.GetColorAttr()) == GfVec3f(0.25f, 0.5f, 1.0f));
  CHECK_EQ(Get<float>(api.GetIntensityAttr()), 4.0f);
  CHECK_EQ(Get<float>(api.GetExposureAttr()), 1.0f);
  // normalize is authored, not left to the fallback.
  CHECK(api.GetNormalizeAttr().HasAuthoredValue());
  CHECK(!Get<bool>(api.GetNormalizeAttr()));
}

}  // namespace

TEST(DomeLightUniformAndTextured) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  DomeLightDesc uniform;
  uniform.inputs = Inputs();
  UsdLuxDomeLight a = DefineDomeLight(stage, SdfPath("/A"), uniform);
  CheckInputs(a.GetPrim());
  CHECK(!a.GetTextureFileAttr().HasAuthoredValue());
  CHECK(!UsdGeomXformable(a.GetPrim()).GetXformOpOrderAttr().HasAuthoredValue());

  DomeLightDesc textured;
  textured.texture = "textures/env.hdr";
  GfMatrix4d rot(1.0);
  rot.SetRotate(GfRotation(GfVec3d(0, 1, 0), 30));
  UsdLuxDomeLight b = DefineDomeLight(stage, SdfPath("/B"), textured, &rot);
  CHECK_EQ(Get<SdfAssetPath>(b.GetTextureFileAttr()).GetAssetPath(), std::string("textures/env.hdr"));
  CHECK_EQ(Get<TfToken>(b.GetTextureFormatAttr()).GetString(), std::string("latlong"));
  bool reset = false;
  CHECK_EQ(UsdGeomXformable(b.GetPrim()).GetOrderedXformOps(&reset).size(), 1u);
  // No shader node attributes: an empty info:implementationSource is invalid.
  for (const UsdLuxDomeLight& dome : {a, b})
    for (const UsdAttribute& attr : dome.GetPrim().GetAuthoredAttributes())
      CHECK(attr.GetName().GetString().rfind("info:", 0) != 0);
}

TEST(DistantLightHasAnAngleAndInputs) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  LightInputs in = Inputs();
  in.normalize = false;
  UsdLuxDistantLight d = DefineDistantLight(stage, SdfPath("/D"), in, 0.1);
  CheckInputs(d.GetPrim());
  CHECK_NEAR(Get<float>(d.GetAngleAttr()), 0.1, 1e-6);
  LightInputs norm = in;
  norm.normalize = true;
  UsdLuxDistantLight e = DefineDistantLight(stage, SdfPath("/E"), norm, 0.1);
  CHECK(Get<bool>(UsdLuxLightAPI(e.GetPrim()).GetNormalizeAttr()));
}

TEST(SphereLightAsPointAndAsSpot) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  UsdLuxSphereLight p = DefineSphereLight(stage, SdfPath("/P"), Inputs(), 0.01, true);
  CheckInputs(p.GetPrim());
  CHECK_NEAR(Get<float>(p.GetRadiusAttr()), 0.01, 1e-7);
  CHECK(Get<bool>(p.GetTreatAsPointAttr()));
  CHECK(!p.GetPrim().HasAPI<UsdLuxShapingAPI>());

  ConeShaping cone;
  cone.angle = 20;
  cone.softness = 0.25;
  UsdLuxSphereLight s = DefineSphereLight(stage, SdfPath("/S"), Inputs(), 0.01, true, cone);
  UsdLuxShapingAPI shaping(s.GetPrim());
  CHECK(s.GetPrim().HasAPI<UsdLuxShapingAPI>());
  CHECK_NEAR(Get<float>(shaping.GetShapingConeAngleAttr()), 20, 1e-6);
  CHECK_NEAR(Get<float>(shaping.GetShapingConeSoftnessAttr()), 0.25, 1e-6);
}

TEST(RectAndDiskLights) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  UsdLuxRectLight r = DefineRectLight(stage, SdfPath("/R"), Inputs(), 2.0, 3.0);
  CheckInputs(r.GetPrim());
  CHECK_EQ(Get<float>(r.GetWidthAttr()), 2.0f);
  CHECK_EQ(Get<float>(r.GetHeightAttr()), 3.0f);
  UsdLuxDiskLight d = DefineDiskLight(stage, SdfPath("/K"), Inputs(), 1.5);
  CheckInputs(d.GetPrim());
  CHECK_EQ(Get<float>(d.GetRadiusAttr()), 1.5f);
}

TEST(EmissiveMaterialHoldsLuminanceAndAUnitLuminanceColour) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  double luminance = 0;
  Vec3 color{};
  CHECK(EmissionFromRadiance({17, 12, 4}, &luminance, &color));
  UsdShadeMaterial m = DefineEmissiveMaterial(stage, SdfPath("/M"), color, luminance);
  CHECK(m);
  UsdShadeOutput out = m.GetSurfaceOutput(TfToken("mtlx"));
  CHECK(out);
  UsdShadeConnectableAPI source;
  TfToken name;
  UsdShadeAttributeType type;
  CHECK(UsdShadeConnectableAPI::GetConnectedSource(out, &source, &name, &type));
  UsdShadeShader shader(source.GetPrim());
  CHECK(shader);
  TfToken id;
  shader.GetIdAttr().Get(&id);
  CHECK_EQ(id.GetString(), std::string("ND_open_pbr_surface_surfaceshader"));
  float lum = 0, base = -1, spec = -1;
  GfVec3f c;
  CHECK(shader.GetInput(TfToken("emission_luminance")).Get(&lum));
  CHECK(shader.GetInput(TfToken("emission_color")).Get(&c));
  CHECK(shader.GetInput(TfToken("base_weight")).Get(&base));
  CHECK(shader.GetInput(TfToken("specular_weight")).Get(&spec));
  CHECK_NEAR(lum, 0.2126 * 17 + 0.7152 * 12 + 0.0722 * 4, 1e-4);
  CHECK_NEAR(lum * c[0], 17, 1e-3);
  CHECK_NEAR(lum * c[1], 12, 1e-3);
  CHECK_NEAR(lum * c[2], 4, 1e-3);
  CHECK_EQ(base, 0.0f);
  CHECK_EQ(spec, 0.0f);
}

TEST(TheEmissiveMaterialOnlyEmitsFromBothFacesWhenTwoSided) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  DefineEmissiveMaterial(stage, SdfPath("/One"), {17, 12, 4}, 1.5);
  UsdShadeShader one(stage->GetPrimAtPath(SdfPath("/One/OpenPbrSurface")));
  CHECK(one);
  float f = 0;
  CHECK(one.GetInput(TfToken("emission_luminance")).Get(&f));
  CHECK_NEAR(f, 1.5, 1e-6);
  GfVec3f color;
  CHECK(one.GetInput(TfToken("emission_color")).Get(&color));
  CHECK(color == GfVec3f(17, 12, 4));
  CHECK(!one.GetInput(TfToken("geometry_thin_walled")));

  DefineEmissiveMaterial(stage, SdfPath("/Two"), {1, 1, 1}, 1.0, true);
  UsdShadeShader two(stage->GetPrimAtPath(SdfPath("/Two/OpenPbrSurface")));
  bool thin = false;
  CHECK(two.GetInput(TfToken("geometry_thin_walled")).Get(&thin));
  CHECK(thin);
}

TEST(SphereLightIntensityKeepsTheRadiantIntensityWhateverTheRadius) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  for (double radius : {1e-3, 0.5}) {
    LightInputs in;
    in.intensity = static_cast<float>(SphereRadianceForIntensity(40.0, radius));
    in.color = GfVec3f(1.0f, 0.5f, 0.25f);
    const SdfPath path(radius < 0.1 ? "/Small" : "/Large");
    UsdLuxSphereLight light = DefineSphereLight(stage, path, in, radius, true);
    CHECK(light);
    CHECK(Get<bool>(light.GetTreatAsPointAttr()));
    CHECK(!Get<bool>(light.GetNormalizeAttr()));
    CHECK_NEAR(Get<float>(light.GetExposureAttr()), 0, 0);
    CHECK_NEAR(Get<float>(light.GetRadiusAttr()), radius, 1e-9);
    // Radiance of the sphere times its projected area is the radiant intensity.
    CHECK_NEAR(Get<float>(light.GetIntensityAttr()) * kPi * radius * radius, 40.0, 40.0 * 1e-5);
  }
}

TEST(ConeSoftnessIsClampedAndANonPositiveAngleAuthorsNoCone) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  ConeShaping wide;
  wide.angle = 40;
  wide.softness = 3.0;
  UsdLuxSphereLight a = DefineSphereLight(stage, SdfPath("/Wide"), Inputs(), 0.01, true, wide);
  CHECK_NEAR(Get<float>(UsdLuxShapingAPI(a.GetPrim()).GetShapingConeSoftnessAttr()), 1, 0);
  ConeShaping negative = wide;
  negative.softness = -1.0;
  UsdLuxSphereLight b = DefineSphereLight(stage, SdfPath("/Neg"), Inputs(), 0.01, true, negative);
  CHECK_NEAR(Get<float>(UsdLuxShapingAPI(b.GetPrim()).GetShapingConeSoftnessAttr()), 0, 0);
  ConeShaping none;
  UsdLuxSphereLight c = DefineSphereLight(stage, SdfPath("/None"), Inputs(), 0.01, true, none);
  CHECK(!c.GetPrim().HasAPI<UsdLuxShapingAPI>());
}

TEST(ANormalisedCollimatedDistantLightKeepsItsIrradiance) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  LightInputs in;
  in.color = GfVec3f(1.0f, 0.9f, 0.8f);
  in.intensity = 2.5f;
  in.normalize = true;
  UsdLuxDistantLight light = DefineDistantLight(stage, SdfPath("/Sun"), in, 0);
  CHECK(light);
  CHECK(Get<bool>(light.GetNormalizeAttr()));
  CHECK(light.GetAngleAttr().HasAuthoredValue());
  CHECK_NEAR(Get<float>(light.GetAngleAttr()), 0, 0);
  CHECK_NEAR(Get<float>(light.GetIntensityAttr()), 2.5, 1e-6);
  CHECK_NEAR(Get<float>(light.GetExposureAttr()), 0, 0);
}

TEST(AUniformDomeIsNotNormalisedAndHasNoTexture) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  DomeLightDesc desc;
  desc.inputs.color = GfVec3f(0.2f, 0.3f, 0.4f);
  desc.inputs.intensity = 3.0f;
  UsdLuxDomeLight dome = DefineDomeLight(stage, SdfPath("/Dome"), desc);
  CHECK(dome);
  CHECK(!Get<bool>(dome.GetNormalizeAttr()));
  CHECK_NEAR(Get<float>(dome.GetIntensityAttr()), 3, 1e-6);
  CHECK(!dome.GetTextureFileAttr().HasAuthoredValue());
}

TEST(LightsAreAuthoredWithTheGivenTransformAndNotWithTheIdentity) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  GfMatrix4d m(1.0);
  m.SetTranslateOnly(GfVec3d(1, 2, 3));
  UsdLuxSphereLight light = DefineSphereLight(stage, SdfPath("/P"), Inputs(), 0.01, true, {}, &m);
  bool reset = false;
  GfMatrix4d got;
  CHECK(UsdGeomXformable(light.GetPrim()).GetLocalTransformation(&got, &reset));
  CHECK(got == m);
  GfMatrix4d identity(1.0);
  UsdLuxDomeLight dome = DefineDomeLight(stage, SdfPath("/D"), DomeLightDesc{}, &identity);
  bool resets = false;
  CHECK(UsdGeomXformable(dome.GetPrim()).GetOrderedXformOps(&resets).empty());
}

TEST(EmissiveRadianceSplitRefusesBlackAndInvalidRadiance) {
  double luminance = 1;
  Vec3 color{};
  CHECK(!EmissionFromRadiance({0, 0, 0}, &luminance, &color));
  CHECK(!EmissionFromRadiance({-1, 1, 1}, &luminance, &color));
  CHECK(!EmissionFromRadiance({std::nan(""), 1, 1}, &luminance, &color));
}

int main() { return RUN_ALL_TESTS(); }
