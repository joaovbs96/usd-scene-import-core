# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

# --- Readers and maths (no OpenUSD) --------------------------------------------
add_executable(usd_scene_import_math_tests unit/math_tests.cpp)
target_include_directories(usd_scene_import_math_tests PRIVATE .)
target_link_libraries(usd_scene_import_math_tests PRIVATE usd_scene_import_io)
add_test(NAME io_math COMMAND usd_scene_import_math_tests)

add_executable(usd_scene_import_mesh_tests unit/mesh_tests.cpp)
target_include_directories(usd_scene_import_mesh_tests PRIVATE .)
target_link_libraries(usd_scene_import_mesh_tests PRIVATE usd_scene_import_io)
add_test(NAME io_mesh COMMAND usd_scene_import_mesh_tests)
if(ZLIB_FOUND)
  # Runs on the zlib the library was built with.
  usd_scene_import_zlib_runtime_dir(_zlib_dir)
  if(_zlib_dir)
    set_tests_properties(io_mesh PROPERTIES ENVIRONMENT_MODIFICATION
      "PATH=path_list_prepend:${_zlib_dir}")
  endif()
endif()

add_executable(usd_scene_import_readers_tests unit/readers_tests.cpp)
target_include_directories(usd_scene_import_readers_tests PRIVATE .)
target_link_libraries(usd_scene_import_readers_tests PRIVATE usd_scene_import_io)
add_test(NAME io_readers COMMAND usd_scene_import_readers_tests)
if(ZLIB_FOUND)
  usd_scene_import_zlib_runtime_dir(_zlib_dir)
  if(_zlib_dir)
    set_tests_properties(io_readers PROPERTIES ENVIRONMENT_MODIFICATION
      "PATH=path_list_prepend:${_zlib_dir}")
  endif()
endif()

if(ZLIB_FOUND)
  # The test builds .serialized files in memory with the same zlib.
  add_executable(usd_scene_import_serialized_tests unit/serialized_tests.cpp)
  target_include_directories(usd_scene_import_serialized_tests PRIVATE .)
  target_link_libraries(usd_scene_import_serialized_tests PRIVATE usd_scene_import_io ZLIB::ZLIB)
  add_test(NAME io_serialized COMMAND usd_scene_import_serialized_tests)
  usd_scene_import_zlib_runtime_dir(_zlib_dir)
  if(_zlib_dir)
    set_tests_properties(io_serialized PROPERTIES ENVIRONMENT_MODIFICATION
      "PATH=path_list_prepend:${_zlib_dir}")
  endif()
endif()

add_executable(usd_scene_import_exr_tests unit/exr_tests.cpp)
target_include_directories(usd_scene_import_exr_tests PRIVATE .)
target_link_libraries(usd_scene_import_exr_tests PRIVATE usd_scene_import_io)
target_compile_definitions(usd_scene_import_exr_tests PRIVATE
  USD_SCENE_IMPORT_EXR_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data/exr")
add_test(NAME io_exr COMMAND usd_scene_import_exr_tests)
if(ZLIB_FOUND)
  # ZIP data is inflated by the zlib the library was built with.
  usd_scene_import_zlib_runtime_dir(_zlib_dir)
  if(_zlib_dir)
    set_tests_properties(io_exr PROPERTIES ENVIRONMENT_MODIFICATION
      "PATH=path_list_prepend:${_zlib_dir}")
  endif()
endif()

add_executable(usd_scene_import_measured_bsdf_tests unit/measured_bsdf_tests.cpp)
target_include_directories(usd_scene_import_measured_bsdf_tests PRIVATE .)
target_link_libraries(usd_scene_import_measured_bsdf_tests PRIVATE usd_scene_import_io)
add_test(NAME io_measured_bsdf COMMAND usd_scene_import_measured_bsdf_tests)

add_executable(usd_scene_import_spectrum_uplift_tests unit/spectrum_uplift_tests.cpp)
target_include_directories(usd_scene_import_spectrum_uplift_tests PRIVATE .)
target_link_libraries(usd_scene_import_spectrum_uplift_tests PRIVATE usd_scene_import_io)
add_test(NAME io_spectrum_uplift COMMAND usd_scene_import_spectrum_uplift_tests)

add_executable(usd_scene_import_radiometry_tests unit/radiometry_tests.cpp)
target_include_directories(usd_scene_import_radiometry_tests PRIVATE .)
target_link_libraries(usd_scene_import_radiometry_tests PRIVATE usd_scene_import_io)
add_test(NAME io_radiometry COMMAND usd_scene_import_radiometry_tests)

add_executable(usd_scene_import_conductor_tests unit/conductor_tests.cpp)
target_include_directories(usd_scene_import_conductor_tests PRIVATE .)
target_link_libraries(usd_scene_import_conductor_tests PRIVATE usd_scene_import_io)
add_test(NAME io_conductor COMMAND usd_scene_import_conductor_tests)

add_executable(usd_scene_import_microfacet_tests unit/microfacet_tests.cpp)
target_include_directories(usd_scene_import_microfacet_tests PRIVATE .)
target_link_libraries(usd_scene_import_microfacet_tests PRIVATE usd_scene_import_io)
add_test(NAME io_microfacet COMMAND usd_scene_import_microfacet_tests)

add_executable(usd_scene_import_medium_tests unit/medium_tests.cpp)
target_include_directories(usd_scene_import_medium_tests PRIVATE .)
target_link_libraries(usd_scene_import_medium_tests PRIVATE usd_scene_import_io)
add_test(NAME io_medium COMMAND usd_scene_import_medium_tests)

add_executable(usd_scene_import_surface_spec_tests unit/surface_spec_tests.cpp)
target_include_directories(usd_scene_import_surface_spec_tests PRIVATE .)
target_link_libraries(usd_scene_import_surface_spec_tests PRIVATE usd_scene_import_io)
add_test(NAME io_surface_spec COMMAND usd_scene_import_surface_spec_tests)

add_executable(usd_scene_import_environment_tests unit/environment_tests.cpp)
target_include_directories(usd_scene_import_environment_tests PRIVATE .)
target_link_libraries(usd_scene_import_environment_tests PRIVATE usd_scene_import_io)
add_test(NAME io_environment COMMAND usd_scene_import_environment_tests)

# The code blocks of the README and docs/ match the files the tests build, and
# their commands run (tests/docs/check_doc_snippets.py). With OpenUSD, the test
# is registered below and also runs the commands that need its Python modules.
if(NOT USD_SCENE_IMPORT_BUILD_USD)
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME docs_snippets
      COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/docs/check_doc_snippets.py"
              "${PROJECT_SOURCE_DIR}" --run)
  endif()
  return()
endif()

# --- Authoring on OpenUSD ------------------------------------------------------
if(CMAKE_VERSION VERSION_LESS 3.22)
  message(WARNING "usd-scene-import: the OpenUSD tests need CMake 3.22 or newer; not registered")
  return()
endif()

add_executable(usd_scene_import_author_tests unit/author_tests.cpp)
target_include_directories(usd_scene_import_author_tests PRIVATE .)
target_link_libraries(usd_scene_import_author_tests PRIVATE usd_scene_import_usd)
if(MSVC)
  target_compile_options(usd_scene_import_author_tests PRIVATE ${USD_SCENE_IMPORT_PXR_MSVC_QUIET})
endif()

usd_scene_import_test_environment(_usd_env)
set(_author_out "${CMAKE_CURRENT_BINARY_DIR}/author_out")
file(MAKE_DIRECTORY "${_author_out}")
add_test(NAME usd_author
  COMMAND usd_scene_import_author_tests "${_author_out}"
          "${CMAKE_CURRENT_SOURCE_DIR}/data/authoring_golden.usda")
set_tests_properties(usd_author PROPERTIES
  ENVIRONMENT_MODIFICATION "${_usd_env}" FIXTURES_SETUP authoring_usda)

if(USD_SCENE_IMPORT_PYTHON)
  add_test(NAME docs_snippets
    COMMAND "${USD_SCENE_IMPORT_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/docs/check_doc_snippets.py"
            "${PROJECT_SOURCE_DIR}" --run --usd)
  set_tests_properties(docs_snippets PROPERTIES ENVIRONMENT_MODIFICATION "${_usd_env}")
endif()

# Python tests of the shared helpers, and OpenUSD's own checker on the
# authored file (through the helper that tolerates an OpenUSD built without
# MaterialX, which cannot know the MaterialX node ids).
usd_scene_import_add_python_tests(
  PREFIX core_
  TESTS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/python"
  DATA_DIR "${_author_out}")
if(TEST core_test_authored_checker)
  set_tests_properties(core_test_authored_checker PROPERTIES FIXTURES_REQUIRED authoring_usda)
endif()

add_executable(usd_scene_import_lights_tests unit/lights_tests.cpp)
target_include_directories(usd_scene_import_lights_tests PRIVATE .)
target_link_libraries(usd_scene_import_lights_tests PRIVATE usd_scene_import_usd)
if(MSVC)
  target_compile_options(usd_scene_import_lights_tests PRIVATE ${USD_SCENE_IMPORT_PXR_MSVC_QUIET})
endif()
add_test(NAME usd_lights COMMAND usd_scene_import_lights_tests)
set_tests_properties(usd_lights PROPERTIES ENVIRONMENT_MODIFICATION "${_usd_env}")

add_executable(usd_scene_import_render_settings_tests unit/render_settings_tests.cpp)
target_include_directories(usd_scene_import_render_settings_tests PRIVATE .)
target_link_libraries(usd_scene_import_render_settings_tests PRIVATE usd_scene_import_usd)
if(MSVC)
  target_compile_options(usd_scene_import_render_settings_tests PRIVATE ${USD_SCENE_IMPORT_PXR_MSVC_QUIET})
endif()
add_test(NAME usd_render_settings COMMAND usd_scene_import_render_settings_tests)
set_tests_properties(usd_render_settings PROPERTIES ENVIRONMENT_MODIFICATION "${_usd_env}")

add_executable(usd_scene_import_surface_material_tests unit/surface_material_tests.cpp)
target_include_directories(usd_scene_import_surface_material_tests PRIVATE .)
target_link_libraries(usd_scene_import_surface_material_tests PRIVATE usd_scene_import_usd)
if(MSVC)
  target_compile_options(usd_scene_import_surface_material_tests PRIVATE ${USD_SCENE_IMPORT_PXR_MSVC_QUIET})
endif()
add_test(NAME usd_surface_material COMMAND usd_scene_import_surface_material_tests)
set_tests_properties(usd_surface_material PROPERTIES ENVIRONMENT_MODIFICATION "${_usd_env}")

add_executable(usd_scene_import_memory_asset_tests unit/memory_asset_tests.cpp)
target_include_directories(usd_scene_import_memory_asset_tests PRIVATE .)
target_link_libraries(usd_scene_import_memory_asset_tests PRIVATE usd_scene_import_usd)
if(MSVC)
  target_compile_options(usd_scene_import_memory_asset_tests PRIVATE ${USD_SCENE_IMPORT_PXR_MSVC_QUIET})
endif()
add_test(NAME usd_memory_asset COMMAND usd_scene_import_memory_asset_tests)
set_tests_properties(usd_memory_asset PROPERTIES ENVIRONMENT_MODIFICATION "${_usd_env}")

# --- The example plugin (examples/mesh_plugin) ---------------------------------
# Built as its own project with this checkout as its external/core submodule,
# with the dependency settings of this build.
set(_example_cache "${CMAKE_CURRENT_BINARY_DIR}/example_plugin_cache.cmake")
set(_example_cache_text "")
foreach(_var pxr_DIR TBB_DIR OpenSubdiv_DIR MaterialX_DIR OpenColorIO_DIR Imath_DIR
             Python3_ROOT_DIR Python3_EXECUTABLE ZLIB_ROOT CMAKE_PREFIX_PATH
             USD_SCENE_IMPORT_PYTHON USD_SCENE_IMPORT_RUNTIME_DIRS
             USD_SCENE_IMPORT_PXR_PYTHON_DIR CMAKE_BUILD_TYPE CMAKE_CXX_COMPILER
             CMAKE_MAKE_PROGRAM CMAKE_OSX_ARCHITECTURES)
  if(DEFINED ${_var} AND NOT "${${_var}}" STREQUAL "")
    string(APPEND _example_cache_text "set(${_var} [==[${${_var}}]==] CACHE STRING \"\")\n")
  endif()
endforeach()
file(WRITE "${_example_cache}" "${_example_cache_text}")
add_test(NAME example_mesh_plugin
  COMMAND "${CMAKE_COMMAND}"
          "-DCORE_DIR=${PROJECT_SOURCE_DIR}"
          "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/example_plugin"
          "-DINITIAL_CACHE=${_example_cache}"
          "-DCONFIG=$<CONFIG>"
          "-DGENERATOR=${CMAKE_GENERATOR}"
          "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/docs/run_example_plugin.cmake")
set_tests_properties(example_mesh_plugin PROPERTIES TIMEOUT 1800 LABELS example)
