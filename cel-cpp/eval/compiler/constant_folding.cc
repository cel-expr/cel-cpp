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

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "cel-cpp/base/builtins.h"
#include "cel-cpp/base/type_provider.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/constant.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/eval/compiler/flat_expr_builder_extensions.h"
#include "cel-cpp/eval/compiler/resolver.h"
#include "cel-cpp/eval/eval/evaluator_core.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/runtime/activation.h"
#include "cel-cpp/runtime/internal/convert_constant.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"

namespace cel::runtime_internal {

namespace {

using ::cel::Expr;
using ::cel::builtin::kAnd;
using ::cel::builtin::kOr;
using ::cel::builtin::kTernary;
using ::cel::runtime_internal::ConvertConstant;
using ::google::api::expr::runtime::EvaluationListener;
using ::google::api::expr::runtime::ExecutionFrame;
using ::google::api::expr::runtime::ExecutionPath;
using ::google::api::expr::runtime::ExecutionPathView;
using ::google::api::expr::runtime::ExpressionStep;
using ::google::api::expr::runtime::FlatExpressionEvaluatorState;
using ::google::api::expr::runtime::PlannerContext;
using ::google::api::expr::runtime::ProgramOptimizer;
using ::google::api::expr::runtime::ProgramOptimizerFactory;
using ::google::api::expr::runtime::Resolver;

enum class IsConst {
  kConditional,
  kNonConst,
};

class ConstantFoldingExtension : public ProgramOptimizer {
 public:
  ConstantFoldingExtension(
      const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
      absl_nullable std::shared_ptr<google::protobuf::Arena> shared_arena,
      google::protobuf::Arena* absl_nonnull arena,
      absl_nullable std::shared_ptr<google::protobuf::MessageFactory>
          shared_message_factory,
      google::protobuf::MessageFactory* absl_nonnull message_factory,
      const TypeProvider& type_provider)
      : shared_arena_(std::move(shared_arena)),
        shared_message_factory_(std::move(shared_message_factory)),
        state_(kDefaultStackLimit, kComprehensionSlotCount,
               /*iterator_stack_size=*/0, type_provider, descriptor_pool,
               message_factory, arena) {}

  absl::Status OnPreVisit(google::api::expr::runtime::PlannerContext& context,
                          const Expr& node) override;
  absl::Status OnPostVisit(google::api::expr::runtime::PlannerContext& context,
                           const Expr& node) override;

 private:
  // Most constant folding evaluations are simple
  // binary operators.
  static constexpr size_t kDefaultStackLimit = 4;

  // Comprehensions are not evaluated -- the current implementation can't detect
  // if the comprehension variables are only used in a const way.
  static constexpr size_t kComprehensionSlotCount = 0;

  absl_nullable std::shared_ptr<google::protobuf::Arena> shared_arena_;
  [[maybe_unused]]
  absl_nullable std::shared_ptr<google::protobuf::MessageFactory> shared_message_factory_;
  Activation empty_;
  FlatExpressionEvaluatorState state_;

  std::vector<IsConst> is_const_;
};

IsConst IsConstExpr(const Expr& expr, const Resolver& resolver) {
  switch (expr.kind_case()) {
    case ExprKindCase::kConstant:
      return IsConst::kConditional;
    case ExprKindCase::kIdentExpr:
      return IsConst::kNonConst;
    case ExprKindCase::kComprehensionExpr:
      // Not yet supported, need to identify whether range and
      // iter vars are compatible with const folding.
      return IsConst::kNonConst;
    case ExprKindCase::kStructExpr:
      return IsConst::kNonConst;
    case ExprKindCase::kMapExpr:
      // Empty maps are rare and not currently supported as they may eventually
      // have similar issues to empty list when used within comprehensions or
      // macros.
      if (expr.map_expr().entries().empty()) {
        return IsConst::kNonConst;
      }
      return IsConst::kConditional;
    case ExprKindCase::kListExpr:
      if (expr.list_expr().elements().empty()) {
        // Don't fold for empty list to allow comprehension
        // list append optimization.
        return IsConst::kNonConst;
      }
      return IsConst::kConditional;
    case ExprKindCase::kSelectExpr:
      return IsConst::kConditional;
    case ExprKindCase::kCallExpr: {
      const auto& call = expr.call_expr();
      // Short Circuiting operators not yet supported.
      if (call.function() == kAnd || call.function() == kOr ||
          call.function() == kTernary) {
        return IsConst::kNonConst;
      }
      // For now we skip constant folding for cel.@block. We do not yet setup
      // slots. When we enable constant folding for comprehensions (like
      // cel.bind), we can address cel.@block.
      if (call.function() == "cel.@block") {
        return IsConst::kNonConst;
      }

      int arg_len = call.args().size() + (call.has_target() ? 1 : 0);
      // Check for any lazy overloads (activation dependant)
      if (!resolver
               .FindLazyOverloads(call.function(), call.has_target(), arg_len)
               .empty()) {
        return IsConst::kNonConst;
      }

      auto overloads =
          resolver.FindOverloads(call.function(), call.has_target(), arg_len);
      // Check for any contextual overloads. If there are any, we cowardly
      // avoid constant folding instead of trying to check if one of the
      // overloads would be safe to use.
      for (const auto& overload : overloads) {
        if (overload.descriptor.is_contextual()) {
          return IsConst::kNonConst;
        }
      }

      return IsConst::kConditional;
    }
    case ExprKindCase::kUnspecifiedExpr:
    default:
      return IsConst::kNonConst;
  }
}

absl::Status ConstantFoldingExtension::OnPreVisit(PlannerContext& context,
                                                  const Expr& node) {
  IsConst is_const = IsConstExpr(node, context.resolver());
  is_const_.push_back(is_const);

  return absl::OkStatus();
}

absl::Status ConstantFoldingExtension::OnPostVisit(PlannerContext& context,
                                                   const Expr& node) {
  if (is_const_.empty()) {
    return absl::InternalError("ConstantFoldingExtension called out of order.");
  }

  IsConst is_const = is_const_.back();
  is_const_.pop_back();

  if (is_const == IsConst::kNonConst) {
    if (context.options().enable_subexpression_inlining &&
        node.has_ident_expr()) {
      ExecutionPathView subplan = context.GetSubplan(node);
      if (subplan.size() == 1 &&
          google::api::expr::runtime::IsConstant(subplan[0])) {
        return absl::OkStatus();
      }
    }
    // update parent
    if (!is_const_.empty()) {
      is_const_.back() = IsConst::kNonConst;
    }
    return absl::OkStatus();
  }
  ExecutionPathView subplan = context.GetSubplan(node);
  if (subplan.empty()) {
    // This subexpression is already optimized out or suppressed.
    return absl::OkStatus();
  }
  // Ensure that string constants are copied to the constant folding arena
  Value value;
  if (node.has_const_expr()) {
    CEL_ASSIGN_OR_RETURN(value,
                         ConvertConstant(node.const_expr(), state_.arena()));
  } else {
    state_.Reset();
    // Update stack size to accommodate sub expression.
    // This only results in a vector resize if the new maxsize is greater than
    // the current capacity.
    state_.value_stack().SetMaxSize(subplan.size());
    ExecutionFrame frame(subplan, empty_, context.options(), state_);

    auto result = frame.Evaluate();
    // If this would be a runtime error, then don't adjust the program plan, but
    // rather allow the error to occur at runtime to preserve the evaluation
    // contract with non-constant folding use cases.
    if (!result.ok()) {
      return absl::OkStatus();
    }
    value = *result;
    if (value->Is<UnknownValue>()) {
      return absl::OkStatus();
    }
  }

  // Otherwise make a stack machine plan.
  ExecutionPath new_plan;
  new_plan.push_back(ExpressionStep::MakeConstant(value, node.id()));

  return context.ReplaceSubplan(node, std::move(new_plan));
}

}  // namespace

ProgramOptimizerFactory CreateConstantFoldingOptimizer(
    absl_nullable std::shared_ptr<google::protobuf::Arena> arena,
    absl_nullable std::shared_ptr<google::protobuf::MessageFactory> message_factory) {
  return
      [shared_arena = std::move(arena),
       shared_message_factory = std::move(message_factory)](
          PlannerContext& context,
          const Ast&) -> absl::StatusOr<std::unique_ptr<ProgramOptimizer>> {
        // If one was explicitly provided during planning or none was explicitly
        // provided during configuration, request one from the planning context.
        // Otherwise use the one provided during configuration.
        google::protobuf::Arena* absl_nonnull arena =
            context.HasExplicitArena() || shared_arena == nullptr
                ? context.MutableArena()
                : shared_arena.get();
        google::protobuf::MessageFactory* absl_nonnull message_factory =
            context.HasExplicitMessageFactory() ||
                    shared_message_factory == nullptr
                ? context.MutableMessageFactory()
                : shared_message_factory.get();
        return std::make_unique<ConstantFoldingExtension>(
            context.descriptor_pool(), shared_arena, arena,
            shared_message_factory, message_factory, context.type_reflector());
      };
}

}  // namespace cel::runtime_internal
