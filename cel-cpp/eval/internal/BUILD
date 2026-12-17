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
    name = "interop",
    hdrs = ["interop.h"],
    deps = ["//cel-cpp/common:legacy_value"],
)

cc_library(
    name = "cel_value_equal",
    srcs = ["cel_value_equal.cc"],
    hdrs = ["cel_value_equal.h"],
    deps = [
        "//cel-cpp/common:kind",
        "//cel-cpp/eval/public:cel_number",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public:message_wrapper",
        "//cel-cpp/eval/public/structs:legacy_type_adapter",
        "//cel-cpp/eval/public/structs:legacy_type_info_apis",
        "//cel-cpp/internal:number",
        "@com_google_absl//absl/time",
        "@com_google_absl//absl/types:optional",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "cel_value_equal_test",
    srcs = ["cel_value_equal_test.cc"],
    deps = [
        ":cel_value_equal",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public:message_wrapper",
        "//cel-cpp/eval/public/containers:container_backed_list_impl",
        "//cel-cpp/eval/public/containers:container_backed_map_impl",
        "//cel-cpp/eval/public/structs:cel_proto_wrapper",
        "//cel-cpp/eval/public/structs:trivial_legacy_type_info",
        "//cel-cpp/eval/testutil:test_message_cc_proto",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/time",
        "@com_google_absl//absl/types:span",
        "@com_google_googleapis//google/rpc/context:attribute_context_cc_proto",
        "@com_google_protobuf//:any_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "errors",
    srcs = ["errors.cc"],
    hdrs = ["errors.h"],
    deps = [
        "//cel-cpp/runtime/internal:errors",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "adapter_activation_impl",
    srcs = ["adapter_activation_impl.cc"],
    hdrs = ["adapter_activation_impl.h"],
    deps = [
        ":interop",
        "//cel-cpp/base:attribute_matcher",
        "//cel-cpp/common:value",
        "//cel-cpp/eval/public:base_activation",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime:activation_interface",
        "//cel-cpp/runtime:function_overload_reference",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:optional",
        "@com_google_protobuf//:protobuf",
    ],
)
