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

#ifndef THIRD_PARTY_CEL_CPP_OPTIMIZER_AST_OPTIMIZER_H_
#define THIRD_PARTY_CEL_CPP_OPTIMIZER_AST_OPTIMIZER_H_

#include "absl/status/status.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/optimizer/optimizer_context.h"

namespace cel {

// Interface for a single static optimization pass over a type-checked CEL AST.
class AstOptimizer {
 public:
  virtual ~AstOptimizer() = default;

  // Human-readable identifier for this optimizer pass (e.g.,
  // "ConstantFolding").
  virtual absl::string_view name() const = 0;

  // Performs optimization in-place on the given type-checked `ast`.
  //
  // Passes construct new subtrees or record replacements using
  // `context.expr_factory()`, whose own AST is `ast`. Any new
  // variable/function declarations or required extensions are registered via
  // `context.AddOrReplaceVariable(...)`, `context.MergeFunction(...)`, and
  // `context.EnsureExtension(...)`.
  // Diagnostics and constraint errors are reported via
  // `context.ReportIssue(...)` or `context.ReportErrorAt(...)`.
  //
  // Returns a non-OK status only if an unrecoverable fatal error occurs.
  virtual absl::Status Optimize(OptimizerContext& context, Ast& ast) const = 0;
};

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_OPTIMIZER_AST_OPTIMIZER_H_
