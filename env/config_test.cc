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

#include "env/config.h"

#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "common/constant.h"
#include "internal/testing.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::testing::AllOf;
using ::testing::ElementsAre;
using ::testing::Field;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::SizeIs;
using ::testing::UnorderedElementsAre;
using ::testing::Values;

TEST(EnvConfigTest, ExtensionConfigs) {
  Config config;
  ASSERT_THAT(
      config.AddExtensionConfig("math", Config::ExtensionConfig::kLatest),
      IsOk());
  ASSERT_THAT(config.AddExtensionConfig("optional", 2), IsOk());
  ASSERT_THAT(config.AddExtensionConfig("strings"), IsOk());

  EXPECT_THAT(config.GetExtensionConfigs(),
              UnorderedElementsAre(
                  AllOf(Field(&Config::ExtensionConfig::name, "math"),
                        Field(&Config::ExtensionConfig::version,
                              Config::ExtensionConfig::kLatest)),
                  AllOf(Field(&Config::ExtensionConfig::name, "optional"),
                        Field(&Config::ExtensionConfig::version, 2)),
                  AllOf(Field(&Config::ExtensionConfig::name, "strings"),
                        Field(&Config::ExtensionConfig::version, 0))));
}

TEST(EnvConfigTest, ExtensionConfigConflict) {
  Config config;
  ASSERT_THAT(config.AddExtensionConfig("math", 2), IsOk());
  ASSERT_THAT(config.AddExtensionConfig("math", 2), IsOk());
  EXPECT_THAT(config.AddExtensionConfig("math", 3),
              StatusIs(absl::StatusCode::kAlreadyExists,
                       HasSubstr("Extension 'math' version 2 is already "
                                 "included. Cannot also include version 3")));

  Config config2;
  ASSERT_THAT(
      config2.AddExtensionConfig("strings", Config::ExtensionConfig::kLatest),
      IsOk());
  EXPECT_THAT(
      config2.AddExtensionConfig("strings", 0),
      StatusIs(
          absl::StatusCode::kAlreadyExists,
          HasSubstr("Extension 'strings' version 'latest' is already included. "
                    "Cannot also include version 0")));

  Config config3;
  ASSERT_THAT(config3.AddExtensionConfig("strings", 0), IsOk());
  EXPECT_THAT(
      config3.AddExtensionConfig("strings", Config::ExtensionConfig::kLatest),
      StatusIs(
          absl::StatusCode::kAlreadyExists,
          HasSubstr("Extension 'strings' version 0 is already included. Cannot "
                    "also include version 'latest'")));
}

struct StandardLibraryConfigTestCase {
  Config::StandardLibraryConfig standard_library_config;
  std::string expected_error;  // Empty if no error is expected.
};

class StandardLibraryConfigTest
    : public testing::TestWithParam<StandardLibraryConfigTestCase> {};

TEST_P(StandardLibraryConfigTest, StandardLibraryConfig) {
  const StandardLibraryConfigTestCase& param = GetParam();

  Config config;
  absl::Status status =
      config.SetStandardLibraryConfig(param.standard_library_config);
  if (param.expected_error.empty()) {
    EXPECT_THAT(status, IsOk());
  } else {
    EXPECT_THAT(status, StatusIs(absl::StatusCode::kInvalidArgument,
                                 HasSubstr(param.expected_error)));
  }
}

INSTANTIATE_TEST_SUITE_P(
    StandardLibraryConfigTest, StandardLibraryConfigTest,
    Values(
        StandardLibraryConfigTestCase{
            .standard_library_config = {},
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {
                    .included_functions = {{"_+_", "add_int64"},
                                           {"_+_", "add_list"}},
                },
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {
                    .included_functions = {{"_+_", "add(int,int)"},
                                           {"_+_", "add(list,list)"}},
                },
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {
                    .excluded_functions = {{"_+_", "add_int64"},
                                           {"_+_", "add_list"}},
                },
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {
                    .excluded_functions = {{"_+_", "add(int,int)"},
                                           {"_+_", "add(list,list)"}},
                },
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {
                    .included_macros = {"all", "exists"},
                    .excluded_macros = {"map", "filter"},
                },
            .expected_error = "Cannot set both included and excluded macros.",
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {
                    .included_functions = {{"_+_", "add_int64"},
                                           {"_+_", "add_list"}},
                    .excluded_functions = {{"_-_", ""}},
                },
            .expected_error =
                "Cannot set both included and excluded functions.",
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {
                    .included_functions = {{"_+_", "add(int,int)"}},
                    .excluded_functions = {{"_-_", ""}},
                },
            .expected_error =
                "Cannot set both included and excluded functions.",
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {
                    .included_functions = {{"_+_", ""}, {"_+_", "add_list"}},
                },
            .expected_error = "Cannot include function '_+_' and also its "
                              "specific overload 'add_list'",
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {
                    .included_functions = {{"_+_", ""},
                                           {"_+_", "add(int,int)"}},
                },
            .expected_error = "Cannot include function '_+_' and also its "
                              "specific overload 'add(int,int)'",
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {
                    .excluded_functions = {{"_+_", ""}, {"_+_", "add_list"}},
                },
            .expected_error = "Cannot exclude function '_+_' and also its "
                              "specific overload 'add_list'",
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {
                    .excluded_functions = {{"_+_", ""},
                                           {"_+_", "add(int,int)"}},
                },
            .expected_error = "Cannot exclude function '_+_' and also its "
                              "specific overload 'add(int,int)'",
        }));

TEST(TypeConfigTest, AddOpaqueAndAbstractTypes) {
  Config config;
  ASSERT_THAT(config.AddTypeConfig({.kind = Config::TypeConfig::Kind::kOpaque,
                                    .type_info = {.name = "foo.Bar"}}),
              IsOk());
  ASSERT_THAT(
      config.AddTypeConfig(
          {.kind = Config::TypeConfig::Kind::kAbstract,
           .type_info = {.name = "foo.Baz",
                         .params = {{.name = "K", .is_type_param = true},
                                    {.name = "string"}}}}),
      IsOk());

  ASSERT_THAT(config.GetTypeConfigs(), SizeIs(2));
  EXPECT_EQ(config.GetTypeConfigs()[0].kind, Config::TypeConfig::Kind::kOpaque);
  EXPECT_EQ(config.GetTypeConfigs()[0].type_info.name, "foo.Bar");
  EXPECT_THAT(config.GetTypeConfigs()[0].type_info.params, IsEmpty());

  EXPECT_EQ(config.GetTypeConfigs()[1].kind,
            Config::TypeConfig::Kind::kAbstract);
  EXPECT_EQ(config.GetTypeConfigs()[1].type_info.name, "foo.Baz");
  ASSERT_THAT(config.GetTypeConfigs()[1].type_info.params, SizeIs(2));
  EXPECT_EQ(config.GetTypeConfigs()[1].type_info.params[0].name, "K");
  EXPECT_TRUE(config.GetTypeConfigs()[1].type_info.params[0].is_type_param);
  EXPECT_EQ(config.GetTypeConfigs()[1].type_info.params[1].name, "string");
  EXPECT_FALSE(config.GetTypeConfigs()[1].type_info.params[1].is_type_param);
}

Config::TypeConfig OpaqueTypeConfig(std::string name) {
  return Config::TypeConfig{.kind = Config::TypeConfig::Kind::kOpaque,
                            .type_info = {.name = std::move(name)}};
}

Config::TypeConfig AbstractTypeConfig(std::string name,
                                      std::vector<Config::TypeInfo> params) {
  return Config::TypeConfig{
      .kind = Config::TypeConfig::Kind::kAbstract,
      .type_info = {.name = std::move(name), .params = std::move(params)}};
}

Config::TypeInfo TypeParam(std::string name) {
  return Config::TypeInfo{.name = std::move(name), .is_type_param = true};
}

struct InvalidTypeConfigTestCase {
  std::string test_name;
  Config::TypeConfig type_config;
  std::string expected_error;
};

class InvalidTypeConfigTest
    : public testing::TestWithParam<InvalidTypeConfigTestCase> {};

TEST_P(InvalidTypeConfigTest, AddTypeConfig) {
  const InvalidTypeConfigTestCase& param = GetParam();
  Config config;
  EXPECT_THAT(config.AddTypeConfig(param.type_config),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr(param.expected_error)));
  EXPECT_THAT(config.GetTypeConfigs(), IsEmpty());
}

INSTANTIATE_TEST_SUITE_P(
    InvalidTypeConfigTest, InvalidTypeConfigTest,
    Values(
        InvalidTypeConfigTestCase{
            .test_name = "EmptyName",
            .type_config = OpaqueTypeConfig(""),
            .expected_error = "Declared type name is empty",
        },
        InvalidTypeConfigTestCase{
            .test_name = "TypeParam",
            .type_config = {.kind = Config::TypeConfig::Kind::kOpaque,
                            .type_info = TypeParam("T")},
            .expected_error = "cannot be a type parameter",
        },
        InvalidTypeConfigTestCase{
            .test_name = "OpaqueWithParams",
            .type_config = {.kind = Config::TypeConfig::Kind::kOpaque,
                            .type_info = {.name = "foo.Bar",
                                          .params = {{.name = "int"}}}},
            .expected_error = "cannot have type parameters",
        },
        InvalidTypeConfigTestCase{
            .test_name = "AbstractWithoutParams",
            .type_config = AbstractTypeConfig("foo.Bar", {}),
            .expected_error = "must have type parameters",
        },
        InvalidTypeConfigTestCase{
            .test_name = "EmptyTypeParamName",
            .type_config = AbstractTypeConfig("foo.Baz", {TypeParam("")}),
            .expected_error = "Type parameter name is empty",
        },
        InvalidTypeConfigTestCase{
            .test_name = "TypeParamWithParams",
            .type_config = AbstractTypeConfig("foo.Baz",
                                              {{.name = "T",
                                                .params = {{.name = "int"}},
                                                .is_type_param = true}}),
            .expected_error = "Type parameter 'T' cannot have type parameters",
        },
        InvalidTypeConfigTestCase{
            .test_name = "TypeParamStartsWithDigit",
            .type_config = AbstractTypeConfig("foo.Baz", {TypeParam("1x")}),
            .expected_error = "Type parameter '1x' is not a valid identifier",
        },
        InvalidTypeConfigTestCase{
            .test_name = "TypeParamWithComma",
            .type_config = AbstractTypeConfig("foo.Baz", {TypeParam("a,b")}),
            .expected_error = "Type parameter 'a,b' is not a valid identifier",
        },
        InvalidTypeConfigTestCase{
            .test_name = "QualifiedTypeParam",
            .type_config = AbstractTypeConfig("foo.Baz", {TypeParam("a.b")}),
            .expected_error = "Type parameter 'a.b' is not a valid identifier",
        },
        InvalidTypeConfigTestCase{
            .test_name = "NestedInvalidTypeParam",
            .type_config = AbstractTypeConfig(
                "foo.Baz", {{.name = "list", .params = {TypeParam("1x")}}}),
            .expected_error = "Type parameter '1x' is not a valid identifier",
        },
        InvalidTypeConfigTestCase{
            .test_name = "EmptyTypeArgName",
            .type_config = AbstractTypeConfig("foo.Baz", {{.name = ""}}),
            .expected_error = "Type argument name is empty",
        },
        InvalidTypeConfigTestCase{
            .test_name = "TypeArgWithComma",
            .type_config = AbstractTypeConfig("foo.Baz", {{.name = "a,b"}}),
            .expected_error = "Type argument 'a,b' is not a valid type name",
        },
        InvalidTypeConfigTestCase{
            .test_name = "TypeArgWithEmptySegment",
            .type_config = AbstractTypeConfig("foo.Baz",
                                              {{.name = "foo..Bar"}}),
            .expected_error =
                "Type argument 'foo..Bar' is not a valid type name",
        },
        InvalidTypeConfigTestCase{
            .test_name = "PrimitiveWithParams",
            .type_config = AbstractTypeConfig(
                "foo.Baz", {{.name = "int", .params = {{.name = "string"}}}}),
            .expected_error = "Type 'int' cannot have type parameters",
        },
        InvalidTypeConfigTestCase{
            .test_name = "NestedPrimitiveWithParams",
            .type_config = AbstractTypeConfig(
                "foo.Baz", {{.name = "list",
                             .params = {{.name = "int",
                                         .params = {{.name = "string"}}}}}}),
            .expected_error = "Type 'int' cannot have type parameters",
        },
        InvalidTypeConfigTestCase{
            .test_name = "WellKnownTypeWithParams",
            .type_config = AbstractTypeConfig(
                "foo.Baz", {{.name = "google.protobuf.Struct",
                             .params = {{.name = "int"}}}}),
            .expected_error =
                "Type 'google.protobuf.Struct' cannot have type parameters",
        },
        InvalidTypeConfigTestCase{
            .test_name = "ListWithTwoParams",
            .type_config = AbstractTypeConfig(
                "foo.Baz", {{.name = "list",
                             .params = {{.name = "int"}, {.name = "int"}}}}),
            .expected_error = "Type 'list' expects at most 1 type parameter, "
                              "got 2",
        },
        InvalidTypeConfigTestCase{
            .test_name = "TypeWithTwoParams",
            .type_config = AbstractTypeConfig(
                "foo.Baz", {{.name = "type",
                             .params = {{.name = "int"}, {.name = "int"}}}}),
            .expected_error = "Type 'type' expects at most 1 type parameter, "
                              "got 2",
        },
        InvalidTypeConfigTestCase{
            .test_name = "MapWithOneParam",
            .type_config = AbstractTypeConfig(
                "foo.Baz", {{.name = "map", .params = {{.name = "int"}}}}),
            .expected_error =
                "Type 'map' expects 0 or 2 type parameters, got 1",
        },
        InvalidTypeConfigTestCase{
            .test_name = "MapWithThreeParams",
            .type_config = AbstractTypeConfig("foo.Baz",
                                              {{.name = "map",
                                                .params = {{.name = "int"},
                                                           {.name = "int"},
                                                           {.name = "int"}}}}),
            .expected_error =
                "Type 'map' expects 0 or 2 type parameters, got 3",
        },
        InvalidTypeConfigTestCase{
            .test_name = "OptionalWithoutParams",
            .type_config = AbstractTypeConfig("foo.Baz",
                                              {{.name = "optional_type"}}),
            .expected_error =
                "Type 'optional_type' expects 1 type parameter, got 0",
        },
        InvalidTypeConfigTestCase{
            .test_name = "OptionalWithTwoParams",
            .type_config = AbstractTypeConfig(
                "foo.Baz", {{.name = "optional_type",
                             .params = {{.name = "int"}, {.name = "int"}}}}),
            .expected_error =
                "Type 'optional_type' expects 1 type parameter, got 2",
        },
        InvalidTypeConfigTestCase{
            .test_name = "TypeParamReservedWord",
            .type_config = AbstractTypeConfig("foo.Baz", {TypeParam("in")}),
            .expected_error = "Type parameter 'in' is not a valid identifier",
        },
        InvalidTypeConfigTestCase{
            .test_name = "UnsupportedTypeKind",
            .type_config = {.kind = static_cast<Config::TypeConfig::Kind>(99),
                            .type_info = {.name = "foo.Bar"}},
            .expected_error = "Unsupported type declaration kind",
        },
        InvalidTypeConfigTestCase{
            .test_name = "FunctionTypeArg",
            .type_config = AbstractTypeConfig("foo.Baz",
                                              {{.name = "function"}}),
            .expected_error =
                "Type 'function' cannot be used as a type argument",
        }),
    [](const testing::TestParamInfo<InvalidTypeConfigTestCase>& info) {
      return info.param.test_name;
    });

class BuiltinTypeNameTest : public testing::TestWithParam<absl::string_view> {};

TEST_P(BuiltinTypeNameTest, RejectsBuiltinAndWellKnownTypeNames) {
  Config config;
  EXPECT_THAT(config.AddTypeConfig(OpaqueTypeConfig(std::string(GetParam()))),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("cannot be declared")));
}

INSTANTIATE_TEST_SUITE_P(
    BuiltinTypeNameTest, BuiltinTypeNameTest,
    Values("int", "string", "dyn", "null", "null_type", "any", "timestamp",
           "duration", "bool_wrapper", "int_wrapper", "uint_wrapper",
           "double_wrapper", "string_wrapper", "bytes_wrapper", "list", "map",
           "type", "function", "optional_type", "google.protobuf.Timestamp",
           "google.protobuf.Any", "google.protobuf.ListValue"));

class InvalidTypeNameTest : public testing::TestWithParam<absl::string_view> {};

TEST_P(InvalidTypeNameTest, RejectsInvalidTypeNames) {
  Config config;
  EXPECT_THAT(config.AddTypeConfig(OpaqueTypeConfig(std::string(GetParam()))),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("is not a valid type name")));
}

INSTANTIATE_TEST_SUITE_P(InvalidTypeNameTest, InvalidTypeNameTest,
                         Values(".foo.Bar", "foo.Bar.", "foo..Bar", "123",
                                "foo.123", "foo,bar", "foo(bar)", "foo<bar>",
                                "foo-bar", "foo.`bar`", "foo bar"));

class ValidTypeNameTest : public testing::TestWithParam<absl::string_view> {};

// Names whose segments are CEL reserved words are accepted. Such names must be
// escaped with backticks when they are referenced in CEL expressions.
TEST_P(ValidTypeNameTest, AcceptsValidTypeNames) {
  Config config;
  ASSERT_THAT(config.AddTypeConfig(OpaqueTypeConfig(std::string(GetParam()))),
              IsOk());
  ASSERT_THAT(config.GetTypeConfigs(), SizeIs(1));
  EXPECT_EQ(config.GetTypeConfigs()[0].type_info.name, GetParam());
}

INSTANTIATE_TEST_SUITE_P(ValidTypeNameTest, ValidTypeNameTest,
                         Values("Foo", "_foo", "foo.Bar_1",
                                "com.example.package.Foo", "a.namespace.B",
                                "foo.in", "foo.true", "in.Foo"));

struct ValidTypeParamTestCase {
  std::string test_name;
  Config::TypeInfo param;
};

class ValidTypeParamTest
    : public testing::TestWithParam<ValidTypeParamTestCase> {};

TEST_P(ValidTypeParamTest, AcceptsValidTypeParams) {
  Config config;
  EXPECT_THAT(
      config.AddTypeConfig(AbstractTypeConfig("foo.Baz", {GetParam().param})),
      IsOk());
}

INSTANTIATE_TEST_SUITE_P(
    ValidTypeParamTest, ValidTypeParamTest,
    Values(
        ValidTypeParamTestCase{"TypeParam", TypeParam("_T1")},
        ValidTypeParamTestCase{"Primitive", {.name = "int"}},
        ValidTypeParamTestCase{"ListWithoutParams", {.name = "list"}},
        ValidTypeParamTestCase{"List",
                               {.name = "list", .params = {{.name = "int"}}}},
        ValidTypeParamTestCase{"MapWithoutParams", {.name = "map"}},
        ValidTypeParamTestCase{
            "Map",
            {.name = "map", .params = {{.name = "string"}, TypeParam("V")}}},
        ValidTypeParamTestCase{"TypeWithoutParams", {.name = "type"}},
        ValidTypeParamTestCase{"Type",
                               {.name = "type", .params = {{.name = "int"}}}},
        ValidTypeParamTestCase{
            "Optional", {.name = "optional_type", .params = {{.name = "int"}}}},
        ValidTypeParamTestCase{"WellKnownType",
                               {.name = "google.protobuf.Struct"}},
        ValidTypeParamTestCase{
            "AbstractType", {.name = "foo.Bar", .params = {{.name = "int"}}}},
        ValidTypeParamTestCase{"ReservedWordSegment",
                               {.name = "com.example.package.Foo"}}),
    [](const testing::TestParamInfo<ValidTypeParamTestCase>& info) {
      return info.param.test_name;
    });

TEST(TypeConfigTest, DuplicateTypeConfigReturnsAlreadyExists) {
  Config config;
  ASSERT_THAT(config.AddTypeConfig({.kind = Config::TypeConfig::Kind::kOpaque,
                                    .type_info = {.name = "foo.Bar"}}),
              IsOk());
  EXPECT_THAT(
      config.AddTypeConfig(
          {.kind = Config::TypeConfig::Kind::kAbstract,
           .type_info = {.name = "foo.Bar", .params = {{.name = "int"}}}}),
      StatusIs(absl::StatusCode::kAlreadyExists,
               HasSubstr("Type 'foo.Bar' is already declared")));
}

TEST(TypeConfigTest, DeeplyNestedTypeParamReturnsInvalidArgument) {
  Config::TypeInfo nested = {.name = "int"};
  for (int i = 0; i < 150; ++i) {
    nested = {.name = "list", .params = {std::move(nested)}};
  }
  Config config;
  EXPECT_THAT(
      config.AddTypeConfig(AbstractTypeConfig("foo.Deep", {std::move(nested)})),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Type nesting depth exceeds maximum")));
}

TEST(VariableConfigTest, VariableConfig) {
  Config config;
  Config::VariableConfig variable_config{
      .name = "test",
      .type_info =
          {
              .name = "mytype",
              .params = {{.name = "int"}, {.name = "A", .is_type_param = true}},
          },
  };
  ASSERT_THAT(config.AddVariableConfig(variable_config), IsOk());

  ASSERT_EQ(config.GetVariableConfigs().size(), 1);
  const auto& added_config = config.GetVariableConfigs()[0];
  EXPECT_EQ(added_config.type_info.name, "mytype");
  ASSERT_THAT(added_config.type_info.params.size(), 2);
  EXPECT_EQ(added_config.type_info.params[0].name, "int");
  EXPECT_FALSE(added_config.type_info.params[0].is_type_param);
  EXPECT_EQ(added_config.type_info.params[1].name, "A");
  EXPECT_TRUE(added_config.type_info.params[1].is_type_param);
}

TEST(VariableConfigTest, VariableConfigConflict) {
  Config config;
  Config::VariableConfig variable_config{
      .name = "test",
      .type_info = {.name = "int"},
  };
  EXPECT_THAT(config.AddVariableConfig(variable_config), IsOk());
  EXPECT_THAT(config.AddVariableConfig(variable_config),
              StatusIs(absl::StatusCode::kAlreadyExists));
}

TEST(VariableConfigTest, VariableConfigValueTypeMismatch) {
  Config config;
  Config::VariableConfig variable_config{
      .name = "test",
      .type_info = {.name = "int"},
      .value = Constant(StringConstant("hello")),
  };
  EXPECT_THAT(config.AddVariableConfig(variable_config),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("Variable 'test' has type int but is assigned "
                                 "a constant value of type string.")));
}

TEST(FunctionConfigTest, FunctionConfig) {
  Config config;
  Config::FunctionConfig function_config;
  function_config.name = "test";
  function_config.description = "Ultimate test";
  function_config.overload_configs.push_back(Config::FunctionOverloadConfig{
      .overload_id = "test_with_pill",
      .examples = {"oracle.isTheOne('Neo', RED)"},
      .is_member_function = true,
      .parameters = {{.name = "string"}, {.name = "Choice"}},
      .return_type = {.name = "bool"},
  });
  ASSERT_THAT(config.AddFunctionConfig(function_config), IsOk());
  ASSERT_EQ(config.GetFunctionConfigs().size(), 1);
  const auto& added_config = config.GetFunctionConfigs()[0];
  EXPECT_EQ(added_config.name, "test");
  EXPECT_EQ(added_config.description, "Ultimate test");
  EXPECT_EQ(added_config.overload_configs.size(), 1);

  const auto& overload_config = added_config.overload_configs[0];
  EXPECT_EQ(overload_config.overload_id, "test_with_pill");
  EXPECT_THAT(overload_config.examples,
              ElementsAre("oracle.isTheOne('Neo', RED)"));
  EXPECT_TRUE(overload_config.is_member_function);
  EXPECT_THAT(
      overload_config.parameters,
      ElementsAre(AllOf(Field(&Config::TypeInfo::name, "string"),
                        Field(&Config::TypeInfo::is_type_param, false)),
                  AllOf(Field(&Config::TypeInfo::name, "Choice"),
                        Field(&Config::TypeInfo::is_type_param, false))));
  EXPECT_THAT(overload_config.return_type,
              Field(&Config::TypeInfo::name, "bool"));
}

TEST(FunctionConfigTest, FunctionConfigInvalidMember) {
  Config config;
  Config::FunctionConfig function_config;
  function_config.name = "test";
  function_config.overload_configs.push_back(Config::FunctionOverloadConfig{
      .overload_id = "test_member_no_params",
      .is_member_function = true,
      .parameters = {},
  });
  EXPECT_THAT(config.AddFunctionConfig(function_config),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("is marked as a member function but has no "
                                 "parameters")));
}

}  // namespace
}  // namespace cel
