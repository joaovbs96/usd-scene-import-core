// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// What every SdfFileFormat plugin built on this library does the same way:
// open the asset through the resolver, author into an in-memory stage, move
// the result into the layer being read, write text for tools such as usdcat,
// and report problems.

#ifndef USD_SCENE_IMPORT_USD_FORMAT_SUPPORT_H
#define USD_SCENE_IMPORT_USD_FORMAT_SUPPORT_H

#include <cstddef>
#include <ostream>
#include <string>

#include <pxr/pxr.h>
#include <pxr/usd/sdf/fileFormat.h>
#include <pxr/usd/sdf/layer.h>
#include <pxr/usd/usd/stage.h>

#include "usd_scene_import/io/problems.h"

namespace usd_scene_import {

// Largest source file read through OpenAssetBytes.
constexpr size_t kMaxSourceBytes = size_t(1) << 30;

// Reads the whole asset at `resolved_path` through the asset resolver (so
// packaged and non-file assets work as well). Returns false and sets `error`
// when it cannot be opened or is larger than `max_bytes`.
bool OpenAssetBytes(const std::string& resolved_path, size_t max_bytes, std::string* bytes,
                    std::string* error);

// A new empty in-memory stage to author a scene into.
PXR_NS::UsdStageRefPtr CreateSceneStage();

// Moves the content of the authored stage into `layer` (replacing what it
// has), keeping the layer's identity.
bool TransferStage(const PXR_NS::UsdStageRefPtr& stage, PXR_NS::SdfLayer* layer);

// The file format argument that sets the error policy, shared by every
// plugin: `invalidValues=drop|refuse` (default `drop`; see ErrorPolicy).
constexpr const char* kInvalidValuesArgument = "invalidValues";

// Reads `invalidValues` from the format arguments of a layer. An absent
// argument gives kDrop. An unknown value is an error: returns false and sets
// `error` (the message names the argument, not the rejected text). Arguments
// are untrusted input.
bool ErrorPolicyFromArguments(const PXR_NS::SdfFileFormat::FileFormatArguments& args,
                              ErrorPolicy* policy, std::string* error);

// Posts the problems with the USD diagnostic system: warnings as TF_WARN,
// errors as TF_RUNTIME_ERROR; notes (Severity::kNote) are not posted.
// `source` names the file in the message.
void PostProblems(const Problems& problems, const std::string& source);

// Layer metadata note of the source format: customLayerData[<key>] =
// { version = <version> }.
void SetSourceFormatNote(const PXR_NS::UsdStageRefPtr& stage, const std::string& key,
                         const std::string& version);

// Authors the scene every file format starts from: an Xform /Scene as the
// default prim, upAxis Y, metersPerUnit 1, and the source format note.
void AuthorSceneRoot(const PXR_NS::UsdStageRefPtr& stage, const std::string& note_key,
                     const std::string& version);

// Text output through the usda format, for usdcat and ExportToString.
bool WriteLayerAsUsda(const PXR_NS::SdfLayer& layer, std::string* str, const std::string& comment);
bool WriteSpecAsUsda(const PXR_NS::SdfSpecHandle& spec, std::ostream& out, size_t indent);

// Posts the error for an attempt to write the source format (not supported).
void PostWriteNotSupported(const std::string& format_name, const std::string& file_path);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_USD_FORMAT_SUPPORT_H
