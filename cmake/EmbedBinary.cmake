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

# Portable CMake script (`cmake -DIN=... -DOUT=... -P EmbedBinary.cmake`) that
# formats a binary file as comma-separated hex byte literals (0x.., 0x..,\n),
# matching bazel/cel_cc_embed.cc without requiring a host-compiled tool.

if(NOT DEFINED IN OR NOT DEFINED OUT)
  message(FATAL_ERROR "EmbedBinary.cmake requires -DIN=<input> and -DOUT=<output>")
endif()

file(READ "${IN}" _hex_data HEX)

if(_hex_data STREQUAL "")
  file(WRITE "${OUT}" "")
else()
  string(REGEX REPLACE "([0-9a-fA-F][0-9a-fA-F])" "0x\\1, " _formatted "${_hex_data}")
  # Replace trailing space with newline to match cel_cc_embed.cc.
  string(REGEX REPLACE " $" "\n" _formatted "${_formatted}")
  file(WRITE "${OUT}" "${_formatted}")
endif()
