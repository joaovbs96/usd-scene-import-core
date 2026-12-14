// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Builds MaterialX node networks as UsdShade prims. Nodes are Shader prims
// whose `info:id` is a MaterialX node definition (ND_open_pbr_surface_surfaceshader,
// ND_image_color3, ...); the Material publishes the surface through
// `outputs:mtlx:surface`. No MaterialX library is needed to author a network.

#ifndef USD_SCENE_IMPORT_USD_MTLX_H
#define USD_SCENE_IMPORT_USD_MTLX_H

#include <string>

#include <pxr/base/gf/vec3f.h>
#include <pxr/base/tf/token.h>
#include <pxr/base/vt/value.h>
#include <pxr/pxr.h>
#include <pxr/usd/sdf/assetPath.h>
#include <pxr/usd/sdf/path.h>
#include <pxr/usd/sdf/valueTypeName.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdShade/material.h>
#include <pxr/usd/usdShade/shader.h>

namespace usd_scene_import {

// Colour space tags (the `colorSpace` metadata of a colour attribute or of a
// file input, as MaterialX reads it). `lin_rec709` is linear sRGB primaries,
// the space of Mitsuba 3 and pbrt-v4 RGB values; `srgb_texture` is the
// gamma-encoded sRGB of an 8-bit image.
inline const char* const kColorSpaceSrgb = "srgb_texture";
inline const char* const kColorSpaceLinear = "lin_rec709";

class MaterialXNetwork {
 public:
  // Defines (or reuses) the Material at `material_path`.
  MaterialXNetwork(const PXR_NS::UsdStagePtr& stage, const PXR_NS::SdfPath& material_path);

  const PXR_NS::UsdShadeMaterial& material() const { return material_; }

  // A node under the material. `shader_id` is the node definition name. Its
  // one output, of `output_type`, is `outputs:surface` for a surface shader
  // and `outputs:out` otherwise (OutputNameFor).
  PXR_NS::UsdShadeShader AddNode(const std::string& name, const std::string& shader_id,
                                 const PXR_NS::SdfValueTypeName& output_type);

  // Sets a constant input.
  bool SetInput(PXR_NS::UsdShadeShader node, const std::string& input,
                const PXR_NS::SdfValueTypeName& type, const PXR_NS::VtValue& value);

  // Sets a constant colour3 input and tags its colour space, so the value is
  // not read in the working space by default. The caller passes values that
  // already are in `color_space`; nothing is converted. Use this for every
  // colour-valued constant (base_color, emission_color, ...).
  bool SetColorInput(PXR_NS::UsdShadeShader node, const std::string& input,
                     const PXR_NS::GfVec3f& value,
                     const std::string& color_space = kColorSpaceLinear);

  // Sets a colour-managed image file input (an asset) and tags its colour space.
  bool SetFileInput(PXR_NS::UsdShadeShader node, const std::string& input,
                    const std::string& asset_path, const std::string& color_space);

  // Connects `node.inputs:<input>` to the output of `upstream`.
  bool Connect(PXR_NS::UsdShadeShader node, const std::string& input,
               const PXR_NS::SdfValueTypeName& type, const PXR_NS::UsdShadeShader& upstream);

  // Makes `displacement` (a displacement shader such as ND_displacement_float)
  // the material's MaterialX displacement (`outputs:mtlx:displacement`).
  bool SetDisplacement(const PXR_NS::UsdShadeShader& displacement);

  // Makes `surface` the material's MaterialX surface (`outputs:mtlx:surface`).
  bool SetSurface(const PXR_NS::UsdShadeShader& surface);

  // Convenience builders:
  // open_pbr_surface, with no inputs set.
  PXR_NS::UsdShadeShader AddOpenPbrSurface(const std::string& name = "OpenPbrSurface");
  // An image node ND_image_<type> ("color3", "float", "vector3", "color4",
  // "vector4", "vector2") reading `asset_path`, with texture coordinates read
  // from the `st` primvar (ND_geompropvalue_vector2) unless `texcoord` is a
  // valid node already.
  PXR_NS::UsdShadeShader AddImage(const std::string& name, const std::string& type,
                                  const std::string& asset_path, const std::string& color_space,
                                  const PXR_NS::UsdShadeShader& texcoord = PXR_NS::UsdShadeShader());
  PXR_NS::UsdShadeShader AddTexcoord(const std::string& name = "TexCoord",
                                     const std::string& primvar = "st");

 private:
  PXR_NS::UsdStagePtr stage_;
  PXR_NS::UsdShadeMaterial material_;
};

// "surface" for shaders whose output is a surface shader, otherwise "out".
std::string OutputNameFor(const PXR_NS::SdfValueTypeName& output_type,
                          const std::string& shader_id);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_USD_MTLX_H
