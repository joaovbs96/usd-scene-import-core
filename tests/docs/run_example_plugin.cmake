# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

# Builds and tests examples/mesh_plugin the way a plugin repository is laid
# out: the example is copied to WORK_DIR/source with this checkout's library
# sources as its submodule external/core, configured with the dependency
# settings of this build (INITIAL_CACHE), built and its tests run.
#   cmake -DCORE_DIR=... -DWORK_DIR=... -DINITIAL_CACHE=... -DCONFIG=...
#         -DGENERATOR=... [-DPLATFORM=...] -P run_example_plugin.cmake

foreach(_var CORE_DIR WORK_DIR INITIAL_CACHE GENERATOR)
  if(NOT ${_var})
    message(FATAL_ERROR "${_var} is not set")
  endif()
endforeach()
if(NOT CONFIG)
  set(CONFIG Release)
endif()

# The example must not look for zlib itself: the test then shows that a plugin
# links and loads with the zlib the library found.
file(READ "${CORE_DIR}/examples/mesh_plugin/CMakeLists.txt" _example_cmake)
if(_example_cmake MATCHES "find_package[(]ZLIB")
  message(FATAL_ERROR "examples/mesh_plugin must not call find_package(ZLIB)")
endif()

set(_source "${WORK_DIR}/source")
set(_build "${WORK_DIR}/build")
file(REMOVE_RECURSE "${_source}")
file(MAKE_DIRECTORY "${_source}/external/core")
file(COPY "${CORE_DIR}/examples/mesh_plugin/" DESTINATION "${_source}")
file(COPY "${CORE_DIR}/CMakeLists.txt" "${CORE_DIR}/cmake" "${CORE_DIR}/include"
          "${CORE_DIR}/src" "${CORE_DIR}/third_party" "${CORE_DIR}/tests"
     DESTINATION "${_source}/external/core")

function(_run step)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE _result)
  if(NOT _result EQUAL 0)
    message(FATAL_ERROR "example plugin: ${step} failed (${_result})")
  endif()
endfunction()

set(_platform)
if(PLATFORM)
  set(_platform -A "${PLATFORM}")
endif()
_run(configure "${CMAKE_COMMAND}" -S "${_source}" -B "${_build}" -G "${GENERATOR}" ${_platform}
     -C "${INITIAL_CACHE}")
# cmake --build reads CMAKE_BUILD_PARALLEL_LEVEL when no job count is given.
set(_parallel --parallel 8)
if(DEFINED ENV{CMAKE_BUILD_PARALLEL_LEVEL})
  set(_parallel)
endif()
_run(build "${CMAKE_COMMAND}" --build "${_build}" --config "${CONFIG}" ${_parallel})
_run(test "${CMAKE_CTEST_COMMAND}" --test-dir "${_build}" -C "${CONFIG}" --output-on-failure
     --no-tests=error)
