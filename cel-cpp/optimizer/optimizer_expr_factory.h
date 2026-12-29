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

#ifndef THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_EXPR_FACTORY_H_
#define THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_EXPR_FACTORY_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "absl/base/attributes.h"
#include "absl/base/nullability.h"
#include "absl/container/flat_hash_map.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/expr_factory.h"
#include "cel-cpp/common/source.h"

namespace cel {

class ParserMacroExprFactory;
class TestOptimizerExprFactory;

// Specialization of `ExprFactory` used for AST optimization. Manages monotonic
// ID allocation, node creation budget tracking, node construction, subtree
// cloning, and metadata reconciliation.
class OptimizerExprFactory : protected ExprFactory {
 public:
  // Constructs a factory owning an empty `Ast`.
  OptimizerExprFactory();

  // Constructs a factory owning `basis`, allocating IDs past the maximum ID in
  // `basis`. `max_ast_node_count <= 0` disables the node creation budget.
  explicit OptimizerExprFactory(Ast basis, int max_ast_node_count = 0);

  // Not copyable or movable (`ExprFactory` is neither).
  OptimizerExprFactory(const OptimizerExprFactory&) = delete;
  OptimizerExprFactory& operator=(const OptimizerExprFactory&) = delete;
  OptimizerExprFactory(OptimizerExprFactory&&) = delete;
  OptimizerExprFactory& operator=(OptimizerExprFactory&&) = delete;

 protected:
  using ExprFactory::IsArrayLike;
  using ExprFactory::IsExprLike;
  using ExprFactory::IsStringLike;

  template <typename T, typename U>
  struct IsRValue
      : std::bool_constant<
            std::disjunction_v<std::is_same<T, U>, std::is_same<T, U&&>>> {};

 public:
  // Returns true if `ExprId` allocation saturated
  // `std::numeric_limits<ExprId>::max()`.
  bool id_overflow() const { return id_overflow_; }

  // Returns true if node allocations exceeded `max_ast_node_count`.
  bool node_budget_exceeded() const { return node_budget_exceeded_; }

  // Consumes and clears the current `old_id -> new_id` renumbering map.
  absl::flat_hash_map<ExprId, ExprId> ConsumeRenumbers();

  // Starts a new copy context, clearing the `old_id -> new_id` renumbering map.
  void StartCopyContext();

  // Records that a node in the factory's AST (or `target_info`) was replaced,
  // updating macro call and position metadata referencing `id`.
  //
  // When `keep_metadata` is false, erases `positions[id]` and `macro_calls[id]`
  // and expands any `UnspecifiedExpr(id)` holes in enclosing `macro_calls`
  // entries with `replacement`. When `keep_metadata` is true, preserves
  // `positions[id]` and `macro_calls[id]` while updating enclosing
  // `macro_calls` references to `id`.
  //
  // `replacement` may contain nodes that keep `id` (e.g. a replacement that
  // wraps the original node); those nodes are left as is. Pass
  // `keep_metadata = true` in that case, since the metadata for `id` still
  // describes a live node.
  void RecordReplacement(ExprId id, const Expr& replacement,
                         bool keep_metadata = false);
  void RecordReplacement(SourceInfo& target_info, ExprId id,
                         const Expr& replacement, bool keep_metadata = false);

  // Prunes position and macro call metadata for `id` from the factory's AST
  // (or `target_info`).
  void PruneMetadata(ExprId id);
  void PruneMetadata(SourceInfo& target_info, ExprId id);

  // Makes a copy of `info` remapped to new ExprIds using current renumberings
  // (including `positions` shifted by `offset`, `macro_calls`, and
  // `extensions`).
  SourceInfo RemapSourceInfo(const SourceInfo& info, SourcePosition offset = 0);

  // Merges a remapped `SourceInfo` into the factory's AST's `SourceInfo` (or
  // `target_info`). Returns `InternalError` if an ID in `info` is already
  // present in the target: the existing entry is kept, and entries that do not
  // conflict (and extensions) are still merged.
  absl::Status MergeSourceInfo(const SourceInfo& info);
  absl::Status MergeSourceInfo(SourceInfo& target_info, const SourceInfo& info);

  // The AST owned by this factory. Take the result out with
  // `std::move(factory.mutable_ast())`; afterward the factory must only be
  // destroyed.
  const Ast& ast() const;
  Ast& mutable_ast();

  absl::string_view AccuVarName();

  // Copies `expr` using the current copy context's renumbering map.
  ABSL_MUST_USE_RESULT Expr Copy(const Expr& expr);

  ABSL_MUST_USE_RESULT ListExprElement Copy(const ListExprElement& element);

  ABSL_MUST_USE_RESULT StructExprField Copy(const StructExprField& field);

  ABSL_MUST_USE_RESULT MapExprEntry Copy(const MapExprEntry& entry);

  // Clones `expr` in a fresh copy context, unconditionally assigning fresh
  // non-colliding `ExprId`s to all nodes, struct fields, and map entries
  // (including nodes with `id == 0`). If `expr` contains IDs present in the
  // factory's AST's `SourceInfo` (`positions` / `macro_calls`), corresponding
  // entries are cloned under the newly minted IDs.
  //
  // To copy a subtree from a different `Ast`, use `CopyAstSubtree` instead.
  ABSL_MUST_USE_RESULT Expr CloneSubtree(const Expr& expr);

  // Copies `source_ast.root_expr()` in a fresh copy context, remaps and merges
  // `source_ast.source_info()` (shifted by `offset`, including `positions`,
  // `macro_calls`, and `extensions`), `type_map()`, and `reference_map()` into
  // `target_ast`.
  //
  // Precondition: `target_ast` is `mutable_ast()`, or an AST whose IDs are all
  // below the factory's next allocated ID. Returns `InternalError` if the
  // remapped `SourceInfo` conflicts with `target_ast` (see `MergeSourceInfo`);
  // `target_ast` then holds partially merged `SourceInfo` and should be
  // discarded.
  absl::StatusOr<Expr> CopyAstSubtree(const Ast& source_ast, Ast& target_ast,
                                      SourcePosition offset = 0);

  ABSL_MUST_USE_RESULT Expr NewUnspecified();

  ABSL_MUST_USE_RESULT Expr NewNullConst();

  ABSL_MUST_USE_RESULT Expr NewBoolConst(bool value);

  ABSL_MUST_USE_RESULT Expr NewIntConst(int64_t value);

  ABSL_MUST_USE_RESULT Expr NewUintConst(uint64_t value);

  ABSL_MUST_USE_RESULT Expr NewDoubleConst(double value);

  ABSL_MUST_USE_RESULT Expr NewBytesConst(std::string value);

  ABSL_MUST_USE_RESULT Expr NewBytesConst(absl::string_view value);

  ABSL_MUST_USE_RESULT Expr NewBytesConst(const char* absl_nullable value);

  ABSL_MUST_USE_RESULT Expr NewStringConst(std::string value);

  ABSL_MUST_USE_RESULT Expr NewStringConst(absl::string_view value);

  ABSL_MUST_USE_RESULT Expr NewStringConst(const char* absl_nullable value);

  template <typename Name,
            typename = std::enable_if_t<IsStringLike<Name>::value>>
  ABSL_MUST_USE_RESULT Expr NewIdent(Name name);

  ABSL_MUST_USE_RESULT Expr NewAccuIdent();

  template <typename Operand, typename Field,
            typename = std::enable_if_t<IsExprLike<Operand>::value>,
            typename = std::enable_if_t<IsStringLike<Field>::value>>
  ABSL_MUST_USE_RESULT Expr NewSelect(Operand operand, Field field);

  template <typename Operand, typename Field,
            typename = std::enable_if_t<IsExprLike<Operand>::value>,
            typename = std::enable_if_t<IsStringLike<Field>::value>>
  ABSL_MUST_USE_RESULT Expr NewPresenceTest(Operand operand, Field field);

  template <
      typename Function, typename... Args,
      typename = std::enable_if_t<IsStringLike<Function>::value>,
      typename = std::enable_if_t<std::conjunction_v<IsRValue<Expr, Args>...>>>
  ABSL_MUST_USE_RESULT Expr NewCall(Function function, Args&&... args);

  template <typename Function, typename Args,
            typename = std::enable_if_t<IsStringLike<Function>::value>,
            typename = std::enable_if_t<IsArrayLike<Expr, Args>::value>>
  ABSL_MUST_USE_RESULT Expr NewCall(Function function, Args args);

  template <
      typename Function, typename Target, typename... Args,
      typename = std::enable_if_t<IsStringLike<Function>::value>,
      typename = std::enable_if_t<IsExprLike<Target>::value>,
      typename = std::enable_if_t<std::conjunction_v<IsRValue<Expr, Args>...>>>
  ABSL_MUST_USE_RESULT Expr NewMemberCall(Function function, Target target,
                                          Args&&... args);

  template <typename Function, typename Target, typename Args,
            typename = std::enable_if_t<IsStringLike<Function>::value>,
            typename = std::enable_if_t<IsExprLike<Target>::value>,
            typename = std::enable_if_t<IsArrayLike<Expr, Args>::value>>
  ABSL_MUST_USE_RESULT Expr NewMemberCall(Function function, Target target,
                                          Args args);

  using ExprFactory::NewListElement;

  template <typename... Elements,
            typename = std::enable_if_t<
                std::conjunction_v<IsRValue<ListExprElement, Elements>...>>>
  ABSL_MUST_USE_RESULT Expr NewList(Elements&&... elements);

  template <typename Elements,
            typename =
                std::enable_if_t<IsArrayLike<ListExprElement, Elements>::value>>
  ABSL_MUST_USE_RESULT Expr NewList(Elements elements);

  template <typename Name, typename Value,
            typename = std::enable_if_t<IsStringLike<Name>::value>,
            typename = std::enable_if_t<IsExprLike<Value>::value>>
  ABSL_MUST_USE_RESULT StructExprField NewStructField(Name name, Value value,
                                                      bool optional = false);

  template <typename Name, typename... Fields,
            typename = std::enable_if_t<IsStringLike<Name>::value>,
            typename = std::enable_if_t<
                std::conjunction_v<IsRValue<StructExprField, Fields>...>>>
  ABSL_MUST_USE_RESULT Expr NewStruct(Name name, Fields&&... fields);

  template <
      typename Name, typename Fields,
      typename = std::enable_if_t<IsStringLike<Name>::value>,
      typename = std::enable_if_t<IsArrayLike<StructExprField, Fields>::value>>
  ABSL_MUST_USE_RESULT Expr NewStruct(Name name, Fields fields);

  template <typename Key, typename Value,
            typename = std::enable_if_t<IsExprLike<Key>::value>,
            typename = std::enable_if_t<IsExprLike<Value>::value>>
  ABSL_MUST_USE_RESULT MapExprEntry NewMapEntry(Key key, Value value,
                                                bool optional = false);

  template <typename... Entries, typename = std::enable_if_t<std::conjunction_v<
                                     IsRValue<MapExprEntry, Entries>...>>>
  ABSL_MUST_USE_RESULT Expr NewMap(Entries&&... entries);

  template <typename Entries, typename = std::enable_if_t<
                                  IsArrayLike<MapExprEntry, Entries>::value>>
  ABSL_MUST_USE_RESULT Expr NewMap(Entries entries);

  template <typename IterVar, typename IterRange, typename AccuVar,
            typename AccuInit, typename LoopCondition, typename LoopStep,
            typename Result,
            typename = std::enable_if_t<IsStringLike<IterVar>::value>,
            typename = std::enable_if_t<IsExprLike<IterRange>::value>,
            typename = std::enable_if_t<IsStringLike<AccuVar>::value>,
            typename = std::enable_if_t<IsExprLike<AccuInit>::value>,
            typename = std::enable_if_t<IsExprLike<LoopStep>::value>,
            typename = std::enable_if_t<IsExprLike<LoopCondition>::value>,
            typename = std::enable_if_t<IsExprLike<Result>::value>>
  ABSL_MUST_USE_RESULT Expr NewComprehension(IterVar iter_var,
                                             IterRange iter_range,
                                             AccuVar accu_var,
                                             AccuInit accu_init,
                                             LoopCondition loop_condition,
                                             LoopStep loop_step, Result result);

  template <typename IterVar, typename IterVar2, typename IterRange,
            typename AccuVar, typename AccuInit, typename LoopCondition,
            typename LoopStep, typename Result,
            typename = std::enable_if_t<IsStringLike<IterVar>::value>,
            typename = std::enable_if_t<IsStringLike<IterVar2>::value>,
            typename = std::enable_if_t<IsExprLike<IterRange>::value>,
            typename = std::enable_if_t<IsStringLike<AccuVar>::value>,
            typename = std::enable_if_t<IsExprLike<AccuInit>::value>,
            typename = std::enable_if_t<IsExprLike<LoopStep>::value>,
            typename = std::enable_if_t<IsExprLike<LoopCondition>::value>,
            typename = std::enable_if_t<IsExprLike<Result>::value>>
  ABSL_MUST_USE_RESULT Expr NewComprehension(
      IterVar iter_var, IterVar2 iter_var2, IterRange iter_range,
      AccuVar accu_var, AccuInit accu_init, LoopCondition loop_condition,
      LoopStep loop_step, Result result);

  // Creates a `cel.@block([bindings...], expr)` call expression.
  ABSL_MUST_USE_RESULT Expr NewBlock(std::vector<ListExprElement> bindings,
                                     Expr expr);

  // Creates an `@index<N>` identifier expression referencing a `cel.@block`
  // slot.
  ABSL_MUST_USE_RESULT Expr NewBlockIndexIdent(size_t index);

 protected:
  ABSL_MUST_USE_RESULT ExprId NextId();

  ABSL_MUST_USE_RESULT ExprId CopyId(ExprId id);

  ABSL_MUST_USE_RESULT ExprId CopyId(const Expr& expr);

  using ExprFactory::AccuVarName;
  using ExprFactory::NewAccuIdent;
  using ExprFactory::NewBoolConst;
  using ExprFactory::NewBytesConst;
  using ExprFactory::NewCall;
  using ExprFactory::NewComprehension;
  using ExprFactory::NewConst;
  using ExprFactory::NewDoubleConst;
  using ExprFactory::NewIdent;
  using ExprFactory::NewIntConst;
  using ExprFactory::NewList;
  using ExprFactory::NewMap;
  using ExprFactory::NewMapEntry;
  using ExprFactory::NewMemberCall;
  using ExprFactory::NewNullConst;
  using ExprFactory::NewPresenceTest;
  using ExprFactory::NewSelect;
  using ExprFactory::NewStringConst;
  using ExprFactory::NewStruct;
  using ExprFactory::NewStructField;
  using ExprFactory::NewUintConst;
  using ExprFactory::NewUnspecified;

 private:
  Ast ast_;
  absl::flat_hash_map<ExprId, ExprId> renumbers_;

  ExprId next_id_ = 1;
  int max_ast_node_count_ = 0;
  int allocated_node_count_ = 0;
  bool id_overflow_ = false;
  bool node_budget_exceeded_ = false;
};

// Implementation details.

template <typename Name, typename>
Expr OptimizerExprFactory::NewIdent(Name name) {
  return NewIdent(NextId(), std::move(name));
}

template <typename Operand, typename Field, typename, typename>
Expr OptimizerExprFactory::NewSelect(Operand operand, Field field) {
  return NewSelect(NextId(), std::move(operand), std::move(field));
}

template <typename Operand, typename Field, typename, typename>
Expr OptimizerExprFactory::NewPresenceTest(Operand operand, Field field) {
  return NewPresenceTest(NextId(), std::move(operand), std::move(field));
}

template <typename Function, typename... Args, typename, typename>
Expr OptimizerExprFactory::NewCall(Function function, Args&&... args) {
  std::vector<Expr> array;
  array.reserve(sizeof...(Args));
  (array.push_back(std::forward<Args>(args)), ...);
  return NewCall(NextId(), std::move(function), std::move(array));
}

template <typename Function, typename Args, typename, typename>
Expr OptimizerExprFactory::NewCall(Function function, Args args) {
  return NewCall(NextId(), std::move(function), std::move(args));
}

template <typename Function, typename Target, typename... Args, typename,
          typename, typename>
Expr OptimizerExprFactory::NewMemberCall(Function function, Target target,
                                         Args&&... args) {
  std::vector<Expr> array;
  array.reserve(sizeof...(Args));
  (array.push_back(std::forward<Args>(args)), ...);
  return NewMemberCall(NextId(), std::move(function), std::move(target),
                       std::move(array));
}

template <typename Function, typename Target, typename Args, typename, typename,
          typename>
Expr OptimizerExprFactory::NewMemberCall(Function function, Target target,
                                         Args args) {
  return NewMemberCall(NextId(), std::move(function), std::move(target),
                       std::move(args));
}

template <typename... Elements, typename>
Expr OptimizerExprFactory::NewList(Elements&&... elements) {
  std::vector<ListExprElement> array;
  array.reserve(sizeof...(Elements));
  (array.push_back(std::forward<Elements>(elements)), ...);
  return NewList(NextId(), std::move(array));
}

template <typename Elements, typename>
Expr OptimizerExprFactory::NewList(Elements elements) {
  return NewList(NextId(), std::move(elements));
}

template <typename Name, typename Value, typename, typename>
StructExprField OptimizerExprFactory::NewStructField(Name name, Value value,
                                                     bool optional) {
  return NewStructField(NextId(), std::move(name), std::move(value), optional);
}

template <typename Name, typename... Fields, typename, typename>
Expr OptimizerExprFactory::NewStruct(Name name, Fields&&... fields) {
  std::vector<StructExprField> array;
  array.reserve(sizeof...(Fields));
  (array.push_back(std::forward<Fields>(fields)), ...);
  return NewStruct(NextId(), std::move(name), std::move(array));
}

template <typename Name, typename Fields, typename, typename>
Expr OptimizerExprFactory::NewStruct(Name name, Fields fields) {
  return NewStruct(NextId(), std::move(name), std::move(fields));
}

template <typename Key, typename Value, typename, typename>
MapExprEntry OptimizerExprFactory::NewMapEntry(Key key, Value value,
                                               bool optional) {
  return NewMapEntry(NextId(), std::move(key), std::move(value), optional);
}

template <typename... Entries, typename>
Expr OptimizerExprFactory::NewMap(Entries&&... entries) {
  std::vector<MapExprEntry> array;
  array.reserve(sizeof...(Entries));
  (array.push_back(std::forward<Entries>(entries)), ...);
  return NewMap(NextId(), std::move(array));
}

template <typename Entries, typename>
Expr OptimizerExprFactory::NewMap(Entries entries) {
  return NewMap(NextId(), std::move(entries));
}

template <typename IterVar, typename IterRange, typename AccuVar,
          typename AccuInit, typename LoopCondition, typename LoopStep,
          typename Result, typename, typename, typename, typename, typename,
          typename, typename>
Expr OptimizerExprFactory::NewComprehension(IterVar iter_var,
                                            IterRange iter_range,
                                            AccuVar accu_var,
                                            AccuInit accu_init,
                                            LoopCondition loop_condition,
                                            LoopStep loop_step, Result result) {
  return NewComprehension(NextId(), std::move(iter_var), std::move(iter_range),
                          std::move(accu_var), std::move(accu_init),
                          std::move(loop_condition), std::move(loop_step),
                          std::move(result));
}

template <typename IterVar, typename IterVar2, typename IterRange,
          typename AccuVar, typename AccuInit, typename LoopCondition,
          typename LoopStep, typename Result, typename, typename, typename,
          typename, typename, typename, typename, typename>
Expr OptimizerExprFactory::NewComprehension(
    IterVar iter_var, IterVar2 iter_var2, IterRange iter_range,
    AccuVar accu_var, AccuInit accu_init, LoopCondition loop_condition,
    LoopStep loop_step, Result result) {
  return NewComprehension(NextId(), std::move(iter_var), std::move(iter_var2),
                          std::move(iter_range), std::move(accu_var),
                          std::move(accu_init), std::move(loop_condition),
                          std::move(loop_step), std::move(result));
}

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_EXPR_FACTORY_H_
