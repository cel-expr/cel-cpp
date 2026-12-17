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
    name = "ast_mutator",
    srcs = ["ast_mutator.cc"],
    hdrs = ["ast_mutator.h"],
    deps = [
        "//cel-cpp/common:ast",
        "//cel-cpp/common:ast_rewrite",
        "//cel-cpp/common:ast_traverse",
        "//cel-cpp/common:ast_visitor_base",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:navigable_ast",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/algorithm:container",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_test(
    name = "ast_mutator_test",
    srcs = ["ast_mutator_test.cc"],
    deps = [
        ":ast_mutator",
        ":optimizer_expr_factory",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:ast_proto",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:navigable_ast",
        "//cel-cpp/common:type",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/tools:cel_unparser",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_library(
    name = "ast_optimizer",
    hdrs = ["ast_optimizer.h"],
    deps = [
        ":optimizer_context",
        "//cel-cpp/common:ast",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_library(
    name = "optimizer",
    srcs = ["optimizer.cc"],
    hdrs = ["optimizer.h"],
    deps = [
        ":ast_mutator",
        ":ast_optimizer",
        ":optimizer_context",
        ":optimizer_expr_factory",
        ":optimizer_issue",
        ":optimizer_options",
        "//cel-cpp/checker:type_checker",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:decl",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/memory",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "optimizer_context",
    hdrs = ["optimizer_context.h"],
    deps = [
        ":optimizer_expr_factory",
        ":optimizer_issue",
        ":optimizer_options",
        "//cel-cpp/checker:type_checker",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:source",
        "@com_google_absl//absl/algorithm:container",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "optimizer_issue",
    srcs = ["optimizer_issue.cc"],
    hdrs = ["optimizer_issue.h"],
    deps = [
        "//cel-cpp/checker:type_check_issue",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:source",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_library(
    name = "optimizer_options",
    hdrs = ["optimizer_options.h"],
    deps = [
        "@com_google_absl//absl/base:nullability",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "optimizer_test",
    srcs = ["optimizer_test.cc"],
    deps = [
        ":ast_optimizer",
        ":optimizer",
        ":optimizer_context",
        ":optimizer_expr_factory",
        ":optimizer_issue",
        ":optimizer_options",
        "//cel-cpp/checker:type_checker",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:ast_proto",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:source",
        "//cel-cpp/common:type",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/tools:cel_unparser",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "optimizer_expr_factory",
    srcs = ["optimizer_expr_factory.cc"],
    hdrs = ["optimizer_expr_factory.h"],
    deps = [
        "//cel-cpp/common:ast",
        "//cel-cpp/common:ast_rewrite",
        "//cel-cpp/common:ast_traverse",
        "//cel-cpp/common:ast_visitor_base",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:expr_factory",
        "//cel-cpp/common:source",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/algorithm:container",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:span",
    ],
)

cc_test(
    name = "optimizer_expr_factory_test",
    srcs = ["optimizer_expr_factory_test.cc"],
    deps = [
        ":optimizer_expr_factory",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:ast_proto",
        "//cel-cpp/common:ast_rewrite",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:expr_factory",
        "//cel-cpp/common:expr_printer",
        "//cel-cpp/common:source",
        "//cel-cpp/common:type",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/tools:cel_unparser",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:span",
    ],
)
