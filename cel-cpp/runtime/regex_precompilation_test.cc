// Copyright 2023 Google LLC
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     https://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "cel-cpp/runtime/regex_precompilation.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "cel/expr/checked.pb.h"
#include "cel/expr/syntax.pb.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "cel-cpp/base/function_adapter.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/ast_proto.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/compiler/compiler_factory.h"
#include "cel-cpp/compiler/standard_library.h"
#include "cel-cpp/extensions/protobuf/runtime_adapter.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/internal/testing_descriptor_pool.h"
#include "cel-cpp/parser/parser.h"
#include "cel-cpp/runtime/activation.h"
#include "cel-cpp/runtime/constant_folding.h"
#include "cel-cpp/runtime/function.h"
#include "cel-cpp/runtime/register_function_helper.h"
#include "cel-cpp/runtime/runtime_builder.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "cel-cpp/runtime/standard_runtime_builder_factory.h"
#include "google/protobuf/arena.h"

namespace cel::extensions {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::cel::expr::CheckedExpr;
using ::cel::expr::ParsedExpr;
using ::google::api::expr::parser::Parse;
using ::testing::_;
using ::testing::HasSubstr;

using ValueMatcher = testing::Matcher<Value>;

struct TestCase {
  std::string name;
  std::string expression;
  ValueMatcher result_matcher;
  absl::Status create_status;
};

MATCHER_P(IsIntValue, expected, "") {
  const Value& value = arg;
  return value->Is<IntValue>() && value.GetInt().NativeValue() == expected;
}

MATCHER_P(IsBoolValue, expected, "") {
  const Value& value = arg;
  return value->Is<BoolValue>() && value.GetBool().NativeValue() == expected;
}

MATCHER_P(IsErrorValue, expected_substr, "") {
  const Value& value = arg;
  return value->Is<ErrorValue>() &&
         absl::StrContains(value.GetError().NativeValue().message(),
                           expected_substr);
}

class RegexPrecompilationTest : public testing::TestWithParam<TestCase> {};

TEST_P(RegexPrecompilationTest, Basic) {
  RuntimeOptions options;
  const TestCase& test_case = GetParam();
  ASSERT_OK_AND_ASSIGN(cel::RuntimeBuilder builder,
                       CreateStandardRuntimeBuilder(
                           internal::GetTestingDescriptorPool(), options));

  auto status = RegisterHelper<BinaryFunctionAdapter<
      absl::StatusOr<Value>, const StringValue&, const StringValue&>>::
      RegisterGlobalOverload(
          "prepend",
          [](const StringValue& value, const StringValue& prefix,
             const Function::InvokeContext& context) {
            return StringValue::From(
                absl::StrCat(prefix.ToString(), value.ToString()),
                context.arena());
          },
          builder.function_registry());
  ASSERT_THAT(status, IsOk());

  ASSERT_THAT(EnableRegexPrecompilation(builder), IsOk());

  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(builder).Build());

  ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr, Parse(test_case.expression));

  auto program_or =
      ProtobufRuntimeAdapter::CreateProgram(*runtime, parsed_expr);
  if (!test_case.create_status.ok()) {
    ASSERT_THAT(program_or.status(),
                StatusIs(test_case.create_status.code(),
                         HasSubstr(test_case.create_status.message())));
    return;
  }

  ASSERT_OK_AND_ASSIGN(auto program, std::move(program_or));

  google::protobuf::Arena arena;
  Activation activation;
  activation.InsertOrAssignValue("string_var",
                                 StringValue::WrapUnsafe("string_var"));

  ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
  EXPECT_THAT(value, test_case.result_matcher);
}

TEST_P(RegexPrecompilationTest, WithConstantFolding) {
  RuntimeOptions options;
  const TestCase& test_case = GetParam();
  ASSERT_OK_AND_ASSIGN(cel::RuntimeBuilder builder,
                       CreateStandardRuntimeBuilder(
                           internal::GetTestingDescriptorPool(), options));

  auto status = RegisterHelper<BinaryFunctionAdapter<
      absl::StatusOr<Value>, const StringValue&, const StringValue&>>::
      RegisterGlobalOverload(
          "prepend",
          [](const StringValue& value, const StringValue& prefix,
             const Function::InvokeContext& context) {
            return StringValue::From(
                absl::StrCat(prefix.ToString(), value.ToString()),
                context.arena());
          },
          builder.function_registry());
  ASSERT_THAT(status, IsOk());

  ASSERT_THAT(EnableConstantFolding(builder), IsOk());
  ASSERT_THAT(EnableRegexPrecompilation(builder), IsOk());

  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(builder).Build());

  ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr, Parse(test_case.expression));

  auto program_or =
      ProtobufRuntimeAdapter::CreateProgram(*runtime, parsed_expr);
  if (!test_case.create_status.ok()) {
    ASSERT_THAT(program_or.status(),
                StatusIs(test_case.create_status.code(),
                         HasSubstr(test_case.create_status.message())));
    return;
  }

  ASSERT_OK_AND_ASSIGN(auto program, std::move(program_or));
  google::protobuf::Arena arena;
  Activation activation;
  activation.InsertOrAssignValue("string_var",
                                 StringValue::WrapUnsafe("string_var"));

  ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
  EXPECT_THAT(value, test_case.result_matcher);
}

INSTANTIATE_TEST_SUITE_P(
    Cases, RegexPrecompilationTest,
    testing::ValuesIn(std::vector<TestCase>{
        {"matches_receiver", R"(string_var.matches(r's\w+_var'))",
         IsBoolValue(true)},
        {"matches_receiver_false", R"(string_var.matches(r'string_var\d+'))",
         IsBoolValue(false)},
        {"matches_global_true", R"(matches(string_var, r's\w+_var'))",
         IsBoolValue(true)},
        {"matches_global_false", R"(matches(string_var, r'string_var\d+'))",
         IsBoolValue(false)},
        {"matches_bad_re2_expression", "matches('123', r'(?<!a)123')", _,
         absl::InvalidArgumentError("invalid regular expression")},
        {"matches_unsupported_call_signature",
         "matches('123', r'(?<!a)123', 'gi')", _,
         absl::InvalidArgumentError("No overloads")},
        {"constant_computation",
         "matches(string_var, r'string' + '_' + r'var')", IsBoolValue(true)},
    }),

    [](const testing::TestParamInfo<TestCase>& info) {
      return info.param.name;
    });

TEST(RegexPrecompilationCheckedExprTest, GlobalMatchesPrecompiled) {
  RuntimeOptions options;
  options.regex_max_program_size = 100;
  ASSERT_OK_AND_ASSIGN(cel::RuntimeBuilder builder,
                       CreateStandardRuntimeBuilder(
                           internal::GetTestingDescriptorPool(), options));
  ASSERT_THAT(EnableRegexPrecompilation(builder), IsOk());
  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(builder).Build());

  // Valid global matches(subject, pattern) CheckedExpr evaluates accurately.
  {
    ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr,
                         Parse(R"(matches(string_var, r's\w+_var'))"));
    CheckedExpr checked_expr;
    checked_expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
    checked_expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
    (*checked_expr.mutable_reference_map())[checked_expr.expr().id()]
        .add_overload_id("matches");

    ASSERT_OK_AND_ASSIGN(auto program, ProtobufRuntimeAdapter::CreateProgram(
                                           *runtime, checked_expr));
    google::protobuf::Arena arena;
    Activation activation;
    activation.InsertOrAssignValue("string_var",
                                   StringValue::WrapUnsafe("string_var"));
    ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
    EXPECT_THAT(value, IsBoolValue(true));
  }

  // Invalid regex in global matches CheckedExpr fails at plan creation time.
  {
    ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr,
                         Parse(R"(matches(string_var, r'(?<!a)123'))"));
    CheckedExpr checked_expr;
    checked_expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
    checked_expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
    (*checked_expr.mutable_reference_map())[checked_expr.expr().id()]
        .add_overload_id("matches");

    EXPECT_THAT(ProtobufRuntimeAdapter::CreateProgram(*runtime, checked_expr),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("invalid regular expression")));
  }

  // Oversized regex in global matches CheckedExpr fails at plan creation time.
  {
    ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr,
                         Parse(R"(matches(string_var, r'(a{50}){5}'))"));
    CheckedExpr checked_expr;
    checked_expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
    checked_expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
    (*checked_expr.mutable_reference_map())[checked_expr.expr().id()]
        .add_overload_id("matches");

    EXPECT_THAT(ProtobufRuntimeAdapter::CreateProgram(*runtime, checked_expr),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("exceeds max allowed size")));
  }

  // Real type-checked CheckedExpr produced by CompilerBuilder +
  // StandardCompilerLibrary() precompiles global matches(s, re) end-to-end.
  {
    ASSERT_OK_AND_ASSIGN(
        std::unique_ptr<CompilerBuilder> compiler_builder,
        NewCompilerBuilder(internal::GetTestingDescriptorPool()));
    ASSERT_THAT(compiler_builder->AddLibrary(StandardCompilerLibrary()),
                IsOk());
    ASSERT_THAT(compiler_builder->GetCheckerBuilder().AddVariable(
                    MakeVariableDecl("string_var", StringType())),
                IsOk());
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                         compiler_builder->Build());

    ASSERT_OK_AND_ASSIGN(
        ValidationResult valid_result,
        compiler->Compile(R"(matches(string_var, r's\w+_var'))"));
    ASSERT_TRUE(valid_result.IsValid());
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> valid_ast,
                         valid_result.ReleaseAst());
    CheckedExpr checked_valid;
    ASSERT_THAT(AstToCheckedExpr(*valid_ast, &checked_valid), IsOk());
    ASSERT_OK_AND_ASSIGN(auto program, ProtobufRuntimeAdapter::CreateProgram(
                                           *runtime, checked_valid));
    google::protobuf::Arena arena;
    Activation activation;
    activation.InsertOrAssignValue("string_var",
                                   StringValue::WrapUnsafe("string_var"));
    ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
    EXPECT_THAT(value, IsBoolValue(true));

    ASSERT_OK_AND_ASSIGN(
        ValidationResult invalid_re_result,
        compiler->Compile(R"(matches(string_var, r'(a{50}){5}'))"));
    ASSERT_TRUE(invalid_re_result.IsValid());
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> invalid_re_ast,
                         invalid_re_result.ReleaseAst());
    CheckedExpr checked_oversized;
    ASSERT_THAT(AstToCheckedExpr(*invalid_re_ast, &checked_oversized), IsOk());
    EXPECT_THAT(
        ProtobufRuntimeAdapter::CreateProgram(*runtime, checked_oversized),
        StatusIs(absl::StatusCode::kInvalidArgument,
                 HasSubstr("exceeds max allowed size")));
  }
}

}  // namespace
}  // namespace cel::extensions
