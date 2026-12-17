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
    name = "parser",
    srcs = [
        "parser.cc",
    ],
    hdrs = [
        "parser.h",
    ],
    deps = [
        ":macro",
        ":macro_registry",
        ":options",
        ":parser_interface",
        ":source_factory",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:source",
        "//cel-cpp/common/ast:expr_proto",
        "//cel-cpp/common/ast:source_info_proto",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/parser/internal:antlr_parser",
        "//cel-cpp/parser/internal:pratt_parser",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
    ],
)

cc_library(
    name = "pratt_parser",
    srcs = [
        "parser.cc",
    ],
    hdrs = [
        "parser.h",
    ],
    defines = [
        "EXCLUDE_CEL_ANTLR_PARSER",
    ],
    deps = [
        ":macro",
        ":macro_registry",
        ":options",
        ":parser_interface",
        ":source_factory",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:source",
        "//cel-cpp/common/ast:expr_proto",
        "//cel-cpp/common/ast:source_info_proto",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/parser/internal:pratt_parser",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
    ],
)

cc_library(
    name = "macro",
    srcs = [
        "macro.cc",
    ],
    hdrs = [
        "macro.h",
    ],
    deps = [
        ":macro_expr_factory",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:operators",
        "//cel-cpp/internal:lexis",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:span",
    ],
)

cc_library(
    name = "macro_registry",
    srcs = [
        "macro_registry.cc",
    ],
    hdrs = [
        "macro_registry.h",
    ],
    deps = [
        ":macro",
        "@com_google_absl//absl/container:flat_hash_map",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:span",
    ],
)

cc_test(
    name = "macro_registry_test",
    srcs = ["macro_registry_test.cc"],
    deps = [
        ":macro",
        ":macro_registry",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/types:optional",
    ],
)

cc_library(
    name = "macro_expr_factory",
    srcs = ["macro_expr_factory.cc"],
    hdrs = ["macro_expr_factory.h"],
    deps = [
        "//cel-cpp/common:constant",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:expr_factory",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/functional:overload",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:optional",
        "@com_google_absl//absl/types:variant",
    ],
)

cc_test(
    name = "macro_expr_factory_test",
    srcs = ["macro_expr_factory_test.cc"],
    deps = [
        ":macro_expr_factory",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:expr_factory",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
    ],
)

cc_library(
    name = "source_factory",
    hdrs = [
        "source_factory.h",
    ],
    deps = [
        "@com_google_absl//absl/container:flat_hash_map",
    ],
)

cc_library(
    name = "options",
    hdrs = ["options.h"],
    deps = [
        "//cel-cpp/parser/internal:options",
        "@com_google_absl//absl/base:core_headers",
    ],
)

cc_test(
    name = "parser_test",
    srcs = ["parser_test.cc"],
    deps = [
        ":macro",
        ":options",
        ":parser",
        ":parser_interface",
        ":source_factory",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:expr_printer",
        "//cel-cpp/common:source",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/algorithm:container",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:str_format",
        "@com_google_absl//absl/types:optional",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
    ],
)

cc_test(
    name = "pratt_parser_test",
    srcs = ["parser_test.cc"],
    defines = [
        "EXCLUDE_CEL_ANTLR_PARSER",
    ],
    deps = [
        ":macro",
        ":options",
        ":parser_interface",
        ":pratt_parser",
        ":source_factory",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:expr_printer",
        "//cel-cpp/common:source",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/algorithm:container",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:str_format",
        "@com_google_absl//absl/types:optional",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
    ],
)

cc_test(
    name = "parser_benchmarks",
    srcs = ["parser_benchmarks.cc"],
    tags = ["benchmark"],
    deps = [
        ":macro",
        ":options",
        ":parser",
        ":source_factory",
        "//cel-cpp/common:constant",
        "//cel-cpp/common:expr",
        "//cel-cpp/common:expr_printer",
        "//cel-cpp/common:source",
        "//cel-cpp/internal:benchmark",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/algorithm:container",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:str_format",
        "@com_google_absl//absl/types:optional",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
    ],
)

cc_library(
    name = "standard_macros",
    srcs = ["standard_macros.cc"],
    hdrs = ["standard_macros.h"],
    deps = [
        ":macro",
        ":macro_registry",
        ":options",
        "//cel-cpp/internal:status_macros",
        "@com_google_absl//absl/status",
    ],
)

cc_library(
    name = "parser_interface",
    hdrs = ["parser_interface.h"],
    deps = [
        ":macro",
        ":options",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:source",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/functional:any_invocable",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_library(
    name = "parser_subset_factory",
    srcs = ["parser_subset_factory.cc"],
    hdrs = ["parser_subset_factory.h"],
    deps = [
        ":macro",
        ":parser_interface",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
    ],
)

cc_test(
    name = "standard_macros_test",
    srcs = ["standard_macros_test.cc"],
    deps = [
        ":macro_registry",
        ":options",
        ":parser",
        ":standard_macros",
        "//cel-cpp/common:source",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
    ],
)
