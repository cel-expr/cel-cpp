# Copyright 2023 Google LLC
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
    # Internals for cel/runtime.
    default_visibility = ["//visibility:public"],
)

licenses(["notice"])

cc_library(
    name = "runtime_friend_access",
    hdrs = ["runtime_friend_access.h"],
    deps = [
        "//cel-cpp/common:native_type",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:runtime_builder",
    ],
)

cc_library(
    name = "runtime_env",
    srcs = ["runtime_env.cc"],
    hdrs = ["runtime_env.h"],
    deps = [
        "//cel-cpp/eval/public:cel_function_registry",
        "//cel-cpp/eval/public:cel_type_registry",
        "//cel-cpp/internal:noop_delete",
        "//cel-cpp/internal:well_known_types",
        "//cel-cpp/runtime:function_registry",
        "//cel-cpp/runtime:type_registry",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/synchronization",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "runtime_impl",
    srcs = ["runtime_impl.cc"],
    hdrs = ["runtime_impl.h"],
    deps = [
        ":runtime_env",
        "//cel-cpp/base:ast",
        "//cel-cpp/base:data",
        "//cel-cpp/common:native_type",
        "//cel-cpp/common:value",
        "//cel-cpp/eval/compiler:flat_expr_builder",
        "//cel-cpp/eval/eval:evaluator_core",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:well_known_types",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation_interface",
        "//cel-cpp/runtime:function_registry",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:type_registry",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "convert_constant",
    srcs = ["convert_constant.cc"],
    hdrs = ["convert_constant.h"],
    deps = [
        "//cel-cpp/common:constant",
        "//cel-cpp/common:value",
        "//cel-cpp/eval/internal:errors",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/time",
        "@com_google_absl//absl/types:variant",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "errors",
    srcs = ["errors.cc"],
    hdrs = ["errors.h"],
    deps = [
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:cord",
        "@com_google_absl//absl/time",
    ],
)

cc_library(
    name = "issue_collector",
    hdrs = ["issue_collector.h"],
    deps = [
        "//cel-cpp/runtime:runtime_issue",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/types:span",
    ],
)

cc_test(
    name = "issue_collector_test",
    srcs = ["issue_collector_test.cc"],
    deps = [
        ":issue_collector",
        "//cel-cpp/internal:testing",
        "//cel-cpp/runtime:runtime_issue",
        "@com_google_absl//absl/status",
    ],
)

cc_library(
    name = "function_adapter",
    hdrs = [
        "function_adapter.h",
    ],
    deps = [
        "//cel-cpp/common:kind",
        "//cel-cpp/common:value",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/time",
    ],
)

cc_test(
    name = "function_adapter_test",
    srcs = ["function_adapter_test.cc"],
    deps = [
        ":function_adapter",
        "//cel-cpp/common:kind",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/time",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "runtime_env_testing",
    testonly = True,
    srcs = ["runtime_env_testing.cc"],
    hdrs = ["runtime_env_testing.h"],
    deps = [
        ":runtime_env",
        "//cel-cpp/internal:noop_delete",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/internal:testing_message_factory",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/log:die_if_null",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "legacy_runtime_type_provider",
    srcs = ["legacy_runtime_type_provider.cc"],
    hdrs = ["legacy_runtime_type_provider.h"],
    deps = [
        ":runtime_type_provider",
        "//cel-cpp/common:legacy_value",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "legacy_runtime_type_provider_test",
    srcs = ["legacy_runtime_type_provider_test.cc"],
    deps = [
        ":legacy_runtime_type_provider",
        ":runtime_type_provider",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/internal:testing_message_factory",
        "@cel_conformance//proto/cel/expr/conformance/proto3:test_all_types_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "runtime_type_provider",
    srcs = ["runtime_type_provider.cc"],
    hdrs = ["runtime_type_provider.h"],
    deps = [
        "//cel-cpp/common:descriptor_pool_type_introspector",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:optional",
        "@com_google_protobuf//:protobuf",
    ],
)
