// Copyright 2019 Google LLC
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

#include "cel-cpp/eval/compiler/constant_folding.h"

#include <memory>
#include <utility>
#include <vector>

#include "cel/expr/syntax.pb.h"
#include "absl/base/nullability.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/base/ast.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/eval/compiler/flat_expr_builder_extensions.h"
#include "cel-cpp/eval/compiler/resolver.h"
#include "cel-cpp/eval/eval/create_list_step.h"
#include "cel-cpp/eval/eval/create_map_step.h"
#include "cel-cpp/eval/eval/evaluator_core.h"
#include "cel-cpp/extensions/protobuf/ast_converters.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/parser/parser.h"
#include "cel-cpp/runtime/function_registry.h"
#include "cel-cpp/runtime/internal/issue_collector.h"
#include "cel-cpp/runtime/internal/runtime_env.h"
#include "cel-cpp/runtime/internal/runtime_env_testing.h"
#include "cel-cpp/runtime/runtime_issue.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "cel-cpp/runtime/type_registry.h"
#include "google/protobuf/arena.h"

namespace cel::runtime_internal {

namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::cel::Expr;
using ::cel::RuntimeIssue;
using ::cel::runtime_internal::IssueCollector;
using ::cel::runtime_internal::NewTestingRuntimeEnv;
using ::cel::expr::ParsedExpr;
using ::google::api::expr::parser::Parse;
using ::google::api::expr::runtime::CreateCreateListStep;
using ::google::api::expr::runtime::CreateCreateStructStepForMap;
using ::google::api::expr::runtime::ExecutionPath;
using ::google::api::expr::runtime::ExpressionStep;
using ::google::api::expr::runtime::PlannerContext;
using ::google::api::expr::runtime::ProgramBuilder;
using ::google::api::expr::runtime::ProgramOptimizer;
using ::google::api::expr::runtime::ProgramOptimizerFactory;
using ::google::api::expr::runtime::Resolver;
using ::testing::SizeIs;

class UpdatedConstantFoldingTest : public testing::Test {
 public:
  UpdatedConstantFoldingTest()
      : env_(NewTestingRuntimeEnv()),
        function_registry_(env_->function_registry),
        type_registry_(env_->type_registry),
        issue_collector_(RuntimeIssue::Severity::kError),
        resolver_("", function_registry_, type_registry_,
                  type_registry_.GetComposedTypeProvider()) {}

 protected:
  absl_nonnull std::shared_ptr<RuntimeEnv> env_;
  google::protobuf::Arena arena_;
  cel::FunctionRegistry& function_registry_;
  cel::TypeRegistry& type_registry_;
  cel::RuntimeOptions options_;
  IssueCollector issue_collector_;
  Resolver resolver_;
};

absl::StatusOr<std::unique_ptr<cel::Ast>> ParseFromCel(
    absl::string_view expression) {
  CEL_ASSIGN_OR_RETURN(ParsedExpr expr, Parse(expression));
  return cel::extensions::CreateAstFromParsedExpr(expr);
}

// While CEL doesn't provide execution order guarantees per se, short circuiting
// operators are treated specially to evaluate to user expectations.
//
// These behaviors aren't easily observable since the flat expression doesn't
// expose any details about the program after building, so a lot of setup is
// needed to simulate what the expression builder does.
TEST_F(UpdatedConstantFoldingTest, SkipsTernary) {
  // Arrange
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       ParseFromCel("true ? true : false"));

  const Expr& call = ast->root_expr();
  const Expr& condition = call.call_expr().args()[0];
  const Expr& true_branch = call.call_expr().args()[1];
  const Expr& false_branch = call.call_expr().args()[2];

  ProgramBuilder program_builder;
  program_builder.EnterSubexpression(&call);
  // condition
  program_builder.EnterSubexpression(&condition);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::BoolValue(true), condition.id()));
  program_builder.ExitSubexpression(&condition);

  // true
  program_builder.EnterSubexpression(&true_branch);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::BoolValue(true), true_branch.id()));
  program_builder.ExitSubexpression(&true_branch);

  // false
  program_builder.EnterSubexpression(&false_branch);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::BoolValue(true), false_branch.id()));
  program_builder.ExitSubexpression(&false_branch);

  // ternary.
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::NullValue(), call.id()));
  program_builder.ExitSubexpression(&call);

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ProgramOptimizerFactory constant_folder_factory =
      CreateConstantFoldingOptimizer();

  // Act
  // Issue the visitation calls.
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<ProgramOptimizer> constant_folder,
                       constant_folder_factory(context, *ast));
  ASSERT_OK(constant_folder->OnPreVisit(context, call));
  ASSERT_OK(constant_folder->OnPreVisit(context, condition));
  ASSERT_OK(constant_folder->OnPostVisit(context, condition));
  ASSERT_OK(constant_folder->OnPreVisit(context, true_branch));
  ASSERT_OK(constant_folder->OnPostVisit(context, true_branch));
  ASSERT_OK(constant_folder->OnPreVisit(context, false_branch));
  ASSERT_OK(constant_folder->OnPostVisit(context, false_branch));
  ASSERT_OK(constant_folder->OnPostVisit(context, call));

  // Assert
  // No changes attempted.
  auto path = std::move(program_builder).FlattenMain();
  EXPECT_THAT(path, SizeIs(4));
}

TEST_F(UpdatedConstantFoldingTest, SkipsOr) {
  // Arrange
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       ParseFromCel("false || true"));

  const Expr& call = ast->root_expr();
  const Expr& left_condition = call.call_expr().args()[0];
  const Expr& right_condition = call.call_expr().args()[1];

  ProgramBuilder program_builder;

  program_builder.EnterSubexpression(&call);

  // left
  program_builder.EnterSubexpression(&left_condition);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::BoolValue(false), left_condition.id()));
  program_builder.ExitSubexpression(&left_condition);

  // right
  program_builder.EnterSubexpression(&right_condition);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::BoolValue(true), right_condition.id()));
  program_builder.ExitSubexpression(&right_condition);

  // op
  // Just a placeholder.
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::NullValue(), call.id()));
  program_builder.ExitSubexpression(&call);

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ProgramOptimizerFactory constant_folder_factory =
      CreateConstantFoldingOptimizer();

  // Act
  // Issue the visitation calls.
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<ProgramOptimizer> constant_folder,
                       constant_folder_factory(context, *ast));
  ASSERT_OK(constant_folder->OnPreVisit(context, call));
  ASSERT_OK(constant_folder->OnPreVisit(context, left_condition));
  ASSERT_OK(constant_folder->OnPostVisit(context, left_condition));
  ASSERT_OK(constant_folder->OnPreVisit(context, right_condition));
  ASSERT_OK(constant_folder->OnPostVisit(context, right_condition));
  ASSERT_OK(constant_folder->OnPostVisit(context, call));

  // Assert
  // No changes attempted.
  auto path = std::move(program_builder).FlattenMain();
  EXPECT_THAT(path, SizeIs(3));
}

TEST_F(UpdatedConstantFoldingTest, SkipsAnd) {
  // Arrange
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       ParseFromCel("true && false"));

  const Expr& call = ast->root_expr();
  const Expr& left_condition = call.call_expr().args()[0];
  const Expr& right_condition = call.call_expr().args()[1];

  ProgramBuilder program_builder;
  program_builder.EnterSubexpression(&call);

  // left
  program_builder.EnterSubexpression(&left_condition);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::BoolValue(true), left_condition.id()));
  program_builder.ExitSubexpression(&left_condition);

  // right
  program_builder.EnterSubexpression(&right_condition);
  program_builder.AddStep(ExpressionStep::MakeConstant(cel::BoolValue(false),
                                                       right_condition.id()));
  program_builder.ExitSubexpression(&right_condition);

  // op
  // Just a placeholder.
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::NullValue(), call.id()));
  program_builder.ExitSubexpression(&call);

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ProgramOptimizerFactory constant_folder_factory =
      CreateConstantFoldingOptimizer();

  // Act
  // Issue the visitation calls.
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<ProgramOptimizer> constant_folder,
                       constant_folder_factory(context, *ast));
  ASSERT_OK(constant_folder->OnPreVisit(context, call));
  ASSERT_OK(constant_folder->OnPreVisit(context, left_condition));
  ASSERT_OK(constant_folder->OnPostVisit(context, left_condition));
  ASSERT_OK(constant_folder->OnPreVisit(context, right_condition));
  ASSERT_OK(constant_folder->OnPostVisit(context, right_condition));
  ASSERT_OK(constant_folder->OnPostVisit(context, call));

  // Assert
  // No changes attempted.
  ExecutionPath path = std::move(program_builder).FlattenMain();
  EXPECT_THAT(path, SizeIs(3));
}

TEST_F(UpdatedConstantFoldingTest, CreatesList) {
  // Arrange
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast, ParseFromCel("[1, 2]"));

  const Expr& create_list = ast->root_expr();
  const Expr& elem_one = create_list.list_expr().elements()[0].expr();
  const Expr& elem_two = create_list.list_expr().elements()[1].expr();

  ProgramBuilder program_builder;
  // Simulate the visitor order.
  program_builder.EnterSubexpression(&create_list);

  // elem one
  program_builder.EnterSubexpression(&elem_one);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(1L), elem_one.id()));
  program_builder.ExitSubexpression(&elem_one);

  // elem two
  program_builder.EnterSubexpression(&elem_two);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(2L), elem_two.id()));
  program_builder.ExitSubexpression(&elem_two);

  // createlist
  program_builder.AddStep(CreateCreateListStep(
      create_list.list_expr().elements().size(), {}, create_list.id()));
  program_builder.ExitSubexpression(&create_list);

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ProgramOptimizerFactory constant_folder_factory =
      CreateConstantFoldingOptimizer();

  // Act
  // Issue the visitation calls.
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<ProgramOptimizer> constant_folder,
                       constant_folder_factory(context, *ast));
  ASSERT_OK(constant_folder->OnPreVisit(context, create_list));
  ASSERT_OK(constant_folder->OnPreVisit(context, elem_one));
  ASSERT_OK(constant_folder->OnPostVisit(context, elem_one));
  ASSERT_OK(constant_folder->OnPreVisit(context, elem_two));
  ASSERT_OK(constant_folder->OnPostVisit(context, elem_two));
  ASSERT_OK(constant_folder->OnPostVisit(context, create_list));

  // Assert
  // Single constant value for the two element list.
  ExecutionPath path = std::move(program_builder).FlattenMain();
  EXPECT_THAT(path, SizeIs(1));
}

TEST_F(UpdatedConstantFoldingTest, CreatesLargeList) {
  // Arrange
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       ParseFromCel("[1, 2, 3, 4, 5]"));

  const Expr& create_list = ast->root_expr();
  const Expr& elem0 = create_list.list_expr().elements()[0].expr();
  const Expr& elem1 = create_list.list_expr().elements()[1].expr();
  const Expr& elem2 = create_list.list_expr().elements()[2].expr();
  const Expr& elem3 = create_list.list_expr().elements()[3].expr();
  const Expr& elem4 = create_list.list_expr().elements()[4].expr();

  ProgramBuilder program_builder;
  // Simulate the visitor order.
  ASSERT_TRUE(program_builder.EnterSubexpression(&create_list) != nullptr);

  // 0
  ASSERT_TRUE(program_builder.EnterSubexpression(&elem0) != nullptr);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(1L), elem0.id()));
  program_builder.ExitSubexpression(&elem0);

  // 1
  ASSERT_TRUE(program_builder.EnterSubexpression(&elem1));
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(2L), elem1.id()));
  program_builder.ExitSubexpression(&elem1);

  // 2
  ASSERT_TRUE(program_builder.EnterSubexpression(&elem2) != nullptr);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(3L), elem2.id()));
  program_builder.ExitSubexpression(&elem2);

  // 3
  ASSERT_TRUE(program_builder.EnterSubexpression(&elem3) != nullptr);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(4L), elem3.id()));
  program_builder.ExitSubexpression(&elem3);

  // 4
  ASSERT_TRUE(program_builder.EnterSubexpression(&elem4) != nullptr);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(5L), elem4.id()));
  program_builder.ExitSubexpression(&elem4);

  // createlist
  program_builder.AddStep(CreateCreateListStep(
      create_list.list_expr().elements().size(), {}, create_list.id()));
  program_builder.ExitSubexpression(&create_list);

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ProgramOptimizerFactory constant_folder_factory =
      CreateConstantFoldingOptimizer();

  // Act
  // Issue the visitation calls.
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<ProgramOptimizer> constant_folder,
                       constant_folder_factory(context, *ast));
  ASSERT_THAT(constant_folder->OnPreVisit(context, create_list), IsOk());
  ASSERT_THAT(constant_folder->OnPreVisit(context, elem0), IsOk());
  ASSERT_THAT(constant_folder->OnPostVisit(context, elem0), IsOk());
  ASSERT_THAT(constant_folder->OnPreVisit(context, elem1), IsOk());
  ASSERT_THAT(constant_folder->OnPostVisit(context, elem1), IsOk());
  ASSERT_THAT(constant_folder->OnPreVisit(context, elem2), IsOk());
  ASSERT_THAT(constant_folder->OnPostVisit(context, elem2), IsOk());
  ASSERT_THAT(constant_folder->OnPreVisit(context, elem3), IsOk());
  ASSERT_THAT(constant_folder->OnPostVisit(context, elem3), IsOk());
  ASSERT_THAT(constant_folder->OnPreVisit(context, elem4), IsOk());
  ASSERT_THAT(constant_folder->OnPostVisit(context, elem4), IsOk());
  ASSERT_THAT(constant_folder->OnPostVisit(context, create_list), IsOk());

  // Assert
  // Single constant value for the two element list.
  ExecutionPath path = std::move(program_builder).FlattenMain();
  EXPECT_THAT(path, SizeIs(1));
}

TEST_F(UpdatedConstantFoldingTest, CreatesMap) {
  // Arrange
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast, ParseFromCel("{1: 2}"));

  const Expr& create_map = ast->root_expr();
  const Expr& key = create_map.map_expr().entries()[0].key();
  const Expr& value = create_map.map_expr().entries()[0].value();

  ProgramBuilder program_builder;
  program_builder.EnterSubexpression(&create_map);

  // key
  program_builder.EnterSubexpression(&key);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(1L), key.id()));
  program_builder.ExitSubexpression(&key);

  // value
  program_builder.EnterSubexpression(&value);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(2L), value.id()));
  program_builder.ExitSubexpression(&value);

  // create map
  ASSERT_OK_AND_ASSIGN(
      auto step_map,
      CreateCreateStructStepForMap(create_map.map_expr().entries().size(), {}));
  program_builder.AddStep(
      ExpressionStep::MakeGenericStep(std::move(step_map), create_map.id()));
  program_builder.ExitSubexpression(&create_map);

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ProgramOptimizerFactory constant_folder_factory =
      CreateConstantFoldingOptimizer();

  // Act
  // Issue the visitation calls.
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<ProgramOptimizer> constant_folder,
                       constant_folder_factory(context, *ast));
  ASSERT_OK(constant_folder->OnPreVisit(context, create_map));
  ASSERT_OK(constant_folder->OnPreVisit(context, key));
  ASSERT_OK(constant_folder->OnPostVisit(context, key));
  ASSERT_OK(constant_folder->OnPreVisit(context, value));
  ASSERT_OK(constant_folder->OnPostVisit(context, value));
  ASSERT_OK(constant_folder->OnPostVisit(context, create_map));

  // Assert
  // Single constant value for the map.
  ExecutionPath path = std::move(program_builder).FlattenMain();
  EXPECT_THAT(path, SizeIs(1));
}

TEST_F(UpdatedConstantFoldingTest, CreatesInvalidMap) {
  // Arrange
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast, ParseFromCel("{1.0: 2}"));

  const Expr& create_map = ast->root_expr();
  const Expr& key = create_map.map_expr().entries()[0].key();
  const Expr& value = create_map.map_expr().entries()[0].value();

  ProgramBuilder program_builder;
  program_builder.EnterSubexpression(&create_map);

  // key
  program_builder.EnterSubexpression(&key);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::DoubleValue(1.0), key.id()));
  program_builder.ExitSubexpression(&key);

  // value
  program_builder.EnterSubexpression(&value);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(2L), value.id()));
  program_builder.ExitSubexpression(&value);

  // create map
  ASSERT_OK_AND_ASSIGN(
      auto step_invalid_map,
      CreateCreateStructStepForMap(create_map.map_expr().entries().size(), {}));
  program_builder.AddStep(ExpressionStep::MakeGenericStep(
      std::move(step_invalid_map), create_map.id()));
  program_builder.ExitSubexpression(&create_map);

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ProgramOptimizerFactory constant_folder_factory =
      CreateConstantFoldingOptimizer();

  // Act
  // Issue the visitation calls.
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<ProgramOptimizer> constant_folder,
                       constant_folder_factory(context, *ast));
  ASSERT_OK(constant_folder->OnPreVisit(context, create_map));
  ASSERT_OK(constant_folder->OnPreVisit(context, key));
  ASSERT_OK(constant_folder->OnPostVisit(context, key));
  ASSERT_OK(constant_folder->OnPreVisit(context, value));
  ASSERT_OK(constant_folder->OnPostVisit(context, value));
  ASSERT_OK(constant_folder->OnPostVisit(context, create_map));

  ExecutionPath path = std::move(program_builder).FlattenMain();
  EXPECT_THAT(path, SizeIs(1));
}

TEST_F(UpdatedConstantFoldingTest, ErrorsOnUnexpectedOrder) {
  // Arrange
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       ParseFromCel("true && false"));

  const Expr& call = ast->root_expr();
  const Expr& left_condition = call.call_expr().args()[0];
  const Expr& right_condition = call.call_expr().args()[1];

  ProgramBuilder program_builder;

  program_builder.EnterSubexpression(&call);
  // left
  program_builder.EnterSubexpression(&left_condition);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::BoolValue(true), left_condition.id()));
  program_builder.ExitSubexpression(&left_condition);

  // right
  program_builder.EnterSubexpression(&right_condition);
  program_builder.AddStep(ExpressionStep::MakeConstant(cel::BoolValue(false),
                                                       right_condition.id()));
  program_builder.ExitSubexpression(&right_condition);

  // op
  // Just a placeholder.
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::NullValue(), call.id()));
  program_builder.ExitSubexpression(&call);

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ProgramOptimizerFactory constant_folder_factory =
      CreateConstantFoldingOptimizer();

  // Act / Assert
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<ProgramOptimizer> constant_folder,
                       constant_folder_factory(context, *ast));
  EXPECT_THAT(constant_folder->OnPostVisit(context, left_condition),
              StatusIs(absl::StatusCode::kInternal));
}

TEST_F(UpdatedConstantFoldingTest, FoldsListWithInlinedConstantIdent) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> list_ast,
                       ParseFromCel("[a, 2]"));
  const Expr& create_list = list_ast->root_expr();
  const Expr& elem_a = create_list.list_expr().elements()[0].expr();
  const Expr& elem_two = create_list.list_expr().elements()[1].expr();

  ProgramBuilder program_builder;
  program_builder.EnterSubexpression(&create_list);
  // Simulate `a` having been inlined as a constant step by FlatExprVisitor.
  program_builder.EnterSubexpression(&elem_a);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(10), elem_a.id()));
  program_builder.ExitSubexpression(&elem_a);

  program_builder.EnterSubexpression(&elem_two);
  program_builder.AddStep(
      ExpressionStep::MakeConstant(cel::IntValue(2), elem_two.id()));
  program_builder.ExitSubexpression(&elem_two);

  program_builder.AddStep(CreateCreateListStep(
      create_list.list_expr().elements().size(), {}, create_list.id()));
  program_builder.ExitSubexpression(&create_list);

  options_.enable_subexpression_inlining = true;
  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ProgramOptimizerFactory constant_folder_factory =
      CreateConstantFoldingOptimizer();
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<ProgramOptimizer> constant_folder,
                       constant_folder_factory(context, *list_ast));

  ASSERT_THAT(constant_folder->OnPreVisit(context, create_list), IsOk());
  ASSERT_THAT(constant_folder->OnPreVisit(context, elem_a), IsOk());
  ASSERT_THAT(constant_folder->OnPostVisit(context, elem_a), IsOk());
  ASSERT_THAT(constant_folder->OnPreVisit(context, elem_two), IsOk());
  ASSERT_THAT(constant_folder->OnPostVisit(context, elem_two), IsOk());
  ASSERT_THAT(constant_folder->OnPostVisit(context, create_list), IsOk());

  ExecutionPath path = std::move(program_builder).FlattenMain();
  EXPECT_THAT(path, SizeIs(1));
  cel::Value folded_list;
  ASSERT_TRUE(google::api::expr::runtime::GetIfConstant(path[0], folded_list));
  EXPECT_TRUE(folded_list.IsList());
}

}  // namespace

}  // namespace cel::runtime_internal
