// Copyright 2026 Google LLC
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

#include "cel-cpp/optimizer/ast_mutator.h"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "absl/status/status.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/ast_rewrite.h"
#include "cel-cpp/common/ast_traverse.h"
#include "cel-cpp/common/ast_visitor_base.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/navigable_ast.h"
#include "cel-cpp/internal/status_macros.h"

namespace cel {
namespace {

constexpr absl::string_view kCelBlock = "cel.@block";

class CollectAllIdsVisitor final : public AstVisitorBase {
 public:
  CollectAllIdsVisitor(absl::flat_hash_set<ExprId>& expr_ids,
                       absl::flat_hash_set<ExprId>& all_ids)
      : expr_ids_(expr_ids), all_ids_(all_ids) {}

  void PreVisitExpr(const Expr& expr) override {
    if (expr.id() != 0) {
      expr_ids_.insert(expr.id());
      all_ids_.insert(expr.id());
    }
  }
  void PostVisitExpr(const Expr&) override {}

  void PostVisitStruct(const Expr&, const StructExpr& struct_expr) override {
    for (const StructExprField& field : struct_expr.fields()) {
      if (field.id() != 0) {
        all_ids_.insert(field.id());
      }
    }
  }

  void PostVisitMap(const Expr&, const MapExpr& map_expr) override {
    for (const MapExprEntry& entry : map_expr.entries()) {
      if (entry.id() != 0) {
        all_ids_.insert(entry.id());
      }
    }
  }

 private:
  absl::flat_hash_set<ExprId>& expr_ids_;
  absl::flat_hash_set<ExprId>& all_ids_;
};

class ValidateIdsVisitor final : public AstVisitorBase {
 public:
  void PreVisitExpr(const Expr& expr) override {
    CheckId(expr.id(), "Expr");
    if (expr.id() > 0) {
      expr_ids_.insert(expr.id());
    }
  }
  void PostVisitExpr(const Expr&) override {}

  void PostVisitStruct(const Expr&, const StructExpr& struct_expr) override {
    for (const StructExprField& field : struct_expr.fields()) {
      CheckId(field.id(), "StructExprField");
    }
  }

  void PostVisitMap(const Expr&, const MapExpr& map_expr) override {
    for (const MapExprEntry& entry : map_expr.entries()) {
      CheckId(entry.id(), "MapExprEntry");
    }
  }

  const absl::Status& status() const { return status_; }
  const absl::flat_hash_set<ExprId>& expr_ids() const { return expr_ids_; }

 private:
  void CheckId(ExprId id, absl::string_view kind) {
    if (!status_.ok()) {
      return;
    }
    if (id <= 0) {
      status_ = absl::FailedPreconditionError(
          absl::StrCat("AST contains non-positive ", kind, " ID: ", id));
      return;
    }
    if (!seen_ids_.insert(id).second) {
      status_ = absl::FailedPreconditionError(
          absl::StrCat("AST contains duplicate ", kind, " ID: ", id));
    }
  }

  absl::Status status_;
  absl::flat_hash_set<ExprId> seen_ids_;
  absl::flat_hash_set<ExprId> expr_ids_;
};

class ConsecutiveIdRewriter final : public AstRewriterBase {
 public:
  ConsecutiveIdRewriter(ExprId& next_id,
                        absl::flat_hash_map<ExprId, ExprId>& id_map,
                        bool preserve_zero_ids)
      : next_id_(next_id),
        id_map_(id_map),
        preserve_zero_ids_(preserve_zero_ids) {}

  bool PreVisitRewrite(Expr& expr) override {
    expr.set_id(MapId(expr.id()));
    if (expr.has_struct_expr()) {
      for (StructExprField& field :
           expr.mutable_struct_expr().mutable_fields()) {
        non_expr_ids_.insert(field.id());
        field.set_id(MapId(field.id()));
      }
    } else if (expr.has_map_expr()) {
      for (MapExprEntry& entry : expr.mutable_map_expr().mutable_entries()) {
        non_expr_ids_.insert(entry.id());
        entry.set_id(MapId(entry.id()));
      }
    }
    return false;
  }

  // Original IDs of the visited `StructExprField`s and `MapExprEntry`s.
  const absl::flat_hash_set<ExprId>& non_expr_ids() const {
    return non_expr_ids_;
  }

  // Whether an ID was encountered that had already been assigned a new ID.
  bool saw_remapped_id() const { return saw_remapped_id_; }

 private:
  ExprId MapId(ExprId old_id) {
    if (old_id == 0 && preserve_zero_ids_) {
      return 0;
    }
    if (old_id != 0) {
      auto it = id_map_.find(old_id);
      if (it != id_map_.end()) {
        saw_remapped_id_ = true;
        return it->second;
      }
    }
    ExprId new_id = next_id_++;
    if (old_id != 0) {
      id_map_[old_id] = new_id;
    }
    return new_id;
  }

  ExprId& next_id_;
  absl::flat_hash_map<ExprId, ExprId>& id_map_;
  bool preserve_zero_ids_;
  bool saw_remapped_id_ = false;
  absl::flat_hash_set<ExprId> non_expr_ids_;
};

}  // namespace

bool AstMutator::HasComprehensionParent(const NavigableAstNode& node) {
  const NavigableAstNode* curr = &node;
  while (curr != nullptr) {
    if (curr->node_kind() == NodeKind::kComprehension) {
      return true;
    }
    curr = curr->parent();
  }
  return false;
}

bool AstMutator::IsBlockExpr(const Expr& expr) {
  return expr.has_call_expr() && !expr.call_expr().has_target() &&
         expr.call_expr().function() == kCelBlock &&
         expr.call_expr().args().size() == 2 &&
         expr.call_expr().args()[0].has_list_expr();
}

void AstMutator::UnwrapEmptyRootBlock(Ast& ast) {
  if (!IsBlockExpr(ast.root_expr()) ||
      !ast.root_expr().call_expr().args()[0].list_expr().elements().empty()) {
    return;
  }
  ExprId block_id = ast.root_expr().id();
  ExprId list_id = ast.root_expr().call_expr().args()[0].id();
  Expr body =
      std::move(ast.mutable_root_expr().mutable_call_expr().mutable_args()[1]);
  ast.mutable_root_expr() = std::move(body);

  ast.mutable_source_info().mutable_positions().erase(block_id);
  ast.mutable_source_info().mutable_positions().erase(list_id);
  ast.mutable_source_info().mutable_macro_calls().erase(block_id);
  ast.mutable_source_info().mutable_macro_calls().erase(list_id);
  ast.mutable_type_map().erase(block_id);
  ast.mutable_type_map().erase(list_id);
  ast.mutable_reference_map().erase(block_id);
  ast.mutable_reference_map().erase(list_id);
}

void AstMutator::CleanupOrphanedMetadata(Ast& ast) {
  absl::flat_hash_set<ExprId> live_expr_ids;
  absl::flat_hash_set<ExprId> live_all_ids;
  CollectAllIdsVisitor root_visitor(live_expr_ids, live_all_ids);
  AstTraverse(ast.root_expr(), root_visitor);

  SourceInfo& source_info = ast.mutable_source_info();
  absl::erase_if(source_info.mutable_macro_calls(), [&](const auto& entry) {
    return !live_expr_ids.contains(entry.first);
  });

  // Retain positions/types/references for IDs referenced inside surviving
  // macro_calls entries as well as the main AST.
  for (const auto& [_, macro_expr] : source_info.macro_calls()) {
    CollectAllIdsVisitor macro_visitor(live_expr_ids, live_all_ids);
    AstTraverse(macro_expr, macro_visitor);
  }

  absl::erase_if(source_info.mutable_positions(), [&](const auto& entry) {
    return !live_all_ids.contains(entry.first);
  });
  absl::erase_if(ast.mutable_type_map(), [&](const auto& entry) {
    return !live_all_ids.contains(entry.first);
  });
  absl::erase_if(ast.mutable_reference_map(), [&](const auto& entry) {
    return !live_all_ids.contains(entry.first);
  });
}

void AstMutator::DeduplicateExtensions(std::vector<ExtensionSpec>& extensions) {
  size_t write_idx = 0;
  for (size_t read_idx = 0; read_idx < extensions.size(); ++read_idx) {
    bool duplicate = false;
    for (size_t i = 0; i < write_idx; ++i) {
      if (extensions[i] == extensions[read_idx]) {
        duplicate = true;
        break;
      }
    }
    if (duplicate) {
      continue;
    }
    if (write_idx != read_idx) {
      extensions[write_idx] = std::move(extensions[read_idx]);
    }
    ++write_idx;
  }
  extensions.resize(write_idx);
}

absl::Status AstMutator::RenumberIdsConsecutively(Ast& ast) const {
  ExprId next_id = 1;
  absl::flat_hash_map<ExprId, ExprId> id_map;
  ConsecutiveIdRewriter root_rewriter(next_id, id_map,
                                      /*preserve_zero_ids=*/false);
  AstRewrite(ast.mutable_root_expr(), root_rewriter);
  if (root_rewriter.saw_remapped_id()) {
    return absl::FailedPreconditionError(
        "RenumberIdsConsecutively requires unique non-zero IDs in the AST");
  }

  SourceInfo& source_info = ast.mutable_source_info();

  // Remap macro_calls in deterministic order of their new key IDs.
  std::vector<std::pair<ExprId, ExprId>> macro_key_pairs;
  macro_key_pairs.reserve(source_info.macro_calls().size());
  for (const auto& [old_id, _] : source_info.macro_calls()) {
    // Macro calls are only meaningful on expressions.
    if (root_rewriter.non_expr_ids().contains(old_id)) {
      continue;
    }
    auto it = id_map.find(old_id);
    if (it != id_map.end()) {
      macro_key_pairs.push_back({it->second, old_id});
    }
  }
  absl::c_sort(macro_key_pairs);

  absl::flat_hash_map<int64_t, Expr> new_macro_calls;
  new_macro_calls.reserve(macro_key_pairs.size());
  for (const auto& [new_macro_id, old_macro_id] : macro_key_pairs) {
    Expr macro_expr =
        std::move(source_info.mutable_macro_calls().at(old_macro_id));
    ConsecutiveIdRewriter macro_rewriter(next_id, id_map,
                                         /*preserve_zero_ids=*/true);
    AstRewrite(macro_expr, macro_rewriter);
    new_macro_calls.emplace(new_macro_id, std::move(macro_expr));
  }
  source_info.set_macro_calls(std::move(new_macro_calls));

  absl::flat_hash_map<int64_t, int32_t> new_positions;
  for (const auto& [old_id, pos] : source_info.positions()) {
    if (auto it = id_map.find(old_id); it != id_map.end()) {
      new_positions.emplace(it->second, pos);
    }
  }
  source_info.set_positions(std::move(new_positions));

  Ast::TypeMap new_type_map;
  for (auto& [old_id, type_spec] : ast.mutable_type_map()) {
    if (auto it = id_map.find(old_id); it != id_map.end()) {
      new_type_map.emplace(it->second, std::move(type_spec));
    }
  }
  ast.mutable_type_map() = std::move(new_type_map);

  Ast::ReferenceMap new_ref_map;
  for (auto& [old_id, ref] : ast.mutable_reference_map()) {
    if (auto it = id_map.find(old_id); it != id_map.end()) {
      new_ref_map.emplace(it->second, std::move(ref));
    }
  }
  ast.mutable_reference_map() = std::move(new_ref_map);

  return absl::OkStatus();
}

absl::Status AstMutator::ValidateAstInvariants(const Ast& ast) const {
  ValidateIdsVisitor id_validator;
  AstTraverse(ast.root_expr(), id_validator);
  CEL_RETURN_IF_ERROR(id_validator.status());

  NavigableAst nav_ast = NavigableAst::Build(ast.root_expr());
  if (max_ast_depth_ > 0 &&
      nav_ast.Root().height() > static_cast<size_t>(max_ast_depth_)) {
    return absl::ResourceExhaustedError(
        absl::StrCat("AST depth (", nav_ast.Root().height(),
                     ") exceeds max_ast_depth (", max_ast_depth_, ")"));
  }
  if (max_ast_node_count_ > 0 &&
      nav_ast.Root().tree_size() > static_cast<size_t>(max_ast_node_count_)) {
    return absl::ResourceExhaustedError(absl::StrCat(
        "AST node count (", nav_ast.Root().tree_size(),
        ") exceeds max_ast_node_count (", max_ast_node_count_, ")"));
  }

  for (const auto& [macro_id, _] : ast.source_info().macro_calls()) {
    if (!id_validator.expr_ids().contains(macro_id)) {
      return absl::FailedPreconditionError(absl::StrCat(
          "Orphaned macro_calls entry referencing missing ExprId: ", macro_id));
    }
  }

  return absl::OkStatus();
}

}  // namespace cel
