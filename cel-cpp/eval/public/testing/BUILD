load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")

package(
    default_testonly = True,
    default_visibility = ["//visibility:public"],
)

licenses(["notice"])

cc_library(
    name = "matchers",
    srcs = ["matchers.cc"],
    hdrs = ["matchers.h"],
    deps = [
        "//cel-cpp/eval/public:cel_value",
        "//cel-cpp/eval/public:set_util",
        "//cel-cpp/internal:casts",
        "//cel-cpp/internal:testing",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/strings",
        "@com_google_absl//absl/time",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "matchers_test",
    srcs = ["matchers_test.cc"],
    deps = [
        ":matchers",
        "//cel-cpp/eval/public/containers:container_backed_list_impl",
        "//cel-cpp/eval/public/structs:cel_proto_wrapper",
        "//cel-cpp/eval/testutil:test_message_cc_proto",
        "//cel-cpp/internal:testing",
        "//cel-cpp/testutil:util",
        "@com_google_absl//absl/status",
        "@com_google_absl//absl/time",
    ],
)
