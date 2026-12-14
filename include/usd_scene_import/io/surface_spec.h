// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// A typed description of a MaterialX `open_pbr_surface`: inputs that are
// constants or small texture graphs, and a mix of two surfaces by a weight.
// The readers fill it from their own material model; usd/surface_material.h
// writes it as a MaterialX network. Only inputs that were set are authored, so
// the shader's defaults apply to the rest. Colours are linear Rec. 709 unless
// an image says otherwise. No OpenUSD here.

#ifndef USD_SCENE_IMPORT_IO_SURFACE_SPEC_H
#define USD_SCENE_IMPORT_IO_SURFACE_SPEC_H

#include <memory>
#include <string>
#include <vector>

#include "usd_scene_import/io/affine2.h"
#include "usd_scene_import/io/math.h"

namespace usd_scene_import {

struct TextureNode;
using TexturePtr = std::shared_ptr<const TextureNode>;

// The type of a value in a texture graph.
enum class ValueType { kFloat, kColor, kVector3 };

// How an image is read.
enum class ImageChannels {
  kColor,      // RGB
  kFloat,      // one channel, as MaterialX's float image reads it
  kVector3,    // three channels as a vector (normal maps)
  kLuminance,  // RGB read as a colour, then reduced to its luminance
  // RGB read as a colour (its colour space applies), then its first channel:
  // a float from the red channel of a colour-encoded file (MaterialX applies
  // colour spaces to colour images only).
  kFirstChannel,
  // RGB read as a colour (its colour space applies), then the mean of its channels.
  kAverage,
  // The alpha of an RGBA file, as a float. Colour spaces do not apply to it.
  kAlpha,
};

// Where texture coordinates come from: the mesh's `st` primvar, or a
// projection of the shading point's world position p' = from_world * p (a
// point; translation applied):
//   kPlanar       s = s_offset + dot(p', s_axis), t = t_offset + dot(p', t_axis)
//   kSpherical    d = normalize(p'), s = acos(clamp(d.z, -1, 1)) / pi,
//                 t = atan2(d.y, d.x) / (2 pi) wrapped to [0, 1)
//   kCylindrical  s = (pi + atan2(p'.y, p'.x)) / (2 pi), t = p'.z
// (the mappings of pbrt-v4, also used by other renderers). The 2D map of the
// texture (ImageSource::uv, a checker's uv) applies after the projection.
struct TexcoordProjection {
  enum class Kind { kUv, kPlanar, kSpherical, kCylindrical };
  Kind kind = Kind::kUv;
  Mat4 from_world = Mat4Identity();
  Vec3 s_axis{1, 0, 0}, t_axis{0, 1, 0};  // kPlanar
  double s_offset = 0, t_offset = 0;      // kPlanar
};

struct ImageSource {
  std::string file;         // the asset path as authored
  std::string color_space;  // MaterialX colour space of the file; empty: data (tagged "raw")
  // MaterialX address modes: "periodic", "clamp", "mirror" or "constant".
  std::string wrap_u = "periodic", wrap_v = "periodic";
  bool closest = false;  // nearest-texel filtering instead of linear
  // Applied to MaterialX texture coordinates (v = 0 at the bottom row of the
  // image) before the lookup.
  Affine2 uv;
  TexcoordProjection projection;  // the coordinates `uv` maps
};

// Colour spaces a colour constant can be tagged with (MaterialX / OCIO names).
// An empty tag is linear Rec. 709. Values are authored as they are, with the
// tag; the host converts them to its working space.
inline const char* const kColorSpaceLinearRec709 = "lin_rec709";
inline const char* const kColorSpaceLinearRec2020 = "lin_rec2020";
inline const char* const kColorSpaceLinearP3D65 = "lin_p3d65";
inline const char* const kColorSpaceAcesAp0 = "lin_ap0";

// `value` in `color_space` (one of the names above, empty: lin_rec709) as
// linear Rec. 709 (D65). AP0 is adapted from its D60 white with the Bradford
// transform, as the ACES and OCIO configs do. False (and `out` unchanged)
// for another name.
bool ColorToLinearRec709(const Vec3& value, const std::string& color_space, Vec3* out);

// A node of a texture graph. Build nodes with the factory functions below.
// Colour constants carry linear values in `color_space` (empty: linear
// Rec. 709); a float uses value[0]. A
// colour used where a float is needed (the amount of a mix, the second
// operand of a float operation) is reduced to its luminance; a tagged
// constant is converted to linear Rec. 709 first.
struct TextureNode {
  enum class Kind {
    kConstant,
    kImage,
    kBinary,
    kMix,
    kChecker,
    kNormalMap,  // a tangent-space normal map (a vector3 image); `scale` is its strength
    kBump,       // a height field (a float); `scale` is its height scale
    kPrimvar,    // the value of the primvar `primvar` of the bound geometry
    kBitangent,  // the world-space bitangent of the bound geometry (a vector3)
  };
  enum class Op { kAdd, kSubtract, kMultiply, kDivide, kPower, kMin, kMax };

  Kind kind = Kind::kConstant;
  ValueType type = ValueType::kFloat;
  Vec3 value{};                                    // kConstant
  std::string color_space;                         // kConstant colours; empty: lin_rec709
  ImageSource image;                               // kImage
  ImageChannels channels = ImageChannels::kColor;  // kImage
  Op op = Op::kAdd;                                // kBinary
  Affine2 uv;                                      // kChecker: the cells are those of floor(uv)
  TexcoordProjection projection;                   // kChecker: the coordinates `uv` maps
  double scale = 1;                                // kNormalMap, kBump
  // kNormalMap: the map's second (green) axis points along -bitangent. The
  // bitangent of the authored geometry follows +t; a source whose tangent
  // frame has the opposite bitangent (its v runs the other way) sets this.
  bool flip_bitangent = false;
  std::string primvar;                             // kPrimvar
  // kBinary: a, b (b is of a's type, or a float when a is a colour or vector);
  // kMix: a, b, amount (float): a * (1 - amount) + b * amount;
  // kChecker: a, b: a where floor(u) + floor(v) is even, otherwise b;
  // kNormalMap: the image; kBump: the height.
  std::vector<TexturePtr> inputs;
};

TexturePtr ConstantColor(const Vec3& value, const std::string& color_space = "");
TexturePtr ConstantFloat(double value);
TexturePtr ImageTexture(const ImageSource& image, ImageChannels channels);
TexturePtr BinaryTexture(TextureNode::Op op, TexturePtr a, TexturePtr b);
TexturePtr MixTexture(TexturePtr a, TexturePtr b, TexturePtr amount);
TexturePtr CheckerTexture(TexturePtr a, TexturePtr b, const Affine2& uv,
                          const TexcoordProjection& projection = {});
// `image` is an ImageTexture read as ImageChannels::kVector3.
TexturePtr NormalMapTexture(TexturePtr image, double scale, bool flip_bitangent = false);
TexturePtr BumpTexture(TexturePtr height, double scale);
// Reads the primvar `name` of the geometry the material is bound to (MaterialX
// geompropvalue) as a float, colour or vector; geometry without that primvar gives
// 0. Use it for vertex colours and other per-vertex data.
TexturePtr PrimvarTexture(const std::string& name, ValueType type);
// The world-space bitangent of the geometry the material is bound to (MaterialX
// bitangent, space "world"). As `geometry_tangent` it turns the surface's
// tangent frame by 90 degrees in the tangent plane, which swaps the axes of an
// anisotropic roughness.
TexturePtr BitangentTexture();

// A constant or a texture graph.
struct SurfaceValue {
  Vec3 constant{};
  TexturePtr texture;  // overrides `constant` when set
};

struct SurfaceInput {
  enum class Type { kFloat, kColor, kBool, kVector3 };
  std::string name;  // an input of ND_open_pbr_surface_surfaceshader
  Type type = Type::kFloat;
  SurfaceValue value;  // a kVector3 input (geometry_normal) is a texture
  // A kColor constant's colour space (authored as the input's colorSpace);
  // empty: lin_rec709.
  std::string color_space;
};

struct SurfaceMix;

// One open_pbr_surface, or a MaterialX mix of two surfaces (when `mix` is set;
// `inputs` then holds inputs added to both).
struct SurfaceSpec {
  std::vector<SurfaceInput> inputs;
  std::shared_ptr<const SurfaceMix> mix;
  // A geometric displacement of the surface along its normal by
  // `displacement` (a float texture or constant) times `displacement_scale`,
  // in the object space of the geometry (MaterialX displacement_float). Null:
  // none. It belongs to the whole material: only the top spec's is authored,
  // not those of the surfaces of a mix.
  TexturePtr displacement;
  double displacement_scale = 1;

  // Sets an input (replaces one of the same name).
  void SetFloat(const std::string& name, double value);
  void SetColor(const std::string& name, const Vec3& value, const std::string& color_space = "");
  void SetBool(const std::string& name, bool value);
  void SetTexture(const std::string& name, SurfaceInput::Type type, TexturePtr texture);
  const SurfaceInput* Find(const std::string& name) const;
};

// bg * (1 - amount) + fg * amount (MaterialX `mix` of surface shaders): an
// amount of 0 gives `bg`, 1 gives `fg`.
struct SurfaceMix {
  SurfaceSpec bg, fg;
  SurfaceValue amount;
};

// The files the textures of `spec` read, in order of first use.
std::vector<std::string> SurfaceTextureFiles(const SurfaceSpec& spec);

// The position of an OpenPBR input in the shader's parameter order, which is
// the order inputs are authored in; names the shader does not have rank after
// all others.
int OpenPbrInputRank(const std::string& name);

// OpenPBR's thin-walled subsurface (the specification's "Thin-walled mode"
// and OpenPBR's reference graph): a sheet that reflects 0.5 S (1 - g) and
// transmits 0.5 S (1 + g) of the light, S = subsurface_color and
// g = subsurface_scatter_anisotropy. MaterialX 1.39.5's open_pbr_surface graph
// applies S twice (S^2), which later MaterialX versions fix; the value
// authored is the specification's.
struct ThinWalledSubsurface {
  Vec3 color{};  // S
  double anisotropy = 0;  // g
};

// S and g from the diffuse reflectance R and transmittance T of a sheet (each
// clamped to [0, 1] per channel): S = min(1, R + T) per channel and
// g = (mean T - mean R) / (mean T + mean R), 0 when both are black.
ThinWalledSubsurface ThinWalledSubsurfaceFromAlbedos(const Vec3& reflectance,
                                                     const Vec3& transmittance);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_SURFACE_SPEC_H
