// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Authoring of OpenPBR surfaces and texture graphs, read back through UsdShade.

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <pxr/base/gf/matrix4d.h>
#include <pxr/base/gf/vec2f.h>
#include <pxr/base/gf/vec3d.h>
#include <pxr/base/gf/vec3f.h>
#include <pxr/base/tf/stringUtils.h>
#include <pxr/usd/sdf/assetPath.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdShade/connectableAPI.h>
#include <pxr/usd/usdShade/input.h>
#include <pxr/usd/usdShade/material.h>
#include <pxr/usd/usdShade/shader.h>

#include "test_support.h"
#include "usd_scene_import/io/math.h"
#include "usd_scene_import/usd/surface_material.h"

PXR_NAMESPACE_USING_DIRECTIVE
using namespace usd_scene_import;

namespace {

const SdfPath kPath("/Material");

UsdShadeShader Node(const UsdStageRefPtr& stage, const std::string& name) {
  return UsdShadeShader(stage->GetPrimAtPath(kPath.AppendChild(TfToken(name))));
}

std::string IdOf(const UsdShadeShader& node) {
  TfToken id;
  node.GetShaderId(&id);
  return id.GetString();
}

// The node that feeds `node.inputs:<name>`, or an invalid shader.
UsdShadeShader Source(const UsdShadeShader& node, const char* name) {
  UsdShadeInput in = node.GetInput(TfToken(name));
  if (!in) return UsdShadeShader();
  UsdShadeConnectableAPI source;
  TfToken source_name;
  UsdShadeAttributeType type;
  if (!in.GetConnectedSource(&source, &source_name, &type)) return UsdShadeShader();
  return UsdShadeShader(source.GetPrim());
}

template <class T>
T Value(const UsdShadeShader& node, const char* name) {
  T v{};
  UsdShadeInput in = node.GetInput(TfToken(name));
  CHECK(in);
  CHECK(in.Get(&v));
  return v;
}

std::string ColorSpaceOf(const UsdShadeShader& node, const char* input) {
  return node.GetInput(TfToken(input)).GetAttr().GetColorSpace().GetString();
}

// The names of the shaders under the material, sorted.
std::vector<std::string> NamesIn(const UsdStageRefPtr& stage) {
  std::vector<std::string> names;
  for (const UsdPrim& child : stage->GetPrimAtPath(kPath).GetChildren())
    names.push_back(child.GetName().GetString());
  std::sort(names.begin(), names.end());
  return names;
}

bool Has(const std::vector<std::string>& names, const std::string& name) {
  return std::find(names.begin(), names.end(), name) != names.end();
}

ImageSource File(const std::string& file, const std::string& color_space = "") {
  ImageSource s;
  s.file = file;
  s.color_space = color_space;
  return s;
}

TexturePtr Color(const std::string& file) {
  return ImageTexture(File(file, "srgb_texture"), ImageChannels::kColor);
}

TexturePtr Float(const std::string& file) {
  return ImageTexture(File(file), ImageChannels::kFloat);
}

}  // namespace

TEST(ConstantsAreAuthoredWithTypesAndColourSpacesAndUnsetInputsAreLeftOut) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetColor("base_color", {0.25, 0.5, 0.75});
  spec.SetFloat("specular_roughness", 0.3);
  spec.SetBool("geometry_thin_walled", true);
  UsdShadeMaterial material = DefineSurfaceMaterial(stage, kPath, spec);
  CHECK(material);
  UsdShadeShader surface = Node(stage, "Surface");
  CHECK_EQ(IdOf(surface), std::string("ND_open_pbr_surface_surfaceshader"));
  CHECK(Value<GfVec3f>(surface, "base_color") == GfVec3f(0.25f, 0.5f, 0.75f));
  CHECK_EQ(ColorSpaceOf(surface, "base_color"), std::string("lin_rec709"));
  CHECK_NEAR(Value<float>(surface, "specular_roughness"), 0.3, 1e-6);
  CHECK(Value<bool>(surface, "geometry_thin_walled"));
  CHECK(!surface.GetInput(TfToken("base_metalness")));
  CHECK(!surface.GetInput(TfToken("coat_weight")));
  CHECK(material.GetSurfaceOutput(TfToken("mtlx")).HasConnectedSource());
  CHECK_EQ(NamesIn(stage).size(), size_t(1));
}

TEST(ColourConstantsKeepTheirOwnColourSpaceTags) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetColor("base_color", {0.25, 0.5, 0.75}, kColorSpaceLinearRec2020);
  spec.SetColor("emission_color", {1, 1, 1});
  spec.SetTexture("specular_color", SurfaceInput::Type::kColor,
                  BinaryTexture(TextureNode::Op::kMultiply, Color("c.png"),
                                ConstantColor({0.5, 0.5, 0.5}, kColorSpaceAcesAp0)));
  // A tagged constant reduced to a float is converted to Rec. 709 first.
  spec.SetTexture("coat_weight", SurfaceInput::Type::kFloat,
                  BinaryTexture(TextureNode::Op::kMultiply, ConstantFloat(1),
                                ConstantColor({1, 0, 0}, kColorSpaceAcesAp0)));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader surface = Node(stage, "Surface");
  CHECK(Value<GfVec3f>(surface, "base_color") == GfVec3f(0.25f, 0.5f, 0.75f));
  CHECK_EQ(ColorSpaceOf(surface, "base_color"), std::string("lin_rec2020"));
  CHECK_EQ(ColorSpaceOf(surface, "emission_color"), std::string("lin_rec709"));
  UsdShadeShader multiply = Source(surface, "specular_color");
  CHECK_EQ(ColorSpaceOf(multiply, "in2"), std::string("lin_ap0"));
  UsdShadeShader weight = Source(surface, "coat_weight");
  // AP0 red in Rec. 709 is (2.5217, -0.2765, -0.0154): luminance 0.3270.
  const double y = 0.2126 * 2.5216861867 - 0.7152 * 0.2764799142 - 0.0722 * 0.0153780650;
  CHECK_NEAR(Value<float>(weight, "in2"), y, 1e-6);
}

TEST(ImageTextureReadsAFileThroughUvTransformAndAddressModes) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  ImageSource image = File("textures/wood.png", "srgb_texture");
  image.wrap_u = "clamp";
  image.uv = ScaleOffset(4, 2, 0.5, 0);
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor,
                  ImageTexture(image, ImageChannels::kColor));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader surface = Node(stage, "Surface");
  UsdShadeShader img = Source(surface, "base_color");
  CHECK(img);
  CHECK_EQ(IdOf(img), std::string("ND_image_color3"));
  CHECK_EQ(Value<SdfAssetPath>(img, "file").GetAssetPath(), std::string("textures/wood.png"));
  CHECK_EQ(ColorSpaceOf(img, "file"), std::string("srgb_texture"));
  CHECK_EQ(Value<std::string>(img, "uaddressmode"), std::string("clamp"));
  CHECK_EQ(Value<std::string>(img, "vaddressmode"), std::string("periodic"));
  // texcoord -> multiply (scale) -> add (offset) -> image
  UsdShadeShader offset = Source(img, "texcoord");
  CHECK_EQ(IdOf(offset), std::string("ND_add_vector2"));
  CHECK(Value<GfVec2f>(offset, "in2") == GfVec2f(0.5f, 0.0f));
  UsdShadeShader scale = Source(offset, "in1");
  CHECK_EQ(IdOf(scale), std::string("ND_multiply_vector2"));
  CHECK(Value<GfVec2f>(scale, "in2") == GfVec2f(4.0f, 2.0f));
  UsdShadeShader coords = Source(scale, "in1");
  CHECK_EQ(IdOf(coords), std::string("ND_geompropvalue_vector2"));
  CHECK_EQ(Value<std::string>(coords, "geomprop"), std::string("st"));
}

TEST(IdentityUvReadsTheTexcoordDirectlyAndTheDefaultFilterIsLinear) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor,
                  ImageTexture(File("a.exr", "lin_rec709"), ImageChannels::kColor));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader img = Source(Node(stage, "Surface"), "base_color");
  CHECK_EQ(IdOf(Source(img, "texcoord")), std::string("ND_geompropvalue_vector2"));
  CHECK(!img.GetInput(TfToken("filtertype")));
}

TEST(AnImageWithoutAColourSpaceIsDataTaggedRaw) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  ImageSource data = File("rough.png");
  data.wrap_u = "clamp";
  data.closest = true;
  SurfaceSpec spec;
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  ImageTexture(data, ImageChannels::kFloat));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader img = Source(Node(stage, "Surface"), "specular_roughness");
  CHECK_EQ(IdOf(img), std::string("ND_image_float"));
  CHECK_EQ(ColorSpaceOf(img, "file"), std::string("raw"));
  CHECK_EQ(Value<std::string>(img, "uaddressmode"), std::string("clamp"));
  CHECK_EQ(Value<std::string>(img, "filtertype"), std::string("closest"));
}

TEST(ALuminanceImageReadsColourAndReducesItToAFloat) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  ImageSource image = File("rough.png", "lin_rec709");
  image.closest = true;
  SurfaceSpec spec;
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  ImageTexture(image, ImageChannels::kLuminance));
  DefineSurfaceMaterial(stage, kPath, spec);
  // MaterialX's luminance is color3 to color3: its first channel is the float.
  UsdShadeShader extract = Source(Node(stage, "Surface"), "specular_roughness");
  CHECK_EQ(IdOf(extract), std::string("ND_extract_color3"));
  CHECK_EQ(Value<int>(extract, "index"), 0);
  CHECK(extract.GetOutput(TfToken("out")).GetTypeName() == SdfValueTypeNames->Float);
  UsdShadeShader lum = Source(extract, "in");
  CHECK_EQ(IdOf(lum), std::string("ND_luminance_color3"));
  CHECK(lum.GetOutput(TfToken("out")).GetTypeName() == SdfValueTypeNames->Color3f);
  // Rec. 709 weights, not the nodedef default (ACEScg).
  GfVec3f coeffs;
  CHECK(lum.GetInput(TfToken("lumacoeffs")).Get(&coeffs));
  CHECK_NEAR(coeffs[0], 0.2126, 1e-6);
  CHECK_NEAR(coeffs[1], 0.7152, 1e-6);
  CHECK_NEAR(coeffs[2], 0.0722, 1e-6);
  UsdShadeShader img = Source(lum, "in");
  CHECK_EQ(IdOf(img), std::string("ND_image_color3"));
  CHECK_EQ(Value<std::string>(img, "filtertype"), std::string("closest"));
}

TEST(AFirstChannelImageReadsColourAndExtractsRed) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  ImageTexture(File("rough.png", "srgb_texture"), ImageChannels::kFirstChannel));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader extract = Source(Node(stage, "Surface"), "specular_roughness");
  CHECK_EQ(IdOf(extract), std::string("ND_extract_color3"));
  CHECK_EQ(Value<int>(extract, "index"), 0);
  UsdShadeShader img = Source(extract, "in");
  CHECK_EQ(IdOf(img), std::string("ND_image_color3"));
  CHECK_EQ(ColorSpaceOf(img, "file"), std::string("srgb_texture"));
}

TEST(UvMapsThatAreNotAScaleAndOffsetBecomeAnAffineGraph) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  ImageSource rotated = File("b.png");
  rotated.uv.b = 1;  // not axis aligned
  rotated.uv.c = -1;
  SurfaceSpec spec;
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  ImageTexture(rotated, ImageChannels::kFloat));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader combine =
      Source(Source(Node(stage, "Surface"), "specular_roughness"), "texcoord");
  CHECK_EQ(IdOf(combine), std::string("ND_combine2_vector2"));
  UsdShadeShader u = Source(combine, "in1"), v = Source(combine, "in2");
  CHECK_EQ(IdOf(u), std::string("ND_dotproduct_vector2"));
  CHECK(Value<GfVec2f>(u, "in2") == GfVec2f(1.0f, -1.0f));  // (a, c)
  CHECK(Value<GfVec2f>(v, "in2") == GfVec2f(1.0f, 1.0f));   // (b, d)
}

TEST(BinaryOperationsPickTheNodeByType) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  // colour * float uses the mixed-type node; float ^ float the float one.
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor,
                  BinaryTexture(TextureNode::Op::kMultiply, Color("a.png"), ConstantFloat(0.5)));
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  BinaryTexture(TextureNode::Op::kPower, ConstantFloat(0.25), ConstantFloat(0.5)));
  spec.SetTexture("fuzz_color", SurfaceInput::Type::kColor,
                  BinaryTexture(TextureNode::Op::kMultiply, Color("b.png"),
                                ConstantColor({0.5, 0.25, 0.125})));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader surface = Node(stage, "Surface");
  UsdShadeShader mul = Source(surface, "base_color");
  CHECK_EQ(IdOf(mul), std::string("ND_multiply_color3FA"));
  CHECK_NEAR(Value<float>(mul, "in2"), 0.5, 1e-6);
  CHECK_EQ(IdOf(Source(mul, "in1")), std::string("ND_image_color3"));
  UsdShadeShader pow = Source(surface, "specular_roughness");
  CHECK_EQ(IdOf(pow), std::string("ND_power_float"));
  CHECK_NEAR(Value<float>(pow, "in1"), 0.25, 1e-6);
  CHECK_NEAR(Value<float>(pow, "in2"), 0.5, 1e-6);
  UsdShadeShader scaled = Source(surface, "fuzz_color");
  CHECK_EQ(IdOf(scaled), std::string("ND_multiply_color3"));
  CHECK(Value<GfVec3f>(scaled, "in2") == GfVec3f(0.5f, 0.25f, 0.125f));
  CHECK_EQ(ColorSpaceOf(scaled, "in2"), std::string("lin_rec709"));
}

TEST(VectorGraphsUseVectorNodes) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  // (n * 2 + (0, 0, 1)) mixed with n, as the image of a normal map.
  TexturePtr n = ImageTexture(File("n.png"), ImageChannels::kVector3);
  auto up = std::make_shared<TextureNode>();
  up->type = ValueType::kVector3;
  up->value = {0, 0, 1};
  TexturePtr sum = BinaryTexture(TextureNode::Op::kAdd,
                                 BinaryTexture(TextureNode::Op::kMultiply, n, ConstantFloat(2)), up);
  SurfaceSpec spec;
  spec.SetTexture("geometry_normal", SurfaceInput::Type::kVector3,
                  NormalMapTexture(MixTexture(sum, n, ConstantFloat(0.5)), 1));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader mix = Source(Source(Node(stage, "Surface"), "geometry_normal"), "in");
  CHECK_EQ(IdOf(mix), std::string("ND_mix_vector3"));
  UsdShadeShader add = Source(mix, "bg");
  CHECK_EQ(IdOf(add), std::string("ND_add_vector3"));
  CHECK(Value<GfVec3f>(add, "in2") == GfVec3f(0.0f, 0.0f, 1.0f));
  UsdShadeShader mul = Source(add, "in1");
  CHECK_EQ(IdOf(mul), std::string("ND_multiply_vector3FA"));
  CHECK_NEAR(Value<float>(mul, "in2"), 2.0, 0);
  CHECK_EQ(IdOf(Source(mix, "fg")), std::string("ND_image_vector3"));
}

TEST(AColourWhereAFloatIsNeededIsReducedToItsLuminanceOnce) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  TexturePtr color = Color("c.png");
  SurfaceSpec spec;
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  BinaryTexture(TextureNode::Op::kMax, ConstantFloat(0.1), color));
  spec.SetTexture("coat_weight", SurfaceInput::Type::kFloat, color);
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader surface = Node(stage, "Surface");
  UsdShadeShader max = Source(surface, "specular_roughness");
  CHECK_EQ(IdOf(max), std::string("ND_max_float"));
  CHECK_EQ(IdOf(Source(max, "in2")), std::string("ND_extract_color3"));
  CHECK_EQ(IdOf(Source(Source(max, "in2"), "in")), std::string("ND_luminance_color3"));
  CHECK(Source(max, "in2").GetPath() == Source(surface, "coat_weight").GetPath());
}

TEST(MixTextureBlendsBackgroundAndForegroundByAmount) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor,
                  MixTexture(ConstantColor({1, 0, 0}), ConstantColor({0, 0, 1}),
                             ConstantFloat(0.25)));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader mix = Source(Node(stage, "Surface"), "base_color");
  CHECK_EQ(IdOf(mix), std::string("ND_mix_color3"));
  CHECK(Value<GfVec3f>(mix, "bg") == GfVec3f(1, 0, 0));
  CHECK(Value<GfVec3f>(mix, "fg") == GfVec3f(0, 0, 1));
  CHECK_NEAR(Value<float>(mix, "mix"), 0.25, 1e-6);
  // Constants inside a graph are tagged like any other colour constant.
  CHECK_EQ(ColorSpaceOf(mix, "bg"), std::string("lin_rec709"));
}

TEST(CheckerboardMixesTheEvenAndOddValuesByCellParity) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor,
                  CheckerTexture(ConstantColor({0.3, 0.3, 0.2}), ConstantColor({0.7, 0.7, 0.6}),
                                 ScaleOffset(20, 20, 0, 0)));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader mix = Source(Node(stage, "Surface"), "base_color");
  CHECK_EQ(IdOf(mix), std::string("ND_mix_color3"));
  // Even cells (parity 0) show the background, which is the first colour.
  CHECK(Value<GfVec3f>(mix, "bg") == GfVec3f(0.3f, 0.3f, 0.2f));
  CHECK(Value<GfVec3f>(mix, "fg") == GfVec3f(0.7f, 0.7f, 0.6f));
  UsdShadeShader parity = Source(mix, "mix");
  CHECK_EQ(IdOf(parity), std::string("ND_modulo_float"));
  CHECK_NEAR(Value<float>(parity, "in2"), 2.0, 1e-6);
  UsdShadeShader sum = Source(parity, "in1");
  CHECK_EQ(IdOf(sum), std::string("ND_dotproduct_vector2"));
  UsdShadeShader cell = Source(sum, "in1");
  CHECK_EQ(IdOf(cell), std::string("ND_floor_vector2"));
  UsdShadeShader scaled = Source(cell, "in");
  CHECK_EQ(IdOf(scaled), std::string("ND_multiply_vector2"));
  CHECK(Value<GfVec2f>(scaled, "in2") == GfVec2f(20, 20));
}

TEST(CheckerboardOnAFloatInputUsesFloatNodesAndMayHoldTextures) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  CheckerTexture(ConstantFloat(0.1), Float("r.png"), Affine2()));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader mix = Source(Node(stage, "Surface"), "specular_roughness");
  CHECK_EQ(IdOf(mix), std::string("ND_mix_float"));
  CHECK_NEAR(Value<float>(mix, "bg"), 0.1, 1e-7);
  CHECK_EQ(IdOf(Source(mix, "fg")), std::string("ND_image_float"));
}

TEST(ScaleAndPowerOfAFloatTextureAreAMultiplyAndAPower) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  // alpha to roughness: (source * 1) ^ 0.5
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  BinaryTexture(TextureNode::Op::kPower,
                                BinaryTexture(TextureNode::Op::kMultiply, Float("a.png"),
                                              ConstantFloat(1)),
                                ConstantFloat(0.5)));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader power = Source(Node(stage, "Surface"), "specular_roughness");
  CHECK_EQ(IdOf(power), std::string("ND_power_float"));
  CHECK_NEAR(Value<float>(power, "in2"), 0.5, 0);
  UsdShadeShader mul = Source(power, "in1");
  CHECK_EQ(IdOf(mul), std::string("ND_multiply_float"));
  CHECK_NEAR(Value<float>(mul, "in2"), 1.0, 0);
  CHECK_EQ(IdOf(Source(mul, "in1")), std::string("ND_image_float"));
}

TEST(NormalMapAndBumpFeedGeometryNormal) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec normal;
  normal.SetTexture("geometry_normal", SurfaceInput::Type::kVector3,
                    NormalMapTexture(ImageTexture(File("n.png"), ImageChannels::kVector3), 2));
  DefineSurfaceMaterial(stage, SdfPath("/N"), normal);
  UsdShadeShader surface(stage->GetPrimAtPath(SdfPath("/N/Surface")));
  UsdShadeShader map = Source(surface, "geometry_normal");
  CHECK_EQ(IdOf(map), std::string("ND_normalmap_float"));
  CHECK_NEAR(Value<float>(map, "scale"), 2.0, 0);
  UsdShadeShader image = Source(map, "in");
  CHECK_EQ(IdOf(image), std::string("ND_image_vector3"));
  CHECK_EQ(ColorSpaceOf(image, "file"), std::string("raw"));

  // A flipped bitangent: the vector2 form with a negative second scale.
  SurfaceSpec flipped;
  flipped.SetTexture(
      "geometry_normal", SurfaceInput::Type::kVector3,
      NormalMapTexture(ImageTexture(File("n.png"), ImageChannels::kVector3), 2, true));
  DefineSurfaceMaterial(stage, SdfPath("/F"), flipped);
  UsdShadeShader f =
      Source(UsdShadeShader(stage->GetPrimAtPath(SdfPath("/F/Surface"))), "geometry_normal");
  CHECK_EQ(IdOf(f), std::string("ND_normalmap_vector2"));
  const GfVec2f fs = Value<GfVec2f>(f, "scale");
  CHECK_NEAR(fs[0], 2.0, 0);
  CHECK_NEAR(fs[1], -2.0, 0);

  SurfaceSpec bump;
  bump.SetTexture("geometry_normal", SurfaceInput::Type::kVector3,
                  BumpTexture(Float("h.png"), 0.25));
  DefineSurfaceMaterial(stage, SdfPath("/B"), bump);
  UsdShadeShader b =
      Source(UsdShadeShader(stage->GetPrimAtPath(SdfPath("/B/Surface"))), "geometry_normal");
  CHECK_EQ(IdOf(b), std::string("ND_bump_vector3"));
  CHECK_NEAR(Value<float>(b, "scale"), 0.25, 0);
  CHECK_EQ(IdOf(Source(b, "height")), std::string("ND_image_float"));
}

TEST(ADisplacementIsADisplacementShaderOnTheMaterialsMtlxOutput) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetColor("base_color", {0.5, 0.5, 0.5});
  spec.SetTexture("geometry_normal", SurfaceInput::Type::kVector3,
                  BumpTexture(Float("bump.png"), 1));
  spec.displacement = BinaryTexture(TextureNode::Op::kMultiply, Float("h.png"), ConstantFloat(2));
  spec.displacement_scale = -1;
  UsdShadeMaterial material = DefineSurfaceMaterial(stage, kPath, spec);

  UsdShadeOutput out = material.GetDisplacementOutput(TfToken("mtlx"));
  CHECK(out);
  UsdShadeConnectableAPI source;
  TfToken source_name;
  UsdShadeAttributeType type;
  CHECK(out.GetConnectedSource(&source, &source_name, &type));
  CHECK(source.GetPrim().GetPath() == kPath.AppendChild(TfToken("Displacement")));
  CHECK_EQ(source_name.GetString(), std::string("out"));
  UsdShadeShader node = Node(stage, "Displacement");
  CHECK_EQ(IdOf(node), std::string("ND_displacement_float"));
  CHECK_NEAR(Value<float>(node, "scale"), -1.0, 0);
  UsdShadeShader height = Source(node, "displacement");
  CHECK_EQ(height.GetPrim().GetName().GetString(), std::string("displacement_multiply"));
  CHECK_EQ(IdOf(height), std::string("ND_multiply_float"));
  CHECK_EQ(IdOf(Source(height, "in1")), std::string("ND_image_float"));
  CHECK_NEAR(Value<float>(height, "in2"), 2.0, 0);
  // The surface keeps its own nodes and names; the bump is still there.
  CHECK_EQ(IdOf(Source(Node(stage, "Surface"), "geometry_normal")),
           std::string("ND_bump_vector3"));
  CHECK(material.GetSurfaceOutput(TfToken("mtlx")).HasConnectedSource());
  const std::vector<std::string> files = SurfaceTextureFiles(spec);
  CHECK_EQ(files.size(), static_cast<size_t>(2));
  CHECK_EQ(files.back(), std::string("h.png"));

  // A constant displacement is a constant input; no displacement, no output.
  SurfaceSpec constant;
  constant.displacement = ConstantFloat(0.5);
  UsdShadeMaterial c = DefineSurfaceMaterial(stage, SdfPath("/C"), constant);
  UsdShadeShader cnode(stage->GetPrimAtPath(SdfPath("/C/Displacement")));
  CHECK_NEAR(Value<float>(cnode, "displacement"), 0.5, 0);
  CHECK(c.GetDisplacementOutput(TfToken("mtlx")).HasConnectedSource());
  UsdShadeMaterial none = DefineSurfaceMaterial(stage, SdfPath("/N"), SurfaceSpec());
  CHECK(!none.GetDisplacementOutput(TfToken("mtlx")));
}

TEST(APrimvarTextureIsAGeompropvalueOfItsType) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor,
                  BinaryTexture(TextureNode::Op::kMultiply,
                                PrimvarTexture("displayColor", ValueType::kColor),
                                ConstantColor({0.5, 0.5, 0.5})));
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  PrimvarTexture("vertex_rough", ValueType::kFloat));
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader surface = Node(stage, "Surface");
  UsdShadeShader multiply = Source(surface, "base_color");
  CHECK_EQ(IdOf(multiply), std::string("ND_multiply_color3"));
  UsdShadeShader color = Source(multiply, "in1");
  CHECK_EQ(IdOf(color), std::string("ND_geompropvalue_color3"));
  CHECK_EQ(Value<std::string>(color, "geomprop"), std::string("displayColor"));
  CHECK_EQ(color.GetPrim().GetName().GetString(), std::string("base_color_multiply_a_primvar"));
  UsdShadeShader rough = Source(surface, "specular_roughness");
  CHECK_EQ(IdOf(rough), std::string("ND_geompropvalue_float"));
  CHECK_EQ(Value<std::string>(rough, "geomprop"), std::string("vertex_rough"));
  CHECK_EQ(rough.GetPrim().GetName().GetString(), std::string("specular_roughness_primvar"));
}

TEST(ABitangentTextureIsTheWorldSpaceBitangent) {
  // A tangent turned by 90 degrees: geometry_tangent fed by the bitangent.
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetFloat("specular_roughness_anisotropy", 0.5);
  spec.SetTexture("geometry_tangent", SurfaceInput::Type::kVector3, BitangentTexture());
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader surface = Node(stage, "Surface");
  UsdShadeShader bitangent = Source(surface, "geometry_tangent");
  CHECK_EQ(IdOf(bitangent), std::string("ND_bitangent_vector3"));
  CHECK_EQ(Value<std::string>(bitangent, "space"), std::string("world"));
  CHECK_EQ(bitangent.GetPrim().GetName().GetString(), std::string("geometry_tangent_bitangent"));
  CHECK(surface.GetInput(TfToken("geometry_tangent")).GetTypeName() == SdfValueTypeNames->Float3);
}

TEST(SharedTextureNodesAreAuthoredOnce) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  TexturePtr tex = Color("shared.png");
  SurfaceSpec spec;
  spec.SetTexture("emission_color", SurfaceInput::Type::kColor, tex);
  spec.SetTexture("base_color", SurfaceInput::Type::kColor, tex);
  DefineSurfaceMaterial(stage, kPath, spec);
  UsdShadeShader surface = Node(stage, "Surface");
  CHECK(Source(surface, "base_color").GetPath() == Source(surface, "emission_color").GetPath());
  // Named for the first input in OpenPBR's order, not the order they were set in.
  CHECK_EQ(Source(surface, "base_color").GetPath().GetName(), std::string("base_color_image"));
}

TEST(MixOfTwoSurfacesAuthorsBothSharedInputsAndATexturedWeight) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec a, b;
  a.SetColor("base_color", {1, 0, 0});
  b.SetColor("base_color", {0, 0, 1});
  auto mix = std::make_shared<SurfaceMix>();
  mix->bg = a;
  mix->fg = b;
  mix->amount.constant = {0.3, 0, 0};
  SurfaceSpec spec;
  spec.mix = mix;
  spec.SetFloat("emission_luminance", 2);  // added to both surfaces
  UsdShadeMaterial material = DefineSurfaceMaterial(stage, kPath, spec);
  CHECK(material);
  UsdShadeShader node = Node(stage, "Surface");
  CHECK_EQ(IdOf(node), std::string("ND_mix_surfaceshader"));
  CHECK_NEAR(Value<float>(node, "mix"), 0.3, 1e-6);
  // mix = 0 selects bg, 1 selects fg.
  UsdShadeShader bg = Source(node, "bg"), fg = Source(node, "fg");
  CHECK_EQ(bg.GetPath().GetName(), std::string("Surface_bg"));
  CHECK_EQ(fg.GetPath().GetName(), std::string("Surface_fg"));
  CHECK_EQ(IdOf(bg), std::string("ND_open_pbr_surface_surfaceshader"));
  CHECK(Value<GfVec3f>(bg, "base_color") == GfVec3f(1, 0, 0));
  CHECK(Value<GfVec3f>(fg, "base_color") == GfVec3f(0, 0, 1));
  CHECK_NEAR(Value<float>(bg, "emission_luminance"), 2, 1e-6);
  CHECK_NEAR(Value<float>(fg, "emission_luminance"), 2, 1e-6);
  CHECK(material.GetSurfaceOutput(TfToken("mtlx")).HasConnectedSource());

  auto textured = std::make_shared<SurfaceMix>(*mix);
  textured->amount.texture = Float("w.png");
  SurfaceSpec with_texture;
  with_texture.mix = textured;
  DefineSurfaceMaterial(stage, SdfPath("/T"), with_texture);
  UsdShadeShader t(stage->GetPrimAtPath(SdfPath("/T/Surface")));
  CHECK_EQ(Source(t, "mix").GetPath().GetName(), std::string("mix_image"));
}

// ---- names

TEST(NodesAreNamedForTheInputTheyFeedAndTheirRole) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor, Color("a.png"));
  spec.SetTexture("fuzz_color", SurfaceInput::Type::kColor, Color("b.png"));
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  CheckerTexture(ConstantFloat(0.1), ConstantFloat(0.9), ScaleOffset(4, 4, 0, 0)));
  DefineSurfaceMaterial(stage, kPath, spec);
  const std::vector<std::string> expected = {"Surface",
                                             "TexCoord",
                                             "base_color_image",
                                             "fuzz_color_image",
                                             "specular_roughness_checker",
                                             "specular_roughness_checker_cell",
                                             "specular_roughness_checker_parity",
                                             "specular_roughness_checker_sum",
                                             "specular_roughness_uv_scale"};
  CHECK(NamesIn(stage) == expected);
}

TEST(NestedGraphsAreNamedByPositionNotByACounter) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  TexturePtr graph =
      MixTexture(Color("a.png"),
                 BinaryTexture(TextureNode::Op::kMultiply, Color("b.png"), ConstantFloat(0.5)),
                 Float("m.png"));
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor, graph);
  DefineSurfaceMaterial(stage, kPath, spec);
  const std::vector<std::string> names = NamesIn(stage);
  CHECK(Has(names, "base_color_mix"));
  CHECK(Has(names, "base_color_mix_a_image"));
  CHECK(Has(names, "base_color_mix_b_multiply"));
  CHECK(Has(names, "base_color_mix_b_multiply_a_image"));
  CHECK(Has(names, "base_color_mix_amount_image"));
  CHECK_EQ(names.size(), size_t(7));  // and Surface and TexCoord

  // Another texture on another input leaves these names alone.
  UsdStageRefPtr other = UsdStage::CreateInMemory();
  spec.SetTexture("coat_color", SurfaceInput::Type::kColor, Color("c.png"));
  spec.SetTexture("geometry_opacity", SurfaceInput::Type::kFloat, Float("o.png"));
  DefineSurfaceMaterial(other, kPath, spec);
  const std::vector<std::string> more = NamesIn(other);
  for (const std::string& n : names) CHECK(Has(more, n));
  CHECK_EQ(more.size(), names.size() + 2);
}

TEST(NamesDoNotDependOnTheOrderInputsWereSet) {
  TexturePtr tex = Color("t.png");
  SurfaceSpec forward, backward;
  forward.SetTexture("base_color", SurfaceInput::Type::kColor, tex);
  forward.SetTexture("coat_color", SurfaceInput::Type::kColor, tex);
  forward.SetTexture("emission_color", SurfaceInput::Type::kColor, Color("e.png"));
  backward.SetTexture("emission_color", SurfaceInput::Type::kColor, Color("e.png"));
  backward.SetTexture("coat_color", SurfaceInput::Type::kColor, tex);
  backward.SetTexture("base_color", SurfaceInput::Type::kColor, tex);
  UsdStageRefPtr a = UsdStage::CreateInMemory(), b = UsdStage::CreateInMemory();
  DefineSurfaceMaterial(a, kPath, forward);
  DefineSurfaceMaterial(b, kPath, backward);
  CHECK(NamesIn(a) == NamesIn(b));
  CHECK(Has(NamesIn(a), "base_color_image"));
  CHECK(!Has(NamesIn(a), "coat_color_image"));  // shared with base_color
}

TEST(SurfacesOfAMixKeepTheirBranchInTheNames) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec a, b, c;
  a.SetTexture("base_color", SurfaceInput::Type::kColor, Color("a.png"));
  b.SetTexture("base_color", SurfaceInput::Type::kColor, Color("b.png"));
  c.SetTexture("base_color", SurfaceInput::Type::kColor, Color("c.png"));
  auto inner = std::make_shared<SurfaceMix>();
  inner->bg = b;
  inner->fg = c;
  inner->amount.texture = Float("w.png");
  SurfaceSpec inner_spec;
  inner_spec.mix = inner;
  auto outer = std::make_shared<SurfaceMix>();
  outer->bg = a;
  outer->fg = inner_spec;
  outer->amount.texture = Float("v.png");
  SurfaceSpec spec;
  spec.mix = outer;
  DefineSurfaceMaterial(stage, kPath, spec);
  const std::vector<std::string> expected = {"Surface",
                                             "Surface_bg",
                                             "Surface_fg",
                                             "Surface_fg_bg",
                                             "Surface_fg_fg",
                                             "TexCoord",
                                             "bg_base_color_image",
                                             "fg_bg_base_color_image",
                                             "fg_fg_base_color_image",
                                             "fg_mix_image",
                                             "mix_image"};
  CHECK(NamesIn(stage) == expected);
}

TEST(UvNodesAreNamedForTheFirstReaderAndSharedByEqualMaps) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  ImageSource scaled = File("a.png", "srgb_texture");
  scaled.uv = ScaleOffset(2, 2, 0.25, 0);
  ImageSource same = File("b.png");
  same.uv = scaled.uv;
  ImageSource rotated = File("c.png");
  rotated.uv.b = 1;
  rotated.uv.c = -1;
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor,
                  ImageTexture(scaled, ImageChannels::kColor));
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  ImageTexture(same, ImageChannels::kFloat));
  spec.SetTexture("coat_roughness", SurfaceInput::Type::kFloat,
                  ImageTexture(rotated, ImageChannels::kFloat));
  DefineSurfaceMaterial(stage, kPath, spec);
  const std::vector<std::string> expected = {"Surface",
                                             "TexCoord",
                                             "base_color_image",
                                             "base_color_uv_offset",
                                             "base_color_uv_scale",
                                             "coat_roughness_image",
                                             "coat_roughness_uv_affine",
                                             "coat_roughness_uv_u",
                                             "coat_roughness_uv_v",
                                             "specular_roughness_image"};
  CHECK(NamesIn(stage) == expected);
}

TEST(NormalMapAndBumpNodesAreNamedAfterGeometryNormal) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetTexture("geometry_normal", SurfaceInput::Type::kVector3,
                  NormalMapTexture(ImageTexture(File("n.png"), ImageChannels::kVector3), 1));
  DefineSurfaceMaterial(stage, kPath, spec);
  CHECK(Has(NamesIn(stage), "geometry_normal_normal_map"));
  CHECK(Has(NamesIn(stage), "geometry_normal_normal_map_in_image"));

  UsdStageRefPtr bump = UsdStage::CreateInMemory();
  SurfaceSpec bump_spec;
  bump_spec.SetTexture("geometry_normal", SurfaceInput::Type::kVector3,
                       BumpTexture(Float("h.png"), 1));
  DefineSurfaceMaterial(bump, kPath, bump_spec);
  CHECK(Has(NamesIn(bump), "geometry_normal_bump"));
  CHECK(Has(NamesIn(bump), "geometry_normal_bump_height_image"));
}

TEST(InputsAreAuthoredInOpenPbrOrderAndNamesAreValidAndUnique) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  SurfaceSpec spec;
  spec.SetFloat("geometry_opacity", 0.5);
  spec.SetFloat("coat_weight", 1);
  spec.SetColor("base_color", {1, 1, 1});
  DefineSurfaceMaterial(stage, kPath, spec);
  const std::vector<UsdShadeInput> inputs = Node(stage, "Surface").GetInputs();
  CHECK_EQ(inputs.size(), size_t(3));
  CHECK_EQ(inputs[0].GetBaseName().GetString(), std::string("base_color"));
  CHECK_EQ(inputs[1].GetBaseName().GetString(), std::string("coat_weight"));
  CHECK_EQ(inputs[2].GetBaseName().GetString(), std::string("geometry_opacity"));

  // A graph that touches every kind of node: all names are distinct identifiers.
  SurfaceSpec all;
  all.SetTexture("base_color", SurfaceInput::Type::kColor,
                 MixTexture(CheckerTexture(Color("a.png"), ConstantColor({0, 0, 0}),
                                           ScaleOffset(3, 3, 0, 0)),
                            BinaryTexture(TextureNode::Op::kPower, Color("a.png"),
                                          ConstantFloat(2)),
                            Float("m.png")));
  UsdStageRefPtr full = UsdStage::CreateInMemory();
  DefineSurfaceMaterial(full, kPath, all);
  const std::vector<std::string> names = NamesIn(full);
  CHECK_EQ(std::set<std::string>(names.begin(), names.end()).size(), names.size());
  for (const std::string& n : names) CHECK(TfIsValidIdentifier(n));
}

// ---- texture coordinate projections

namespace {

// Evaluates the projection nodes of a graph at the world position `p`: enough
// of MaterialX's semantics to check the numbers the graph computes.
std::vector<double> Eval(const UsdShadeShader& node, const GfVec3d& p) {
  const std::string id = IdOf(node);
  auto in = [&](const char* name) { return Eval(Source(node, name), p); };
  auto f = [&](const char* name) -> double {
    UsdShadeShader s = Source(node, name);
    if (s) return Eval(s, p)[0];
    return Value<float>(node, name);
  };
  if (id == "ND_position_vector3") return {p[0], p[1], p[2]};
  if (id == "ND_transformmatrix_vector3M4") {
    const std::vector<double> v = in("in");
    const GfMatrix4d m = Value<GfMatrix4d>(node, "mat");
    const GfVec3d r = m.Transform(GfVec3d(v[0], v[1], v[2]));  // row vector, w = 1
    return {r[0], r[1], r[2]};
  }
  if (id == "ND_normalize_vector3") {
    const std::vector<double> v = in("in");
    const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    return {v[0] / l, v[1] / l, v[2] / l};
  }
  if (id == "ND_extract_vector3") return {in("in")[static_cast<size_t>(Value<int>(node, "index"))]};
  if (id == "ND_dotproduct_vector3") {
    const std::vector<double> v = in("in1");
    const GfVec3f a = Value<GfVec3f>(node, "in2");
    return {v[0] * a[0] + v[1] * a[1] + v[2] * a[2]};
  }
  if (id == "ND_add_float") return {f("in1") + f("in2")};
  if (id == "ND_multiply_float") return {f("in1") * f("in2")};
  if (id == "ND_modulo_float") {
    const double x = f("in1"), y = f("in2");
    return {x - y * std::floor(x / y)};
  }
  if (id == "ND_clamp_float") return {std::clamp(f("in"), f("low"), f("high"))};
  if (id == "ND_acos_float") return {std::acos(f("in"))};
  if (id == "ND_atan2_float") return {std::atan2(f("iny"), f("inx"))};
  if (id == "ND_combine2_vector2") return {f("in1"), f("in2")};
  CHECK_EQ(id, std::string("a node the evaluator knows"));
  return {0, 0, 0};
}

std::vector<double> TexcoordAt(const UsdStageRefPtr& stage, const SdfPath& material,
                               const GfVec3d& p) {
  UsdShadeShader surface(stage->GetPrimAtPath(material.AppendChild(TfToken("Surface"))));
  return Eval(Source(Source(surface, "base_color"), "texcoord"), p);
}

SurfaceSpec ProjectedImage(const TexcoordProjection& projection) {
  ImageSource image = File("p.png", "lin_rec709");
  image.projection = projection;
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor,
                  ImageTexture(image, ImageChannels::kColor));
  return spec;
}

}  // namespace

TEST(PlanarProjectionReadsDotProductsOfTheTransformedPosition) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  TexcoordProjection proj;
  proj.kind = TexcoordProjection::Kind::kPlanar;
  proj.from_world = TranslateMatrix(1, 0, 0);
  proj.s_axis = {2, 0, 0};
  proj.t_axis = {0, 0, 1};
  proj.s_offset = 0.5;
  DefineSurfaceMaterial(stage, kPath, ProjectedImage(proj));
  const std::vector<std::string> names = NamesIn(stage);
  CHECK(Has(names, "base_color_proj"));
  CHECK(Has(names, "base_color_proj_position"));
  CHECK(Has(names, "base_color_proj_transform"));
  CHECK(!Has(names, "TexCoord"));  // the st primvar is not read
  CHECK_EQ(Value<std::string>(Node(stage, "base_color_proj_position"), "space"),
           std::string("world"));
  // p = (1, 2, 3) moves to (2, 2, 3): s = 0.5 + 2 * 2, t = 3.
  const std::vector<double> st = TexcoordAt(stage, kPath, GfVec3d(1, 2, 3));
  CHECK_NEAR(st[0], 4.5, 1e-6);
  CHECK_NEAR(st[1], 3, 1e-6);
}

TEST(SphericalAndCylindricalProjectionsGivePbrtsCoordinates) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  TexcoordProjection sphere_proj, cylinder_proj;
  sphere_proj.kind = TexcoordProjection::Kind::kSpherical;
  cylinder_proj.kind = TexcoordProjection::Kind::kCylindrical;
  const SdfPath sphere("/Sphere"), cylinder("/Cylinder");
  DefineSurfaceMaterial(stage, sphere, ProjectedImage(sphere_proj));
  DefineSurfaceMaterial(stage, cylinder, ProjectedImage(cylinder_proj));
  // +Z is the pole: s = 0; the azimuth of -Y is -pi/2, wrapped to t = 0.75.
  std::vector<double> st = TexcoordAt(stage, sphere, GfVec3d(0, 0, 5));
  CHECK_NEAR(st[0], 0, 1e-6);
  st = TexcoordAt(stage, sphere, GfVec3d(0, -2, 0));
  CHECK_NEAR(st[0], 0.5, 1e-6);
  CHECK_NEAR(st[1], 0.75, 1e-6);
  st = TexcoordAt(stage, sphere, GfVec3d(0, 1, 0));
  CHECK_NEAR(st[1], 0.25, 1e-6);
  // Cylinder: s = (pi + atan2(y, x)) / (2 pi), t = z.
  st = TexcoordAt(stage, cylinder, GfVec3d(1, 0, 4));
  CHECK_NEAR(st[0], 0.5, 1e-6);
  CHECK_NEAR(st[1], 4, 1e-6);
  st = TexcoordAt(stage, cylinder, GfVec3d(0, 1, -1));
  CHECK_NEAR(st[0], 0.75, 1e-6);
}

TEST(AProjectionIsSharedAndTheUvMapAppliesAfterIt) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  TexcoordProjection proj;
  proj.kind = TexcoordProjection::Kind::kCylindrical;
  ImageSource image = File("p.png", "lin_rec709");
  image.projection = proj;
  ImageSource scaled = image;
  scaled.uv.a = 2;
  scaled.uv.d = 2;
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor,
                  ImageTexture(image, ImageChannels::kColor));
  spec.SetTexture("specular_color", SurfaceInput::Type::kColor,
                  ImageTexture(scaled, ImageChannels::kColor));
  spec.SetTexture("coat_color", SurfaceInput::Type::kColor,
                  CheckerTexture(ConstantColor({0, 0, 0}), ConstantColor({1, 1, 1}), Affine2(),
                                 proj));
  DefineSurfaceMaterial(stage, kPath, spec);
  int projections = 0;
  for (const std::string& n : NamesIn(stage))
    projections += n.size() > 5 && n.compare(n.size() - 5, 5, "_proj") == 0;
  CHECK_EQ(projections, 1);
  UsdShadeShader surface = Node(stage, "Surface");
  UsdShadeShader uv = Source(Source(surface, "specular_color"), "texcoord");
  CHECK_EQ(IdOf(uv), std::string("ND_multiply_vector2"));
  CHECK(Source(uv, "in1").GetPath() == Node(stage, "base_color_proj").GetPath());
  UsdShadeShader cell = Source(Source(Source(Source(surface, "coat_color"), "mix"), "in1"), "in1");
  CHECK_EQ(IdOf(cell), std::string("ND_floor_vector2"));
  CHECK(Source(cell, "in").GetPath() == Node(stage, "base_color_proj").GetPath());
}

int main() { return RUN_ALL_TESTS(); }
