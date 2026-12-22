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

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/ast_proto.h"
#include "cel-cpp/common/constant.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/navigable_ast.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/compiler/compiler_factory.h"
#include "cel-cpp/compiler/standard_library.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/internal/testing_descriptor_pool.h"
#include "cel-cpp/optimizer/optimizer_expr_factory.h"
#include "cel-cpp/tools/cel_unparser.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::testing::SizeIs;

absl::StatusOr<std::unique_ptr<Compiler>> CreateTestCompiler() {
  CompilerOptions opts;
  opts.parser_options.add_macro_calls = true;
  opts.parser_options.enable_optional_syntax = true;
  CEL_ASSIGN_OR_RETURN(
      std::unique_ptr<CompilerBuilder> builder,
      NewCompilerBuilder(internal::GetSharedTestingDescriptorPool(), opts));
  CEL_RETURN_IF_ERROR(builder->AddLibrary(StandardCompilerLibrary()));
  CEL_RETURN_IF_ERROR(builder->GetCheckerBuilder().AddVariable(
      MakeVariableDecl("x", IntType())));
  CEL_RETURN_IF_ERROR(builder->GetCheckerBuilder().AddVariable(
      MakeVariableDecl("y", IntType())));
  CEL_RETURN_IF_ERROR(builder->GetCheckerBuilder().AddVariable(
      MakeVariableDecl("z", BoolType())));
  CEL_RETURN_IF_ERROR(builder->GetCheckerBuilder().AddVariable(
      MakeVariableDecl("a", DynType())));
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

TEST(AstMutatorTest, HasComprehensionParent) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(Ast ast,
                       CompileExpr(*compiler, "z && [1].exists(x, x > 0)"));
  NavigableAst nav = NavigableAst::Build(ast.root_expr());

  EXPECT_FALSE(AstMutator::HasComprehensionParent(nav.Root()));
  for (const NavigableAstNode& node : nav.Root().DescendantsPreorder()) {
    if (node.node_kind() != NodeKind::kIdent) {
      continue;
    }
    absl::string_view name = node.expr()->ident_expr().name();
    if (name == "z") {
      EXPECT_FALSE(AstMutator::HasComprehensionParent(node));
    } else if (name == "x") {
      EXPECT_TRUE(AstMutator::HasComprehensionParent(node));
    }
  }
}

TEST(AstMutatorTest, IsBlockExprAndUnwrapEmptyRootBlock) {
  OptimizerExprFactory factory;
  Ast& ast = factory.mutable_ast();
  ast.mutable_root_expr() = factory.NewIdent("x");
  EXPECT_FALSE(AstMutator::IsBlockExpr(ast.root_expr()));
  // Same shape as a block, but a different function.
  EXPECT_FALSE(AstMutator::IsBlockExpr(
      factory.NewCall("foo", factory.NewList(), factory.NewIdent("x"))));
  // Block function, but the first argument is not a list.
  EXPECT_FALSE(AstMutator::IsBlockExpr(factory.NewCall(
      "cel.@block", factory.NewIdent("x"), factory.NewIdent("y"))));

  ast.mutable_root_expr() =
      factory.NewBlock({}, std::move(ast.mutable_root_expr()));
  ExprId block_id = ast.root_expr().id();
  ast.mutable_source_info().mutable_positions()[block_id] = 1;
  EXPECT_TRUE(AstMutator::IsBlockExpr(ast.root_expr()));

  AstMutator::UnwrapEmptyRootBlock(ast);
  EXPECT_FALSE(AstMutator::IsBlockExpr(ast.root_expr()));
  EXPECT_EQ(ast.root_expr().ident_expr().name(), "x");
  EXPECT_FALSE(ast.source_info().positions().contains(block_id));

  // A block with bindings is not unwrapped.
  std::vector<ListExprElement> bindings;
  bindings.push_back(factory.NewListElement(factory.NewIntConst(42)));
  ast.mutable_root_expr() =
      factory.NewBlock(std::move(bindings), std::move(ast.mutable_root_expr()));
  AstMutator::UnwrapEmptyRootBlock(ast);
  EXPECT_TRUE(AstMutator::IsBlockExpr(ast.root_expr()));
}

TEST(AstMutatorTest, RenumberCleanupDeduplicateAndValidateInvariants) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(Ast ast, CompileExpr(*compiler, "[1].exists(x, x > 0)"));

  // Inject orphaned metadata and duplicate extensions.
  ast.mutable_source_info().mutable_positions()[9999] = 123;
  ast.mutable_source_info().mutable_macro_calls()[8888] = Expr();
  ast.mutable_type_map()[7777] = TypeSpec(PrimitiveType::kBool);
  ast.mutable_reference_map()[7777] = Reference("dead", {}, Constant());
  ast.mutable_source_info().mutable_extensions().push_back(
      ExtensionSpec("ext_a", std::make_unique<ExtensionSpec::Version>(1, 0),
                    {ExtensionSpec::Component::kRuntime}));
  ast.mutable_source_info().mutable_extensions().push_back(
      ExtensionSpec("ext_a", std::make_unique<ExtensionSpec::Version>(2, 0),
                    {ExtensionSpec::Component::kRuntime}));
  ast.mutable_source_info().mutable_extensions().push_back(
      ExtensionSpec("ext_a", std::make_unique<ExtensionSpec::Version>(1, 0),
                    {ExtensionSpec::Component::kRuntime}));
  ast.mutable_source_info().mutable_extensions().push_back(
      ExtensionSpec("ext_b", std::make_unique<ExtensionSpec::Version>(1, 0),
                    {ExtensionSpec::Component::kRuntime}));

  AstMutator mutator;
  // Orphaned macro_calls entry fails ValidateAstInvariants.
  EXPECT_THAT(mutator.ValidateAstInvariants(ast),
              StatusIs(absl::StatusCode::kFailedPrecondition));

  AstMutator::DeduplicateExtensions(
      ast.mutable_source_info().mutable_extensions());
  // Only the identical `ext_a` 1.0 entry is dropped; the conflicting 2.0 entry
  // is kept.
  ASSERT_THAT(ast.source_info().extensions(), SizeIs(3));
  EXPECT_EQ(ast.source_info().extensions()[0].id(), "ext_a");
  EXPECT_EQ(ast.source_info().extensions()[0].version().major(), 1);
  EXPECT_EQ(ast.source_info().extensions()[1].id(), "ext_a");
  EXPECT_EQ(ast.source_info().extensions()[1].version().major(), 2);
  EXPECT_EQ(ast.source_info().extensions()[2].id(), "ext_b");

  AstMutator::CleanupOrphanedMetadata(ast);
  ExprId comprehension_id = ast.root_expr().id();
  ASSERT_TRUE(ast.source_info().macro_calls().contains(comprehension_id));
  ASSERT_TRUE(ast.source_info().positions().contains(comprehension_id));
  ASSERT_TRUE(ast.type_map().contains(comprehension_id));
  const int32_t original_pos =
      ast.source_info().positions().at(comprehension_id);
  const TypeSpec original_type = ast.type_map().at(comprehension_id);
  const ExprId original_step_id =
      ast.root_expr().comprehension_expr().loop_step().id();
  ASSERT_TRUE(ast.reference_map().contains(original_step_id));
  const Reference original_step_ref = ast.reference_map().at(original_step_id);

  ASSERT_THAT(mutator.RenumberIdsConsecutively(ast), IsOk());
  EXPECT_THAT(mutator.ValidateAstInvariants(ast), IsOk());
  // IDs shared between `root_expr` and `macro_calls` stay in sync.
  ASSERT_TRUE(ast.source_info().macro_calls().contains(1));
  const Expr& macro_call = ast.source_info().macro_calls().at(1);
  ASSERT_TRUE(macro_call.call_expr().has_target());
  EXPECT_NE(macro_call.call_expr().target().id(), 0);
  EXPECT_EQ(macro_call.call_expr().target().id(),
            ast.root_expr().comprehension_expr().iter_range().id());
  ASSERT_TRUE(ast.source_info().positions().contains(1));
  EXPECT_EQ(ast.source_info().positions().at(1), original_pos);
  ASSERT_TRUE(ast.type_map().contains(1));
  EXPECT_EQ(ast.type_map().at(1), original_type);
  const ExprId new_step_id =
      ast.root_expr().comprehension_expr().loop_step().id();
  ASSERT_TRUE(ast.reference_map().contains(new_step_id));
  EXPECT_EQ(ast.reference_map().at(new_step_id), original_step_ref);
  EXPECT_FALSE(ast.source_info().positions().contains(9999));
  EXPECT_FALSE(ast.source_info().macro_calls().contains(8888));
  EXPECT_FALSE(ast.type_map().contains(7777));
  EXPECT_FALSE(ast.reference_map().contains(7777));
  EXPECT_EQ(ast.root_expr().id(), 1);
  EXPECT_THAT(UnparseAst(ast), IsOkAndHolds("[1].exists(x, x > 0)"));

  // Non-positive ID fails validation; renumbering assigns it a positive ID.
  Ast bad_id_ast;
  bad_id_ast.mutable_root_expr().set_id(0);
  EXPECT_THAT(mutator.ValidateAstInvariants(bad_id_ast),
              StatusIs(absl::StatusCode::kFailedPrecondition));
  ASSERT_THAT(mutator.RenumberIdsConsecutively(bad_id_ast), IsOk());
  EXPECT_EQ(bad_id_ast.root_expr().id(), 1);

  // Duplicate StructExprField ID fails validation.
  OptimizerExprFactory factory;
  Expr dup_struct = factory.NewStruct(
      "Msg", factory.NewStructField("a", factory.NewIntConst(1)));
  dup_struct.mutable_struct_expr().mutable_fields()[0].set_id(dup_struct.id());
  Ast dup_ast(std::move(dup_struct), SourceInfo());
  EXPECT_THAT(mutator.ValidateAstInvariants(dup_ast),
              StatusIs(absl::StatusCode::kFailedPrecondition));
  EXPECT_THAT(mutator.RenumberIdsConsecutively(dup_ast),
              StatusIs(absl::StatusCode::kFailedPrecondition));
}

TEST(AstMutatorTest, CleanupOrphanedMetadataKeepsStructFieldAndMapEntryIds) {
  OptimizerExprFactory factory;
  Ast& ast = factory.mutable_ast();
  Expr struct_expr = factory.NewStruct(
      "Msg", factory.NewStructField("a", factory.NewIntConst(1)));
  Expr map_expr = factory.NewMap(
      factory.NewMapEntry(factory.NewIntConst(2), factory.NewIntConst(3)));
  ExprId field_id = struct_expr.struct_expr().fields()[0].id();
  ExprId entry_id = map_expr.map_expr().entries()[0].id();
  ast.mutable_root_expr() =
      factory.NewCall("_==_", std::move(struct_expr), std::move(map_expr));
  ast.mutable_source_info().mutable_positions()[field_id] = 1;
  ast.mutable_source_info().mutable_positions()[entry_id] = 2;

  AstMutator::CleanupOrphanedMetadata(ast);

  EXPECT_TRUE(ast.source_info().positions().contains(field_id));
  EXPECT_TRUE(ast.source_info().positions().contains(entry_id));
}

TEST(AstMutatorTest, CleanupOrphanedMetadataIgnoresZeroFieldAndEntryIds) {
  OptimizerExprFactory factory;
  Ast& ast = factory.mutable_ast();
  Expr struct_expr = factory.NewStruct(
      "Msg", factory.NewStructField("a", factory.NewIntConst(1)));
  struct_expr.mutable_struct_expr().mutable_fields()[0].set_id(0);
  Expr map_expr = factory.NewMap(
      factory.NewMapEntry(factory.NewIntConst(2), factory.NewIntConst(3)));
  map_expr.mutable_map_expr().mutable_entries()[0].set_id(0);
  ast.mutable_root_expr() =
      factory.NewCall("_==_", std::move(struct_expr), std::move(map_expr));
  ast.mutable_source_info().mutable_positions()[0] = 1;

  AstMutator::CleanupOrphanedMetadata(ast);

  EXPECT_FALSE(ast.source_info().positions().contains(0));
}

TEST(AstMutatorTest, RenumberIdsConsecutivelyDropsOrphanedMetadata) {
  OptimizerExprFactory factory;
  Ast ast(factory.NewCall("_+_", factory.NewIdent("x"), factory.NewIntConst(1)),
          SourceInfo());
  ast.mutable_source_info().mutable_positions()[9999] = 123;
  ast.mutable_source_info().mutable_macro_calls()[8888] = Expr();
  ast.mutable_type_map()[7777] = TypeSpec(PrimitiveType::kBool);
  ast.mutable_reference_map()[7777] = Reference("dead", {}, Constant());

  AstMutator mutator;
  ASSERT_THAT(mutator.RenumberIdsConsecutively(ast), IsOk());

  EXPECT_TRUE(ast.source_info().positions().empty());
  EXPECT_TRUE(ast.source_info().macro_calls().empty());
  EXPECT_TRUE(ast.type_map().empty());
  EXPECT_TRUE(ast.reference_map().empty());
}

TEST(AstMutatorTest, RenumberIdsConsecutivelyDropsMacroCallsOnFieldIds) {
  OptimizerExprFactory factory;
  Expr struct_expr = factory.NewStruct(
      "Msg", factory.NewStructField("a", factory.NewIntConst(1)));
  ExprId field_id = struct_expr.struct_expr().fields()[0].id();
  Expr map_expr = factory.NewMap(
      factory.NewMapEntry(factory.NewIntConst(2), factory.NewIntConst(3)));
  ExprId entry_id = map_expr.map_expr().entries()[0].id();
  Ast ast(factory.NewCall("_==_", std::move(struct_expr), std::move(map_expr)),
          SourceInfo());
  ast.mutable_source_info().mutable_macro_calls()[field_id] = Expr();
  ast.mutable_source_info().mutable_macro_calls()[entry_id] = Expr();
  ast.mutable_source_info().mutable_macro_calls()[ast.root_expr().id()] =
      Expr();

  AstMutator mutator;
  ASSERT_THAT(mutator.RenumberIdsConsecutively(ast), IsOk());

  // Only the macro call keyed by an expression ID survives.
  EXPECT_THAT(ast.source_info().macro_calls(), SizeIs(1));
  EXPECT_TRUE(ast.source_info().macro_calls().contains(ast.root_expr().id()));
  EXPECT_THAT(mutator.ValidateAstInvariants(ast), IsOk());
}

TEST(AstMutatorTest, ValidateAstInvariantsEnforcesLimits) {
  OptimizerExprFactory factory;
  Ast ast(factory.NewCall("_+_",
                          factory.NewCall("_+_", factory.NewIdent("x"),
                                          factory.NewIntConst(1)),
                          factory.NewIntConst(2)),
          SourceInfo());

  AstMutator depth_limited(/*max_ast_depth=*/1, /*max_ast_node_count=*/0);
  EXPECT_THAT(depth_limited.ValidateAstInvariants(ast),
              StatusIs(absl::StatusCode::kResourceExhausted));

  AstMutator node_limited(/*max_ast_depth=*/0, /*max_ast_node_count=*/1);
  EXPECT_THAT(node_limited.ValidateAstInvariants(ast),
              StatusIs(absl::StatusCode::kResourceExhausted));

  AstMutator unlimited(/*max_ast_depth=*/0, /*max_ast_node_count=*/0);
  EXPECT_THAT(unlimited.ValidateAstInvariants(ast), IsOk());
}

TEST(AstMutatorTest, CleanupOrphanedMetadataDropsZeroIdEntries) {
  OptimizerExprFactory factory;
  Ast& ast = factory.mutable_ast();
  Expr child = factory.NewIntConst(1);
  child.set_id(0);
  ast.mutable_root_expr() =
      factory.NewCall("_+_", std::move(child), factory.NewIntConst(2));
  ExprId live_id = ast.root_expr().id();

  ast.mutable_source_info().mutable_positions()[0] = 0;
  ast.mutable_source_info().mutable_positions()[live_id] = 10;
  ast.mutable_source_info().mutable_macro_calls()[0] = Expr();
  ast.mutable_type_map()[0] = TypeSpec(PrimitiveType::kInt64);
  ast.mutable_type_map()[live_id] = TypeSpec(PrimitiveType::kInt64);
  ast.mutable_reference_map()[0] = Reference("dead", {}, Constant());

  AstMutator::CleanupOrphanedMetadata(ast);

  EXPECT_FALSE(ast.source_info().positions().contains(0));
  EXPECT_FALSE(ast.source_info().macro_calls().contains(0));
  EXPECT_FALSE(ast.type_map().contains(0));
  EXPECT_FALSE(ast.reference_map().contains(0));
  EXPECT_TRUE(ast.source_info().positions().contains(live_id));
  EXPECT_TRUE(ast.type_map().contains(live_id));
}

}  // namespace
}  // namespace cel
