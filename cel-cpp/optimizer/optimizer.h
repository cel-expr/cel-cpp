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

#ifndef THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_H_
#define THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_H_

#include <memory>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/status/statusor.h"
#include "cel-cpp/checker/type_checker.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/optimizer/ast_optimizer.h"
#include "cel-cpp/optimizer/optimizer_issue.h"
#include "cel-cpp/optimizer/optimizer_options.h"
#include "google/protobuf/descriptor.h"

namespace cel {

class Optimizer;

// Builder for configuring and instantiating an `Optimizer` pipeline.
class OptimizerBuilder final {
 public:
  // Constructs from a `TypeCheckerBuilder`, taking ownership of building the
  // initial `TypeChecker`.
  explicit OptimizerBuilder(
      std::unique_ptr<TypeCheckerBuilder> checker_builder);

  // Constructs directly from an existing `TypeChecker` (e.g., from a
  // `Compiler`), avoiding an extra `TypeCheckerBuilder::Build()` call.
  //
  // Lifetime: `type_checker` must outlive the built `Optimizer` (and any
  // `Optimize()` calls made on it).
  explicit OptimizerBuilder(const TypeChecker& type_checker);

  // Appends an AST optimizer pass to the pipeline. Passes execute in the order
  // added.
  OptimizerBuilder& AddAstOptimizer(std::unique_ptr<AstOptimizer> optimizer);

  // Sets pipeline configuration options.
  OptimizerBuilder& SetOptions(OptimizerOptions options);

  // Builds the `Optimizer` instance. Consumes the builder's configured passes
  // and `TypeCheckerBuilder` (if any).
  absl::StatusOr<std::unique_ptr<Optimizer>> Build();

 private:
  std::unique_ptr<TypeCheckerBuilder> checker_builder_;
  const TypeChecker* absl_nullable base_type_checker_ = nullptr;
  std::vector<std::unique_ptr<AstOptimizer>> optimizers_;
  OptimizerOptions options_;
};

// Orchestrates sequential `AstOptimizer` passes with lazy environment
// expansion, inter-pass type re-checking, metadata cleanup, and invariant
// enforcement.
//
// The optimizer expects ASTs produced by the CEL parser and type checker. It is
// not hardened against maliciously constructed ASTs: the limits in
// `OptimizerOptions` bound the work and output growth of optimizer passes, but
// are not a defense against adversarial input. Callers handling untrusted ASTs
// must validate them before optimizing.
class Optimizer final {
 public:
  // Executes all configured optimization passes on the provided AST.
  //
  // Preconditions:
  // - `ast.is_checked()` must be true.
  // - If built via `OptimizerBuilder(const TypeChecker&)`, the referenced
  //   `TypeChecker` must still be alive.
  // - If `options.arena != nullptr`, `*options.arena` must outlive the call
  //   and must not be reset while it is running.
  //
  // Thread safety: calls must be externally synchronized for now, along with
  // any other use of the base `TypeChecker`.
  // TODO(b/597497730): Make concurrent calls safe. Rebuilding the type
  // checker for a pass that registers declarations writes to state shared with
  // the base `TypeChecker`.
  //
  // Limitations: if a pass registers variable or function declarations,
  // rebuilding the type checker currently drops `ProtoTypeMask` field
  // visibility restrictions configured on the base `TypeChecker`.
  // TODO(b/597498200): Preserve `ProtoTypeMask` restrictions across
  // `TypeChecker::ToBuilder()`.
  //
  // If `issues` is non-null, all `OptimizationIssue`s reported by passes are
  // appended to `*issues` (even if a pass fails or reports errors).
  absl::StatusOr<Ast> Optimize(
      Ast ast,
      std::vector<OptimizationIssue>* absl_nullable issues = nullptr) const;

 private:
  friend class OptimizerBuilder;

  Optimizer(std::unique_ptr<TypeChecker> owned_type_checker,
            const TypeChecker* absl_nonnull type_checker,
            const google::protobuf::DescriptorPool* absl_nullable descriptor_pool,
            std::vector<std::unique_ptr<AstOptimizer>> optimizers,
            OptimizerOptions options);

  std::unique_ptr<TypeChecker> owned_type_checker_;
  // TODO(b/592304209): Consider making TypeChecker optional (still recommended)
  // to ease migrating legacy proto-AST utilities.
  const TypeChecker* absl_nonnull type_checker_;
  const google::protobuf::DescriptorPool* absl_nullable descriptor_pool_;
  std::vector<std::unique_ptr<AstOptimizer>> optimizers_;
  OptimizerOptions options_;
};

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_H_
