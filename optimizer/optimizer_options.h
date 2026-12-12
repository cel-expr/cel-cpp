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

#ifndef THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_OPTIONS_H_
#define THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_OPTIONS_H_

#include "absl/base/nullability.h"
#include "google/protobuf/arena.h"

namespace cel {

// Configuration options for the `Optimizer` pipeline.
struct OptimizerOptions {
  // Maximum permissible AST depth during mutation (`0` disables the limit).
  int max_ast_depth = 1000;

  // Maximum total AST node count permitted during expansion passes (`0`
  // disables the limit).
  int max_ast_node_count = 100000;

  // Maximum iteration limit for fixed-point rewriting loops.
  int max_iteration_count = 500;

  // If true, expression IDs, bounds, and macro call consistency are asserted
  // after each pass.
  bool verify_ast_invariants = true;

  // If true, `Optimizer::Optimize` runs `AstMutator::RenumberIdsConsecutively`
  // once at the end of the pipeline after all passes complete.
  bool normalize_expr_ids = true;

  // Optional Protobuf arena pointer used during inter-pass re-checking and
  // evaluation passes. If null, `Optimizer::Optimize` allocates a
  // pipeline-scoped arena per call.
  //
  // Lifetime & thread safety: If non-null, `*arena` is safe for concurrent
  // `Optimize()` calls (multiple threads may allocate concurrently); callers
  // must ensure `*arena` outlives all in-flight `Optimize()` calls and is not
  // destroyed or reset concurrently.
  google::protobuf::Arena* absl_nullable arena = nullptr;
};

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_OPTIONS_H_
