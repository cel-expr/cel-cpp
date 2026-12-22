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

load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")

package(default_visibility = ["//visibility:public"])

cc_library(
    name = "ext_registry",
    srcs = ["ext_registry.cc"],
    hdrs = ["ext_registry.h"],
    deps = [
        "//cel-cpp/compiler",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
    ],
)

cc_library(
    name = "runtime_ext_registry",
    srcs = ["runtime_ext_registry.cc"],
    hdrs = ["runtime_ext_registry.h"],
    deps = [
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:runtime_options",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
    ],
)

cc_test(
    name = "ext_registry_test",
    srcs = ["ext_registry_test.cc"],
    deps = [
        ":ext_registry",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/compiler",
        "//cel-cpp/internal:testing",
        "//cel-cpp/parser:parser_interface",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
    ],
)

cc_test(
    name = "runtime_ext_registry_test",
    srcs = ["runtime_ext_registry_test.cc"],
    deps = [
        ":runtime_ext_registry",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:source",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_testing",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/parser",
        "//cel-cpp/parser:options",
        "//cel-cpp/parser:parser_interface",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:function",
        "//cel-cpp/runtime:function_adapter",
        "//cel-cpp/runtime:function_registry",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:runtime_builder_factory",
        "//cel-cpp/runtime:runtime_options",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)
