# Building and testing

## Requirements

- CMake 3.22 or newer (3.20 for the `io` library alone), a C++17 compiler.
- OpenUSD 26.08 built with MaterialX (`usdMtlx`); MaterialX 1.39.0 or newer
  (`open_pbr_surface`). Older OpenUSD releases are not tested.
- Python 3, the one OpenUSD was built for, to run the tests.
- Optional: zlib for `.gz` meshes and Mitsuba `.serialized` files; Ninja for
  the `ninja` preset. Without zlib, OpenEXR ZIP, ZIPS and PXR24 data are
  inflated by the vendored miniz, which needs a C compiler.

## Finding OpenUSD

Pass `-Dpxr_DIR=<usd> -DCMAKE_PREFIX_PATH=<usd>` or set `OPENUSD_ROOT`.
`pxrConfig.cmake` also looks for OpenUSD's own dependencies; when they are in
other prefixes, add them to `CMAKE_PREFIX_PATH` or pass:

- `TBB_DIR`: only for an OpenUSD built with oneTBB (`build_usd.py --onetbb`).
  Without it, a different system TBB can be linked silently.
- `Python3_ROOT_DIR`: the Python OpenUSD was built for, with its development
  files.
- `OpenSubdiv_DIR`, `MaterialX_DIR`.
- `ZLIB_ROOT`: OpenUSD does not ship zlib. Without zlib, `.gz` and
  `.serialized` files give an error and their tests are not built.

To keep these settings, put them in the `cacheVariables` of a configure
preset in a `CMakeUserPresets.json` (git-ignored) that inherits from `default`
or `ninja`.

Presets (`CMakePresets.json`) build into `build/`: `default` (Visual Studio
2022, x64) and `ninja` (Ninja, Release). Without OpenUSD, build only the `io`
library:

<!-- snippet: manual -->
```
cmake -S . -B build -DUSD_SCENE_IMPORT_BUILD_USD=OFF
```

Programs that load the library outside CTest need OpenUSD's `lib` (and `bin` on
Windows) on `PATH`, `LD_LIBRARY_PATH` or `DYLD_LIBRARY_PATH`.

## CMake options

| Option | Default | Meaning |
| --- | --- | --- |
| `USD_SCENE_IMPORT_BUILD_USD` | `ON` | Build the OpenUSD library |
| `USD_SCENE_IMPORT_BUILD_TESTS` | `ON` as top-level project | Build the tests |
| `USD_SCENE_IMPORT_PYTHON` | OpenUSD's Python | Python that imports `pxr` |
| `USD_SCENE_IMPORT_RUNTIME_DIRS` | empty | Extra shared library folders for the tests |
| `USD_SCENE_IMPORT_PXR_PYTHON_DIR` | found | Folder with the `pxr` package |

As the top-level project the build sets C++17 and warning flags; as a
subdirectory it sets neither.

## Tests

`ctest -N` lists them; sources are in `tests/`. `io_*` test the `io` library,
`usd_*` the OpenUSD library (`usd_author` against
`tests/data/authoring_golden.usda`), `core_test_*` run `usdchecker` and check
golden files, `docs_snippets` checks the code blocks of the documentation, and
`example_mesh_plugin` builds and tests the example plugin (label `example`).
Without OpenUSD only `io_*` and `docs_snippets` run.

## Test scenes and tools

Real-world pbrt-v4 and Mitsuba 3 test scenes are not in this repository. Their
recipes, the download tool and the reference render script are in
[prism-rt-test-data](https://github.com/joaovbs96/prism-rt-test-data).

`tools/compare_material_stages.py` compares two stages (or folders of stages)
up to shader node names, checks node names against the naming rule
([conventions.md](conventions.md#node-names)), and dumps flattened stages
(`dump SOURCE OUT`). It exits with 0 when the stages match:

<!-- snippet: run-usd -->
```
python tools/compare_material_stages.py compare tests/data/authoring_golden.usda tests/data/authoring_golden.usda
```

<!-- snippet: manual -->
```
python tools/compare_material_stages.py names <file.usda>
```
