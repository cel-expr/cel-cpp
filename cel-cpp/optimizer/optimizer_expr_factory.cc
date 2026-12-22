// Copyright 2024 Google LLC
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

#include "cel-cpp/optimizer/optimizer_expr_factory.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/base/nullability.h"
#include "absl/container/flat_hash_map.h"
#include "absl/functional/any_invocable.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/optional.h"
#include "absl/types/span.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/ast_rewrite.h"
#include "cel-cpp/common/ast_traverse.h"
#include "cel-cpp/common/ast_visitor_base.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/expr_factory.h"
#include "cel-cpp/common/source.h"
#include "cel-cpp/internal/status_macros.h"

namespace cel {

namespace {

constexpr absl::string_view kCelBlock = "cel.@block";

class MaxIdVisitor final : public AstVisitorBase {
 public:
  ExprId max_id() const { return max_id_; }

  void PreVisitExpr(const Expr& expr) override {
    max_id_ = std::max(max_id_, expr.id());
  }

  void PostVisitExpr(const Expr&) override {}

  void PostVisitStruct(const Expr&, const StructExpr& struct_expr) override {
    for (const auto& field : struct_expr.fields()) {
      max_id_ = std::max(max_id_, field.id());
    }
  }

  void PostVisitMap(const Expr&, const MapExpr& map_expr) override {
    for (const auto& entry : map_expr.entries()) {
      max_id_ = std::max(max_id_, entry.id());
    }
  }

 private:
  ExprId max_id_ = 0;
};

ExprId GetMaxId(const Expr& expr) {
  MaxIdVisitor visitor;
  AstTraverse(expr, visitor);
  return visitor.max_id();
}

ExprId GetMaxId(const Ast& ast) {
  ExprId max_id = GetMaxId(ast.root_expr());
  for (const auto& [id, _] : ast.source_info().positions()) {
    max_id = std::max(max_id, id);
  }
  for (const auto& [id, expr] : ast.source_info().macro_calls()) {
    max_id = std::max(max_id, id);
    max_id = std::max(max_id, GetMaxId(expr));
  }
  for (const auto& [id, _] : ast.type_map()) {
    max_id = std::max(max_id, id);
  }
  for (const auto& [id, _] : ast.reference_map()) {
    max_id = std::max(max_id, id);
  }
  return max_id;
}

// Replaces nested macros in a macro_calls expr with reference nodes.
//
// The macro_calls map is used for retaining the original structure of the
// parsed expression before macro expansion. When a macro appears inside another
// macro, the parser will replace the inner macro expr node with an unspecified
// expr with the inner macro's ID in the macro_calls map to save space.
class MakeMacroCallRewrite final : public AstRewriterBase {
 public:
  explicit MakeMacroCallRewrite(const SourceInfo& source_info)
      : source_info_(source_info) {}

  bool PreVisitRewrite(Expr& expr) override {
    if (source_info_.macro_calls().find(expr.id()) !=
        source_info_.macro_calls().end()) {
      ExprId id = expr.id();
      expr.mutable_kind() = UnspecifiedExpr();
      expr.set_id(id);
      return true;
    }
    return false;
  }

 private:
  const SourceInfo& source_info_;
};

// Updates macro_calls map entries to reflect a replaced expression in the
// main AST.
class ReplaceMacroCallRewrite final : public AstRewriterBase {
 public:
  ReplaceMacroCallRewrite(ExprId old_id, const Expr& replacement,
                          const SourceInfo& source_info)
      : old_id_(old_id), replacement_(replacement), source_info_(source_info) {}

  bool PreVisitRewrite(Expr& expr) override {
    if (replacement_depth_ != 0) {
      // Inside a replacement that was just inserted. It may contain nodes that
      // keep `old_id_` (e.g. a replacement wrapping the original node), which
      // must not be expanded again.
      return false;
    }
    if (expr.id() == old_id_) {
      expr = macro_replacement();
      replacement_depth_ = depth_;
      return true;
    }
    return false;
  }

  void TraversalStackUpdate(
      absl::Span<const Expr* absl_nonnull> path) override {
    depth_ = path.size();
    if (depth_ < replacement_depth_) {
      replacement_depth_ = 0;
    }
  }

  Expr macro_replacement() {
    if (!macro_replacement_) {
      macro_replacement_.emplace(replacement_);
      MakeMacroCallRewrite hole_creator(source_info_);
      AstRewrite(*macro_replacement_, hole_creator);
    }
    return *macro_replacement_;
  }

 private:
  ExprId old_id_;
  const Expr& replacement_;
  absl::optional<Expr> macro_replacement_;
  const SourceInfo& source_info_;
  // Depth of the node currently being visited (the root is 1).
  size_t depth_ = 0;
  // Depth of the most recently inserted replacement while the traversal is
  // still inside it, otherwise 0.
  size_t replacement_depth_ = 0;
};

void ReplaceSubExpr(Expr& expr, ExprId old_id, const Expr& replacement,
                    const SourceInfo& source_info) {
  ReplaceMacroCallRewrite rewriter(old_id, replacement, source_info);
  AstRewrite(expr, rewriter);
}

class IdRewriter : public AstRewriterBase {
  using CopyIdFn = absl::AnyInvocable<ExprId(ExprId)>;

 public:
  explicit IdRewriter(CopyIdFn copy_id) : copy_id_(std::move(copy_id)) {}

  // No structure changes just ids.
  bool PreVisitRewrite(Expr& expr) override {
    expr.set_id(copy_id_(expr.id()));
    if (expr.has_struct_expr()) {
      for (auto& field : expr.mutable_struct_expr().mutable_fields()) {
        field.set_id(copy_id_(field.id()));
      }
    } else if (expr.has_map_expr()) {
      for (auto& entry : expr.mutable_map_expr().mutable_entries()) {
        entry.set_id(copy_id_(entry.id()));
      }
    }
    return false;
  }

 private:
  CopyIdFn copy_id_;
};

}  // namespace

OptimizerExprFactory::OptimizerExprFactory() = default;

OptimizerExprFactory::OptimizerExprFactory(Ast basis, int max_ast_node_count)
    : ast_(std::move(basis)), max_ast_node_count_(max_ast_node_count) {
  ExprId max_id = GetMaxId(ast_);
  if (max_id >= std::numeric_limits<ExprId>::max()) {
    next_id_ = std::numeric_limits<ExprId>::max();
    id_overflow_ = true;
  } else {
    next_id_ = std::max<ExprId>(max_id + 1, 1);
  }
}

Expr OptimizerExprFactory::Copy(const Expr& expr) {
  Expr copied = expr;
  IdRewriter rewriter([this](ExprId id) { return CopyId(id); });
  AstRewrite(copied, rewriter);
  return copied;
}

ListExprElement OptimizerExprFactory::Copy(const ListExprElement& element) {
  return NewListElement(Copy(element.expr()), element.optional());
}

StructExprField OptimizerExprFactory::Copy(const StructExprField& field) {
  ExprId field_id = CopyId(field.id());
  Expr field_value = Copy(field.value());
  return NewStructField(field_id, field.name(), std::move(field_value),
                        field.optional());
}

MapExprEntry OptimizerExprFactory::Copy(const MapExprEntry& entry) {
  ExprId entry_id = CopyId(entry.id());
  Expr entry_key = Copy(entry.key());
  Expr entry_value = Copy(entry.value());
  return NewMapEntry(entry_id, std::move(entry_key), std::move(entry_value),
                     entry.optional());
}

Expr OptimizerExprFactory::CloneSubtree(const Expr& expr) {
  StartCopyContext();
  Expr cloned = expr;
  IdRewriter rewriter([this](ExprId old_id) {
    ExprId new_id = NextId();
    if (old_id != 0) {
      renumbers_.try_emplace(old_id, new_id);
    }
    return new_id;
  });
  AstRewrite(cloned, rewriter);

  SourceInfo& source_info = ast_.mutable_source_info();
  std::vector<std::pair<ExprId, ExprId>> macro_ids_to_clone;
  for (const auto& [old_id, new_id] : renumbers_) {
    if (source_info.macro_calls().find(old_id) !=
        source_info.macro_calls().end()) {
      macro_ids_to_clone.push_back({old_id, new_id});
    }
  }
  // Sort by old_id for deterministic ExprId allocation when cloning macro
  // expressions, and clone macro_calls before positions so macro-only node IDs
  // added to `renumbers_` also receive cloned positions.
  absl::c_sort(macro_ids_to_clone);
  for (const auto& [old_id, new_id] : macro_ids_to_clone) {
    Expr macro_copy = Copy(source_info.macro_calls().at(old_id));
    source_info.mutable_macro_calls().try_emplace(new_id,
                                                  std::move(macro_copy));
  }
  std::vector<std::pair<ExprId, int32_t>> positions_to_clone;
  for (const auto& [old_id, new_id] : renumbers_) {
    if (auto pos_it = source_info.positions().find(old_id);
        pos_it != source_info.positions().end()) {
      positions_to_clone.push_back({new_id, pos_it->second});
    }
  }
  for (const auto& [new_id, pos] : positions_to_clone) {
    source_info.mutable_positions().try_emplace(new_id, pos);
  }
  return cloned;
}

absl::StatusOr<Expr> OptimizerExprFactory::CopyAstSubtree(
    const Ast& source_ast, Ast& target_ast, SourcePosition offset) {
  StartCopyContext();
  Expr copied = Copy(source_ast.root_expr());
  SourceInfo remapped_info = RemapSourceInfo(source_ast.source_info(), offset);
  CEL_RETURN_IF_ERROR(
      MergeSourceInfo(target_ast.mutable_source_info(), remapped_info));

  for (const auto& [old_id, new_id] : renumbers_) {
    if (auto type_it = source_ast.type_map().find(old_id);
        type_it != source_ast.type_map().end()) {
      TypeSpec type_copy = type_it->second;
      target_ast.mutable_type_map()[new_id] = std::move(type_copy);
    }
    if (auto ref_it = source_ast.reference_map().find(old_id);
        ref_it != source_ast.reference_map().end()) {
      Reference ref_copy = ref_it->second;
      target_ast.mutable_reference_map()[new_id] = std::move(ref_copy);
    }
  }
  return copied;
}

ExprId OptimizerExprFactory::NextId() {
  if (max_ast_node_count_ > 0) {
    if (allocated_node_count_ >= max_ast_node_count_) {
      node_budget_exceeded_ = true;
    } else {
      ++allocated_node_count_;
    }
  }
  if (next_id_ == std::numeric_limits<ExprId>::max()) {
    id_overflow_ = true;
    return next_id_;
  }
  return next_id_++;
}

ExprId OptimizerExprFactory::CopyId(ExprId id) {
  if (id == 0) {
    return 0;
  }
  auto it = renumbers_.find(id);
  if (it != renumbers_.end()) {
    return it->second;
  }
  ExprId new_id = NextId();
  renumbers_[id] = new_id;
  return new_id;
}

SourceInfo OptimizerExprFactory::RemapSourceInfo(const SourceInfo& info,
                                                 SourcePosition offset) {
  SourceInfo out;

  // Visit macro calls in ID order so that the IDs `Copy` allocates for
  // macro-only nodes do not depend on hash map iteration order.
  std::vector<ExprId> macro_ids;
  macro_ids.reserve(info.macro_calls().size());
  for (const auto& [old_id, _] : info.macro_calls()) {
    macro_ids.push_back(old_id);
  }
  absl::c_sort(macro_ids);
  for (ExprId old_id : macro_ids) {
    if (auto it = renumbers_.find(old_id); it != renumbers_.end()) {
      ExprId new_id = it->second;
      out.mutable_macro_calls()[new_id] = Copy(info.macro_calls().at(old_id));
    }
  }

  for (const auto& [old_id, new_id] : renumbers_) {
    if (auto it = info.positions().find(old_id); it != info.positions().end()) {
      // Saturate rather than overflow on out-of-range positions.
      int64_t position = static_cast<int64_t>(it->second) + offset;
      out.mutable_positions()[new_id] =
          static_cast<SourcePosition>(std::clamp<int64_t>(
              position, std::numeric_limits<SourcePosition>::min(),
              std::numeric_limits<SourcePosition>::max()));
    }
  }

  out.mutable_extensions() = info.extensions();

  return out;
}

absl::Status OptimizerExprFactory::MergeSourceInfo(const SourceInfo& info) {
  return MergeSourceInfo(ast_.mutable_source_info(), info);
}

absl::Status OptimizerExprFactory::MergeSourceInfo(SourceInfo& target_info,
                                                   const SourceInfo& info) {
  absl::Status status;
  for (const auto& [id, pos] : info.positions()) {
    auto [it, inserted] = target_info.mutable_positions().insert({id, pos});
    if (!inserted && status.ok()) {
      status = absl::InternalError(
          absl::StrCat("conflicting ID in positions merge: ", id));
    }
  }

  for (const auto& [id, expr] : info.macro_calls()) {
    auto [it, inserted] = target_info.mutable_macro_calls().insert({id, expr});
    if (!inserted && status.ok()) {
      status = absl::InternalError(
          absl::StrCat("conflicting ID in macro calls merge: ", id));
    }
  }

  // TODO(b/506179116): need to add some check that we aren't
  // introducing incompatible tags. Not possible in the policy compiler right
  // now.
  for (const auto& ext : info.extensions()) {
    auto& target_exts = target_info.mutable_extensions();
    if (!absl::c_linear_search(target_exts, ext)) {
      target_exts.push_back(ext);
    }
  }
  return status;
}

void OptimizerExprFactory::RecordReplacement(ExprId id, const Expr& replacement,
                                             bool keep_metadata) {
  RecordReplacement(ast_.mutable_source_info(), id, replacement, keep_metadata);
}

void OptimizerExprFactory::RecordReplacement(SourceInfo& target_info, ExprId id,
                                             const Expr& replacement,
                                             bool keep_metadata) {
  if (id == 0) {
    // Unset ID; it would also match the root of parser-generated macro calls.
    return;
  }
  if (!keep_metadata) {
    PruneMetadata(target_info, id);
  }

  for (auto& [macro_id, macro_expr] : target_info.mutable_macro_calls()) {
    ReplaceSubExpr(macro_expr, id, replacement, target_info);
  }
}

void OptimizerExprFactory::PruneMetadata(ExprId id) {
  PruneMetadata(ast_.mutable_source_info(), id);
}

void OptimizerExprFactory::PruneMetadata(SourceInfo& target_info, ExprId id) {
  target_info.mutable_positions().erase(id);
  target_info.mutable_macro_calls().erase(id);
}

Expr OptimizerExprFactory::NewBlock(std::vector<ListExprElement> bindings,
                                    Expr expr) {
  return NewCall(kCelBlock, NewList(std::move(bindings)), std::move(expr));
}

Expr OptimizerExprFactory::NewBlockIndexIdent(size_t index) {
  return NewIdent(absl::StrCat("@index", index));
}

Expr OptimizerExprFactory::NewUnspecified() { return NewUnspecified(NextId()); }

Expr OptimizerExprFactory::NewNullConst() { return NewNullConst(NextId()); }

Expr OptimizerExprFactory::NewBoolConst(bool value) {
  return NewBoolConst(NextId(), value);
}

Expr OptimizerExprFactory::NewIntConst(int64_t value) {
  return NewIntConst(NextId(), value);
}

Expr OptimizerExprFactory::NewUintConst(uint64_t value) {
  return NewUintConst(NextId(), value);
}

Expr OptimizerExprFactory::NewDoubleConst(double value) {
  return NewDoubleConst(NextId(), value);
}

Expr OptimizerExprFactory::NewBytesConst(std::string value) {
  return NewBytesConst(NextId(), std::move(value));
}

Expr OptimizerExprFactory::NewBytesConst(absl::string_view value) {
  return NewBytesConst(NextId(), value);
}

Expr OptimizerExprFactory::NewBytesConst(const char* absl_nullable value) {
  return NewBytesConst(NextId(), value);
}

Expr OptimizerExprFactory::NewStringConst(std::string value) {
  return NewStringConst(NextId(), std::move(value));
}

Expr OptimizerExprFactory::NewStringConst(absl::string_view value) {
  return NewStringConst(NextId(), value);
}

Expr OptimizerExprFactory::NewStringConst(const char* absl_nullable value) {
  return NewStringConst(NextId(), value);
}

absl::flat_hash_map<ExprId, ExprId> OptimizerExprFactory::ConsumeRenumbers() {
  using std::swap;
  absl::flat_hash_map<ExprId, ExprId> out;
  swap(out, renumbers_);
  return out;
}

void OptimizerExprFactory::StartCopyContext() { renumbers_.clear(); }

const Ast& OptimizerExprFactory::ast() const { return ast_; }

Ast& OptimizerExprFactory::mutable_ast() { return ast_; }

absl::string_view OptimizerExprFactory::AccuVarName() {
  return ExprFactory::AccuVarName();
}

Expr OptimizerExprFactory::NewAccuIdent() { return NewAccuIdent(NextId()); }

ExprId OptimizerExprFactory::CopyId(const Expr& expr) {
  return CopyId(expr.id());
}

}  // namespace cel
