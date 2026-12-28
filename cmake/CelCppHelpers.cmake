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

# Helper macros/functions for defining cel-cpp component libraries and tests.

function(cel_cpp_cc_library)
  cmake_parse_arguments(
    ARG
    "INTERFACE;TESTONLY"
    "NAME"
    "SRCS;DEPS;PRIVATE_DEPS;DEFINES;COPTS"
    ${ARGN}
  )

  if(NOT ARG_NAME)
    message(FATAL_ERROR "cel_cpp_cc_library: NAME is required.")
  endif()

  set(_target "cel_cpp_${ARG_NAME}")

  if(ARG_INTERFACE)
    add_library("${_target}" INTERFACE)
    add_library("cel_cpp::${ARG_NAME}" ALIAS "${_target}")
    set_target_properties("${_target}" PROPERTIES EXPORT_NAME "${ARG_NAME}")
    target_compile_features("${_target}" INTERFACE cxx_std_17)
    target_include_directories(
      "${_target}"
      INTERFACE
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}>
        $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/gen>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    )
    if(ARG_DEFINES)
      target_compile_definitions("${_target}" INTERFACE ${ARG_DEFINES})
    endif()
    if(ARG_DEPS)
      target_link_libraries("${_target}" INTERFACE ${ARG_DEPS})
    endif()
  else()
    add_library("${_target}" ${ARG_SRCS})
    add_library("cel_cpp::${ARG_NAME}" ALIAS "${_target}")
    set_target_properties("${_target}" PROPERTIES EXPORT_NAME "${ARG_NAME}")
    target_compile_features("${_target}" PUBLIC cxx_std_17)
    target_include_directories(
      "${_target}"
      PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}>
        $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/gen>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    )
    if(CEL_CPP_DEFAULT_COPTS)
      target_compile_options("${_target}" PRIVATE ${CEL_CPP_DEFAULT_COPTS})
    endif()
    if(ARG_COPTS)
      target_compile_options("${_target}" PRIVATE ${ARG_COPTS})
    endif()
    if(ARG_DEFINES)
      target_compile_definitions("${_target}" PRIVATE ${ARG_DEFINES})
    endif()
    if(ARG_DEPS)
      target_link_libraries("${_target}" PUBLIC ${ARG_DEPS})
    endif()
    if(ARG_PRIVATE_DEPS)
      target_link_libraries("${_target}" PRIVATE ${ARG_PRIVATE_DEPS})
    endif()
  endif()

  if(CEL_CPP_ENABLE_INSTALL AND NOT ARG_TESTONLY)
    install(
      TARGETS "${_target}"
      EXPORT cel_cppTargets
      ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
      LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
      RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    )
  endif()
endfunction()

function(cel_cpp_cc_test)
  cmake_parse_arguments(
    ARG
    ""
    "NAME"
    "SRCS;DEPS;DEFINES"
    ${ARGN}
  )

  if(NOT ARG_NAME OR NOT ARG_SRCS)
    message(FATAL_ERROR "cel_cpp_cc_test: NAME and SRCS are required.")
  endif()

  set(_target "cel_cpp_${ARG_NAME}")
  add_executable("${_target}" ${ARG_SRCS})
  target_compile_features("${_target}" PRIVATE cxx_std_17)
  target_include_directories(
    "${_target}"
    PRIVATE
      "${PROJECT_SOURCE_DIR}"
      "${PROJECT_BINARY_DIR}/gen"
  )
  if(CEL_CPP_DEFAULT_COPTS)
    target_compile_options("${_target}" PRIVATE ${CEL_CPP_DEFAULT_COPTS})
  endif()
  if(ARG_DEFINES)
    target_compile_definitions("${_target}" PRIVATE ${ARG_DEFINES})
  endif()
  target_link_libraries("${_target}" PRIVATE ${ARG_DEPS} cel_cpp::cel_cpp cel_cpp::testing)

  add_test(NAME "${_target}" COMMAND "${_target}")
endfunction()
