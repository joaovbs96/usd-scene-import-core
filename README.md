# usd-scene-import-core

A C++ library for OpenUSD file format plugins that import scenes from other
renderers. [usd-pbrt](https://github.com/joaovbs96/usd-pbrt) (pbrt-v4) and
[usd-mitsuba](https://github.com/joaovbs96/usd-mitsuba) (Mitsuba 3) use it as a
git submodule. Import only: it reads other formats into USD and never writes
them.

- Mesh readers: PLY, OBJ, STL, Mitsuba `.serialized`, optionally
  gzip-compressed.
- A typed OpenPBR surface description, authored as a MaterialX network.
- Authoring of meshes, curves, cameras, UsdLux lights and render settings.
- The shared parts of a file format: reading through the asset resolver,
  `usdcat` output and error reporting.
- `usd_scene_import::io` builds without OpenUSD; CMake and Python test helpers
  for plugins.

Version 1.0.0, tested with OpenUSD 26.08 built with MaterialX 1.39 or newer, on
Windows (MSVC 2022), Linux (GCC) and macOS (Apple Clang). Files a scene
references are read only as local regular files; media are homogeneous (no
volume grids).

## Build

<!-- snippet: manual -->
```
# Windows, Visual Studio 2022
cmake --preset default -Dpxr_DIR=<usd> -DCMAKE_PREFIX_PATH=<usd>
# Linux, macOS
cmake --preset ninja -Dpxr_DIR=<usd> -DCMAKE_PREFIX_PATH=<usd>

cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

`<usd>` is an OpenUSD install made with `build_usd.py`. Dependencies in other
prefixes, oneTBB, zlib and the options: [docs/building.md](docs/building.md).

## Use

Add this repository as a submodule (here `external/core`) and link it. The
libraries are static and used through `add_subdirectory`; there is no install
or CMake package.

<!-- snippet: examples/mesh_plugin/CMakeLists.txt -->
```cmake
add_subdirectory(external/core)    # finds OpenUSD (fails without MaterialX)

add_library(usdExampleMesh SHARED src/meshFileFormat.cpp)
target_link_libraries(usdExampleMesh PRIVATE usd_scene_import::usd)
```

[`examples/mesh_plugin`](examples/mesh_plugin) is a complete minimal plugin.

## Documentation

- [Building and testing](docs/building.md)
- [Writing a plugin](docs/plugins.md)
- [Library contents](docs/library.md)
- [Authoring conventions](docs/conventions.md)
- [Contributing](CONTRIBUTING.md), [security](SECURITY.md)

## Licence

Apache License 2.0 (`LICENSE`). Third-party notices: `NOTICE`.
