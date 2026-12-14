# Writing a plugin

A plugin is an OpenUSD `SdfFileFormat` in its own repository, with this library
as a submodule. `examples/mesh_plugin/` is a minimal one (test
`example_mesh_plugin`); usd-pbrt and usd-mitsuba are complete ones.

## Project

<!-- snippet: manual -->
```
git submodule add https://github.com/joaovbs96/usd-scene-import-core external/core
```

<!-- snippet: examples/mesh_plugin/CMakeLists.txt -->
```cmake
# The core sets no C++ standard or warning flags as a subdirectory.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  add_compile_definitions(NOMINMAX _USE_MATH_DEFINES)
endif()

add_subdirectory(external/core)    # finds OpenUSD (fails without MaterialX)

add_library(usdExampleMesh SHARED src/meshFileFormat.cpp)
target_link_libraries(usdExampleMesh PRIVATE usd_scene_import::usd)
# plugins that read XML also link usd_scene_import::pugixml; code that does not
# touch OpenUSD can link usd_scene_import::io alone

# plugInfo.json for the build tree and the install layout
usd_scene_import_add_file_format_plugin(usdExampleMesh
  "${CMAKE_CURRENT_SOURCE_DIR}/src/plugInfo.json.in" plugin_resources)

# every tests/test_*.py, with the plugin and the core's Python helpers
enable_testing()
usd_scene_import_add_python_tests(
  PREFIX example_
  TESTS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tests"
  DATA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tests/data"
  PLUGIN_DIRS "${plugin_resources}")
```

A plugin configures with the same dependency settings as the library
([building.md](building.md)).

## Try the example

From a copy of `examples/mesh_plugin` with this repository at `external/core`:

<!-- snippet: manual -->
```
cmake -S . -B build-example -Dpxr_DIR=<usd> -DCMAKE_PREFIX_PATH=<usd>
cmake --build build-example --config Release
ctest --test-dir build-example -C Release
cmake --install build-example --config Release --prefix <prefix>
```

With OpenUSD's libraries and Python modules on the paths:

<!-- snippet: manual -->
```
PXR_PLUGINPATH_NAME=<prefix>/plugin/usd/usdExampleMesh/resources usdcat tests/data/quad.exmesh
```

## CMake helpers

`cmake/UsdSceneImport.cmake`, available after `add_subdirectory`:

- `usd_scene_import_add_file_format_plugin(<target> <template> <out_dir_var>)`:
  writes `plugInfo.json` from a template (`@PLUG_INFO_LIBRARY_PATH@`,
  `@PLUG_INFO_ROOT@`) for the build tree and the install. Installed, the
  `PXR_PLUGINPATH_NAME` folder is `<prefix>/plugin/usd/<target>/resources`.
- `usd_scene_import_add_python_tests(PREFIX ... TESTS_DIR ... DATA_DIR ...
  [PLUGIN_DIRS ...] [ENVIRONMENT ...])`: one CTest test per `test_*.py`.
- `usd_scene_import_test_environment(<var> [PLUGIN_DIRS ...])`: the test
  environment (`PYTHONPATH`, `PXR_PLUGINPATH_NAME`, library paths, zlib).
- `usd_scene_import_find_openusd()`: finds OpenUSD and checks `usdMtlx`.

## The file format

[`meshFileFormat.cpp`](../examples/mesh_plugin/src/meshFileFormat.cpp) shows
the pattern:

1. `Read` gets the bytes through the asset resolver (`OpenAssetBytes`).
2. `ErrorPolicyFromArguments` reads `invalidValues`; an unknown value is an
   error.
3. A reader turns bytes into plain data and `Problems`.
4. The scene is authored into an in-memory stage (`CreateSceneStage`,
   `DefineMesh`, `DefineSurfaceMaterial`, ...).
5. `ApplyErrorPolicy` and `PostProblems` report; `TransferStage` fills the
   layer.

`WriteToString` / `WriteToStream` use `WriteLayerAsUsda` so `usdcat` works;
`WriteToFile` calls `PostWriteNotSupported` (`supportsWriting` is false).

## Python test helpers

`tests/python/usd_scene_import_test.py` is on `PYTHONPATH` for tests registered
with `usd_scene_import_add_python_tests`:

- `data(...)`, `open_stage(path, **args)`, `open_in_subprocess(path)` (to see
  posted errors);
- `run_tool(tool, ...)` and `run_usdchecker(...)`; the latter accepts only the
  `MissingShaderIdInRegistry` errors for `ND_*` ids, when OpenUSD's Sdr
  registry does not know the MaterialX nodes at run time;
- `StageTestCase.assertGolden(source, golden)`: compares the flattened stage
  with a `.usda` file up to the last digits of floats
  (`USD_SCENE_IMPORT_UPDATE_GOLDEN=1` rewrites it).
