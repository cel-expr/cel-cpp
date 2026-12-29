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
    name = "config",
    srcs = [
        "config.cc",
        "type_info.cc",
    ],
    hdrs = [
        "config.h",
        "type_info.h",
    ],
    deps = [
        "//cel-cpp/common:ast",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:type",
        "//cel-cpp/common:type_kind",
        "//cel-cpp/internal:lexis",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/algorithm:container",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/functional:overload",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/time",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "env",
    srcs = ["env.cc"],
    hdrs = ["env.h"],
    deps = [
        ":config",
        "//cel-cpp/checker:checker_options",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:type_validation",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:container",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:descriptor_pool_type_introspector",
        "//cel-cpp/common:signature",
        "//cel-cpp/common:type",
        "//cel-cpp/common:type_spec_resolver",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/env/internal:ext_registry",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/parser:macro",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "env_runtime",
    srcs = ["env_runtime.cc"],
    hdrs = ["env_runtime.h"],
    deps = [
        ":config",
        "//cel-cpp/common:native_type",
        "//cel-cpp/common:type",
        "//cel-cpp/env/internal:runtime_ext_registry",
        "//cel-cpp/internal:casts",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:reference_resolver",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:runtime_builder_factory",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:standard_functions",
        "//cel-cpp/runtime/internal:runtime_env",
        "//cel-cpp/runtime/internal:runtime_friend_access",
        "//cel-cpp/runtime/internal:runtime_impl",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "env_std_extensions",
    srcs = ["env_std_extensions.cc"],
    hdrs = ["env_std_extensions.h"],
    deps = [
        ":env",
        "//cel-cpp/checker:optional",
        "//cel-cpp/compiler:optional",
        "//cel-cpp/extensions:bindings_ext",
        "//cel-cpp/extensions:comprehensions_v2",
        "//cel-cpp/extensions:encoders",
        "//cel-cpp/extensions:lists_functions",
        "//cel-cpp/extensions:math_ext_decls",
        "//cel-cpp/extensions:network_ext",
        "//cel-cpp/extensions:proto_ext",
        "//cel-cpp/extensions:regex_ext",
        "//cel-cpp/extensions:sets_functions",
        "//cel-cpp/extensions:strings",
    ],
)

cc_library(
    name = "env_yaml",
    srcs = ["env_yaml.cc"],
    hdrs = ["env_yaml.h"],
    copts = [
        "-fexceptions",
    ],
    features = ["-use_header_modules"],
    deps = [
        ":config",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:signature",
        "//cel-cpp/internal:lexis",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:strings",
        "@com_google_absl//absl/algorithm:container",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:str_format",
        "@com_google_absl//absl/time",
        "@com_google_absl//absl/types:span",
        "@yaml-cpp",
    ],
)

cc_library(
    name = "runtime_std_extensions",
    srcs = ["runtime_std_extensions.cc"],
    hdrs = ["runtime_std_extensions.h"],
    deps = [
        ":env_runtime",
        "//cel-cpp/checker:optional",
        "//cel-cpp/env/internal:runtime_ext_registry",
        "//cel-cpp/extensions:encoders",
        "//cel-cpp/extensions:lists_functions",
        "//cel-cpp/extensions:math_ext",
        "//cel-cpp/extensions:math_ext_decls",
        "//cel-cpp/extensions:network_ext",
        "//cel-cpp/extensions:regex_ext",
        "//cel-cpp/extensions:sets_functions",
        "//cel-cpp/extensions:strings",
        "//cel-cpp/runtime:optional_types",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:runtime_options",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
    ],
)

cc_test(
    name = "config_test",
    srcs = ["config_test.cc"],
    deps = [
        ":config",
        "//cel-cpp/common:constant",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_test(
    name = "type_info_test",
    srcs = ["type_info_test.cc"],
    deps = [
        ":config",
        "//cel-cpp/common:type",
        "//cel-cpp/common:type_proto",
        "//cel-cpp/common/ast:metadata",
        "//cel-cpp/internal:proto_matchers",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@com_google_absl//absl/status",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "env_test",
    srcs = ["env_test.cc"],
    deps = [
        ":config",
        ":env",
        "//cel-cpp/checker:type_check_issue",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/compiler",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/parser:macro",
        "//cel-cpp/parser:macro_expr_factory",
        "//cel-cpp/parser:parser_interface",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:reference_resolver",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/time",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "env_runtime_test",
    srcs = ["env_runtime_test.cc"],
    deps = [
        ":config",
        ":env",
        ":env_runtime",
        ":env_std_extensions",
        ":env_yaml",
        ":runtime_std_extensions",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:native_type",
        "//cel-cpp/common:source",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/compiler",
        "//cel-cpp/extensions:math_ext",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:runtime_options",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "env_std_extensions_test",
    srcs = ["env_std_extensions_test.cc"],
    deps = [
        ":config",
        ":env",
        ":env_std_extensions",
        "//cel-cpp/compiler",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_test(
    name = "env_yaml_test",
    srcs = ["env_yaml_test.cc"],
    deps = [
        ":config",
        ":env_yaml",
        "//cel-cpp/common:constant",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:str_format",
        "@com_google_absl//absl/time",
    ],
)

cc_test(
    name = "runtime_std_extensions_test",
    srcs = ["runtime_std_extensions_test.cc"],
    deps = [
        ":config",
        ":env",
        ":env_runtime",
        ":env_std_extensions",
        ":runtime_std_extensions",
        "//cel-cpp/checker:optional",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:value",
        "//cel-cpp/compiler",
        "//cel-cpp/extensions:lists_functions",
        "//cel-cpp/extensions:math_ext_decls",
        "//cel-cpp/extensions:network_ext",
        "//cel-cpp/extensions:strings",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "@com_google_absl//absl/algorithm:container",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_protobuf//:protobuf",
    ],
)
