# This package contains CEL evaluator tests (end-to-end, benchmark etc.)
#
#

load("@com_google_protobuf//bazel:cc_proto_library.bzl", "cc_proto_library")
load("@com_google_protobuf//bazel:proto_library.bzl", "proto_library")
load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")

package(default_visibility = ["//visibility:public"])

licenses(["notice"])

exports_files(["LICENSE"])

cc_test(
    name = "benchmark_test",
    srcs = [
        "benchmark_test.cc",
    ],
    tags = [
        "benchmark",
        "manual",
    ],
    deps = [
        ":request_context_cc_proto",
        "//cel-cpp/common:ast_proto",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:type",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:builtin_func_registrar",
        "//cel-cpp/eval/public:cel_expr_builder_factory",
        "//cel-cpp/eval/public:cel_expression",
        "//cel-cpp/eval/public:cel_options",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public/containers:container_backed_list_impl",
        "//cel-cpp/eval/public/containers:container_backed_map_impl",
        "//cel-cpp/eval/public/structs:cel_proto_wrapper",
        "//cel-cpp/internal:benchmark",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/parser",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/container:btree",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/container:node_hash_set",
        "@com_google_absl//absl/flags:flag",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:span",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_googleapis//google/rpc/context:attribute_context_cc_proto",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:struct_cc_proto",
    ],
)

cc_test(
    name = "modern_benchmark_test",
    srcs = [
        "modern_benchmark_test.cc",
    ],
    tags = [
        "benchmark",
        "manual",
    ],
    deps = [
        ":request_context_cc_proto",
        "//cel-cpp/base:attributes",
        "//cel-cpp/checker:validation_result",
        "//cel-cpp/common:decl",
        "//cel-cpp/common:legacy_value",
        "//cel-cpp/common:native_type",
        "//cel-cpp/common:type",
        "//cel-cpp/common:value",
        "//cel-cpp/compiler",
        "//cel-cpp/compiler:compiler_factory",
        "//cel-cpp/compiler:standard_library",
        "//cel-cpp/extensions:comprehensions_v2_functions",
        "//cel-cpp/extensions:comprehensions_v2_macros",
        "//cel-cpp/extensions/protobuf:runtime_adapter",
        "//cel-cpp/internal:benchmark",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/parser",
        "//cel-cpp/parser:macro_registry",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:constant_folding",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "@com_google_absl//absl/base:core_headers",
        "@com_google_absl//absl/base:nullability",
        "@com_google_absl//absl/container:btree",
        "@com_google_absl//absl/container:flat_hash_set",
        "@com_google_absl//absl/container:node_hash_set",
        "@com_google_absl//absl/flags:flag",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_googleapis//google/rpc/context:attribute_context_cc_proto",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:struct_cc_proto",
    ],
)

cc_test(
    name = "modern_unknown_test",
    srcs = [
        "modern_unknown_test.cc",
    ],
    deps = [
        "//cel-cpp/base:attributes",
        "//cel-cpp/base:function_result",
        "//cel-cpp/common:function_descriptor",
        "//cel-cpp/common:kind",
        "//cel-cpp/common:value",
        "//cel-cpp/extensions:bindings_ext",
        "//cel-cpp/extensions:comprehensions_v2_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/internal:testing_descriptor_pool",
        "//cel-cpp/internal:testing_message_factory",
        "//cel-cpp/parser",
        "//cel-cpp/parser:options",
        "//cel-cpp/parser:parser_interface",
        "//cel-cpp/runtime",
        "//cel-cpp/runtime:activation",
        "//cel-cpp/runtime:constant_folding",
        "//cel-cpp/runtime:function",
        "//cel-cpp/runtime:optional_types",
        "//cel-cpp/runtime:reference_resolver",
        "//cel-cpp/runtime:runtime_options",
        "//cel-cpp/runtime:standard_runtime_builder_factory",
        "//cel-cpp/runtime/internal:errors",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/strings:string_view",
        "@com_google_absl//absl/types:span",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:struct_cc_proto",
    ],
)

cc_test(
    name = "allocation_benchmark_test",
    size = "small",
    srcs = [
        "allocation_benchmark_test.cc",
    ],
    tags = [
        "benchmark",
        "manual",
    ],
    deps = [
        ":request_context_cc_proto",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:builtin_func_registrar",
        "//cel-cpp/eval/public:cel_expr_builder_factory",
        "//cel-cpp/eval/public:cel_expression",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/internal:benchmark",
        "//cel-cpp/internal:testing",
        "//cel-cpp/parser",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_googleapis//google/rpc/context:attribute_context_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "memory_safety_test",
    srcs = [
        "memory_safety_test.cc",
    ],
    deps = [
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:builtin_func_registrar",
        "//cel-cpp/eval/public:cel_expr_builder_factory",
        "//cel-cpp/eval/public:cel_expression",
        "//cel-cpp/eval/public:cel_function_adapter",
        "//cel-cpp/eval/public:cel_options",
        "//cel-cpp/eval/public/testing:matchers",
        "//cel-cpp/internal:testing",
        "//cel-cpp/parser",
        "//cel-cpp/testutil:util",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_googleapis//google/rpc/context:attribute_context_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "expression_builder_benchmark_test",
    size = "small",
    srcs = [
        "expression_builder_benchmark_test.cc",
    ],
    tags = [
        "benchmark",
        "manual",
    ],
    deps = [
        ":request_context_cc_proto",
        "//cel-cpp/common:minimal_descriptor_pool",
        "//cel-cpp/eval/public:builtin_func_registrar",
        "//cel-cpp/eval/public:cel_expr_builder_factory",
        "//cel-cpp/eval/public:cel_expression",
        "//cel-cpp/eval/public:cel_options",
        "//cel-cpp/eval/public:cel_type_registry",
        "//cel-cpp/internal:benchmark",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/parser",
        "@com_google_absl//absl/log:absl_check",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_cel_spec//proto/cel/expr:checked_cc_proto",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "end_to_end_test",
    size = "small",
    srcs = [
        "end_to_end_test.cc",
    ],
    deps = [
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:builtin_func_registrar",
        "//cel-cpp/eval/public:cel_expr_builder_factory",
        "//cel-cpp/eval/public:cel_expression",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public/structs:cel_proto_wrapper",
        "//cel-cpp/eval/testutil:test_message_cc_proto",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/testutil:util",
        "@com_google_absl//absl/status",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:struct_cc_proto",
    ],
)

cc_test(
    name = "unknowns_end_to_end_test",
    size = "small",
    srcs = [
        "unknowns_end_to_end_test.cc",
    ],
    deps = [
        "//cel-cpp/base:attributes",
        "//cel-cpp/base:function_result",
        "//cel-cpp/eval/public:activation",
        "//cel-cpp/eval/public:builtin_func_registrar",
        "//cel-cpp/eval/public:cel_attribute",
        "//cel-cpp/eval/public:cel_expr_builder_factory",
        "//cel-cpp/eval/public:cel_expression",
        "//cel-cpp/eval/public:cel_function",
        "//cel-cpp/eval/public:cel_options",
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public:unknown_set",
        "//cel-cpp/eval/public/containers:container_backed_map_impl",
        "//cel-cpp/eval/public/structs:cel_proto_wrapper",
        "//cel-cpp/internal:status_macros",
        "//cel-cpp/internal:testing",
        "//cel-cpp/parser",
        "@com_google_absl//absl/base:no_destructor",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/status:status_matchers",
        "@com_google_absl//absl/status:statusor",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/types:span",
        "@com_google_cel_spec//proto/cel/expr:syntax_cc_proto",
        "@com_google_protobuf//:protobuf",
        "@com_google_protobuf//:struct_cc_proto",
    ],
)

proto_library(
    name = "request_context_protos",
    srcs = [
        "request_context.proto",
    ],
)

cc_proto_library(
    name = "request_context_cc_proto",
    deps = [":request_context_protos"],
)

cc_library(
    name = "mock_cel_expression",
    testonly = 1,
    hdrs = ["mock_cel_expression.h"],
    deps = [
        "//cel-cpp/eval/public:base_activation",
        "//cel-cpp/eval/public:cel_expression",
        "//cel-cpp/internal:testing_no_main",
        "@com_google_absl//absl/status:statusor",
    ],
)
