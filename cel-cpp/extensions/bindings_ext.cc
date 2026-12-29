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

#include "cel-cpp/extensions/bindings_ext.h"

#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/types/optional.h"
#include "absl/types/span.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/parser/macro.h"
#include "cel-cpp/parser/macro_expr_factory.h"
#include "cel-cpp/parser/parser_interface.h"

namespace cel::extensions {

namespace {

static constexpr char kCelNamespace[] = "cel";
static constexpr char kBind[] = "bind";
static constexpr char kBlock[] = "cel.@block";
static constexpr char kBlockOverloadId[] = "cel_block_list";
static constexpr char kUnusedIterVar[] = "#unused";

bool IsTargetNamespace(const Expr& target) {
  return target.has_ident_expr() && target.ident_expr().name() == kCelNamespace;
}

inline absl::Status ConfigureParser(ParserBuilder& parser_builder) {
  for (const Macro& macro : bindings_macros()) {
    CEL_RETURN_IF_ERROR(parser_builder.AddMacro(macro));
  }
  return absl::OkStatus();
}

absl::Status ConfigureChecker(int version,
                              TypeCheckerBuilder& type_checker_builder) {
  if (version < 1) {
    return absl::OkStatus();
  }
  static Type kParam(TypeParamType("T"));
  CEL_ASSIGN_OR_RETURN(
      auto decl,
      MakeFunctionDecl(kBlock, MakeOverloadDecl(kBlockOverloadId, kParam,
                                                ListType(), kParam)));
  return type_checker_builder.AddFunction(std::move(decl));
}

}  // namespace

std::vector<Macro> bindings_macros() {
  absl::StatusOr<Macro> cel_bind = Macro::Receiver(
      kBind, 3,
      [](MacroExprFactory& factory, Expr& target,
         absl::Span<Expr> args) -> absl::optional<Expr> {
        if (!IsTargetNamespace(target)) {
          return std::nullopt;
        }
        if (!args[0].has_ident_expr()) {
          return factory.ReportErrorAt(
              args[0], "cel.bind() variable name must be a simple identifier");
        }
        auto var_name = args[0].ident_expr().name();
        return factory.NewComprehension(kUnusedIterVar, factory.NewList(),
                                        std::move(var_name), std::move(args[1]),
                                        factory.NewBoolConst(false),
                                        std::move(args[0]), std::move(args[2]));
      });
  return {*cel_bind};
}

CompilerLibrary BindingsCompilerLibrary(int version) {
  return CompilerLibrary(
      "cel.lib.ext.bindings", &ConfigureParser,
      [version](auto& b) { return ConfigureChecker(version, b); });
}

CheckerLibrary BindingsCheckerLibrary(int version) {
  return CheckerLibrary{"cel.lib.ext.bindings", [version](auto& b) {
                          return ConfigureChecker(version, b);
                        }};
}

ParserLibrary BindingsParserLibrary() {
  return ParserLibrary{"cel.lib.ext.bindings", &ConfigureParser};
}

}  // namespace cel::extensions
