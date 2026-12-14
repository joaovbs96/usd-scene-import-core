// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Authoring helpers: prims on a UsdStage from plain arrays and small
// description structs. The plugins author into an in-memory stage and
// transfer its layer into the layer being read.

#ifndef USD_SCENE_IMPORT_USD_AUTHOR_H
#define USD_SCENE_IMPORT_USD_AUTHOR_H

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <pxr/base/gf/matrix4d.h>
#include <pxr/base/vt/array.h>
#include <pxr/pxr.h>
#include <pxr/usd/sdf/path.h>
#include <pxr/usd/usd/prim.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdGeom/basisCurves.h>
#include <pxr/usd/usdGeom/camera.h>
#include <pxr/usd/usdGeom/mesh.h>
#include <pxr/usd/usdGeom/xform.h>
#include <pxr/usd/usdShade/material.h>

#include "usd_scene_import/io/curves.h"
#include "usd_scene_import/io/mesh.h"

namespace usd_scene_import {

// A valid USD prim name from any text: invalid characters become '_', a
// leading digit gets a '_' in front, empty text gives "unnamed".
std::string SanitizeName(std::string_view raw);

// Hands out names that are valid and unique among the children of one parent
// (a second "Cube" becomes "Cube_1"). Names are remembered per parent path.
class NamePool {
 public:
  std::string Unique(const PXR_NS::SdfPath& parent, std::string_view raw);
  // The child path of `parent` for `raw`, made unique.
  PXR_NS::SdfPath ChildPath(const PXR_NS::SdfPath& parent, std::string_view raw);

 private:
  std::map<PXR_NS::SdfPath, std::set<std::string>> used_;
  std::map<PXR_NS::SdfPath, std::map<std::string, int>> next_;  // the last suffix tried per base name
};

// Up axis ('Y' or 'Z') and unit scale of the stage.
void SetStageMetadata(const PXR_NS::UsdStagePtr& stage, char up_axis, double meters_per_unit);

// A prim CreatePrims makes: a defined prim, or a class prim.
struct PrimDesc {
  PXR_NS::SdfPath path;
  PXR_NS::TfToken type;
  bool is_class = false;
  bool binds_material = false;  // applies MaterialBindingAPI, as BindMaterial does
  // Not empty: an instanceable prim with this internal reference.
  PXR_NS::SdfPath instance_of;
};

// Creates the prims (parents existing or earlier in the list) in one change block on the edit target's layer.
// A prim defined through the stage recomposes its parent's children, so authoring many siblings one by one is
// quadratic; the Define functions and BindMaterial then find their prim in place and change no structure.
void CreatePrims(const PXR_NS::UsdStagePtr& stage, const std::vector<PrimDesc>& prims);

// An Xform; the local matrix is authored as a single transform op when it is
// not the identity.
PXR_NS::UsdGeomXform DefineXform(const PXR_NS::UsdStagePtr& stage, const PXR_NS::SdfPath& path,
                                 const PXR_NS::GfMatrix4d* local = nullptr);

// An extra primvar of a mesh: `components` floats (1 to 4) per element of
// its interpolation. Authored as float[], float2[], float3[] (color3f[] when
// `color` is set) or float4[].
struct PrimvarInput {
  std::string name;  // the primvar name, without "primvars:"
  int components = 1;
  bool color = false;  // only for 3 components
  std::vector<float> values;
  PXR_NS::TfToken interpolation;  // default "faceVarying"
};

// Mesh data in the types UsdGeomMesh takes. Interpolations are USD tokens
// ("vertex", "faceVarying", "uniform"); an empty array is not authored.
struct MeshInput {
  PXR_NS::VtVec3fArray points;
  PXR_NS::VtIntArray face_vertex_counts;
  PXR_NS::VtIntArray face_vertex_indices;
  PXR_NS::VtVec3fArray normals;
  PXR_NS::TfToken normals_interpolation;  // default "faceVarying"
  // The normals the source file had when `normals` were recomputed (see
  // SmoothNormals), kept as the custom attribute `<attribute_namespace>:fileNormals`
  // with the interpolation they had. Empty: not authored.
  PXR_NS::VtVec3fArray file_normals;
  PXR_NS::TfToken file_normals_interpolation;  // "uniform" or "faceVarying"
  std::string attribute_namespace = "sceneImport";
  PXR_NS::VtVec2fArray st;                // primvars:st
  PXR_NS::TfToken st_interpolation;       // default "faceVarying"
  PXR_NS::VtVec3fArray display_color;     // primvars:displayColor
  PXR_NS::TfToken display_color_interpolation;
  // Other primvars, authored in this order. One whose value count does not
  // fit its components, or whose name is not a valid primvar name, is skipped.
  std::vector<PrimvarInput> primvars;
  bool double_sided = false;
  bool left_handed = false;  // authored as orientation = leftHanded
};

// The arrays of a MeshData (per-corner values become faceVarying, per-face
// normals uniform). The file's own normals (`file_normals`) are carried along
// only when they fit their layout (one per face or one per face corner);
// otherwise they are left out. Each of the mesh's `attributes` becomes a
// faceVarying primvar named `attribute_prefix` + its name (3-component ones as
// color3f[]); with an empty prefix the attributes are not authored. Each of its
// `face_attributes` likewise becomes a "uniform" primvar named
// `face_attribute_prefix` + its name.
MeshInput MeshInputFromMeshData(const MeshData& mesh, const std::string& attribute_prefix = "",
                                const std::string& face_attribute_prefix = "");

// Defines a Mesh (subdivisionScheme none) with points, topology, extent and
// the normals, st, displayColor and primvars `input` has.
PXR_NS::UsdGeomMesh DefineMesh(const PXR_NS::UsdStagePtr& stage, const PXR_NS::SdfPath& path,
                               const MeshInput& input);

// Defines a BasisCurves prim: `type` linear or cubic, the basis of `curves`,
// `wrap` nonperiodic, points, curveVertexCounts, widths ("vertex") and an
// extent that includes the widths. The caller validates the data first
// (ValidateCurves).
PXR_NS::UsdGeomBasisCurves DefineCurves(const PXR_NS::UsdStagePtr& stage,
                                        const PXR_NS::SdfPath& path, const CurvesData& curves);

// A perspective or orthographic camera as USD authors it: apertures and focal
// length in millimetres (USD's tenth-of-a-scene-unit convention), distances
// in scene units. `f_stop` 0 means no depth of field.
struct CameraDesc {
  bool orthographic = false;
  double focal_length = 50;
  double horizontal_aperture = 36;
  double vertical_aperture = 20.25;
  double focus_distance = 0;
  double f_stop = 0;
  double near_clip = 0.01;
  double far_clip = 10000;
};

PXR_NS::UsdGeomCamera DefineCamera(const PXR_NS::UsdStagePtr& stage,
                                   const PXR_NS::SdfPath& path, const CameraDesc& desc,
                                   const PXR_NS::GfMatrix4d* local = nullptr);

// A Material prim (its networks are built by MaterialXNetwork).
PXR_NS::UsdShadeMaterial DefineMaterial(const PXR_NS::UsdStagePtr& stage,
                                        const PXR_NS::SdfPath& path);

// Binds `material` to `prim` (applies MaterialBindingAPI). False when either
// is invalid.
bool BindMaterial(const PXR_NS::UsdPrim& prim, const PXR_NS::UsdShadeMaterial& material);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_USD_AUTHOR_H
