// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// A minimal SdfFileFormat plugin built on usd-scene-import-core: it imports
// one mesh file (PLY, OBJ or STL, told apart by content) with the extension
// `.exmesh` as a Mesh under /Scene, bound to an OpenPBR material. It shows the
// pieces every importer uses: reading through the resolver, the
// `invalidValues` policy, authoring into an in-memory stage, problems and the
// usda text output. Writing is not supported (the plugin imports only).

#include <ostream>
#include <string>

#include <pxr/base/tf/diagnostic.h>
#include <pxr/base/tf/pathUtils.h>
#include <pxr/base/tf/registryManager.h>
#include <pxr/base/tf/staticTokens.h>
#include <pxr/base/tf/stringUtils.h>
#include <pxr/base/tf/type.h>
#include <pxr/pxr.h>
#include <pxr/usd/sdf/fileFormat.h>
#include <pxr/usd/sdf/layer.h>
#include <pxr/usd/sdf/path.h>
#include <pxr/usd/usd/stage.h>

#include "usd_scene_import/io/mesh.h"
#include "usd_scene_import/io/mesh_file.h"
#include "usd_scene_import/io/problems.h"
#include "usd_scene_import/io/surface_spec.h"
#include "usd_scene_import/usd/author.h"
#include "usd_scene_import/usd/format_support.h"
#include "usd_scene_import/usd/surface_material.h"

PXR_NAMESPACE_OPEN_SCOPE

#define USD_EXAMPLE_MESH_TOKENS \
  ((Id, "exmesh"))              \
  ((Version, "0.1"))            \
  ((Target, "usd"))             \
  ((Extension, "exmesh"))

TF_DECLARE_PUBLIC_TOKENS(UsdExampleMeshFileFormatTokens, USD_EXAMPLE_MESH_TOKENS);
TF_DEFINE_PUBLIC_TOKENS(UsdExampleMeshFileFormatTokens, USD_EXAMPLE_MESH_TOKENS);

TF_DECLARE_WEAK_AND_REF_PTRS(UsdExampleMeshFileFormat);

class UsdExampleMeshFileFormat : public SdfFileFormat {
 public:
  bool CanRead(const std::string& file) const override {
    return TfStringToLower(TfGetExtension(file)) ==
           UsdExampleMeshFileFormatTokens->Extension.GetString();
  }

  bool Read(SdfLayer* layer, const std::string& resolvedPath, bool) const override {
    std::string bytes, error;
    if (!usd_scene_import::OpenAssetBytes(resolvedPath, usd_scene_import::kMaxSourceBytes,
                                          &bytes, &error)) {
      TF_RUNTIME_ERROR("%s", error.c_str());
      return false;
    }
    return ReadBytes(layer, bytes, resolvedPath);
  }

  bool ReadFromString(SdfLayer* layer, const std::string& str) const override {
    return ReadBytes(layer, str, "<string>");
  }

  bool WriteToString(const SdfLayer& layer, std::string* str,
                     const std::string& comment = std::string()) const override {
    return usd_scene_import::WriteLayerAsUsda(layer, str, comment);
  }

  bool WriteToStream(const SdfSpecHandle& spec, std::ostream& out, size_t indent) const override {
    return usd_scene_import::WriteSpecAsUsda(spec, out, indent);
  }

  bool WriteToFile(const SdfLayer&, const std::string& filePath, const std::string&,
                   const FileFormatArguments&) const override {
    usd_scene_import::PostWriteNotSupported("example mesh files", filePath);
    return false;
  }

 protected:
  SDF_FILE_FORMAT_FACTORY_ACCESS;

  UsdExampleMeshFileFormat()
      : SdfFileFormat(UsdExampleMeshFileFormatTokens->Id, UsdExampleMeshFileFormatTokens->Version,
                      UsdExampleMeshFileFormatTokens->Target,
                      UsdExampleMeshFileFormatTokens->Extension.GetString()) {}
  ~UsdExampleMeshFileFormat() override = default;

 private:
  bool ReadBytes(SdfLayer* layer, const std::string& bytes, const std::string& source) const {
    // An unknown invalidValues value is an error: the layer does not open.
    usd_scene_import::ErrorPolicy policy = usd_scene_import::ErrorPolicy::kDrop;
    std::string error;
    if (!usd_scene_import::ErrorPolicyFromArguments(layer->GetFileFormatArguments(), &policy,
                                                    &error)) {
      TF_RUNTIME_ERROR("%s: %s", source.c_str(), error.c_str());
      return false;
    }

    usd_scene_import::Problems problems;
    usd_scene_import::MeshData mesh;
    if (!usd_scene_import::ReadMeshBytes(bytes, source, &mesh, &problems)) {
      usd_scene_import::PostProblems(problems, source);
      return false;
    }

    // /Scene is the default prim, Y up, one metre per unit.
    UsdStageRefPtr stage = usd_scene_import::CreateSceneStage();
    usd_scene_import::AuthorSceneRoot(stage, "exmesh", "0.1");

    const SdfPath mesh_path("/Scene/Mesh");
    UsdGeomMesh usd_mesh = usd_scene_import::DefineMesh(
        stage, mesh_path, usd_scene_import::MeshInputFromMeshData(mesh));

    // A grey OpenPBR surface; colours are linear Rec. 709.
    usd_scene_import::SurfaceSpec spec;
    spec.SetColor("base_color", {0.5, 0.5, 0.5});
    spec.SetFloat("specular_roughness", 0.4);
    UsdShadeMaterial material = usd_scene_import::DefineSurfaceMaterial(
        stage, SdfPath("/Scene/Materials/Default"), spec);
    usd_scene_import::BindMaterial(usd_mesh.GetPrim(), material);

    // Under `refuse`, anything recorded as dropped refuses the file.
    const bool kept = usd_scene_import::ApplyErrorPolicy(&problems, policy);
    usd_scene_import::PostProblems(problems, source);
    if (!kept) return false;
    return usd_scene_import::TransferStage(stage, layer);
  }
};

TF_REGISTRY_FUNCTION(TfType) { SDF_DEFINE_FILE_FORMAT(UsdExampleMeshFileFormat, SdfFileFormat); }

PXR_NAMESPACE_CLOSE_SCOPE
