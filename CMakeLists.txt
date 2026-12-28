# Copyright 2026 Google LLC
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     https://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

# https://github.com/google/oss-policies-info/blob/main/foundational-cxx-support-matrix.md
cmake_minimum_required(VERSION 3.22)

project(
  cel_cpp
  VERSION 0.17.0
  DESCRIPTION "Common Expression Language (CEL) C++ implementation"
  LANGUAGES CXX
)

include(CMakePackageConfigHelpers)
include(CTest)
include(GNUInstallDirs)

# ------------------------------------------------------------------------------
# Build Options
# ------------------------------------------------------------------------------

set(_cel_cpp_build_testing_default OFF)
if(PROJECT_IS_TOP_LEVEL AND BUILD_TESTING)
  set(_cel_cpp_build_testing_default ON)
endif()
option(
  CEL_CPP_BUILD_TESTING
  "Build and register cel-cpp unit tests with CTest"
  ${_cel_cpp_build_testing_default}
)
unset(_cel_cpp_build_testing_default)

set(
  CEL_CPP_DEPENDENCY_PROVIDER
  "AUTO"
  CACHE STRING
  "Default dependency provider for absl, Protobuf, re2, and GTest (AUTO, PACKAGE, or FETCH)"
)
set_property(
  CACHE CEL_CPP_DEPENDENCY_PROVIDER
  PROPERTY STRINGS AUTO PACKAGE FETCH
)

set(
  CEL_CPP_ABSL_PROVIDER
  ""
  CACHE STRING
  "Override dependency provider for absl (AUTO, PACKAGE, FETCH, or empty to inherit CEL_CPP_DEPENDENCY_PROVIDER)"
)
set(
  CEL_CPP_PROTOBUF_PROVIDER
  ""
  CACHE STRING
  "Override dependency provider for Protobuf (AUTO, PACKAGE, FETCH, or empty to inherit CEL_CPP_DEPENDENCY_PROVIDER)"
)
set(
  CEL_CPP_RE2_PROVIDER
  ""
  CACHE STRING
  "Override dependency provider for re2 (AUTO, PACKAGE, FETCH, or empty to inherit CEL_CPP_DEPENDENCY_PROVIDER)"
)
set(
  CEL_CPP_GTEST_PROVIDER
  ""
  CACHE STRING
  "Override dependency provider for GTest (AUTO, PACKAGE, FETCH, or empty to inherit CEL_CPP_DEPENDENCY_PROVIDER)"
)

set(
  CEL_CPP_CEL_SPEC_DIR
  ""
  CACHE PATH
  "Optional path to a local cel-spec repository checkout containing proto/cel/expr/*.proto"
)
set(
  CEL_CPP_PROTOC_EXECUTABLE
  ""
  CACHE FILEPATH
  "Optional explicit path to the protoc executable (must match the libprotobuf version)"
)

# ------------------------------------------------------------------------------
# Platform & Compiler Configuration (Linux / macOS)
# ------------------------------------------------------------------------------

if(MSVC)
  message(
    WARNING
    "Windows/MSVC CMake support is not yet implemented for cel-cpp; "
    "Linux and macOS are currently supported."
  )
endif()

if(BUILD_SHARED_LIBS)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

if(APPLE)
  set(CMAKE_MACOSX_RPATH ON)
endif()

set(CEL_CPP_DEFAULT_COPTS "")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
  list(APPEND CEL_CPP_DEFAULT_COPTS "-Wno-deprecated-declarations")
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  list(APPEND CEL_CPP_DEFAULT_COPTS "-fsized-deallocation")
elseif(APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang")
  list(APPEND CEL_CPP_DEFAULT_COPTS "-faligned-allocation")
endif()

# ------------------------------------------------------------------------------
# Dependencies & Helper Modules
# ------------------------------------------------------------------------------

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(CelCppDependencies)
include(CelCppProto)
include(CelCppHelpers)

# Determine installability after resolving dependencies: like tink-cc, package
# installation/export requires installed (PACKAGE) C++ dependencies so that
# exported cel_cppTargets.cmake never references unexported FetchContent targets.
set(_cel_cpp_enable_install_default OFF)
if(PROJECT_IS_TOP_LEVEL AND NOT _CEL_CPP_HAS_FETCHED_CPP_DEPS)
  set(_cel_cpp_enable_install_default ON)
endif()
option(
  CEL_CPP_ENABLE_INSTALL
  "Enable installation and CMake package export for cel-cpp (requires PACKAGE mode for absl, Protobuf, and re2)"
  ${_cel_cpp_enable_install_default}
)
unset(_cel_cpp_enable_install_default)

if(CEL_CPP_ENABLE_INSTALL AND _CEL_CPP_HAS_FETCHED_CPP_DEPS)
  message(
    FATAL_ERROR
    "CEL_CPP_ENABLE_INSTALL=ON requires absl, Protobuf, and re2 to be provided "
    "as installed packages (e.g., -DCEL_CPP_DEPENDENCY_PROVIDER=PACKAGE). "
    "One or more C++ dependencies were fetched via FetchContent: ${_CEL_CPP_FETCHED_CPP_DEPS}."
  )
endif()

# ------------------------------------------------------------------------------
# Core Library & Test Subdirectory
# ------------------------------------------------------------------------------

add_subdirectory(cel-cpp)

# ------------------------------------------------------------------------------
# Installation & CMake Package Config
# ------------------------------------------------------------------------------

if(CEL_CPP_ENABLE_INSTALL)
  set(_cel_cpp_cmake_install_dir "${CMAKE_INSTALL_LIBDIR}/cmake/cel_cpp")

  install(
    EXPORT cel_cppTargets
    FILE cel_cppTargets.cmake
    NAMESPACE cel_cpp::
    DESTINATION "${_cel_cpp_cmake_install_dir}"
  )

  configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/cel_cppConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/cel_cppConfig.cmake"
    INSTALL_DESTINATION "${_cel_cpp_cmake_install_dir}"
  )

  write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/cel_cppConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMajorVersion
  )

  install(
    FILES
      "${CMAKE_CURRENT_BINARY_DIR}/cel_cppConfig.cmake"
      "${CMAKE_CURRENT_BINARY_DIR}/cel_cppConfigVersion.cmake"
    DESTINATION "${_cel_cpp_cmake_install_dir}"
  )

  # Install canonical cel-cpp public & internal headers needed by consumers.
  install(
    DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/cel-cpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    FILES_MATCHING
      PATTERN "*.h"
      PATTERN "*_test.h" EXCLUDE
      PATTERN "testdata" EXCLUDE
      PATTERN "testing" EXCLUDE
      PATTERN "testutil" EXCLUDE
      PATTERN "env_yaml.h" EXCLUDE
      PATTERN "yaml_policy_parser.h" EXCLUDE
      PATTERN "decl_proto_v1alpha1.h" EXCLUDE
      PATTERN "extension_func_registrar.h" EXCLUDE
      PATTERN "antlr_parser.h" EXCLUDE
      PATTERN "runfiles.h" EXCLUDE
      PATTERN "flatbuffers_backed_impl.h" EXCLUDE
      PATTERN "test_util.h" EXCLUDE
      PATTERN "test_ast_helpers.h" EXCLUDE
      PATTERN "testing.h" EXCLUDE
      PATTERN "testing_*.h" EXCLUDE
      PATTERN "parse_text_proto.h" EXCLUDE
      PATTERN "equals_text_proto.h" EXCLUDE
      PATTERN "proto_matchers.h" EXCLUDE
      PATTERN "proto_file_util.h" EXCLUDE
      PATTERN "value_testing.h" EXCLUDE
      PATTERN "benchmark.h" EXCLUDE
  )

  # Install generated cel/expr/*.pb.h proto headers.
  install(
    DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/gen/cel"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    FILES_MATCHING
      PATTERN "*.pb.h"
  )
endif()
