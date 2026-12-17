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
#include "cel-cpp/eval/compiler/flat_expr_builder_extensions.h"

#include <memory>
#include <optional>
#include <utility>

#include "absl/base/nullability.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/eval/compiler/resolver.h"
#include "cel-cpp/eval/eval/evaluator_core.h"
#include "cel-cpp/eval/eval/expression_step_logic.h"
#include "cel-cpp/eval/eval/function_step.h"
#include "cel-cpp/eval/eval/ident_step.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/runtime/function_registry.h"
#include "cel-cpp/runtime/internal/issue_collector.h"
#include "cel-cpp/runtime/internal/runtime_env.h"
#include "cel-cpp/runtime/internal/runtime_env_testing.h"
#include "cel-cpp/runtime/runtime_issue.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "cel-cpp/runtime/type_registry.h"
#include "google/protobuf/arena.h"

namespace google::api::expr::runtime {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::cel::Expr;
using ::cel::RuntimeIssue;
using ::cel::runtime_internal::IssueCollector;
using ::cel::runtime_internal::NewTestingRuntimeEnv;
using ::cel::runtime_internal::RuntimeEnv;
using ::testing::ElementsAre;
using ::testing::IsEmpty;

class TestStepLogic : public ExpressionStepLogic {
 public:
  void Evaluate(ExecutionFrame* frame) const override {}
};

std::unique_ptr<ExpressionStepLogic> MakeTestStepLogic() {
  return std::make_unique<TestStepLogic>();
}

using Subexpression = ProgramBuilder::Subexpression;

class PlannerContextTest : public testing::Test {
 public:
  PlannerContextTest()
      : env_(NewTestingRuntimeEnv()),
        type_registry_(env_->type_registry),
        function_registry_(env_->function_registry),
        resolver_("", function_registry_, type_registry_,
                  type_registry_.GetComposedTypeProvider()),
        issue_collector_(RuntimeIssue::Severity::kError) {}

 protected:
  absl_nonnull std::shared_ptr<RuntimeEnv> env_;
  cel::TypeRegistry& type_registry_;
  cel::FunctionRegistry& function_registry_;
  cel::RuntimeOptions options_;
  Resolver resolver_;
  IssueCollector issue_collector_;
};

MATCHER_P(UniquePtrHolds, ptr, "") {
  const auto& got = arg;
  return got.IsGenericStep() && ptr == got.GetGenericStep();
}

struct SimpleTreeSteps {
  const ExpressionStepLogic* a;
  const ExpressionStepLogic* b;
  const ExpressionStepLogic* c;
};

// simulate a program of:
//    a
//   / \
//  b   c
absl::StatusOr<SimpleTreeSteps> InitSimpleTree(
    const Expr& a, const Expr& b, const Expr& c,
    ProgramBuilder& program_builder) {
  auto a_step = MakeTestStepLogic();
  auto b_step = MakeTestStepLogic();
  auto c_step = MakeTestStepLogic();

  SimpleTreeSteps result{a_step.get(), b_step.get(), c_step.get()};

  program_builder.EnterSubexpression(&a);
  program_builder.EnterSubexpression(&b);
  program_builder.AddStep(
      ExpressionStep::MakeGenericStep(std::move(b_step), -1));
  program_builder.ExitSubexpression(&b);
  program_builder.EnterSubexpression(&c);
  program_builder.AddStep(
      ExpressionStep::MakeGenericStep(std::move(c_step), -1));
  program_builder.ExitSubexpression(&c);
  program_builder.AddStep(
      ExpressionStep::MakeGenericStep(std::move(a_step), -1));
  program_builder.ExitSubexpression(&a);

  return result;
}

TEST_F(PlannerContextTest, GetPlan) {
  Expr a;
  Expr b;
  Expr c;
  ProgramBuilder program_builder;

  ASSERT_OK_AND_ASSIGN(auto step_ptrs,
                       InitSimpleTree(a, b, c, program_builder));

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  EXPECT_THAT(context.GetSubplan(b), ElementsAre(UniquePtrHolds(step_ptrs.b)));

  EXPECT_THAT(context.GetSubplan(c), ElementsAre(UniquePtrHolds(step_ptrs.c)));

  EXPECT_THAT(context.GetSubplan(a), ElementsAre(UniquePtrHolds(step_ptrs.b),
                                                 UniquePtrHolds(step_ptrs.c),
                                                 UniquePtrHolds(step_ptrs.a)));

  Expr d;
  EXPECT_FALSE(context.NodeHasInspectablePlan(d));
  EXPECT_THAT(context.GetSubplan(d), IsEmpty());
}

TEST_F(PlannerContextTest, ReplacePlan) {
  Expr a;
  Expr b;
  Expr c;
  ProgramBuilder program_builder;

  ASSERT_OK_AND_ASSIGN(auto step_ptrs,
                       InitSimpleTree(a, b, c, program_builder));

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  EXPECT_THAT(context.GetSubplan(a), ElementsAre(UniquePtrHolds(step_ptrs.b),
                                                 UniquePtrHolds(step_ptrs.c),
                                                 UniquePtrHolds(step_ptrs.a)));

  ExecutionPath new_a;

  auto new_a_step = MakeTestStepLogic();
  const ExpressionStepLogic* new_a_step_ptr = new_a_step.get();
  new_a.push_back(ExpressionStep::MakeGenericStep(std::move(new_a_step), -1));

  ASSERT_THAT(context.ReplaceSubplan(a, std::move(new_a)), IsOk());

  EXPECT_THAT(context.GetSubplan(a),
              ElementsAre(UniquePtrHolds(new_a_step_ptr)));
  EXPECT_THAT(context.GetSubplan(b), IsEmpty());
}

TEST_F(PlannerContextTest, ExtractPlan) {
  Expr a;
  Expr b;
  Expr c;
  ProgramBuilder program_builder;

  ASSERT_OK_AND_ASSIGN(auto plan_steps,
                       InitSimpleTree(a, b, c, program_builder));

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  EXPECT_TRUE(context.NodeHasInspectablePlan(a));
  EXPECT_TRUE(context.NodeHasInspectablePlan(b));

  ASSERT_OK_AND_ASSIGN(ExecutionPath extracted, context.ExtractSubplan(b));

  EXPECT_THAT(extracted, ElementsAre(UniquePtrHolds(plan_steps.b)));
}

TEST_F(PlannerContextTest, ExtractFailsOnReplacedNode) {
  Expr a;
  Expr b;
  Expr c;
  ProgramBuilder program_builder;

  ASSERT_THAT(InitSimpleTree(a, b, c, program_builder).status(), IsOk());

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ASSERT_THAT(context.ReplaceSubplan(a, {}), IsOk());

  EXPECT_THAT(context.ExtractSubplan(b), IsOkAndHolds(IsEmpty()));
}

TEST_F(PlannerContextTest, ReplacePlanUpdatesParent) {
  Expr a;
  Expr b;
  Expr c;
  ProgramBuilder program_builder;

  ASSERT_OK_AND_ASSIGN(auto plan_steps,
                       InitSimpleTree(a, b, c, program_builder));

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  EXPECT_TRUE(context.NodeHasInspectablePlan(a));

  ASSERT_THAT(context.ReplaceSubplan(c, {}), IsOk());

  EXPECT_THAT(context.GetSubplan(a), ElementsAre(UniquePtrHolds(plan_steps.b),
                                                 UniquePtrHolds(plan_steps.a)));
  EXPECT_THAT(context.GetSubplan(c), IsEmpty());
}

TEST_F(PlannerContextTest, ReplacePlanUpdatesSibling) {
  Expr a;
  Expr b;
  Expr c;
  ProgramBuilder program_builder;

  ASSERT_OK_AND_ASSIGN(auto plan_steps,
                       InitSimpleTree(a, b, c, program_builder));

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ExecutionPath new_b;

  auto b1_step = MakeTestStepLogic();
  const ExpressionStepLogic* b1_step_ptr = b1_step.get();
  new_b.push_back(ExpressionStep::MakeGenericStep(std::move(b1_step), -1));
  auto b2_step = MakeTestStepLogic();
  const ExpressionStepLogic* b2_step_ptr = b2_step.get();
  new_b.push_back(ExpressionStep::MakeGenericStep(std::move(b2_step), -1));

  ASSERT_THAT(context.ReplaceSubplan(b, std::move(new_b)), IsOk());

  EXPECT_THAT(context.GetSubplan(c), ElementsAre(UniquePtrHolds(plan_steps.c)));
  EXPECT_THAT(context.GetSubplan(b), ElementsAre(UniquePtrHolds(b1_step_ptr),
                                                 UniquePtrHolds(b2_step_ptr)));
  EXPECT_THAT(
      context.GetSubplan(a),
      ElementsAre(UniquePtrHolds(b1_step_ptr), UniquePtrHolds(b2_step_ptr),
                  UniquePtrHolds(plan_steps.c), UniquePtrHolds(plan_steps.a)));
}

TEST_F(PlannerContextTest, ReplacePlanFailsOnUpdatedNode) {
  Expr a;
  Expr b;
  Expr c;
  ProgramBuilder program_builder;

  ASSERT_OK_AND_ASSIGN(auto plan_steps,
                       InitSimpleTree(a, b, c, program_builder));

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  EXPECT_THAT(context.GetSubplan(a), ElementsAre(UniquePtrHolds(plan_steps.b),
                                                 UniquePtrHolds(plan_steps.c),
                                                 UniquePtrHolds(plan_steps.a)));

  ASSERT_THAT(context.ReplaceSubplan(a, {}), IsOk());
  EXPECT_THAT(context.ReplaceSubplan(b, {}), IsOk());
}

TEST_F(PlannerContextTest, AddSubplanStep) {
  Expr a;
  Expr b;
  Expr c;
  ProgramBuilder program_builder;

  ASSERT_OK_AND_ASSIGN(auto plan_steps,
                       InitSimpleTree(a, b, c, program_builder));

  auto b2_step = MakeTestStepLogic();

  const ExpressionStepLogic* b2_step_ptr = b2_step.get();

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  ASSERT_THAT(context.AddSubplanStep(b, std::move(b2_step)), IsOk());

  EXPECT_THAT(context.GetSubplan(b), ElementsAre(UniquePtrHolds(plan_steps.b),
                                                 UniquePtrHolds(b2_step_ptr)));
  EXPECT_THAT(context.GetSubplan(c), ElementsAre(UniquePtrHolds(plan_steps.c)));
  EXPECT_THAT(
      context.GetSubplan(a),
      ElementsAre(UniquePtrHolds(plan_steps.b), UniquePtrHolds(b2_step_ptr),
                  UniquePtrHolds(plan_steps.c), UniquePtrHolds(plan_steps.a)));
}

TEST_F(PlannerContextTest, AddSubplanStepFailsOnUnknownNode) {
  Expr a;
  Expr b;
  Expr c;
  Expr d;
  ProgramBuilder program_builder;

  ASSERT_THAT(InitSimpleTree(a, b, c, program_builder).status(), IsOk());

  auto b2_step = MakeTestStepLogic();

  std::shared_ptr<google::protobuf::Arena> arena;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  EXPECT_THAT(context.GetSubplan(d), IsEmpty());

  EXPECT_THAT(context.AddSubplanStep(d, std::move(b2_step)),
              StatusIs(absl::StatusCode::kInternal));
}

TEST_F(PlannerContextTest, ResolvedTypes) {
  ProgramBuilder program_builder;
  std::shared_ptr<google::protobuf::Arena> arena;
  options_.enable_typed_field_access = false;
  PlannerContext context(env_, resolver_, options_,
                         type_registry_.GetComposedTypeProvider(),
                         issue_collector_, program_builder, arena);

  EXPECT_FALSE(context.resolve_types());
  context.set_resolve_types();
  EXPECT_TRUE(context.resolve_types());

  EXPECT_EQ(context.GetResolvedType(1), std::nullopt);
  context.SetResolvedType(1, cel::IntType());
  EXPECT_THAT(context.GetResolvedType(1), testing::Optional(cel::IntType()));
}

class ProgramBuilderTest : public testing::Test {
 public:
  ProgramBuilderTest() : type_registry_(), function_registry_() {}

 protected:
  cel::TypeRegistry type_registry_;
  cel::FunctionRegistry function_registry_;
};

TEST_F(ProgramBuilderTest, ExtractSubexpression) {
  Expr a;
  Expr b;
  Expr c;
  ProgramBuilder program_builder;

  ASSERT_OK_AND_ASSIGN(SimpleTreeSteps step_ptrs,
                       InitSimpleTree(a, b, c, program_builder));
  EXPECT_EQ(program_builder.ExtractSubexpression(&c), 0);
  EXPECT_EQ(program_builder.ExtractSubexpression(&b), 1);

  EXPECT_THAT(program_builder.FlattenMain(),
              ElementsAre(UniquePtrHolds(step_ptrs.a)));
  EXPECT_THAT(program_builder.FlattenSubexpressions(),
              ElementsAre(ElementsAre(UniquePtrHolds(step_ptrs.c)),
                          ElementsAre(UniquePtrHolds(step_ptrs.b))));
}

TEST_F(ProgramBuilderTest, FlattenRemovesChildrenReferences) {
  Expr a;
  Expr b;
  Expr c;
  ProgramBuilder program_builder;

  program_builder.EnterSubexpression(&a);
  program_builder.EnterSubexpression(&b);
  program_builder.EnterSubexpression(&c);
  program_builder.ExitSubexpression(&c);
  program_builder.ExitSubexpression(&b);
  program_builder.ExitSubexpression(&a);

  auto subexpr_b = program_builder.GetSubexpression(&b);
  ASSERT_TRUE(subexpr_b != nullptr);
  subexpr_b->Flatten();

  auto* subexpr_c = program_builder.GetSubexpression(&c);
  EXPECT_EQ(subexpr_b->ExtractChild(subexpr_c), nullptr);
}

TEST_F(ProgramBuilderTest, ExtractReturnsNullOnFlattendExpr) {
  Expr a;
  Expr b;
  ProgramBuilder program_builder;

  program_builder.EnterSubexpression(&a);
  program_builder.EnterSubexpression(&b);
  program_builder.ExitSubexpression(&b);
  program_builder.ExitSubexpression(&a);

  auto* subexpr_a = program_builder.GetSubexpression(&a);
  auto* subexpr_b = program_builder.GetSubexpression(&b);

  ASSERT_TRUE(subexpr_a != nullptr);
  ASSERT_TRUE(subexpr_b != nullptr);

  subexpr_a->Flatten();
  // subexpr_b is now freed.

  EXPECT_EQ(subexpr_a->ExtractChild(subexpr_b), nullptr);
  EXPECT_EQ(program_builder.ExtractSubexpression(&b), -1);
}

TEST_F(ProgramBuilderTest, ExtractReturnsNullOnNonChildren) {
  Expr a;
  Expr b;
  Expr c;

  ProgramBuilder program_builder;

  program_builder.EnterSubexpression(&a);
  program_builder.EnterSubexpression(&b);
  program_builder.EnterSubexpression(&c);
  program_builder.ExitSubexpression(&c);
  program_builder.ExitSubexpression(&b);
  program_builder.ExitSubexpression(&a);

  auto* subexpr_a = program_builder.GetSubexpression(&a);
  auto* subexpr_c = program_builder.GetSubexpression(&c);

  ASSERT_TRUE(subexpr_a != nullptr);
  ASSERT_TRUE(subexpr_c != nullptr);

  EXPECT_EQ(subexpr_a->ExtractChild(subexpr_c), nullptr);
}

TEST_F(ProgramBuilderTest, ResetWorks) {
  Expr a;
  Expr b;
  Expr c;

  ProgramBuilder program_builder;

  program_builder.EnterSubexpression(&a);
  program_builder.EnterSubexpression(&b);
  program_builder.EnterSubexpression(&c);
  program_builder.ExitSubexpression(&c);
  program_builder.ExitSubexpression(&b);
  program_builder.ExitSubexpression(&a);

  auto* subexpr_a = program_builder.GetSubexpression(&a);
  auto* subexpr_c = program_builder.GetSubexpression(&c);

  ASSERT_TRUE(subexpr_a != nullptr);
  ASSERT_TRUE(subexpr_c != nullptr);

  program_builder.Reset();

  subexpr_a = program_builder.GetSubexpression(&a);
  subexpr_c = program_builder.GetSubexpression(&c);

  ASSERT_TRUE(subexpr_a == nullptr);
  ASSERT_TRUE(subexpr_c == nullptr);
}

TEST_F(ProgramBuilderTest, ExtractWorks) {
  Expr a;
  Expr b;
  Expr c;

  ProgramBuilder program_builder;

  program_builder.EnterSubexpression(&a);
  program_builder.EnterSubexpression(&b);
  program_builder.ExitSubexpression(&b);

  auto a_step = MakeTestStepLogic();
  program_builder.AddStep(
      ExpressionStep::MakeGenericStep(std::move(a_step), -1));
  program_builder.EnterSubexpression(&c);
  program_builder.ExitSubexpression(&c);
  program_builder.ExitSubexpression(&a);

  auto* subexpr_a = program_builder.GetSubexpression(&a);
  auto* subexpr_c = program_builder.GetSubexpression(&c);

  ASSERT_TRUE(subexpr_a != nullptr);
  ASSERT_TRUE(subexpr_c != nullptr);

  EXPECT_EQ(subexpr_a->ExtractChild(subexpr_c), subexpr_c);
}

TEST_F(ProgramBuilderTest, ExtractToRequiresFlatten) {
  Expr a;
  Expr b;
  Expr c;

  ProgramBuilder program_builder;

  ASSERT_OK_AND_ASSIGN(SimpleTreeSteps step_ptrs,
                       InitSimpleTree(a, b, c, program_builder));

  auto* subexpr_a = program_builder.GetSubexpression(&a);
  ExecutionPath path;

  EXPECT_FALSE(subexpr_a->ExtractTo(path));

  subexpr_a->Flatten();
  EXPECT_TRUE(subexpr_a->ExtractTo(path));

  EXPECT_THAT(path, ElementsAre(UniquePtrHolds(step_ptrs.b),
                                UniquePtrHolds(step_ptrs.c),
                                UniquePtrHolds(step_ptrs.a)));
}

TEST_F(ProgramBuilderTest, IsInlinableAndMaybeInlineConstant) {
  Expr a;
  Expr b;
  ProgramBuilder program_builder;

  program_builder.EnterSubexpression(&a);
  program_builder.EnterSubexpression(&b);
  program_builder.AddStep(ExpressionStep::MakeConstant(cel::IntValue(42), 10));
  program_builder.ExitSubexpression(&b);
  program_builder.ExitSubexpression(&a);

  Subexpression* subexpr_a = program_builder.GetSubexpression(&a);
  Subexpression* subexpr_b = program_builder.GetSubexpression(&b);
  ASSERT_TRUE(subexpr_a != nullptr);
  ASSERT_TRUE(subexpr_b != nullptr);

  // Unflattened direct constant step and nested single-child subexpression.
  EXPECT_TRUE(subexpr_b->IsInlinable());
  EXPECT_TRUE(subexpr_a->IsInlinable());

  std::optional<ExpressionStep> inlined_b = subexpr_b->MaybeInline(99);
  ASSERT_TRUE(inlined_b.has_value());
  EXPECT_EQ(inlined_b->id(), 99);
  cel::Value val;
  ASSERT_TRUE(GetIfConstant(*inlined_b, val));
  EXPECT_EQ(val.GetInt().NativeValue(), 42);

  // Flattened constant step remains inlinable.
  subexpr_a->Flatten();
  EXPECT_TRUE(subexpr_a->IsInlinable());
  std::optional<ExpressionStep> inlined_a = subexpr_a->MaybeInline(100);
  ASSERT_TRUE(inlined_a.has_value());
  EXPECT_EQ(inlined_a->id(), 100);
  ASSERT_TRUE(GetIfConstant(*inlined_a, val));
  EXPECT_EQ(val.GetInt().NativeValue(), 42);
}

TEST_F(ProgramBuilderTest, IsInlinableAndMaybeInlineIdentifier) {
  Expr a;
  ProgramBuilder program_builder;

  program_builder.EnterSubexpression(&a);
  program_builder.AddStep(ExpressionStep::MakeIdentifierStep(3, 7, 10));
  program_builder.ExitSubexpression(&a);

  Subexpression* subexpr_a = program_builder.GetSubexpression(&a);
  ASSERT_TRUE(subexpr_a != nullptr);

  EXPECT_TRUE(subexpr_a->IsInlinable());
  std::optional<ExpressionStep> inlined = subexpr_a->MaybeInline(55);
  ASSERT_TRUE(inlined.has_value());
  EXPECT_EQ(inlined->id(), 55);
  const IdentStepInfo* ident_info = GetIfIdentStep(*inlined);
  ASSERT_TRUE(ident_info != nullptr);
  EXPECT_EQ(ident_info->ident_index, 3);
  EXPECT_EQ(ident_info->slot_index, 7);

  subexpr_a->Flatten();
  EXPECT_TRUE(subexpr_a->IsInlinable());
  std::optional<ExpressionStep> inlined_flat = subexpr_a->MaybeInline(56);
  ASSERT_TRUE(inlined_flat.has_value());
  EXPECT_EQ(inlined_flat->id(), 56);
  ident_info = GetIfIdentStep(*inlined_flat);
  ASSERT_TRUE(ident_info != nullptr);
  EXPECT_EQ(ident_info->ident_index, 3);
  EXPECT_EQ(ident_info->slot_index, 7);
}

TEST_F(ProgramBuilderTest, NotInlinableWhenNonTrivial) {
  Expr a;
  Expr b;
  Expr c;
  ProgramBuilder program_builder;

  ASSERT_OK_AND_ASSIGN(SimpleTreeSteps step_ptrs,
                       InitSimpleTree(a, b, c, program_builder));
  (void)step_ptrs;

  Subexpression* subexpr_a = program_builder.GetSubexpression(&a);
  Subexpression* subexpr_b = program_builder.GetSubexpression(&b);
  ASSERT_TRUE(subexpr_a != nullptr);
  ASSERT_TRUE(subexpr_b != nullptr);

  // Single generic step is not inlinable.
  EXPECT_FALSE(subexpr_b->IsInlinable());
  EXPECT_EQ(subexpr_b->MaybeInline(1), std::nullopt);

  // Multi-step subexpression is not inlinable (unflattened and flattened).
  EXPECT_FALSE(subexpr_a->IsInlinable());
  EXPECT_EQ(subexpr_a->MaybeInline(1), std::nullopt);
  subexpr_a->Flatten();
  EXPECT_FALSE(subexpr_a->IsInlinable());
  EXPECT_EQ(subexpr_a->MaybeInline(1), std::nullopt);
}

}  // namespace
}  // namespace google::api::expr::runtime
