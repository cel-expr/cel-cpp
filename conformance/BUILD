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
load("//conformance:run.bzl", "gen_conformance_tests")

package(default_visibility = ["//visibility:public"])

licenses(["notice"])

cc_library(
    name = "service",
    testonly = True,
    srcs = ["service.cc"],
    hdrs = ["service.h"],
    deps = [
        "//cel-cpp/checker:checker_options",
        "//cel-cpp/checker:optional",
        "//cel-cpp/checker:standard_library",
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:type_checker_builder_factory",
        "//cel-cpp/common:ast",
        "//cel-cpp/common:ast_proto",
        "//cel-cpp/common:decl_proto_v1alpha1",
        "//cel-cpp/common:source",
        "//cel-cpp/common:value",
        "//cel-cpp/common/internal:value_conversion",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:builtin_func_registrar",
        "//cel-cpp/eval/public:cel_expr_builder_factory",
        "//cel-cpp/eval/public:cel_expression",
        "//cel-cpp/eval/public:cel_options",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public:transform_utility",
        "//cel-cpp/extensions:bindings_ext",
        "//cel-cpp/extensions:comprehensions_v2",
        "//cel-cpp/extensions:comprehensions_v2_functions",
        "//cel-cpp/extensions:comprehensions_v2_macros",
        "//cel-cpp/extensions:encoders",
        "//cel-cpp/extensions:lists_functions",
        "//cel-cpp/extensions:math_ext",
        "//cel-cpp/extensions:math_ext_decls",
        "//cel-cpp/extensions:math_ext_macros",
        "//cel-cpp/extensions:network_ext",
        "//cel-cpp/extensions:proto_ext",
        "//cel-cpp/extensions:select_optimization",
        "//cel-cpp/extensions:set_membership_optimization",
        "//cel-cpp/extensions:sets_functions",
        "//cel-cpp/extensions:strings",
        "//cel-cpp/extensions/protobuf:enum_adapter",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/parser",
        "//cel-cpp/parser:macro_registry",
        "//cel-cpp/parser:options",
        "//cel-cpp/parser:standard_macros",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:constant_folding",
        "//cel-cpp/runtime:optional_types",
        "//cel-cpp/runtime:reference_resolver",
        "//cel-cpp/runtime:regex_precompilation",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "//cel-cpp/testutil:test_macros",
        "@cel_conformance//proto/cel/expr/conformance/proto2:test_all_types_cc_proto",
        "@cel_conformance//proto/cel/expr/conformance/proto3:test_all_types_cc_proto",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/memory",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:cord",
        "@com_google_cel_spec//proto/cel/expr:checked_cc_proto",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_cel_spec//proto/cel/expr:value_cc_proto",
        "@com_google_googleapis//google/api/expr/conformance/v1alpha1:conformance_cc_proto",
        "@com_google_googleapis//google/api/expr/v1alpha1:checked_cc_proto",
        "@com_google_googleapis//google/rpc:code_cc_proto",
        "@com_google_googleapis//google/rpc:status_cc_proto",
        "@com_google_protobuf//:duration_cc_proto",
        "@com_google_protobuf//:empty_cc_proto",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:struct_cc_proto",
        "@com_google_protobuf//:timestamp_cc_proto",
    ],
)

cc_library(
    name = "run",
    testonly = True,
    srcs = ["run.cc"],
    deps = [
        ":service",
        ":utils",
        "//cel-cpp/internal:runfiles",
        "//cel-cpp/internal:testing_no_main",
        "@cel_conformance//proto/cel/expr/conformance/test:simple_cc_proto",
        "@com_google_absl//absl/flags:flag",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:cord",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
        "@com_google_cel_spec//proto/cel/expr:checked_cc_proto",
        "@com_google_cel_spec//proto/cel/expr:value_cc_proto",
        "@com_google_googleapis//google/api/expr/conformance/v1alpha1:conformance_cc_proto",
        "@com_google_googleapis//google/api/expr/v1alpha1:checked_cc_proto",
        "@com_google_googleapis//google/rpc:code_cc_proto",
        "@com_google_protobuf//:differencer",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//src/google/protobuf/io",
    ],
    alwayslink = True,
)

cc_library(
    name = "utils",
    testonly = True,
    hdrs = ["utils.h"],
    deps = [
        "//cel-cpp/internal:testing_no_main",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_cel_spec//proto/cel/expr:value_cc_proto",
        "@com_google_protobuf//:differencer",
        "@com_google_protobuf//:protobuf",
    ],
)

_ALL_TESTS = [
    "@cel_conformance//tests/simple:testdata/basic.textproto",
    "@cel_conformance//tests/simple:testdata/bindings_ext.textproto",
    "@cel_conformance//tests/simple:testdata/comparisons.textproto",
    "@cel_conformance//tests/simple:testdata/conversions.textproto",
    "@cel_conformance//tests/simple:testdata/dynamic.textproto",
    "@cel_conformance//tests/simple:testdata/encoders_ext.textproto",
    "@cel_conformance//tests/simple:testdata/enums.textproto",
    "@cel_conformance//tests/simple:testdata/fields.textproto",
    "@cel_conformance//tests/simple:testdata/fp_math.textproto",
    "@cel_conformance//tests/simple:testdata/integer_math.textproto",
    "@cel_conformance//tests/simple:testdata/lists.textproto",
    "@cel_conformance//tests/simple:testdata/lists_ext.textproto",
    "@cel_conformance//tests/simple:testdata/logic.textproto",
    "@cel_conformance//tests/simple:testdata/macros.textproto",
    "@cel_conformance//tests/simple:testdata/macros2.textproto",
    "@cel_conformance//tests/simple:testdata/math_ext.textproto",
    "@cel_conformance//tests/simple:testdata/namespace.textproto",
    "@cel_conformance//tests/simple:testdata/network_ext.textproto",
    "@cel_conformance//tests/simple:testdata/optionals.textproto",
    "@cel_conformance//tests/simple:testdata/parse.textproto",
    "@cel_conformance//tests/simple:testdata/plumbing.textproto",
    "@cel_conformance//tests/simple:testdata/proto2.textproto",
    "@cel_conformance//tests/simple:testdata/proto2_ext.textproto",
    "@cel_conformance//tests/simple:testdata/proto3.textproto",
    "@cel_conformance//tests/simple:testdata/string.textproto",
    "@cel_conformance//tests/simple:testdata/string_ext.textproto",
    "@cel_conformance//tests/simple:testdata/timestamps.textproto",
    "@cel_conformance//tests/simple:testdata/unknowns.textproto",
    "@cel_conformance//tests/simple:testdata/wrappers.textproto",
    "@cel_conformance//tests/simple:testdata/block_ext.textproto",
    "@cel_conformance//tests/simple:testdata/sets_ext.textproto",
    "@cel_conformance//tests/simple:testdata/type_deduction.textproto",
]

_TESTS_TO_SKIP = [
    # Tests which require spec changes.
    # TODO(issues/93): Deprecate Duration.getMilliseconds.
    "timestamps/duration_converters/get_milliseconds",

    # Broken test cases which should be supported.
    # TODO(issues/97): Parse-only qualified variable lookup "x.y" with binding "x.y" or "y" within container "x" fails
    # NOTE: These tests have `disable_check: true` in their definition, making them force parse-only behavior even in checked mode test runs.
    "fields/qualified_identifier_resolution/qualified_identifier_resolution_unchecked",
    "namespace/namespace/self_eval_container_lookup_unchecked",

    # Skip until fixed.
    "fields/qualified_identifier_resolution/map_value_repeat_key_heterogeneous",

    # Skip until C++ map membership (`in`) returns false instead of an overload error for non-key dynamic LHS types.
    "comparisons/in_map_literal/bytes_not_in_constant_map",
    "comparisons/in_map_literal/list_not_in_constant_map",
    "comparisons/in_map_literal/map_not_in_constant_map",
    "comparisons/in_map_literal/bytes_not_in_map_unchecked",
    "comparisons/in_map_literal/list_not_in_map_unchecked",
    "comparisons/in_map_literal/map_not_in_map_unchecked",

    # Skip until duration/timestamp range and proto wrapper validation is updated for spec parity.
    "timestamps/timestamp_arithmetic/add_duration_to_duration_max",
    "timestamps/timestamp_arithmetic/subtract_duration_from_duration_min",
    "timestamps/timestamp_arithmetic/subtract_max_duration_from_max_time",
    "timestamps/timestamp_range/sub_time_duration_over",
    "timestamps/timestamp_range/sub_time_duration_under",
    "wrappers/duration/nanos_over",
    "wrappers/duration/nanos_under",
    "wrappers/duration/negative_seconds_positive_nanos",
    "wrappers/duration/positive_seconds_negative_nanos",
    "wrappers/duration/seconds_over",
    "wrappers/duration/seconds_under",
    "wrappers/timestamp/nanos_over",
    "wrappers/timestamp/nanos_under",
    "wrappers/timestamp/negative_seconds_negative_nanos",
    "wrappers/timestamp/seconds_over",
    "wrappers/timestamp/seconds_under",

    # Future features for CEL 1.0
    # TODO(issues/119): Strong typing support for enums, specified but not implemented.
    "enums/strong_proto2",
    "enums/strong_proto3",

    # These depend on legacy US/ timezones. It's spotty if these are included with a normally
    # configured timezone database.
    "timestamps/timestamp_selectors_tz/getDayOfMonth_name_pos",
    "timestamps/timestamp_selectors_tz/getDayOfYear",
    # These depend on using charconv (or equivalent) to format doubles with shortest possible
    # precision to preserve value. Not available on older compilers where we just use absl::Format.
    # We should probably update the spec to allow different formats that parse to the same value.
    "conversions/string/double_hard",

    # TODO(b/587502954): Either update the conformance test to avoid asserting
    # type-checking errors or update the C++ conformance harness to support
    # expected compile-time type-checking errors. SimpleTest specifies
    # eval_error while disable_check is false, which triggers a compile-time
    # type-check error before evaluation.
    "network_ext/ip_type/is_ip_cidr_compile_error",
]

_TESTS_TO_SKIP_PARSE_ONLY = [
    # TODO(issues/97): Parse-only qualified variable lookup "x.y" with binding "x.y" or "y" within container "x" fails.
    "namespace/namespace_shadowing/basic",
    "namespace/namespace_shadowing/comprehension_shadowing_namespaced_selector_disambiguation",
    "fields/qualified_identifier_resolution/qualified_ident",
    "fields/qualified_identifier_resolution/map_field_select",
    "fields/qualified_identifier_resolution/ident_with_longest_prefix_check",
    "namespace/qualified/self_eval_qualified_lookup",
    "namespace/namespace/self_eval_container_lookup",
    "type_deductions",
]

_TESTS_TO_SKIP_MODERN = _TESTS_TO_SKIP

_TESTS_TO_SKIP_MODERN_DASHBOARD = [
    # Future features for CEL 1.0
    # TODO(issues/119): Strong typing support for enums, specified but not implemented.
    "enums/strong_proto2",
    "enums/strong_proto3",

    # TODO(b/587502954): Either update the conformance test to avoid asserting
    # type-checking errors or update the C++ conformance harness to support
    # expected compile-time type-checking errors. SimpleTest specifies
    # eval_error while disable_check is false, which triggers a compile-time
    # type-check error before evaluation.
    "network_ext/ip_type/is_ip_cidr_compile_error",
]

_TESTS_TO_SKIP_LEGACY = _TESTS_TO_SKIP + [
    # Legacy value does not support optional_type.
    "optionals/optionals",
    # These use the optional index syntax or the optMap / optFlatMap macros, which aren't enabled
    # for the legacy conformance service.
    "type_deductions/dyn_type_parameter_unification/dyn_optional_nested_optflatmap_or_value",
    "type_deductions/dyn_type_parameter_unification/dyn_optional_none_optmap_or_value",
    "type_deductions/dyn_type_parameter_unification/dyn_optional_of_optflatmap_or_value",
    "type_deductions/dyn_type_parameter_unification/dyn_optional_of_optmap_or_value",
    "type_deductions/dyn_type_parameter_unification/dyn_optional_or_value_optindex",
    "type_deductions/dyn_type_parameter_unification/optional_none_optflatmap_or_value",
    "type_deductions/dyn_type_parameter_unification/optional_none_optmap_or_value",

    # TODO(uncreated-issue/81): Fix null assignment to a field
    "proto2/set_null/list_value",
    "proto2/set_null/single_struct",
    "proto3/set_null/list_value",
    "proto3/set_null/single_struct",

    # no optional support for legacy types
    "block_ext/basic/optional_list",
    "block_ext/basic/optional_map",
    "block_ext/basic/optional_map_chained",
    "block_ext/basic/optional_message",

    # lists_ext not implemented for legacy evaluator
    "lists_ext",

    # network_ext requires OpaqueValue which is unsupported in legacy evaluator.
    "network_ext",
]

_TESTS_TO_SKIP_LEGACY_DASHBOARD = [
    # Future features for CEL 1.0
    # TODO(issues/119): Strong typing support for enums, specified but not implemented.
    "enums/strong_proto2",
    "enums/strong_proto3",

    # Legacy value does not support optional_type.
    "optionals/optionals",

    # network_ext requires OpaqueValue which is unsupported in legacy evaluator.
    "network_ext",
]

# Generates a bunch of `cc_test` whose names follow the pattern
# `conformance_(...)_{pratt|antlr}_{optimized|unoptimized}`.
gen_conformance_tests(
    name = "conformance_parse_only",
    data = _ALL_TESTS,
    modern = True,
    skip_tests = _TESTS_TO_SKIP_MODERN + _TESTS_TO_SKIP_PARSE_ONLY,
)

gen_conformance_tests(
    name = "conformance_legacy_parse_only",
    data = _ALL_TESTS,
    modern = False,
    skip_tests = _TESTS_TO_SKIP_LEGACY + _TESTS_TO_SKIP_PARSE_ONLY,
)

gen_conformance_tests(
    name = "conformance_checked",
    checked = True,
    data = _ALL_TESTS,
    modern = True,
    skip_tests = _TESTS_TO_SKIP_MODERN,
)

gen_conformance_tests(
    name = "conformance_legacy_checked",
    checked = True,
    data = _ALL_TESTS,
    modern = False,
    skip_tests = _TESTS_TO_SKIP_LEGACY,
)

# select optimization is only supported for checked expressions.
gen_conformance_tests(
    name = "conformance_legacy_select_opt",
    checked = True,
    data = _ALL_TESTS,
    extended_optimizations = True,
    modern = False,
    skip_tests = _TESTS_TO_SKIP_LEGACY,
)

gen_conformance_tests(
    name = "conformance_select_opt",
    checked = True,
    data = _ALL_TESTS,
    extended_optimizations = True,
    modern = True,
    skip_tests = _TESTS_TO_SKIP_MODERN,
)

gen_conformance_tests(
    name = "conformance_variadic",
    checked = True,
    data = _ALL_TESTS,
    enable_variadic_logical_operators = True,
    modern = True,
    skip_tests = _TESTS_TO_SKIP_MODERN,
)

gen_conformance_tests(
    name = "conformance_legacy_variadic",
    checked = True,
    data = _ALL_TESTS,
    enable_variadic_logical_operators = True,
    modern = False,
    skip_tests = _TESTS_TO_SKIP_LEGACY,
)

# Generates a bunch of `cc_test` whose names follow the pattern
# `conformance_dashboard_..._{pratt|antlr}_{optimized|unoptimized}`.
gen_conformance_tests(
    name = "conformance_dashboard_parse_only",
    dashboard = True,
    data = _ALL_TESTS,
    modern = True,
    skip_tests = _TESTS_TO_SKIP_MODERN_DASHBOARD + ["type_deductions"],
    tags = [
        "guitar",
        "notap",
    ],
)

gen_conformance_tests(
    name = "conformance_dashboard_checked",
    checked = True,
    dashboard = True,
    data = _ALL_TESTS,
    modern = True,
    skip_tests = _TESTS_TO_SKIP_MODERN_DASHBOARD,
    tags = [
        "guitar",
        "notap",
    ],
)

gen_conformance_tests(
    name = "conformance_dashboard_legacy_parse_only",
    dashboard = True,
    data = _ALL_TESTS,
    modern = False,
    skip_tests = _TESTS_TO_SKIP_LEGACY_DASHBOARD + ["type_deductions"],
    tags = [
        "guitar",
        "notap",
    ],
)
