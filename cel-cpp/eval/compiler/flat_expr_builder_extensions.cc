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

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/base/nullability.h"
#include "absl/base/optimization.h"
#include "absl/log/absl_check.h"
#include "absl/memory/memory.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/types/variant.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/type_spec_resolver.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/eval/eval/evaluator_core.h"
#include "cel-cpp/eval/eval/ident_step.h"

namespace google::api::expr::runtime {

namespace {

using Subexpression = google::api::expr::runtime::ProgramBuilder::Subexpression;

const ExpressionStep* absl_nullable TryGetSingleStep(
    const Subexpression* absl_nonnull subexpr) {
  while (subexpr != nullptr) {
    if (subexpr->IsFlattened()) {
      const ExecutionPath& elements = subexpr->flattened_elements();
      if (elements.size() != 1) {
        return nullptr;
      }
      return &elements[0];
    }
    const auto& elements = subexpr->elements();
    if (elements.size() != 1) {
      return nullptr;
    }
    const auto& element = elements[0];
    if (const ExpressionStep* step = absl::get_if<ExpressionStep>(&element);
        step != nullptr) {
      return step;
    }
    // This might happen if an AST node is interpreted as a no-op, but we still
    // create a subexpression for it.
    if (Subexpression* const* child = absl::get_if<Subexpression*>(&element);
        child != nullptr) {
      subexpr = *child;
      continue;
    }
    return nullptr;
  }
  return nullptr;
}

}  // namespace

Subexpression::Subexpression(const cel::Expr* self, ProgramBuilder* owner)
    : self_(self), parent_(nullptr), owner_(owner) {}

size_t Subexpression::ComputeSize() const {
  if (IsFlattened()) {
    return flattened_elements().size();
  }
  std::vector<const Subexpression*> to_expand{this};
  size_t size = 0;
  while (!to_expand.empty()) {
    const auto* expr = to_expand.back();
    to_expand.pop_back();
    if (expr->IsFlattened()) {
      size += expr->flattened_elements().size();
      continue;
    }
    for (const auto& elem : expr->elements()) {
      if (auto* child = absl::get_if<Subexpression*>(&elem); child != nullptr) {
        to_expand.push_back(*child);
      } else {
        size += 1;
      }
    }
  }
  return size;
}

Subexpression* absl_nullable Subexpression::ExtractChild(Subexpression* child) {
  ABSL_DCHECK(child != nullptr);
  if (IsFlattened()) {
    return nullptr;
  }
  for (auto iter = elements().begin(); iter != elements().end(); ++iter) {
    Subexpression::Element& element = *iter;
    if (!absl::holds_alternative<Subexpression*>(element)) {
      continue;
    }
    Subexpression* candidate = absl::get<Subexpression*>(element);
    if (candidate != child) {
      continue;
    }
    elements().erase(iter);
    return candidate;
  }
  return nullptr;
}

// Compute the offset for moving the pc from after the base step to before the
// target step.
int Subexpression::CalculateOffset(int base, int target) const {
  ABSL_DCHECK(!IsFlattened());

  int sign = 1;
  int start = base + 1;
  int end = target;

  if (end <= start) {
    // When target is before base we have to consider the size of the base step
    // and target (offset is from after base to before target).
    start = target;
    end = base + 1;
    sign = -1;
  }

  ABSL_DCHECK_GE(start, 0);
  ABSL_DCHECK_GE(end, 0);
  ABSL_DCHECK_LE(start, elements().size());
  ABSL_DCHECK_LE(end, elements().size());

  int sum = 0;
  for (int i = start; i < end; ++i) {
    const auto& element = elements()[i];
    if (auto* subexpr = absl::get_if<Subexpression*>(&element);
        subexpr != nullptr) {
      sum += (*subexpr)->ComputeSize();
    } else {
      // Individual step or wrapped recursive program.
      sum += 1;
    }
  }

  return sign * sum;
}

void Subexpression::Flatten() {
  struct Record {
    Subexpression* subexpr;
    size_t offset;
  };

  if (IsFlattened()) {
    return;
  }

  ExecutionPath flat;

  std::vector<Record> flatten_stack;

  flatten_stack.push_back({this, 0});
  while (!flatten_stack.empty()) {
    Record top = flatten_stack.back();
    flatten_stack.pop_back();
    size_t offset = top.offset;
    auto* subexpr = top.subexpr;
    if (subexpr->IsFlattened()) {
      auto& elements = subexpr->flattened_elements();
      absl::c_move(elements, std::back_inserter(flat));
      elements.clear();
      continue;
    }
    auto& elements = subexpr->elements();
    size_t size = elements.size();
    size_t i = offset;
    for (; i < size; ++i) {
      auto& element = elements[i];
      if (auto* child = absl::get_if<Subexpression*>(&element);
          child != nullptr) {
        // push resume then child so child elements are processed first.
        flatten_stack.push_back({subexpr, i + 1});
        flatten_stack.push_back({*child, 0});
        break;
      } else if (auto* step = absl::get_if<ExpressionStep>(&element);
                 step != nullptr) {
        flat.push_back(std::move(*step));
      } else {
        ABSL_UNREACHABLE();
      }
    }
    if (i == size) {
      elements.clear();
    }
  }
  program_ = std::move(flat);
}

bool Subexpression::ExtractTo(ExecutionPath& out) {
  if (!IsFlattened()) {
    return false;
  }

  out.reserve(out.size() + flattened_elements().size());
  absl::c_move(flattened_elements(), std::back_inserter(out));
  program_.emplace<std::vector<Element>>();

  return true;
}

bool Subexpression::IsInlinable() const {
  const ExpressionStep* step = TryGetSingleStep(this);
  if (step == nullptr) {
    return false;
  }
  return IsConstant(*step) || GetIfIdentStep(*step) != nullptr;
}

std::optional<ExpressionStep> Subexpression::MaybeInline(
    int64_t expr_id) const {
  const ExpressionStep* step = TryGetSingleStep(this);
  if (step == nullptr) {
    return std::nullopt;
  }
  cel::Value value;
  if (GetIfConstant(*step, value)) {
    return ExpressionStep::MakeConstant(value, expr_id);
  }
  if (const IdentStepInfo* ident = GetIfIdentStep(*step); ident != nullptr) {
    return ExpressionStep::MakeIdentifierStep(ident->ident_index,
                                              ident->slot_index, expr_id);
  }
  return std::nullopt;
}

ExecutionPath ProgramBuilder::FlattenSubexpression(
    Subexpression* absl_nonnull expr) {
  ExecutionPath out;

  if (!expr) {
    return out;
  }

  expr->Flatten();
  expr->ExtractTo(out);
  return out;
}

ProgramBuilder::ProgramBuilder()
    : root_(nullptr), current_(nullptr), subprogram_map_() {}

ExecutionPath ProgramBuilder::FlattenMain() {
  auto out = FlattenSubexpression(root_);
  root_ = nullptr;
  return out;
}

std::vector<ExecutionPath> ProgramBuilder::FlattenSubexpressions() {
  std::vector<ExecutionPath> out;
  out.reserve(extracted_subexpressions_.size());
  for (auto& subexpression : extracted_subexpressions_) {
    out.push_back(FlattenSubexpression(subexpression));
  }
  extracted_subexpressions_.clear();
  return out;
}

Subexpression* absl_nullable ProgramBuilder::EnterSubexpression(
    const cel::Expr* expr, size_t size_hint) {
  Subexpression* subexpr = MakeSubexpression(expr);
  if (subexpr == nullptr) {
    return subexpr;
  }

  subexpr->elements().reserve(size_hint);
  if (current_ == nullptr) {
    root_ = subexpr;
    current_ = subexpr;
    return subexpr;
  }

  current_->AddSubexpression(subexpr);
  subexpr->parent_ = current_->self_;
  current_ = subexpr;
  return subexpr;
}

Subexpression* absl_nullable ProgramBuilder::ExitSubexpression(
    const cel::Expr* expr) {
  ABSL_DCHECK(expr == current_->self_);
  ABSL_DCHECK(GetSubexpression(expr) == current_);

  Subexpression* result = GetSubexpression(current_->parent_);
  ABSL_DCHECK(result != nullptr || current_ == root_);
  current_ = result;
  return result;
}

Subexpression* absl_nullable ProgramBuilder::GetSubexpression(
    const cel::Expr* expr) {
  auto it = subprogram_map_.find(expr);
  if (it == subprogram_map_.end()) {
    return nullptr;
  }

  return it->second.get();
}

ExpressionStep* absl_nullable ProgramBuilder::AddStep(ExpressionStep step) {
  if (current_ == nullptr) {
    return nullptr;
  }
  if (current_->IsFlattened()) {
    current_->flattened_elements().push_back(std::move(step));
    return &current_->flattened_elements().back();
  }
  auto& elem = current_->elements().emplace_back(std::move(step));
  return absl::get_if<ExpressionStep>(&elem);
}

int ProgramBuilder::ExtractSubexpression(const cel::Expr* expr) {
  auto it = subprogram_map_.find(expr);
  if (it == subprogram_map_.end()) {
    return -1;
  }
  auto* subexpression = it->second.get();
  auto parent_it = subprogram_map_.find(subexpression->parent_);
  if (parent_it == subprogram_map_.end()) {
    return -1;
  }

  auto* parent = parent_it->second.get();

  auto* child = parent->ExtractChild(subexpression);

  if (child == nullptr) {
    return -1;
  }

  extracted_subexpressions_.push_back(child);
  return extracted_subexpressions_.size() - 1;
}

Subexpression* absl_nullable ProgramBuilder::MakeSubexpression(
    const cel::Expr* expr) {
  auto [it, inserted] = subprogram_map_.try_emplace(
      expr, absl::WrapUnique(new Subexpression(expr, this)));
  if (!inserted) {
    return nullptr;
  }

  return it->second.get();
}

bool PlannerContext::NodeHasInspectablePlan(const cel::Expr& node) const {
  const Subexpression* subexpression = program_builder_.GetSubexpression(&node);
  if (subexpression == nullptr) {
    return false;
  }
  if (subexpression->IsFlattened()) {
    return !subexpression->flattened_elements().empty();
  }
  return !subexpression->elements().empty();
}

ExecutionPathView PlannerContext::GetSubplan(const cel::Expr& node) {
  auto* subexpression = program_builder_.GetSubexpression(&node);
  if (subexpression == nullptr) {
    return ExecutionPathView();
  }
  subexpression->Flatten();
  return subexpression->flattened_elements();
}

absl::StatusOr<ExecutionPath> PlannerContext::ExtractSubplan(
    const cel::Expr& node) {
  auto* subexpression = program_builder_.GetSubexpression(&node);
  if (subexpression == nullptr) {
    return absl::InternalError(
        "attempted to update program step for untracked expr node");
  }

  subexpression->Flatten();

  ExecutionPath out;
  subexpression->ExtractTo(out);

  return out;
}

absl::Status PlannerContext::ReplaceSubplan(const cel::Expr& node,
                                            ExecutionPath path) {
  auto* subexpression = program_builder_.GetSubexpression(&node);
  if (subexpression == nullptr) {
    return absl::InternalError(
        "attempted to update program step for untracked expr node");
  }

  // Make sure structure for descendents is erased.
  if (!subexpression->IsFlattened()) {
    subexpression->Flatten();
  }

  subexpression->flattened_elements() = std::move(path);

  return absl::OkStatus();
}

std::optional<cel::Type> PlannerContext::TryResolveType(
    int64_t expr_id, const cel::TypeSpec& ast_type) {
  auto it = resolved_types_.find(expr_id);
  if (it != resolved_types_.end()) {
    return it->second;
  }
  absl::StatusOr<cel::Type> type =
      cel::ConvertTypeSpecToType(ast_type, type_reflector_, MutableArena());
  if (!type.ok()) {
    return std::nullopt;
  }
  resolved_types_.insert(it, {expr_id, *type});
  return *type;
}

void ProgramBuilder::Reset() {
  root_ = nullptr;
  current_ = nullptr;
  extracted_subexpressions_.clear();
  subprogram_map_.clear();
}

absl::Status PlannerContext::AddSubplanStep(const cel::Expr& node,
                                            ExpressionStep step) {
  auto* subexpression = program_builder_.GetSubexpression(&node);

  if (subexpression == nullptr) {
    return absl::InternalError(
        "attempted to update program step for untracked expr node");
  }

  subexpression->AddStep(std::move(step));

  return absl::OkStatus();
}

}  // namespace google::api::expr::runtime
