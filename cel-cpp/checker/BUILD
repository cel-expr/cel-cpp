load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")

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
package(default_visibility = ["//visibility:public"])

cc_library(
    name = "checker_options",
    hdrs = ["checker_options.h"],
)

cc_library(
    name = "type_check_issue",
    srcs = ["type_check_issue.cc"],
    hdrs = ["type_check_issue.h"],
    deps = [
        "//cel-cpp/common:source",
        "@com_google_absl//absl/strings:str_format",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_test(
    name = "type_check_issue_test",
    srcs = ["type_check_issue_test.cc"],
    deps = [
        ":type_check_issue",
        "//cel-cpp/common:source",
        "//cel-cpp/internal:testing",
    ],
)

cc_library(
    name = "validation_result",
    srcs = ["validation_result.cc"],
    hdrs = ["validation_result.h"],
    deps = [
        ":type_check_issue",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:source",
        "//cel-cpp/common:type",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:span",
    ],
)

cc_test(
    name = "validation_result_test",
    srcs = ["validation_result_test.cc"],
    deps = [
        ":type_check_issue",
        ":validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:source",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
    ],
)

cc_library(
    name = "type_checker",
    srcs = ["type_checker.cc"],
    hdrs = ["type_checker.h"],
    deps = [
        ":validation_result",
        "//cel-cpp/common:ast",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "type_checker_builder",
    hdrs = ["type_checker_builder.h"],
    deps = [
        ":checker_options",
        ":type_checker",
        "//cel-cpp/common:container",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "type_checker_builder_factory",
    srcs = ["type_checker_builder_factory.cc"],
    hdrs = ["type_checker_builder_factory.h"],
    deps = [
        ":checker_options",
        ":type_checker_builder",
        "//cel-cpp/checker/internal:type_checker_impl",
        "//cel-cpp/internal:noop_delete",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:well_known_types",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "type_checker_builder_factory_test",
    srcs = ["type_checker_builder_factory_test.cc"],
    deps = [
        ":checker_options",
        ":optional",
        ":standard_library",
        ":type_checker",
        ":type_checker_builder",
        ":type_checker_builder_factory",
        ":validation_result",
        "//cel-cpp/checker/internal:test_ast_helpers",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_library(
    name = "standard_library",
    srcs = ["standard_library.cc"],
    hdrs = ["standard_library.h"],
    deps = [
        ":type_checker_builder",
        "//cel-cpp/checker/internal:builtins_arena",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:standard_definitions",
        "//cel-cpp/common:type",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/status",
    ],
)

cc_test(
    name = "standard_library_test",
    srcs = ["standard_library_test.cc"],
    deps = [
        ":checker_options",
        ":standard_library",
        ":type_checker",
        ":type_checker_builder",
        ":type_checker_builder_factory",
        ":validation_result",
        "//cel-cpp/checker/internal:test_ast_helpers",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "optional",
    srcs = ["optional.cc"],
    hdrs = ["optional.h"],
    deps = [
        ":type_checker_builder",
        "//cel-cpp/base:builtins",
        "//cel-cpp/checker/internal:builtins_arena",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/status",
    ],
)

cc_test(
    name = "optional_test",
    srcs = ["optional_test.cc"],
    deps = [
        ":checker_options",
        ":optional",
        ":standard_library",
        ":type_check_issue",
        ":type_checker",
        ":type_checker_builder",
        ":type_checker_builder_factory",
        "//cel-cpp/checker/internal:test_ast_helpers",
        "//cel-cpp/common:ast",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings",
    ],
)

cc_library(
    name = "type_checker_subset_factory",
    srcs = ["type_checker_subset_factory.cc"],
    hdrs = ["type_checker_subset_factory.h"],
    deps = [
        ":type_checker_builder",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:signature",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
    ],
)

cc_test(
    name = "type_checker_subset_factory_test",
    srcs = ["type_checker_subset_factory_test.cc"],
    deps = [
        ":type_checker_subset_factory",
        ":validation_result",
        "//cel-cpp/common:standard_definitions",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_library(
    name = "type_validation",
    srcs = ["type_validation.cc"],
    hdrs = ["type_validation.h"],
    deps = [
        "//cel-cpp/common:format_type_name",
        "//cel-cpp/common:type",
        "//cel-cpp/common:type_kind",
        "//cel-cpp/internal:lexis",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
    ],
)

cc_test(
    name = "type_validation_test",
    srcs = ["type_validation_test.cc"],
    deps = [
        ":type_validation",
        "//cel-cpp/common:type",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)
