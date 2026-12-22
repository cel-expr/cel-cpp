# Copyright 2021 Google LLC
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

licenses(["notice"])

cc_library(
    name = "exercise1",
    srcs = ["exercise1.cc"],
    hdrs = ["//codelab:exercise1.h"],
    deps = [
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:minimal_descriptor_pool",
        "//cel-cpp/common:value",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "exercise1_test",
    srcs = ["//codelab:exercise1_test.cc"],
    deps = [
        ":exercise1",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
    ],
)

cc_library(
    name = "exercise2",
    srcs = ["exercise2.cc"],
    hdrs = ["//codelab:exercise2.h"],
    deps = [
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:bind_proto_to_activation",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_googleapis//google/rpc/context:attribute_context_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "exercise2_test",
    srcs = ["//codelab:exercise2_test.cc"],
    deps = [
        ":exercise2",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_googleapis//google/rpc/context:attribute_context_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "exercise3_test",
    srcs = ["exercise3_test.cc"],
    deps = [
        ":exercise2",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_googleapis//google/rpc/context:attribute_context_cc_proto",
    ],
)

cc_library(
    name = "exercise4",
    srcs = ["exercise4.cc"],
    hdrs = ["//codelab:exercise4.h"],
    deps = [
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:bind_proto_to_activation",
        "//cel-cpp/runtime:function_adapter",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:optional",
        "@com_google_googleapis//google/rpc/context:attribute_context_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "exercise4_test",
    srcs = ["//codelab:exercise4_test.cc"],
    deps = [
        ":exercise4",
        "//cel-cpp/internal:testing",
        "@com_google_googleapis//google/rpc/context:attribute_context_cc_proto",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:struct_cc_proto",
    ],
)

cc_library(
    name = "exercise10",
    srcs = ["exercise10.cc"],
    hdrs = ["//codelab:exercise10.h"],
    deps = [
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:minimal_descriptor_pool",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "//codelab:network_functions",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "exercise10_test",
    srcs = ["//codelab:exercise10_test.cc"],
    deps = [
        ":exercise10",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)
