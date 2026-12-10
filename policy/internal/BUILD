load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")

package(default_visibility = ["//visibility:public"])

cc_library(
    name = "issue_reporter",
    srcs = ["issue_reporter.cc"],
    hdrs = ["issue_reporter.h"],
    deps = [
        "//common:source",
        "//policy:cel_policy",
        "//policy:cel_policy_parser",
        "@com_google_absl//absl/strings",
    ],
)

cc_library(
    name = "yaml_string_element_scanner",
    srcs = ["yaml_string_element_scanner.cc"],
    hdrs = ["yaml_string_element_scanner.h"],
    deps = [
        "//common:source",
        "//internal:utf8",
        "@com_google_absl//absl/strings:string_view",
    ],
)

cc_test(
    name = "yaml_string_element_scanner_test",
    srcs = ["yaml_string_element_scanner_test.cc"],
    deps = [
        ":yaml_string_element_scanner",
        "//common:source",
        "//internal:testing",
        "@com_google_absl//absl/strings:string_view",
    ],
)
