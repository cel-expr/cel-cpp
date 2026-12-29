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

#include "cel-cpp/optimizer/optimizer.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/memory/memory.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "cel-cpp/checker/type_checker.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/optimizer/ast_mutator.h"
#include "cel-cpp/optimizer/ast_optimizer.h"
#include "cel-cpp/optimizer/optimizer_context.h"
#include "cel-cpp/optimizer/optimizer_expr_factory.h"
#include "cel-cpp/optimizer/optimizer_issue.h"
#include "cel-cpp/optimizer/optimizer_options.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"

namespace cel {

OptimizerBuilder::OptimizerBuilder(
    std::unique_ptr<TypeCheckerBuilder> checker_builder)
    : checker_builder_(std::move(checker_builder)) {}

OptimizerBuilder::OptimizerBuilder(const TypeChecker& type_checker)
    : base_type_checker_(&type_checker) {}

OptimizerBuilder& OptimizerBuilder::AddAstOptimizer(
    std::unique_ptr<AstOptimizer> optimizer) {
  optimizers_.push_back(std::move(optimizer));
  return *this;
}

OptimizerBuilder& OptimizerBuilder::SetOptions(OptimizerOptions options) {
  options_ = options;
  return *this;
}

absl::StatusOr<std::unique_ptr<Optimizer>> OptimizerBuilder::Build() {
  if (options_.max_ast_depth < 0) {
    return absl::InvalidArgumentError("max_ast_depth must be non-negative");
  }
  if (options_.max_ast_node_count < 0) {
    return absl::InvalidArgumentError(
        "max_ast_node_count must be non-negative");
  }
  for (const std::unique_ptr<AstOptimizer>& opt : optimizers_) {
    if (opt == nullptr) {
      return absl::InvalidArgumentError("AstOptimizer pass must not be null");
    }
  }

  if (checker_builder_ != nullptr) {
    const google::protobuf::DescriptorPool* descriptor_pool =
        checker_builder_->descriptor_pool();
    CEL_ASSIGN_OR_RETURN(std::unique_ptr<TypeChecker> owned_checker,
                         checker_builder_->Build());
    const TypeChecker* checker_ptr = owned_checker.get();
    checker_builder_.reset();
    return absl::WrapUnique(new Optimizer(std::move(owned_checker), checker_ptr,
                                          descriptor_pool,
                                          std::move(optimizers_), options_));
  }

  if (base_type_checker_ != nullptr) {
    const TypeChecker* checker_ptr = base_type_checker_;
    base_type_checker_ = nullptr;
    const google::protobuf::DescriptorPool* descriptor_pool =
        checker_ptr->ToBuilder()->descriptor_pool();
    return absl::WrapUnique(new Optimizer(nullptr, checker_ptr, descriptor_pool,
                                          std::move(optimizers_), options_));
  }

  return absl::InvalidArgumentError(
      "OptimizerBuilder requires a TypeChecker or TypeCheckerBuilder");
}

Optimizer::Optimizer(
    std::unique_ptr<TypeChecker> owned_type_checker,
    const TypeChecker* absl_nonnull type_checker,
    const google::protobuf::DescriptorPool* absl_nullable descriptor_pool,
    std::vector<std::unique_ptr<AstOptimizer>> optimizers,
    OptimizerOptions options)
    : owned_type_checker_(std::move(owned_type_checker)),
      type_checker_(type_checker),
      descriptor_pool_(descriptor_pool),
      optimizers_(std::move(optimizers)),
      options_(options) {}

absl::StatusOr<Ast> Optimizer::Optimize(
    Ast ast, std::vector<OptimizationIssue>* absl_nullable issues) const {
  if (!ast.is_checked()) {
    return absl::InvalidArgumentError(
        "AST must be type-checked prior to optimization");
  }

  // Declared before `extended_checker` so fallback arena-backed Types inside
  // added VariableDecl / FunctionDecls outlive the TypeChecker.
  std::optional<google::protobuf::Arena> fallback_arena;
  google::protobuf::Arena* absl_nonnull arena =
      options_.arena != nullptr ? options_.arena : &fallback_arena.emplace();

  const TypeChecker* active_checker = type_checker_;
  std::unique_ptr<TypeChecker> extended_checker;
  Ast current_ast = std::move(ast);
  AstMutator mutator(options_.max_ast_depth, options_.max_ast_node_count);

  for (const std::unique_ptr<AstOptimizer>& opt_pass : optimizers_) {
    OptimizerExprFactory expr_factory(std::move(current_ast),
                                      options_.max_ast_node_count);
    OptimizerContext context(*active_checker, expr_factory, options_, arena,
                             descriptor_pool_);

    absl::Status pass_status =
        opt_pass->Optimize(context, expr_factory.mutable_ast());

    const bool pass_has_errors = context.has_errors();
    if (issues != nullptr) {
      for (OptimizationIssue& iss : context.ReleaseIssues()) {
        issues->push_back(std::move(iss));
      }
    }

    CEL_RETURN_IF_ERROR(pass_status);

    if (pass_has_errors) {
      return absl::InvalidArgumentError(absl::StrCat(
          "Pass '", opt_pass->name(), "' reported optimization errors"));
    }

    if (expr_factory.id_overflow()) {
      return absl::ResourceExhaustedError(absl::StrCat(
          "Pass '", opt_pass->name(), "' exceeded maximum ExprId limit"));
    }
    if (expr_factory.node_budget_exceeded()) {
      return absl::ResourceExhaustedError(absl::StrCat(
          "Pass '", opt_pass->name(), "' exceeded max_ast_node_count (",
          options_.max_ast_node_count, ")"));
    }

    // `expr_factory` must not be used past this point.
    current_ast = std::move(expr_factory.mutable_ast());

    AstMutator::CleanupOrphanedMetadata(current_ast);

    // Validated before re-checking: the type checker does not change IDs or
    // AST structure, and would otherwise run on an invalid AST.
    if (options_.verify_ast_invariants) {
      CEL_RETURN_IF_ERROR(mutator.ValidateAstInvariants(current_ast));
    }

    for (const ExtensionSpec& ext : context.required_extensions()) {
      current_ast.mutable_source_info().mutable_extensions().push_back(ext);
    }
    AstMutator::DeduplicateExtensions(
        current_ast.mutable_source_info().mutable_extensions());

    if (context.has_environment_updates()) {
      // TODO(b/597497730): Rebuilding the checker is not safe for concurrent
      // `Optimize()` calls: `ToBuilder()` shares the checker's
      // `DescriptorPoolTypeIntrospector`, and `Build()` writes to it
      // (`set_use_json_name`). Make the introspector copy-on-write.
      // TODO(b/597498200): Rebuilding the checker also drops `ProtoTypeMask`
      // field visibility restrictions: `Build()` replaces the mask registry
      // with one built from the new (empty) config. Make the field mask table
      // part of the default type provider.
      std::unique_ptr<TypeCheckerBuilder> builder = active_checker->ToBuilder();
      for (const VariableDecl& decl : context.new_variable_decls()) {
        CEL_RETURN_IF_ERROR(builder->AddOrReplaceVariable(decl));
      }
      for (const FunctionDecl& decl : context.new_function_decls()) {
        CEL_RETURN_IF_ERROR(builder->MergeFunction(decl));
      }
      CEL_ASSIGN_OR_RETURN(extended_checker, builder->Build());
      active_checker = extended_checker.get();
    }

    CEL_ASSIGN_OR_RETURN(
        ValidationResult validation_result,
        active_checker->Check(std::make_unique<Ast>(std::move(current_ast)),
                              arena));
    if (!validation_result.IsValid()) {
      return absl::InternalError(absl::StrCat(
          "Optimized AST failed type-check after pass '", opt_pass->name(),
          "': ", validation_result.FormatError()));
    }

    CEL_ASSIGN_OR_RETURN(std::unique_ptr<Ast> rechecked_ast,
                         validation_result.ReleaseAst());
    current_ast = std::move(*rechecked_ast);

    // Deduplicate extensions (e.g., TypeCheckerImpl::CheckImpl pushes
    // "json_name" on every Check() when use_json_field_names is true).
    AstMutator::DeduplicateExtensions(
        current_ast.mutable_source_info().mutable_extensions());
  }

  if (options_.normalize_expr_ids) {
    CEL_RETURN_IF_ERROR(mutator.RenumberIdsConsecutively(current_ast));
  }

  return current_ast;
}

}  // namespace cel
