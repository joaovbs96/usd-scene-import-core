// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/usd/surface_material.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <pxr/base/gf/matrix4d.h>
#include <pxr/base/gf/vec2f.h>
#include <pxr/base/gf/vec3f.h>
#include <pxr/base/tf/token.h>
#include <pxr/usd/sdf/valueTypeName.h>
#include <pxr/usd/usdShade/shader.h>

#include "usd_scene_import/usd/convert.h"
#include "usd_scene_import/usd/mtlx.h"

PXR_NAMESPACE_USING_DIRECTIVE

namespace usd_scene_import {

namespace {

const char* const kSurfaceName = "Surface";
const char* const kDisplacementName = "Displacement";
// The MaterialX colour space name given to data images.
const char* const kColorSpaceRaw = "raw";

// A value in a graph under construction: a constant, or the output of a node.
struct Operand {
  ValueType type = ValueType::kFloat;
  bool constant = true;
  Vec3 value{};
  std::string color_space;  // of a colour constant; empty: lin_rec709
  UsdShadeShader node;
  std::string name;  // of the node
};

const char* OpName(TextureNode::Op op) {
  switch (op) {
    case TextureNode::Op::kAdd: return "add";
    case TextureNode::Op::kSubtract: return "subtract";
    case TextureNode::Op::kMultiply: return "multiply";
    case TextureNode::Op::kDivide: return "divide";
    case TextureNode::Op::kPower: return "power";
    case TextureNode::Op::kMin: return "min";
    case TextureNode::Op::kMax: return "max";
  }
  return "add";
}

GfVec3f ToVec3f(const Vec3& v) {
  return GfVec3f(static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]));
}

GfVec2f ToVec2f(double x, double y) {
  return GfVec2f(static_cast<float>(x), static_cast<float>(y));
}

SdfValueTypeName UsdType(ValueType t) {
  switch (t) {
    case ValueType::kColor: return SdfValueTypeNames->Color3f;
    case ValueType::kVector3: return SdfValueTypeNames->Float3;
    case ValueType::kFloat: break;
  }
  return SdfValueTypeNames->Float;
}

// The node definition suffix of a value type (ND_add_<suffix>).
const char* TypeSuffix(ValueType t) {
  switch (t) {
    case ValueType::kColor: return "color3";
    case ValueType::kVector3: return "vector3";
    case ValueType::kFloat: break;
  }
  return "float";
}

// The colorSpace tag of a constant: lin_rec709 unless it names another.
std::string ColorSpaceOf(const std::string& color_space) {
  return color_space.empty() ? std::string(kColorSpaceLinear) : color_space;
}

std::string Join(const std::string& position, const std::string& word) {
  return position.empty() ? word : position + "_" + word;
}

class Builder {
 public:
  Builder(const UsdStagePtr& stage, const SdfPath& path) : net_(stage, path) {
    used_.insert("TexCoord");
  }

  UsdShadeMaterial Build(const SurfaceSpec& spec) {
    UsdShadeShader root = Surface(spec, "", kSurfaceName);
    net_.SetSurface(root);
    if (spec.displacement) {
      // After the surface, so a displacement never renames the surface's nodes.
      const Operand height = Build(spec.displacement, "displacement");
      UsdShadeShader node =
          Node(kDisplacementName, "ND_displacement_float", SdfValueTypeNames->Token);
      if (height.type == ValueType::kColor) Bind(node, "displacement", Luminance(height));
      else Bind(node, "displacement", height);
      net_.SetInput(node, "scale", SdfValueTypeNames->Float,
                    VtValue(static_cast<float>(spec.displacement_scale)));
      net_.SetDisplacement(node);
    }
    return net_.material();
  }

 private:
  MaterialXNetwork net_;
  std::set<std::string> used_;
  UsdShadeShader texcoord_;
  std::map<std::vector<double>, UsdShadeShader> uv_nodes_;
  std::map<std::vector<double>, UsdShadeShader> projections_;
  std::map<const TextureNode*, Operand> cache_;
  std::map<std::string, Operand> luminance_;  // by the name of the colour node

  // `name`, or the first of name_2, name_3, ... that is not taken.
  std::string Unique(const std::string& name) {
    std::string result = name;
    for (int n = 2; !used_.insert(result).second; ++n) result = name + "_" + std::to_string(n);
    return result;
  }

  UsdShadeShader Node(const std::string& name, const std::string& id, const SdfValueTypeName& t,
                      std::string* final_name = nullptr) {
    const std::string unique = Unique(name);
    if (final_name) *final_name = unique;
    return net_.AddNode(unique, id, t);
  }

  static Operand Make(const UsdShadeShader& node, ValueType type, const std::string& name) {
    Operand op;
    op.constant = false;
    op.type = type;
    op.node = node;
    op.name = name;
    return op;
  }

  // Sets `node.inputs:<input>` to a constant or connects it to the operand.
  void Bind(const UsdShadeShader& node, const std::string& input, const Operand& op) {
    if (op.constant) {
      if (op.type == ValueType::kColor)
        net_.SetColorInput(node, input, ToVec3f(op.value), ColorSpaceOf(op.color_space));
      else if (op.type == ValueType::kVector3)
        net_.SetInput(node, input, SdfValueTypeNames->Float3, VtValue(ToVec3f(op.value)));
      else
        net_.SetInput(node, input, SdfValueTypeNames->Float,
                      VtValue(static_cast<float>(op.value[0])));
    } else {
      net_.Connect(node, input, UsdType(op.type), op.node);
    }
  }

  // ---- coordinates

  UsdShadeShader Texcoord() {
    if (!texcoord_) texcoord_ = net_.AddTexcoord("TexCoord");
    return texcoord_;
  }

  static std::vector<double> ProjectionKey(const TexcoordProjection& p) {
    std::vector<double> key = {static_cast<double>(p.kind)};
    if (p.kind == TexcoordProjection::Kind::kUv) return key;
    key.insert(key.end(), p.from_world.begin(), p.from_world.end());
    if (p.kind == TexcoordProjection::Kind::kPlanar) {
      key.insert(key.end(), p.s_axis.begin(), p.s_axis.end());
      key.insert(key.end(), p.t_axis.begin(), p.t_axis.end());
      key.push_back(p.s_offset);
      key.push_back(p.t_offset);
    }
    return key;
  }

  // The vector2 node of the texture coordinates a projection gives (the
  // texcoord node for kUv). One chain per distinct projection, named for the
  // position of the first reader: <position>_proj_*.
  UsdShadeShader Projection(const TexcoordProjection& p, const std::string& position) {
    if (p.kind == TexcoordProjection::Kind::kUv) return Texcoord();
    const std::vector<double> key = ProjectionKey(p);
    if (auto it = projections_.find(key); it != projections_.end()) return it->second;
    const SdfValueTypeName vec2 = SdfValueTypeNames->Float2, vec3 = SdfValueTypeNames->Float3,
                           flt = SdfValueTypeNames->Float;
    const std::string base = Join(position, "proj");
    UsdShadeShader point = Node(base + "_position", "ND_position_vector3", vec3);
    net_.SetInput(point, "space", SdfValueTypeNames->String, VtValue(std::string("world")));
    if (p.from_world != Mat4Identity()) {
      // MaterialX matrices multiply row vectors, as Gf does: the matrix is
      // authored as the GfMatrix4d of from_world.
      UsdShadeShader moved = Node(base + "_transform", "ND_transformmatrix_vector3M4", vec3);
      net_.Connect(moved, "in", vec3, point);
      net_.SetInput(moved, "mat", SdfValueTypeNames->Matrix4d, VtValue(ToGf(p.from_world)));
      point = moved;
    }
    auto extract = [&](UsdShadeShader v, int index, const char* role) {
      UsdShadeShader e = Node(base + "_" + role, "ND_extract_vector3", flt);
      net_.Connect(e, "in", vec3, v);
      net_.SetInput(e, "index", SdfValueTypeNames->Int, VtValue(index));
      return e;
    };
    auto binary = [&](const char* op, UsdShadeShader a, double b, const std::string& role) {
      UsdShadeShader n = Node(base + "_" + role, std::string("ND_") + op + "_float", flt);
      net_.Connect(n, "in1", flt, a);
      net_.SetInput(n, "in2", flt, VtValue(static_cast<float>(b)));
      return n;
    };
    auto atan2 = [&](UsdShadeShader y, UsdShadeShader x, const char* role) {
      UsdShadeShader n = Node(base + "_" + role, "ND_atan2_float", flt);
      net_.Connect(n, "iny", flt, y);
      net_.Connect(n, "inx", flt, x);
      return n;
    };
    UsdShadeShader s, t;
    switch (p.kind) {
      case TexcoordProjection::Kind::kUv:
        break;
      case TexcoordProjection::Kind::kPlanar: {
        auto axis = [&](const Vec3& a, double offset, const char* role) {
          UsdShadeShader dot = Node(base + "_" + role + "_dot", "ND_dotproduct_vector3", flt);
          net_.Connect(dot, "in1", vec3, point);
          net_.SetInput(dot, "in2", vec3, VtValue(ToVec3f(a)));
          return offset != 0 ? binary("add", dot, offset, role) : dot;
        };
        s = axis(p.s_axis, p.s_offset, "s");
        t = axis(p.t_axis, p.t_offset, "t");
        break;
      }
      case TexcoordProjection::Kind::kSpherical: {
        UsdShadeShader dir = Node(base + "_direction", "ND_normalize_vector3", vec3);
        net_.Connect(dir, "in", vec3, point);
        UsdShadeShader z = Node(base + "_z_clamp", "ND_clamp_float", flt);
        net_.Connect(z, "in", flt, extract(dir, 2, "z"));
        net_.SetInput(z, "low", flt, VtValue(-1.0f));
        net_.SetInput(z, "high", flt, VtValue(1.0f));
        UsdShadeShader theta = Node(base + "_theta", "ND_acos_float", flt);
        net_.Connect(theta, "in", flt, z);
        s = binary("multiply", theta, 1.0 / kPi, "s");
        // Separate statements: argument evaluation order is unspecified, and it
        // decides the order the nodes are authored in.
        const UsdShadeShader x = extract(dir, 0, "x");
        const UsdShadeShader y = extract(dir, 1, "y");
        UsdShadeShader phi = atan2(y, x, "phi");
        // modulo is x - floor(x / 1): wraps the negative half to [0.5, 1).
        t = binary("modulo", binary("multiply", phi, 0.5 / kPi, "t_turns"), 1.0, "t");
        break;
      }
      case TexcoordProjection::Kind::kCylindrical: {
        const UsdShadeShader x = extract(point, 0, "x");
        const UsdShadeShader y = extract(point, 1, "y");
        UsdShadeShader phi = atan2(y, x, "phi");
        s = binary("add", binary("multiply", phi, 0.5 / kPi, "s_turns"), 0.5, "s");
        t = extract(point, 2, "z");
        break;
      }
    }
    UsdShadeShader out = Node(base, "ND_combine2_vector2", vec2);
    net_.Connect(out, "in1", flt, s);
    net_.Connect(out, "in2", flt, t);
    projections_[key] = out;
    return out;
  }

  // The vector2 node of an affine map of the texture coordinates of
  // `projection` (the projection's own node for the identity). One node per
  // distinct map, named for the position of the first reader.
  UsdShadeShader Uv(const Affine2& m, const std::string& position,
                    const TexcoordProjection& projection = TexcoordProjection()) {
    if (IsIdentity(m)) return Projection(projection, position);
    std::vector<double> key = ProjectionKey(projection);
    for (double v : {m.a, m.b, m.c, m.d, m.e, m.f}) key.push_back(v);
    if (auto it = uv_nodes_.find(key); it != uv_nodes_.end()) return it->second;
    const SdfValueTypeName vec2 = SdfValueTypeNames->Float2;
    const UsdShadeShader source = Projection(projection, position);
    UsdShadeShader out = source;
    if (m.b == 0 && m.c == 0) {
      if (m.a != 1 || m.d != 1) {
        UsdShadeShader scale = Node(Join(position, "uv_scale"), "ND_multiply_vector2", vec2);
        net_.Connect(scale, "in1", vec2, out);
        net_.SetInput(scale, "in2", vec2, VtValue(ToVec2f(m.a, m.d)));
        out = scale;
      }
    } else {
      auto row = [&](const char* role, double x, double y) {
        UsdShadeShader dot =
            Node(Join(position, role), "ND_dotproduct_vector2", SdfValueTypeNames->Float);
        net_.Connect(dot, "in1", vec2, source);
        net_.SetInput(dot, "in2", vec2, VtValue(ToVec2f(x, y)));
        return dot;
      };
      UsdShadeShader u = row("uv_u", m.a, m.c), v = row("uv_v", m.b, m.d);
      out = Node(Join(position, "uv_affine"), "ND_combine2_vector2", vec2);
      net_.Connect(out, "in1", SdfValueTypeNames->Float, u);
      net_.Connect(out, "in2", SdfValueTypeNames->Float, v);
    }
    if (m.e != 0 || m.f != 0) {
      UsdShadeShader add = Node(Join(position, "uv_offset"), "ND_add_vector2", vec2);
      net_.Connect(add, "in1", vec2, out);
      net_.SetInput(add, "in2", vec2, VtValue(ToVec2f(m.e, m.f)));
      out = add;
    }
    uv_nodes_[key] = out;
    return out;
  }

  // ---- texture graphs

  Operand Luminance(const Operand& color) {
    if (color.constant) {
      Operand f;
      f.type = ValueType::kFloat;
      // Rec. 709 luminance of the value converted to linear Rec. 709.
      Vec3 c = color.value;
      ColorToLinearRec709(color.value, color.color_space, &c);
      f.value = {0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2], 0, 0};
      return f;
    }
    // One reduction per node, however many places read it as a float.
    if (auto it = luminance_.find(color.name); it != luminance_.end()) return it->second;
    // MaterialX's luminance is colour to colour (the luminance in every
    // channel); the float is its first channel.
    UsdShadeShader rgb = Node(color.name + "_luminance_rgb", "ND_luminance_color3",
                              SdfValueTypeNames->Color3f);
    Bind(rgb, "in", color);
    // The nodedef default is ACEScg; the colour is linear Rec. 709.
    net_.SetInput(rgb, "lumacoeffs", SdfValueTypeNames->Color3f,
                  VtValue(GfVec3f(0.2126f, 0.7152f, 0.0722f)));
    std::string name;
    UsdShadeShader node = Node(color.name + "_luminance", "ND_extract_color3",
                               SdfValueTypeNames->Float, &name);
    net_.Connect(node, "in", SdfValueTypeNames->Color3f, rgb);
    net_.SetInput(node, "index", SdfValueTypeNames->Int, VtValue(0));
    return luminance_[color.name] = Make(node, ValueType::kFloat, name);
  }

  Operand Image(const TextureNode& t, const std::string& position) {
    const char* type = "color3";
    ValueType out_type = ValueType::kColor;
    if (t.channels == ImageChannels::kFloat) {
      type = "float";
      out_type = ValueType::kFloat;
    } else if (t.channels == ImageChannels::kVector3) {
      type = "vector3";
      out_type = ValueType::kVector3;
    } else if (t.channels == ImageChannels::kAlpha) {
      type = "color4";
    }
    std::string name;
    UsdShadeShader image = Node(Join(position, "image"), std::string("ND_image_") + type,
                                t.channels == ImageChannels::kAlpha ? SdfValueTypeNames->Color4f
                                                                    : UsdType(out_type),
                                &name);
    const ImageSource& s = t.image;
    net_.SetFileInput(image, "file", s.file,
                      s.color_space.empty() ? std::string(kColorSpaceRaw) : s.color_space);
    net_.SetInput(image, "uaddressmode", SdfValueTypeNames->String, VtValue(s.wrap_u));
    net_.SetInput(image, "vaddressmode", SdfValueTypeNames->String, VtValue(s.wrap_v));
    if (s.closest)
      net_.SetInput(image, "filtertype", SdfValueTypeNames->String,
                    VtValue(std::string("closest")));
    net_.Connect(image, "texcoord", SdfValueTypeNames->Float2, Uv(s.uv, position, s.projection));
    if (t.channels == ImageChannels::kAlpha) {
      std::string alpha;
      UsdShadeShader node = Node(Join(position, "image_a"), "ND_extract_color4",
                                 SdfValueTypeNames->Float, &alpha);
      net_.Connect(node, "in", SdfValueTypeNames->Color4f, image);
      net_.SetInput(node, "index", SdfValueTypeNames->Int, VtValue(3));
      return Make(node, ValueType::kFloat, alpha);
    }
    Operand op = Make(image, out_type, name);
    if (t.channels == ImageChannels::kLuminance) op = Luminance(op);
    if (t.channels == ImageChannels::kAverage) {
      // MaterialX's luminance with equal weights; colour to colour, the mean in every channel.
      UsdShadeShader rgb = Node(Join(position, "image_mean_rgb"), "ND_luminance_color3",
                                SdfValueTypeNames->Color3f);
      Bind(rgb, "in", op);
      net_.SetInput(rgb, "lumacoeffs", SdfValueTypeNames->Color3f,
                    VtValue(GfVec3f(1.0f / 3.0f)));
      std::string mean;
      UsdShadeShader node = Node(Join(position, "image_mean"), "ND_extract_color3",
                                 SdfValueTypeNames->Float, &mean);
      net_.Connect(node, "in", SdfValueTypeNames->Color3f, rgb);
      net_.SetInput(node, "index", SdfValueTypeNames->Int, VtValue(0));
      op = Make(node, ValueType::kFloat, mean);
    }
    if (t.channels == ImageChannels::kFirstChannel) {
      std::string first;
      UsdShadeShader node = Node(Join(position, "image_r"), "ND_extract_color3",
                                 SdfValueTypeNames->Float, &first);
      Bind(node, "in", op);
      net_.SetInput(node, "index", SdfValueTypeNames->Int, VtValue(0));
      op = Make(node, ValueType::kFloat, first);
    }
    return op;
  }

  // The operand of `texture`, which sits at `position`.
  Operand Build(const TexturePtr& texture, const std::string& position) {
    const TextureNode& t = *texture;
    if (t.kind == TextureNode::Kind::kConstant) {
      Operand op;
      op.type = t.type;
      op.value = t.value;
      op.color_space = t.color_space;
      return op;
    }
    if (auto it = cache_.find(&t); it != cache_.end()) return it->second;
    Operand result;
    switch (t.kind) {
      case TextureNode::Kind::kConstant:
        break;
      case TextureNode::Kind::kImage:
        result = Image(t, position);
        break;
      case TextureNode::Kind::kBinary: {
        const std::string self = Join(position, OpName(t.op));
        const Operand a = Build(t.inputs[0], self + "_a");
        Operand b = Build(t.inputs[1], self + "_b");
        if (b.type == ValueType::kColor && a.type != ValueType::kColor) b = Luminance(b);
        // A colour or vector with a float operand uses the mixed-type node.
        const bool mixed = a.type != ValueType::kFloat && b.type != a.type;
        const std::string id = std::string("ND_") + OpName(t.op) + "_" + TypeSuffix(a.type) +
                               (mixed ? "FA" : "");
        std::string name;
        UsdShadeShader op = Node(self, id, UsdType(a.type), &name);
        Bind(op, "in1", a);
        Bind(op, "in2", b);
        result = Make(op, a.type, name);
        break;
      }
      case TextureNode::Kind::kMix: {
        const std::string self = Join(position, "mix");
        const Operand a = Build(t.inputs[0], self + "_a");
        const Operand b = Build(t.inputs[1], self + "_b");
        Operand amount = Build(t.inputs[2], self + "_amount");
        if (amount.type == ValueType::kColor) amount = Luminance(amount);
        std::string name;
        UsdShadeShader mix =
            Node(self, std::string("ND_mix_") + TypeSuffix(a.type), UsdType(a.type), &name);
        Bind(mix, "bg", a);
        Bind(mix, "fg", b);
        Bind(mix, "mix", amount);
        result = Make(mix, a.type, name);
        break;
      }
      case TextureNode::Kind::kChecker: {
        const std::string self = Join(position, "checker");
        const Operand a = Build(t.inputs[0], self + "_a");
        const Operand b = Build(t.inputs[1], self + "_b");
        const SdfValueTypeName vec2 = SdfValueTypeNames->Float2, flt = SdfValueTypeNames->Float;
        // The parity of floor(u) + floor(v) is 0 on the even cells.
        UsdShadeShader cell = Node(self + "_cell", "ND_floor_vector2", vec2);
        net_.Connect(cell, "in", vec2, Uv(t.uv, position, t.projection));
        UsdShadeShader sum = Node(self + "_sum", "ND_dotproduct_vector2", flt);
        net_.Connect(sum, "in1", vec2, cell);
        net_.SetInput(sum, "in2", vec2, VtValue(GfVec2f(1.0f, 1.0f)));
        UsdShadeShader parity = Node(self + "_parity", "ND_modulo_float", flt);
        net_.Connect(parity, "in1", flt, sum);
        net_.SetInput(parity, "in2", flt, VtValue(2.0f));
        std::string name;
        UsdShadeShader mix =
            Node(self, std::string("ND_mix_") + TypeSuffix(a.type), UsdType(a.type), &name);
        Bind(mix, "bg", a);
        Bind(mix, "fg", b);
        net_.Connect(mix, "mix", flt, parity);
        result = Make(mix, a.type, name);
        break;
      }
      case TextureNode::Kind::kNormalMap: {
        const std::string self = Join(position, "normal_map");
        const Operand image = Build(t.inputs[0], self + "_in");
        std::string name;
        const float s = static_cast<float>(t.scale);
        // A flipped bitangent is a negative scale of the second axis
        // (normalmap's vector2 form scales x and y separately).
        UsdShadeShader map =
            Node(self, t.flip_bitangent ? "ND_normalmap_vector2" : "ND_normalmap_float",
                 UsdType(ValueType::kVector3), &name);
        Bind(map, "in", image);
        if (t.flip_bitangent)
          net_.SetInput(map, "scale", SdfValueTypeNames->Float2, VtValue(GfVec2f(s, -s)));
        else
          net_.SetInput(map, "scale", SdfValueTypeNames->Float, VtValue(s));
        result = Make(map, ValueType::kVector3, name);
        break;
      }
      case TextureNode::Kind::kPrimvar: {
        const bool color = t.type == ValueType::kColor;
        const ValueType type = color ? ValueType::kColor
                               : t.type == ValueType::kVector3 ? ValueType::kVector3
                                                               : ValueType::kFloat;
        const char* id = color ? "ND_geompropvalue_color3"
                         : type == ValueType::kVector3 ? "ND_geompropvalue_vector3"
                                                       : "ND_geompropvalue_float";
        std::string name;
        UsdShadeShader reader = Node(Join(position, "primvar"), id, UsdType(type), &name);
        net_.SetInput(reader, "geomprop", SdfValueTypeNames->String, VtValue(t.primvar));
        result = Make(reader, type, name);
        break;
      }
      case TextureNode::Kind::kBitangent: {
        std::string name;
        UsdShadeShader reader = Node(Join(position, "bitangent"), "ND_bitangent_vector3",
                                     UsdType(ValueType::kVector3), &name);
        net_.SetInput(reader, "space", SdfValueTypeNames->String, VtValue(std::string("world")));
        result = Make(reader, ValueType::kVector3, name);
        break;
      }
      case TextureNode::Kind::kBump: {
        const std::string self = Join(position, "bump");
        const Operand height = Build(t.inputs[0], self + "_height");
        std::string name;
        UsdShadeShader bump = Node(self, "ND_bump_vector3", UsdType(ValueType::kVector3), &name);
        Bind(bump, "height", height);
        net_.SetInput(bump, "scale", SdfValueTypeNames->Float,
                      VtValue(static_cast<float>(t.scale)));
        result = Make(bump, ValueType::kVector3, name);
        break;
      }
    }
    cache_[&t] = result;
    return result;
  }

  // ---- surfaces

  static SurfaceSpec WithInputs(SurfaceSpec child, const std::vector<SurfaceInput>& extra) {
    for (const SurfaceInput& in : extra) {
      auto existing = std::find_if(child.inputs.begin(), child.inputs.end(),
                                   [&](const SurfaceInput& e) { return e.name == in.name; });
      if (existing != child.inputs.end()) *existing = in;
      else child.inputs.push_back(in);
    }
    return child;
  }

  // `branch` is the path of the surface in the mixes above it ("", "bg",
  // "bg_fg", ...); `name` is the name of its shader.
  UsdShadeShader Surface(const SurfaceSpec& spec, const std::string& branch,
                         const std::string& name) {
    if (spec.mix) {
      const SurfaceMix& mix = *spec.mix;
      UsdShadeShader node =
          net_.AddNode(Unique(name), "ND_mix_surfaceshader", SdfValueTypeNames->Token);
      UsdShadeShader bg =
          Surface(WithInputs(mix.bg, spec.inputs), Join(branch, "bg"), name + "_bg");
      UsdShadeShader fg =
          Surface(WithInputs(mix.fg, spec.inputs), Join(branch, "fg"), name + "_fg");
      net_.Connect(node, "bg", SdfValueTypeNames->Token, bg);
      net_.Connect(node, "fg", SdfValueTypeNames->Token, fg);
      Operand amount;
      if (mix.amount.texture) amount = Build(mix.amount.texture, Join(branch, "mix"));
      else amount.value = mix.amount.constant;
      if (amount.type == ValueType::kColor) amount = Luminance(amount);
      Bind(node, "mix", amount);
      return node;
    }
    UsdShadeShader surface = net_.AddOpenPbrSurface(Unique(name));
    // OpenPBR's parameter order; inputs the shader does not know come last, by name.
    std::vector<const SurfaceInput*> inputs;
    for (const SurfaceInput& in : spec.inputs) inputs.push_back(&in);
    std::stable_sort(inputs.begin(), inputs.end(),
                     [](const SurfaceInput* x, const SurfaceInput* y) {
                       const int rx = OpenPbrInputRank(x->name), ry = OpenPbrInputRank(y->name);
                       return rx != ry ? rx < ry : x->name < y->name;
                     });
    for (const SurfaceInput* in : inputs) {
      if (in->value.texture) {
        Operand value = Build(in->value.texture, Join(branch, in->name));
        if (in->type == SurfaceInput::Type::kFloat && value.type == ValueType::kColor)
          value = Luminance(value);
        Bind(surface, in->name, value);
        continue;
      }
      switch (in->type) {
        case SurfaceInput::Type::kFloat:
          net_.SetInput(surface, in->name, SdfValueTypeNames->Float,
                        VtValue(static_cast<float>(in->value.constant[0])));
          break;
        case SurfaceInput::Type::kColor:
          net_.SetColorInput(surface, in->name, ToVec3f(in->value.constant),
                             ColorSpaceOf(in->color_space));
          break;
        case SurfaceInput::Type::kBool:
          net_.SetInput(surface, in->name, SdfValueTypeNames->Bool,
                        VtValue(in->value.constant[0] != 0));
          break;
        case SurfaceInput::Type::kVector3:
          break;  // only a texture can feed a vector input
      }
    }
    return surface;
  }
};

}  // namespace

UsdShadeMaterial DefineSurfaceMaterial(const UsdStagePtr& stage, const SdfPath& path,
                                       const SurfaceSpec& spec) {
  return Builder(stage, path).Build(spec);
}

}  // namespace usd_scene_import
