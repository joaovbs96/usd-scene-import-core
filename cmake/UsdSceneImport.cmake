# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

# CMake helpers shared by the file format plugins that use this library.
# Included by the library's own CMakeLists.txt; the functions below are
# available to the project that adds the library with add_subdirectory().

# Warns when the oneTBB that pxrConfig.cmake found is not the version OpenUSD
# was built with. pxrConfig asks for "TBB <version>" as a minimum, so without
# TBB_DIR a newer system TBB can be picked up silently; the plugin then links a
# different TBB than the one OpenUSD's libraries load at run time.
function(usd_scene_import_check_tbb)
  if(NOT pxr_CONFIG OR NOT EXISTS "${pxr_CONFIG}" OR NOT DEFINED TBB_VERSION)
    return()
  endif()
  file(STRINGS "${pxr_CONFIG}" _usi_lines REGEX "find_dependency\\(TBB [0-9.]+")
  if(NOT _usi_lines)
    return()
  endif()
  list(GET _usi_lines 0 _usi_line)
  string(REGEX MATCH "TBB ([0-9.]+)" _usi_match "${_usi_line}")
  set(_usi_wanted "${CMAKE_MATCH_1}")
  if(NOT TBB_VERSION VERSION_EQUAL _usi_wanted)
    message(WARNING
      "OpenUSD was built with oneTBB ${_usi_wanted}, but the TBB found is ${TBB_VERSION} "
      "(TBB_DIR=${TBB_DIR}). Set TBB_DIR to the lib/cmake/TBB folder of the TBB OpenUSD "
      "was built with; otherwise the plugin links a different TBB than OpenUSD loads.")
  endif()
endfunction()

# Finds OpenUSD and checks that it was built with MaterialX support.
macro(usd_scene_import_find_openusd)
  # The OpenUSD install can also come from the environment variable
  # OPENUSD_ROOT (the folder that holds pxrConfig.cmake).
  if(NOT pxr_DIR AND DEFINED ENV{OPENUSD_ROOT})
    set(pxr_DIR "$ENV{OPENUSD_ROOT}" CACHE PATH "OpenUSD install (has pxrConfig.cmake)")
  endif()
  find_package(pxr CONFIG REQUIRED)
  usd_scene_import_check_tbb()
  # OpenUSD's own library targets are global too, so a plugin that adds this
  # library as a subdirectory can link schemas the library does not use itself
  # (usdLux, usdRender).
  foreach(_usi_lib ${PXR_LIBRARIES})
    if(TARGET ${_usi_lib})
      set_property(TARGET ${_usi_lib} PROPERTY IMPORTED_GLOBAL TRUE)
    endif()
  endforeach()
  # The dependency targets OpenUSD imported are made global, so a project that
  # adds this library as a subdirectory can still ask for their file locations
  # (usd_scene_import_test_environment).
  foreach(_usi_t TBB::tbb MaterialXCore OpenSubdiv::osdCPU OpenSubdiv::osdCPU_static
                 OpenColorIO::OpenColorIO)
    if(TARGET ${_usi_t})
      set_property(TARGET ${_usi_t} PROPERTY IMPORTED_GLOBAL TRUE)
    endif()
  endforeach()
  # usdMtlx is OpenUSD's MaterialX plugin library. The materials these
  # plugins author are MaterialX networks, so an OpenUSD without it is not
  # usable: its Sdr registry would not know the MaterialX node definitions.
  if(NOT TARGET usdMtlx)
    message(FATAL_ERROR
      "The OpenUSD found in ${pxr_DIR} was built without MaterialX support "
      "(no usdMtlx library). These plugins author MaterialX material networks "
      "and need an OpenUSD built with MaterialX (build_usd.py --materialx, "
      "PXR_ENABLE_MATERIALX_SUPPORT=ON). Point pxr_DIR at such a build.")
  endif()
endmacro()

# Compiler options for code that includes OpenUSD headers (keeps their /W4
# warnings out of the log).
set(USD_SCENE_IMPORT_PXR_MSVC_QUIET /wd4244 /wd4267 /wd4305 /wd4100 /wd4127 /wd4996 /wd4003)

# The OpenUSD install folder (where pxrConfig.cmake is).
function(usd_scene_import_pxr_root out_var)
  set(_root "${pxr_DIR}")
  if(NOT _root)
    set(_root "${PXR_CMAKE_DIR}")
  endif()
  set(${out_var} "${_root}" PARENT_SCOPE)
endfunction()

# The folder with OpenUSD's Python package (pxr/).
function(usd_scene_import_pxr_python_dir out_var)
  usd_scene_import_pxr_root(_root)
  set(_found "${USD_SCENE_IMPORT_PXR_PYTHON_DIR}")
  if(NOT _found)
    file(GLOB _candidates
      "${_root}/lib/python"
      "${_root}/lib/python*/site-packages"
      "${_root}/lib/python*/dist-packages")
    foreach(_c ${_candidates})
      if(NOT _found AND EXISTS "${_c}/pxr/__init__.py")
        set(_found "${_c}")
      endif()
    endforeach()
  endif()
  if(NOT _found)
    message(WARNING "usd-scene-import: OpenUSD's Python package (pxr) was not found under "
                    "${_root}/lib; the Python tests will fail to import it. "
                    "Set USD_SCENE_IMPORT_PXR_PYTHON_DIR.")
    set(_found "${_root}/lib/python")
  endif()
  set(${out_var} "${_found}" PARENT_SCOPE)
endfunction()

# ENVIRONMENT_MODIFICATION entries a test needs to load the OpenUSD this
# project was built against: its bin and lib folders, the folders of the
# shared libraries it depends on, Python, and the plugin folders given. An
# older OpenUSD earlier on PATH would give "entry point not found", so these
# come first. Needs CMake 3.22 (ENVIRONMENT_MODIFICATION).
#   usd_scene_import_test_environment(<out_var> [PLUGIN_DIRS dir...])
function(usd_scene_import_test_environment out_var)
  cmake_parse_arguments(ARG "" "" "PLUGIN_DIRS" ${ARGN})
  usd_scene_import_pxr_root(_root)
  usd_scene_import_pxr_python_dir(_pxr_python)

  set(_dirs "${_root}/bin" "${_root}/lib" ${USD_SCENE_IMPORT_RUNTIME_DIRS})
  # Folders of the imported shared libraries OpenUSD depends on.
  foreach(_t TBB::tbb MaterialXCore OpenSubdiv::osdCPU OpenSubdiv::osdCPU_static
             OpenColorIO::OpenColorIO)
    if(TARGET ${_t})
      get_target_property(_type ${_t} TYPE)
      if(_type STREQUAL "SHARED_LIBRARY")
        list(APPEND _dirs "$<TARGET_FILE_DIR:${_t}>")
      endif()
    endif()
  endforeach()
  if(Python3_EXECUTABLE)
    get_filename_component(_python_dir "${Python3_EXECUTABLE}" DIRECTORY)
    list(APPEND _dirs "${_python_dir}")
  endif()
  if(USD_SCENE_IMPORT_PYTHON)
    get_filename_component(_python_dir "${USD_SCENE_IMPORT_PYTHON}" DIRECTORY)
    list(APPEND _dirs "${_python_dir}")
  endif()
  # The zlib the io library links (found by the library's CMakeLists.txt).
  usd_scene_import_zlib_runtime_dir(_zlib_dir)
  if(_zlib_dir)
    list(APPEND _dirs "${_zlib_dir}")
  endif()

  if(WIN32)
    set(_path_var "PATH")
  elseif(APPLE)
    set(_path_var "DYLD_LIBRARY_PATH")
  else()
    set(_path_var "LD_LIBRARY_PATH")
  endif()

  set(_env
    "PYTHONPATH=path_list_prepend:${_pxr_python}"
    "PXR_PLUGINPATH_NAME=unset:"
    "PYTHONDONTWRITEBYTECODE=set:1"
    "USD_SCENE_IMPORT_USD_BIN=set:${_root}/bin")
  foreach(_p ${ARG_PLUGIN_DIRS})
    list(APPEND _env "PXR_PLUGINPATH_NAME=path_list_append:${_p}")
  endforeach()
  # On Windows, OpenUSD's Python modules load DLLs only from
  # PXR_USD_WINDOWS_DLL_PATH when it is set (else from every PATH entry, where
  # an unrelated copy of a DLL can break the import).
  list(APPEND _env "PXR_USD_WINDOWS_DLL_PATH=unset:")
  foreach(_d ${_dirs})
    list(APPEND _env "${_path_var}=path_list_prepend:${_d}")
    list(APPEND _env "PXR_USD_WINDOWS_DLL_PATH=path_list_append:${_d}")
  endforeach()
  set(${out_var} "${_env}" PARENT_SCOPE)
endfunction()

# Registers every tests/<dir>/test_*.py as a CTest test run with the Python
# that imports OpenUSD (USD_SCENE_IMPORT_PYTHON, default: the Python OpenUSD
# was built for). The shared helper module is on PYTHONPATH.
#   usd_scene_import_add_python_tests(PREFIX p TESTS_DIR dir DATA_DIR dir
#       PLUGIN_DIRS dir... [ENVIRONMENT VAR=value ...])
function(usd_scene_import_add_python_tests)
  cmake_parse_arguments(ARG "" "PREFIX;TESTS_DIR;DATA_DIR" "PLUGIN_DIRS;ENVIRONMENT" ${ARGN})
  if(CMAKE_VERSION VERSION_LESS 3.22)
    message(WARNING "usd-scene-import: the Python tests need CMake 3.22 or newer; not registered")
    return()
  endif()
  if(NOT USD_SCENE_IMPORT_PYTHON)
    message(WARNING "usd-scene-import: no Python that imports OpenUSD found; "
                    "set USD_SCENE_IMPORT_PYTHON. The Python tests are not registered.")
    return()
  endif()
  usd_scene_import_test_environment(_env PLUGIN_DIRS ${ARG_PLUGIN_DIRS})
  set(_helpers "${USD_SCENE_IMPORT_CORE_DIR}/tests/python")
  list(APPEND _env "PYTHONPATH=path_list_prepend:${_helpers}"
                   "USD_SCENE_IMPORT_TEST_DATA=set:${ARG_DATA_DIR}")
  foreach(_e ${ARG_ENVIRONMENT})
    list(APPEND _env "${_e}")
  endforeach()
  file(GLOB _tests CONFIGURE_DEPENDS "${ARG_TESTS_DIR}/test_*.py")
  foreach(_test ${_tests})
    get_filename_component(_name "${_test}" NAME_WE)
    add_test(NAME ${ARG_PREFIX}${_name}
      COMMAND "${USD_SCENE_IMPORT_PYTHON}" -B "${_test}" -v
      WORKING_DIRECTORY "${ARG_TESTS_DIR}")
    set_tests_properties(${ARG_PREFIX}${_name} PROPERTIES ENVIRONMENT_MODIFICATION "${_env}")
  endforeach()
endfunction()

# Adds an SdfFileFormat plugin library with its plugInfo.json, generated at
# build time from `template` (the placeholders @PLUG_INFO_LIBRARY_PATH@ and
# @PLUG_INFO_ROOT@ are filled in), for the build tree and for install.
# Install layout, as OpenUSD's own plugins:
#   <prefix>/plugin/usd/<name>.dll|.so|.dylib
#   <prefix>/plugin/usd/<name>/resources/plugInfo.json
# Set PXR_PLUGINPATH_NAME to <prefix>/plugin/usd/<name>/resources. Sets
# <out_dir_var> to the build tree's resources folder.
#   usd_scene_import_add_file_format_plugin(<target> <template> <out_dir_var>)
function(usd_scene_import_add_file_format_plugin name template out_dir_var)
  set_target_properties(${name} PROPERTIES PREFIX "")
  if(MSVC)
    target_compile_options(${name} PRIVATE ${USD_SCENE_IMPORT_PXR_MSVC_QUIET})
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${template}")
  file(READ "${template}" _plug_info)

  # Build tree: absolute library path, one file per configuration.
  string(REPLACE "@PLUG_INFO_LIBRARY_PATH@" "$<TARGET_FILE:${name}>" _plug_build "${_plug_info}")
  string(REPLACE "@PLUG_INFO_ROOT@" "." _plug_build "${_plug_build}")
  set(_dir "${CMAKE_BINARY_DIR}/plugin/$<CONFIG>/${name}/resources")
  file(GENERATE OUTPUT "${_dir}/plugInfo.json" CONTENT "${_plug_build}")
  set(${out_dir_var} "${_dir}" PARENT_SCOPE)

  # Install tree: the library is one folder up from resources/.
  install(TARGETS ${name} RUNTIME DESTINATION plugin/usd LIBRARY DESTINATION plugin/usd)
  string(REPLACE "@PLUG_INFO_LIBRARY_PATH@" "../$<TARGET_FILE_NAME:${name}>" _plug_install
         "${_plug_info}")
  string(REPLACE "@PLUG_INFO_ROOT@" ".." _plug_install "${_plug_install}")
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/install/$<CONFIG>/${name}/plugInfo.json"
       CONTENT "${_plug_install}")
  install(FILES "${CMAKE_BINARY_DIR}/install/$<CONFIG>/${name}/plugInfo.json"
          DESTINATION plugin/usd/${name}/resources)
endfunction()

# The folder with the shared library of the zlib the io library links, for
# tests on Windows; empty when there is none. The library's CMakeLists.txt
# finds zlib and caches the folder, so this works from any directory.
function(usd_scene_import_zlib_runtime_dir out_var)
  set(${out_var} "${USD_SCENE_IMPORT_ZLIB_RUNTIME_DIR}" PARENT_SCOPE)
endfunction()
