// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Usage: author_tests <output folder> <golden .usda>
// Writes <output folder>/authoring.usda (checked by usdchecker in a separate
// test) and compares its text with the golden file; set
// USD_SCENE_IMPORT_UPDATE_GOLDEN=1 to rewrite the golden file.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include <pxr/base/gf/camera.h>
#include <pxr/base/gf/matrix4d.h>
#include <pxr/base/vt/dictionary.h>
#include <pxr/base/vt/array.h>
#include <pxr/usd/sdf/layer.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdGeom/basisCurves.h>
#include <pxr/usd/usdGeom/camera.h>
#include <pxr/usd/usdGeom/mesh.h>
#include <pxr/usd/usdGeom/metrics.h>
#include <pxr/usd/usdGeom/tokens.h>
#include <pxr/usd/usdGeom/primvarsAPI.h>
#include <pxr/usd/usdGeom/xformable.h>
#include <pxr/usd/usdShade/connectableAPI.h>
#include <pxr/usd/usdShade/materialBindingAPI.h>
#include <pxr/usd/usdShade/output.h>
#include <pxr/usd/usdShade/shader.h>

#include "test_support.h"
#include "usd_scene_import/io/math.h"
#include "usd_scene_import/io/mesh.h"
#include "usd_scene_import/usd/author.h"
#include "usd_scene_import/usd/convert.h"
#include "usd_scene_import/usd/format_support.h"
#include "usd_scene_import/usd/mtlx.h"

PXR_NAMESPACE_USING_DIRECTIVE
using namespace usd_scene_import;

namespace {

std::string g_output_dir;
std::string g_golden;

MeshData Quad() {
  MeshData mesh;
  mesh.points = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
  mesh.face_vertex_counts = {4};
  mesh.face_vertex_indices = {0, 1, 2, 3};
  mesh.normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
  mesh.normals_per_corner = true;
  mesh.uvs = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  mesh.corner_colors = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
  return mesh;
}

std::string ReadFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

}  // namespace

TEST(NamesAreValidAndUnique) {
  CHECK_EQ(SanitizeName("Cornell Box"), std::string("Cornell_Box"));
  CHECK_EQ(SanitizeName("1st-shape"), std::string("_1st_shape"));
  CHECK_EQ(SanitizeName(""), std::string("unnamed"));
  CHECK(SdfPath::IsValidIdentifier(SanitizeName("a/b:c")));
  NamePool pool;
  const SdfPath parent("/Scene");
  CHECK_EQ(pool.Unique(parent, "Cube"), std::string("Cube"));
  CHECK_EQ(pool.Unique(parent, "Cube"), std::string("Cube_1"));
  CHECK_EQ(pool.Unique(parent, "Cube"), std::string("Cube_2"));
  CHECK_EQ(pool.Unique(SdfPath("/Other"), "Cube"), std::string("Cube"));
  CHECK_EQ(pool.ChildPath(parent, "x y").GetString(), std::string("/Scene/x_y"));
}

TEST(ManyRepeatsOfANameStayUniqueAndCheap) {
  // Suffixes are tried from the last one on; a name taken in between is skipped. With the suffixes
  // tried from 1 for every repeat, this would take minutes.
  NamePool pool;
  const SdfPath parent("/Scene");
  CHECK_EQ(pool.Unique(parent, "tree_2"), std::string("tree_2"));
  CHECK_EQ(pool.Unique(parent, "tree"), std::string("tree"));
  CHECK_EQ(pool.Unique(parent, "tree"), std::string("tree_1"));
  CHECK_EQ(pool.Unique(parent, "tree"), std::string("tree_3"));
  std::string last;
  for (int i = 0; i < 200000; ++i) last = pool.Unique(parent, "tree");
  CHECK_EQ(last, std::string("tree_200003"));
}

TEST(CreatedPrimsAreWhatTheDefineFunctionsMake) {
  // The prims CreatePrims makes in one block equal those defined one by one through the stage.
  const auto author = [](bool create) {
    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    DefineXform(stage, SdfPath("/Scene"));
    UsdGeomXform proto = UsdGeomXform::Define(stage, SdfPath("/Scene/Proto"));
    proto.GetPrim().SetSpecifier(SdfSpecifierClass);
    if (create) {
      PrimDesc material, mesh, instance;
      material.path = SdfPath("/Scene/Mat");
      material.type = TfToken("Material");
      mesh.path = SdfPath("/Scene/Shape");
      mesh.type = TfToken("Mesh");
      mesh.binds_material = true;
      instance.path = SdfPath("/Scene/Copy");
      instance.type = TfToken("Xform");
      instance.instance_of = SdfPath("/Scene/Proto");
      CreatePrims(stage, {material, mesh, instance});
    }
    UsdShadeMaterial material = DefineMaterial(stage, SdfPath("/Scene/Mat"));
    UsdGeomMesh mesh = DefineMesh(stage, SdfPath("/Scene/Shape"), MeshInput());
    BindMaterial(mesh.GetPrim(), material);
    UsdGeomXform copy = DefineXform(stage, SdfPath("/Scene/Copy"));
    if (!create) {
      copy.GetPrim().GetReferences().AddInternalReference(SdfPath("/Scene/Proto"));
      copy.GetPrim().SetInstanceable(true);
    }
    std::string text;
    stage->GetRootLayer()->ExportToString(&text);
    return text;
  };
  CHECK_EQ(author(true), author(false));
}

TEST(ANameKeepsItsLeadingDigitBehindAnUnderscore) {
  // The rule every plugin shares: a leading digit is kept and an underscore
  // goes in front of it, because OpenUSD identifiers cannot start with a
  // digit and replacing the digit instead ("3d" becoming "_d") loses text
  // and makes "3d" and "4d" the same name.
  CHECK_EQ(SanitizeName("3d"), std::string("_3d"));
  CHECK_EQ(SanitizeName("4d"), std::string("_4d"));
  CHECK_EQ(SanitizeName("123"), std::string("_123"));
  CHECK_EQ(SanitizeName("3 d"), std::string("_3_d"));
  // Other leading characters that are not valid are replaced by '_', as
  // OpenUSD does; a name that already starts with '_' or a letter is as is.
  CHECK_EQ(SanitizeName("_3d"), std::string("_3d"));
  CHECK_EQ(SanitizeName("d3"), std::string("d3"));
  CHECK_EQ(SanitizeName("-x"), std::string("_x"));
  // Empty text is "unnamed" for every caller.
  CHECK_EQ(SanitizeName(""), std::string("unnamed"));
  // Names that sanitise to the same text stay distinct under a pool.
  NamePool pool;
  const SdfPath parent("/Scene");
  CHECK_EQ(pool.Unique(parent, "3d"), std::string("_3d"));
  CHECK_EQ(pool.Unique(parent, "_3d"), std::string("_3d_1"));
  CHECK_EQ(pool.Unique(parent, ""), std::string("unnamed"));
  CHECK_EQ(pool.Unique(parent, ""), std::string("unnamed_1"));
}

TEST(MatricesConvertBetweenMathAndGf) {
  const Mat4 m = Mat4Multiply(TranslateMatrix(1, 2, 3), RotateMatrix(90, 0, 0, 1));
  const GfMatrix4d g = ToGf(m);
  CHECK_NEAR(g.ExtractTranslation()[1], 2, 1e-12);
  // The same point moves the same way in both conventions.
  const Vec3 p = TransformPoint(m, {1, 0, 0});
  const GfVec3d q = g.Transform(GfVec3d(1, 0, 0));
  CHECK_NEAR(p[0], q[0], 1e-12);
  CHECK_NEAR(p[1], q[1], 1e-12);
  const Mat4 back = FromGf(g);
  for (int i = 0; i < 16; ++i) CHECK_NEAR(back[i], m[i], 1e-12);

  GfMatrix4d look;
  const GfVec3d up(0, 1, 0);
  CHECK(MitsubaLookAtGf(GfVec3d(0, 0, 5), GfVec3d(0, 0, 0), &up, &look));
  CHECK_NEAR(look.Transform(GfVec3d(0, 0, 1))[2], 4, 1e-12);
  CHECK(!MitsubaLookAtGf(GfVec3d(1, 1, 1), GfVec3d(1, 1, 1), &up, &look));
}

TEST(MeshFromArraysAuthorsTopologyNormalsAndSt) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  UsdGeomMesh mesh = DefineMesh(stage, SdfPath("/Scene/Quad"), MeshInputFromMeshData(Quad()));
  CHECK(mesh);
  VtVec3fArray points;
  VtIntArray counts, indices;
  mesh.GetPointsAttr().Get(&points);
  mesh.GetFaceVertexCountsAttr().Get(&counts);
  mesh.GetFaceVertexIndicesAttr().Get(&indices);
  CHECK_EQ(points.size(), size_t(4));
  CHECK_EQ(counts[0], 4);
  CHECK_EQ(indices.size(), size_t(4));
  CHECK(mesh.GetNormalsInterpolation() == UsdGeomTokens->faceVarying);
  VtVec3fArray normals;
  mesh.GetNormalsAttr().Get(&normals);
  CHECK_EQ(normals.size(), size_t(4));
  UsdGeomPrimvar st = UsdGeomPrimvarsAPI(mesh).GetPrimvar(TfToken("st"));
  CHECK(st);
  CHECK(st.GetInterpolation() == UsdGeomTokens->faceVarying);
  VtVec2fArray values;
  st.Get(&values);
  CHECK_EQ(values.size(), size_t(4));
  VtVec3fArray extent;
  mesh.GetExtentAttr().Get(&extent);
  CHECK_NEAR(extent[1][0], 1, 1e-6);
  CHECK(UsdGeomPrimvarsAPI(mesh).GetPrimvar(TfToken("displayColor")));

  // No normals, no st: neither is authored.
  MeshInput bare = MeshInputFromMeshData(Quad());
  bare.normals.clear();
  bare.st.clear();
  UsdGeomMesh plain = DefineMesh(stage, SdfPath("/Scene/Plain"), bare);
  CHECK(!plain.GetNormalsAttr().HasAuthoredValue());
  CHECK(!UsdGeomPrimvarsAPI(plain).GetPrimvar(TfToken("st")));
}

TEST(MeshAttributesBecomePrimvarsWithAPrefix) {
  MeshData mesh = Quad();
  MeshAttribute heat;
  heat.name = "heat";
  heat.values = {1, 2, 3, 4};
  MeshAttribute tint;
  tint.name = "tint";
  tint.components = 3;
  tint.values = {1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1};
  MeshAttribute broken;
  broken.name = "broken";
  broken.components = 2;
  broken.values = {1, 2, 3};  // not a whole number of values
  mesh.attributes = {heat, tint, broken};
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  // Without a prefix the attributes are not authored.
  UsdGeomMesh plain = DefineMesh(stage, SdfPath("/Plain"), MeshInputFromMeshData(mesh));
  CHECK(!UsdGeomPrimvarsAPI(plain).GetPrimvar(TfToken("heat")));
  UsdGeomMesh m = DefineMesh(stage, SdfPath("/M"), MeshInputFromMeshData(mesh, "vertex_"));
  UsdGeomPrimvarsAPI api(m);
  UsdGeomPrimvar h = api.GetPrimvar(TfToken("vertex_heat"));
  CHECK(h);
  CHECK(h.GetTypeName() == SdfValueTypeNames->FloatArray);
  CHECK(h.GetInterpolation() == UsdGeomTokens->faceVarying);
  VtFloatArray hv;
  h.Get(&hv);
  CHECK_EQ(hv.size(), size_t(4));
  UsdGeomPrimvar t = api.GetPrimvar(TfToken("vertex_tint"));
  CHECK(t);
  CHECK(t.GetTypeName() == SdfValueTypeNames->Color3fArray);
  VtVec3fArray tv;
  t.Get(&tv);
  CHECK_EQ(tv.size(), size_t(4));
  CHECK(!api.GetPrimvar(TfToken("vertex_broken")));
}

TEST(CurvesAuthorTheirBasisWidthsAndAnExtentWithTheWidths) {
  CurvesData c;
  c.basis = CurvesData::Basis::kBspline;
  c.points = {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {3, 0, 0}, {0, 1, 0}, {0, 2, 0}};
  c.vertex_counts = {4, 2};
  c.widths = {0.5f, 0.5f, 0.5f, 0.5f, 1.0f, 1.0f};
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  CurvesData linear = c;
  linear.basis = CurvesData::Basis::kLinear;
  UsdGeomBasisCurves curves = DefineCurves(stage, SdfPath("/Linear"), linear);
  CHECK(curves);
  TfToken type, wrap;
  curves.GetTypeAttr().Get(&type);
  curves.GetWrapAttr().Get(&wrap);
  CHECK(type == UsdGeomTokens->linear);
  CHECK(wrap == UsdGeomTokens->nonperiodic);
  CHECK(!curves.GetBasisAttr().HasAuthoredValue());
  CHECK(curves.GetWidthsInterpolation() == UsdGeomTokens->vertex);
  VtVec3fArray extent;
  curves.GetExtentAttr().Get(&extent);
  // The extent grows by half the largest width.
  CHECK_NEAR(extent[0][0], -0.5, 1e-6);
  CHECK_NEAR(extent[1][1], 2.5, 1e-6);

  c.vertex_counts = {6};
  UsdGeomBasisCurves cubic = DefineCurves(stage, SdfPath("/Cubic"), c);
  TfToken basis;
  cubic.GetTypeAttr().Get(&type);
  cubic.GetBasisAttr().Get(&basis);
  CHECK(type == UsdGeomTokens->cubic);
  CHECK(basis == UsdGeomTokens->bspline);
  VtIntArray counts;
  cubic.GetCurveVertexCountsAttr().Get(&counts);
  CHECK_EQ(counts.size(), size_t(1));
}

TEST(FaceAttributesBecomeUniformPrimvars) {
  MeshData mesh = Quad();
  MeshAttribute color;
  color.name = "color";
  color.components = 3;
  color.values = {0.25f, 0.5f, 0.75f};
  mesh.face_attributes.push_back(color);
  // Without a prefix the face attributes are not authored.
  CHECK(MeshInputFromMeshData(mesh).primvars.empty());
  MeshInput input = MeshInputFromMeshData(mesh, "vertex_", "face_");
  CHECK_EQ(input.primvars.size(), size_t(1));
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  UsdGeomMesh authored = DefineMesh(stage, SdfPath("/Scene/Faces"), input);
  UsdGeomPrimvar primvar = UsdGeomPrimvarsAPI(authored.GetPrim()).GetPrimvar(TfToken("face_color"));
  CHECK(primvar);
  CHECK(primvar.GetInterpolation() == UsdGeomTokens->uniform);
  CHECK(primvar.GetTypeName() == SdfValueTypeNames->Color3fArray);
  VtVec3fArray values;
  CHECK(primvar.Get(&values));
  CHECK_EQ(values.size(), size_t(1));
  CHECK_NEAR(values[0][2], 0.75, 1e-6);
}

TEST(TheFilesNormalsAreKeptWhenTheyFit) {
  // Recomputed normals replace the file's, which are kept as data.
  MeshData mesh = Quad();
  mesh.normals_per_corner = true;
  mesh.normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
  mesh.file_normals = {{0, 0.6f, 0.8f}, {0, 0.6f, 0.8f}, {0, 0.6f, 0.8f}, {0, 0.6f, 0.8f}};
  mesh.file_normals_per_corner = true;
  MeshInput input = MeshInputFromMeshData(mesh);
  CHECK_EQ(input.file_normals.size(), size_t(4));
  CHECK(input.file_normals_interpolation == UsdGeomTokens->faceVarying);

  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  input.attribute_namespace = "example";
  UsdGeomMesh authored = DefineMesh(stage, SdfPath("/Scene/Kept"), input);
  UsdAttribute kept = authored.GetPrim().GetAttribute(TfToken("example:fileNormals"));
  CHECK(kept);
  CHECK(kept.GetTypeName() == SdfValueTypeNames->Normal3fArray);
  VtVec3fArray values;
  CHECK(kept.Get(&values));
  CHECK_EQ(values.size(), size_t(4));
  CHECK_NEAR(values[0][2], 0.8, 1e-6);
  TfToken interpolation;
  CHECK(kept.GetMetadata(UsdGeomTokens->interpolation, &interpolation));
  CHECK(interpolation == UsdGeomTokens->faceVarying);
  // The normals in use are the recomputed ones.
  VtVec3fArray used;
  authored.GetNormalsAttr().Get(&used);
  CHECK_NEAR(used[0][2], 1, 1e-6);

  // One normal per face is kept as "uniform".
  MeshData per_face = Quad();
  per_face.file_normals = {{0, 0, 1}};
  per_face.file_normals_per_corner = false;
  CHECK(MeshInputFromMeshData(per_face).file_normals_interpolation == UsdGeomTokens->uniform);

  // A count that does not fit the layout is left out, not authored wrong.
  MeshData wrong = Quad();
  wrong.file_normals = {{0, 0, 1}, {0, 0, 1}};
  wrong.file_normals_per_corner = true;
  CHECK(MeshInputFromMeshData(wrong).file_normals.empty());
  wrong.file_normals_per_corner = false;
  CHECK(MeshInputFromMeshData(wrong).file_normals.empty());

  // A mesh without file normals gets no such attribute.
  UsdGeomMesh plain = DefineMesh(stage, SdfPath("/Scene/Plain"), MeshInputFromMeshData(Quad()));
  CHECK(!plain.GetPrim().GetAttribute(TfToken("sceneImport:fileNormals")));
}

TEST(XformAuthorsALocalMatrixOnly) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  const GfMatrix4d m = ToGf(TranslateMatrix(1, 2, 3));
  UsdGeomXform placed = DefineXform(stage, SdfPath("/Placed"), &m);
  UsdGeomXform identity = DefineXform(stage, SdfPath("/Identity"));
  bool reset = false;
  CHECK_EQ(placed.GetOrderedXformOps(&reset).size(), size_t(1));
  CHECK_EQ(identity.GetOrderedXformOps(&reset).size(), size_t(0));
  GfMatrix4d local;
  placed.GetLocalTransformation(&local, &reset);
  CHECK_NEAR(local.ExtractTranslation()[2], 3, 1e-12);
}

TEST(CameraFromADescription) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  const CameraLens lens = LensForFov(45, 16.0 / 9, FovAxis::kX);
  CameraDesc desc;
  desc.focal_length = lens.focal_length;
  desc.horizontal_aperture = lens.horizontal_aperture;
  desc.vertical_aperture = lens.vertical_aperture;
  desc.focus_distance = 4;
  desc.f_stop = 2.8;
  const GfMatrix4d m = ToGf(TranslateMatrix(0, 1, 5));
  UsdGeomCamera cam = DefineCamera(stage, SdfPath("/Cam"), desc, &m);
  float focal = 0, hap = 0, focus = 0, fstop = 0;
  cam.GetFocalLengthAttr().Get(&focal);
  cam.GetHorizontalApertureAttr().Get(&hap);
  cam.GetFocusDistanceAttr().Get(&focus);
  cam.GetFStopAttr().Get(&fstop);
  CHECK_NEAR(focal, lens.focal_length, 1e-4);
  CHECK_NEAR(hap, 36, 1e-6);
  CHECK_NEAR(focus, 4, 1e-6);
  CHECK_NEAR(fstop, 2.8, 1e-6);
  // The field of view the camera ends up with is the one asked for.
  CHECK_NEAR(cam.GetCamera(UsdTimeCode::Default()).GetFieldOfView(GfCamera::FOVHorizontal), 45,
             1e-3);

  // Without a focus distance or aperture, depth of field stays off.
  CameraDesc simple;
  UsdGeomCamera pinhole = DefineCamera(stage, SdfPath("/Pinhole"), simple);
  CHECK(!pinhole.GetFocusDistanceAttr().HasAuthoredValue());
  CHECK(!pinhole.GetFStopAttr().HasAuthoredValue());
}

namespace {

// open_pbr_surface with a textured base colour; the network the later stages
// author for every material.
void BuildMaterial(const UsdStageRefPtr& stage) {
  MaterialXNetwork net(stage, SdfPath("/Scene/Materials/Painted"));
  UsdShadeShader surface = net.AddOpenPbrSurface();
  net.SetInput(surface, "base_metalness", SdfValueTypeNames->Float, VtValue(0.25f));
  net.SetInput(surface, "specular_roughness", SdfValueTypeNames->Float, VtValue(0.4f));
  UsdShadeShader image = net.AddImage("BaseColorImage", "color3", "textures/albedo.png",
                                      kColorSpaceSrgb);
  net.Connect(surface, "base_color", SdfValueTypeNames->Color3f, image);
  net.SetSurface(surface);
}

}  // namespace

TEST(MaterialXNetworkIsAnOpenPbrSurfaceWithAnImage) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  BuildMaterial(stage);
  UsdShadeMaterial material(stage->GetPrimAtPath(SdfPath("/Scene/Materials/Painted")));
  CHECK(material);

  UsdShadeOutput out = material.GetSurfaceOutput(TfToken("mtlx"));
  CHECK(out);
  UsdShadeOutput source;
  UsdShadeAttributeType type;
  UsdShadeConnectableAPI source_api;
  TfToken source_name;
  CHECK(UsdShadeConnectableAPI::GetConnectedSource(out, &source_api, &source_name, &type));
  UsdShadeShader surface(source_api.GetPrim());
  CHECK(surface);
  TfToken id;
  surface.GetShaderId(&id);
  CHECK(id == TfToken("ND_open_pbr_surface_surfaceshader"));
  float roughness = 0;
  surface.GetInput(TfToken("specular_roughness")).Get(&roughness);
  CHECK_NEAR(roughness, 0.4, 1e-6);

  UsdShadeInput base = surface.GetInput(TfToken("base_color"));
  CHECK(base);
  CHECK(base.HasConnectedSource());
  UsdShadeConnectableAPI image_api;
  CHECK(UsdShadeConnectableAPI::GetConnectedSource(base, &image_api, &source_name, &type));
  UsdShadeShader image(image_api.GetPrim());
  image.GetShaderId(&id);
  CHECK(id == TfToken("ND_image_color3"));
  SdfAssetPath file;
  UsdShadeInput file_input = image.GetInput(TfToken("file"));
  file_input.Get(&file);
  CHECK_EQ(file.GetAssetPath(), std::string("textures/albedo.png"));
  CHECK(file_input.GetAttr().GetColorSpace() == TfToken("srgb_texture"));

  UsdShadeInput texcoord = image.GetInput(TfToken("texcoord"));
  CHECK(texcoord.HasConnectedSource());
  UsdShadeConnectableAPI coords_api;
  CHECK(UsdShadeConnectableAPI::GetConnectedSource(texcoord, &coords_api, &source_name, &type));
  UsdShadeShader coords(coords_api.GetPrim());
  coords.GetShaderId(&id);
  CHECK(id == TfToken("ND_geompropvalue_vector2"));
  std::string geomprop;
  coords.GetInput(TfToken("geomprop")).Get(&geomprop);
  CHECK_EQ(geomprop, std::string("st"));

  // An unknown image type is refused instead of authoring a broken node.
  MaterialXNetwork net(stage, SdfPath("/Scene/Materials/Other"));
  CHECK(!net.AddImage("Bad", "matrix33", "a.png", "").GetPrim());
}

TEST(ColourConstantsCarryTheirColourSpace) {
  UsdStageRefPtr stage = UsdStage::CreateInMemory();
  MaterialXNetwork net(stage, SdfPath("/Scene/Materials/Tagged"));
  UsdShadeShader surface = net.AddOpenPbrSurface();

  // The default tag is linear Rec.709, on the attribute itself.
  CHECK(net.SetColorInput(surface, "base_color", GfVec3f(0.2f, 0.4f, 0.6f)));
  UsdShadeInput base = surface.GetInput(TfToken("base_color"));
  CHECK(base);
  CHECK(base.GetAttr().GetColorSpace() == TfToken("lin_rec709"));
  CHECK(base.GetAttr().GetTypeName() == SdfValueTypeNames->Color3f);
  GfVec3f value;
  CHECK(base.Get(&value));
  CHECK_NEAR(value[1], 0.4, 1e-6);

  // Another space is written as given; an empty one writes no tag.
  CHECK(net.SetColorInput(surface, "emission_color", GfVec3f(1.0f), kColorSpaceSrgb));
  CHECK(surface.GetInput(TfToken("emission_color")).GetAttr().GetColorSpace() ==
        TfToken("srgb_texture"));
  CHECK(net.SetColorInput(surface, "specular_color", GfVec3f(1.0f), ""));
  CHECK(surface.GetInput(TfToken("specular_color")).GetAttr().GetColorSpace().IsEmpty());

  // The tag survives a write and a read of the layer text.
  std::string text;
  CHECK(stage->GetRootLayer()->ExportToString(&text));
  CHECK(text.find("colorSpace = \"lin_rec709\"") != std::string::npos);

  // Constants that are not colours stay untagged.
  CHECK(net.SetInput(surface, "specular_roughness", SdfValueTypeNames->Float, VtValue(0.3f)));
  CHECK(surface.GetInput(TfToken("specular_roughness")).GetAttr().GetColorSpace().IsEmpty());

  // The image builder tags the file input of every image node it makes.
  UsdShadeShader linear_image =
      net.AddImage("Roughness", "float", "textures/r.exr", kColorSpaceLinear);
  CHECK(linear_image.GetInput(TfToken("file")).GetAttr().GetColorSpace() ==
        TfToken("lin_rec709"));
  UsdShadeShader color_image = net.AddImage("Albedo", "color3", "textures/a.png", kColorSpaceSrgb);
  CHECK(color_image.GetInput(TfToken("file")).GetAttr().GetColorSpace() ==
        TfToken("srgb_texture"));
  UsdShadeShader untagged = net.AddImage("Plain", "color3", "textures/p.png", "");
  CHECK(untagged.GetInput(TfToken("file")).GetAttr().GetColorSpace().IsEmpty());
}

TEST(ASceneIsWrittenReloadedAndMatchesTheGoldenFile) {
  UsdStageRefPtr stage = CreateSceneStage();
  AuthorSceneRoot(stage, "example", "1.2.3");
  NamePool names;
  const SdfPath scene("/Scene");
  UsdGeomMesh mesh = DefineMesh(stage, names.ChildPath(scene, "Quad"),
                                MeshInputFromMeshData(Quad()));
  BuildMaterial(stage);
  UsdShadeMaterial material(stage->GetPrimAtPath(SdfPath("/Scene/Materials/Painted")));
  CHECK(BindMaterial(mesh.GetPrim(), material));
  CameraDesc desc;
  const GfMatrix4d cam_matrix = ToGf(TranslateMatrix(0, 0.5, 4));
  DefineCamera(stage, names.ChildPath(scene, "Camera"), desc, &cam_matrix);

  // The texture the network names exists next to the layer, so the checker
  // can resolve it (its content is not read).
  std::filesystem::create_directories(g_output_dir + "/textures");
  std::ofstream(g_output_dir + "/textures/albedo.png", std::ios::binary) << "png";

  const std::string path = g_output_dir + "/authoring.usda";
  CHECK(stage->GetRootLayer()->Export(path));

  // A fresh stage sees the same binding and the same network.
  UsdStageRefPtr fresh = UsdStage::Open(path);
  CHECK(fresh);
  CHECK(fresh->GetDefaultPrim().GetPath() == SdfPath("/Scene"));
  UsdShadeMaterial bound =
      UsdShadeMaterialBindingAPI(fresh->GetPrimAtPath(SdfPath("/Scene/Quad"))).ComputeBoundMaterial();
  CHECK(bound);
  CHECK(bound.GetPath() == SdfPath("/Scene/Materials/Painted"));

  std::string text;
  CHECK(stage->GetRootLayer()->ExportToString(&text));
  if (std::getenv("USD_SCENE_IMPORT_UPDATE_GOLDEN")) {
    std::ofstream(g_golden, std::ios::binary) << text;
  }
  const std::string golden = ReadFile(g_golden);
  CHECK(!golden.empty());
  CHECK(golden == text);
}

TEST(InvalidValuesArgumentIsParsedAndValidated) {
  SdfFileFormat::FileFormatArguments args;
  ErrorPolicy policy = ErrorPolicy::kRefuse;
  std::string error;
  CHECK(ErrorPolicyFromArguments(args, &policy, &error));  // absent: drop
  CHECK(policy == ErrorPolicy::kDrop);
  args["invalidValues"] = "refuse";
  CHECK(ErrorPolicyFromArguments(args, &policy, &error));
  CHECK(policy == ErrorPolicy::kRefuse);
  args["invalidValues"] = "Drop";
  CHECK(ErrorPolicyFromArguments(args, &policy, &error));
  CHECK(policy == ErrorPolicy::kDrop);
  // An unknown value is an error that names the argument but not the value.
  args["invalidValues"] = "SECRET-marker";
  CHECK(!ErrorPolicyFromArguments(args, &policy, &error));
  CHECK(error.find("invalidValues") != std::string::npos);
  CHECK(error.find("SECRET-marker") == std::string::npos);
  CHECK(policy == ErrorPolicy::kDrop);
}

TEST(SourceFormatNoteAndSceneRoot) {
  UsdStageRefPtr stage = CreateSceneStage();
  AuthorSceneRoot(stage, "mitsuba", "3.0.0");
  CHECK(stage->GetDefaultPrim().GetPath() == SdfPath("/Scene"));
  CHECK(UsdGeomGetStageUpAxis(stage) == UsdGeomTokens->y);
  CHECK_NEAR(UsdGeomGetStageMetersPerUnit(stage), 1.0, 1e-12);
  const VtDictionary custom = stage->GetRootLayer()->GetCustomLayerData();
  const VtValue* note = custom.GetValueAtPath("mitsuba:version");
  CHECK(note != nullptr);
  CHECK(note && note->IsHolding<std::string>() && note->Get<std::string>() == "3.0.0");

  // The authored stage moves into another layer.
  SdfLayerRefPtr target = SdfLayer::CreateAnonymous(".usda");
  CHECK(TransferStage(stage, target.operator->()));
  CHECK(target->GetPrimAtPath(SdfPath("/Scene")));
  Problems problems;
  AddWarning(&problems, 3, "ignored element");
  PostProblems(problems, "test");  // posts a warning; must not throw
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: author_tests <output folder> <golden usda>\n");
    return 2;
  }
  g_output_dir = argv[1];
  g_golden = argv[2];
  return RUN_ALL_TESTS();
}
