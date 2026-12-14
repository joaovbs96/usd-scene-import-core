// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Authoring of a SurfaceSpec (io/surface_spec.h) as a MaterialX network: an
// open_pbr_surface, or a mix of two, with its texture graphs as nodes.
//
// Texture coordinates come from the `st` primvar (MaterialX's v = 0 is the
// bottom row of an image, as in USD). Image files are referenced by the asset
// path in the spec; nothing is copied. Images without a colour space are data
// and carry the colour space "raw". Colour constants are tagged linear Rec. 709.
//
// Inputs are authored in the parameter order of ND_open_pbr_surface_surfaceshader
// (OpenPbrInputRank), whatever the order they were set in.
//
// Names of the prims under the Material
// -------------------------------------
// The surface shader is `Surface`; for a mix of two surfaces, the mix node is
// `Surface` and its two surfaces are `Surface_bg` and `Surface_fg` (nested
// mixes extend the name: `Surface_bg_fg`). A spec with a displacement adds the
// node `Displacement` (ND_displacement_float, published as
// `outputs:mtlx:displacement`), authored after the surface; the position of
// its height graph is `displacement` (`displacement_image`, ...).
//
// Every other node is named for the place it has in the graph, in lower snake
// case. A node has a position, a path of words, and its name is the position
// plus a role word:
//   - The position of the graph that feeds the OpenPBR input `x` of the root
//     surface is `x` (`base_color`, `specular_roughness`, ...). In a surface
//     that is the `bg` or `fg` branch of a mix, the position starts with the
//     branch path: `bg_base_color`, `bg_fg_base_color`. The weight of a mix is
//     the input `mix` of that mix (`mix`, `bg_mix`).
//   - The name of a node is `<position>_<role>`. The roles are `image`,
//     `luminance` (the reduction of a colour to a float, named after the node it
//     reads: `base_color_image_luminance`, an `extract` of the first channel of
//     the colour `luminance` node `base_color_image_luminance_rgb`), `add`,
//     `subtract`, `multiply`,
//     `divide`, `power`, `min`, `max`, `mix`, `checker`, `normal_map`, `bump`,
//     `primvar` (a geompropvalue reader of a primvar) and `bitangent`. An image
//     read as one float adds `image_r` (first channel), `image_a` (alpha) or
//     `image_mean` (with its helper `image_mean_rgb`).
//   - A node with inputs gives each its position: the name of the node, then the
//     slot. Slots: `a` and `b` (binary operations, mixes, checkerboards),
//     `amount` (mixes), `in` (normal maps), `height` (bump). So a mix of two
//     images feeding `base_color` is `base_color_mix`, with `base_color_mix_a_image`
//     and `base_color_mix_b_image`; a checkerboard is `x_checker` with the
//     helpers `x_checker_cell`, `x_checker_sum` and `x_checker_parity`.
//   - Texture coordinate nodes are named for the position of the node that first
//     reads them: `<position>_uv_scale`, `<position>_uv_offset` and, for a map
//     that is not a scale and offset, `<position>_uv_u`, `<position>_uv_v`,
//     `<position>_uv_affine`. One node serves every reader of the same map. The
//     reader of the plain texture coordinates, `TexCoord`, is shared. A
//     projection (TexcoordProjection) replaces it with a chain named
//     `<position>_proj` (the vector2 it gives) and `<position>_proj_*` (its
//     helpers: `_position`, `_transform`, `_s_dot`, `_theta`, `_phi`, ...),
//     one chain per distinct projection.
//   - A node that several places use (the same TextureNode in two inputs) is one
//     prim, named for the first place the authoring order reaches: the inputs of
//     a surface in OpenPBR's parameter order, depth first, slots in the order
//     above, the `bg` surface before the `fg` one.
// Constants inside a graph are not nodes. The names depend only on the spec,
// not on pointer values or the order inputs were set in, so a texture added to
// another input never renames the nodes of the others. If two names ever
// collide (the position words of two graphs spell the same), the later one
// gets a numeric suffix `_2`, `_3`, ... in authoring order.
//
// The names are valid USD identifiers and unique within the Material.

#ifndef USD_SCENE_IMPORT_USD_SURFACE_MATERIAL_H
#define USD_SCENE_IMPORT_USD_SURFACE_MATERIAL_H

#include <pxr/pxr.h>
#include <pxr/usd/sdf/path.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdShade/material.h>

#include "usd_scene_import/io/surface_spec.h"

namespace usd_scene_import {

// Defines the Material at `path` with the surface of `spec`, published as
// `outputs:mtlx:surface`, and its displacement, if any, as
// `outputs:mtlx:displacement`. A spec without inputs is OpenPBR's defaults.
PXR_NS::UsdShadeMaterial DefineSurfaceMaterial(const PXR_NS::UsdStagePtr& stage,
                                               const PXR_NS::SdfPath& path,
                                               const SurfaceSpec& spec);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_USD_SURFACE_MATERIAL_H
