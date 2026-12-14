// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/usd/format_support.h"

#include <memory>

#include <pxr/base/tf/diagnostic.h>
#include <pxr/base/tf/token.h>
#include <pxr/base/vt/dictionary.h>
#include <pxr/usd/ar/asset.h>
#include <pxr/usd/ar/resolvedPath.h>
#include <pxr/usd/ar/resolver.h>
#include <pxr/usd/usdGeom/xform.h>

#include "usd_scene_import/usd/author.h"

PXR_NAMESPACE_USING_DIRECTIVE

namespace usd_scene_import {

bool OpenAssetBytes(const std::string& resolved_path, size_t max_bytes, std::string* bytes,
                    std::string* error) {
  std::shared_ptr<ArAsset> asset = ArGetResolver().OpenAsset(ArResolvedPath(resolved_path));
  if (!asset) {
    *error = "cannot open '" + resolved_path + "'";
    return false;
  }
  const size_t size = asset->GetSize();
  if (size > max_bytes) {
    *error = "'" + resolved_path + "' is larger than the size limit";
    return false;
  }
  bytes->clear();
  if (size == 0) return true;
  std::shared_ptr<const char> buffer = asset->GetBuffer();
  if (!buffer) {
    *error = "cannot read '" + resolved_path + "'";
    return false;
  }
  bytes->assign(buffer.get(), size);
  return true;
}

UsdStageRefPtr CreateSceneStage() { return UsdStage::CreateInMemory(); }

bool TransferStage(const UsdStageRefPtr& stage, SdfLayer* layer) {
  if (!stage || !layer) return false;
  layer->TransferContent(stage->GetRootLayer());
  return true;
}

bool ErrorPolicyFromArguments(const SdfFileFormat::FileFormatArguments& args, ErrorPolicy* policy,
                              std::string* error) {
  *policy = ErrorPolicy::kDrop;
  auto it = args.find(kInvalidValuesArgument);
  if (it == args.end()) return true;
  if (ParseErrorPolicy(it->second, policy)) return true;
  if (error)
    *error = std::string("the file format argument ") + kInvalidValuesArgument +
             " must be drop or refuse";
  return false;
}

void PostProblems(const Problems& problems, const std::string& source) {
  for (const Problem& p : problems) {
    if (p.severity == Severity::kNote) continue;  // information, not posted
    const std::string text = FormatProblem(p);
    if (p.severity == Severity::kWarning) {
      TF_WARN("%s: %s", source.c_str(), text.c_str());
    } else {
      TF_RUNTIME_ERROR("%s: %s", source.c_str(), text.c_str());
    }
  }
}

void SetSourceFormatNote(const UsdStageRefPtr& stage, const std::string& key,
                         const std::string& version) {
  VtDictionary inner;
  inner["version"] = VtValue(version);
  VtDictionary custom = stage->GetRootLayer()->GetCustomLayerData();
  custom[key] = VtValue(inner);
  stage->GetRootLayer()->SetCustomLayerData(custom);
}

void AuthorSceneRoot(const UsdStageRefPtr& stage, const std::string& note_key,
                     const std::string& version) {
  SetStageMetadata(stage, 'Y', 1.0);
  UsdGeomXform scene = DefineXform(stage, SdfPath("/Scene"));
  stage->SetDefaultPrim(scene.GetPrim());
  SetSourceFormatNote(stage, note_key, version);
}

bool WriteLayerAsUsda(const SdfLayer& layer, std::string* str, const std::string& comment) {
  SdfFileFormatConstPtr usda = SdfFileFormat::FindById(TfToken("usda"));
  return usda && usda->WriteToString(layer, str, comment);
}

bool WriteSpecAsUsda(const SdfSpecHandle& spec, std::ostream& out, size_t indent) {
  SdfFileFormatConstPtr usda = SdfFileFormat::FindById(TfToken("usda"));
  return usda && usda->WriteToStream(spec, out, indent);
}

void PostWriteNotSupported(const std::string& format_name, const std::string& file_path) {
  TF_RUNTIME_ERROR(
      "Writing %s is not supported ('%s'). Export the stage or layer to a .usd, .usda or "
      ".usdc file instead.",
      format_name.c_str(), file_path.c_str());
}

}  // namespace usd_scene_import
