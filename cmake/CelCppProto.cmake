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

# Helpers for generating C++ protobuf code and embedded FileDescriptorSet
# textual headers via protoc (modeled after google-cloud-cpp/cmake/CompileProtos.cmake).

# cel_cpp_generate_protos(
#   TARGET <target_name>
#   EXPORT_NAME <export_name>
#   OUT_DIR <output_root_dir>
#   IMPORT_DIRS <dir1> [<dir2> ...]
#   PROTOS <rel_proto1> [<rel_proto2> ...]
# )
#
# Compiles each proto relative to the first matching IMPORT_DIR, generating
# <OUT_DIR>/<rel_dir>/<stem>.pb.{h,cc} and defining library <TARGET> with alias
# cel_cpp::<EXPORT_NAME>.
function(cel_cpp_generate_protos)
  cmake_parse_arguments(
    ARG
    ""
    "TARGET;EXPORT_NAME;OUT_DIR"
    "IMPORT_DIRS;PROTOS"
    ${ARGN}
  )

  if(NOT ARG_TARGET OR NOT ARG_OUT_DIR OR NOT ARG_PROTOS)
    message(FATAL_ERROR "cel_cpp_generate_protos: TARGET, OUT_DIR, and PROTOS are required.")
  endif()
  if(NOT ARG_EXPORT_NAME)
    set(ARG_EXPORT_NAME "${ARG_TARGET}")
  endif()

  set(_proto_path_args "")
  foreach(_dir IN LISTS ARG_IMPORT_DIRS)
    get_filename_component(_abs_dir "${_dir}" ABSOLUTE)
    list(APPEND _proto_path_args "-I${_abs_dir}")
  endforeach()

  set(_generated_srcs "")
  set(_generated_hdrs "")

  foreach(_rel_proto IN LISTS ARG_PROTOS)
    set(_abs_proto "")
    foreach(_dir IN LISTS ARG_IMPORT_DIRS)
      if(EXISTS "${_dir}/${_rel_proto}")
        get_filename_component(_abs_proto "${_dir}/${_rel_proto}" ABSOLUTE)
        break()
      endif()
    endforeach()
    if(NOT _abs_proto)
      message(FATAL_ERROR "cel_cpp_generate_protos: Could not find '${_rel_proto}' in ${ARG_IMPORT_DIRS}")
    endif()

    get_filename_component(_rel_dir "${_rel_proto}" DIRECTORY)
    get_filename_component(_stem "${_rel_proto}" NAME_WE)

    set(_out_subdir "${ARG_OUT_DIR}")
    if(_rel_dir)
      set(_out_subdir "${ARG_OUT_DIR}/${_rel_dir}")
    endif()
    set(_pb_cc "${_out_subdir}/${_stem}.pb.cc")
    set(_pb_h "${_out_subdir}/${_stem}.pb.h")

    add_custom_command(
      OUTPUT "${_pb_cc}" "${_pb_h}"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${ARG_OUT_DIR}"
      COMMAND
        "${_CEL_CPP_PROTOC_EXECUTABLE}"
        "--cpp_out=${ARG_OUT_DIR}"
        ${_proto_path_args}
        "${_abs_proto}"
      DEPENDS "${_abs_proto}" ${_CEL_CPP_PROTOC_TARGET}
      COMMENT "Generating C++ protobuf code for ${_rel_proto}"
      VERBATIM
    )

    list(APPEND _generated_srcs "${_pb_cc}")
    list(APPEND _generated_hdrs "${_pb_h}")
  endforeach()

  add_library("${ARG_TARGET}" ${_generated_srcs} ${_generated_hdrs})
  add_library("cel_cpp::${ARG_EXPORT_NAME}" ALIAS "${ARG_TARGET}")
  set_target_properties("${ARG_TARGET}" PROPERTIES EXPORT_NAME "${ARG_EXPORT_NAME}")

  target_compile_features("${ARG_TARGET}" PUBLIC cxx_std_17)
  if(CEL_CPP_DEFAULT_COPTS)
    target_compile_options("${ARG_TARGET}" PRIVATE ${CEL_CPP_DEFAULT_COPTS})
  endif()

  target_include_directories(
    "${ARG_TARGET}"
    PUBLIC
      $<BUILD_INTERFACE:${ARG_OUT_DIR}>
      $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
  )
  target_link_libraries("${ARG_TARGET}" PUBLIC protobuf::libprotobuf)

  if(CEL_CPP_ENABLE_INSTALL)
    install(
      TARGETS "${ARG_TARGET}"
      EXPORT cel_cppTargets
      ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
      LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
      RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    )
  endif()
endfunction()

# cel_cpp_embed_descriptor_set(
#   OUT_INC <path/to/output.inc>
#   IMPORT_DIRS <dir1> [<dir2> ...]
#   PROTOS <rel_proto1> [<rel_proto2> ...]
# )
#
# Runs `protoc --include_imports --descriptor_set_out=...` and converts the
# serialized FileDescriptorSet into a C++ hex-byte textual header (.inc) using
# cmake/EmbedBinary.cmake (portable replacement for bazel/cel_cc_embed.cc).
function(cel_cpp_embed_descriptor_set)
  cmake_parse_arguments(
    ARG
    ""
    "OUT_INC"
    "IMPORT_DIRS;PROTOS"
    ${ARGN}
  )

  if(NOT ARG_OUT_INC OR NOT ARG_PROTOS)
    message(FATAL_ERROR "cel_cpp_embed_descriptor_set: OUT_INC and PROTOS are required.")
  endif()

  get_filename_component(_out_dir "${ARG_OUT_INC}" DIRECTORY)
  set(_binarypb "${ARG_OUT_INC}.binarypb")

  set(_proto_path_args "")
  foreach(_dir IN LISTS ARG_IMPORT_DIRS)
    get_filename_component(_abs_dir "${_dir}" ABSOLUTE)
    list(APPEND _proto_path_args "-I${_abs_dir}")
  endforeach()

  set(_abs_protos "")
  foreach(_rel_proto IN LISTS ARG_PROTOS)
    set(_found "")
    foreach(_dir IN LISTS ARG_IMPORT_DIRS)
      if(EXISTS "${_dir}/${_rel_proto}")
        get_filename_component(_found "${_dir}/${_rel_proto}" ABSOLUTE)
        break()
      endif()
    endforeach()
    if(NOT _found)
      message(FATAL_ERROR "cel_cpp_embed_descriptor_set: Could not find '${_rel_proto}' in ${ARG_IMPORT_DIRS}")
    endif()
    list(APPEND _abs_protos "${_found}")
  endforeach()

  add_custom_command(
    OUTPUT "${_binarypb}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_out_dir}"
    COMMAND
      "${_CEL_CPP_PROTOC_EXECUTABLE}"
      --include_imports
      "--descriptor_set_out=${_binarypb}"
      ${_proto_path_args}
      ${_abs_protos}
    DEPENDS ${_abs_protos} ${_CEL_CPP_PROTOC_TARGET}
    COMMENT "Generating protobuf FileDescriptorSet ${_binarypb}"
    VERBATIM
  )

  add_custom_command(
    OUTPUT "${ARG_OUT_INC}"
    COMMAND
      "${CMAKE_COMMAND}"
      "-DIN=${_binarypb}"
      "-DOUT=${ARG_OUT_INC}"
      -P "${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake"
    DEPENDS "${_binarypb}" "${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake"
    COMMENT "Embedding FileDescriptorSet into ${ARG_OUT_INC}"
    VERBATIM
  )
endfunction()
