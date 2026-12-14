# Authoring conventions

Every plugin built on this library authors scenes the same way. Each rule is
implemented once in the library.

## Materials

A `SurfaceSpec` (`io/surface_spec.h`) authored with `usd/surface_material.h`
becomes a UsdShade `Material` whose `outputs:mtlx:surface` connects to
`ND_open_pbr_surface_surfaceshader` (or a mix of two). Inputs are constants or
small texture graphs.

### Colour spaces

Values are written as in the source; nothing is converted.

- Colour constants and light colours: `lin_rec709`. A source in another linear
  space passes `lin_rec2020`, `lin_p3d65` or `lin_ap0` (names of the OCIO
  studio config). Where a tagged colour is reduced to a luminance,
  it is converted to linear Rec. 709 first (`ColorToLinearRec709`).
- Colour images: `srgb_texture` or `lin_rec709`, as the image is encoded.
- Data images (roughness, normals, masks): `raw`.

### Node names

The surface node is `Surface`; other nodes are named after the input they feed
(`base_color_image`). The rule is in `usd/surface_material.h`; it keeps output
stable for `tools/compare_material_stages.py`.

### Texture coordinates

Images read the `st` primvar. A `TexcoordProjection` replaces it with planar,
spherical or cylindrical world-space coordinates (pbrt-v4's formulas, listed in
`io/surface_spec.h`).

### Interior media

A homogeneous medium inside a dielectric maps to OpenPBR's transmission volume
(`io/medium.h`): `transmission_color` and `transmission_depth` (in scene units)
give extinction, `transmission_scatter` and `transmission_scatter_anisotropy`
the scattering.

### Vertex data

Per-vertex values are primvars on the geometry, read by `geompropvalue` nodes.
Vertex colours are `displayColor`.

## Curves

`UsdGeomBasisCurves` from `DefineCurves`: non-periodic, widths are diameters
per control point, the extent includes the widths.

## Render settings

`DefineRenderSettings` authors a `UsdRenderSettings` prim (resolution, pixel
aspect, camera), its products and a `color` render variable. The source's
maximum path depth goes to `prism:paths:maxDepth`; other renderers ignore it.

## Problem policy: `invalidValues`

Readers return problems as data (`io/problems.h`): severity, line and a message
that never quotes the file. Unusable elements are recorded as dropped. The file
format argument `invalidValues` decides:

- `drop` (default): drop the element, warn, go on.
- `refuse`: dropped problems become errors and the file does not open.

Notes about settings that are not imported stay warnings; `kNote` information
is not posted. An unknown value is an error.

## Files

Files are read by path only through `io/file_read.h` (local regular files).
Mesh readers take bytes and pick the format from the content.
