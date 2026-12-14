// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/surface_spec.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace usd_scene_import {

// ---------------------------------------------------------------- factories

TexturePtr ConstantColor(const Vec3& value, const std::string& color_space) {
  auto node = std::make_shared<TextureNode>();
  node->kind = TextureNode::Kind::kConstant;
  node->type = ValueType::kColor;
  node->value = value;
  node->color_space = color_space;
  return node;
}

bool ColorToLinearRec709(const Vec3& value, const std::string& color_space, Vec3* out) {
  // Rows of the matrices from each space's primaries to linear Rec. 709
  // (both D65; AP0 through a Bradford adaptation from D60).
  static const double kRec2020[9] = {1.6604910021, -0.5876411388, -0.0728498633,
                                     -0.1245504745, 1.1328998971, -0.0083494226,
                                     -0.0181507634, -0.1005788980, 1.1187296614};
  static const double kP3D65[9] = {1.2249401763, -0.2249401763, 0.0,
                                   -0.0420569547, 1.0420569547, 0.0,
                                   -0.0196375546, -0.0786360456, 1.0982736001};
  static const double kAp0[9] = {2.5216861867, -1.1341309882, -0.3875551985,
                                 -0.2764799142, 1.3727190877, -0.0962391734,
                                 -0.0153780650, -0.1529753359, 1.1683534008};
  const double* m = nullptr;
  if (color_space.empty() || color_space == kColorSpaceLinearRec709) {
    *out = value;
    return true;
  }
  if (color_space == kColorSpaceLinearRec2020) m = kRec2020;
  else if (color_space == kColorSpaceLinearP3D65) m = kP3D65;
  else if (color_space == kColorSpaceAcesAp0) m = kAp0;
  else return false;
  for (int r = 0; r < 3; ++r)
    (*out)[r] = m[3 * r] * value[0] + m[3 * r + 1] * value[1] + m[3 * r + 2] * value[2];
  return true;
}

TexturePtr ConstantFloat(double value) {
  auto node = std::make_shared<TextureNode>();
  node->kind = TextureNode::Kind::kConstant;
  node->type = ValueType::kFloat;
  node->value = {value, 0, 0};
  return node;
}

TexturePtr ImageTexture(const ImageSource& image, ImageChannels channels) {
  auto node = std::make_shared<TextureNode>();
  node->kind = TextureNode::Kind::kImage;
  node->channels = channels;
  node->type = channels == ImageChannels::kColor    ? ValueType::kColor
               : channels == ImageChannels::kVector3 ? ValueType::kVector3
                                                     : ValueType::kFloat;
  node->image = image;
  return node;
}

TexturePtr BinaryTexture(TextureNode::Op op, TexturePtr a, TexturePtr b) {
  auto node = std::make_shared<TextureNode>();
  node->kind = TextureNode::Kind::kBinary;
  node->type = a->type;
  node->op = op;
  node->inputs = {std::move(a), std::move(b)};
  return node;
}

TexturePtr MixTexture(TexturePtr a, TexturePtr b, TexturePtr amount) {
  auto node = std::make_shared<TextureNode>();
  node->kind = TextureNode::Kind::kMix;
  node->type = a->type;
  node->inputs = {std::move(a), std::move(b), std::move(amount)};
  return node;
}

TexturePtr CheckerTexture(TexturePtr a, TexturePtr b, const Affine2& uv,
                          const TexcoordProjection& projection) {
  auto node = std::make_shared<TextureNode>();
  node->kind = TextureNode::Kind::kChecker;
  node->type = a->type;
  node->uv = uv;
  node->projection = projection;
  node->inputs = {std::move(a), std::move(b)};
  return node;
}

TexturePtr NormalMapTexture(TexturePtr image, double scale, bool flip_bitangent) {
  auto node = std::make_shared<TextureNode>();
  node->kind = TextureNode::Kind::kNormalMap;
  node->type = ValueType::kVector3;
  node->scale = scale;
  node->flip_bitangent = flip_bitangent;
  node->inputs = {std::move(image)};
  return node;
}

TexturePtr BumpTexture(TexturePtr height, double scale) {
  auto node = std::make_shared<TextureNode>();
  node->kind = TextureNode::Kind::kBump;
  node->type = ValueType::kVector3;
  node->scale = scale;
  node->inputs = {std::move(height)};
  return node;
}

TexturePtr PrimvarTexture(const std::string& name, ValueType type) {
  auto node = std::make_shared<TextureNode>();
  node->kind = TextureNode::Kind::kPrimvar;
  node->type = type;
  node->primvar = name;
  return node;
}

TexturePtr BitangentTexture() {
  auto node = std::make_shared<TextureNode>();
  node->kind = TextureNode::Kind::kBitangent;
  node->type = ValueType::kVector3;
  return node;
}

// ------------------------------------------------------------- SurfaceSpec

namespace {

void Replace(std::vector<SurfaceInput>* inputs, SurfaceInput input) {
  for (SurfaceInput& existing : *inputs) {
    if (existing.name == input.name) {
      existing = std::move(input);
      return;
    }
  }
  inputs->push_back(std::move(input));
}

}  // namespace

void SurfaceSpec::SetFloat(const std::string& name, double value) {
  SurfaceInput in;
  in.name = name;
  in.type = SurfaceInput::Type::kFloat;
  in.value.constant = {value, 0, 0};
  Replace(&inputs, std::move(in));
}

void SurfaceSpec::SetColor(const std::string& name, const Vec3& value,
                           const std::string& color_space) {
  SurfaceInput in;
  in.name = name;
  in.type = SurfaceInput::Type::kColor;
  in.value.constant = value;
  in.color_space = color_space;
  Replace(&inputs, std::move(in));
}

void SurfaceSpec::SetBool(const std::string& name, bool value) {
  SurfaceInput in;
  in.name = name;
  in.type = SurfaceInput::Type::kBool;
  in.value.constant = {value ? 1.0 : 0.0, 0, 0};
  Replace(&inputs, std::move(in));
}

void SurfaceSpec::SetTexture(const std::string& name, SurfaceInput::Type type,
                             TexturePtr texture) {
  SurfaceInput in;
  in.name = name;
  in.type = type;
  in.value.texture = std::move(texture);
  Replace(&inputs, std::move(in));
}

const SurfaceInput* SurfaceSpec::Find(const std::string& name) const {
  for (const SurfaceInput& in : inputs)
    if (in.name == name) return &in;
  return nullptr;
}

namespace {

void CollectFiles(const TextureNode& node, std::vector<std::string>* files,
                  std::set<std::string>* seen, std::set<const TextureNode*>* visited) {
  if (!visited->insert(&node).second) return;
  if (node.kind == TextureNode::Kind::kImage && seen->insert(node.image.file).second)
    files->push_back(node.image.file);
  for (const TexturePtr& input : node.inputs) CollectFiles(*input, files, seen, visited);
}

void CollectSpecFiles(const SurfaceSpec& spec, std::vector<std::string>* files,
                      std::set<std::string>* seen, std::set<const TextureNode*>* visited) {
  for (const SurfaceInput& in : spec.inputs)
    if (in.value.texture) CollectFiles(*in.value.texture, files, seen, visited);
  if (spec.mix) {
    CollectSpecFiles(spec.mix->bg, files, seen, visited);
    CollectSpecFiles(spec.mix->fg, files, seen, visited);
    if (spec.mix->amount.texture) CollectFiles(*spec.mix->amount.texture, files, seen, visited);
  }
}

}  // namespace

ThinWalledSubsurface ThinWalledSubsurfaceFromAlbedos(const Vec3& reflectance,
                                                     const Vec3& transmittance) {
  ThinWalledSubsurface out;
  double rm = 0, tm = 0;
  for (size_t i = 0; i < 3; ++i) {
    auto unit = [](double v) { return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0; };
    const double r = unit(reflectance[i]), t = unit(transmittance[i]);
    out.color[i] = std::min(1.0, r + t);
    rm += r / 3;
    tm += t / 3;
  }
  out.anisotropy = rm + tm > 0 ? (tm - rm) / (rm + tm) : 0;
  return out;
}

std::vector<std::string> SurfaceTextureFiles(const SurfaceSpec& spec) {
  std::vector<std::string> files;
  std::set<std::string> seen;
  std::set<const TextureNode*> visited;
  CollectSpecFiles(spec, &files, &seen, &visited);
  if (spec.displacement) CollectFiles(*spec.displacement, &files, &seen, &visited);
  return files;
}

int OpenPbrInputRank(const std::string& name) {
  // The parameter order of ND_open_pbr_surface_surfaceshader.
  static const char* const kOrder[] = {
      "base_weight", "base_color", "base_diffuse_roughness", "base_metalness",
      "specular_weight", "specular_color", "specular_roughness", "specular_ior",
      "specular_roughness_anisotropy",
      "transmission_weight", "transmission_color", "transmission_depth", "transmission_scatter",
      "transmission_scatter_anisotropy", "transmission_dispersion_scale",
      "transmission_dispersion_abbe_number",
      "subsurface_weight", "subsurface_color", "subsurface_radius", "subsurface_radius_scale",
      "subsurface_scatter_anisotropy",
      "fuzz_weight", "fuzz_color", "fuzz_roughness",
      "coat_weight", "coat_color", "coat_roughness", "coat_roughness_anisotropy", "coat_ior",
      "coat_darkening",
      "thin_film_weight", "thin_film_thickness", "thin_film_ior",
      "emission_luminance", "emission_color",
      "geometry_opacity", "geometry_thin_walled", "geometry_normal", "geometry_coat_normal",
      "geometry_tangent", "geometry_coat_tangent"};
  int rank = 0;
  for (const char* known : kOrder) {
    if (name == known) return rank;
    ++rank;
  }
  return rank;
}

}  // namespace usd_scene_import
