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

#ifndef THIRD_PARTY_CEL_CPP_OPTIMIZER_AST_MUTATOR_H_
#define THIRD_PARTY_CEL_CPP_OPTIMIZER_AST_MUTATOR_H_

#include <vector>

#include "absl/status/status.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/navigable_ast.h"

namespace cel {

// Helper utility for AST structure queries, metadata cleanup, ID normalization,
// and invariant verification shared by AST optimizers.
//
// These utilities assume an `Ast` produced by the CEL parser and type checker
// (possibly rewritten by other optimizers). They are not hardened against
// maliciously constructed ASTs: the depth and node-count limits bound the
// growth of optimizer output and are only checked by `ValidateAstInvariants`,
// after the AST has already been traversed. Callers handling untrusted ASTs
// must validate them before optimizing.
class AstMutator final {
 public:
  // Bounds of `<= 0` disable the corresponding limit (`max_ast_depth` or
  // `max_ast_node_count`).
  explicit AstMutator(int max_ast_depth = 1000, int max_ast_node_count = 100000)
      : max_ast_depth_(max_ast_depth),
        max_ast_node_count_(max_ast_node_count) {}

  // Returns true if `node` or any of its ancestors is a `ComprehensionExpr`.
  static bool HasComprehensionParent(const NavigableAstNode& node);

  // Returns true if `expr` is a well-formed `cel.@block(list, expr)` call.
  static bool IsBlockExpr(const Expr& expr);

  // Replaces a root `cel.@block` that has no bindings with its body, dropping
  // the metadata of the removed block and list nodes.
  static void UnwrapEmptyRootBlock(Ast& ast);

  // Renumbers all expression IDs consecutively starting from 1 across
  // `root_expr`, `StructExprField`s, `MapExprEntry`s, `source_info`,
  // `type_map`, and `reference_map`. Metadata for IDs that are not in
  // `root_expr` or its `macro_calls` is dropped, as are `macro_calls` keyed by
  // a `StructExprField` or `MapExprEntry` ID. Returns
  // `FailedPreconditionError` if `root_expr` contains duplicate non-zero IDs;
  // in that case `ast` is left partially renumbered.
  absl::Status RenumberIdsConsecutively(Ast& ast) const;

  // Removes entries from `ast.mutable_source_info()`, `type_map`, and
  // `reference_map` whose `ExprId`s are no longer present in `ast.root_expr()`
  // or referenced by surviving `macro_calls`.
  static void CleanupOrphanedMetadata(Ast& ast);

  // Removes entries of `extensions` that are identical (same id, version, and
  // affected components) to an earlier entry. Entries that share an id but
  // differ otherwise are kept so that downstream extension checks see them.
  static void DeduplicateExtensions(std::vector<ExtensionSpec>& extensions);

  // Validates that all `Expr`, `StructExprField`, and `MapExprEntry` IDs in
  // `ast.root_expr()` are positive and unique, depth and node count are within
  // bounds, and all `macro_calls` keys exist in `ast.root_expr()`.
  absl::Status ValidateAstInvariants(const Ast& ast) const;

 private:
  int max_ast_depth_;
  int max_ast_node_count_;
};

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_OPTIMIZER_AST_MUTATOR_H_
