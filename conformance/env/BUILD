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
load(
    "//conformance/env:env_conformance_test.bzl",
    "cel_env_conformance_test",
)

package(default_visibility = ["//visibility:public"])

cc_library(
    name = "yaml_matcher",
    testonly = True,
    srcs = ["yaml_matcher.cc"],
    hdrs = ["yaml_matcher.h"],
    copts = [
        "-fexceptions",
    ],
    features = ["-use_header_modules"],
    deps = [
        "//cel-cpp/internal:testing_no_main",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/strings",
        "@yaml-cpp",
    ],
)

cc_test(
    name = "yaml_matcher_test",
    srcs = ["yaml_matcher_test.cc"],
    deps = [
        ":yaml_matcher",
        "//cel-cpp/internal:testing",
    ],
)

cc_library(
    name = "env_conformance_test_lib",
    testonly = True,
    srcs = ["env_conformance_test.cc"],
    deps = [
        ":yaml_matcher",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:ast_proto",
        "//cel-cpp/common:value",
        "//cel-cpp/common/internal:value_conversion",
        "//cel-cpp/compiler",
        "//cel-cpp/env",
        "//cel-cpp/env:config",
        "//cel-cpp/env:env_runtime",
        "//cel-cpp/env:env_std_extensions",
        "//cel-cpp/env:env_yaml",
        "//cel-cpp/env:runtime_std_extensions",
        "//cel-cpp/internal:runfiles",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/internal:testing_no_main",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//conformance:utils",
        "@cel_conformance//proto/cel/expr/conformance/proto2:test_all_types_cc_proto",
        "@cel_conformance//proto/cel/expr/conformance/proto3:test_all_types_cc_proto",
        "@cel_conformance//proto/cel/expr/conformance/test:suite_cc_proto",
        "@cel_conformance//proto/cel/expr/conformance/test/env:suite_cc_proto",
        "@com_google_absl//absl/flags:flag",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:span",
        "@com_google_cel_spec//proto/cel/expr:checked_cc_proto",
        "@com_google_cel_spec//proto/cel/expr:value_cc_proto",
        "@com_google_protobuf//:differencer",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//src/google/protobuf/io",
    ],
    alwayslink = True,
)

_ALL_TESTS = [
    "@cel_conformance//tests/env:testdata/type_signatures.textproto",
]

_TESTS_TO_SKIP = [
    # Skip until cel-cpp canonicalizes type<dyn> to bare type and type{}.
    "type_signatures/type/type",
]

cel_env_conformance_test(
    name = "env_conformance_test",
    skip_tests = _TESTS_TO_SKIP,
    test_files = _ALL_TESTS,
)

cel_env_conformance_test(
    name = "env_conformance_skip_test",
    skip_tests = _TESTS_TO_SKIP + [
        "type_signatures/primitives/bool",
        "type_signatures/timestamp",
    ],
    test_files = _ALL_TESTS,
)
