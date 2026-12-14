# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20)
project(usd_scene_import_core VERSION 1.0.0 LANGUAGES CXX)

# Two static libraries:
#   usd_scene_import_io   readers and maths; no OpenUSD
#   usd_scene_import_usd  authoring on top of OpenUSD (needs MaterialX support)
# Used as a git submodule by the file format plugins (add_subdirectory), and
# buildable and testable on its own.

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_usi_top_level ON)
else()
  set(_usi_top_level OFF)
endif()

option(USD_SCENE_IMPORT_BUILD_USD "Build usd_scene_import_usd and its tests (needs OpenUSD built with MaterialX)" ON)
option(USD_SCENE_IMPORT_BUILD_TESTS "Build and register the core tests (default: only when this is the top-level project)" ${_usi_top_level})

set(USD_SCENE_IMPORT_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}" CACHE INTERNAL "")

if(_usi_top_level)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8 /Zc:__cplusplus)
    add_compile_definitions(NOMINMAX _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
  else()
    add_compile_options(-Wall -Wextra)
  endif()
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/UsdSceneImport.cmake")

# --- pugixml (vendored, MIT): the XML parser for Mitsuba scenes ----------------
add_library(usd_scene_import_pugixml STATIC third_party/pugixml/src/pugixml.cpp)
target_include_directories(usd_scene_import_pugixml SYSTEM PUBLIC third_party/pugixml/src)
set_target_properties(usd_scene_import_pugixml PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  target_compile_options(usd_scene_import_pugixml PRIVATE /W0)
else()
  target_compile_options(usd_scene_import_pugixml PRIVATE -w)
endif()
add_library(usd_scene_import::pugixml ALIAS usd_scene_import_pugixml)

# --- stb_image (vendored, public domain or MIT): header only, for plugins -------
# The io library compiles its own private stb_image. A plugin that decodes
# other formats with it includes it through this target and defines the
# implementation with STB_IMAGE_STATIC in its own source file.
add_library(usd_scene_import_stb INTERFACE)
target_include_directories(usd_scene_import_stb SYSTEM INTERFACE third_party/stb)
add_library(usd_scene_import::stb ALIAS usd_scene_import_stb)

# --- zlib (optional): .gz files such as scene.ply.gz --------------------------
# Only used when found (the OpenUSD prefix does not ship it; a vcpkg prefix on
# CMAKE_PREFIX_PATH or ZLIB_ROOT does). Without it, gzip files give an error.
find_package(ZLIB QUIET)
# Find results are directory scoped, so the folder of zlib's shared library is
# kept in the cache: the test environment of a plugin that adds this library
# with add_subdirectory finds it without looking for zlib itself. A prefix
# such as vcpkg's has the DLL in bin/, next to lib/.
set(_usi_zlib_runtime_dir "")
if(ZLIB_FOUND)
  set(_usi_zlib_lib "${ZLIB_LIBRARY_RELEASE}")
  if(NOT _usi_zlib_lib AND ZLIB_LIBRARY AND EXISTS "${ZLIB_LIBRARY}")
    set(_usi_zlib_lib "${ZLIB_LIBRARY}")
  endif()
  if(_usi_zlib_lib)
    get_filename_component(_usi_zlib_lib_dir "${_usi_zlib_lib}" DIRECTORY)
    get_filename_component(_usi_zlib_prefix "${_usi_zlib_lib_dir}" DIRECTORY)
    if(EXISTS "${_usi_zlib_prefix}/bin")
      set(_usi_zlib_runtime_dir "${_usi_zlib_prefix}/bin")
    endif()
  endif()
endif()
set(USD_SCENE_IMPORT_ZLIB_RUNTIME_DIR "${_usi_zlib_runtime_dir}" CACHE INTERNAL
    "Folder with the shared library of the zlib the io library links (empty: none)")

# --- tinyexr (vendored, BSD-3-Clause): the OpenEXR reader ----------------------
# Inflates ZIP, ZIPS and PXR24 data with zlib when found, otherwise with the
# miniz that comes with tinyexr (MIT).
add_library(usd_scene_import_tinyexr STATIC src/io/tinyexr_impl.cpp)
target_include_directories(usd_scene_import_tinyexr SYSTEM PUBLIC third_party/tinyexr)
set_target_properties(usd_scene_import_tinyexr PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(ZLIB_FOUND)
  target_compile_definitions(usd_scene_import_tinyexr PRIVATE USD_SCENE_IMPORT_TINYEXR_ZLIB)
  target_link_libraries(usd_scene_import_tinyexr PRIVATE ZLIB::ZLIB)
else()
  enable_language(C)
  target_sources(usd_scene_import_tinyexr PRIVATE third_party/tinyexr/deps/miniz/miniz.c)
  target_include_directories(usd_scene_import_tinyexr SYSTEM PRIVATE third_party/tinyexr/deps/miniz)
endif()
if(MSVC)
  target_compile_options(usd_scene_import_tinyexr PRIVATE /W0)
else()
  target_compile_options(usd_scene_import_tinyexr PRIVATE -w)
endif()

# --- io: readers and maths, no OpenUSD ---------------------------------------
add_library(usd_scene_import_io STATIC
  src/io/affine2.cpp
  src/io/byte_cache.cpp
  src/io/conductor.cpp
  src/io/curves.cpp
  src/io/equal_area.cpp
  src/io/exr.cpp
  src/io/file_read.cpp
  src/io/float_image.cpp
  src/io/gzip.cpp
  src/io/math.cpp
  src/io/measured_bsdf.cpp
  src/io/medium.cpp
  src/io/microfacet.cpp
  src/io/mesh.cpp
  src/io/mesh_file.cpp
  src/io/normals.cpp
  src/io/number.cpp
  src/io/ply.cpp
  src/io/problems.cpp
  src/io/radiometry.cpp
  src/io/rgbe.cpp
  src/io/serialized.cpp
  src/io/spectrum_uplift.cpp
  src/io/stb_image.cpp
  src/io/surface_spec.cpp)
target_include_directories(usd_scene_import_io PUBLIC include)
# Vendored header-only readers (third_party/README.md): private to the io
# library, and system includes so that their own warnings stay out of the log.
target_include_directories(usd_scene_import_io SYSTEM PRIVATE
  third_party/stb third_party/tinyobjloader third_party/tinyply)
target_compile_features(usd_scene_import_io PUBLIC cxx_std_17)
set_target_properties(usd_scene_import_io PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(usd_scene_import_io PRIVATE usd_scene_import_tinyexr)
if(ZLIB_FOUND)
  target_compile_definitions(usd_scene_import_io PRIVATE USD_SCENE_IMPORT_HAVE_ZLIB)
  target_link_libraries(usd_scene_import_io PRIVATE ZLIB::ZLIB)
  message(STATUS "usd-scene-import: zlib found, .gz files can be read")
else()
  message(STATUS "usd-scene-import: zlib not found, .gz files cannot be read")
endif()
add_library(usd_scene_import::io ALIAS usd_scene_import_io)

# --- usd: authoring on OpenUSD ------------------------------------------------
if(USD_SCENE_IMPORT_BUILD_USD)
  usd_scene_import_find_openusd()

  # Python that imports this OpenUSD (for the tests).
  set(USD_SCENE_IMPORT_PYTHON "${Python3_EXECUTABLE}" CACHE FILEPATH
      "Python that can import OpenUSD's pxr module")
  set(USD_SCENE_IMPORT_RUNTIME_DIRS "" CACHE STRING
      "Extra folders with shared libraries the tests need on PATH")
  set(USD_SCENE_IMPORT_PXR_PYTHON_DIR "" CACHE PATH
      "Folder that holds OpenUSD's pxr Python package (found under the install when empty)")

  add_library(usd_scene_import_usd STATIC
    src/usd/author.cpp
    src/usd/convert.cpp
    src/usd/emission.cpp
    src/usd/format_support.cpp
    src/usd/lights.cpp
    src/usd/memory_asset.cpp
    src/usd/render_settings.cpp
    src/usd/mtlx.cpp
    src/usd/surface_material.cpp)
  target_include_directories(usd_scene_import_usd PUBLIC include)
  target_compile_features(usd_scene_import_usd PUBLIC cxx_std_17)
  set_target_properties(usd_scene_import_usd PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_link_libraries(usd_scene_import_usd PUBLIC usd_scene_import_io
    tf gf vt ar sdf usd usdGeom usdShade usdLux usdRender)
  if(MSVC)
    target_compile_options(usd_scene_import_usd PRIVATE ${USD_SCENE_IMPORT_PXR_MSVC_QUIET})
  endif()
  add_library(usd_scene_import::usd ALIAS usd_scene_import_usd)
endif()

# The libraries are static and end up inside the plugins' shared modules. The
# symbols of the readers and of the vendored code are hidden there: a module's
# copies of stb_image, tinyexr or miniz are never bound to other copies of them
# in the process (from another plugin or a library that bundles them), nor
# those to its copies. usd_scene_import_usd keeps the default visibility: it
# instantiates OpenUSD templates such as SdfListOp<TfToken>, and on macOS their
# type information must stay visible to match OpenUSD's own, or VtValue's type
# checks reject the values it authors.
set(_usi_static_libraries usd_scene_import_pugixml usd_scene_import_tinyexr usd_scene_import_io)
set_target_properties(${_usi_static_libraries} PROPERTIES
  C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

if(USD_SCENE_IMPORT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
