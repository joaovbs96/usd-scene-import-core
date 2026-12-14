# Library contents

Static libraries in namespace `usd_scene_import`. Headers are in
`include/usd_scene_import/{io,usd}/`; each header comment documents its
functions.

## `usd_scene_import::io` (no OpenUSD)

Readers take bytes and return plain data and problems.

| Area | Headers |
| --- | --- |
| Matrices, cameras, handedness, transform baking | `math.h` |
| Meshes: PLY, OBJ, STL, gzip, Mitsuba `.serialized`, normals | `ply.h`, `mesh.h`, `mesh_file.h`, `serialized.h`, `gzip.h`, `normals.h` |
| Basis curves | `curves.h` |
| OpenPBR surface description and 2D texture maps | `surface_spec.h`, `affine2.h` |
| Homogeneous interior media | `medium.h` |
| Metals, microfacet, RGB spectral uplift, measured BSDF fits | `conductor.h`, `microfacet.h`, `spectrum_uplift.h`, `measured_bsdf.h` |
| Radiometry, environment maps, RGBE, PFM and OpenEXR | `radiometry.h`, `equal_area.h`, `rgbe.h`, `float_image.h`, `exr.h` |
| Problems and the `invalidValues` policy | `problems.h` |
| File reading (local regular files only) | `file_read.h` |
| Number parsing, byte cache | `number.h`, `byte_cache.h` |

## `usd_scene_import::usd`

Links `io` and OpenUSD (with MaterialX).

| Area | Headers |
| --- | --- |
| Prims, xforms, meshes, curves, cameras, material binding | `author.h`, `convert.h` |
| MaterialX networks and `SurfaceSpec` materials | `mtlx.h`, `surface_material.h` |
| Emission, UsdLux lights, render settings | `emission.h`, `lights.h`, `render_settings.h` |
| File format support (resolver reads, layer transfer, `usdcat`, refused writes) | `format_support.h` |
| In-memory `ArAsset` | `memory_asset.h` |

## Also included

- `usd_scene_import::pugixml`: vendored pugixml ([third_party](../third_party/README.md)).
- `cmake/UsdSceneImport.cmake` and `tests/python/usd_scene_import_test.py`:
  plugin helpers ([plugins.md](plugins.md)).
