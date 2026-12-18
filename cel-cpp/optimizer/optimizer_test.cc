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

#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/checker/type_checker.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/ast_proto.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/source.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/compiler/compiler_factory.h"
#include "cel-cpp/compiler/standard_library.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/internal/testing_descriptor_pool.h"
#include "cel-cpp/optimizer/ast_optimizer.h"
#include "cel-cpp/optimizer/optimizer_context.h"
#include "cel-cpp/optimizer/optimizer_expr_factory.h"
#include "cel-cpp/optimizer/optimizer_issue.h"
#include "cel-cpp/optimizer/optimizer_options.h"
#include "cel-cpp/tools/cel_unparser.h"
#include "google/protobuf/arena.h"

namespace cel {
namespace {

using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::testing::HasSubstr;
using ::testing::SizeIs;

absl::StatusOr<std::unique_ptr<Compiler>> CreateTestCompiler(
    bool use_json_field_names = false) {
  CompilerOptions opts;
  opts.parser_options.add_macro_calls = true;
  opts.checker_options.use_json_field_names = use_json_field_names;
  CEL_ASSIGN_OR_RETURN(
      std::unique_ptr<CompilerBuilder> builder,
      NewCompilerBuilder(internal::GetSharedTestingDescriptorPool(), opts));
  CEL_RETURN_IF_ERROR(builder->AddLibrary(StandardCompilerLibrary()));
  CEL_RETURN_IF_ERROR(builder->GetCheckerBuilder().AddVariable(
      MakeVariableDecl("x", IntType())));
  return builder->Build();
}

absl::StatusOr<Ast> CompileExpr(const Compiler& compiler,
                                absl::string_view expr_text) {
  CEL_ASSIGN_OR_RETURN(ValidationResult result, compiler.Compile(expr_text));
  if (!result.IsValid()) {
    return absl::InvalidArgumentError(result.FormatError());
  }
  CEL_ASSIGN_OR_RETURN(std::unique_ptr<Ast> ast, result.ReleaseAst());
  return std::move(*ast);
}

absl::StatusOr<std::string> UnparseAst(const Ast& ast) {
  cel::expr::ParsedExpr parsed;
  CEL_RETURN_IF_ERROR(AstToParsedExpr(ast, &parsed));
  return google::api::expr::Unparse(parsed);
}

// Pass that adds an arena-backed ListType variable, idempotently merges a
// helper function, registers an extension, and rewrites the root to call it.
class EnvExtendingPass final : public AstOptimizer {
 public:
  absl::string_view name() const override { return "EnvExtendingPass"; }

  absl::Status Optimize(OptimizerContext& context, Ast& ast) const override {
    EXPECT_NE(context.descriptor_pool(), nullptr);
    ListType list_type(context.arena(), IntType());
    context.AddOrReplaceVariable(MakeVariableDecl("synth_list", list_type));

    CEL_ASSIGN_OR_RETURN(
        FunctionDecl fn,
        MakeFunctionDecl("synth_len", MakeOverloadDecl("synth_len_list",
                                                       IntType(), list_type)));
    context.MergeFunction(std::move(fn));
    context.EnsureExtension(ExtensionSpec(
        "synth_ext", std::make_unique<ExtensionSpec::Version>(1, 0),
        {ExtensionSpec::Component::kRuntime}));

    OptimizerExprFactory& factory = context.expr_factory();
    ast.mutable_root_expr() =
        factory.NewCall("synth_len", factory.NewIdent("synth_list"));
    return absl::OkStatus();
  }
};

// Second pass that re-merges the same function idempotently, emits a warning,
// and wraps the root expression in `root + 1`.
class IdempotentSecondPass final : public AstOptimizer {
 public:
  absl::string_view name() const override { return "IdempotentSecondPass"; }

  absl::Status Optimize(OptimizerContext& context, Ast& ast) const override {
    ListType list_type(context.arena(), IntType());
    CEL_ASSIGN_OR_RETURN(
        FunctionDecl fn,
        MakeFunctionDecl("synth_len", MakeOverloadDecl("synth_len_list",
                                                       IntType(), list_type)));
    context.MergeFunction(std::move(fn));
    context.EnsureExtension(ExtensionSpec(
        "synth_ext", std::make_unique<ExtensionSpec::Version>(1, 0),
        {ExtensionSpec::Component::kRuntime}));
    context.ReportWarning(SourceLocation{1, 0}, "non-fatal warning",
                          ast.root_expr().id());

    OptimizerExprFactory& factory = context.expr_factory();
    ast.mutable_root_expr() = factory.NewCall(
        "_+_", std::move(ast.mutable_root_expr()), factory.NewIntConst(1));
    return absl::OkStatus();
  }
};

class NoOpPass final : public AstOptimizer {
 public:
  absl::string_view name() const override { return "NoOpPass"; }
  absl::Status Optimize(OptimizerContext&, Ast&) const override {
    return absl::OkStatus();
  }
};

class ReportErrorAtPass final : public AstOptimizer {
 public:
  absl::string_view name() const override { return "ReportErrorAtPass"; }
  absl::Status Optimize(OptimizerContext& context, Ast& ast) const override {
    context.ReportErrorAt(ast, ast.root_expr().id(), "cannot optimize node");
    return absl::OkStatus();
  }
};

class FatalWithIssuePass final : public AstOptimizer {
 public:
  absl::string_view name() const override { return "FatalWithIssuePass"; }
  absl::Status Optimize(OptimizerContext& context, Ast& ast) const override {
    context.ReportWarning(SourceLocation{1, 0}, "before fatal",
                          ast.root_expr().id());
    return absl::AbortedError("fatal failure");
  }
};

class IllTypedPass final : public AstOptimizer {
 public:
  absl::string_view name() const override { return "IllTypedPass"; }
  absl::Status Optimize(OptimizerContext& context, Ast& ast) const override {
    OptimizerExprFactory& factory = context.expr_factory();
    ast.mutable_root_expr() = factory.NewCall("_+_", factory.NewIntConst(1),
                                              factory.NewStringConst("bad"));
    return absl::OkStatus();
  }
};

class BudgetExhaustingPass final : public AstOptimizer {
 public:
  absl::string_view name() const override { return "BudgetExhaustingPass"; }
  absl::Status Optimize(OptimizerContext& context, Ast&) const override {
    OptimizerExprFactory& factory = context.expr_factory();
    for (int i = 0; i < 10; ++i) {
      (void)factory.NewIntConst(i);
    }
    return absl::OkStatus();
  }
};

TEST(OptimizationIssueTest, ToDisplayString) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Source> source,
                       NewSource("x + 1", "test.cel"));
  OptimizationIssue issue = OptimizationIssue::CreateWarning(
      SourceLocation{1, 2}, "example warning", /*expr_id=*/3, /*position=*/2);
  EXPECT_EQ(issue.severity(), OptimizationIssue::Severity::kWarning);
  EXPECT_EQ(issue.expr_id(), 3);
  EXPECT_EQ(issue.position(), 2);
  EXPECT_THAT(issue.ToDisplayString(*source),
              HasSubstr("WARNING: test.cel:1:3: example warning"));
  EXPECT_EQ(issue.ToDisplayString(nullptr), "WARNING: :1:3: example warning");
}

TEST(OptimizerTest, BuilderValidation) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  EXPECT_THAT(OptimizerBuilder(compiler->GetTypeChecker())
                  .AddAstOptimizer(nullptr)
                  .Build(),
              StatusIs(absl::StatusCode::kInvalidArgument));

  OptimizerOptions bad_opts;
  bad_opts.max_ast_depth = -1;
  EXPECT_THAT(
      OptimizerBuilder(compiler->GetTypeChecker()).SetOptions(bad_opts).Build(),
      StatusIs(absl::StatusCode::kInvalidArgument));

  bad_opts = OptimizerOptions{};
  bad_opts.max_ast_node_count = -1;
  EXPECT_THAT(
      OptimizerBuilder(compiler->GetTypeChecker()).SetOptions(bad_opts).Build(),
      StatusIs(absl::StatusCode::kInvalidArgument));

  // Calling Build() a second time on a consumed builder must fail.
  OptimizerBuilder ref_builder(compiler->GetTypeChecker());
  EXPECT_THAT(ref_builder.Build(), absl_testing::IsOk());
  EXPECT_THAT(ref_builder.Build(),
              StatusIs(absl::StatusCode::kInvalidArgument));

  OptimizerBuilder owned_builder(compiler->GetTypeChecker().ToBuilder());
  EXPECT_THAT(owned_builder.Build(), absl_testing::IsOk());
  EXPECT_THAT(owned_builder.Build(),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST(OptimizerTest, RejectsUncheckedAst) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Optimizer> optimizer,
                       OptimizerBuilder(compiler->GetTypeChecker()).Build());
  Ast unchecked_ast;
  EXPECT_THAT(optimizer->Optimize(std::move(unchecked_ast)),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST(OptimizerTest, MultiPassEnvExtensionIdempotentMergeAndArenaLifetime) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(Ast input_ast, CompileExpr(*compiler, "x + 1"));

  // Build from TypeCheckerBuilder (owning path).
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<Optimizer> optimizer,
      OptimizerBuilder(compiler->GetTypeChecker().ToBuilder())
          .AddAstOptimizer(std::make_unique<EnvExtendingPass>())
          .AddAstOptimizer(std::make_unique<IdempotentSecondPass>())
          .Build());

  std::vector<OptimizationIssue> issues;
  // Pass lvalue Ast by value to verify caller AST is preserved.
  ASSERT_OK_AND_ASSIGN(Ast optimized, optimizer->Optimize(input_ast, &issues));
  EXPECT_THAT(UnparseAst(input_ast), IsOkAndHolds("x + 1"));
  EXPECT_TRUE(optimized.is_checked());
  EXPECT_THAT(UnparseAst(optimized), IsOkAndHolds("synth_len(synth_list) + 1"));
  EXPECT_EQ(optimized.GetReturnType(), TypeSpec(PrimitiveType::kInt64));
  EXPECT_EQ(optimized.root_expr().id(), 1);
  ASSERT_THAT(optimized.source_info().extensions(), SizeIs(1));
  EXPECT_EQ(optimized.source_info().extensions()[0].id(), "synth_ext");
  ASSERT_THAT(issues, SizeIs(1));
  EXPECT_EQ(issues[0].severity(), OptimizationIssue::Severity::kWarning);
  EXPECT_EQ(issues[0].message(), "non-fatal warning");
}

TEST(OptimizerTest, DeduplicatesJsonNameExtensionAcrossPasses) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler(/*use_json_field_names=*/true));
  ASSERT_OK_AND_ASSIGN(Ast ast, CompileExpr(*compiler, "x + 1"));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Optimizer> optimizer,
                       OptimizerBuilder(compiler->GetTypeChecker())
                           .AddAstOptimizer(std::make_unique<NoOpPass>())
                           .AddAstOptimizer(std::make_unique<NoOpPass>())
                           .Build());

  ASSERT_OK_AND_ASSIGN(Ast optimized, optimizer->Optimize(std::move(ast)));
  int json_name_count = 0;
  for (const ExtensionSpec& ext : optimized.source_info().extensions()) {
    if (ext.id() == "json_name") {
      ++json_name_count;
    }
  }
  EXPECT_EQ(json_name_count, 1);
}

TEST(OptimizerTest, IssueExportOnErrorAndFatalPass) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(Ast ast, CompileExpr(*compiler, "x + 1"));

  // Pass reporting an error via ReportErrorAt.
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<Optimizer> error_opt,
      OptimizerBuilder(compiler->GetTypeChecker())
          .AddAstOptimizer(std::make_unique<ReportErrorAtPass>())
          .Build());
  std::vector<OptimizationIssue> issues;
  EXPECT_THAT(error_opt->Optimize(ast, &issues),
              StatusIs(absl::StatusCode::kInvalidArgument));
  ASSERT_THAT(issues, SizeIs(1));
  EXPECT_EQ(issues[0].severity(), OptimizationIssue::Severity::kError);
  EXPECT_EQ(issues[0].expr_id(), ast.root_expr().id());
  EXPECT_TRUE(issues[0].position().has_value());

  // Pass returning fatal status still exports accumulated issues.
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<Optimizer> fatal_opt,
      OptimizerBuilder(compiler->GetTypeChecker())
          .AddAstOptimizer(std::make_unique<FatalWithIssuePass>())
          .Build());
  issues.clear();
  EXPECT_THAT(fatal_opt->Optimize(ast, &issues),
              StatusIs(absl::StatusCode::kAborted));
  ASSERT_THAT(issues, SizeIs(1));
  EXPECT_EQ(issues[0].message(), "before fatal");
}

TEST(OptimizerTest, IllTypedOutputAndResourceBounds) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(Ast ast, CompileExpr(*compiler, "x + 1"));

  // Ill-typed AST after pass -> InternalError containing type-check error.
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Optimizer> ill_typed_opt,
                       OptimizerBuilder(compiler->GetTypeChecker())
                           .AddAstOptimizer(std::make_unique<IllTypedPass>())
                           .Build());
  EXPECT_THAT(
      ill_typed_opt->Optimize(ast),
      StatusIs(absl::StatusCode::kInternal, HasSubstr("failed type-check")));

  // Node budget exceeded -> ResourceExhaustedError.
  OptimizerOptions budget_opts;
  budget_opts.max_ast_node_count = 3;
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<Optimizer> budget_opt,
      OptimizerBuilder(compiler->GetTypeChecker())
          .SetOptions(budget_opts)
          .AddAstOptimizer(std::make_unique<BudgetExhaustingPass>())
          .Build());
  EXPECT_THAT(budget_opt->Optimize(ast),
              StatusIs(absl::StatusCode::kResourceExhausted));

  // ID overflow -> ResourceExhaustedError.
  Ast near_max_ast = ast;
  near_max_ast.mutable_source_info()
      .mutable_positions()[std::numeric_limits<ExprId>::max()] = 0;
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Optimizer> noop_opt,
                       OptimizerBuilder(compiler->GetTypeChecker())
                           .AddAstOptimizer(std::make_unique<NoOpPass>())
                           .Build());
  EXPECT_THAT(noop_opt->Optimize(std::move(near_max_ast)),
              StatusIs(absl::StatusCode::kResourceExhausted));
}

TEST(OptimizerTest, NormalizeExprIdsOption) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(Ast ast, CompileExpr(*compiler, "x + 1"));
  // Seed a large gap in positions so newly minted IDs are non-consecutive.
  ast.mutable_source_info().mutable_positions()[50] = 0;

  OptimizerOptions no_norm_opts;
  no_norm_opts.normalize_expr_ids = false;
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<Optimizer> no_norm_opt,
      OptimizerBuilder(compiler->GetTypeChecker())
          .SetOptions(no_norm_opts)
          .AddAstOptimizer(std::make_unique<EnvExtendingPass>())
          .Build());
  ASSERT_OK_AND_ASSIGN(Ast unnormalized, no_norm_opt->Optimize(ast));
  EXPECT_GT(unnormalized.root_expr().id(), 50);
  EXPECT_FALSE(unnormalized.source_info().positions().contains(50));

  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<Optimizer> norm_opt,
      OptimizerBuilder(compiler->GetTypeChecker())
          .AddAstOptimizer(std::make_unique<EnvExtendingPass>())
          .Build());
  ASSERT_OK_AND_ASSIGN(Ast normalized, norm_opt->Optimize(ast));
  EXPECT_EQ(normalized.root_expr().id(), 1);
}

class AstIdentityRecordingPass final : public AstOptimizer {
 public:
  explicit AstIdentityRecordingPass(bool* same_ast) : same_ast_(same_ast) {}

  absl::string_view name() const override { return "AstIdentityRecordingPass"; }
  absl::Status Optimize(OptimizerContext& context, Ast& ast) const override {
    *same_ast_ = &context.expr_factory().mutable_ast() == &ast;
    return absl::OkStatus();
  }

 private:
  bool* same_ast_;
};

TEST(OptimizerTest, PassAstIsExprFactoryAst) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(Ast ast, CompileExpr(*compiler, "x + 1"));

  bool same_ast = false;
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<Optimizer> optimizer,
      OptimizerBuilder(compiler->GetTypeChecker())
          .AddAstOptimizer(
              std::make_unique<AstIdentityRecordingPass>(&same_ast))
          .Build());

  ASSERT_THAT(optimizer->Optimize(std::move(ast)), absl_testing::IsOk());
  EXPECT_TRUE(same_ast);
}

class DuplicateIdPass final : public AstOptimizer {
 public:
  absl::string_view name() const override { return "DuplicateIdPass"; }
  absl::Status Optimize(OptimizerContext& context, Ast& ast) const override {
    OptimizerExprFactory& factory = context.expr_factory();
    Expr dup =
        factory.NewCall("_+_", factory.NewIntConst(1), factory.NewIntConst(2));
    dup.mutable_call_expr().mutable_args()[1].set_id(
        dup.call_expr().args()[0].id());
    ast.mutable_root_expr() = std::move(dup);
    return absl::OkStatus();
  }
};

TEST(OptimizerTest, CallerProvidedArenaAndInvariantViolation) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(Ast ast, CompileExpr(*compiler, "x + 1"));

  google::protobuf::Arena caller_arena;
  OptimizerOptions arena_opts;
  arena_opts.arena = &caller_arena;
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<Optimizer> arena_opt,
      OptimizerBuilder(compiler->GetTypeChecker())
          .SetOptions(arena_opts)
          .AddAstOptimizer(std::make_unique<EnvExtendingPass>())
          .Build());
  ASSERT_OK_AND_ASSIGN(Ast optimized, arena_opt->Optimize(ast));
  EXPECT_THAT(UnparseAst(optimized), IsOkAndHolds("synth_len(synth_list)"));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Optimizer> dup_id_opt,
                       OptimizerBuilder(compiler->GetTypeChecker())
                           .AddAstOptimizer(std::make_unique<DuplicateIdPass>())
                           .Build());
  EXPECT_THAT(dup_id_opt->Optimize(ast),
              StatusIs(absl::StatusCode::kFailedPrecondition));
}

}  // namespace
}  // namespace cel
