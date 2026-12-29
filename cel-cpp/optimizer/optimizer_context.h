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

#ifndef THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_CONTEXT_H_
#define THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_CONTEXT_H_

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/base/nullability.h"
#include "absl/types/span.h"
#include "cel-cpp/checker/type_checker.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/source.h"
#include "cel-cpp/optimizer/optimizer_expr_factory.h"
#include "cel-cpp/optimizer/optimizer_issue.h"
#include "cel-cpp/optimizer/optimizer_options.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"

namespace cel {

// Contextual services provided to an `AstOptimizer` during pass execution.
//
// Lifetime: All referenced objects (`type_checker`, `expr_factory`, `options`,
// `arena`, `descriptor_pool`) are owned by the enclosing `Optimizer::Optimize`
// call and outlive this `OptimizerContext`.
class OptimizerContext final {
 public:
  OptimizerContext(
      const TypeChecker& type_checker, OptimizerExprFactory& expr_factory,
      const OptimizerOptions& options, google::protobuf::Arena* absl_nonnull arena,
      const google::protobuf::DescriptorPool* absl_nullable descriptor_pool = nullptr)
      : type_checker_(type_checker),
        expr_factory_(expr_factory),
        options_(options),
        arena_(arena),
        descriptor_pool_(descriptor_pool) {}

  // The active type checker representing the current environment.
  const TypeChecker& type_checker() const { return type_checker_; }

  // Descriptor pool from the underlying type-checking environment, if any.
  const google::protobuf::DescriptorPool* absl_nullable descriptor_pool() const {
    return descriptor_pool_;
  }

  // Factory owning the pass's `Ast` (`expr_factory().mutable_ast()` is the
  // `Ast&` given to the pass) for generating new AST nodes,
  // copying/cloning subtrees with fresh IDs, recording node replacements, and
  // reconciling source metadata.
  OptimizerExprFactory& expr_factory() const { return expr_factory_; }

  const OptimizerOptions& options() const { return options_; }

  // Pipeline-scoped non-null arena outliving any `TypeChecker` rebuilt during
  // `Optimizer::Optimize`. Passes allocating compound `cel::Type` instances for
  // synthesized declarations must allocate them on this arena.
  google::protobuf::Arena* absl_nonnull arena() const { return arena_; }

  // Registers a new or updated variable declaration for subsequent inter-pass
  // type checking. Note: comprehension variables and `cel.@block` `@index<N>`
  // slots are scoped locally by `TypeCheckerImpl` and must not be registered
  // globally here.
  void AddOrReplaceVariable(VariableDecl decl) {
    new_variable_decls_.push_back(std::move(decl));
  }

  // Registers a function declaration to be idempotently merged into the
  // `TypeChecker` for subsequent passes (e.g., `cel.@block`, `cel.@attribute`).
  void MergeFunction(FunctionDecl decl) {
    new_function_decls_.push_back(std::move(decl));
  }

  // Registers a runtime/checker extension tag to attach (deduplicated by id)
  // to `SourceInfo::extensions()`.
  void EnsureExtension(ExtensionSpec extension) {
    required_extensions_.push_back(std::move(extension));
  }

  absl::Span<const VariableDecl> new_variable_decls() const {
    return new_variable_decls_;
  }
  absl::Span<const FunctionDecl> new_function_decls() const {
    return new_function_decls_;
  }
  absl::Span<const ExtensionSpec> required_extensions() const {
    return required_extensions_;
  }
  bool has_environment_updates() const {
    return !new_variable_decls_.empty() || !new_function_decls_.empty();
  }

  // Diagnostics from a pass are reported here; `OptimizerExprFactory` does not
  // collect issues. Reporting an error fails the `Optimizer::Optimize` call.
  void ReportIssue(OptimizationIssue issue) {
    issues_.push_back(std::move(issue));
  }

  void ReportIssue(OptimizationIssue::Severity severity,
                   SourceLocation location, std::string message,
                   ExprId expr_id = 0,
                   std::optional<SourcePosition> position = std::nullopt) {
    issues_.push_back(OptimizationIssue(severity, location, std::move(message),
                                        expr_id, position));
  }

  void ReportError(SourceLocation location, std::string message,
                   ExprId expr_id = 0,
                   std::optional<SourcePosition> position = std::nullopt) {
    ReportIssue(OptimizationIssue::CreateError(location, std::move(message),
                                               expr_id, position));
  }

  void ReportWarning(SourceLocation location, std::string message,
                     ExprId expr_id = 0,
                     std::optional<SourcePosition> position = std::nullopt) {
    ReportIssue(OptimizationIssue::CreateWarning(location, std::move(message),
                                                 expr_id, position));
  }

  // Reports an error at `expr_id`, resolving `SourceLocation` and raw
  // `SourcePosition` from `ast`.
  void ReportErrorAt(const Ast& ast, ExprId expr_id, std::string message) {
    SourceLocation loc = ast.ComputeSourceLocation(expr_id);
    std::optional<SourcePosition> pos;
    if (auto it = ast.source_info().positions().find(expr_id);
        it != ast.source_info().positions().end()) {
      pos = it->second;
    }
    ReportError(loc, std::move(message), expr_id, pos);
  }

  absl::Span<const OptimizationIssue> issues() const { return issues_; }
  bool has_issues() const { return !issues_.empty(); }
  bool has_errors() const {
    return absl::c_any_of(issues_, [](const OptimizationIssue& issue) {
      return issue.severity() == OptimizationIssue::Severity::kError;
    });
  }
  std::vector<OptimizationIssue> ReleaseIssues() { return std::move(issues_); }

 private:
  const TypeChecker& type_checker_;
  OptimizerExprFactory& expr_factory_;
  const OptimizerOptions& options_;
  google::protobuf::Arena* absl_nonnull arena_;
  const google::protobuf::DescriptorPool* absl_nullable descriptor_pool_;
  std::vector<VariableDecl> new_variable_decls_;
  std::vector<FunctionDecl> new_function_decls_;
  std::vector<ExtensionSpec> required_extensions_;
  std::vector<OptimizationIssue> issues_;
};

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_CONTEXT_H_
