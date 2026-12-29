# Copyright 2017 Google LLC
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

# This package contains implementation of expression evaluator
# internals.
package(default_visibility = ["//visibility:public"])

licenses(["notice"])

exports_files(["LICENSE"])

package_group(
    name = "internal_eval_visibility",
    packages = [
        "//cel-cpp/eval/...",
        "//cel-cpp/extensions",
        "//cel-cpp/runtime/internal",
    ],
)

cc_library(
    name = "evaluator_core",
    srcs = [
        "bitset_steps.cc",
        "create_list_step.cc",
        "equality_steps.cc",
        "evaluator_core.cc",
        "function_step.cc",
    ],
    hdrs = [
        "bitset_steps.h",
        "comprehension_step.h",
        "create_list_step.h",
        "equality_steps.h",
        "evaluator_core.h",
        "function_step.h",
        "ident_step.h",
        "lazy_init_step.h",
    ],
    deps = [
        ":attribute_trail",
        ":comprehension_slots",
        ":evaluator_stack",
        ":expression_step_logic",
        ":iterator_stack",
        "//cel-cpp/base:attribute_matcher",
        "//cel-cpp/base:attributes",
        "//cel-cpp/base:builtins",
        "//cel-cpp/base:data",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:function_descriptor",
        "//cel-cpp/common:kind",
        "//cel-cpp/common:optional_ref",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_kind",
        "//cel-cpp/common/internal:attribute_trail",
        "//cel-cpp/common/internal:unknowns",
        "//cel-cpp/eval/internal:errors",
        "//cel-cpp/internal:number",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation_interface",
        "//cel-cpp/runtime:function",
        "//cel-cpp/runtime:function_overload_reference",
        "//cel-cpp/runtime:function_provider",
        "//cel-cpp/runtime:function_registry",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:errors",
        "//cel-cpp/runtime/standard:equality_functions",
        "@com_google_absl//absl/base",
        "@com_google_absl//absl/base:config",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/log:absl_log",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "cel_expression_flat_impl",
    srcs = [
        "cel_expression_flat_impl.cc",
    ],
    hdrs = [
        "cel_expression_flat_impl.h",
    ],
    deps = [
        ":evaluator_core",
        "//cel-cpp/common:value",
        "//cel-cpp/eval/internal:adapter_activation_impl",
        "//cel-cpp/eval/internal:interop",
        "//cel-cpp/eval/public:base_activation",
        "//cel-cpp/eval/public:cel_expression",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/internal:casts",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime/internal:runtime_env",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "comprehension_slots",
    hdrs = [
        "comprehension_slots.h",
    ],
    deps = [
        "//cel-cpp/common:value",
        "//cel-cpp/common/internal:attribute_trail",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:fixed_array",
        "@com_google_absl//absl/log:absl_check",
    ],
)

cc_test(
    name = "comprehension_slots_test",
    srcs = [
        "comprehension_slots_test.cc",
    ],
    deps = [
        ":attribute_trail",
        ":comprehension_slots",
        "//cel-cpp/base:data",
        "//cel-cpp/common:memory",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:testing",
    ],
)

cc_library(
    name = "evaluator_stack",
    srcs = [
        "evaluator_stack.cc",
    ],
    hdrs = [
        "evaluator_stack.h",
    ],
    deps = [
        "//cel-cpp/common:value",
        "//cel-cpp/common/internal:attribute_trail",
        "//cel-cpp/internal:align",
        "//cel-cpp/internal:new",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:dynamic_annotations",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/log:absl_log",
        "@com_google_absl//absl/meta:type_traits",
        "@com_google_absl//absl/types:span",
    ],
)

cc_test(
    name = "evaluator_stack_test",
    srcs = [
        "evaluator_stack_test.cc",
    ],
    deps = [
        ":attribute_trail",
        ":evaluator_stack",
        "//cel-cpp/base:attributes",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:testing",
    ],
)

cc_library(
    name = "expression_step_logic",
    hdrs = [
        "expression_step_logic.h",
    ],
    deps = ["//cel-cpp/common:native_type"],
)

cc_library(
    name = "expression_step_base",
    hdrs = [
        "expression_step_base.h",
    ],
    deps = [":expression_step_logic"],
)

cc_library(
    name = "container_access_step",
    srcs = [
        "container_access_step.cc",
    ],
    hdrs = [
        "container_access_step.h",
    ],
    deps = [
        ":attribute_trail",
        ":evaluator_core",
        ":expression_step_base",
        ":expression_step_logic",
        "//cel-cpp/base:attributes",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:kind",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_kind",
        "//cel-cpp/eval/internal:errors",
        "//cel-cpp/internal:number",
        "//cel-cpp/runtime/internal:errors",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:span",
    ],
)

cc_library(
    name = "regex_match_step",
    srcs = ["regex_match_step.cc"],
    hdrs = ["regex_match_step.h"],
    deps = [
        ":evaluator_core",
        ":expression_step_base",
        ":expression_step_logic",
        "//cel-cpp/common:value",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:cord",
        "@com_google_absl//absl/strings:string_view",
        "@com_googlesource_code_re2//:re2",
    ],
)

cc_library(
    name = "ident_step",
    deps = [
        ":evaluator_core",
        ":expression_step_base",
        ":expression_step_logic",
        "//cel-cpp/base:attribute_matcher",
        "//cel-cpp/base:attributes",
        "//cel-cpp/common:value",
        "//cel-cpp/eval/internal:errors",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
    ],
)

cc_library(
    name = "function_step",
    deps = [
        ":evaluator_core",
    ],
)

cc_library(
    name = "select_step",
    srcs = [
        "select_step.cc",
    ],
    hdrs = [
        "select_step.h",
    ],
    deps = [
        ":attribute_trail",
        ":evaluator_core",
        ":expression_step_base",
        ":expression_step_logic",
        "//cel-cpp/base:attributes",
        "//cel-cpp/common:legacy_value",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_kind",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime:runtime_options",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:optional",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "create_list_step",
    srcs = [
        "create_list_step.cc",
    ],
    hdrs = [
        "create_list_step.h",
    ],
    deps = [
        ":evaluator_core",
        "//cel-cpp/common:optional_ref",
        "//cel-cpp/common:value",
        "//cel-cpp/common/internal:attribute_trail",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/types:span",
    ],
)

cc_library(
    name = "create_struct_step",
    srcs = [
        "create_struct_step.cc",
    ],
    hdrs = [
        "create_struct_step.h",
    ],
    deps = [
        ":evaluator_core",
        ":expression_step_base",
        ":expression_step_logic",
        "//cel-cpp/common:value",
        "//cel-cpp/common/internal:attribute_trail",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:optional",
    ],
)

cc_library(
    name = "create_map_step",
    srcs = [
        "create_map_step.cc",
    ],
    hdrs = [
        "create_map_step.h",
    ],
    deps = [
        ":evaluator_core",
        ":expression_step_base",
        ":expression_step_logic",
        "//cel-cpp/common:value",
        "//cel-cpp/common/internal:attribute_trail",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
    ],
)

cc_library(
    name = "equality_steps",
    deps = [
        ":evaluator_core",
    ],
)

cc_library(
    name = "bitset_steps",
    deps = [
        ":evaluator_core",
    ],
)

cc_test(
    name = "bitset_steps_test",
    srcs = [
        "bitset_steps_test.cc",
    ],
    deps = [
        ":attribute_trail",
        ":evaluator_core",
        ":expression_step_logic",
        "//cel-cpp/base:attributes",
        "//cel-cpp/common:native_type",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_kind",
        "//cel-cpp/common:value_testing",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/internal:testing_message_factory",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_type_provider",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "equality_steps_test",
    srcs = [
        "equality_steps_test.cc",
    ],
    deps = [
        ":evaluator_core",
        ":expression_step_logic",
        "//cel-cpp/base:attributes",
        "//cel-cpp/common:unknown",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_kind",
        "//cel-cpp/common:value_testing",
        "//cel-cpp/common/internal:attribute_trail",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/internal:testing_message_factory",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_type_provider",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "comprehension_step_test",
    size = "small",
    srcs = [
        "comprehension_step_test.cc",
    ],
    deps = [
        ":cel_expression_flat_impl",
        ":evaluator_core",
        ":expression_step_base",
        "//cel-cpp/base:data",
        "//cel-cpp/common:expr",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:cel_attribute",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public/structs:cel_proto_wrapper",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:struct_cc_proto",
    ],
)

cc_test(
    name = "evaluator_core_test",
    size = "small",
    srcs = [
        "evaluator_core_test.cc",
    ],
    deps = [
        ":cel_expression_flat_impl",
        ":comprehension_slots",
        ":evaluator_core",
        ":expression_step_logic",
        "//cel-cpp/base:data",
        "//cel-cpp/common:value",
        "//cel-cpp/eval/compiler:cel_expression_builder_flat_impl",
        "//cel-cpp/eval/internal:interop",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:builtin_func_registrar",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/internal:testing_message_factory",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:function_overload_reference",
        "//cel-cpp/runtime:function_registry",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "//cel-cpp/runtime/internal:runtime_type_provider",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/status",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "container_access_step_test",
    size = "small",
    srcs = [
        "container_access_step_test.cc",
    ],
    deps = [
        ":cel_expression_flat_impl",
        ":container_access_step",
        ":evaluator_core",
        ":expression_step_logic",
        "//cel-cpp/base:builtins",
        "//cel-cpp/base:data",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:expr",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:cel_attribute",
        "//cel-cpp/eval/public:cel_expr_builder_factory",
        "//cel-cpp/eval/public:cel_expression",
        "//cel-cpp/eval/public:cel_options",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public:unknown_set",
        "//cel-cpp/eval/public/containers:container_backed_list_impl",
        "//cel-cpp/eval/public/containers:container_backed_map_impl",
        "//cel-cpp/eval/public/structs:cel_proto_wrapper",
        "//cel-cpp/eval/public/testing:matchers",
        "//cel-cpp/internal:testing",
        "//cel-cpp/parser",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:struct_cc_proto",
    ],
)

cc_test(
    name = "regex_match_step_test",
    size = "small",
    srcs = [
        "regex_match_step_test.cc",
    ],
    deps = [
        ":regex_match_step",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:builtin_func_registrar",
        "//cel-cpp/eval/public:cel_expr_builder_factory",
        "//cel-cpp/eval/public:cel_options",
        "//cel-cpp/internal:testing",
        "//cel-cpp/parser",
        "@com_google_absl//absl/status",
        "@com_google_cel_spec//proto/cel/expr:checked_cc_proto",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "ident_step_test",
    size = "small",
    srcs = [
        "ident_step_test.cc",
    ],
    deps = [
        ":cel_expression_flat_impl",
        ":evaluator_core",
        "//cel-cpp/base:data",
        "//cel-cpp/common:memory",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:base_activation",
        "//cel-cpp/eval/public:cel_attribute",
        "//cel-cpp/eval/public:cel_function",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "function_step_test",
    size = "small",
    srcs = [
        "function_step_test.cc",
    ],
    deps = [
        ":cel_expression_flat_impl",
        ":evaluator_core",
        "//cel-cpp/base:attributes",
        "//cel-cpp/base:data",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:kind",
        "//cel-cpp/common:value",
        "//cel-cpp/eval/internal:interop",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:cel_attribute",
        "//cel-cpp/eval/public:cel_function",
        "//cel-cpp/eval/public:cel_function_registry",
        "//cel-cpp/eval/public:cel_options",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public:portable_cel_function_adapter",
        "//cel-cpp/eval/public/structs:cel_proto_wrapper",
        "//cel-cpp/eval/public/testing:matchers",
        "//cel-cpp/eval/testutil:test_message_cc_proto",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "logic_step_test",
    size = "small",
    srcs = [
        "logic_step_test.cc",
    ],
    deps = [
        ":cel_expression_flat_impl",
        ":evaluator_core",
        "//cel-cpp/base:data",
        "//cel-cpp/common:expr",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "select_step_test",
    size = "small",
    srcs = [
        "select_step_test.cc",
    ],
    deps = [
        ":cel_expression_flat_impl",
        ":evaluator_core",
        ":select_step",
        "//cel-cpp/base:attributes",
        "//cel-cpp/base:data",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:legacy_value",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:cel_attribute",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public:unknown_attribute_set",
        "//cel-cpp/eval/public:unknown_set",
        "//cel-cpp/eval/public/containers:container_backed_map_impl",
        "//cel-cpp/eval/public/structs:cel_proto_wrapper",
        "//cel-cpp/eval/public/structs:trivial_legacy_type_info",
        "//cel-cpp/eval/testutil:test_extensions_cc_proto",
        "//cel-cpp/eval/testutil:test_message_cc_proto",
        "//cel-cpp/internal:proto_matchers",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "@cel_conformance//proto/cel/expr/conformance/proto3:test_all_types_cc_proto",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:span",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:wrappers_cc_proto",
    ],
)

cc_test(
    name = "create_list_step_test",
    size = "small",
    srcs = [
        "create_list_step_test.cc",
    ],
    deps = [
        ":cel_expression_flat_impl",
        ":evaluator_core",
        "//cel-cpp/base:attributes",
        "//cel-cpp/base:data",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:value",
        "//cel-cpp/eval/internal:interop",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:cel_attribute",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public:unknown_attribute_set",
        "//cel-cpp/eval/public/testing:matchers",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "create_struct_step_test",
    size = "small",
    srcs = [
        "create_struct_step_test.cc",
    ],
    deps = [
        ":cel_expression_flat_impl",
        ":create_struct_step",
        ":evaluator_core",
        "//cel-cpp/base:data",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:cel_type_registry",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public:unknown_set",
        "//cel-cpp/eval/public/containers:container_backed_list_impl",
        "//cel-cpp/eval/public/containers:container_backed_map_impl",
        "//cel-cpp/eval/public/structs:cel_proto_wrapper",
        "//cel-cpp/eval/testutil:test_message_cc_proto",
        "//cel-cpp/internal:proto_matchers",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:span",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "create_map_step_test",
    size = "small",
    srcs = [
        "create_map_step_test.cc",
    ],
    deps = [
        ":cel_expression_flat_impl",
        ":create_map_step",
        ":evaluator_core",
        "//cel-cpp/base:data",
        "//cel-cpp/common:expr",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public:unknown_set",
        "//cel-cpp/eval/testutil:test_message_cc_proto",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "attribute_trail",
    hdrs = ["attribute_trail.h"],
    deps = [
        "//cel-cpp/base:attribute_matcher",
        "//cel-cpp/base:attributes",
        "//cel-cpp/common:value",
        "//cel-cpp/common/internal:attribute_trail",
        "//cel-cpp/common/internal:unknowns",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_library(
    name = "ternary_step",
    srcs = [
        "ternary_step.cc",
    ],
    hdrs = [
        "ternary_step.h",
    ],
    deps = [
        ":evaluator_core",
        ":expression_step_base",
        ":expression_step_logic",
        "//cel-cpp/base:builtins",
        "//cel-cpp/common:value",
        "//cel-cpp/eval/internal:errors",
        "@com_google_absl//absl/status",
    ],
)

cc_test(
    name = "ternary_step_test",
    size = "small",
    srcs = [
        "ternary_step_test.cc",
    ],
    deps = [
        ":cel_expression_flat_impl",
        ":evaluator_core",
        ":ternary_step",
        "//cel-cpp/base:data",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "shadowable_value_step",
    srcs = ["shadowable_value_step.cc"],
    hdrs = ["shadowable_value_step.h"],
    deps = [
        ":evaluator_core",
        ":expression_step_base",
        ":expression_step_logic",
        "//cel-cpp/common:value",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_test(
    name = "shadowable_value_step_test",
    size = "small",
    srcs = ["shadowable_value_step_test.cc"],
    deps = [
        ":cel_expression_flat_impl",
        ":evaluator_core",
        ":shadowable_value_step",
        "//cel-cpp/base:data",
        "//cel-cpp/common:value",
        "//cel-cpp/eval/internal:interop",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_env",
        "//cel-cpp/runtime/internal:runtime_env_testing",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "lazy_init_step_test",
    srcs = ["lazy_init_step_test.cc"],
    deps = [
        ":comprehension_slots",
        ":evaluator_core",
        "//cel-cpp/base:data",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/internal:testing_message_factory",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime/internal:runtime_type_provider",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "optional_or_step",
    srcs = ["optional_or_step.cc"],
    hdrs = ["optional_or_step.h"],
    deps = [
        ":attribute_trail",
        ":evaluator_core",
        ":expression_step_base",
        ":expression_step_logic",
        "//cel-cpp/common:value",
        "//cel-cpp/runtime/internal:errors",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "iterator_stack",
    hdrs = ["iterator_stack.h"],
    deps = [
        "//cel-cpp/common:value",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:inlined_vector",
        "@com_google_absl//absl/log:absl_check",
    ],
)
