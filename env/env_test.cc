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

#include "env/env.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/functional/any_invocable.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/time/time.h"
#include "absl/types/span.h"
#include "checker/type_check_issue.h"
#include "checker/type_checker_builder.h"
#include "checker/validation_result.h"
#include "common/ast.h"
#include "common/constant.h"
#include "common/decl.h"
#include "common/expr.h"
#include "common/type.h"
#include "common/type_introspector.h"
#include "common/value.h"
#include "compiler/compiler.h"
#include "env/config.h"
#include "internal/status_macros.h"
#include "internal/testing.h"
#include "internal/testing_descriptor_pool.h"
#include "parser/macro.h"
#include "parser/macro_expr_factory.h"
#include "parser/parser_interface.h"
#include "runtime/activation.h"
#include "runtime/reference_resolver.h"
#include "runtime/runtime.h"
#include "runtime/runtime_builder.h"
#include "runtime/runtime_options.h"
#include "runtime/standard_runtime_builder_factory.h"
#include "google/protobuf/arena.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::testing::ElementsAre;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Property;
using ::testing::UnorderedElementsAre;
using ::testing::Values;
using ::testing::ValuesIn;

Expr TestMacroExpander(MacroExprFactory& factory, absl::Span<Expr> args) {
  return factory.NewStringConst("Hello");
}

class TestLibrary : public CompilerLibrary {
 public:
  explicit TestLibrary(int version)
      : CompilerLibrary(
            "testlib",
            [version](ParserBuilder& builder) {
              absl::Status status;
              CEL_ASSIGN_OR_RETURN(
                  auto macro1,
                  cel::Macro::Global("testMacro1", 0, TestMacroExpander));
              status.Update(builder.AddMacro(macro1));
              if (version == 2) {
                CEL_ASSIGN_OR_RETURN(
                    auto macro2,
                    cel::Macro::Global("testMacro2", 0, TestMacroExpander));
                status.Update(builder.AddMacro(macro2));
              }
              return status;
            },
            [version](TypeCheckerBuilder& builder) {
              absl::Status status;
              CEL_ASSIGN_OR_RETURN(
                  auto func1, cel::MakeFunctionDecl(
                                  "testFunc1", MakeOverloadDecl(StringType())));
              status.Update(builder.AddFunction(func1));
              if (version == 2) {
                CEL_ASSIGN_OR_RETURN(
                    auto func2,
                    cel::MakeFunctionDecl("testFunc2",
                                          MakeOverloadDecl(StringType())));
                status.Update(builder.AddFunction(func2));
              }
              return status;
            }) {};
};

absl::StatusOr<cel::Value> CompileAndEvalExpr(
    Env& env, absl::string_view expr,
    const Activation& activation = Activation()) {
  CEL_ASSIGN_OR_RETURN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  if (compiler == nullptr) {
    return absl::InternalError("Failed to create compiler");
  }
  CEL_ASSIGN_OR_RETURN(ValidationResult result, compiler->Compile(expr));
  if (!result.GetIssues().empty()) {
    return absl::InvalidArgumentError(result.FormatError());
  }

  cel::RuntimeOptions opts;
  CEL_ASSIGN_OR_RETURN(
      cel::RuntimeBuilder rt_builder,
      cel::CreateStandardRuntimeBuilder(env.GetDescriptorPool(), opts));
  CEL_RETURN_IF_ERROR(cel::EnableReferenceResolver(
      rt_builder, cel::ReferenceResolverEnabled::kAlways));
  CEL_ASSIGN_OR_RETURN(std::unique_ptr<cel::Runtime> runtime,
                       std::move(rt_builder).Build());
  if (runtime == nullptr) {
    return absl::InternalError("Failed to create runtime");
  }

  CEL_ASSIGN_OR_RETURN(std::unique_ptr<Ast> ast, result.ReleaseAst());
  if (ast == nullptr) {
    return absl::InternalError("Failed to create AST");
  }
  google::protobuf::Arena arena;
  CEL_ASSIGN_OR_RETURN(std::unique_ptr<Program> program,
                       runtime->CreateProgram(std::move(ast)));
  if (program == nullptr) {
    return absl::InternalError("Failed to create program");
  }
  CEL_ASSIGN_OR_RETURN(Value value, program->Evaluate(&arena, activation));
  return value;
}

absl::StatusOr<bool> CompileAndEvalBooleanExpr(
    Env& env, absl::string_view expr,
    const Activation& activation = Activation()) {
  CEL_ASSIGN_OR_RETURN(auto value, CompileAndEvalExpr(env, expr, activation));
  return value.GetBool();
}

class LibraryConfigTest : public testing::Test {
 protected:
  void SetUp() override {
    env_.RegisterCompilerLibrary("testlib", "ml", 0,
                                 []() { return TestLibrary(0); });
    env_.RegisterCompilerLibrary("testlib", "ml", 1,
                                 []() { return TestLibrary(1); });
    env_.RegisterCompilerLibrary("testlib", "ml", 2,
                                 []() { return TestLibrary(2); });
    env_.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  }

  Env env_;
};

TEST_F(LibraryConfigTest, LatestVersion) {
  Config config;
  ASSERT_THAT(
      config.AddExtensionConfig("testlib", Config::ExtensionConfig::kLatest),
      IsOk());

  env_.SetConfig(config);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env_.NewCompiler());
  ASSERT_OK_AND_ASSIGN(ValidationResult result1,
                       compiler->Compile("testMacro1()"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result2,
                       compiler->Compile("testFunc1()"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result3,
                       compiler->Compile("testMacro2()"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result4,
                       compiler->Compile("testFunc2()"));

  EXPECT_THAT(result1.GetIssues(), IsEmpty());
  EXPECT_THAT(result2.GetIssues(), IsEmpty());
  EXPECT_THAT(result3.GetIssues(), IsEmpty());
  EXPECT_THAT(result4.GetIssues(), IsEmpty());
}

TEST_F(LibraryConfigTest, DefaultVersionIsZero) {
  Config config;
  ASSERT_THAT(config.AddExtensionConfig("testlib"), IsOk());

  env_.SetConfig(config);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env_.NewCompiler());
  ASSERT_OK_AND_ASSIGN(ValidationResult result1,
                       compiler->Compile("testMacro1()"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result2,
                       compiler->Compile("testFunc1()"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result3,
                       compiler->Compile("testMacro2()"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result4,
                       compiler->Compile("testFunc2()"));

  EXPECT_THAT(result1.GetIssues(), IsEmpty());
  EXPECT_THAT(result2.GetIssues(), IsEmpty());
  EXPECT_THAT(result3.GetIssues(),
              UnorderedElementsAre(
                  Property(&TypeCheckIssue::message,
                           HasSubstr("undeclared reference to 'testMacro2'"))));
  EXPECT_THAT(result4.GetIssues(),
              UnorderedElementsAre(
                  Property(&TypeCheckIssue::message,
                           HasSubstr("undeclared reference to 'testFunc2'"))));
}

TEST_F(LibraryConfigTest, SpecificVersion) {
  Config config;
  ASSERT_THAT(config.AddExtensionConfig("testlib", 1), IsOk());

  env_.SetConfig(config);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env_.NewCompiler());
  ASSERT_OK_AND_ASSIGN(auto result1, compiler->Compile("testMacro1()"));
  ASSERT_OK_AND_ASSIGN(auto result2, compiler->Compile("testFunc1()"));
  ASSERT_OK_AND_ASSIGN(auto result3, compiler->Compile("testMacro2()"));
  ASSERT_OK_AND_ASSIGN(auto result4, compiler->Compile("testFunc2()"));

  EXPECT_THAT(result1.GetIssues(), IsEmpty());
  EXPECT_THAT(result2.GetIssues(), IsEmpty());
  EXPECT_THAT(result3.GetIssues(),
              UnorderedElementsAre(
                  Property(&TypeCheckIssue::message,
                           HasSubstr("undeclared reference to 'testMacro2'"))));
  EXPECT_THAT(result4.GetIssues(),
              UnorderedElementsAre(
                  Property(&TypeCheckIssue::message,
                           HasSubstr("undeclared reference to 'testFunc2'"))));
}

struct StandardLibraryConfigTestCase {
  Config::StandardLibraryConfig standard_library_config;
  std::vector<std::string> expected_valid_expressions;
  std::vector<std::string> expected_invalid_expressions;
};

class StandardLibraryConfigTest
    : public testing::TestWithParam<StandardLibraryConfigTestCase> {};

TEST_P(StandardLibraryConfigTest, StandardLibraryConfig) {
  const StandardLibraryConfigTestCase& param = GetParam();
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());

  Config config;
  ASSERT_THAT(config.SetStandardLibraryConfig(param.standard_library_config),
              IsOk());
  env.SetConfig(config);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());

  for (const std::string& expr : param.expected_valid_expressions) {
    ASSERT_OK_AND_ASSIGN(auto result1, compiler->Compile(expr));
    EXPECT_THAT(result1.GetIssues(), IsEmpty())
        << "With config: " << param.standard_library_config
        << ", expected no issues for expr: " << expr
        << " but got: " << result1.FormatError();
  }
  for (const std::string& expr : param.expected_invalid_expressions) {
    ASSERT_OK_AND_ASSIGN(auto result1, compiler->Compile(expr));
    EXPECT_THAT(result1.GetIssues(), Not(IsEmpty()))
        << "With config: " << param.standard_library_config
        << ", expected compilation error for expr: " << expr << " but got: \'"
        << result1.FormatError() << "\'";
  }
}

INSTANTIATE_TEST_SUITE_P(
    StandardLibraryConfigTest, StandardLibraryConfigTest,
    Values(
        StandardLibraryConfigTestCase{
            .standard_library_config = {},
            .expected_valid_expressions = {"1 + 2",
                                           "[1, 2, 3].exists(x, x == 1)",
                                           "[1, 2, 3].all(x, x == 1)",
                                           "[1, 2, 3].map(x, x)"},
        },
        StandardLibraryConfigTestCase{
            .standard_library_config = {.disable = true},
            .expected_invalid_expressions = {"1 + 2",
                                             "[1, 2, 3].exists(x, x == 1)",
                                             "[1, 2, 3].all(x, x == 1)",
                                             "[1, 2, 3].map(x, x)"},
        },
        StandardLibraryConfigTestCase{
            .standard_library_config = {.disable_macros = true},
            .expected_valid_expressions = {"1 + 2"},
            .expected_invalid_expressions = {"[1, 2, 3].exists(x, x == 1)",
                                             "[1, 2, 3].all(x, x == 1)",
                                             "[1, 2, 3].map(x, x)"},
        },
        StandardLibraryConfigTestCase{
            .standard_library_config = {.excluded_macros = {"map", "all"}},
            .expected_valid_expressions = {"[1, 2, 3].exists(x, x == 1)"},
            .expected_invalid_expressions = {"[1, 2, 3].all(x, x == 1)",
                                             "[1, 2, 3].map(x, x)"},
        },
        StandardLibraryConfigTestCase{
            .standard_library_config = {.included_macros = {"map", "all"}},
            .expected_valid_expressions = {"[1, 2, 3].all(x, x == 1)",
                                           "[1, 2, 3].map(x, x)"},
            .expected_invalid_expressions = {"[1, 2, 3].exists(x, x == 1)"},
        },
        StandardLibraryConfigTestCase{
            .standard_library_config = {.excluded_functions = {{"_+_", ""}}},
            .expected_invalid_expressions = {"1 + 2", "[1, 2, 3] + [4, 5, 6]",
                                             "'hello' + 'world'"},
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {.excluded_functions = {{"_+_", "_+_(bytes,bytes)"},
                                        {"_+_", "_+_(list<~A>,list<~A>)"},
                                        {"_+_", "_+_(string,string)"}}},
            .expected_valid_expressions = {"1 + 2"},
            .expected_invalid_expressions = {"[1, 2, 3] + [4, 5, 6]",
                                             "'hello' + 'world'"},
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {.excluded_functions = {{"_+_", "add_bytes"},
                                        {"_+_", "add_list"},
                                        {"_+_", "add_string"}}},
            .expected_valid_expressions = {"1 + 2"},
            .expected_invalid_expressions = {"[1, 2, 3] + [4, 5, 6]",
                                             "'hello' + 'world'"},
        },
        StandardLibraryConfigTestCase{
            .standard_library_config = {.included_functions = {{"_+_", ""}}},
            .expected_valid_expressions = {"1 + 2", "[1, 2, 3] + [4, 5, 6]",
                                           "'hello' + 'world'"},
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {.included_functions = {{"_+_", "_+_(int,int)"},
                                        {"_+_", "_+_(list<~A>,list<~A>)"}}},
            .expected_valid_expressions = {"1 + 2", "[1, 2, 3] + [4, 5, 6]"},
            .expected_invalid_expressions = {"'hello' + 'world'"},
        },
        StandardLibraryConfigTestCase{
            .standard_library_config =
                {.included_functions = {{"_+_", "add_int64"},
                                        {"_+_", "add_list"}}},
            .expected_valid_expressions = {"1 + 2", "[1, 2, 3] + [4, 5, 6]"},
            .expected_invalid_expressions = {"'hello' + 'world'"},
        }));

TEST(ContainerConfigTest, ContainerConfig) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  config.SetContainerConfig({.name = "cel.expr.conformance.proto2"});
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  ASSERT_OK_AND_ASSIGN(auto result, compiler->Compile("TestAllTypes{}"));

  EXPECT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
}

TEST(ContainerConfigTest, ContainerConfigWithAbbreviations) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  config.SetContainerConfig(
      {.name = "cel.expr.conformance",
       .abbreviations = {"cel.expr.conformance.proto2.TestAllTypes"}});
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  ASSERT_OK_AND_ASSIGN(auto result, compiler->Compile("TestAllTypes{}"));

  EXPECT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
}

TEST(ContainerConfigTest, ContainerConfigWithAliases) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  config.SetContainerConfig(
      {.name = "cel.expr.conformance",
       .aliases = {
           {.alias = "MyTestType",
            .qualified_name = "cel.expr.conformance.proto2.TestAllTypes"}}});
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  ASSERT_OK_AND_ASSIGN(auto result, compiler->Compile("MyTestType{}"));

  EXPECT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
}

TEST(ContextVariableConfigTest, Basic) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  config.SetContextType("cel.expr.conformance.proto3.TestAllTypes");
  env.SetConfig(config);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());

  // Top-level fields of TestAllTypes like "single_int32" should resolve
  // successfully.
  ASSERT_OK_AND_ASSIGN(auto result, compiler->Compile("single_int32 > 10"));
  EXPECT_THAT(result.GetIssues(), IsEmpty());

  ASSERT_OK_AND_ASSIGN(auto result_invalid,
                       compiler->Compile("non_existent_field > 10"));
  EXPECT_THAT(result_invalid.GetIssues(), Not(IsEmpty()));
}

struct VariableConfigWithValueTestCase {
  Config::VariableConfig variable_config;
  std::string validate_type_expr;
  std::string validate_value_expr;
};

class VariableConfigWithValueTest
    : public testing::TestWithParam<VariableConfigWithValueTestCase> {};

TEST_P(VariableConfigWithValueTest, VariableConfigWithValue) {
  const VariableConfigWithValueTestCase& param = GetParam();

  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  ASSERT_THAT(config.AddVariableConfig(param.variable_config), IsOk());
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(
      bool type_as_expected,
      CompileAndEvalBooleanExpr(env, param.validate_type_expr));
  ASSERT_TRUE(type_as_expected) << " expr: " << param.validate_type_expr;
  if (!param.validate_value_expr.empty()) {
    ASSERT_OK_AND_ASSIGN(
        bool value_as_expected,
        CompileAndEvalBooleanExpr(env, param.validate_value_expr));
    ASSERT_TRUE(value_as_expected) << " expr: " << param.validate_value_expr;
  }
}

Config::VariableConfig MakeConstant(
    absl::string_view variable_name, absl::string_view type_name,
    absl::AnyInvocable<void(Constant&)> setter) {
  Config::VariableConfig variable_config;
  variable_config.name = variable_name;
  Constant c;
  setter(c);
  variable_config.type_info.name = type_name;
  variable_config.value = c;
  return variable_config;
}

std::vector<VariableConfigWithValueTestCase>
GetVariableConfigWithValueTestCases() {
  return {
      VariableConfigWithValueTestCase{
          .variable_config = MakeConstant(
              "x", "null", [](auto& c) { c.set_null_value(nullptr); }),
          .validate_type_expr = "type(x) == type(null)",
      },
      VariableConfigWithValueTestCase{
          .variable_config = MakeConstant(
              "x", "bool", [](auto& c) { c.set_bool_value(true); }),
          .validate_type_expr = "type(x) == bool",
          .validate_value_expr = "x == true",
      },
      VariableConfigWithValueTestCase{
          .variable_config = MakeConstant(
              "x", "int", [](Constant& c) { c.set_int_value(42); }),
          .validate_type_expr = "type(x) == int",
          .validate_value_expr = "x == 42",
      },
      VariableConfigWithValueTestCase{
          .variable_config = MakeConstant(
              "x", "uint", [](Constant& c) { c.set_uint_value(777); }),
          .validate_type_expr = "type(x) == uint",
          .validate_value_expr = "x == 777u",
      },
      VariableConfigWithValueTestCase{
          .variable_config =
              MakeConstant("x", "double",
                           [](Constant& c) { c.set_double_value(1.0 / 3.0); }),
          .validate_type_expr = "type(x) == double",
          .validate_value_expr = "x > 0.333 && x < 0.334",
      },
      VariableConfigWithValueTestCase{
          .variable_config = MakeConstant("x", "bytes",
                                          [](Constant& c) {
                                            c.set_bytes_value(absl::string_view(
                                                "\xff\x00\x01", 3));
                                          }),
          .validate_type_expr = "type(x) == bytes",
          .validate_value_expr = "x == b'\\xff\\x00\\x01'",
      },
      VariableConfigWithValueTestCase{
          .variable_config = MakeConstant(
              "x", "string", [](Constant& c) { c.set_string_value("hello"); }),
          .validate_type_expr = "type(x) == string",
          .validate_value_expr = "x == 'hello'",
      },
      VariableConfigWithValueTestCase{
          .variable_config = MakeConstant(
              "x", "timestamp",
              [](Constant& c) {
                // NOLINTNEXTLINE(clang-diagnostic-deprecated-declarations)
                c.set_timestamp_value(absl::FromUnixSeconds(1767323045));
              }),
          .validate_type_expr =
              "type(x) == type(timestamp('2026-01-02T03:04:05Z'))",
          .validate_value_expr = "x == timestamp('2026-01-02T03:04:05Z')",
      },
      VariableConfigWithValueTestCase{
          .variable_config = MakeConstant(
              "x", "duration",
              [](Constant& c) {
                // NOLINTNEXTLINE(clang-diagnostic-deprecated-declarations)
                c.set_duration_value(absl::Hours(1) + absl::Minutes(2) +
                                     absl::Seconds(3));
              }),
          .validate_type_expr = "type(x) == type(duration('1h2m3s'))",
          .validate_value_expr = "x == duration('1h2m3s')",
      },
  };
}

INSTANTIATE_TEST_SUITE_P(VariableConfigTest, VariableConfigWithValueTest,
                         ValuesIn(GetVariableConfigWithValueTestCases()));

struct FunctionConfigTestCase {
  Config::FunctionConfig function_config;
  std::vector<Config::VariableConfig> variable_configs;
  std::string expr;
  std::string expected_error;
};

class FunctionConfigTest
    : public testing::TestWithParam<FunctionConfigTestCase> {};

TEST_P(FunctionConfigTest, FunctionConfig) {
  const FunctionConfigTestCase& param = GetParam();

  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  for (const Config::VariableConfig& variable_config : param.variable_configs) {
    ASSERT_THAT(config.AddVariableConfig(variable_config), IsOk());
  }
  ASSERT_THAT(config.AddFunctionConfig(param.function_config), IsOk());
  env.SetConfig(config);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  ASSERT_OK_AND_ASSIGN(ValidationResult result, compiler->Compile(param.expr));
  if (param.expected_error.empty()) {
    EXPECT_TRUE(result.GetIssues().empty())
        << " expr: " << param.expr << " error: " << result.FormatError();
  } else {
    EXPECT_THAT(result.GetIssues(),
                UnorderedElementsAre(Property(&TypeCheckIssue::message,
                                              HasSubstr(param.expected_error))))
        << " expr: " << param.expr << " error: " << result.FormatError();
  }
}

std::vector<FunctionConfigTestCase> GetFunctionConfigTestCases() {
  return {{
      FunctionConfigTestCase{
          .function_config =
              {
                  .name = "add",
                  .overload_configs =
                      {
                          {
                              .overload_id = "plus(int,int)",
                              .examples = {"add(1, 2) -> 3"},
                              .parameters = {{.name = "int"}, {.name = "int"}},
                              .return_type = {.name = "int"},
                          },
                      },
              },
          .expr = "add(1, 2)",
      },
      FunctionConfigTestCase{
          .function_config =
              {
                  .name = "add",
                  .overload_configs =
                      {
                          {
                              .overload_id = "int.plus(int)",
                              .examples = {"1.add(2) -> 3"},
                              .is_member_function = true,
                              .parameters = {{.name = "int"}, {.name = "int"}},
                              .return_type = {.name = "int"},
                          },
                      },
              },
          .expr = "1.add(2) == 3",
      },
      FunctionConfigTestCase{
          .function_config =
              {
                  .name = "add",
                  .overload_configs =
                      {
                          {
                              .overload_id = "plus(string,string)",
                              .examples =
                                  {"add('hello', 'world') -> 'hello world'"},
                              .parameters = {{.name = "int"}, {.name = "int"}},
                              .return_type = {.name = "string"},
                          },
                      },
              },
          .expr = "add('hello', 'world')",
          .expected_error = "found no matching overload for 'add' applied to "
                            "'(string, string)'",
      },
      FunctionConfigTestCase{
          .function_config =
              {
                  .name = "add",
                  .overload_configs =
                      {
                          {
                              .overload_id = "int.plus(int)",
                              .examples = {"1.add(2) -> 'three'"},
                              .is_member_function = true,
                              .parameters = {{.name = "int"}, {.name = "int"}},
                              .return_type = {.name = "string"},
                          },
                      },
              },
          .expr = "1.add(2) == 3",
          .expected_error = "found no matching overload for '_==_' applied to "
                            "'(string, int)'",
      },
      FunctionConfigTestCase{
          .function_config =
              {
                  .name = "sum",
                  .description = "Sum a collection, which is an opaque type.",
                  .overload_configs =
                      {
                          {
                              .overload_id = "sum(collection<double>)",
                              .examples = {"sum(my_collection) -> 100"},
                              .parameters = {{.name = "collection",
                                              .params = {{.name = "double"}}}},
                              .return_type = {.name = "double"},
                          },
                      },
              },
          .variable_configs =
              {
                  {.name = "my_collection",
                   .description = "Matching opaque type.",
                   .type_info = {.name = "collection",
                                 .params = {{.name = "double"}}}},
              },
          .expr = "sum(my_collection) / 3.0",
      },
      FunctionConfigTestCase{
          .function_config =
              {
                  .name = "sum",
                  .description = "Sum a collection, which is an opaque type.",
                  .overload_configs =
                      {
                          {
                              .overload_id = "sum(collection<int>)",
                              .examples = {"sum(my_collection) -> 100"},
                              .parameters = {{.name = "collection",
                                              .params = {{.name = "int"}}}},
                              .return_type = {.name = "double"},
                          },
                      },
              },
          .variable_configs =
              {
                  {.name = "my_collection",
                   .description = "Mismatched opaque type.",
                   .type_info = {.name = "collection",
                                 .params = {{.name = "double"}}}},
              },
          .expr = "sum(my_collection) / 3.0",
          .expected_error = "found no matching overload for 'sum' applied to "
                            "'(collection(double))'",
      },
  }};
}

INSTANTIATE_TEST_SUITE_P(FunctionConfigTest, FunctionConfigTest,
                         ::testing::ValuesIn(GetFunctionConfigTestCases()));

constexpr absl::string_view kTestAllTypes =
    "cel.expr.conformance.proto3.TestAllTypes";

// Resolves:
// - `custom.Int` to `int`;
// - `custom.Opaque` to an opaque type without type parameters;
// - `custom.Single` to `custom.Single<~T>`;
// - `custom.Parameterized` to `custom.Parameterized<~K, ~V>`;
// - `custom.Pair` to `custom.Pair<~T, ~T>`;
// - `custom.Mixed` to `custom.Mixed<~T, ~U, ~T>`;
// - `custom.Triple` to `custom.Triple<~T, ~T, ~T>`;
// - `custom.Distinct3` to `custom.Distinct3<~A, ~B, ~C>`;
// - `custom.ConcreteParam` to `custom.ConcreteParam<~K, string>`;
// - `custom.CompositeParam` to `custom.CompositeParam<map<~K, ~K>>`;
// - `cel.expr.conformance.proto3.TestAllTypes` to `int`, which must be shadowed
//   by the protobuf message type of the same name;
// - `custom.Error` to an internal error.
//
// The opaque types are allocated on an arena owned by
// the introspector, so its types are only valid while it is alive.
class CustomTypeIntrospector : public TypeIntrospector {
 public:
  CustomTypeIntrospector()
      : custom_opaque_(OpaqueType(&arena_, "custom.Opaque", {})),
        custom_single_(
            OpaqueType(&arena_, "custom.Single", {TypeParamType("T")})),
        custom_param_(OpaqueType(&arena_, "custom.Parameterized",
                                 {TypeParamType("K"), TypeParamType("V")})),
        custom_pair_(OpaqueType(&arena_, "custom.Pair",
                                {TypeParamType("T"), TypeParamType("T")})),
        custom_mixed_(OpaqueType(
            &arena_, "custom.Mixed",
            {TypeParamType("T"), TypeParamType("U"), TypeParamType("T")})),
        custom_triple_(OpaqueType(
            &arena_, "custom.Triple",
            {TypeParamType("T"), TypeParamType("T"), TypeParamType("T")})),
        custom_distinct3_(OpaqueType(
            &arena_, "custom.Distinct3",
            {TypeParamType("A"), TypeParamType("B"), TypeParamType("C")})),
        custom_concrete_param_(OpaqueType(&arena_, "custom.ConcreteParam",
                                          {TypeParamType("K"), StringType()})),
        custom_composite_param_(OpaqueType(
            &arena_, "custom.CompositeParam",
            {MapType(&arena_, TypeParamType("K"), TypeParamType("K"))})) {}

 private:
  absl::StatusOr<std::optional<Type>> FindTypeImpl(
      absl::string_view name) const override {
    if (name == "custom.Int" || name == kTestAllTypes) {
      return IntType();
    }
    if (name == "custom.Opaque") {
      return custom_opaque_;
    }
    if (name == "custom.Single") {
      return custom_single_;
    }
    if (name == "custom.Parameterized") {
      return custom_param_;
    }
    if (name == "custom.Pair") {
      return custom_pair_;
    }
    if (name == "custom.Mixed") {
      return custom_mixed_;
    }
    if (name == "custom.Triple") {
      return custom_triple_;
    }
    if (name == "custom.Distinct3") {
      return custom_distinct3_;
    }
    if (name == "custom.ConcreteParam") {
      return custom_concrete_param_;
    }
    if (name == "custom.CompositeParam") {
      return custom_composite_param_;
    }
    if (name == "custom.Error") {
      return absl::InternalError("custom type lookup failed");
    }
    return std::nullopt;
  }

  google::protobuf::Arena arena_;
  Type custom_opaque_;
  Type custom_single_;
  Type custom_param_;
  Type custom_pair_;
  Type custom_mixed_;
  Type custom_triple_;
  Type custom_distinct3_;
  Type custom_concrete_param_;
  Type custom_composite_param_;
};

// Resolves:
// - `custom.Int` to `string` (must be shadowed by `CustomTypeIntrospector`);
// - `custom.Opaque` to `int` (must be shadowed by `CustomTypeIntrospector`);
// - `secondary.String` to `string`;
// - `secondary.Opaque` to an opaque type without type parameters;
// - `secondary.Error` to an internal error.
class SecondaryTypeIntrospector : public TypeIntrospector {
 public:
  SecondaryTypeIntrospector()
      : secondary_opaque_(OpaqueType(&arena_, "secondary.Opaque", {})) {}

 private:
  absl::StatusOr<std::optional<Type>> FindTypeImpl(
      absl::string_view name) const override {
    if (name == "custom.Int") {
      return StringType();
    }
    if (name == "custom.Opaque") {
      return IntType();
    }
    if (name == "secondary.String") {
      return StringType();
    }
    if (name == "secondary.Opaque") {
      return secondary_opaque_;
    }
    if (name == "secondary.Error") {
      return absl::InternalError("secondary type lookup failed");
    }
    return std::nullopt;
  }

  google::protobuf::Arena arena_;
  Type secondary_opaque_;
};

Config::TypeInfo MakeTypeInfo(std::string name,
                              std::vector<Config::TypeInfo> params = {}) {
  return {.name = std::move(name), .params = std::move(params)};
}

Config::TypeInfo MakeTypeParam(std::string name) {
  return {.name = std::move(name), .is_type_param = true};
}

TEST(TypeIntrospectorTest, CustomTypeIntrospectorChainedWithProtoTypes) {
  auto custom_introspector = std::make_shared<CustomTypeIntrospector>();
  std::unique_ptr<Compiler> compiler;
  {
    Env env;
    env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
    Config config;
    ASSERT_THAT(config.AddVariableConfig(
                    {.name = "x", .type_info = MakeTypeInfo("custom.Int")}),
                IsOk());
    ASSERT_THAT(config.AddVariableConfig(
                    {.name = "c", .type_info = MakeTypeInfo("custom.Opaque")}),
                IsOk());
    ASSERT_THAT(config.AddVariableConfig(
                    {.name = "msg",
                     .type_info = MakeTypeInfo(std::string(kTestAllTypes))}),
                IsOk());
    env.SetConfig(config);

    EXPECT_THAT(env.GetTypeIntrospectors(), IsEmpty());
    env.AddTypeIntrospector(custom_introspector);
    EXPECT_THAT(env.GetTypeIntrospectors(), ElementsAre(custom_introspector));
    ASSERT_OK_AND_ASSIGN(compiler, env.NewCompiler());
  }
  // Drop our reference so the compiler must keep `custom_introspector` alive.
  custom_introspector.reset();

  // `msg.single_int64` only type checks if `msg` resolves to the protobuf
  // message type rather than to the custom `int` type of the same name.
  ASSERT_OK_AND_ASSIGN(
      ValidationResult result,
      compiler->Compile("x + 1 == 2 && type(c) == custom.Opaque && "
                        "msg.single_int64 == x"));
  EXPECT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
}

TEST(TypeIntrospectorTest, ProtoEnumResolvesToEnumType) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "e",
                   .type_info = MakeTypeInfo(
                       "cel.expr.conformance.proto3.TestAllTypes.NestedEnum")}),
              IsOk());
  ASSERT_THAT(config.AddFunctionConfig(
                  {.name = "is_gar",
                   .overload_configs = {{
                       .overload_id = "is_gar_global_enum",
                       .parameters = {MakeTypeInfo(
                           "cel.expr.conformance.proto3.GlobalEnum")},
                       .return_type = MakeTypeInfo("bool"),
                   }}}),
              IsOk());
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());

  // Enum types are assignable to and from `int`, unlike the opaque types that
  // enum names used to resolve to.
  ASSERT_OK_AND_ASSIGN(
      ValidationResult result,
      compiler->Compile(
          "e == cel.expr.conformance.proto3.TestAllTypes.NestedEnum.BAR && "
          "e == 1 && is_gar(cel.expr.conformance.proto3.GlobalEnum.GAR) && "
          "is_gar(1)"));
  EXPECT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
}

TEST(TypeIntrospectorTest, CustomTypesInFunctionDeclarations) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  env.AddTypeIntrospector(std::make_shared<CustomTypeIntrospector>());
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "c", .type_info = MakeTypeInfo("custom.Opaque")}),
              IsOk());
  ASSERT_THAT(config.AddFunctionConfig(
                  {.name = "make_param",
                   .overload_configs = {{
                       .overload_id = "make_param_opaque_int",
                       .parameters = {MakeTypeInfo("custom.Opaque"),
                                      MakeTypeInfo("custom.Int")},
                       .return_type = MakeTypeInfo(
                           "custom.Parameterized",
                           {MakeTypeInfo("int"), MakeTypeInfo("string")}),
                   }}}),
              IsOk());
  // A type parameter at the use site matches a declared type parameter.
  ASSERT_THAT(config.AddFunctionConfig(
                  {.name = "param_key",
                   .overload_configs = {{
                       .overload_id = "param_key_parameterized",
                       .parameters = {MakeTypeInfo(
                           "custom.Parameterized",
                           {MakeTypeParam("T"), MakeTypeInfo("string")})},
                       .return_type = MakeTypeParam("T"),
                   }}}),
              IsOk());
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());

  ASSERT_OK_AND_ASSIGN(
      ValidationResult result,
      compiler->Compile("param_key(make_param(c, 1)) + 1 == 2"));
  EXPECT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
}

struct FunctionTypeErrorTestCase {
  std::string test_name;
  Config::FunctionOverloadConfig overload_config;
  std::string expected_error;
};

using FunctionTypeErrorTest =
    ::testing::TestWithParam<FunctionTypeErrorTestCase>;

TEST_P(FunctionTypeErrorTest, ReportsErrorWithContext) {
  const FunctionTypeErrorTestCase& param = GetParam();
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  env.AddTypeIntrospector(std::make_shared<CustomTypeIntrospector>());
  Config config;
  ASSERT_THAT(config.AddFunctionConfig(
                  {.name = "fn", .overload_configs = {param.overload_config}}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(env.NewCompiler(), StatusIs(absl::StatusCode::kInvalidArgument,
                                          HasSubstr(param.expected_error)));
}

INSTANTIATE_TEST_SUITE_P(
    FunctionTypeErrorTest, FunctionTypeErrorTest,
    ValuesIn(std::vector<FunctionTypeErrorTestCase>{
        {
            .test_name = "MismatchedParameter",
            .overload_config =
                {
                    .overload_id = "fn_bytes",
                    .parameters = {MakeTypeInfo("int"),
                                   MakeTypeInfo("custom.Pair",
                                                {MakeTypeInfo("int"),
                                                 MakeTypeInfo("bytes")})},
                    .return_type = MakeTypeInfo("bool"),
                },
            .expected_error =
                "function 'fn' overload 'fn_bytes' parameter 2: Type "
                "'custom.Pair' expects type parameter 2 to be 'int', got "
                "'bytes'",
        },
        {
            .test_name = "MismatchedResult",
            .overload_config =
                {
                    .overload_id = "fn_result",
                    .return_type = MakeTypeInfo("custom.Parameterized"),
                },
            .expected_error =
                "function 'fn' overload 'fn_result' result: Type "
                "'custom.Parameterized' expects 2 type parameter(s), got 0",
        },
        {
            .test_name = "NonTypeParamDeclaredParameter",
            .overload_config =
                {
                    .overload_id = "fn_concrete_param",
                    .parameters = {MakeTypeInfo("custom.ConcreteParam",
                                                {MakeTypeInfo("int"),
                                                 MakeTypeInfo("string")})},
                    .return_type = MakeTypeInfo("bool"),
                },
            .expected_error =
                "function 'fn' overload 'fn_concrete_param' parameter 1: Type "
                "'custom.ConcreteParam' declared type parameter 2 ('string') "
                "must be a type parameter",
        },
    }),
    [](const ::testing::TestParamInfo<FunctionTypeErrorTestCase>& info) {
      return info.param.test_name;
    });

struct VariableTypeTestCase {
  std::string test_name;
  Config::TypeInfo type_info;
  // Empty if the type is expected to resolve successfully.
  std::string expected_error;
  absl::StatusCode expected_code = absl::StatusCode::kInvalidArgument;
};

using VariableTypeTest = ::testing::TestWithParam<VariableTypeTestCase>;

TEST_P(VariableTypeTest, ResolvesVariableType) {
  const VariableTypeTestCase& param = GetParam();
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  env.AddTypeIntrospector(std::make_shared<CustomTypeIntrospector>());
  Config config;
  ASSERT_THAT(
      config.AddVariableConfig({.name = "v", .type_info = param.type_info}),
      IsOk());
  env.SetConfig(config);

  if (param.expected_error.empty()) {
    EXPECT_THAT(env.NewCompiler(), IsOk());
  } else {
    EXPECT_THAT(env.NewCompiler(),
                StatusIs(param.expected_code, HasSubstr(param.expected_error)));
  }
}

INSTANTIATE_TEST_SUITE_P(
    VariableTypeTest, VariableTypeTest,
    ValuesIn(std::vector<VariableTypeTestCase>{
        {
            .test_name = "ParameterizedMatchingParameters",
            .type_info = MakeTypeInfo("custom.Parameterized",
                                      {MakeTypeInfo("int"),
                                       MakeTypeInfo("string")}),
        },
        {
            .test_name = "ParameterizedMissingParameters",
            .type_info = MakeTypeInfo("custom.Parameterized"),
            .expected_error = "variable 'v': Type 'custom.Parameterized' "
                              "expects 2 type parameter(s), got 0",
        },
        {
            .test_name = "PairMatchingParameters",
            .type_info = MakeTypeInfo("custom.Pair", {MakeTypeInfo("int"),
                                                      MakeTypeInfo("int")}),
        },
        {
            .test_name = "PairMismatchedParameters",
            .type_info = MakeTypeInfo("custom.Pair", {MakeTypeInfo("int"),
                                                      MakeTypeInfo("string")}),
            .expected_error = "variable 'v': Type 'custom.Pair' expects type "
                              "parameter 2 to be 'int', got 'string'",
        },
        {
            .test_name = "NestedPairMismatchedParameters",
            .type_info = MakeTypeInfo(
                "list", {MakeTypeInfo("custom.Pair", {MakeTypeInfo("int"),
                                                      MakeTypeInfo("bytes")})}),
            .expected_error = "variable 'v': Type 'custom.Pair' expects type "
                              "parameter 2 to be 'int', got 'bytes'",
        },
        {
            .test_name = "MixedMatchingParameters",
            .type_info = MakeTypeInfo("custom.Mixed", {MakeTypeInfo("int"),
                                                       MakeTypeInfo("string"),
                                                       MakeTypeInfo("int")}),
        },
        {
            .test_name = "MixedMismatchedParameters",
            .type_info = MakeTypeInfo("custom.Mixed", {MakeTypeInfo("int"),
                                                       MakeTypeInfo("string"),
                                                       MakeTypeInfo("bytes")}),
            .expected_error = "variable 'v': Type 'custom.Mixed' expects type "
                              "parameter 3 to be 'int', got 'bytes'",
        },
        {
            .test_name = "PairMatchingTypeParams",
            .type_info = MakeTypeInfo("custom.Pair",
                                      {MakeTypeParam("A"), MakeTypeParam("A")}),
        },
        {
            .test_name = "PairMismatchedTypeParams",
            .type_info = MakeTypeInfo("custom.Pair",
                                      {MakeTypeParam("A"), MakeTypeParam("B")}),
            .expected_error = "variable 'v': Type 'custom.Pair' expects type "
                              "parameter 2 to be 'A', got 'B'",
        },
        {
            .test_name = "PairAliasedEquivalentTypes",
            .type_info = MakeTypeInfo("custom.Pair",
                                      {MakeTypeInfo("custom.Int"),
                                       MakeTypeInfo("int")}),
        },
        {
            .test_name = "PairMatchingCompositeTypes",
            .type_info = MakeTypeInfo(
                "custom.Pair", {MakeTypeInfo("list", {MakeTypeInfo("int")}),
                                MakeTypeInfo("list", {MakeTypeInfo("int")})}),
        },
        {
            .test_name = "PairMismatchedCompositeTypes",
            .type_info =
                MakeTypeInfo("custom.Pair",
                             {MakeTypeInfo("list", {MakeTypeInfo("int")}),
                              MakeTypeInfo("list", {MakeTypeInfo("string")})}),
            .expected_error = "variable 'v': Type 'custom.Pair' expects type "
                              "parameter 2 to be 'list(int)', got "
                              "'list(string)'",
        },
        {
            .test_name = "PairMatchingNestedOpaqueTypes",
            .type_info = MakeTypeInfo(
                "custom.Pair",
                {MakeTypeInfo("custom.Pair",
                              {MakeTypeInfo("int"), MakeTypeInfo("int")}),
                 MakeTypeInfo("custom.Pair",
                              {MakeTypeInfo("int"), MakeTypeInfo("int")})}),
        },
        {
            .test_name = "SingleParamMatching",
            .type_info = MakeTypeInfo("custom.Single", {MakeTypeInfo("int")}),
        },
        {
            .test_name = "Distinct3Matching",
            .type_info = MakeTypeInfo("custom.Distinct3",
                                      {MakeTypeInfo("int"),
                                       MakeTypeInfo("string"),
                                       MakeTypeInfo("bytes")}),
        },
        {
            .test_name = "TripleMatchingParameters",
            .type_info = MakeTypeInfo("custom.Triple",
                                      {MakeTypeInfo("int"), MakeTypeInfo("int"),
                                       MakeTypeInfo("int")}),
        },
        {
            .test_name = "TripleMismatchedThirdParameter",
            .type_info = MakeTypeInfo("custom.Triple",
                                      {MakeTypeInfo("int"), MakeTypeInfo("int"),
                                       MakeTypeInfo("string")}),
            .expected_error = "variable 'v': Type 'custom.Triple' expects type "
                              "parameter 3 to be 'int', got 'string'",
        },
        {
            .test_name = "PairMismatchedNestedOpaqueTypes",
            .type_info = MakeTypeInfo(
                "custom.Pair",
                {MakeTypeInfo("custom.Pair",
                              {MakeTypeInfo("int"), MakeTypeInfo("int")}),
                 MakeTypeInfo("custom.Pair", {MakeTypeInfo("string"),
                                              MakeTypeInfo("string")})}),
            .expected_error =
                "variable 'v': Type 'custom.Pair' expects type parameter 2 to "
                "be 'custom.Pair(int, int)', got 'custom.Pair(string, string)'",
        },
        {
            .test_name = "ConcreteDeclaredParameterRejected",
            .type_info = MakeTypeInfo("custom.ConcreteParam",
                                      {MakeTypeInfo("int"),
                                       MakeTypeInfo("string")}),
            .expected_error = "variable 'v': Type 'custom.ConcreteParam' "
                              "declared type parameter 2 ('string') must be a "
                              "type parameter",
        },
        {
            .test_name = "CompositeDeclaredParameterRejected",
            .type_info = MakeTypeInfo("custom.CompositeParam",
                                      {MakeTypeInfo("map",
                                                    {MakeTypeInfo("int"),
                                                     MakeTypeInfo("int")})}),
            .expected_error = "variable 'v': Type 'custom.CompositeParam' "
                              "declared type parameter 1 ('map(K, K)') must be "
                              "a type parameter",
        },
        {
            .test_name = "OpaqueWithParameters",
            .type_info = MakeTypeInfo("custom.Opaque", {MakeTypeInfo("int")}),
            .expected_error =
                "variable 'v': Type 'custom.Opaque' cannot have type "
                "parameters",
        },
        {
            .test_name = "MessageWithParameters",
            .type_info = MakeTypeInfo(std::string(kTestAllTypes),
                                      {MakeTypeInfo("int")}),
            .expected_error = "variable 'v': Type "
                              "'cel.expr.conformance.proto3.TestAllTypes' "
                              "cannot have type parameters",
        },
        {
            .test_name = "ListWithTooManyParameters",
            .type_info = MakeTypeInfo("list", {MakeTypeInfo("int"),
                                               MakeTypeInfo("int")}),
            .expected_error = "variable 'v': Type 'list' expects at most 1 "
                              "type parameter(s), got 2",
        },
        {
            .test_name = "MapWithTooManyParameters",
            .type_info = MakeTypeInfo("map",
                                      {MakeTypeInfo("int"), MakeTypeInfo("int"),
                                       MakeTypeInfo("int")}),
            .expected_error = "variable 'v': Type 'map' expects at most 2 "
                              "type parameter(s), got 3",
        },
        {
            .test_name = "IntrospectorError",
            .type_info = MakeTypeInfo("custom.Error"),
            .expected_error = "variable 'v': custom type lookup failed",
            .expected_code = absl::StatusCode::kInternal,
        },
    }),
    [](const ::testing::TestParamInfo<VariableTypeTestCase>& info) {
      return info.param.test_name;
    });

TEST(TypeIntrospectorTest, MultipleTypeIntrospectorsResolvedInOrder) {
  auto first = std::make_shared<CustomTypeIntrospector>();
  auto second = std::make_shared<SecondaryTypeIntrospector>();
  std::unique_ptr<Compiler> compiler;
  {
    Env env;
    env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
    Config config;
    ASSERT_THAT(config.AddVariableConfig(
                    {.name = "x", .type_info = MakeTypeInfo("custom.Int")}),
                IsOk());
    ASSERT_THAT(config.AddVariableConfig(
                    {.name = "c1", .type_info = MakeTypeInfo("custom.Opaque")}),
                IsOk());
    ASSERT_THAT(
        config.AddVariableConfig(
            {.name = "s", .type_info = MakeTypeInfo("secondary.String")}),
        IsOk());
    ASSERT_THAT(
        config.AddVariableConfig(
            {.name = "c2", .type_info = MakeTypeInfo("secondary.Opaque")}),
        IsOk());
    ASSERT_THAT(config.AddVariableConfig({.name = "p",
                                          .type_info = MakeTypeInfo(
                                              "custom.Parameterized",
                                              {MakeTypeInfo("secondary.Opaque"),
                                               MakeTypeInfo("string")})}),
                IsOk());
    ASSERT_THAT(config.AddVariableConfig(
                    {.name = "m",
                     .type_info = MakeTypeInfo(
                         "map", {MakeTypeInfo("custom.Int"),
                                 MakeTypeInfo(std::string(kTestAllTypes))})}),
                IsOk());
    ASSERT_THAT(
        config.AddFunctionConfig(
            {.name = "use_param",
             .overload_configs = {{
                 .overload_id = "use_param_custom",
                 .parameters = {MakeTypeInfo("custom.Parameterized",
                                             {MakeTypeInfo("secondary.Opaque"),
                                              MakeTypeInfo("string")})},
                 .return_type = MakeTypeInfo("secondary.String"),
             }}}),
        IsOk());
    env.SetConfig(config);

    env.AddTypeIntrospector(first);
    env.AddTypeIntrospector(second);
    EXPECT_THAT(env.GetTypeIntrospectors(), ElementsAre(first, second));
    ASSERT_OK_AND_ASSIGN(compiler, env.NewCompiler());
  }
  // Drop our references so the compiler must keep both introspectors alive.
  first.reset();
  second.reset();

  ASSERT_OK_AND_ASSIGN(
      ValidationResult result,
      compiler->Compile("x + 1 == 2 && type(c1) == custom.Opaque && s == 'hi' "
                        "&& type(c2) == secondary.Opaque && "
                        "m[x].single_int64 == 1 && use_param(p) == s"));
  EXPECT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();

  ASSERT_OK_AND_ASSIGN(ValidationResult custom_int_type,
                       compiler->Compile("custom.Int"));
  ASSERT_THAT(custom_int_type.GetIssues(), IsEmpty())
      << custom_int_type.FormatError();
  EXPECT_EQ(custom_int_type.GetAst()->GetReturnType(),
            TypeSpec(std::make_unique<TypeSpec>(PrimitiveType::kInt64)));

  ASSERT_OK_AND_ASSIGN(ValidationResult secondary_opaque_type,
                       compiler->Compile("secondary.Opaque"));
  ASSERT_THAT(secondary_opaque_type.GetIssues(), IsEmpty())
      << secondary_opaque_type.FormatError();
  EXPECT_EQ(secondary_opaque_type.GetAst()->GetReturnType(),
            TypeSpec(std::make_unique<TypeSpec>(
                AbstractType("secondary.Opaque", {}))));
}

TEST(TypeIntrospectorTest, MultipleTypeIntrospectorsPropagatesLaterError) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  env.AddTypeIntrospector(std::make_shared<CustomTypeIntrospector>());
  env.AddTypeIntrospector(std::make_shared<SecondaryTypeIntrospector>());
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "v", .type_info = MakeTypeInfo("secondary.Error")}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(absl::StatusCode::kInternal,
               HasSubstr("variable 'v': secondary type lookup failed")));
}

TEST(TypeIntrospectorTest, AddTypeIntrospectorAcceptsUniquePtr) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  env.AddTypeIntrospector(std::make_unique<CustomTypeIntrospector>());
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "c", .type_info = MakeTypeInfo("custom.Opaque")}),
              IsOk());
  env.SetConfig(config);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       compiler->Compile("type(c) == custom.Opaque"));
  EXPECT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
}

Config::TypeInfo MakeNestedListTypeInfo(int wrappers, Config::TypeInfo leaf = {
                                                          .name = "int"}) {
  Config::TypeInfo nested = std::move(leaf);
  for (int i = 0; i < wrappers; ++i) {
    Config::TypeInfo next = {.name = "list"};
    next.params.push_back(std::move(nested));
    nested = std::move(next);
  }
  return nested;
}

TEST(TypeLimitsTest, VariableTypeAtNodeLimitSucceeds) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config::TypeInfo type_info = {.name = "foo.Wide"};
  type_info.params.resize(999, Config::TypeInfo{.name = "int"});
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "wide", .type_info = std::move(type_info)}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(env.NewCompiler(), IsOk());
}

TEST(TypeLimitsTest, VariableTypeExceedingNodeLimitErrors) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config::TypeInfo type_info = {.name = "foo.Wide"};
  type_info.params.resize(1000, Config::TypeInfo{.name = "int"});
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "wide", .type_info = std::move(type_info)}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("variable 'wide': type exceeds the maximum of 1000 "
                         "nodes")));
}

TEST(TypeLimitsTest, VariableTypeAtNestingLimitSucceeds) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "deep", .type_info = MakeNestedListTypeInfo(12)}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(env.NewCompiler(), IsOk());
}

TEST(TypeLimitsTest, VariableTypeExceedingNestingLimitAtBoundaryErrors) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "deep", .type_info = MakeNestedListTypeInfo(13)}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(
          absl::StatusCode::kInvalidArgument,
          HasSubstr("variable 'deep': type nesting limit of 13 exceeded")));
}

TEST(TypeLimitsTest, VariableTypeExceedingNestingLimitErrors) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "deep", .type_info = MakeNestedListTypeInfo(1500)}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(
          absl::StatusCode::kInvalidArgument,
          HasSubstr("variable 'deep': type nesting limit of 13 exceeded")));
}

TEST(TypeLimitsTest, FunctionParameterTypeExceedingNodeLimitErrors) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config::TypeInfo type_info = {.name = "foo.Wide"};
  type_info.params.resize(1000, Config::TypeInfo{.name = "int"});
  Config::FunctionOverloadConfig overload_config;
  overload_config.overload_id = "f_wide";
  overload_config.parameters.push_back(std::move(type_info));
  overload_config.return_type = {.name = "bool"};
  Config::FunctionConfig function_config;
  function_config.name = "f";
  function_config.overload_configs.push_back(std::move(overload_config));
  Config config;
  ASSERT_THAT(config.AddFunctionConfig(function_config), IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("function 'f' overload 'f_wide' parameter 1: type "
                         "exceeds the maximum of 1000 nodes")));
}

TEST(TypeLimitsTest, FunctionReturnTypeExceedingNodeLimitErrors) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config::TypeInfo type_info = {.name = "foo.Wide"};
  type_info.params.resize(1000, Config::TypeInfo{.name = "int"});
  Config::FunctionOverloadConfig overload_config;
  overload_config.overload_id = "f_wide_ret";
  overload_config.return_type = std::move(type_info);
  Config::FunctionConfig function_config;
  function_config.name = "f";
  function_config.overload_configs.push_back(std::move(overload_config));
  Config config;
  ASSERT_THAT(config.AddFunctionConfig(function_config), IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("function 'f' overload 'f_wide_ret' result: type "
                         "exceeds the maximum of 1000 nodes")));
}

TEST(TypeLimitsTest, FunctionParameterTypeExceedingNestingLimitErrors) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config::FunctionOverloadConfig overload_config;
  overload_config.overload_id = "f_deep_param";
  overload_config.parameters.push_back(MakeNestedListTypeInfo(13));
  overload_config.return_type = {.name = "bool"};
  Config::FunctionConfig function_config;
  function_config.name = "f";
  function_config.overload_configs.push_back(std::move(overload_config));
  Config config;
  ASSERT_THAT(config.AddFunctionConfig(function_config), IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("function 'f' overload 'f_deep_param' parameter 1: "
                         "type nesting limit of 13 exceeded")));
}

TEST(TypeLimitsTest, FunctionTypeExceedingNestingLimitErrors) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config::FunctionOverloadConfig overload_config;
  overload_config.overload_id = "f_deep";
  overload_config.return_type = MakeNestedListTypeInfo(13);
  Config::FunctionConfig function_config;
  function_config.name = "f";
  function_config.overload_configs.push_back(std::move(overload_config));
  Config config;
  ASSERT_THAT(config.AddFunctionConfig(function_config), IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("function 'f' overload 'f_deep' result: type nesting "
                         "limit of 13 exceeded")));
}

TEST(TypeLimitsTest, CustomMaxTypeDeclNestingAcceptsAtLimit) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  env.GetCompilerOptions().checker_options.max_type_decl_nesting = 3;

  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "deep", .type_info = MakeNestedListTypeInfo(2)}),
              IsOk());
  env.SetConfig(config);
  EXPECT_THAT(env.NewCompiler(), IsOk());
}

TEST(TypeLimitsTest, CustomMaxTypeDeclNestingRejectsExceedingLimit) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  env.GetCompilerOptions().checker_options.max_type_decl_nesting = 3;

  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "deep", .type_info = MakeNestedListTypeInfo(3)}),
              IsOk());
  env.SetConfig(config);
  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("variable 'deep': type nesting limit of 3 exceeded")));
}

TEST(TypeLimitsTest, ZeroMaxTypeDeclNestingRejectsScalarType) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  env.GetCompilerOptions().checker_options.max_type_decl_nesting = 0;

  Config config;
  ASSERT_THAT(
      config.AddVariableConfig({.name = "v", .type_info = {.name = "int"}}),
      IsOk());
  env.SetConfig(config);
  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("variable 'v': type nesting limit of 0 exceeded")));
}

using TypeLimitsShorthandTest = ::testing::TestWithParam<std::string>;

TEST_P(TypeLimitsShorthandTest, AcceptsAtNestingLimit) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  ASSERT_THAT(config.AddVariableConfig({.name = "deep",
                                        .type_info = MakeNestedListTypeInfo(
                                            11, {.name = GetParam()})}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(env.NewCompiler(), IsOk());
}

TEST_P(TypeLimitsShorthandTest, RejectsExceedingNestingLimit) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  ASSERT_THAT(config.AddVariableConfig({.name = "deep",
                                        .type_info = MakeNestedListTypeInfo(
                                            12, {.name = GetParam()})}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(
          absl::StatusCode::kInvalidArgument,
          HasSubstr("variable 'deep': type nesting limit of 13 exceeded")));
}

INSTANTIATE_TEST_SUITE_P(TypeLimitsShorthandTest, TypeLimitsShorthandTest,
                         Values("list", "map", "type",
                                "google.protobuf.ListValue",
                                "google.protobuf.Struct"));

TEST(TypeLimitsTest, TypeParamNamedLikeShorthandDoesNotExpand) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  ASSERT_THAT(config.AddVariableConfig({.name = "deep",
                                        .type_info = MakeNestedListTypeInfo(
                                            12, MakeTypeParam("list"))}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(env.NewCompiler(), IsOk());
}

TEST(TypeLimitsTest, BareListShorthandImplicitChildrenAcceptedAtNodeLimit) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  Config::TypeInfo type_info = {.name = "foo.Wide"};
  type_info.params.resize(499, Config::TypeInfo{.name = "list"});
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "wide", .type_info = std::move(type_info)}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(env.NewCompiler(), IsOk());
}

TEST(TypeLimitsTest,
     BareListShorthandImplicitChildrenRejectedExceedingNodeLimit) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  Config::TypeInfo type_info = {.name = "foo.Wide"};
  type_info.params.resize(500, Config::TypeInfo{.name = "list"});
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "wide", .type_info = std::move(type_info)}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("variable 'wide': type exceeds the maximum of 1000 "
                         "nodes")));
}

TEST(TypeLimitsTest, OneArgMapShorthandImplicitChildrenAcceptedAtNodeLimit) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  Config::TypeInfo type_info = {.name = "foo.Wide"};
  type_info.params.resize(333, MakeTypeInfo("map", {MakeTypeInfo("int")}));
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "wide", .type_info = std::move(type_info)}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(env.NewCompiler(), IsOk());
}

TEST(TypeLimitsTest,
     OneArgMapShorthandImplicitChildrenRejectedExceedingNodeLimit) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  Config::TypeInfo type_info = {.name = "foo.Wide"};
  type_info.params.resize(334, MakeTypeInfo("map", {MakeTypeInfo("int")}));
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "wide", .type_info = std::move(type_info)}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("variable 'wide': type exceeds the maximum of 1000 "
                         "nodes")));
}

TEST(TypeLimitsTest, OneArgMapShorthandAcceptsAtNestingLimit) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "deep",
                   .type_info = MakeNestedListTypeInfo(
                       11, MakeTypeInfo("map", {MakeTypeInfo("int")}))}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(env.NewCompiler(), IsOk());
}

TEST(TypeLimitsTest, OneArgMapShorthandRejectsExceedingNestingLimit) {
  Env env;
  env.SetDescriptorPool(internal::GetSharedTestingDescriptorPool());
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "deep",
                   .type_info = MakeNestedListTypeInfo(
                       12, MakeTypeInfo("map", {MakeTypeInfo("int")}))}),
              IsOk());
  env.SetConfig(config);

  EXPECT_THAT(
      env.NewCompiler(),
      StatusIs(
          absl::StatusCode::kInvalidArgument,
          HasSubstr("variable 'deep': type nesting limit of 13 exceeded")));
}
}  // namespace
}  // namespace cel
