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

load("@rules_cc//cc:cc_test.bzl", "cc_test")

package(default_visibility = ["//visibility:private"])

_COMPAT_DEPS = [
    "//checker:validation_result",
    "//common:ast",
    "//common:decl",
    "//common:minimal_descriptor_pool",
    "//common:type",
    "//common:value",
    "//compiler",
    "//compiler:compiler_factory",
    "//compiler:standard_library",
    "//runtime",
    "//runtime:activation",
    "//runtime:runtime_builder",
    "//runtime:runtime_options",
    "//runtime:standard_runtime_builder_factory",
    "//validator:ast_depth_validator",
    "@com_google_absl//absl/status:status_matchers",
    "@com_google_absl//absl/status:statusor",
    "@com_google_googletest//:gtest_main",
    "@com_google_protobuf//:protobuf",
]

cc_test(
    name = "legacy_compat_test",
    srcs = ["compat_test.cc"],
    deps = _COMPAT_DEPS,
)

cc_test(
    name = "incremental_compat_test",
    srcs = ["compat_test.cc"],
    local_defines = ["CEL_CPP_COMPAT_USE_NEW_INCLUDES"],
    deps = _COMPAT_DEPS,
)
