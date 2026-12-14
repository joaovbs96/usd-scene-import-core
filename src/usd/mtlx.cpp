// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/usd/mtlx.h"

#include <pxr/base/tf/stringUtils.h>
#include <pxr/usd/sdf/attributeSpec.h>
#include <pxr/usd/sdf/types.h>
#include <pxr/usd/usd/attribute.h>
#include <pxr/usd/usdShade/input.h>
#include <pxr/usd/usdShade/output.h>
#include <pxr/usd/usdShade/tokens.h>

PXR_NAMESPACE_USING_DIRECTIVE

namespace usd_scene_import {

std::string OutputNameFor(const SdfValueTypeName&, const std::string& shader_id) {
  // Surface shaders (ND_open_pbr_surface_surfaceshader, ...) publish
  // `surface`; every other node publishes `out`.
  const std::string suffix = "_surfaceshader";
  if (shader_id.size() > suffix.size() &&
      shader_id.compare(shader_id.size() - suffix.size(), suffix.size(), suffix) == 0)
    return "surface";
  return "out";
}

MaterialXNetwork::MaterialXNetwork(const UsdStagePtr& stage, const SdfPath& material_path)
    : stage_(stage), material_(UsdShadeMaterial::Define(stage, material_path)) {}

UsdShadeShader MaterialXNetwork::AddNode(const std::string& name, const std::string& shader_id,
                                         const SdfValueTypeName& output_type) {
  UsdShadeShader node = UsdShadeShader::Define(
      stage_, material_.GetPath().AppendChild(TfToken(TfMakeValidIdentifier(name))));
  if (!node) return node;
  node.CreateIdAttr(VtValue(TfToken(shader_id)));
  node.CreateOutput(TfToken(OutputNameFor(output_type, shader_id)), output_type);
  return node;
}

bool MaterialXNetwork::SetInput(UsdShadeShader node, const std::string& input,
                                const SdfValueTypeName& type, const VtValue& value) {
  if (!node) return false;
  return node.CreateInput(TfToken(input), type).Set(value);
}

bool MaterialXNetwork::SetColorInput(UsdShadeShader node, const std::string& input,
                                     const GfVec3f& value, const std::string& color_space) {
  if (!node) return false;
  UsdShadeInput in = node.CreateInput(TfToken(input), SdfValueTypeNames->Color3f);
  if (!in.Set(value)) return false;
  if (!color_space.empty()) in.GetAttr().SetColorSpace(TfToken(color_space));
  return true;
}

bool MaterialXNetwork::SetFileInput(UsdShadeShader node, const std::string& input,
                                    const std::string& asset_path,
                                    const std::string& color_space) {
  if (!node) return false;
  UsdShadeInput in = node.CreateInput(TfToken(input), SdfValueTypeNames->Asset);
  if (!in.Set(SdfAssetPath(asset_path))) return false;
  if (!color_space.empty()) in.GetAttr().SetColorSpace(TfToken(color_space));
  return true;
}

bool MaterialXNetwork::Connect(UsdShadeShader node, const std::string& input,
                               const SdfValueTypeName& type, const UsdShadeShader& upstream) {
  if (!node || !upstream) return false;
  // The upstream node has exactly one output, created by AddNode.
  const std::vector<UsdShadeOutput> outputs = upstream.GetOutputs();
  if (outputs.empty()) return false;
  UsdShadeInput in = node.CreateInput(TfToken(input), type);
  return in.ConnectToSource(outputs.front());
}

bool MaterialXNetwork::SetSurface(const UsdShadeShader& surface) {
  if (!surface || !material_) return false;
  const std::vector<UsdShadeOutput> outputs = surface.GetOutputs();
  if (outputs.empty()) return false;
  UsdShadeOutput out = material_.CreateSurfaceOutput(TfToken("mtlx"));
  return out.ConnectToSource(outputs.front());
}

bool MaterialXNetwork::SetDisplacement(const UsdShadeShader& displacement) {
  if (!displacement || !material_) return false;
  const std::vector<UsdShadeOutput> outputs = displacement.GetOutputs();
  if (outputs.empty()) return false;
  UsdShadeOutput out = material_.CreateDisplacementOutput(TfToken("mtlx"));
  return out.ConnectToSource(outputs.front());
}

UsdShadeShader MaterialXNetwork::AddOpenPbrSurface(const std::string& name) {
  return AddNode(name, "ND_open_pbr_surface_surfaceshader", SdfValueTypeNames->Token);
}

UsdShadeShader MaterialXNetwork::AddTexcoord(const std::string& name,
                                             const std::string& primvar) {
  UsdShadeShader node = AddNode(name, "ND_geompropvalue_vector2", SdfValueTypeNames->Float2);
  SetInput(node, "geomprop", SdfValueTypeNames->String, VtValue(primvar));
  return node;
}

UsdShadeShader MaterialXNetwork::AddImage(const std::string& name, const std::string& type,
                                          const std::string& asset_path,
                                          const std::string& color_space,
                                          const UsdShadeShader& texcoord) {
  static const struct {
    const char* type;
    const SdfValueTypeName* value;
  } kTypes[] = {{"color3", &SdfValueTypeNames->Color3f},   {"color4", &SdfValueTypeNames->Color4f},
                {"float", &SdfValueTypeNames->Float},      {"vector2", &SdfValueTypeNames->Float2},
                {"vector3", &SdfValueTypeNames->Float3},   {"vector4", &SdfValueTypeNames->Float4}};
  const SdfValueTypeName* out_type = nullptr;
  for (const auto& e : kTypes)
    if (type == e.type) out_type = e.value;
  if (!out_type) return UsdShadeShader();
  UsdShadeShader image = AddNode(name, "ND_image_" + type, *out_type);
  SetFileInput(image, "file", asset_path, color_space);
  UsdShadeShader coords = texcoord ? texcoord : AddTexcoord(name + "_texcoord");
  Connect(image, "texcoord", SdfValueTypeNames->Float2, coords);
  return image;
}

}  // namespace usd_scene_import
