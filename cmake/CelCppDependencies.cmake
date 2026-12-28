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

# Resolves cel-cpp's external dependencies:
#   - Threads (POSIX pthreads)
#   - GTest (when CEL_CPP_BUILD_TESTING=ON; resolved before Abseil so fetched
#     Abseil can build absl::status_matchers against the same GTest)
#   - Abseil (>= 20260526.0, required for absl::status_macros & absl::status_builder)
#   - Protobuf (>= 35.1, with matching protoc and well-known proto include dir)
#   - RE2 (>= 2025-11-05, Abseil-backed)
#   - cel-spec (proto definitions only; local dir via CEL_CPP_CEL_SPEC_DIR or
#     pinned FetchContent tarball)

include(FetchContent)

if(UNIX)
  set(THREADS_PREFER_PTHREAD_FLAG ON)
  find_package(Threads REQUIRED)
endif()

# Pinned dependency archives synchronized with MODULE.bazel.
set(_CEL_CPP_ABSL_VERSION "20260526.0")
set(
  _CEL_CPP_ABSL_URL
  "https://github.com/abseil/abseil-cpp/releases/download/${_CEL_CPP_ABSL_VERSION}/abseil-cpp-${_CEL_CPP_ABSL_VERSION}.tar.gz"
)
set(
  _CEL_CPP_ABSL_SHA256
  "6e1aee535473414164bf83e4ebc40240dec71a4701f8a642d906e95bea1aea0c"
)

set(_CEL_CPP_PROTOBUF_VERSION "35.1")
set(
  _CEL_CPP_PROTOBUF_URL
  "https://github.com/protocolbuffers/protobuf/releases/download/v${_CEL_CPP_PROTOBUF_VERSION}/protobuf-${_CEL_CPP_PROTOBUF_VERSION}.tar.gz"
)
set(
  _CEL_CPP_PROTOBUF_SHA256
  "f0b6838e7522a8da96126d487068c959bc624926368f3024ac8fd03abd0a1ac4"
)

set(_CEL_CPP_RE2_VERSION "2025-11-05")
set(
  _CEL_CPP_RE2_URL
  "https://github.com/google/re2/releases/download/${_CEL_CPP_RE2_VERSION}/re2-${_CEL_CPP_RE2_VERSION}.tar.gz"
)
set(
  _CEL_CPP_RE2_SHA256
  "87f6029d2f6de8aa023654240a03ada90e876ce9a4676e258dd01ea4c26ffd67"
)

set(_CEL_CPP_GTEST_VERSION "1.17.0")
set(
  _CEL_CPP_GTEST_URL
  "https://github.com/google/googletest/releases/download/v${_CEL_CPP_GTEST_VERSION}/googletest-${_CEL_CPP_GTEST_VERSION}.tar.gz"
)
set(
  _CEL_CPP_GTEST_SHA256
  "65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c"
)

set(_CEL_CPP_CEL_SPEC_COMMIT "6dccde40b346f89761ddb890abc6ca503a453134")
set(
  _CEL_CPP_CEL_SPEC_URL
  "https://github.com/cel-expr/cel-spec/archive/${_CEL_CPP_CEL_SPEC_COMMIT}.tar.gz"
)
set(
  _CEL_CPP_CEL_SPEC_SHA256
  "9e2f981c7189cc97566fa89a63002cd34e74c32678303a7242710e3e1a77c63c"
)

# Resolve effective provider for a dependency, validating allowed values.
function(_cel_cpp_resolve_provider out_var override_var)
  if(NOT "${${override_var}}" STREQUAL "")
    set(_val "${${override_var}}")
  else()
    set(_val "${CEL_CPP_DEPENDENCY_PROVIDER}")
  endif()
  string(TOUPPER "${_val}" _val)
  if(NOT _val MATCHES "^(AUTO|PACKAGE|FETCH)$")
    message(
      FATAL_ERROR
      "Invalid dependency provider '${_val}' for ${override_var} "
      "(expected AUTO, PACKAGE, or FETCH)."
    )
  endif()
  set(${out_var} "${_val}" PARENT_SCOPE)
endfunction()

_cel_cpp_resolve_provider(_cel_cpp_absl_provider CEL_CPP_ABSL_PROVIDER)
_cel_cpp_resolve_provider(_cel_cpp_protobuf_provider CEL_CPP_PROTOBUF_PROVIDER)
_cel_cpp_resolve_provider(_cel_cpp_re2_provider CEL_CPP_RE2_PROVIDER)
_cel_cpp_resolve_provider(_cel_cpp_gtest_provider CEL_CPP_GTEST_PROVIDER)

set(_CEL_CPP_FETCHED_CPP_DEPS "")
set(_CEL_CPP_ABSL_WAS_FETCHED OFF)
set(_CEL_CPP_PROTOBUF_WAS_FETCHED OFF)

# ------------------------------------------------------------------------------
# 1. GoogleTest (only when CEL_CPP_BUILD_TESTING=ON; before Abseil)
# ------------------------------------------------------------------------------

set(_cel_cpp_gtest_was_fetched OFF)
if(CEL_CPP_BUILD_TESTING AND NOT TARGET GTest::gmock_main)
  if(_cel_cpp_gtest_provider STREQUAL "PACKAGE")
    find_package(GTest CONFIG REQUIRED)
  elseif(_cel_cpp_gtest_provider STREQUAL "AUTO")
    find_package(GTest 1.14 CONFIG QUIET)
    if(NOT TARGET GTest::gmock_main)
      message(
        STATUS
        "cel-cpp: Installed GTest (>= 1.14 CONFIG) not found; fetching googletest v${_CEL_CPP_GTEST_VERSION}"
      )
      set(_cel_cpp_fetch_gtest ON)
    endif()
  else()
    set(_cel_cpp_fetch_gtest ON)
  endif()

  if(_cel_cpp_fetch_gtest)
    set(INSTALL_GTEST OFF CACHE BOOL "Disable GTest installation" FORCE)
    set(BUILD_GMOCK ON CACHE BOOL "Build GMock" FORCE)
    FetchContent_Declare(
      googletest
      URL "${_CEL_CPP_GTEST_URL}"
      URL_HASH "SHA256=${_CEL_CPP_GTEST_SHA256}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(googletest)
    set(_cel_cpp_gtest_was_fetched ON)
  endif()
  unset(_cel_cpp_fetch_gtest)
endif()

# ------------------------------------------------------------------------------
# 2. Abseil (>= 20260526.0, requires absl::status_macros & absl::status_builder)
# ------------------------------------------------------------------------------

if(NOT TARGET absl::status_macros)
  set(_cel_cpp_fetch_absl OFF)
  if(_cel_cpp_absl_provider STREQUAL "PACKAGE")
    find_package(absl CONFIG REQUIRED)
    if(NOT TARGET absl::status_macros OR NOT TARGET absl::status_builder)
      message(
        FATAL_ERROR
        "Installed Abseil (${absl_VERSION}) is too old for cel-cpp: "
        "absl::status_macros and absl::status_builder (Abseil >= ${_CEL_CPP_ABSL_VERSION}) are required."
      )
    endif()
  elseif(_cel_cpp_absl_provider STREQUAL "AUTO")
    find_package(absl CONFIG QUIET)
    if(NOT TARGET absl::status_macros OR NOT TARGET absl::status_builder)
      message(
        STATUS
        "cel-cpp: Compatible installed Abseil (>= ${_CEL_CPP_ABSL_VERSION}) not found; "
        "fetching abseil-cpp ${_CEL_CPP_ABSL_VERSION}"
      )
      set(_cel_cpp_fetch_absl ON)
    elseif(CEL_CPP_BUILD_TESTING AND NOT TARGET absl::status_matchers)
      message(
        STATUS
        "cel-cpp: Installed Abseil lacks absl::status_matchers test helper; "
        "fetching abseil-cpp ${_CEL_CPP_ABSL_VERSION} with ABSL_BUILD_TEST_HELPERS=ON"
      )
      set(_cel_cpp_fetch_absl ON)
    endif()
  else()
    set(_cel_cpp_fetch_absl ON)
  endif()

  if(_cel_cpp_fetch_absl)
    set(ABSL_PROPAGATE_CXX_STD ON CACHE BOOL "" FORCE)
    set(ABSL_BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(ABSL_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    if(CEL_CPP_BUILD_TESTING)
      set(ABSL_BUILD_TEST_HELPERS ON CACHE BOOL "" FORCE)
      set(ABSL_USE_EXTERNAL_GOOGLETEST ON CACHE BOOL "" FORCE)
      if(_cel_cpp_gtest_was_fetched)
        set(ABSL_FIND_GOOGLETEST OFF CACHE BOOL "" FORCE)
      else()
        set(ABSL_FIND_GOOGLETEST ON CACHE BOOL "" FORCE)
      endif()
    endif()
    FetchContent_Declare(
      absl
      URL "${_CEL_CPP_ABSL_URL}"
      URL_HASH "SHA256=${_CEL_CPP_ABSL_SHA256}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(absl)
    set(_CEL_CPP_ABSL_WAS_FETCHED ON)
    list(APPEND _CEL_CPP_FETCHED_CPP_DEPS "absl")
  endif()
  unset(_cel_cpp_fetch_absl)
endif()

if(CEL_CPP_BUILD_TESTING AND NOT TARGET absl::status_matchers)
  message(
    FATAL_ERROR
    "CEL_CPP_BUILD_TESTING=ON requires absl::status_matchers, which was not "
    "exported by the installed Abseil package. Either rebuild Abseil with "
    "-DABSL_BUILD_TEST_HELPERS=ON, disable tests (-DCEL_CPP_BUILD_TESTING=OFF), "
    "or use -DCEL_CPP_DEPENDENCY_PROVIDER=FETCH."
  )
endif()

# ------------------------------------------------------------------------------
# 3. Protobuf (>= 35.1, with matching protoc)
# ------------------------------------------------------------------------------

if(NOT TARGET protobuf::libprotobuf)
  set(_cel_cpp_fetch_protobuf OFF)
  if(_cel_cpp_protobuf_provider STREQUAL "PACKAGE")
    find_package(Protobuf CONFIG REQUIRED)
  elseif(_cel_cpp_protobuf_provider STREQUAL "AUTO")
    # Keep ABI consistent: if Abseil was fetched from source, also build
    # Protobuf against that same fetched Abseil unless explicitly overridden.
    if(_CEL_CPP_ABSL_WAS_FETCHED AND "${CEL_CPP_PROTOBUF_PROVIDER}" STREQUAL "")
      message(
        STATUS
        "cel-cpp: Abseil was fetched from source; fetching protobuf v${_CEL_CPP_PROTOBUF_VERSION} for ABI consistency"
      )
      set(_cel_cpp_fetch_protobuf ON)
    else()
      find_package(Protobuf CONFIG QUIET)
      if(NOT TARGET protobuf::libprotobuf)
        message(
          STATUS
          "cel-cpp: Installed Protobuf CONFIG package not found; fetching protobuf v${_CEL_CPP_PROTOBUF_VERSION}"
        )
        set(_cel_cpp_fetch_protobuf ON)
      elseif(DEFINED Protobuf_VERSION AND Protobuf_VERSION VERSION_LESS "30.0")
        message(
          STATUS
          "cel-cpp: Installed Protobuf (${Protobuf_VERSION}) is too old; fetching protobuf v${_CEL_CPP_PROTOBUF_VERSION}"
        )
        set(_cel_cpp_fetch_protobuf ON)
      endif()
    endif()
  else()
    set(_cel_cpp_fetch_protobuf ON)
  endif()

  if(_cel_cpp_fetch_protobuf)
    set(protobuf_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(protobuf_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(protobuf_BUILD_CONFORMANCE OFF CACHE BOOL "" FORCE)
    set(protobuf_WITH_ZLIB OFF CACHE BOOL "" FORCE)
    set(protobuf_INSTALL OFF CACHE BOOL "" FORCE)
    set(protobuf_LOCAL_DEPENDENCIES_ONLY ON CACHE BOOL "" FORCE)
    set(protobuf_BUILD_PROTOC_BINARIES ON CACHE BOOL "" FORCE)
    if(BUILD_SHARED_LIBS)
      set(protobuf_BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
    endif()
    FetchContent_Declare(
      protobuf
      URL "${_CEL_CPP_PROTOBUF_URL}"
      URL_HASH "SHA256=${_CEL_CPP_PROTOBUF_SHA256}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(protobuf)
    set(_CEL_CPP_PROTOBUF_WAS_FETCHED ON)
    list(APPEND _CEL_CPP_FETCHED_CPP_DEPS "Protobuf")
  endif()
  unset(_cel_cpp_fetch_protobuf)
endif()

# Resolve protoc executable (modeled after grpc/cmake/protobuf.cmake).
if(CEL_CPP_PROTOC_EXECUTABLE)
  set(_CEL_CPP_PROTOC_EXECUTABLE "${CEL_CPP_PROTOC_EXECUTABLE}")
  set(_CEL_CPP_PROTOC_TARGET "")
elseif(TARGET protobuf::protoc AND NOT CMAKE_CROSSCOMPILING)
  set(_CEL_CPP_PROTOC_EXECUTABLE "$<TARGET_FILE:protobuf::protoc>")
  set(_CEL_CPP_PROTOC_TARGET protobuf::protoc)
elseif(TARGET protoc AND NOT CMAKE_CROSSCOMPILING)
  set(_CEL_CPP_PROTOC_EXECUTABLE "$<TARGET_FILE:protoc>")
  set(_CEL_CPP_PROTOC_TARGET protoc)
else()
  find_program(_CEL_CPP_FOUND_PROTOC NAMES protoc REQUIRED)
  set(_CEL_CPP_PROTOC_EXECUTABLE "${_CEL_CPP_FOUND_PROTOC}")
  set(_CEL_CPP_PROTOC_TARGET "")
endif()

# Resolve Protobuf well-known-types .proto include directory (containing
# google/protobuf/empty.proto, any.proto, duration.proto, etc.).
set(_CEL_CPP_PROTOBUF_WKT_INCLUDE_DIR "")
if(_CEL_CPP_PROTOBUF_WAS_FETCHED AND EXISTS "${protobuf_SOURCE_DIR}/src/google/protobuf/empty.proto")
  set(_CEL_CPP_PROTOBUF_WKT_INCLUDE_DIR "${protobuf_SOURCE_DIR}/src")
else()
  set(_cel_cpp_wkt_candidates "")
  if(TARGET protobuf::libprotobuf)
    get_target_property(_pb_inc protobuf::libprotobuf INTERFACE_INCLUDE_DIRECTORIES)
    if(_pb_inc)
      list(APPEND _cel_cpp_wkt_candidates ${_pb_inc})
    endif()
  endif()
  if(DEFINED Protobuf_INCLUDE_DIRS)
    list(APPEND _cel_cpp_wkt_candidates ${Protobuf_INCLUDE_DIRS})
  endif()
  foreach(_dir IN LISTS _cel_cpp_wkt_candidates)
    # Strip generator expressions such as $<INSTALL_INTERFACE:...> or $<BUILD_INTERFACE:...>
    if(_dir MATCHES "^\\$<BUILD_INTERFACE:(.*)>$")
      set(_dir "${CMAKE_MATCH_1}")
    endif()
    if(EXISTS "${_dir}/google/protobuf/empty.proto")
      set(_CEL_CPP_PROTOBUF_WKT_INCLUDE_DIR "${_dir}")
      break()
    endif()
  endforeach()
  unset(_cel_cpp_wkt_candidates)
endif()

if(NOT _CEL_CPP_PROTOBUF_WKT_INCLUDE_DIR)
  message(
    FATAL_ERROR
    "Could not locate Protobuf well-known .proto files (google/protobuf/empty.proto). "
    "Ensure Protobuf development headers/.proto files are installed."
  )
endif()

# ------------------------------------------------------------------------------
# 4. RE2 (>= 2025-11-05, Abseil-backed)
# ------------------------------------------------------------------------------

if(NOT TARGET re2::re2)
  set(_cel_cpp_fetch_re2 OFF)
  if(_cel_cpp_re2_provider STREQUAL "PACKAGE")
    find_package(re2 CONFIG REQUIRED)
  elseif(_cel_cpp_re2_provider STREQUAL "AUTO")
    if(_CEL_CPP_ABSL_WAS_FETCHED AND "${CEL_CPP_RE2_PROVIDER}" STREQUAL "")
      message(
        STATUS
        "cel-cpp: Abseil was fetched from source; fetching re2 ${_CEL_CPP_RE2_VERSION} for ABI consistency"
      )
      set(_cel_cpp_fetch_re2 ON)
    else()
      find_package(re2 CONFIG QUIET)
      if(NOT TARGET re2::re2)
        message(
          STATUS
          "cel-cpp: Installed re2 CONFIG package not found; fetching re2 ${_CEL_CPP_RE2_VERSION}"
        )
        set(_cel_cpp_fetch_re2 ON)
      endif()
    endif()
  else()
    set(_cel_cpp_fetch_re2 ON)
  endif()

  if(_cel_cpp_fetch_re2)
    set(RE2_BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(RE2_TEST OFF CACHE BOOL "" FORCE)
    set(RE2_BENCHMARK OFF CACHE BOOL "" FORCE)
    set(RE2_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
      re2
      URL "${_CEL_CPP_RE2_URL}"
      URL_HASH "SHA256=${_CEL_CPP_RE2_SHA256}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(re2)
    list(APPEND _CEL_CPP_FETCHED_CPP_DEPS "re2")
  endif()
  unset(_cel_cpp_fetch_re2)
endif()

# ------------------------------------------------------------------------------
# 5. cel-spec Proto Definitions (proto-only repo, no CMakeLists.txt)
# ------------------------------------------------------------------------------

if(CEL_CPP_CEL_SPEC_DIR)
  if(EXISTS "${CEL_CPP_CEL_SPEC_DIR}/proto/cel/expr/syntax.proto")
    set(_CEL_CPP_CEL_SPEC_PROTO_DIR "${CEL_CPP_CEL_SPEC_DIR}/proto")
  elseif(EXISTS "${CEL_CPP_CEL_SPEC_DIR}/cel/expr/syntax.proto")
    set(_CEL_CPP_CEL_SPEC_PROTO_DIR "${CEL_CPP_CEL_SPEC_DIR}")
  else()
    message(
      FATAL_ERROR
      "CEL_CPP_CEL_SPEC_DIR='${CEL_CPP_CEL_SPEC_DIR}' does not contain "
      "proto/cel/expr/syntax.proto or cel/expr/syntax.proto."
    )
  endif()
else()
  message(
    STATUS
    "cel-cpp: Fetching cel-spec proto definitions (${_CEL_CPP_CEL_SPEC_COMMIT})"
  )
  FetchContent_Declare(
    cel_spec
    URL "${_CEL_CPP_CEL_SPEC_URL}"
    URL_HASH "SHA256=${_CEL_CPP_CEL_SPEC_SHA256}"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_MakeAvailable(cel_spec)
  set(_CEL_CPP_CEL_SPEC_PROTO_DIR "${cel_spec_SOURCE_DIR}/proto")
endif()

# Track whether any exported C++ dependency was fetched via FetchContent.
if(_CEL_CPP_FETCHED_CPP_DEPS)
  set(_CEL_CPP_HAS_FETCHED_CPP_DEPS ON)
else()
  set(_CEL_CPP_HAS_FETCHED_CPP_DEPS OFF)
endif()
