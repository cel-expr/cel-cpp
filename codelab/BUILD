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

licenses(["notice"])

package(default_visibility = ["//visibility:public"])

exports_files(
    srcs = glob([
        "exercise*.h",
        "exercise*_test.cc",
    ]),
    visibility = ["//codelab/solutions:__pkg__"],
)

# Exclude tests from tap and glob runs since they start failing for the codelab.
# The solutions directory has test targets that are included to catch breaking changes.
EXERCISE_TEST_TAGS = [
    "manual",
    "notap",
    "norapid",
]

cc_library(
    name = "exercise1",
    srcs = ["exercise1.cc"],
    hdrs = ["exercise1.h"],
    tags = [
        "manual",
        "nobuilder",
    ],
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
    srcs = ["exercise1_test.cc"],
    tags = EXERCISE_TEST_TAGS,
    deps = [
        ":exercise1",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
    ],
)

cc_library(
    name = "exercise2",
    srcs = ["exercise2.cc"],
    hdrs = ["exercise2.h"],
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
    srcs = ["exercise2_test.cc"],
    tags = EXERCISE_TEST_TAGS,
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
    tags = EXERCISE_TEST_TAGS,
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
    name = "checked_expr_conversion_example",
    hdrs = ["checked_expr_conversion_example.h"],
    deps = [
        "//cel-cpp/common:ast",
        "//cel-cpp/common:ast_proto",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/status:statusor",
        "@com_google_cel_spec//proto/cel/expr:checked_cc_proto",
    ],
)

cc_test(
    name = "checked_expr_conversion_example_test",
    srcs = ["checked_expr_conversion_example_test.cc"],
    deps = [
        ":checked_expr_conversion_example",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_cel_spec//proto/cel/expr:checked_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "exercise4",
    srcs = ["exercise4.cc"],
    hdrs = ["exercise4.h"],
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
    srcs = ["exercise4_test.cc"],
    tags = EXERCISE_TEST_TAGS,
    deps = [
        ":exercise4",
        "//cel-cpp/internal:testing",
        "@com_google_googleapis//google/rpc/context:attribute_context_cc_proto",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:struct_cc_proto",
    ],
)

cc_library(
    name = "network_functions",
    srcs = ["network_functions.cc"],
    hdrs = ["network_functions.h"],
    deps = [
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:native_type",
        "//cel-cpp/common:type",
        "//cel-cpp/common:typeinfo",
        "//cel-cpp/common:value",
        "//cel-cpp/compiler",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime:function_adapter",
        "//cel-cpp/runtime:function_registry",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:type_registry",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "network_functions_test",
    srcs = ["network_functions_test.cc"],
    deps = [
        ":network_functions",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:minimal_descriptor_pool",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:benchmark",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:constant_folding",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "exercise10",
    srcs = ["exercise10.cc"],
    hdrs = ["exercise10.h"],
    deps = [
        ":network_functions",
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
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "exercise10_test",
    srcs = ["exercise10_test.cc"],
    tags = EXERCISE_TEST_TAGS,
    deps = [
        ":exercise10",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
    ],
)
