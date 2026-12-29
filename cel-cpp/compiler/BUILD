# Copyright 2024 Google LLC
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
    name = "compiler",
    srcs = ["compiler.cc"],
    hdrs = ["compiler.h"],
    deps = [
        "//cel-cpp/checker:checker_options",
        "//cel-cpp/checker:type_check_issue",
        "//cel-cpp/checker:type_checker",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:source",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/parser:options",
        "//cel-cpp/parser:parser_interface",
        "//cel-cpp/validator",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/memory",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "compiler_factory",
    srcs = ["compiler_factory.cc"],
    hdrs = ["compiler_factory.h"],
    deps = [
        ":compiler",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:type_checker_builder_factory",
        "//cel-cpp/internal:noop_delete",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/parser",
        "//cel-cpp/parser:parser_interface",
        "//cel-cpp/validator",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/memory",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "compiler_factory_test",
    srcs = ["compiler_factory_test.cc"],
    deps = [
        ":compiler",
        ":compiler_factory",
        ":optional",
        ":standard_library",
        "//cel-cpp/checker:optional",
        "//cel-cpp/checker:standard_library",
        "//cel-cpp/checker:type_check_issue",
        "//cel-cpp/checker:type_checker",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:source",
        "//cel-cpp/common:type",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/parser:macro",
        "//cel-cpp/parser:parser_interface",
        "//cel-cpp/testutil:baseline_tests",
        "//cel-cpp/validator:timestamp_literal_validator",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "optional",
    srcs = ["optional.cc"],
    hdrs = ["optional.h"],
    deps = [
        ":compiler",
        "//cel-cpp/checker:optional",
        "//cel-cpp/parser:macro",
        "//cel-cpp/parser:parser_interface",
        "@com_google_absl//absl/status",
    ],
)

cc_test(
    name = "optional_test",
    srcs = ["optional_test.cc"],
    deps = [
        ":compiler",
        ":compiler_factory",
        ":optional",
        ":standard_library",
        "//cel-cpp/checker:optional",
        "//cel-cpp/checker:standard_library",
        "//cel-cpp/checker:type_check_issue",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:source",
        "//cel-cpp/common:type",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/testutil:baseline_tests",
        "@cel_conformance//proto/cel/expr/conformance/proto3:test_all_types_cc_proto",
        "@com_google_absl//absl/algorithm:container",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
    ],
)

cc_test(
    name = "free_type_param_test",
    srcs = ["free_type_param_test.cc"],
    deps = [
        ":compiler",
        ":compiler_factory",
        ":optional",
        ":standard_library",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:navigable_ast",
        "//cel-cpp/common:type",
        "//cel-cpp/extensions:bindings_ext",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/testutil:test_macros",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "standard_library",
    srcs = ["standard_library.cc"],
    hdrs = ["standard_library.h"],
    deps = [
        ":compiler",
        "//cel-cpp/checker:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/parser:macro",
        "//cel-cpp/parser:parser_interface",
        "@com_google_absl//absl/status",
    ],
)

cc_library(
    name = "compiler_library_subset_factory",
    srcs = ["compiler_library_subset_factory.cc"],
    hdrs = ["compiler_library_subset_factory.h"],
    deps = [
        ":compiler",
        "//cel-cpp/checker:type_checker_subset_factory",
        "//cel-cpp/parser:parser_subset_factory",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
    ],
)

cc_test(
    name = "compiler_library_subset_factory_test",
    srcs = ["compiler_library_subset_factory_test.cc"],
    deps = [
        ":compiler",
        ":compiler_factory",
        ":compiler_library_subset_factory",
        ":standard_library",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:standard_definitions",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
    ],
)
