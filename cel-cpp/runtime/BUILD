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

package(
    # Under active development, not yet being released.
    default_visibility = ["//visibility:public"],
)

licenses(["notice"])

cc_library(
    name = "activation_interface",
    hdrs = ["activation_interface.h"],
    deps = [
        ":function_overload_reference",
        "//cel-cpp/base:attribute_matcher",
        "//cel-cpp/base:attributes",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:optional",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "function_overload_reference",
    hdrs = ["function_overload_reference.h"],
    deps = [
        ":function",
        "//cel-cpp/common:function_descriptor",
    ],
)

cc_library(
    name = "function_provider",
    hdrs = ["function_provider.h"],
    deps = [
        ":activation_interface",
        ":function_overload_reference",
        "//cel-cpp/common:function_descriptor",
        "@com_google_absl//absl/status:statusor",
    ],
)

cc_library(
    name = "activation",
    srcs = ["activation.cc"],
    hdrs = ["activation.h"],
    deps = [
        ":activation_interface",
        ":function",
        ":function_overload_reference",
        "//cel-cpp/base:attribute_matcher",
        "//cel-cpp/base:attributes",
        "//cel-cpp/common:function_descriptor",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/synchronization",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "activation_test",
    srcs = ["activation_test.cc"],
    deps = [
        ":activation",
        ":function",
        ":function_overload_reference",
        "//cel-cpp/base:attributes",
        "//cel-cpp/common:function_descriptor",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_testing",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "bind_proto_to_activation",
    srcs = ["bind_proto_to_activation.cc"],
    hdrs = ["bind_proto_to_activation.h"],
    deps = [
        ":activation",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "bind_proto_to_activation_test",
    srcs = ["bind_proto_to_activation_test.cc"],
    deps = [
        ":activation",
        ":bind_proto_to_activation",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_testing",
        "//cel-cpp/internal:testing",
        "@cel_conformance//proto/cel/expr/conformance/proto2:test_all_types_cc_proto",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:wrappers_cc_proto",
    ],
)

cc_library(
    name = "register_function_helper",
    hdrs = ["register_function_helper.h"],
    deps =
        [
            ":function_registry",
            "//cel-cpp/common:function_descriptor",
            "@com_google_absl//absl/status",
            "@com_google_absl//absl/strings",
        ],
)

cc_library(
    name = "function_registry",
    srcs = ["function_registry.cc"],
    hdrs = ["function_registry.h"],
    deps =
        [
            ":activation_interface",
            ":function",
            ":function_overload_reference",
            ":function_provider",
            "//cel-cpp/common:function_descriptor",
            "//cel-cpp/common:kind",
            "@com_google_absl//absl/container:flat_hash_map",
            "@com_google_absl//absl/container:node_hash_map",
            "@com_google_absl//absl/status",
            "@com_google_absl//absl/status:statusor",
            "@com_google_absl//absl/strings",
            "@com_google_absl//absl/types:optional",
            "@com_google_absl//absl/types:span",
        ],
)

cc_test(
    name = "function_registry_test",
    srcs = ["function_registry_test.cc"],
    deps = [
        ":activation",
        ":function",
        ":function_adapter",
        ":function_overload_reference",
        ":function_provider",
        ":function_registry",
        "//cel-cpp/common:function_descriptor",
        "//cel-cpp/common:kind",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/types:span",
    ],
)

cc_library(
    name = "runtime_options",
    hdrs = ["runtime_options.h"],
    deps = ["@com_google_absl//absl/base:core_headers"],
)

cc_library(
    name = "type_registry",
    srcs = ["type_registry.cc"],
    hdrs = ["type_registry.h"],
    deps = [
        "//cel-cpp/base:data",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/runtime/internal:legacy_runtime_type_provider",
        "//cel-cpp/runtime/internal:runtime_type_provider",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/synchronization",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "runtime",
    hdrs = ["runtime.h"],
    deps = [
        ":activation_interface",
        ":runtime_issue",
        "//cel-cpp/base:ast",
        "//cel-cpp/base:data",
        "//cel-cpp/common:native_type",
        "//cel-cpp/common:value",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "runtime_builder",
    hdrs = ["runtime_builder.h"],
    deps = [
        ":function_registry",
        ":runtime",
        ":runtime_options",
        ":type_registry",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "runtime_builder_factory",
    srcs = ["runtime_builder_factory.cc"],
    hdrs = ["runtime_builder_factory.h"],
    deps = [
        ":runtime_builder",
        ":runtime_options",
        "//cel-cpp/internal:noop_delete",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime/internal:runtime_env",
        "//cel-cpp/runtime/internal:runtime_impl",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "standard_runtime_builder_factory",
    srcs = ["standard_runtime_builder_factory.cc"],
    hdrs = ["standard_runtime_builder_factory.h"],
    deps = [
        ":runtime_builder",
        ":runtime_builder_factory",
        ":runtime_options",
        ":standard_functions",
        "//cel-cpp/internal:noop_delete",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "standard_runtime_builder_factory_test",
    srcs = ["standard_runtime_builder_factory_test.cc"],
    deps = [
        ":activation",
        ":runtime",
        ":runtime_issue",
        ":runtime_options",
        ":standard_runtime_builder_factory",
        "//cel-cpp/base:builtins",
        "//cel-cpp/common:source",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_testing",
        "//cel-cpp/extensions:bindings_ext",
        "//cel-cpp/extensions/protobuf:runtime_adapter",
        "//cel-cpp/internal:testing",
        "//cel-cpp/parser",
        "//cel-cpp/parser:macro_registry",
        "//cel-cpp/parser:standard_macros",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "optimized_runtime_builder_factory",
    srcs = ["optimized_runtime_builder_factory.cc"],
    hdrs = ["optimized_runtime_builder_factory.h"],
    deps = [
        ":constant_folding",
        ":reference_resolver",
        ":regex_precompilation",
        ":runtime_builder",
        ":runtime_options",
        ":standard_runtime_builder_factory",
        "//cel-cpp/extensions:select_optimization",
        "//cel-cpp/extensions:set_membership_optimization",
        "//cel-cpp/internal:noop_delete",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "optimized_runtime_builder_factory_test",
    srcs = ["optimized_runtime_builder_factory_test.cc"],
    deps = [
        ":activation",
        ":optimized_runtime_builder_factory",
        ":runtime",
        ":runtime_builder",
        ":runtime_options",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_testing",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/extensions:bindings_ext",
        "//cel-cpp/extensions:comprehensions_v2",
        "//cel-cpp/extensions:comprehensions_v2_functions",
        "//cel-cpp/extensions:sets_functions",
        "//cel-cpp/extensions/protobuf:enum_adapter",
        "//cel-cpp/internal:noop_delete",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@cel_conformance//proto/cel/expr/conformance/proto2:test_all_types_cc_proto",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "standard_functions",
    srcs = ["standard_functions.cc"],
    hdrs = ["standard_functions.h"],
    deps = [
        ":function_registry",
        ":runtime_options",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime/standard:arithmetic_functions",
        "//cel-cpp/runtime/standard:comparison_functions",
        "//cel-cpp/runtime/standard:container_functions",
        "//cel-cpp/runtime/standard:container_membership_functions",
        "//cel-cpp/runtime/standard:equality_functions",
        "//cel-cpp/runtime/standard:logical_functions",
        "//cel-cpp/runtime/standard:regex_functions",
        "//cel-cpp/runtime/standard:string_functions",
        "//cel-cpp/runtime/standard:time_functions",
        "//cel-cpp/runtime/standard:type_conversion_functions",
        "@com_google_absl//absl/status",
    ],
)

cc_library(
    name = "constant_folding",
    srcs = ["constant_folding.cc"],
    hdrs = ["constant_folding.h"],
    deps = [
        ":runtime",
        ":runtime_builder",
        "//cel-cpp/common:typeinfo",
        "//cel-cpp/eval/compiler:constant_folding",
        "//cel-cpp/internal:casts",
        "//cel-cpp/internal:noop_delete",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime/internal:runtime_friend_access",
        "//cel-cpp/runtime/internal:runtime_impl",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "constant_folding_test",
    srcs = ["constant_folding_test.cc"],
    deps = [
        ":activation",
        ":constant_folding",
        ":runtime_builder",
        ":runtime_options",
        ":standard_runtime_builder_factory",
        "//cel-cpp/base:function_adapter",
        "//cel-cpp/common:function_descriptor",
        "//cel-cpp/common:value",
        "//cel-cpp/extensions/protobuf:runtime_adapter",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/parser",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "regex_precompilation",
    srcs = ["regex_precompilation.cc"],
    hdrs = ["regex_precompilation.h"],
    deps = [
        ":runtime",
        ":runtime_builder",
        "//cel-cpp/common:native_type",
        "//cel-cpp/eval/compiler:regex_precompilation_optimization",
        "//cel-cpp/internal:casts",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime/internal:runtime_friend_access",
        "//cel-cpp/runtime/internal:runtime_impl",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
    ],
)

cc_test(
    name = "regex_precompilation_test",
    srcs = ["regex_precompilation_test.cc"],
    deps = [
        ":activation",
        ":constant_folding",
        ":function",
        ":regex_precompilation",
        ":register_function_helper",
        ":runtime_builder",
        ":runtime_options",
        ":standard_runtime_builder_factory",
        "//cel-cpp/base:function_adapter",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:ast_proto",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/extensions/protobuf:runtime_adapter",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/parser",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_cel_spec//proto/cel/expr:checked_cc_proto",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "reference_resolver",
    srcs = ["reference_resolver.cc"],
    hdrs = ["reference_resolver.h"],
    deps = [
        ":runtime",
        ":runtime_builder",
        "//cel-cpp/common:native_type",
        "//cel-cpp/eval/compiler:qualified_reference_resolver",
        "//cel-cpp/internal:casts",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime/internal:runtime_friend_access",
        "//cel-cpp/runtime/internal:runtime_impl",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/log:absl_log",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
    ],
)

cc_test(
    name = "reference_resolver_test",
    srcs = ["reference_resolver_test.cc"],
    deps = [
        ":activation",
        ":reference_resolver",
        ":register_function_helper",
        ":runtime_builder",
        ":runtime_options",
        ":standard_runtime_builder_factory",
        "//cel-cpp/base:function_adapter",
        "//cel-cpp/common:value",
        "//cel-cpp/extensions/protobuf:runtime_adapter",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/parser",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_cel_spec//proto/cel/expr:checked_cc_proto",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "runtime_issue",
    hdrs = ["runtime_issue.h"],
    deps = ["@com_google_absl//absl/status"],
)

cc_library(
    name = "comprehension_vulnerability_check",
    srcs = ["comprehension_vulnerability_check.cc"],
    hdrs = ["comprehension_vulnerability_check.h"],
    deps = [
        ":runtime",
        ":runtime_builder",
        "//cel-cpp/common:native_type",
        "//cel-cpp/eval/compiler:comprehension_vulnerability_check",
        "//cel-cpp/internal:casts",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime/internal:runtime_friend_access",
        "//cel-cpp/runtime/internal:runtime_impl",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
    ],
)

cc_test(
    name = "comprehension_vulnerability_check_test",
    srcs = ["comprehension_vulnerability_check_test.cc"],
    deps = [
        ":comprehension_vulnerability_check",
        ":runtime_builder",
        ":runtime_options",
        ":standard_runtime_builder_factory",
        "//cel-cpp/extensions/protobuf:runtime_adapter",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/parser",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "function_adapter",
    hdrs = ["function_adapter.h"],
    deps = [
        ":function",
        ":register_function_helper",
        "//cel-cpp/common:function_descriptor",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime/internal:function_adapter",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "function_adapter_test",
    srcs = ["function_adapter_test.cc"],
    deps = [
        ":function",
        ":function_adapter",
        "//cel-cpp/common:function_descriptor",
        "//cel-cpp/common:kind",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_testing",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/time",
    ],
)

cc_library(
    name = "optional_types",
    srcs = ["optional_types.cc"],
    hdrs = ["optional_types.h"],
    deps = [
        ":function",
        ":function_registry",
        ":runtime_builder",
        ":runtime_options",
        "//cel-cpp/base:function_adapter",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:casts",
        "//cel-cpp/internal:number",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime/internal:errors",
        "//cel-cpp/runtime/internal:runtime_friend_access",
        "//cel-cpp/runtime/internal:runtime_impl",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:str_format",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:optional",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "optional_types_test",
    srcs = ["optional_types_test.cc"],
    deps = [
        ":activation",
        ":function",
        ":optional_types",
        ":reference_resolver",
        ":runtime",
        ":runtime_builder",
        ":runtime_options",
        ":standard_runtime_builder_factory",
        "//cel-cpp/common:function_descriptor",
        "//cel-cpp/common:kind",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_testing",
        "//cel-cpp/extensions/protobuf:runtime_adapter",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/parser",
        "//cel-cpp/parser:options",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/types:span",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "function",
    hdrs = [
        "function.h",
    ],
    deps = [
        "//cel-cpp/common:value",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "memory_safety_test",
    srcs = ["memory_safety_test.cc"],
    deps = [
        ":activation",
        ":constant_folding",
        ":function_adapter",
        ":optional_types",
        ":reference_resolver",
        ":regex_precompilation",
        ":runtime",
        ":runtime_builder",
        ":runtime_options",
        ":standard_runtime_builder_factory",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/common:value_testing",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:optional",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "@cel_conformance//proto/cel/expr/conformance/proto3:test_all_types_cc_proto",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/memory",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:str_format",
        "@com_google_absl//absl/types:variant",
        "@com_google_protobuf//:any_cc_proto",
        "@com_google_protobuf//:differencer",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "embedder_context",
    hdrs = ["embedder_context.h"],
    deps = [
        "//cel-cpp/common:typeinfo",
        "//cel-cpp/common:value",
        "@com_google_absl//absl/container:inlined_vector",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/types:optional",
    ],
)

cc_test(
    name = "embedder_context_test",
    srcs = ["embedder_context_test.cc"],
    deps = [
        ":embedder_context",
        "//cel-cpp/common:typeinfo",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/types:optional",
    ],
)
