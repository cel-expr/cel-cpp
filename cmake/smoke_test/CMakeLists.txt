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

# Standalone downstream consumer smoke test verifying `find_package(cel_cpp)`.
cmake_minimum_required(VERSION 3.22)

project(cel_cpp_smoke_test LANGUAGES CXX)

find_package(cel_cpp CONFIG REQUIRED)

add_executable(cel_cpp_smoke_test smoke_test.cc)
target_compile_features(cel_cpp_smoke_test PRIVATE cxx_std_17)
target_link_libraries(cel_cpp_smoke_test PRIVATE cel_cpp::cel_cpp)
