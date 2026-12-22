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

#include "cel-cpp/eval/compiler/regex_precompilation_optimization.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "cel/expr/checked.pb.h"
#include "cel/expr/syntax.pb.h"
#include "absl/base/nullability.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/eval/compiler/cel_expression_builder_flat_impl.h"
#include "cel-cpp/eval/compiler/constant_folding.h"
#include "cel-cpp/eval/compiler/flat_expr_builder.h"
#include "cel-cpp/eval/compiler/flat_expr_builder_extensions.h"
#include "cel-cpp/eval/compiler/resolver.h"
#include "cel-cpp/eval/eval/evaluator_core.h"
#include "cel-cpp/eval/public/activation.h"
#include "cel-cpp/eval/public/builtin_func_registrar.h"
#include "cel-cpp/eval/public/cel_expression.h"
#include "cel-cpp/eval/public/cel_function_registry.h"
#include "cel-cpp/eval/public/cel_options.h"
#include "cel-cpp/eval/public/cel_type_registry.h"
#include "cel-cpp/eval/public/cel_value.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/parser/parser.h"
#include "cel-cpp/runtime/internal/issue_collector.h"
#include "cel-cpp/runtime/internal/runtime_env.h"
#include "cel-cpp/runtime/internal/runtime_env_testing.h"
#include "cel-cpp/runtime/runtime_issue.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "google/protobuf/arena.h"

namespace google::api::expr::runtime {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::cel::RuntimeIssue;
using ::cel::runtime_internal::IssueCollector;
using ::cel::runtime_internal::NewTestingRuntimeEnv;
using ::cel::runtime_internal::RuntimeEnv;
using ::google::api::expr::parser::Parse;
using ::testing::ElementsAre;
using ::testing::HasSubstr;

namespace exprpb = cel::expr;

class RegexPrecompilationExtensionTest : public testing::TestWithParam<bool> {
 public:
  RegexPrecompilationExtensionTest()
      : env_(NewTestingRuntimeEnv()),
        builder_(env_),
        type_registry_(*builder_.GetTypeRegistry()),
        function_registry_(*builder_.GetRegistry()),
        resolver_("", function_registry_.InternalGetRegistry(),
                  type_registry_.InternalGetModernRegistry(),
                  type_registry_.GetTypeProvider()),
        issue_collector_(RuntimeIssue::Severity::kError) {
    if (EnableRecursivePlanning()) {
      options_.max_recursion_depth = -1;
      options_.enable_recursive_tracing = true;
    }
    options_.enable_regex = true;
    options_.regex_max_program_size = 100;
    options_.enable_regex_precompilation = true;
    runtime_options_ = ConvertToRuntimeOptions(options_);
  }

  void SetUp() override {
    ASSERT_OK(RegisterBuiltinFunctions(&function_registry_, options_));
  }

  bool EnableRecursivePlanning() { return GetParam(); }

 protected:
  CelEvaluationListener RecordStringValues() {
    return [this](int64_t, const CelValue& value, google::protobuf::Arena*) {
      if (value.IsString()) {
        string_values_.push_back(std::string(value.StringOrDie().value()));
      }
      return absl::OkStatus();
    };
  }

  absl_nonnull std::shared_ptr<RuntimeEnv> env_;
  CelExpressionBuilderFlatImpl builder_;
  CelTypeRegistry& type_registry_;
  CelFunctionRegistry& function_registry_;
  InterpreterOptions options_;
  cel::RuntimeOptions runtime_options_;
  Resolver resolver_;
  IssueCollector issue_collector_;
  std::vector<std::string> string_values_;
};

TEST_P(RegexPrecompilationExtensionTest, SmokeTest) {
  ProgramOptimizerFactory factory =
      CreateRegexPrecompilationExtension(options_.regex_max_program_size);
  ExecutionPath path;
  ProgramBuilder program_builder;
  cel::Ast ast_impl;
  ast_impl.set_is_checked(true);
  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, runtime_options_,
                         type_registry_.GetTypeProvider(), issue_collector_,
                         program_builder, arena);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<ProgramOptimizer> optimizer,
                       factory(context, ast_impl));
}

TEST_P(RegexPrecompilationExtensionTest, OptimizeableExpression) {
  builder_.flat_expr_builder().AddProgramOptimizer(
      CreateRegexPrecompilationExtension(options_.regex_max_program_size));

  ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr parsed_expr,
                       Parse("input.matches(r'[a-zA-Z]+[0-9]*')"));

  // Fake reference information for the matches call.
  exprpb::CheckedExpr expr;
  expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
  expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
  (*expr.mutable_reference_map())[2].add_overload_id("matches_string");

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<CelExpression> plan,
                       builder_.CreateExpression(&expr));

  Activation activation;
  google::protobuf::Arena arena;
  activation.InsertValue("input", CelValue::CreateStringView("input123"));

  ASSERT_OK(plan->Trace(activation, &arena, RecordStringValues()));
  EXPECT_THAT(string_values_, ElementsAre("input123"));
}

TEST_P(RegexPrecompilationExtensionTest, OptimizeableGlobalMatchesCheckedExpr) {
  builder_.flat_expr_builder().AddProgramOptimizer(
      CreateRegexPrecompilationExtension(options_.regex_max_program_size));

  ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr parsed_expr,
                       Parse("matches(input, r'[a-zA-Z]+[0-9]*')"));

  // Populate reference_map with the standard global "matches" overload.
  exprpb::CheckedExpr expr;
  expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
  expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
  (*expr.mutable_reference_map())[expr.expr().id()].add_overload_id("matches");

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<CelExpression> plan,
                       builder_.CreateExpression(&expr));

  Activation activation;
  google::protobuf::Arena arena;
  activation.InsertValue("input", CelValue::CreateStringView("input123"));

  ASSERT_OK_AND_ASSIGN(CelValue result,
                       plan->Trace(activation, &arena, RecordStringValues()));
  ASSERT_TRUE(result.IsBool());
  EXPECT_TRUE(result.BoolOrDie());
  // Constant regex literal step must be eliminated when precompiled.
  EXPECT_THAT(string_values_, ElementsAre("input123"));
}

TEST_P(RegexPrecompilationExtensionTest,
       GlobalMatchesCheckedExprEnforcesValidityAndMaxProgramSize) {
  builder_.flat_expr_builder().AddProgramOptimizer(
      CreateRegexPrecompilationExtension(options_.regex_max_program_size));

  // Invalid RE2 syntax is rejected at plan time for CheckedExpr global matches.
  {
    ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr parsed_expr,
                         Parse("matches(input, r'(?<!a)123')"));
    exprpb::CheckedExpr expr;
    expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
    expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
    (*expr.mutable_reference_map())[expr.expr().id()].add_overload_id(
        "matches");

    EXPECT_THAT(builder_.CreateExpression(&expr),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("invalid regular expression")));
  }

  // Regex exceeding regex_max_program_size (100) is rejected at plan time.
  {
    ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr parsed_expr,
                         Parse("matches(input, r'(a{50}){5}')"));
    exprpb::CheckedExpr expr;
    expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
    expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
    (*expr.mutable_reference_map())[expr.expr().id()].add_overload_id(
        "matches");

    EXPECT_THAT(builder_.CreateExpression(&expr),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("exceeds max allowed size")));
  }
}

TEST_P(RegexPrecompilationExtensionTest,
       DoesNotOptimizeCustomGlobalMatchesOverload) {
  builder_.flat_expr_builder().AddProgramOptimizer(
      CreateRegexPrecompilationExtension(options_.regex_max_program_size));

  ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr parsed_expr,
                       Parse("matches(input, r'[a-zA-Z]+[0-9]*')"));

  // A custom overload ID must not be rewritten by standard regex optimization.
  exprpb::CheckedExpr expr;
  expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
  expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
  (*expr.mutable_reference_map())[expr.expr().id()].add_overload_id(
      "custom_matches");

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<CelExpression> plan,
                       builder_.CreateExpression(&expr));

  Activation activation;
  google::protobuf::Arena arena;
  activation.InsertValue("input", CelValue::CreateStringView("input123"));

  ASSERT_THAT(plan->Trace(activation, &arena, RecordStringValues()), IsOk());
  EXPECT_THAT(string_values_, ElementsAre("input123", "[a-zA-Z]+[0-9]*"));
}

TEST_P(RegexPrecompilationExtensionTest,
       DoesNotOptimizeMismatchedTargetOrMultipleOverloads) {
  builder_.flat_expr_builder().AddProgramOptimizer(
      CreateRegexPrecompilationExtension(options_.regex_max_program_size));

  // Global call (!has_target()) carrying member overload ID "matches_string"
  // must not be rewritten.
  {
    ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr parsed_expr,
                         Parse("matches(input, r'[a-zA-Z]+[0-9]*')"));
    exprpb::CheckedExpr expr;
    expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
    expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
    (*expr.mutable_reference_map())[expr.expr().id()].add_overload_id(
        "matches_string");

    ASSERT_OK_AND_ASSIGN(std::unique_ptr<CelExpression> plan,
                         builder_.CreateExpression(&expr));
    Activation activation;
    google::protobuf::Arena arena;
    activation.InsertValue("input", CelValue::CreateStringView("input123"));

    string_values_.clear();
    ASSERT_THAT(plan->Trace(activation, &arena, RecordStringValues()), IsOk());
    EXPECT_THAT(string_values_, ElementsAre("input123", "[a-zA-Z]+[0-9]*"));
  }

  // Reference entry with multiple overload IDs must not be rewritten.
  {
    ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr parsed_expr,
                         Parse("matches(input, r'[a-zA-Z]+[0-9]*')"));
    exprpb::CheckedExpr expr;
    expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
    expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
    auto& ref = (*expr.mutable_reference_map())[expr.expr().id()];
    ref.add_overload_id("matches");
    ref.add_overload_id("custom_matches");

    ASSERT_OK_AND_ASSIGN(std::unique_ptr<CelExpression> plan,
                         builder_.CreateExpression(&expr));
    Activation activation;
    google::protobuf::Arena arena;
    activation.InsertValue("input", CelValue::CreateStringView("input123"));

    string_values_.clear();
    ASSERT_THAT(plan->Trace(activation, &arena, RecordStringValues()), IsOk());
    EXPECT_THAT(string_values_, ElementsAre("input123", "[a-zA-Z]+[0-9]*"));
  }
}

TEST_P(RegexPrecompilationExtensionTest, OptimizeParsedExpr) {
  builder_.flat_expr_builder().AddProgramOptimizer(
      CreateRegexPrecompilationExtension(options_.regex_max_program_size));

  ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr expr,
                       Parse("input.matches(r'[a-zA-Z]+[0-9]*')"));

  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<CelExpression> plan,
      builder_.CreateExpression(&expr.expr(), &expr.source_info()));

  Activation activation;
  google::protobuf::Arena arena;
  activation.InsertValue("input", CelValue::CreateStringView("input123"));

  ASSERT_OK(plan->Trace(activation, &arena, RecordStringValues()));
  EXPECT_THAT(string_values_, ElementsAre("input123"));
}

TEST_P(RegexPrecompilationExtensionTest, DoesNotOptimizeNonConstRegex) {
  builder_.flat_expr_builder().AddProgramOptimizer(
      CreateRegexPrecompilationExtension(options_.regex_max_program_size));

  ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr parsed_expr,
                       Parse("input.matches(input_re)"));

  // Fake reference information for the matches call.
  exprpb::CheckedExpr expr;
  expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
  expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
  (*expr.mutable_reference_map())[2].add_overload_id("matches_string");

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<CelExpression> plan,
                       builder_.CreateExpression(&expr));

  Activation activation;
  google::protobuf::Arena arena;
  activation.InsertValue("input", CelValue::CreateStringView("input123"));
  activation.InsertValue("input_re", CelValue::CreateStringView("input_re"));

  ASSERT_OK(plan->Trace(activation, &arena, RecordStringValues()));
  EXPECT_THAT(string_values_, ElementsAre("input123", "input_re"));
}

TEST_P(RegexPrecompilationExtensionTest, DoesNotOptimizeCompoundExpr) {
  builder_.flat_expr_builder().AddProgramOptimizer(
      CreateRegexPrecompilationExtension(options_.regex_max_program_size));

  ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr parsed_expr,
                       Parse("input.matches('abc' + 'def')"));

  // Fake reference information for the matches call.
  exprpb::CheckedExpr expr;
  expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
  expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
  (*expr.mutable_reference_map())[2].add_overload_id("matches_string");

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<CelExpression> plan,
                       builder_.CreateExpression(&expr));

  Activation activation;
  google::protobuf::Arena arena;
  activation.InsertValue("input", CelValue::CreateStringView("input123"));

  ASSERT_OK(plan->Trace(activation, &arena, RecordStringValues()));
  EXPECT_THAT(string_values_, ElementsAre("input123", "abc", "def", "abcdef"));
}

class RegexConstFoldInteropTest : public RegexPrecompilationExtensionTest {
 public:
  RegexConstFoldInteropTest() : RegexPrecompilationExtensionTest() {
    builder_.flat_expr_builder().AddProgramOptimizer(
        cel::runtime_internal::CreateConstantFoldingOptimizer());
  }

 protected:
  google::protobuf::Arena arena_;
};

TEST_P(RegexConstFoldInteropTest, StringConstantOptimizeable) {
  builder_.flat_expr_builder().AddProgramOptimizer(
      CreateRegexPrecompilationExtension(options_.regex_max_program_size));

  ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr parsed_expr,
                       Parse("input.matches('abc' + 'def')"));

  // Fake reference information for the matches call.
  exprpb::CheckedExpr expr;
  expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
  expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
  (*expr.mutable_reference_map())[2].add_overload_id("matches_string");

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<CelExpression> plan,
                       builder_.CreateExpression(&expr));
  Activation activation;
  google::protobuf::Arena arena;
  activation.InsertValue("input", CelValue::CreateStringView("input123"));

  ASSERT_OK(plan->Trace(activation, &arena, RecordStringValues()));
  EXPECT_THAT(string_values_, ElementsAre("input123"));
}

TEST_P(RegexConstFoldInteropTest, WrongTypeNotOptimized) {
  builder_.flat_expr_builder().AddProgramOptimizer(
      CreateRegexPrecompilationExtension(options_.regex_max_program_size));

  ASSERT_OK_AND_ASSIGN(exprpb::ParsedExpr parsed_expr,
                       Parse("input.matches(123 + 456)"));

  // Fake reference information for the matches call.
  exprpb::CheckedExpr expr;
  expr.mutable_expr()->Swap(parsed_expr.mutable_expr());
  expr.mutable_source_info()->Swap(parsed_expr.mutable_source_info());
  (*expr.mutable_reference_map())[2].add_overload_id("matches_string");

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<CelExpression> plan,
                       builder_.CreateExpression(&expr));

  Activation activation;
  google::protobuf::Arena arena;
  activation.InsertValue("input", CelValue::CreateStringView("input123"));

  ASSERT_OK_AND_ASSIGN(CelValue result,
                       plan->Trace(activation, &arena, RecordStringValues()));
  EXPECT_THAT(string_values_, ElementsAre("input123"));
  EXPECT_TRUE(result.IsError());
  EXPECT_TRUE(CheckNoMatchingOverloadError(result));
}

INSTANTIATE_TEST_SUITE_P(RegexPrecompilationExtensionTest,
                         RegexPrecompilationExtensionTest, testing::Bool());

INSTANTIATE_TEST_SUITE_P(RegexConstFoldInteropTest, RegexConstFoldInteropTest,
                         testing::Bool());

}  // namespace
}  // namespace google::api::expr::runtime
