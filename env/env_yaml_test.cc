// Copyright 2026 Google LLC
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      https://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "env/env_yaml.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_format.h"
#include "absl/strings/str_join.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "absl/time/time.h"
#include "common/constant.h"
#include "env/config.h"
#include "internal/status_macros.h"
#include "internal/testing.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::testing::AllOf;
using ::testing::ElementsAre;
using ::testing::ElementsAreArray;
using ::testing::Field;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::SizeIs;
using ::testing::UnorderedElementsAre;

TEST(EnvYamlTest, ParseContainerConfig) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    container: "test.container"
                  )yaml"));

  EXPECT_THAT(config.GetContainerConfig(),
              Field(&Config::ContainerConfig::name, "test.container"));
}

TEST(EnvYamlTest, ParseContainerConfig_AlternativeSyntax) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    container:
                      name: test.container
                      abbreviations:
                      - abbr1.Abbr1
                      - abbr2.Abbr2
                      aliases:
                      - alias: alias1
                        qualified_name: qual.name1
                      - alias: alias2
                        qualified_name: qual.name2
                  )yaml"));

  const auto& container_config = config.GetContainerConfig();
  EXPECT_EQ(container_config.name, "test.container");
  EXPECT_THAT(container_config.abbreviations,
              UnorderedElementsAre("abbr1.Abbr1", "abbr2.Abbr2"));
  ASSERT_THAT(container_config.aliases, SizeIs(2));
  EXPECT_EQ(container_config.aliases[0].alias, "alias1");
  EXPECT_EQ(container_config.aliases[0].qualified_name, "qual.name1");
  EXPECT_EQ(container_config.aliases[1].alias, "alias2");
  EXPECT_EQ(container_config.aliases[1].qualified_name, "qual.name2");
}

TEST(EnvYamlTest, ParseExtensionConfigs) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    extensions:
                    - name: "math"
                      version: latest
                    - name: "optional"
                      version: 2
                    - name: "strings"
                    - name: "lists"
                      version: 0
                  )yaml"));

  EXPECT_THAT(config.GetExtensionConfigs(),
              UnorderedElementsAre(
                  AllOf(Field(&Config::ExtensionConfig::name, "math"),
                        Field(&Config::ExtensionConfig::version,
                              Config::ExtensionConfig::kLatest)),
                  AllOf(Field(&Config::ExtensionConfig::name, "optional"),
                        Field(&Config::ExtensionConfig::version, 2)),
                  AllOf(Field(&Config::ExtensionConfig::name, "strings"),
                        Field(&Config::ExtensionConfig::version, 0)),
                  AllOf(Field(&Config::ExtensionConfig::name, "lists"),
                        Field(&Config::ExtensionConfig::version, 0))));
}

TEST(EnvYamlTest, DefaultExtensionConfigs) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                  )yaml"));

  EXPECT_THAT(config.GetExtensionConfigs(), IsEmpty());
}

TEST(EnvYamlTest, RoundTripExtensionVersions) {
  const std::string yaml = R"yaml(
    extensions:
      - name: "math"
      - name: "lists"
        version: 0
      - name: "strings"
        version: latest
      - name: "optional"
        version: 2
  )yaml";
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(yaml));
  std::stringstream ss;
  EnvConfigToYaml(config, ss);
  ASSERT_OK_AND_ASSIGN(Config round_tripped_config,
                       EnvConfigFromYaml(ss.str()));
  EXPECT_THAT(round_tripped_config.GetExtensionConfigs(),
              UnorderedElementsAre(
                  AllOf(Field(&Config::ExtensionConfig::name, "math"),
                        Field(&Config::ExtensionConfig::version, 0)),
                  AllOf(Field(&Config::ExtensionConfig::name, "lists"),
                        Field(&Config::ExtensionConfig::version, 0)),
                  AllOf(Field(&Config::ExtensionConfig::name, "strings"),
                        Field(&Config::ExtensionConfig::version,
                              Config::ExtensionConfig::kLatest)),
                  AllOf(Field(&Config::ExtensionConfig::name, "optional"),
                        Field(&Config::ExtensionConfig::version, 2))));
}

TEST(EnvYamlTest, LegacyExtensionVersionOptions) {
  const std::string yaml = R"yaml(
    extensions:
      - name: "math"
      - name: "lists"
        version: 0
      - name: "optional"
        version: 2
  )yaml";
  ASSERT_OK_AND_ASSIGN(
      Config config,
      EnvConfigFromYaml(yaml,
                        {.legacy_default_extension_version_latest = true}));
  EXPECT_THAT(config.GetExtensionConfigs(),
              UnorderedElementsAre(
                  AllOf(Field(&Config::ExtensionConfig::name, "math"),
                        Field(&Config::ExtensionConfig::version,
                              Config::ExtensionConfig::kLatest)),
                  AllOf(Field(&Config::ExtensionConfig::name, "lists"),
                        Field(&Config::ExtensionConfig::version, 0)),
                  AllOf(Field(&Config::ExtensionConfig::name, "optional"),
                        Field(&Config::ExtensionConfig::version, 2))));

  std::stringstream ss;
  EnvConfigToYaml(config, ss, {.legacy_omit_latest_extension_version = true});
  EXPECT_EQ(ss.str(),
            "extensions:\n"
            "  - name: \"lists\"\n"
            "    version: 0\n"
            "  - name: \"math\"\n"
            "  - name: \"optional\"\n"
            "    version: 2");
}

TEST(EnvYamlTest, ParseStdlibConfig_LegacyDisable) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    stdlib:
                      disable: true
                  )yaml"));

  EXPECT_TRUE(config.GetStandardLibraryConfig().disable);
}

TEST(EnvYamlTest, ParseStdlibConfig_DisabledAndLegacyDisableAgree) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    stdlib:
                      disabled: true
                      disable: true
                  )yaml"));

  EXPECT_TRUE(config.GetStandardLibraryConfig().disable);
}

TEST(EnvYamlTest, ParseStdlibConfig_ExclusionStyle) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    stdlib:
                      disabled: true
                      disable_macros: true
                      exclude_macros:
                      - map
                      - filter
                      exclude_functions:
                      - name: "_+_"
                        overloads:
                        - id: add_bytes
                        - id: add_list
                      - name: "matches"
                      - name: "timestamp"
                        overloads:
                        - id: "string_to_timestamp"
                  )yaml"));

  const auto& stdlib_config = config.GetStandardLibraryConfig();
  EXPECT_TRUE(stdlib_config.disable);
  EXPECT_TRUE(stdlib_config.disable_macros);
  EXPECT_THAT(stdlib_config.excluded_macros,
              UnorderedElementsAre("map", "filter"));
  EXPECT_THAT(stdlib_config.included_macros, IsEmpty());
  EXPECT_THAT(
      stdlib_config.excluded_functions,
      UnorderedElementsAre(std::make_pair("_+_", "add_bytes"),
                           std::make_pair("_+_", "add_list"),
                           std::make_pair("matches", ""),
                           std::make_pair("timestamp", "string_to_timestamp")))
      << " Actual stdlib config: " << stdlib_config;
}

TEST(EnvYamlTest, ParseStdlibConfig_InclusionStyle) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    stdlib:
                      include_macros:
                      - map
                      - filter
                      include_functions:
                      - name: "_+_"
                        overloads:
                        - id: add_bytes
                        - id: "_+_(list<~A>,list<~A>)"
                      - name: "matches"
                      - name: "timestamp"
                        overloads:
                        - id: "string_to_timestamp"
                  )yaml"));

  const auto& stdlib_config = config.GetStandardLibraryConfig();
  EXPECT_THAT(stdlib_config.included_macros,
              UnorderedElementsAre("map", "filter"));
  EXPECT_THAT(
      stdlib_config.included_functions,
      UnorderedElementsAre(std::make_pair("_+_", "add_bytes"),
                           std::make_pair("_+_", "_+_(list<~A>,list<~A>)"),
                           std::make_pair("matches", ""),
                           std::make_pair("timestamp", "string_to_timestamp")))
      << " Actual stdlib config: " << stdlib_config;
}

TEST(EnvYamlTest, ParseVariableConfigs) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    variables:
                    - name: "msg"
                      type_name: "google.expr.proto3.test.TestAllTypes"
                      description: >-
                        msg represents all possible type permutation which
                        CEL understands from a proto perspective
                  )yaml"));

  const Config::VariableConfig& variable_config =
      config.GetVariableConfigs()[0];
  EXPECT_EQ(variable_config.name, "msg");
  const auto& type_info = variable_config.type_info;
  EXPECT_EQ(type_info.name, "google.expr.proto3.test.TestAllTypes");
  EXPECT_FALSE(type_info.is_type_param);
  EXPECT_THAT(type_info.params, IsEmpty());
  EXPECT_EQ(variable_config.description,
            "msg represents all possible type permutation which CEL "
            "understands from a proto perspective");
}

TEST(EnvYamlTest, ParseTypeConfigs) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    types:
                    - name: "foo.Bar"
                      kind: opaque
                    - name: "foo.Baz"
                      kind: opaque
                      params: ["~K", "~V"]
                    - name: "foo.Qux"
                      kind: opaque
                      params: " < ~A , ~B > "
                    - name: "foo.Empty"
                      kind: opaque
                      params: []
                  )yaml"));

  ASSERT_THAT(config.GetTypeConfigs(), SizeIs(4));
  const Config::TypeConfig& bar = config.GetTypeConfigs()[0];
  EXPECT_EQ(bar.kind, Config::TypeConfig::Kind::kOpaque);
  EXPECT_EQ(bar.type_info.name, "foo.Bar");
  EXPECT_THAT(bar.type_info.params, IsEmpty());

  const Config::TypeConfig& baz = config.GetTypeConfigs()[1];
  EXPECT_EQ(baz.kind, Config::TypeConfig::Kind::kOpaque);
  EXPECT_EQ(baz.type_info.name, "foo.Baz");
  ASSERT_THAT(baz.type_info.params, SizeIs(2));
  EXPECT_EQ(baz.type_info.params[0].name, "K");
  EXPECT_TRUE(baz.type_info.params[0].is_type_param);
  EXPECT_EQ(baz.type_info.params[1].name, "V");
  EXPECT_TRUE(baz.type_info.params[1].is_type_param);

  const Config::TypeConfig& qux = config.GetTypeConfigs()[2];
  EXPECT_EQ(qux.kind, Config::TypeConfig::Kind::kOpaque);
  EXPECT_EQ(qux.type_info.name, "foo.Qux");
  ASSERT_THAT(qux.type_info.params, SizeIs(2));
  EXPECT_EQ(qux.type_info.params[0].name, "A");
  EXPECT_TRUE(qux.type_info.params[0].is_type_param);
  EXPECT_EQ(qux.type_info.params[1].name, "B");
  EXPECT_TRUE(qux.type_info.params[1].is_type_param);

  const Config::TypeConfig& empty = config.GetTypeConfigs()[3];
  EXPECT_EQ(empty.type_info.name, "foo.Empty");
  EXPECT_THAT(empty.type_info.params, IsEmpty());
}

TEST(EnvYamlTest, ParseVariableConfigWithTypeParams) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    variables:
                    - name: "dict"
                      type: "map<string, ~A>"
                  )yaml"));

  const Config::VariableConfig& variable_config =
      config.GetVariableConfigs()[0];
  EXPECT_EQ(variable_config.name, "dict");
  const auto& type_info = variable_config.type_info;
  EXPECT_EQ(type_info.name, "map");
  EXPECT_FALSE(type_info.is_type_param);
  EXPECT_THAT(type_info.params, SizeIs(2));
  EXPECT_EQ(type_info.params[0].name, "string");
  EXPECT_FALSE(type_info.params[0].is_type_param);
  EXPECT_THAT(type_info.params[0].params, IsEmpty());
  EXPECT_EQ(type_info.params[1].name, "A");
  EXPECT_TRUE(type_info.params[1].is_type_param);
  EXPECT_THAT(type_info.params[1].params, IsEmpty());
}

TEST(EnvYamlTest, ParseContextVariableConfig) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    context_variable:
                      type_name: "cel.expr.conformance.proto3.TestAllTypes"
                  )yaml"));

  EXPECT_EQ(config.GetContextType(),
            "cel.expr.conformance.proto3.TestAllTypes");
}

TEST(EnvYamlTest, ParseContextVariableConfigAlternativeSyntax) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    context_variable:
                      type: "cel.expr.conformance.proto3.TestAllTypes"
                  )yaml"));

  EXPECT_EQ(config.GetContextType(),
            "cel.expr.conformance.proto3.TestAllTypes");
}

TEST(EnvYamlTest, ParseContextVariableMalformedContextVariable) {
  EXPECT_THAT(EnvConfigFromYaml(R"yaml(
                    context_variable: 123

                  )yaml"),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("Node 'context_variable' is not a map")));
}

TEST(EnvYamlTest, ParseContextVariableMalformedContextVariable2) {
  EXPECT_THAT(
      EnvConfigFromYaml(R"yaml(
                    context_variable:
                      type:
                        foo: bar
                  )yaml"),
      StatusIs(
          absl::StatusCode::kInvalidArgument,
          HasSubstr("Node 'context_variable' does not have a valid type")));
}

TEST(EnvYamlTest, ParseVariableConfigWithTypeParamsLegacySyntax) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    variables:
                    - name: "dict"
                      type_name: "map"
                      params:
                      - type_name: "string"
                      - type_name: "A"
                        is_type_param: true
                  )yaml"));

  const Config::VariableConfig& variable_config =
      config.GetVariableConfigs()[0];
  EXPECT_EQ(variable_config.name, "dict");
  const auto& type_info = variable_config.type_info;
  EXPECT_EQ(type_info.name, "map");
  EXPECT_FALSE(type_info.is_type_param);
  EXPECT_THAT(type_info.params, SizeIs(2));
  EXPECT_EQ(type_info.params[0].name, "string");
  EXPECT_FALSE(type_info.params[0].is_type_param);
  EXPECT_THAT(type_info.params[0].params, IsEmpty());
  EXPECT_EQ(type_info.params[1].name, "A");
  EXPECT_TRUE(type_info.params[1].is_type_param);
  EXPECT_THAT(type_info.params[1].params, IsEmpty());
}

TEST(EnvYamlTest, ParseVariableConfigWithNestedRuleOldFormat) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
                    variables:
                    - name: "x"
                      type:
                        type_name: "int"
                  )yaml"));

  ASSERT_THAT(config.GetVariableConfigs(), SizeIs(1));
  const Config::VariableConfig& variable_config =
      config.GetVariableConfigs()[0];
  EXPECT_EQ(variable_config.name, "x");
  const auto& type_info = variable_config.type_info;
  EXPECT_EQ(type_info.name, "int");
  EXPECT_FALSE(type_info.is_type_param);
  EXPECT_THAT(type_info.params, IsEmpty());
}

struct ParseConstantTestCase {
  std::string type;
  std::string value;
  std::string expected_error;  // Empty if no error.
  Constant expected_constant;
};

class EnvYamlParseConstantTest
    : public testing::TestWithParam<ParseConstantTestCase> {};

TEST_P(EnvYamlParseConstantTest, EnvYamlParseConstant) {
  const ParseConstantTestCase& param = GetParam();
  const std::string yaml = absl::StrFormat(
      R"yaml(
        variables:
        - name: "const"
          type: "%s"
          value: %s
      )yaml",
      param.type, param.value);
  absl::StatusOr<Config> status_or_config = EnvConfigFromYaml(yaml);
  if (!param.expected_error.empty()) {
    EXPECT_THAT(status_or_config, StatusIs(absl::StatusCode::kInvalidArgument,
                                           HasSubstr(param.expected_error)));
    return;
  }
  ASSERT_OK_AND_ASSIGN(Config config, status_or_config);

  const Config::VariableConfig& variable_config =
      config.GetVariableConfigs()[0];
  EXPECT_EQ(variable_config.name, "const");
  EXPECT_EQ(variable_config.type_info.name, param.type) << " yaml: " << yaml;
  EXPECT_EQ(variable_config.value, param.expected_constant)
      << " yaml: " << yaml;
}

std::vector<ParseConstantTestCase> GetParseConstantTestCases() {
  return {
      ParseConstantTestCase{
          .type = "null",
          .value = "\"\"",
          .expected_constant = Constant(nullptr),
      },
      ParseConstantTestCase{
          .type = "null",
          .value = "anything",
          .expected_error = "Failed to parse null constant",
      },
      ParseConstantTestCase{
          .type = "bool",
          .value = "TRUE",
          .expected_constant = Constant(true),
      },
      ParseConstantTestCase{
          .type = "bool",
          .value = "false",
          .expected_constant = Constant(false),
      },
      ParseConstantTestCase{
          .type = "bool",
          .value = "yes",
          .expected_error = "Failed to parse bool constant",
      },
      ParseConstantTestCase{
          .type = "int",
          .value = "42",
          .expected_constant = Constant(int64_t{42}),
      },
      ParseConstantTestCase{
          .type = "int",
          .value = "41.999",
          .expected_error = "Failed to parse int constant",
      },
      ParseConstantTestCase{
          .type = "uint",
          .value = "42",
          .expected_constant = Constant(uint64_t{42}),
      },
      ParseConstantTestCase{
          .type = "uint",
          .value = "42u",
          .expected_constant = Constant(uint64_t{42}),
      },
      ParseConstantTestCase{
          .type = "uint",
          .value = "-1",
          .expected_error = "Failed to parse uint constant",
      },
      ParseConstantTestCase{
          .type = "double",
          .value = "42.42",
          .expected_constant = Constant(42.42),
      },
      ParseConstantTestCase{
          .type = "double",
          .value = ".inf",
          .expected_constant =
              Constant(std::numeric_limits<double>::infinity()),
      },
      ParseConstantTestCase{
          .type = "double",
          .value = "+.Inf",
          .expected_constant =
              Constant(std::numeric_limits<double>::infinity()),
      },
      ParseConstantTestCase{
          .type = "double",
          .value = "-.INF",
          .expected_constant =
              Constant(-std::numeric_limits<double>::infinity()),
      },
      ParseConstantTestCase{
          .type = "double",
          .value = "abc",
          .expected_error = "Failed to parse double constant",
      },
      ParseConstantTestCase{
          .type = "bytes",
          .value = "abc",
          .expected_constant = Constant(BytesConstant("abc")),
      },
      ParseConstantTestCase{
          .type = "bytes",
          .value = "b\"\\xFF\\x00\\x01\"",
          .expected_constant =
              Constant(BytesConstant(absl::string_view("\xff\x00\x01", 3))),
      },
      ParseConstantTestCase{
          .type = "bytes",
          .value = "!!binary /wAB",
          .expected_constant =
              Constant(BytesConstant(absl::string_view("\xff\x00\x01", 3))),
      },
      ParseConstantTestCase{
          .type = "bytes",
          .value = "!!binary YWJj=",
          .expected_error = "Node 'YWJj=' is not a valid Base64 encoded binary",
      },
      ParseConstantTestCase{
          .type = "bytes",
          .value = "abc",
          .expected_constant = Constant(BytesConstant("abc")),
      },
      ParseConstantTestCase{
          .type = "string",
          .value = "abc",
          .expected_constant = Constant(StringConstant("abc")),
      },
      ParseConstantTestCase{
          .type = "string",
          .value = "\"\\\"abc\\\"\"",
          .expected_constant = Constant(StringConstant("\"abc\"")),
      },
      ParseConstantTestCase{
          .type = "duration",
          .value = "1s",
          .expected_constant = Constant(absl::Seconds(1)),
      },
      ParseConstantTestCase{
          .type = "duration",
          .value = "abc",
          .expected_error = "Failed to parse duration constant",
      },
      ParseConstantTestCase{
          .type = "timestamp",
          .value = "2023-01-01T00:00:00Z",
          .expected_constant = Constant(absl::FromUnixSeconds(1672531200)),
      },
      ParseConstantTestCase{
          .type = "timestamp",
          .value = "abc",
          .expected_error = "Failed to parse timestamp constant",
      },
  };
}

INSTANTIATE_TEST_SUITE_P(EnvYamlParseConstantTest, EnvYamlParseConstantTest,
                         ::testing::ValuesIn(GetParseConstantTestCases()));

TEST(EnvYamlTest, ParseDoubleNanConstant) {
  for (absl::string_view literal : {".nan", ".NaN", ".NAN"}) {
    ASSERT_OK_AND_ASSIGN(
        Config config,
        EnvConfigFromYaml(absl::StrFormat(
            "variables:\n  - name: const\n    type: double\n    value: %s\n",
            literal)));
    ASSERT_THAT(config.GetVariableConfigs(), SizeIs(1));
    const Constant& value = config.GetVariableConfigs()[0].value;
    ASSERT_TRUE(value.has_double_value());
    EXPECT_TRUE(std::isnan(value.double_value())) << "literal: " << literal;
  }
}

struct ParseFunctionTestCase {
  std::string yaml;
  Config::FunctionConfig expected_function_config;
};

class EnvYamlParseFunctionTest
    : public testing::TestWithParam<ParseFunctionTestCase> {};

void ExpectTypeInfoEqual(const Config::TypeInfo& actual,
                         const Config::TypeInfo& expected) {
  EXPECT_EQ(actual.name, expected.name);
  EXPECT_EQ(actual.is_type_param, expected.is_type_param);
  ASSERT_THAT(actual.params, SizeIs(expected.params.size()));
  for (size_t i = 0; i < expected.params.size(); ++i) {
    ExpectTypeInfoEqual(actual.params[i], expected.params[i]);
  }
}

TEST_P(EnvYamlParseFunctionTest, EnvYamlParseFunction) {
  const ParseFunctionTestCase& param = GetParam();
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(param.yaml));

  ASSERT_THAT(config.GetFunctionConfigs(), SizeIs(1));
  const Config::FunctionConfig& function_config =
      config.GetFunctionConfigs()[0];
  const Config::FunctionConfig& expected = param.expected_function_config;

  EXPECT_EQ(function_config.name, expected.name);
  EXPECT_EQ(function_config.description, expected.description);

  ASSERT_THAT(function_config.overload_configs,
              SizeIs(expected.overload_configs.size()));

  for (size_t i = 0; i < expected.overload_configs.size(); ++i) {
    const auto& actual_overload = function_config.overload_configs[i];
    const auto& expected_overload = expected.overload_configs[i];

    EXPECT_EQ(actual_overload.overload_id, expected_overload.overload_id);
    EXPECT_THAT(actual_overload.examples,
                ElementsAreArray(expected_overload.examples));
    EXPECT_EQ(actual_overload.is_member_function,
              expected_overload.is_member_function);

    ASSERT_THAT(actual_overload.parameters,
                SizeIs(expected_overload.parameters.size()));
    for (size_t j = 0; j < expected_overload.parameters.size(); ++j) {
      ExpectTypeInfoEqual(actual_overload.parameters[j],
                          expected_overload.parameters[j]);
    }

    ExpectTypeInfoEqual(actual_overload.return_type,
                        expected_overload.return_type);
  }
}

std::vector<ParseFunctionTestCase> GetParseFunctionTestCases() {
  return {
      ParseFunctionTestCase{
          .yaml = R"yaml(
            functions:
            - name: "isEmpty"
              description: |-
                determines whether a list is empty,
                or a string has no characters
              overloads:
                - signature: "google.protobuf.StringValue.isEmpty()"
                  examples:
                    - "''.isEmpty() // true"
                  return: "bool"
                - signature: "list<~T>.isEmpty()"
                  examples:
                    - "[].isEmpty() // true"
                    - "[1].isEmpty() // false"
                  return: "bool"
          )yaml",
          .expected_function_config =
              {
                  .name = "isEmpty",
                  .description = "determines whether a list is empty,\nor a "
                                 "string has no characters",
                  .overload_configs =
                      {
                          Config::FunctionOverloadConfig{
                              .overload_id =
                                  "google.protobuf.StringValue.isEmpty()",
                              .examples = {"''.isEmpty() // true"},
                              .is_member_function = true,
                              .parameters = {{.name = "string_wrapper"}},
                              .return_type = {.name = "bool"},
                          },
                          Config::FunctionOverloadConfig{
                              .overload_id = "list<~T>.isEmpty()",
                              .examples = {"[].isEmpty() // true",
                                           "[1].isEmpty() // false"},
                              .is_member_function = true,
                              .parameters = {{.name = "list",
                                              .params = {{.name = "T",
                                                          .is_type_param =
                                                              true}}}},
                              .return_type = {.name = "bool"},
                          },
                      },
              },
      },
      ParseFunctionTestCase{
          .yaml = R"yaml(
            functions:
            - name: "isEmpty"
              description: |-
                determines whether a list is empty,
                or a string has no characters
              overloads:
                - id: "wrapper_string_isEmpty"
                  examples:
                    - "''.isEmpty() // true"
                  target:
                    type_name: "google.protobuf.StringValue"
                  return:
                    type_name: "bool"
                - id: "list_isEmpty"
                  examples:
                    - "[].isEmpty() // true"
                    - "[1].isEmpty() // false"
                  target:
                    type_name: "list"
                    params:
                      - type_name: "T"
                        is_type_param: true
                  return:
                    type_name: "bool"
          )yaml",
          .expected_function_config =
              {
                  .name = "isEmpty",
                  .description = "determines whether a list is empty,\nor a "
                                 "string has no characters",
                  .overload_configs =
                      {
                          Config::FunctionOverloadConfig{
                              .overload_id = "wrapper_string_isEmpty",
                              .examples = {"''.isEmpty() // true"},
                              .is_member_function = true,
                              .parameters =
                                  {{.name = "google.protobuf.StringValue"}},
                              .return_type = {.name = "bool"},
                          },
                          Config::FunctionOverloadConfig{
                              .overload_id = "list_isEmpty",
                              .examples = {"[].isEmpty() // true",
                                           "[1].isEmpty() // false"},
                              .is_member_function = true,
                              .parameters = {{.name = "list",
                                              .params = {{.name = "T",
                                                          .is_type_param =
                                                              true}}}},
                              .return_type = {.name = "bool"},
                          },
                      },
              },
      },
      ParseFunctionTestCase{
          .yaml = R"yaml(
            functions:
            - name: "contains"
              overloads:
                - signature: "contains(list<~T>, ~T)"
                  examples:
                    - "contains([1, 2, 3], 2) // true"
                  return: "bool"
          )yaml",
          .expected_function_config =
              {
                  .name = "contains",
                  .overload_configs =
                      {
                          Config::FunctionOverloadConfig{
                              .overload_id = "contains(list<~T>, ~T)",
                              .examples = {"contains([1, 2, 3], 2) // true"},
                              .is_member_function = false,
                              .parameters =
                                  {{.name = "list",
                                    .params = {{.name = "T",
                                                .is_type_param = true}}},
                                   {.name = "T", .is_type_param = true}},
                              .return_type = {.name = "bool"},
                          },
                      },
              },
      },
      ParseFunctionTestCase{
          .yaml = R"yaml(
            functions:
            - name: "contains"
              overloads:
                - id: "global_contains"
                  examples:
                    - "contains([1, 2, 3], 2) // true"
                  args:
                    - type_name: "list"
                      params:
                        - type_name: "T"
                          is_type_param: true
                    - type_name: "T"
                      is_type_param: true
                  return:
                    type_name: "bool"
          )yaml",
          .expected_function_config =
              {
                  .name = "contains",
                  .overload_configs =
                      {
                          Config::FunctionOverloadConfig{
                              .overload_id = "global_contains",
                              .examples = {"contains([1, 2, 3], 2) // true"},
                              .is_member_function = false,
                              .parameters =
                                  {{.name = "list",
                                    .params = {{.name = "T",
                                                .is_type_param = true}}},
                                   {.name = "T", .is_type_param = true}},
                              .return_type = {.name = "bool"},
                          },
                      },
              },
      },
  };
}

INSTANTIATE_TEST_SUITE_P(EnvYamlParseFunctionTest, EnvYamlParseFunctionTest,
                         ::testing::ValuesIn(GetParseFunctionTestCases()));

struct ParseTestCase {
  std::string yaml;
  std::string expected_error;
};

class EnvYamlParseTest : public testing::TestWithParam<ParseTestCase> {};

TEST_P(EnvYamlParseTest, EnvYamlSyntaxError) {
  const ParseTestCase& param = GetParam();
  absl::StatusOr<Config> config = EnvConfigFromYaml(param.yaml);
  EXPECT_THAT(config, StatusIs(absl::StatusCode::kInvalidArgument,
                               HasSubstr(param.expected_error)));
}

INSTANTIATE_TEST_SUITE_P(
    EnvYamlParseTest, EnvYamlParseTest,
    ::testing::Values(
        ParseTestCase{
            .yaml = R"yaml(
                types: "foo.Bar"
            )yaml",
            .expected_error = "2:24: Node 'types' is not a sequence",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - "foo.Bar"
            )yaml",
            .expected_error = "3:21: Type declaration is not a map",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - kind: opaque
            )yaml",
            .expected_error = "3:21: Type declaration must specify 'name'",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
            )yaml",
            .expected_error = "3:21: Type declaration must specify 'kind'",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: []
                    kind: opaque
            )yaml",
            .expected_error = "3:27: Type declaration name is not a string",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: []
            )yaml",
            .expected_error = "4:27: Type declaration kind is not a string",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: abstract
            )yaml",
            .expected_error = "4:27: Unsupported type declaration kind "
                              "'abstract'. Supported kinds: 'opaque'",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "int"
                    kind: opaque
            )yaml",
            .expected_error = "3:27: Built-in type 'int' cannot be declared",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "list"
                    kind: opaque
                    params: ["~T"]
            )yaml",
            .expected_error = "3:27: Built-in type 'list' cannot be declared",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "optional_type"
                    kind: opaque
                    params: ["~T"]
            )yaml",
            .expected_error =
                "3:27: Built-in type 'optional_type' cannot be declared",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar<~T>"
                    kind: opaque
            )yaml",
            .expected_error =
                "3:27: Declared type 'foo.Bar<~T>' is not a valid type name",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo,bar"
                    kind: opaque
            )yaml",
            .expected_error =
                "3:27: Declared type 'foo,bar' is not a valid type name",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: ".foo.Bar"
                    kind: opaque
            )yaml",
            .expected_error =
                "3:27: Declared type '.foo.Bar' is not a valid type name",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: 123
                    kind: opaque
            )yaml",
            .expected_error =
                "3:27: Declared type '123' is not a valid type name",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                  - name: "foo.Bar"
                    kind: opaque
                    params: ["~T"]
            )yaml",
            .expected_error = "5:27: Type 'foo.Bar' is already declared",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                    params: {T: K}
            )yaml",
            .expected_error =
                "5:29: Node 'params' is not a sequence or a string",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                    params: "~K,~V"
            )yaml",
            .expected_error =
                "5:29: Node 'params' must be a sequence or a string of the "
                "form '<~K,~V>', got '~K,~V'",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                    params: [[]]
            )yaml",
            .expected_error = "5:30: Type parameter is not a string",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                    params: ["~K", "string"]
            )yaml",
            .expected_error =
                "5:36: Type parameter 'string' of a declared type must start "
                "with '~' (e.g. '~T')",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                    params: "<~K, list<~V>>"
            )yaml",
            .expected_error =
                "5:29: Type parameter 'list<~V>' of a declared type must "
                "start with '~' (e.g. '~T')",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                    params: "<>"
            )yaml",
            .expected_error =
                "5:29: Type parameter '' of a declared type must start with "
                "'~' (e.g. '~T')",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                    params: ["~"]
            )yaml",
            .expected_error = "5:30: Type parameter name is empty",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                    params: ["~1x"]
            )yaml",
            .expected_error =
                "5:30: Type parameter '1x' is not a valid identifier",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                    params: "<~in>"
            )yaml",
            .expected_error =
                "5:29: Type parameter 'in' is not a valid identifier",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                    params: ["~T", "~T"]
            )yaml",
            .expected_error = "5:36: Declared type 'foo.Bar' has duplicate "
                              "type parameter '~T'",
        },
        ParseTestCase{
            .yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                    params: "<~T, ~T>"
            )yaml",
            .expected_error = "5:29: Declared type 'foo.Bar' has duplicate "
                              "type parameter '~T'",
        },
        ParseTestCase{
            .yaml = R"yaml( invalid yaml )yaml",
            .expected_error = "1:2: Invalid CEL environment config YAML\n"
                              "| invalid yaml \n"
                              "| ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
                name:
                  - error: "error"
            )yaml",
            .expected_error = "3:19: Node 'name' is not a string\n"
                              "|                  - error: \"error\"\n"
                              "|                  ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
                container:
                  - error: "error"
            )yaml",
            .expected_error =
                "3:19: Node 'container' is neither a string nor a map\n"
                "|                  - error: \"error\"\n"
                "|                  ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
                container:
                  name: []
            )yaml",
            .expected_error = "3:25: Node 'name' in container is not a string\n"
                              "|                  name: []\n"
                              "|                        ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
                container:
                  abbreviations: "abbr"
            )yaml",
            .expected_error = "3:34: Node 'abbreviations' is not a sequence\n"
                              "|                  abbreviations: \"abbr\"\n"
                              "|                                 ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
                container:
                  abbreviations:
                  - []
            )yaml",
            .expected_error = "4:21: Abbreviation is not a string\n"
                              "|                  - []\n"
                              "|                    ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
                container:
                  aliases: "not a sequence"
            )yaml",
            .expected_error = "3:28: Node 'aliases' is not a sequence\n"
                              "|                  aliases: \"not a sequence\"\n"
                              "|                           ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
                container:
                  aliases:
                  - "not a map"
            )yaml",
            .expected_error = "4:21: Alias entry is not a map\n"
                              "|                  - \"not a map\"\n"
                              "|                    ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
                container:
                  aliases:
                  - qualified_name: "qual"
            )yaml",
            .expected_error = "4:21: Alias entry missing 'alias' string\n"
                              "|                  - qualified_name: \"qual\"\n"
                              "|                    ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
                container:
                  aliases:
                  - alias: "my_alias"
            )yaml",
            .expected_error = "4:21: Alias entry missing"
                              " 'qualified_name' string\n"
                              "|                  - alias: \"my_alias\"\n"
                              "|                    ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
                extensions:
                - name: "math"
                  -name: "optional"
                    - name: "other"
            )yaml",
            .expected_error = "5:21: end of map not found\n"
                              "|                    - name: \"other\"\n"
                              "|                    ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              extensions: "bar"
            )yaml",
            .expected_error = "2:27: Node 'extensions' is not a sequence\n"
                              "|              extensions: \"bar\"\n"
                              "|                          ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              extensions:
                - name:
                  - something: "bar"
            )yaml",
            .expected_error = "4:19: Extension name is not a string\n"
                              "|                  - something: \"bar\"\n"
                              "|                  ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              extensions:
                - name: "math"
                  version: last
            )yaml",
            .expected_error = "4:28: Extension 'math' version is not a valid "
                              "number or 'latest'\n"
                              "|                  version: last\n"
                              "|                           ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              extensions:
                - name: "math"
                  version: -15
            )yaml",
            .expected_error = "4:28: Extension 'math' version is not a valid "
                              "number or 'latest'\n"
                              "|                  version: -15\n"
                              "|                           ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              extensions:
                - name: "math"
                  version: 1
                - name: "math"
                  version: 2
            )yaml",
            .expected_error = "5:19: Extension 'math' version 1 is already "
                              "included. Cannot also include version 2\n"
                              "|                - name: \"math\"\n"
                              "|                  ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib: "error"
            )yaml",
            .expected_error = "2:23: Standard library config ('stdlib') "
                              "is not a map\n"
                              "|              stdlib: \"error\"\n"
                              "|                      ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                disable: "error"
            )yaml",
            .expected_error = "3:26: Node 'disable' is not a boolean\n"
                              "|                disable: \"error\"\n"
                              "|                         ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                disabled: "error"
            )yaml",
            .expected_error = "3:27: Node 'disabled' is not a boolean\n"
                              "|                disabled: \"error\"\n"
                              "|                          ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                disabled: true
                disable: false
            )yaml",
            .expected_error =
                "4:26: Nodes 'disabled' and 'disable' have different values\n"
                "|                disable: false\n"
                "|                         ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                disable_macros: "error"
            )yaml",
            .expected_error = "3:33: Node 'disable_macros' is not a boolean\n"
                              "|                disable_macros: \"error\"\n"
                              "|                                ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                exclude_macros: "error"
            )yaml",
            .expected_error = "3:33: Node 'exclude_macros' is not a sequence\n"
                              "|                exclude_macros: \"error\"\n"
                              "|                                ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                exclude_macros:
                - foo: "error"
            )yaml",
            .expected_error = "4:19: Entry in 'exclude_macros' "
                              "is not a string\n"
                              "|                - foo: \"error\"\n"
                              "|                  ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                include_functions: "error"
            )yaml",
            .expected_error = "3:36: Node 'include_functions' "
                              "is not a sequence\n"
                              "|                include_functions: \"error\"\n"
                              "|                                   ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                include_functions:
                - "error"
            )yaml",
            .expected_error = "4:19: Entry in 'include_functions' "
                              "is not a map\n"
                              "|                - \"error\"\n"
                              "|                  ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                include_functions:
                - foo: "error"
            )yaml",
            .expected_error = "4:19: Function name in not specified in "
                              "'include_functions'\n"
                              "|                - foo: \"error\"\n"
                              "|                  ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                include_functions:
                - name: "foo"
                  overloads: "error"
            )yaml",
            .expected_error = "5:30: Overloads in 'include_functions' entry "
                              "is not a sequence\n"
                              "|                  overloads: \"error\"\n"
                              "|                             ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                include_functions:
                - name: "foo"
                  overloads:
                  - foo_string
            )yaml",
            .expected_error = "6:21: Overload in 'include_functions' entry "
                              "is not a map\n"
                              "|                  - foo_string\n"
                              "|                    ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              stdlib:
                include_functions:
                - name: "foo"
                  overloads:
                  - id:
                    - foo_int64
            )yaml",
            .expected_error = "7:21: Overload id in 'include_functions' entry "
                              "is not a string\n"
                              "|                    - foo_int64\n"
                              "|                    ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              variables:
                - name:
                  - type_name: "opaque"
            )yaml",
            .expected_error = "4:19: Variable name is not a string\n"
                              "|                  - type_name: \"opaque\"\n"
                              "|                  ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              variables:
                - name: "foo"
                  type_name:
                    - params:
            )yaml",
            .expected_error = "5:21: Node 'type_name' is not a string\n"
                              "|                    - params:\n"
                              "|                    ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              variables:
                - name: "foo"
                  type_name: "opaque"
                  params:
                    - type_name: "int"
                    - type_name: "A"
                      is_type_param: maybe
            )yaml",
            .expected_error = "8:38: Node 'is_type_param' is not a boolean\n"
                              "|                      is_type_param: maybe\n"
                              "|                                     ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              variables:
                - name: "foo"
                  type_name: "opaque"
                  type: "opaque"
            )yaml",
            .expected_error = "4:19: Node 'type' and 'type_name'"
                              " are mutually exclusive\n"
                              "|                  type_name: \"opaque\"\n"
                              "|                  ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              variables:
                - name: "foo"
                  type_name: "uint"
                  value: -1
            )yaml",
            .expected_error = "5:26: Failed to parse uint constant\n"
                              "|                  value: -1\n"
                              "|                         ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions: many
            )yaml",
            .expected_error = "2:26: Node 'functions' is not a sequence\n"
                              "|              functions: many\n"
                              "|                         ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions:
                - name:
                  - overloads:
            )yaml",
            .expected_error = "4:19: Function name is not a string\n"
                              "|                  - overloads:\n"
                              "|                  ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions:
                - name: "foo"
                  overloads: "error"
            )yaml",
            .expected_error = "4:30: Function 'overloads' item "
                              "is not a sequence\n"
                              "|                  overloads: \"error\"\n"
                              "|                             ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions:
                - name: "foo"
                  overloads:
                    - id:
                        - "error"
            )yaml",
            .expected_error = "6:25: Function overload id is not a string\n"
                              "|                        - \"error\"\n"
                              "|                        ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions:
                - name: "foo"
                  overloads:
                    - id: "foo_int64"
                      target:
                        - "error"
            )yaml",
            .expected_error = "7:25: Function overload target is not a map\n"
                              "|                        - \"error\"\n"
                              "|                        ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions:
                - name: "foo"
                  overloads:
                    - id: "foo_int64"
                      target:
                        type_name: "Foo"
                        params:
                          - type_name:
                              - is_type_param: true
            )yaml",
            .expected_error = "10:31: Node 'type_name' is not a string\n"
                              "|                              "
                              "- is_type_param: true\n"
                              "|                              ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions:
                - name: "foo"
                  overloads:
                    - id: "foo_int64"
                      args: "a bunch"
            )yaml",
            .expected_error = "6:29: Function overload args is not a sequence\n"
                              "|                      args: \"a bunch\"\n"
                              "|                            ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions:
                - name: "foo"
                  overloads:
                    - id: "foo_int64"
                      return: [1]
            )yaml",
            .expected_error = "6:31: Function overload return type"
                              " is neither a string nor a map\n"
                              "|                      return: [1]\n"
                              "|                              ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions:
                - name: "foo"
                  overloads:
                    - id: "foo_int64"
                      signature: "bar()"
            )yaml",
            .expected_error = "6:34: Function overload name \"bar\" "
                              "does not match function name \"foo\"\n"
                              "|                      signature: \"bar()\"\n"
                              "|                                 ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions:
                - name: "foo"
                  overloads:
                    - signature: [ "foo()" ]
            )yaml",
            .expected_error =
                "5:34: Function overload signature is not a string\n"
                "|                    - signature: [ \"foo()\" ]\n"
                "|                                 ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions:
                - name: "foo"
                  overloads:
                    - signature: "foo()"
                      target:
                        type_name: "int"
            )yaml",
            .expected_error = "6:23: Function overload signature and target "
                              "are mutually exclusive\n"
                              "|                      target:\n"
                              "|                      ^",
        },
        ParseTestCase{
            .yaml = R"yaml(
              functions:
                - name: "foo"
                  overloads:
                    - signature: "foo()"
                      args:
                        - type_name: "int"
            )yaml",
            .expected_error = "6:23: Function overload signature and args are "
                              "mutually exclusive\n"
                              "|                      args:\n"
                              "|                      ^",
        }));

std::string Unindent(std::string_view yaml) {
  absl::string_view yaml_view = yaml;
  std::vector<std::string> lines = absl::StrSplit(yaml_view, '\n');
  int indent = -1;
  std::vector<std::string> unindented_lines;
  for (auto& line : lines) {
    std::size_t pos = line.find_first_not_of(" \t");
    if (pos == std::string::npos) {
      // Skip blank lines.
      continue;
    }
    if (indent == -1) {
      indent = pos;
    }
    if (pos >= indent) {
      unindented_lines.push_back(line.substr(indent));
    } else {
      unindented_lines.push_back(line);
    }
  }
  return absl::StrJoin(unindented_lines, "\n");
}

struct ExportTestCase {
  absl::StatusOr<Config> config;
  std::string expected_yaml;
  std::string expected_alt_yaml;
};

class EnvYamlExportTest : public testing::TestWithParam<ExportTestCase> {};

TEST_P(EnvYamlExportTest, EnvYamlExport) {
  const ExportTestCase& param = GetParam();
  ASSERT_OK_AND_ASSIGN(Config config, param.config);
  std::stringstream ss;
  EnvConfigToYaml(config, ss, {.use_type_signatures = true});
  std::string yaml_output = Unindent(ss.str());
  std::string expected_yaml = Unindent(param.expected_yaml);
  EXPECT_EQ(yaml_output, expected_yaml);

  if (!param.expected_alt_yaml.empty()) {
    std::stringstream alt_ss;
    EnvConfigToYaml(config, alt_ss, {.use_type_signatures = false});
    std::string alt_yaml_output = Unindent(alt_ss.str());
    std::string expected_alt_yaml = Unindent(param.expected_alt_yaml);
    EXPECT_EQ(alt_yaml_output, expected_alt_yaml);
  }
}

std::vector<ExportTestCase> GetExportTestCases() {
  return {
      ExportTestCase{
          .config = []() {
            Config config;
            config.SetName("test.env");
            config.SetContainerConfig({.name = "test.container"});
            return config;
          }(),
          .expected_yaml = R"yaml(
                name: "test.env"
                container: "test.container"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            config.SetName("test.env");
            config.SetContainerConfig({.name = "test.container"});
            return config;
          }(),
          .expected_yaml = R"yaml(
                name: "test.env"
                container: "test.container"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            config.SetName("test.env");
            config.SetContainerConfig(
                {.name = "test.container",
                 .abbreviations = {"foo", "bar"},
                 .aliases = {
                     {.alias = "foo", .qualified_name = "test.foo"},
                     {.alias = "bar", .qualified_name = "test.bar"},
                 }});
            return config;
          }(),
          .expected_yaml = R"yaml(
                name: "test.env"
                container:
                  name: "test.container"
                  abbreviations:
                    - "bar"
                    - "foo"
                  aliases:
                    - alias: "bar"
                      qualified_name: "test.bar"
                    - alias: "foo"
                      qualified_name: "test.foo"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddExtensionConfig("math"));
            CEL_RETURN_IF_ERROR(config.AddExtensionConfig("optional", 2));
            CEL_RETURN_IF_ERROR(config.AddExtensionConfig("bindings"));
            CEL_RETURN_IF_ERROR(config.AddExtensionConfig(
                "strings", Config::ExtensionConfig::kLatest));
            return config;
          }(),
          .expected_yaml = R"yaml(
                extensions:
                  - name: "bindings"
                  - name: "math"
                  - name: "optional"
                    version: 2
                  - name: "strings"
                    version: latest
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.SetStandardLibraryConfig(Config::StandardLibraryConfig{
                    .disable = true,
                }));
            return config;
          }(),
          .expected_yaml = R"yaml(
                stdlib:
                  disabled: true
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.SetStandardLibraryConfig(Config::StandardLibraryConfig{
                    .disable_macros = true,
                }));
            return config;
          }(),
          .expected_yaml = R"yaml(
                stdlib:
                  disable_macros: true
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.SetStandardLibraryConfig(Config::StandardLibraryConfig{
                    .excluded_macros = {"map", "filter"},
                }));
            return config;
          }(),
          .expected_yaml = R"yaml(
                stdlib:
                  exclude_macros:
                    - "filter"
                    - "map"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.SetStandardLibraryConfig(Config::StandardLibraryConfig{
                    .included_macros = {"map", "filter"},
                }));
            return config;
          }(),
          .expected_yaml = R"yaml(
                stdlib:
                  include_macros:
                    - "filter"
                    - "map"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.SetStandardLibraryConfig(Config::StandardLibraryConfig{
                    .excluded_functions =
                        {
                            std::make_pair("timestamp", "string_to_timestamp"),
                            std::make_pair("_+_", "add_list"),
                            std::make_pair("matches", ""),
                            std::make_pair("_+_", "add_bytes"),
                        },
                }));
            return config;
          }(),
          .expected_yaml = R"yaml(
                stdlib:
                  exclude_functions:
                    - name: "_+_"
                      overloads:
                        - id: "add_bytes"
                        - id: "add_list"
                    - name: "matches"
                    - name: "timestamp"
                      overloads:
                        - id: "string_to_timestamp"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.SetStandardLibraryConfig(Config::StandardLibraryConfig{
                    .included_functions =
                        {
                            std::make_pair("timestamp", "string_to_timestamp"),
                            std::make_pair("_+_", "_+_(list<~A>,list<~A>)"),
                            std::make_pair("matches", ""),
                            std::make_pair("_+_", "_+_(bytes,bytes)"),
                        },
                }));
            return config;
          }(),
          .expected_yaml = R"yaml(
                stdlib:
                  include_functions:
                    - name: "_+_"
                      overloads:
                        - id: "_+_(bytes,bytes)"
                        - id: "_+_(list<~A>,list<~A>)"
                    - name: "matches"
                    - name: "timestamp"
                      overloads:
                        - id: "string_to_timestamp"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.AddVariableConfig({.name = "foo",
                                          .type_info = {.name = "null"},
                                          .value = Constant(nullptr)}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "null"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.AddVariableConfig({.name = "foo",
                                          .type_info = {.name = "bool"},
                                          .value = Constant(true)}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "bool"
                    value: true
            )yaml",
          .expected_alt_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type_name: "bool"
                    value: true
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.AddVariableConfig({.name = "foo",
                                          .type_info = {.name = "int"},
                                          .value = Constant(int64_t{42})}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "int"
                    value: 42
            )yaml",
          .expected_alt_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type_name: "int"
                    value: 42
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.AddVariableConfig({.name = "foo",
                                          .type_info = {.name = "uint"},
                                          .value = Constant(uint64_t{777})}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "uint"
                    value: 777
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.AddVariableConfig({.name = "foo",
                                          .type_info = {.name = "double"},
                                          .value = Constant(0.75)}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "double"
                    value: 0.75
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(
                config.AddVariableConfig({.name = "foo",
                                          .type_info = {.name = "double"},
                                          .value = Constant(3.14)}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "double"
                    value: 3.14
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddVariableConfig(
                {.name = "foo",
                 .type_info = {.name = "double"},
                 .value = Constant(3.141592653589793)}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "double"
                    value: 3.141592653589793
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddVariableConfig(
                {.name = "foo",
                 .type_info = {.name = "double"},
                 .value = Constant(std::numeric_limits<double>::quiet_NaN())}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "double"
                    value: .nan
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddVariableConfig(
                {.name = "foo",
                 .type_info = {.name = "double"},
                 .value = Constant(std::numeric_limits<double>::infinity())}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "double"
                    value: .inf
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddVariableConfig(
                {.name = "foo",
                 .type_info = {.name = "double"},
                 .value = Constant(-std::numeric_limits<double>::infinity())}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "double"
                    value: -.inf
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddVariableConfig(
                {.name = "foo",
                 .type_info = {.name = "bytes"},
                 .value = Constant(
                     BytesConstant(absl::string_view("\xff\x00\x01", 3)))}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "bytes"
                    value: b"\xff\x00\x01"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            Constant c;
            c.set_string_value("'single' \"double\"");
            CEL_RETURN_IF_ERROR(config.AddVariableConfig(
                {.name = "foo",
                 .type_info = {.name = "string"},
                 .value = Constant(StringConstant("'single' \"double\""))}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "string"
                    value: "'single' \"double\""
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddVariableConfig(
                {.name = "foo",
                 .type_info = {.name = "duration"},
                 .value = Constant(absl::Hours(1) + absl::Minutes(2) +
                                   absl::Seconds(3))}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "duration"
                    value: 1h2m3s
            )yaml",
          .expected_alt_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type_name: "duration"
                    value: 1h2m3s
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddVariableConfig(
                {.name = "foo",
                 .type_info = {.name = "timestamp"},
                 .value = Constant(absl::FromUnixSeconds(1767323045))}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "timestamp"
                    value: 2026-01-02T03:04:05Z
            )yaml",
          .expected_alt_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type_name: "timestamp"
                    value: 2026-01-02T03:04:05Z
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddVariableConfig(
                {.name = "foo",
                 .type_info = {.name =
                                   "google.expr.proto3.test.TestAllTypes"}}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "google.expr.proto3.test.TestAllTypes"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddVariableConfig(
                {.name = "foo",
                 .type_info = {
                     .name = "A",
                     .params = {{.name = "int"},
                                {.name = "B", .is_type_param = true}}}}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type: "A<int,~B>"
            )yaml",
          .expected_alt_yaml = R"yaml(
                variables:
                  - name: "foo"
                    type_name: "A"
                    params:
                      - type_name: "int"
                      - type_name: "B"
                        is_type_param: true
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddFunctionConfig({.name = "foo"}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                functions:
                  - name: "foo"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddFunctionConfig(
                {.name = "foo",
                 .overload_configs = {
                     {.overload_id = "foo_overload_id",
                      .is_member_function = true,
                      .parameters = {{.name = "timestamp"},
                                     {.name = "A",
                                      .params = {{.name = "B",
                                                  .is_type_param = true}}}},
                      .return_type = {.name = "int"}},
                 }}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                functions:
                  - name: "foo"
                    overloads:
                      - id: "foo_overload_id"
                        signature: "timestamp.foo(A<~B>)"
                        return: "int"
            )yaml",
          .expected_alt_yaml = R"yaml(
                functions:
                  - name: "foo"
                    overloads:
                      - id: "foo_overload_id"
                        target:
                          type_name: "timestamp"
                        args:
                          - type_name: "A"
                            params:
                              - type_name: "B"
                                is_type_param: true
                        return:
                          type_name: "int"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddFunctionConfig(
                {.name = "foo",
                 .description = "my desc",
                 .overload_configs = {
                     {.overload_id = "foo_overload_a",
                      .parameters = {{.name = "timestamp"}},
                      .return_type = {.name = "list",
                                      .params = {{.name = "int"}}}},
                     {.overload_id = "foo_overload_b",
                      .parameters = {{.name = "double"},
                                     {.name = "A", .params = {{.name = "B"}}}},
                      .return_type = {.name = "string"}},
                 }}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                functions:
                  - name: "foo"
                    description: "my desc"
                    overloads:
                      - id: "foo_overload_b"
                        signature: "foo(double,A<B>)"
                        return: "string"
                      - id: "foo_overload_a"
                        signature: "foo(timestamp)"
                        return: "list<int>"
            )yaml",
          .expected_alt_yaml = R"yaml(
                functions:
                  - name: "foo"
                    description: "my desc"
                    overloads:
                      - id: "foo_overload_b"
                        args:
                          - type_name: "double"
                          - type_name: "A"
                            params:
                              - type_name: "B"
                        return:
                          type_name: "string"
                      - id: "foo_overload_a"
                        args:
                          - type_name: "timestamp"
                        return:
                          type_name: "list"
                          params:
                            - type_name: "int"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddFunctionConfig(
                {.name = "foo",
                 .overload_configs = {
                     {.overload_id = "timestamp.foo(A<~B>)",
                      .is_member_function = true,
                      .parameters = {{.name = "timestamp"},
                                     {.name = "A",
                                      .params = {{.name = "B",
                                                  .is_type_param = true}}}},
                      .return_type = {.name = "int"}},
                 }}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                functions:
                  - name: "foo"
                    overloads:
                      - signature: "timestamp.foo(A<~B>)"
                        return: "int"
            )yaml",
          .expected_alt_yaml = R"yaml(
                functions:
                  - name: "foo"
                    overloads:
                      - id: "timestamp.foo(A<~B>)"
                        target:
                          type_name: "timestamp"
                        args:
                          - type_name: "A"
                            params:
                              - type_name: "B"
                                is_type_param: true
                        return:
                          type_name: "int"
            )yaml",
      },
      ExportTestCase{
          .config = []() -> absl::StatusOr<Config> {
            Config config;
            CEL_RETURN_IF_ERROR(config.AddTypeConfig(
                {.kind = Config::TypeConfig::Kind::kOpaque,
                 .type_info = {
                     .name = "foo.Baz",
                     .params = {{.name = "K", .is_type_param = true},
                                {.name = "V", .is_type_param = true}}}}));
            CEL_RETURN_IF_ERROR(
                config.AddTypeConfig({.kind = Config::TypeConfig::Kind::kOpaque,
                                      .type_info = {.name = "foo.Bar"}}));
            return config;
          }(),
          .expected_yaml = R"yaml(
                types:
                  - name: "foo.Bar"
                    kind: opaque
                  - name: "foo.Baz"
                    kind: opaque
                    params: ["~K", "~V"]
            )yaml",
      },
  };
};

INSTANTIATE_TEST_SUITE_P(EnvYamlExportTest, EnvYamlExportTest,
                         ::testing::ValuesIn(GetExportTestCases()));

class EnvYamlStructuredRoundTripTest
    : public testing::TestWithParam<std::string> {};

TEST_P(EnvYamlStructuredRoundTripTest, EnvYamlRoundTrip) {
  const std::string& yaml = Unindent(GetParam());
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(yaml));

  std::stringstream ss;
  EnvConfigToYaml(config, ss);
  EXPECT_EQ(ss.str(), yaml);
}

std::vector<std::string> GetStructuredRoundTripTestCases() {
  return {
      R"yaml(
        stdlib:
          disabled: true
          disable_macros: true
      )yaml",
      R"yaml(
        name: "test.env"
        container: "common.proto.prefix"
        extensions:
          - name: "math"
          - name: "optional"
            version: 2
        stdlib:
          include_macros:
            - "filter"
            - "map"
          include_functions:
            - name: "_+_"
              overloads:
                - id: "add_bytes"
                - id: "add_list"
            - name: "matches"
            - name: "timestamp"
              overloads:
                - id: "string_to_timestamp"
      )yaml",
      R"yaml(
        container:
          name: "test.container"
          abbreviations:
            - "abbr1.Abbr1"
            - "abbr2.Abbr2"
          aliases:
            - alias: "alias1"
              qualified_name: "qual.name1"
            - alias: "alias2"
              qualified_name: "qual.name2"
      )yaml",
      R"yaml(
        extensions:
          - name: "bindings"
          - name: "math"
        stdlib:
          exclude_macros:
            - "filter"
            - "map"
          exclude_functions:
            - name: "_+_"
              overloads:
                - id: "add_bytes"
                - id: "add_list"
            - name: "matches"
            - name: "timestamp"
              overloads:
                - id: "string_to_timestamp"
      )yaml",
      R"yaml(
          functions:
            - name: "bar"
            - name: "foo"
      )yaml",
  };
}

INSTANTIATE_TEST_SUITE_P(
    EnvYamlStructuredRoundTripTest, EnvYamlStructuredRoundTripTest,
    ::testing::ValuesIn(GetStructuredRoundTripTestCases()));

class EnvYamlSignatureRoundTripTest
    : public testing::TestWithParam<std::string> {};

TEST_P(EnvYamlSignatureRoundTripTest, EnvYamlRoundTrip) {
  const std::string& yaml = Unindent(GetParam());
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(yaml));

  std::stringstream ss;
  EnvConfigToYaml(config, ss, {.use_type_signatures = true});
  EXPECT_EQ(ss.str(), yaml);
}

std::vector<std::string> GetSignatureRoundTripTestCases() {
  return {
      R"yaml(
        variables:
          - name: "a"
            type: "null"
          - name: "b"
            type: "bool"
            value: true
          - name: "c"
            type: "int"
            value: 42
          - name: "d"
            type: "uint"
            value: 777
          - name: "e"
            type: "double"
            value: 0.75
          - name: "f"
            type: "bytes"
            value: b"\xff\x00\x01"
          - name: "g"
            type: "string"
            value: "plain 'single' \"double\""
          - name: "h"
            type: "duration"
            value: 1h2m3s
          - name: "i"
            type: "timestamp"
            value: 2026-01-02T03:04:05Z
      )yaml",
      R"yaml(
          functions:
            - name: "foo"
              overloads:
                - id: "foo_overload_id"
                  signature: "timestamp.foo(A<~B>)"
                  return: "int"
      )yaml",
      R"yaml(
          functions:
            - name: "foo"
              overloads:
                - id: "foo_overload_id"
                  signature: "foo(timestamp,A<~B>)"
                  return: "list<int>"
      )yaml",
      R"yaml(
          functions:
            - name: "foo"
              overloads:
                - signature: "timestamp.foo(A<~B>)"
                  return: "int"
      )yaml",
      R"yaml(
          types:
            - name: "foo.Bar"
              kind: opaque
            - name: "foo.Baz"
              kind: opaque
              params: ["~K", "~V"]
          variables:
            - name: "a"
              type: "foo.Bar"
            - name: "b"
              type: "foo.Baz<int,string>"
      )yaml",
      // Declared type names may contain CEL reserved words.
      R"yaml(
          types:
            - name: "a.namespace.B"
              kind: opaque
              params: ["~T"]
            - name: "com.example.package.Foo"
              kind: opaque
          variables:
            - name: "a"
              type: "a.namespace.B<com.example.package.Foo>"
      )yaml",
  };
}

INSTANTIATE_TEST_SUITE_P(EnvYamlSignatureRoundTripTest,
                         EnvYamlSignatureRoundTripTest,
                         ::testing::ValuesIn(GetSignatureRoundTripTestCases()));

TEST(EnvYamlTest, UnhandledFieldsAreIgnoredWithWarnings) {
  std::vector<std::string> warnings;
  ASSERT_OK_AND_ASSIGN(
      Config config,
      EnvConfigFromYaml("name: test\n"
                        "imports:\n"
                        "  - name: google.protobuf.Timestamp\n"
                        "limits:\n"
                        "  - name: cel.limit.expression_code_points\n"
                        "    value: 10\n"
                        "validators:\n"
                        "  - name: cel.validator.duration\n"
                        "features:\n"
                        "  - name: cel.feature.macro_call_tracking\n"
                        "    enabled: true\n"
                        "not_a_field: true\n"
                        "variables:\n"
                        "  - name: x\n"
                        "    type_name: int\n"
                        "    typ: int\n",
                        {.warnings = &warnings}));

  EXPECT_EQ(config.GetName(), "test");
  EXPECT_THAT(config.GetVariableConfigs(), SizeIs(1));
  EXPECT_THAT(warnings,
              ElementsAre("2:1: Field 'imports' is not supported",
                          "4:1: Field 'limits' is not supported",
                          "7:1: Field 'validators' is not supported",
                          "9:1: Field 'features' is not supported",
                          "12:1: Unknown field 'not_a_field' in config",
                          "16:5: Unknown field 'typ' in variable"));
}

TEST(EnvYamlTest, UnhandledFieldsAreIgnoredWithoutWarningsOutput) {
  EXPECT_THAT(EnvConfigFromYaml("limits: []\nnot_a_field: true\n"), IsOk());
}

TEST(EnvYamlTest, NoWarningsWhenAllFieldsAreHandled) {
  std::vector<std::string> warnings;
  EXPECT_THAT(EnvConfigFromYaml("name: test\n"
                                "description: a description\n"
                                "stdlib:\n"
                                "  disable: true\n",
                                {.warnings = &warnings}),
              IsOk());
  EXPECT_THAT(warnings, IsEmpty());
}

TEST(EnvYamlTest, StrictReturnsAllWarningsAsOneError) {
  std::vector<std::string> warnings;
  absl::StatusOr<Config> config = EnvConfigFromYaml(
      "limits: []\n"
      "not_a_field: true\n"
      "extensions:\n"
      "  - name: math\n"
      "    versions: 1\n",
      {.warnings = &warnings, .strict = true});

  EXPECT_THAT(config, StatusIs(absl::StatusCode::kInvalidArgument,
                               "Unhandled fields in CEL environment config:\n"
                               "1:1: Field 'limits' is not supported\n"
                               "2:1: Unknown field 'not_a_field' in config\n"
                               "5:5: Unknown field 'versions' in extension"));
  EXPECT_THAT(warnings, IsEmpty());
}

TEST(EnvYamlTest, StrictReportsParseErrorsBeforeUnhandledFields) {
  EXPECT_THAT(
      EnvConfigFromYaml("not_a_field: true\nvariables: 1\n", {.strict = true}),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Node 'variables' is not a sequence")));
}

struct StrictTestCase {
  std::string yaml;
  std::string expected_error;
};

class EnvYamlStrictTest : public testing::TestWithParam<StrictTestCase> {};

TEST_P(EnvYamlStrictTest, RejectsUnhandledField) {
  const StrictTestCase& param = GetParam();
  // The config is accepted unless strict is set.
  EXPECT_THAT(EnvConfigFromYaml(param.yaml), IsOk());
  EXPECT_THAT(EnvConfigFromYaml(param.yaml, {.strict = true}),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr(param.expected_error)));
}

INSTANTIATE_TEST_SUITE_P(
    EnvYamlStrictTest, EnvYamlStrictTest,
    testing::ValuesIn(std::vector<StrictTestCase>{
        {"imports:\n  - name: a.B\n", "1:1: Field 'imports' is not supported"},
        {"name: test\nlimits: []\n", "2:1: Field 'limits' is not supported"},
        {"validators: []\n", "1:1: Field 'validators' is not supported"},
        {"features: []\n", "1:1: Field 'features' is not supported"},
        {"not_a_field: true\n", "1:1: Unknown field 'not_a_field' in config"},
        {"container:\n  name: a\n  alias: b\n",
         "3:3: Unknown field 'alias' in container"},
        {"container:\n  aliases:\n    - alias: a\n      qualified_name: b\n"
         "      name: c\n",
         "5:7: Unknown field 'name' in alias"},
        {"extensions:\n  - name: math\n    versions: 1\n",
         "3:5: Unknown field 'versions' in extension"},
        {"stdlib:\n  disable_macro: true\n",
         "2:3: Unknown field 'disable_macro' in stdlib"},
        {"stdlib:\n  exclude_functions:\n    - name: matches\n"
         "      overload: a\n",
         "4:7: Unknown field 'overload' in function selector"},
        {"stdlib:\n  exclude_functions:\n    - name: matches\n"
         "      overloads:\n        - id: a\n          name: b\n",
         "6:11: Unknown field 'name' in overload selector"},
        {"context_variable:\n  type_name: a.B\n  name: c\n",
         "3:3: Unknown field 'name' in context_variable"},
        {"variables:\n  - name: x\n    type_name: int\n    typ: int\n",
         "4:5: Unknown field 'typ' in variable"},
        {"variables:\n  - name: x\n    type:\n      type_name: list\n"
         "      params:\n        - type_name: int\n          name: y\n",
         "7:11: Unknown field 'name' in type"},
        {"functions:\n  - name: f\n    overload: []\n",
         "3:5: Unknown field 'overload' in function"},
        {"functions:\n  - name: f\n    overloads:\n      - id: f_int\n"
         "        arg: []\n        return:\n          type_name: int\n",
         "5:9: Unknown field 'arg' in overload"},
        {"functions:\n  - name: f\n    overloads:\n      - id: f_int\n"
         "        args:\n          - type_name: int\n            name: x\n"
         "        return:\n          type_name: int\n",
         "7:13: Unknown field 'name' in type"},
        {"types:\n  - name: foo.Bar\n    kind: opaque\n    opaque: x\n",
         "4:5: Unknown field 'opaque' in type declaration"},
    }));

TEST(EnvYamlTest, StrictAcceptsSupportedFields) {
  for (const std::string& yaml : GetStructuredRoundTripTestCases()) {
    EXPECT_THAT(EnvConfigFromYaml(yaml, {.strict = true}), IsOk()) << yaml;
  }
  for (const std::string& yaml : GetSignatureRoundTripTestCases()) {
    EXPECT_THAT(EnvConfigFromYaml(yaml, {.strict = true}), IsOk()) << yaml;
  }
  EXPECT_THAT(EnvConfigFromYaml("description: a description\n"
                                "stdlib:\n"
                                "  disable: true\n",
                                {.strict = true}),
              IsOk());
}

TEST(EnvYamlTest, RejectsDuplicateKeys) {
  EXPECT_THAT(EnvConfigFromYaml("variables:\n"
                                "  - name: x\n"
                                "    type: bool\n"
                                "    type: int\n"),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("4:5: Duplicate key 'type'")));
  EXPECT_THAT(EnvConfigFromYaml("name: a\n"
                                "name: b\n"),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("2:1: Duplicate key 'name'")));
}

TEST(EnvYamlTest, RejectsExcessiveNestingDepth) {
  std::string deep_yaml = std::string(102, '[') + std::string(102, ']');
  EXPECT_THAT(EnvConfigFromYaml(deep_yaml),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("YAML nesting depth exceeds maximum")));
}

TEST(EnvYamlTest, RejectsExcessiveNodeCount) {
  std::string alias_bomb = "a0: &a0 [1, 1]\n";
  for (int i = 1; i <= 20; ++i) {
    absl::StrAppendFormat(&alias_bomb, "a%d: &a%d [*a%d, *a%d]\n", i, i, i - 1,
                          i - 1);
  }
  EXPECT_THAT(EnvConfigFromYaml(alias_bomb),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("YAML node count exceeds maximum")));
}

TEST(EnvYamlTest, RejectsExcessiveTypeSignatureNestingDepth) {
  std::string sig = "int";
  for (int i = 0; i < 200; ++i) {
    sig = absl::StrCat("list<", sig, ">");
  }
  std::string yaml =
      absl::StrCat("variables:\n  - name: deep\n    type: \"", sig, "\"\n");
  EXPECT_THAT(EnvConfigFromYaml(yaml),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("nesting depth exceeds maximum")));
}

TEST(EnvYamlTest, CanonicalizesTypeAndTypeDynToBareType) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
    variables:
      - name: t_bare
        type: type
      - name: t_dyn
        type: "type<dyn>"
      - name: t_nested
        type: "type<type<dyn>>"
      - name: t_structured
        type_name: type
        params:
          - type_name: dyn
  )yaml"));

  std::stringstream ss;
  EnvConfigToYaml(config, ss, {.use_type_signatures = true});
  EXPECT_EQ(Unindent(ss.str()), Unindent(R"yaml(
    variables:
      - name: "t_bare"
        type: "type"
      - name: "t_dyn"
        type: "type"
      - name: "t_nested"
        type: "type<type>"
      - name: "t_structured"
        type: "type"
  )yaml"));
}

}  // namespace
}  // namespace cel
