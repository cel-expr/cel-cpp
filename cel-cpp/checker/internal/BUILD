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

package(
    # Implementation details for the checker library.
    default_visibility = ["//visibility:public"],
)

cc_library(
    name = "test_ast_helpers",
    testonly = 1,
    srcs = ["test_ast_helpers.cc"],
    hdrs = ["test_ast_helpers.h"],
    deps = [
        "//cel-cpp/common:ast",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/parser",
        "//cel-cpp/parser:options",
        "//cel-cpp/parser:parser_interface",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_test(
    name = "test_ast_helpers_test",
    srcs = ["test_ast_helpers_test.cc"],
    deps = [
        ":test_ast_helpers",
        "//cel-cpp/common:ast",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
    ],
)

cc_library(
    name = "builtins_arena",
    srcs = ["builtins_arena.cc"],
    hdrs = ["builtins_arena.h"],
    deps = [
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/base:nullability",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "type_check_env",
    srcs = ["type_check_env.cc"],
    hdrs = ["type_check_env.h"],
    deps = [
        ":proto_type_mask",
        ":proto_type_mask_registry",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:container",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:descriptor_pool_type_introspector",
        "//cel-cpp/common:type",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/functional:function_ref",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/memory",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "namespace_generator",
    srcs = ["namespace_generator.cc"],
    hdrs = ["namespace_generator.h"],
    deps = [
        "//cel-cpp/common:container",
        "//cel-cpp/internal:lexis",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/functional:function_ref",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
    ],
)

cc_test(
    name = "namespace_generator_test",
    srcs = ["namespace_generator_test.cc"],
    deps = [
        ":namespace_generator",
        "//cel-cpp/common:container",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_library(
    name = "type_checker_impl",
    srcs = [
        "type_checker_builder_impl.cc",
        "type_checker_impl.cc",
    ],
    hdrs = [
        "type_checker_builder_impl.h",
        "type_checker_impl.h",
    ],
    deps = [
        ":namespace_generator",
        ":proto_type_mask",
        ":type_check_env",
        ":type_inference_context",
        "//cel-cpp/checker:checker_options",
        "//cel-cpp/checker:type_check_issue",
        "//cel-cpp/checker:type_checker",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:type_validation",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:ast_rewrite",
        "//cel-cpp/common:ast_traverse",
        "//cel-cpp/common:ast_visitor",
        "//cel-cpp/common:ast_visitor_base",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:container",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:format_type_name",
        "//cel-cpp/common:standard_definitions",
        "//cel-cpp/common:type",
        "//cel-cpp/common:type_kind",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/parser:macro",
        "@com_google_absl//absl/algorithm:container",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/cleanup",
        "@com_google_absl//absl/container:btree",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/log:absl_log",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/time",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "type_checker_impl_test",
    srcs = ["type_checker_impl_test.cc"],
    deps = [
        ":test_ast_helpers",
        ":type_check_env",
        ":type_checker_impl",
        "//cel-cpp/checker:checker_options",
        "//cel-cpp/checker:type_check_issue",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:ast_proto",
        "//cel-cpp/common:container",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:format_type_name",
        "//cel-cpp/common:source",
        "//cel-cpp/common:type",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/parser",
        "//cel-cpp/parser:macro_registry",
        "//cel-cpp/testutil:baseline_tests",
        "//cel-cpp/testutil:test_macros",
        "@cel_conformance//proto/cel/expr/conformance/proto2:test_all_types_cc_proto",
        "@cel_conformance//proto/cel/expr/conformance/proto3:test_all_types_cc_proto",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "type_checker_builder_impl_test",
    srcs = ["type_checker_builder_impl_test.cc"],
    deps = [
        ":test_ast_helpers",
        ":type_checker_impl",
        "//cel-cpp/checker:checker_options",
        "//cel-cpp/checker:optional",
        "//cel-cpp/checker:standard_library",
        "//cel-cpp/checker:type_checker",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:container",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "type_inference_context",
    srcs = ["type_inference_context.cc"],
    hdrs = ["type_inference_context.h"],
    deps = [
        ":builtins_arena",
        "//cel-cpp/checker:checker_options",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:format_type_name",
        "//cel-cpp/common:standard_definitions",
        "//cel-cpp/common:type",
        "//cel-cpp/common:type_kind",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/container:inlined_vector",
        "@com_google_absl//absl/container:node_hash_map",
        "@com_google_absl//absl/container:node_hash_set",
        "@com_google_absl//absl/functional:function_ref",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/log:absl_log",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "type_inference_context_test",
    srcs = ["type_inference_context_test.cc"],
    deps = [
        ":type_inference_context",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:format_type_name",
        "//cel-cpp/common:type",
        "//cel-cpp/common:type_kind",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/types:optional",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "field_path",
    srcs = ["field_path.cc"],
    hdrs = ["field_path.h"],
    deps = [
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
    ],
)

cc_test(
    name = "field_path_test",
    srcs = ["field_path_test.cc"],
    deps = [
        ":field_path",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/strings",
    ],
)

cc_library(
    name = "proto_type_mask",
    srcs = ["proto_type_mask.cc"],
    hdrs = ["proto_type_mask.h"],
    deps = [
        ":field_path",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:btree",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "proto_type_mask_test",
    srcs = ["proto_type_mask_test.cc"],
    deps = [
        ":field_path",
        ":proto_type_mask",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@com_google_absl//absl/container:btree",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
    ],
)

cc_library(
    name = "proto_type_mask_registry",
    srcs = ["proto_type_mask_registry.cc"],
    hdrs = ["proto_type_mask_registry.h"],
    deps = [
        ":field_path",
        ":proto_type_mask",
        "//cel-cpp/common:type",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:btree",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/memory",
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
    name = "proto_type_mask_registry_test",
    srcs = ["proto_type_mask_registry_test.cc"],
    deps = [
        ":proto_type_mask",
        ":proto_type_mask_registry",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
    ],
)
