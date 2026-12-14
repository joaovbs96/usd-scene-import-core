// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/usd/author.h"

#include <cctype>
#include <cstddef>

#include <pxr/base/gf/range3f.h>
#include <pxr/base/gf/vec2f.h>
#include <pxr/base/gf/vec3f.h>
#include <pxr/base/gf/vec4f.h>
#include <pxr/base/tf/stringUtils.h>
#include <pxr/base/vt/array.h>
#include <pxr/usd/usdGeom/primvarsAPI.h>
#include <pxr/usd/usdGeom/tokens.h>
#include <pxr/usd/usdGeom/metrics.h>
#include <pxr/usd/sdf/changeBlock.h>
#include <pxr/usd/sdf/layer.h>
#include <pxr/usd/sdf/listOp.h>
#include <pxr/usd/sdf/primSpec.h>
#include <pxr/usd/sdf/reference.h>
#include <pxr/usd/usd/tokens.h>
#include <pxr/usd/usdShade/materialBindingAPI.h>

PXR_NAMESPACE_USING_DIRECTIVE

namespace usd_scene_import {

std::string SanitizeName(std::string_view raw) {
  std::string name = TfMakeValidIdentifier(std::string(raw));
  // TfMakeValidIdentifier gives "_" for empty text and maps a leading digit
  // to '_'; keep the digit visible instead.
  if (!raw.empty() && std::isdigit(static_cast<unsigned char>(raw.front())))
    name = TfMakeValidIdentifier("_" + std::string(raw));
  if (name.empty() || name == "_") name = raw.empty() ? "unnamed" : name;
  return name;
}

std::string NamePool::Unique(const SdfPath& parent, std::string_view raw) {
  std::set<std::string>& used = used_[parent];
  const std::string base = SanitizeName(raw);
  std::string name = base;
  if (used.count(name) > 0) {
    // Names are never given back, so the suffixes tried before stay taken.
    int& next = next_[parent][base];
    do name = base + "_" + std::to_string(++next);
    while (used.count(name) > 0);
  }
  used.insert(name);
  return name;
}

SdfPath NamePool::ChildPath(const SdfPath& parent, std::string_view raw) {
  return parent.AppendChild(TfToken(Unique(parent, raw)));
}

void SetStageMetadata(const UsdStagePtr& stage, char up_axis, double meters_per_unit) {
  UsdGeomSetStageUpAxis(stage, up_axis == 'Z' ? UsdGeomTokens->z : UsdGeomTokens->y);
  UsdGeomSetStageMetersPerUnit(stage, meters_per_unit);
}

namespace {

void SetLocalMatrix(const UsdGeomXformable& xformable, const GfMatrix4d* local) {
  if (local && *local != GfMatrix4d(1.0)) xformable.AddTransformOp().Set(*local);
}

}  // namespace

void CreatePrims(const UsdStagePtr& stage, const std::vector<PrimDesc>& prims) {
  const SdfLayerHandle layer = stage->GetEditTarget().GetLayer();
  SdfChangeBlock block;
  for (const PrimDesc& desc : prims) {
    const SdfPrimSpecHandle parent = layer->GetPrimAtPath(desc.path.GetParentPath());
    if (!parent) continue;
    const SdfPrimSpecHandle spec =
        SdfPrimSpec::New(parent, desc.path.GetName(),
                         desc.is_class ? SdfSpecifierClass : SdfSpecifierDef, desc.type.GetString());
    if (!spec) continue;
    if (desc.binds_material) {
      SdfTokenListOp schemas;
      schemas.SetPrependedItems({TfToken("MaterialBindingAPI")});
      spec->SetInfo(UsdTokens->apiSchemas, VtValue(schemas));
    }
    if (!desc.instance_of.IsEmpty()) {
      spec->GetReferenceList().GetPrependedItems().push_back(
          SdfReference(std::string(), desc.instance_of));
      spec->SetInstanceable(true);
    }
  }
}

UsdGeomXform DefineXform(const UsdStagePtr& stage, const SdfPath& path, const GfMatrix4d* local) {
  UsdGeomXform xform = UsdGeomXform::Define(stage, path);
  if (xform) SetLocalMatrix(xform, local);
  return xform;
}

MeshInput MeshInputFromMeshData(const MeshData& mesh, const std::string& attribute_prefix,
                                const std::string& face_attribute_prefix) {
  MeshInput in;
  in.points.reserve(mesh.points.size());
  for (const auto& p : mesh.points) in.points.push_back(GfVec3f(p[0], p[1], p[2]));
  in.face_vertex_counts.assign(mesh.face_vertex_counts.begin(), mesh.face_vertex_counts.end());
  in.face_vertex_indices.assign(mesh.face_vertex_indices.begin(), mesh.face_vertex_indices.end());
  for (const auto& n : mesh.normals) in.normals.push_back(GfVec3f(n[0], n[1], n[2]));
  in.normals_interpolation =
      mesh.normals_per_corner ? UsdGeomTokens->faceVarying : UsdGeomTokens->uniform;
  const size_t expected_file_normals =
      mesh.file_normals_per_corner ? mesh.face_vertex_indices.size() : mesh.face_vertex_counts.size();
  if (!mesh.file_normals.empty() && mesh.file_normals.size() == expected_file_normals) {
    for (const auto& n : mesh.file_normals)
      in.file_normals.push_back(GfVec3f(n[0], n[1], n[2]));
    in.file_normals_interpolation =
        mesh.file_normals_per_corner ? UsdGeomTokens->faceVarying : UsdGeomTokens->uniform;
  }
  for (const auto& t : mesh.uvs) in.st.push_back(GfVec2f(t[0], t[1]));
  in.st_interpolation = UsdGeomTokens->faceVarying;
  for (const auto& c : mesh.corner_colors) in.display_color.push_back(GfVec3f(c[0], c[1], c[2]));
  in.display_color_interpolation = UsdGeomTokens->faceVarying;
  if (!attribute_prefix.empty()) {
    for (const MeshAttribute& a : mesh.attributes) {
      PrimvarInput p;
      p.name = attribute_prefix + a.name;
      p.components = a.components;
      p.color = a.components == 3;
      p.values = a.values;
      p.interpolation = UsdGeomTokens->faceVarying;
      in.primvars.push_back(std::move(p));
    }
  }
  if (!face_attribute_prefix.empty()) {
    for (const MeshAttribute& a : mesh.face_attributes) {
      PrimvarInput p;
      p.name = face_attribute_prefix + a.name;
      p.components = a.components;
      p.color = a.components == 3;
      p.values = a.values;
      p.interpolation = UsdGeomTokens->uniform;
      in.primvars.push_back(std::move(p));
    }
  }
  return in;
}

UsdGeomMesh DefineMesh(const UsdStagePtr& stage, const SdfPath& path, const MeshInput& input) {
  UsdGeomMesh mesh = UsdGeomMesh::Define(stage, path);
  if (!mesh) return mesh;
  mesh.CreatePointsAttr().Set(input.points);
  mesh.CreateFaceVertexCountsAttr().Set(input.face_vertex_counts);
  mesh.CreateFaceVertexIndicesAttr().Set(input.face_vertex_indices);
  mesh.CreateSubdivisionSchemeAttr().Set(UsdGeomTokens->none);
  mesh.CreateDoubleSidedAttr().Set(input.double_sided);
  if (input.left_handed) mesh.CreateOrientationAttr().Set(UsdGeomTokens->leftHanded);

  if (!input.points.empty()) {
    GfRange3f range;
    for (const GfVec3f& p : input.points) range.UnionWith(p);
    mesh.CreateExtentAttr().Set(VtVec3fArray{range.GetMin(), range.GetMax()});
  }

  UsdGeomPrimvarsAPI primvars(mesh.GetPrim());
  if (!input.normals.empty()) {
    // Normals are authored as the `normals` attribute with its interpolation,
    // which is what Hydra and the usual importers read.
    mesh.CreateNormalsAttr().Set(input.normals);
    mesh.SetNormalsInterpolation(input.normals_interpolation.IsEmpty()
                                     ? UsdGeomTokens->faceVarying
                                     : input.normals_interpolation);
  }
  if (!input.file_normals.empty()) {
    // Plain data next to the normals in use; nothing renders from it.
    UsdAttribute kept = mesh.GetPrim().CreateAttribute(
        TfToken(input.attribute_namespace + ":fileNormals"), SdfValueTypeNames->Normal3fArray,
        /*custom=*/true);
    kept.Set(input.file_normals);
    kept.SetMetadata(UsdGeomTokens->interpolation, input.file_normals_interpolation.IsEmpty()
                                                       ? UsdGeomTokens->faceVarying
                                                       : input.file_normals_interpolation);
  }
  if (!input.st.empty()) {
    UsdGeomPrimvar st = primvars.CreatePrimvar(
        TfToken("st"), SdfValueTypeNames->TexCoord2fArray,
        input.st_interpolation.IsEmpty() ? UsdGeomTokens->faceVarying : input.st_interpolation);
    st.Set(input.st);
  }
  if (!input.display_color.empty()) {
    UsdGeomPrimvar color = primvars.CreatePrimvar(
        TfToken("displayColor"), SdfValueTypeNames->Color3fArray,
        input.display_color_interpolation.IsEmpty() ? UsdGeomTokens->faceVarying
                                                    : input.display_color_interpolation);
    color.Set(input.display_color);
  }
  for (const PrimvarInput& p : input.primvars) {
    const size_t n = p.components < 1 || p.components > 4 ? 0 : static_cast<size_t>(p.components);
    if (n == 0 || p.values.size() % n != 0 || !SdfPath::IsValidNamespacedIdentifier(p.name))
      continue;
    const TfToken interpolation =
        p.interpolation.IsEmpty() ? UsdGeomTokens->faceVarying : p.interpolation;
    const size_t count = p.values.size() / n;
    const float* v = p.values.data();
    VtValue value;
    SdfValueTypeName type;
    if (n == 1) {
      value = VtValue(VtFloatArray(p.values.begin(), p.values.end()));
      type = SdfValueTypeNames->FloatArray;
    } else if (n == 2) {
      VtVec2fArray a(count);
      for (size_t i = 0; i < count; ++i) a[i] = GfVec2f(v[2 * i], v[2 * i + 1]);
      value = VtValue(a);
      type = SdfValueTypeNames->Float2Array;
    } else if (n == 3) {
      VtVec3fArray a(count);
      for (size_t i = 0; i < count; ++i) a[i] = GfVec3f(v[3 * i], v[3 * i + 1], v[3 * i + 2]);
      value = VtValue(a);
      type = p.color ? SdfValueTypeNames->Color3fArray : SdfValueTypeNames->Float3Array;
    } else {
      VtVec4fArray a(count);
      for (size_t i = 0; i < count; ++i)
        a[i] = GfVec4f(v[4 * i], v[4 * i + 1], v[4 * i + 2], v[4 * i + 3]);
      value = VtValue(a);
      type = SdfValueTypeNames->Float4Array;
    }
    UsdGeomPrimvar primvar = primvars.CreatePrimvar(TfToken(p.name), type, interpolation);
    primvar.Set(value);
  }
  return mesh;
}

UsdGeomBasisCurves DefineCurves(const UsdStagePtr& stage, const SdfPath& path,
                                const CurvesData& curves) {
  UsdGeomBasisCurves prim = UsdGeomBasisCurves::Define(stage, path);
  if (!prim) return prim;
  const bool linear = curves.basis == CurvesData::Basis::kLinear;
  prim.CreateTypeAttr().Set(linear ? UsdGeomTokens->linear : UsdGeomTokens->cubic);
  if (!linear) {
    TfToken basis = UsdGeomTokens->bspline;
    if (curves.basis == CurvesData::Basis::kBezier) basis = UsdGeomTokens->bezier;
    else if (curves.basis == CurvesData::Basis::kCatmullRom) basis = UsdGeomTokens->catmullRom;
    prim.CreateBasisAttr().Set(basis);
  }
  prim.CreateWrapAttr().Set(UsdGeomTokens->nonperiodic);
  VtVec3fArray points;
  points.reserve(curves.points.size());
  for (const auto& p : curves.points) points.push_back(GfVec3f(p[0], p[1], p[2]));
  prim.CreatePointsAttr().Set(points);
  prim.CreateCurveVertexCountsAttr().Set(
      VtIntArray(curves.vertex_counts.begin(), curves.vertex_counts.end()));
  VtFloatArray widths(curves.widths.begin(), curves.widths.end());
  if (!widths.empty()) {
    prim.CreateWidthsAttr().Set(widths);
    prim.SetWidthsInterpolation(UsdGeomTokens->vertex);
  }
  VtVec3fArray extent;
  if (UsdGeomCurves::ComputeExtent(points, widths, &extent))
    prim.CreateExtentAttr().Set(extent);
  return prim;
}

UsdGeomCamera DefineCamera(const UsdStagePtr& stage, const SdfPath& path, const CameraDesc& desc,
                           const GfMatrix4d* local) {
  UsdGeomCamera camera = UsdGeomCamera::Define(stage, path);
  if (!camera) return camera;
  camera.CreateProjectionAttr().Set(desc.orthographic ? UsdGeomTokens->orthographic
                                                      : UsdGeomTokens->perspective);
  camera.CreateFocalLengthAttr().Set(static_cast<float>(desc.focal_length));
  camera.CreateHorizontalApertureAttr().Set(static_cast<float>(desc.horizontal_aperture));
  camera.CreateVerticalApertureAttr().Set(static_cast<float>(desc.vertical_aperture));
  camera.CreateClippingRangeAttr().Set(
      GfVec2f(static_cast<float>(desc.near_clip), static_cast<float>(desc.far_clip)));
  if (desc.focus_distance > 0)
    camera.CreateFocusDistanceAttr().Set(static_cast<float>(desc.focus_distance));
  if (desc.f_stop > 0) camera.CreateFStopAttr().Set(static_cast<float>(desc.f_stop));
  SetLocalMatrix(camera, local);
  return camera;
}

UsdShadeMaterial DefineMaterial(const UsdStagePtr& stage, const SdfPath& path) {
  return UsdShadeMaterial::Define(stage, path);
}

bool BindMaterial(const UsdPrim& prim, const UsdShadeMaterial& material) {
  if (!prim || !material) return false;
  UsdShadeMaterialBindingAPI api = UsdShadeMaterialBindingAPI::Apply(prim);
  return api.Bind(material);
}

}  // namespace usd_scene_import
