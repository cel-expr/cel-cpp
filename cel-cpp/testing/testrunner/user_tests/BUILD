load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("//cel-cpp/testing/testrunner:cel_cc_test.bzl", "cel_cc_test")

package(default_visibility = ["//visibility:public"])

cc_library(
    name = "simple_user_test",
    testonly = True,
    srcs = ["simple.cc"],
    deps = [
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:ast_proto",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "//cel-cpp/testing/testrunner:cel_expression_source",
        "//cel-cpp/testing/testrunner:cel_test_context",
        "//cel-cpp/testing/testrunner:cel_test_factories",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/log:absl_log",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_cel_spec//proto/cel/expr:checked_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
    alwayslink = True,
)

cc_library(
    name = "raw_expression_user_test",
    testonly = True,
    srcs = ["raw_expression_test.cc"],
    deps = [
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "//cel-cpp/testing/testrunner:cel_expression_source",
        "//cel-cpp/testing/testrunner:cel_test_context",
        "//cel-cpp/testing/testrunner:cel_test_factories",
        "@cel_conformance//proto/cel/expr/conformance/test:suite_cc_proto",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
    alwayslink = True,
)

cc_library(
    name = "raw_expr_and_cel_file_test",
    testonly = True,
    srcs = ["raw_expr_and_cel_file_test.cc"],
    deps = [
        "//cel-cpp/checker:type_checker_builder",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "//cel-cpp/testing/testrunner:cel_test_context",
        "//cel-cpp/testing/testrunner:cel_test_factories",
        "@cel_conformance//proto/cel/expr/conformance/test:suite_cc_proto",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/log:absl_log",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
    alwayslink = True,
)

cc_library(
    name = "checked_expr_user_test",
    testonly = True,
    srcs = ["checked_expr_test.cc"],
    deps = [
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:runtime_builder",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "//cel-cpp/testing/testrunner:cel_test_context",
        "//cel-cpp/testing/testrunner:cel_test_factories",
        "@cel_conformance//proto/cel/expr/conformance/test:suite_cc_proto",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/log:absl_log",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_protobuf//:protobuf",
    ],
    alwayslink = True,
)

cel_cc_test(
    name = "simple_test",
    enable_coverage = True,
    filegroup = "//cel-cpp/testing/testrunner/resources",
    test_data_path = "//cel-cpp/testing/testrunner/resources",
    test_suite = "simple_tests.textproto",
    deps = [
        ":simple_user_test",
    ],
)

cel_cc_test(
    name = "simple_test_with_custom_test_suite",
    enable_coverage = True,
    filegroup = "//cel-cpp/testing/testrunner/resources",
    test_data_path = "//cel-cpp/testing/testrunner/resources",
    deps = [
        ":simple_user_test",
    ],
)

cel_cc_test(
    name = "raw_expression_test_with_custom_test_suite",
    enable_coverage = True,
    deps = [
        ":raw_expression_user_test",
    ],
)

cel_cc_test(
    name = "subtraction_raw_expr_test",
    cel_expr = "x - y",
    is_raw_expr = True,
    deps = [
        ":raw_expr_and_cel_file_test",
    ],
)

cel_cc_test(
    name = "subtraction_cel_file_test",
    cel_expr = "test.cel",
    test_data_path = "//cel-cpp/testing/testrunner/resources",
    deps = [
        ":raw_expr_and_cel_file_test",
    ],
)
