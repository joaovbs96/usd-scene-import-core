# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0
#
# A minimal file format plugin built on usd-scene-import-core, laid out as a
# plugin repository: the core is the git submodule external/core. The core's
# test suite builds and runs it (test example_mesh_plugin).

cmake_minimum_required(VERSION 3.22)
project(usd_example_mesh LANGUAGES CXX)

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
