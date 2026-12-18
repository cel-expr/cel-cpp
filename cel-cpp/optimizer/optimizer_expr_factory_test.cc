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

#include "cel-cpp/optimizer/optimizer_expr_factory.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/types/span.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/ast_proto.h"
#include "cel-cpp/common/ast_rewrite.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/expr_factory.h"
#include "cel-cpp/common/expr_printer.h"
#include "cel-cpp/common/source.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/compiler/compiler_factory.h"
#include "cel-cpp/compiler/standard_library.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/internal/testing_descriptor_pool.h"
#include "cel-cpp/tools/cel_unparser.h"

namespace cel {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::testing::HasSubstr;
using ::testing::SizeIs;

// Expose protected members of OptimizerExprFactory for use in tests
//
// These allow setting explicit IDs which is not safe for the optimizing
// factory.
class TestOptimizerExprFactory final : public OptimizerExprFactory {
 public:
  using OptimizerExprFactory::OptimizerExprFactory;

  using OptimizerExprFactory::NewBoolConst;
  using OptimizerExprFactory::NewCall;
  using OptimizerExprFactory::NewComprehension;
  using OptimizerExprFactory::NewIdent;
  using OptimizerExprFactory::NewList;
  using OptimizerExprFactory::NewListElement;
  using OptimizerExprFactory::NewMap;
  using OptimizerExprFactory::NewMapEntry;
  using OptimizerExprFactory::NewMemberCall;
  using OptimizerExprFactory::NewSelect;
  using OptimizerExprFactory::NewStruct;
  using OptimizerExprFactory::NewStructField;
  using OptimizerExprFactory::NewUnspecified;
  using OptimizerExprFactory::NextId;
};

namespace {

class ReplaceExprRewriter final : public AstRewriterBase {
 public:
  ReplaceExprRewriter(ExprId old_id, const Expr& replacement)
      : old_id_(old_id), replacement_(replacement) {}

  bool PreVisitRewrite(Expr& expr) override {
    if (expr.id() == old_id_) {
      expr = replacement_;
      return true;
    }
    return false;
  }

 private:
  ExprId old_id_;
  const Expr& replacement_;
};

void ReplaceExprInTree(Expr& expr, ExprId old_id, const Expr& replacement) {
  ReplaceExprRewriter rewriter(old_id, replacement);
  AstRewrite(expr, rewriter);
}

absl::StatusOr<std::unique_ptr<Compiler>> CreateTestCompiler() {
  CompilerOptions opts;
  opts.parser_options.add_macro_calls = true;
  CEL_ASSIGN_OR_RETURN(
      auto builder, cel::NewCompilerBuilder(
                        cel::internal::GetSharedTestingDescriptorPool(), opts));
  CEL_RETURN_IF_ERROR(builder->AddLibrary(cel::StandardCompilerLibrary()));
  CEL_RETURN_IF_ERROR(builder->GetCheckerBuilder().AddVariable(
      cel::MakeVariableDecl("to_replace", cel::DynType())));
  return builder->Build();
}

TEST(OptimizerExprFactory, CopyUnspecified) {
  TestOptimizerExprFactory factory{Ast()};
  EXPECT_EQ(factory.Copy(factory.NewUnspecified()), factory.NewUnspecified(2));
}

TEST(OptimizerExprFactory, CopyIdent) {
  TestOptimizerExprFactory factory{Ast()};
  EXPECT_EQ(factory.Copy(factory.NewIdent("foo")), factory.NewIdent(2, "foo"));
}

TEST(OptimizerExprFactory, CopyConst) {
  TestOptimizerExprFactory factory{Ast()};
  EXPECT_EQ(factory.Copy(factory.NewBoolConst(true)),
            factory.NewBoolConst(2, true));
}

TEST(OptimizerExprFactory, CopySelect) {
  TestOptimizerExprFactory factory{Ast()};
  EXPECT_EQ(factory.Copy(factory.NewSelect(factory.NewIdent("foo"), "bar")),
            factory.NewSelect(3, factory.NewIdent(4, "foo"), "bar"));
}

TEST(OptimizerExprFactory, CopyCall) {
  TestOptimizerExprFactory factory{Ast()};
  std::vector<Expr> copied_args;
  copied_args.reserve(1);
  copied_args.push_back(factory.NewIdent(6, "baz"));
  EXPECT_EQ(factory.Copy(factory.NewMemberCall("bar", factory.NewIdent("foo"),
                                               factory.NewIdent("baz"))),
            factory.NewMemberCall(4, "bar", factory.NewIdent(5, "foo"),
                                  absl::MakeSpan(copied_args)));
}

TEST(OptimizerExprFactory, CopyList) {
  TestOptimizerExprFactory factory{Ast()};
  std::vector<ListExprElement> copied_elements;
  copied_elements.reserve(1);
  copied_elements.push_back(factory.NewListElement(factory.NewIdent(4, "foo")));
  EXPECT_EQ(factory.Copy(factory.NewList(
                factory.NewListElement(factory.NewIdent("foo")))),
            factory.NewList(3, absl::MakeSpan(copied_elements)));
}

TEST(OptimizerExprFactory, CopyStruct) {
  TestOptimizerExprFactory factory{Ast()};
  std::vector<StructExprField> copied_fields;
  copied_fields.reserve(1);
  copied_fields.push_back(
      factory.NewStructField(5, "bar", factory.NewIdent(6, "baz")));
  EXPECT_EQ(factory.Copy(factory.NewStruct(
                "foo", factory.NewStructField("bar", factory.NewIdent("baz")))),
            factory.NewStruct(4, "foo", absl::MakeSpan(copied_fields)));
}

TEST(OptimizerExprFactory, CopyMap) {
  TestOptimizerExprFactory factory{Ast()};
  std::vector<MapExprEntry> copied_entries;
  copied_entries.reserve(1);
  copied_entries.push_back(factory.NewMapEntry(6, factory.NewIdent(7, "bar"),
                                               factory.NewIdent(8, "baz")));
  EXPECT_EQ(factory.Copy(factory.NewMap(factory.NewMapEntry(
                factory.NewIdent("bar"), factory.NewIdent("baz")))),
            factory.NewMap(5, absl::MakeSpan(copied_entries)));
}

TEST(OptimizerExprFactory, CopyComprehension) {
  TestOptimizerExprFactory factory{Ast()};
  EXPECT_EQ(
      factory.Copy(factory.NewComprehension(
          "foo", factory.NewList(), "bar", factory.NewBoolConst(true),
          factory.NewIdent("baz"), factory.NewIdent("foo"),
          factory.NewIdent("bar"))),
      factory.NewComprehension(
          7, "foo", factory.NewList(8, std::vector<ListExprElement>()), "bar",
          factory.NewBoolConst(9, true), factory.NewIdent(10, "baz"),
          factory.NewIdent(11, "foo"), factory.NewIdent(12, "bar")));
}

TEST(OptimizerExprFactory, RemapSourceInfo) {
  TestOptimizerExprFactory factory{Ast()};
  Expr orig = factory.NewIdent("foo");  // allocates ID 1
  Expr copied = factory.Copy(orig);     // copies ID 1 to mapped ID 2

  SourceInfo info;
  info.mutable_positions()[1] = 42;  // old ID 1 has position 42

  SourceInfo remapped = factory.RemapSourceInfo(info, 10);

  // remapped should have ID 2 mapped to position 42 + 10 = 52
  auto it = remapped.positions().find(2);
  ASSERT_NE(it, remapped.positions().end());
  EXPECT_EQ(it->second, 52);
}

TEST(OptimizerExprFactory, RemapSourceInfoWithMacroCalls) {
  TestOptimizerExprFactory factory{Ast()};
  Expr orig = factory.NewIdent("foo");  // allocates ID 1
  Expr copied = factory.Copy(orig);     // copies ID 1 to mapped ID 2

  SourceInfo info;
  // old ID 1 has macro call with ID 3
  info.mutable_macro_calls()[1] = factory.NewIdent("bar");

  SourceInfo remapped = factory.RemapSourceInfo(info, 10);

  // remapped should have ID 2 mapped to the copied macro call
  // since "bar" has ID 3, Copy(bar) should map ID 3 to ID 4

  auto it = remapped.macro_calls().find(2);
  ASSERT_NE(it, remapped.macro_calls().end());

  // The macro call should be an Ident with new ID 4
  EXPECT_EQ(it->second.id(), 4);
  EXPECT_TRUE(it->second.has_ident_expr());
  EXPECT_EQ(it->second.ident_expr().name(), "bar");
}

TEST(OptimizerExprFactory, MergeSourceInfo) {
  // Create a base AST with some source info
  SourceInfo base_info;
  base_info.set_syntax_version("cel1");
  base_info.set_location("test.cel");
  base_info.mutable_positions()[1] = 10;

  Ast base_ast(Expr(), std::move(base_info));

  TestOptimizerExprFactory factory{std::move(base_ast)};

  // Create a new source info to merge
  SourceInfo new_info;
  new_info.mutable_positions()[2] = 20;

  ASSERT_THAT(factory.MergeSourceInfo(new_info), IsOk());

  // The merged source info should have both positions
  const auto& merged_info = factory.ast().source_info();
  EXPECT_EQ(merged_info.syntax_version(), "cel1");
  EXPECT_EQ(merged_info.location(), "test.cel");

  auto it1 = merged_info.positions().find(1);
  ASSERT_NE(it1, merged_info.positions().end());
  EXPECT_EQ(it1->second, 10);

  auto it2 = merged_info.positions().find(2);
  ASSERT_NE(it2, merged_info.positions().end());
  EXPECT_EQ(it2->second, 20);
}

TEST(OptimizerExprFactory, MergeSourceInfoConflict) {
  SourceInfo base_info;
  base_info.mutable_positions()[1] = 10;

  Ast base_ast(Expr(), std::move(base_info));
  TestOptimizerExprFactory factory{std::move(base_ast)};

  SourceInfo new_info;
  new_info.mutable_positions()[1] = 20;  // conflicting ID 1
  new_info.mutable_positions()[2] = 30;

  EXPECT_THAT(factory.MergeSourceInfo(new_info),
              StatusIs(absl::StatusCode::kInternal,
                       HasSubstr("conflicting ID in positions merge")));
  // The existing entry is kept; the non-conflicting entry is still merged.
  EXPECT_EQ(factory.ast().source_info().positions().at(1), 10);
  EXPECT_EQ(factory.ast().source_info().positions().at(2), 30);
}

TEST(OptimizerExprFactory, RecordReplacement) {
  SourceInfo base_info;
  base_info.mutable_positions()[1] = 10;
  base_info.mutable_positions()[2] = 20;

  TestOptimizerExprFactory factory{Ast()};

  // macro_calls[1] maps ID 1 to macro call "bar(foo)" (where "foo" has ID 1)
  base_info.mutable_macro_calls()[1] =
      factory.NewCall("bar", factory.NewIdent(1, "foo"));

  // macro_calls[2] maps ID 2 to macro call "baz(foo)" (where "foo" has ID 1)
  base_info.mutable_macro_calls()[2] =
      factory.NewCall("baz", factory.NewIdent(1, "foo"));

  Ast base_ast(Expr(), std::move(base_info));
  TestOptimizerExprFactory optimizer{std::move(base_ast)};

  // Record the replacement of ID 1 by a new Ident "replacement" with ID 3
  optimizer.RecordReplacement(1, factory.NewIdent(3, "replacement"));

  const auto& result_info = optimizer.ast().source_info();

  // 1. ID 1 should be erased from positions
  EXPECT_EQ(result_info.positions().find(1), result_info.positions().end());
  EXPECT_NE(result_info.positions().find(2), result_info.positions().end());

  // 2. ID 1 should be erased from macro_calls keys
  EXPECT_EQ(result_info.macro_calls().find(1), result_info.macro_calls().end());

  // 3. macro_calls[2] should still exist, but its argument referencing ID 1
  // should be replaced with the Ident "replacement" with ID 3 inline
  auto it = result_info.macro_calls().find(2);
  ASSERT_NE(it, result_info.macro_calls().end());

  const Expr& macro_expr = it->second;
  ASSERT_TRUE(macro_expr.has_call_expr());
  ASSERT_EQ(macro_expr.call_expr().args().size(), 1);

  const Expr& arg = macro_expr.call_expr().args()[0];
  EXPECT_EQ(arg.id(), 3);
  EXPECT_TRUE(arg.has_ident_expr());
  EXPECT_EQ(arg.ident_expr().name(), "replacement");
}

class IdAdorner : public cel::ExpressionAdorner {
 public:
  std::string Adorn(const cel::Expr& e) const override {
    return absl::StrCat("#", e.id());
  }

  std::string AdornStructField(const cel::StructExprField& e) const override {
    return absl::StrCat("#", e.id());
  }

  std::string AdornMapEntry(const cel::MapExprEntry& e) const override {
    return absl::StrCat("#", e.id());
  }
};

TEST(OptimizerExprFactory, UnparseCopiedMacroCall) {
  // Arrange: create an template expression and one to inline.
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());

  ASSERT_OK_AND_ASSIGN(auto basis_result,
                       compiler->Compile("[1].map(x, x + to_replace)"));
  ASSERT_TRUE(basis_result.IsValid());
  ASSERT_OK_AND_ASSIGN(auto basis_ast, basis_result.ReleaseAst());

  ASSERT_OK_AND_ASSIGN(auto copy_result,
                       compiler->Compile("[1].filter(x, x > 2).size()"));
  ASSERT_TRUE(copy_result.IsValid());
  ASSERT_OK_AND_ASSIGN(auto copy_ast, copy_result.ReleaseAst());

  // Locate the "to_replace" IdentExpr node in reference_map
  ExprId to_replace_id = 0;
  for (const auto& [id, ref] : basis_ast->reference_map()) {
    if (ref.name() == "to_replace") {
      to_replace_id = id;
      break;
    }
  }
  ASSERT_NE(to_replace_id, 0);

  // Act: implement the optimization.
  TestOptimizerExprFactory factory{std::move(*basis_ast)};
  Expr copied_expr = factory.Copy(copy_ast->root_expr());
  SourceInfo remapped_info = factory.RemapSourceInfo(copy_ast->source_info());
  ASSERT_THAT(factory.MergeSourceInfo(remapped_info), IsOk());

  ReplaceExprInTree(factory.mutable_ast().mutable_root_expr(), to_replace_id,
                    copied_expr);
  factory.RecordReplacement(to_replace_id, copied_expr);

  // Test AST structure.
  EXPECT_THAT(cel::ExprPrinter(IdAdorner()).Print(factory.ast().root_expr()),
              ::testing::StrEq(R"(__comprehension__(
  // Variable
  x,
  // Target
  [
    1#2
  ]#1,
  // Accumulator
  @result,
  // Init
  []#8,
  // LoopCondition
  true#9,
  // LoopStep
  _+_(
    @result#10,
    [
      _+_(
        x#5,
        __comprehension__(
          // Variable
          x,
          // Target
          [
            1#18
          ]#17,
          // Accumulator
          @result,
          // Init
          []#19,
          // LoopCondition
          true#20,
          // LoopStep
          _?_:_(
            _>_(
              x#23,
              2#24
            )#22,
            _+_(
              @result#26,
              [
                x#28
              ]#27
            )#25,
            @result#29
          )#21,
          // Result
          @result#30)#16.size()#15
      )#6
    ]#11
  )#12,
  // Result
  @result#13)#14)"));

  // Check that the structure is compatible with unparser.
  cel::expr::ParsedExpr optimized_parsed;
  auto status = AstToParsedExpr(factory.ast(), &optimized_parsed);
  ASSERT_THAT(status, absl_testing::IsOk());
  ASSERT_OK_AND_ASSIGN(std::string unparsed,
                       google::api::expr::Unparse(optimized_parsed));

  EXPECT_EQ(unparsed, "[1].map(x, x + [1].filter(x, x > 2).size())");

  const CallExpr& call_expr = factory.mutable_ast()
                                  .mutable_source_info()
                                  .mutable_macro_calls()[14]
                                  .mutable_call_expr();
  ASSERT_THAT(call_expr.args(), SizeIs(2));
  ASSERT_THAT(call_expr.args()[1].call_expr().args(), SizeIs(2));
  EXPECT_EQ(call_expr.args()[1].call_expr().args()[1].id(), 15);

  EXPECT_EQ(call_expr.args()[1].call_expr().args()[1].call_expr().target().id(),
            16);
  EXPECT_EQ(call_expr.args()[1]
                .call_expr()
                .args()[1]
                .call_expr()
                .target()
                .kind_case(),
            ExprKindCase::kUnspecifiedExpr);
}

TEST(OptimizerExprFactory, CopyMultipleAstsWithConsumeRenumbers) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());

  ASSERT_OK_AND_ASSIGN(auto ast1_result, compiler->Compile("[1]"));
  ASSERT_TRUE(ast1_result.IsValid());
  ASSERT_OK_AND_ASSIGN(auto ast1, ast1_result.ReleaseAst());

  ASSERT_OK_AND_ASSIGN(auto ast2_result, compiler->Compile("2"));
  ASSERT_TRUE(ast2_result.IsValid());
  ASSERT_OK_AND_ASSIGN(auto ast2, ast2_result.ReleaseAst());

  TestOptimizerExprFactory factory{Ast()};

  Expr copied1 = factory.Copy(ast1->root_expr());
  auto renumbers1 = factory.ConsumeRenumbers();

  Expr copied2 = factory.Copy(ast2->root_expr());
  auto renumbers2 = factory.ConsumeRenumbers();

  EXPECT_EQ(renumbers1.size(), 2);
  EXPECT_EQ(renumbers2.size(), 1);

  EXPECT_NE(copied1.id(), copied2.id());
  EXPECT_GT(copied2.id(), copied1.id());
}

TEST(OptimizerExprFactory, MaxIdVisitorExprKinds) {
  ASSERT_OK_AND_ASSIGN(auto compiler, CreateTestCompiler());

  // Expression that covers all the kinds.
  ASSERT_OK_AND_ASSIGN(auto source, NewSource(R"cel(
                       Struct{field : 1} ||
                       {'key' : 'value'} || [1].exists(x, x) || foo(bar))cel"));
  ASSERT_OK_AND_ASSIGN(auto ast, compiler->GetParser().Parse(*source));

  TestOptimizerExprFactory factory{std::move(*ast)};

  EXPECT_EQ(factory.NextId(), 26);
}

TEST(OptimizerExprFactory, CopyListElement) {
  TestOptimizerExprFactory factory{Ast()};
  ListExprElement orig = factory.NewListElement(factory.NewIdent("foo"));
  ListExprElement copied = factory.Copy(orig);
  EXPECT_EQ(copied.expr(), factory.NewIdent(2, "foo"));
}

TEST(OptimizerExprFactory, CopyStructField) {
  TestOptimizerExprFactory factory{Ast()};
  StructExprField orig = factory.NewStructField("bar", factory.NewIdent("baz"));
  StructExprField copied = factory.Copy(orig);
  EXPECT_EQ(copied.id(), 3);
  EXPECT_EQ(copied.name(), "bar");
  EXPECT_EQ(copied.value(), factory.NewIdent(4, "baz"));
}

TEST(OptimizerExprFactory, CopyMapEntry) {
  TestOptimizerExprFactory factory{Ast()};
  MapExprEntry orig =
      factory.NewMapEntry(factory.NewIdent("bar"), factory.NewIdent("baz"));
  MapExprEntry copied = factory.Copy(orig);
  EXPECT_EQ(copied.id(), 4);
  EXPECT_EQ(copied.key(), factory.NewIdent(5, "bar"));
  EXPECT_EQ(copied.value(), factory.NewIdent(6, "baz"));
}

TEST(OptimizerExprFactory, MergeSourceInfoMacroConflict) {
  SourceInfo base_info;
  base_info.mutable_macro_calls()[1] = Expr();

  Ast base_ast(Expr(), std::move(base_info));
  TestOptimizerExprFactory factory{std::move(base_ast)};

  SourceInfo new_info;
  new_info.mutable_macro_calls()[1] = Expr();

  EXPECT_THAT(factory.MergeSourceInfo(new_info),
              StatusIs(absl::StatusCode::kInternal,
                       HasSubstr("conflicting ID in macro calls merge")));
}

TEST(OptimizerExprFactory, PruneMetadataSingle) {
  SourceInfo base_info;
  base_info.mutable_positions()[1] = 10;
  base_info.mutable_positions()[2] = 20;
  base_info.mutable_macro_calls()[1] = Expr();
  base_info.mutable_macro_calls()[2] = Expr();

  Ast base_ast(Expr(), std::move(base_info));
  TestOptimizerExprFactory factory{std::move(base_ast)};

  factory.PruneMetadata(1);

  EXPECT_EQ(factory.ast().source_info().positions().find(1),
            factory.ast().source_info().positions().end());
  EXPECT_NE(factory.ast().source_info().positions().find(2),
            factory.ast().source_info().positions().end());
  EXPECT_EQ(factory.ast().source_info().macro_calls().find(1),
            factory.ast().source_info().macro_calls().end());
  EXPECT_NE(factory.ast().source_info().macro_calls().find(2),
            factory.ast().source_info().macro_calls().end());
}

TEST(OptimizerExprFactory, SeedsNextIdPastMaxIdInBasis) {
  Ast ast;
  ast.mutable_root_expr().set_id(5);
  ast.mutable_source_info().mutable_positions()[10] = 42;
  ast.mutable_type_map()[12] = TypeSpec(PrimitiveType::kBool);
  ast.mutable_reference_map()[15] = Reference("x", {}, Constant());

  TestOptimizerExprFactory factory(std::move(ast));
  EXPECT_EQ(factory.ast().root_expr().id(), 5);
  EXPECT_EQ(factory.NextId(), 16);
  EXPECT_FALSE(factory.id_overflow());
  EXPECT_FALSE(factory.node_budget_exceeded());

  SourceInfo to_merge;
  to_merge.mutable_positions()[16] = 100;
  ASSERT_THAT(factory.MergeSourceInfo(to_merge), IsOk());

  Ast result = std::move(factory.mutable_ast());
  EXPECT_EQ(result.root_expr().id(), 5);
  EXPECT_EQ(result.source_info().positions().at(16), 100);
}

TEST(OptimizerExprFactory, SeedsNextIdPastMaxIdInPositions) {
  Ast ast;
  ast.mutable_root_expr().set_id(3);
  ast.mutable_source_info().mutable_positions()[20] = 42;

  TestOptimizerExprFactory factory(std::move(ast));
  EXPECT_EQ(factory.NextId(), 21);
}

TEST(OptimizerExprFactory, SeedsNextIdPastMaxIdInMetadataMaps) {
  Ast macro_ast;
  macro_ast.mutable_root_expr().set_id(3);
  macro_ast.mutable_source_info().mutable_macro_calls()[20] = Expr();
  TestOptimizerExprFactory macro_factory(std::move(macro_ast));
  EXPECT_EQ(macro_factory.NextId(), 21);

  Ast typed_ast;
  typed_ast.mutable_root_expr().set_id(3);
  typed_ast.mutable_type_map()[30] = TypeSpec(PrimitiveType::kBool);
  TestOptimizerExprFactory type_factory(std::move(typed_ast));
  EXPECT_EQ(type_factory.NextId(), 31);

  Ast ref_ast;
  ref_ast.mutable_root_expr().set_id(3);
  ref_ast.mutable_reference_map()[40] = Reference("x", {}, Constant());
  TestOptimizerExprFactory ref_factory(std::move(ref_ast));
  EXPECT_EQ(ref_factory.NextId(), 41);
}

TEST(OptimizerExprFactory, SeedsNextIdPastMaxIdInStructFieldAndMapEntry) {
  TestOptimizerExprFactory scratch;
  std::vector<StructExprField> fields;
  fields.push_back(scratch.NewStructField(30, "a", scratch.NewIdent(2, "x")));
  TestOptimizerExprFactory struct_factory(
      Ast(scratch.NewStruct(1, "Msg", std::move(fields)), SourceInfo()));
  EXPECT_EQ(struct_factory.NextId(), 31);

  std::vector<MapExprEntry> entries;
  entries.push_back(scratch.NewMapEntry(40, scratch.NewIdent(2, "k"),
                                        scratch.NewIdent(3, "v")));
  TestOptimizerExprFactory map_factory(
      Ast(scratch.NewMap(1, std::move(entries)), SourceInfo()));
  EXPECT_EQ(map_factory.NextId(), 41);
}

TEST(OptimizerExprFactory, RemapSourceInfoSaturatesPositions) {
  TestOptimizerExprFactory factory{Ast()};
  Expr orig = factory.NewIdent("foo");
  Expr copied = factory.Copy(orig);

  SourceInfo info;
  info.mutable_positions()[orig.id()] = std::numeric_limits<int32_t>::max();

  SourceInfo remapped = factory.RemapSourceInfo(info, 10);
  EXPECT_EQ(remapped.positions().at(copied.id()),
            std::numeric_limits<int32_t>::max());
}

TEST(OptimizerExprFactory, RecordReplacementIgnoresUnsetId) {
  TestOptimizerExprFactory factory{Ast()};
  SourceInfo info;
  // Parsers store macro calls with an unset (0) ID on the root call.
  info.mutable_macro_calls()[5] =
      factory.NewCall(0, "has", std::vector<Expr>{factory.NewIdent(6, "x")});
  info.mutable_positions()[0] = 7;

  factory.RecordReplacement(info, 0, factory.NewIdent(9, "y"));

  EXPECT_TRUE(info.macro_calls().at(5).has_call_expr());
  EXPECT_TRUE(info.positions().contains(0));
}

TEST(OptimizerExprFactory, SeedsNextIdPastMaxIdInMacroCalls) {
  TestOptimizerExprFactory scratch;
  Ast ast;
  ast.mutable_root_expr().set_id(3);
  // The largest ID appears only inside a `macro_calls` expression.
  ast.mutable_source_info().mutable_macro_calls()[3] =
      scratch.NewCall(4, "has", std::vector<Expr>{scratch.NewIdent(50, "x")});

  TestOptimizerExprFactory factory(std::move(ast));
  EXPECT_EQ(factory.NextId(), 51);
}

TEST(OptimizerExprFactory, NodeBudgetExceeded) {
  Ast ast;
  ast.mutable_root_expr().set_id(2);
  TestOptimizerExprFactory factory(std::move(ast), /*max_ast_node_count=*/2);
  EXPECT_EQ(factory.NextId(), 3);
  EXPECT_FALSE(factory.node_budget_exceeded());
  EXPECT_EQ(factory.NextId(), 4);
  EXPECT_FALSE(factory.node_budget_exceeded());
  EXPECT_EQ(factory.NextId(), 5);
  EXPECT_TRUE(factory.node_budget_exceeded());
}

TEST(OptimizerExprFactory, NodeBudgetDisabledWhenZero) {
  TestOptimizerExprFactory factory(Ast(), /*max_ast_node_count=*/0);
  for (int i = 0; i < 100; ++i) {
    (void)factory.NextId();
  }
  EXPECT_FALSE(factory.node_budget_exceeded());
  EXPECT_FALSE(factory.id_overflow());
}

TEST(OptimizerExprFactory, IdOverflowDetection) {
  constexpr ExprId kMaxId = std::numeric_limits<ExprId>::max();

  Ast near_max_ast;
  near_max_ast.mutable_root_expr().set_id(kMaxId - 2);
  TestOptimizerExprFactory factory(std::move(near_max_ast));
  EXPECT_FALSE(factory.id_overflow());
  EXPECT_EQ(factory.NextId(), kMaxId - 1);
  EXPECT_FALSE(factory.id_overflow());
  EXPECT_EQ(factory.NextId(), kMaxId);
  EXPECT_TRUE(factory.id_overflow());
  // Saturates without wrapping.
  EXPECT_EQ(factory.NextId(), kMaxId);
  EXPECT_TRUE(factory.id_overflow());

  Ast at_max_ast;
  at_max_ast.mutable_root_expr().set_id(kMaxId);
  TestOptimizerExprFactory overflow_factory(std::move(at_max_ast));
  EXPECT_TRUE(overflow_factory.id_overflow());
}

TEST(OptimizerExprFactory, CloneSubtreeAssignsFreshNonCollidingIds) {
  TestOptimizerExprFactory factory;
  // Build a subtree with id == 0 on nodes, struct fields, and map entries.
  std::vector<StructExprField> fields;
  fields.push_back(factory.NewStructField(0, "f", factory.NewIdent(0, "a")));
  Expr struct_expr = factory.NewStruct(0, "MyMsg", std::move(fields));

  std::vector<MapExprEntry> entries;
  entries.push_back(factory.NewMapEntry(0, factory.NewStringConst("k"),
                                        std::move(struct_expr)));
  Expr map_expr = factory.NewMap(0, std::move(entries));

  Expr clone1 = factory.CloneSubtree(map_expr);
  Expr clone2 = factory.CloneSubtree(map_expr);

  EXPECT_NE(clone1.id(), 0);
  EXPECT_NE(clone2.id(), 0);
  EXPECT_NE(clone1.id(), clone2.id());

  const MapExprEntry& entry1 = clone1.map_expr().entries()[0];
  const MapExprEntry& entry2 = clone2.map_expr().entries()[0];
  EXPECT_NE(entry1.id(), 0);
  EXPECT_NE(entry2.id(), 0);
  EXPECT_NE(entry1.id(), entry2.id());
  EXPECT_NE(entry1.key().id(), entry2.key().id());
  EXPECT_NE(entry1.value().id(), entry2.value().id());

  const StructExprField& field1 = entry1.value().struct_expr().fields()[0];
  const StructExprField& field2 = entry2.value().struct_expr().fields()[0];
  EXPECT_NE(field1.id(), 0);
  EXPECT_NE(field2.id(), 0);
  EXPECT_NE(field1.id(), field2.id());
  EXPECT_NE(field1.value().id(), field2.value().id());
}

TEST(OptimizerExprFactory, CloneSubtreeClonesMacroCallsAndPositions) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       compiler->Compile("[1].exists(x, x > 0)"));
  ASSERT_TRUE(result.IsValid());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> compiled, result.ReleaseAst());

  OptimizerExprFactory factory(std::move(*compiled));
  const Ast& ast = factory.ast();
  ExprId orig_id = ast.root_expr().id();
  ASSERT_TRUE(ast.source_info().macro_calls().contains(orig_id));

  // Verify a macro-only node inside macro_calls (the loop variable ident `x` in
  // `[1].exists(x, x > 0)`) has a position that is also cloned.
  const Expr& orig_macro = ast.source_info().macro_calls().at(orig_id);
  ASSERT_TRUE(orig_macro.has_call_expr());
  ASSERT_GE(orig_macro.call_expr().args().size(), 1);
  ExprId macro_only_id = orig_macro.call_expr().args()[0].id();
  ASSERT_TRUE(ast.source_info().positions().contains(macro_only_id));
  int32_t macro_only_pos = ast.source_info().positions().at(macro_only_id);

  Expr cloned = factory.CloneSubtree(ast.root_expr());
  EXPECT_NE(cloned.id(), orig_id);
  ASSERT_TRUE(ast.source_info().macro_calls().contains(cloned.id()));
  EXPECT_TRUE(ast.source_info().positions().contains(cloned.id()));

  const Expr& cloned_macro = ast.source_info().macro_calls().at(cloned.id());
  ASSERT_TRUE(cloned_macro.has_call_expr());
  ASSERT_GE(cloned_macro.call_expr().args().size(), 1);
  ExprId cloned_macro_only_id = cloned_macro.call_expr().args()[0].id();
  EXPECT_NE(cloned_macro_only_id, macro_only_id);
  ASSERT_TRUE(ast.source_info().positions().contains(cloned_macro_only_id));
  EXPECT_EQ(ast.source_info().positions().at(cloned_macro_only_id),
            macro_only_pos);
}

TEST(OptimizerExprFactory, RemapSourceInfoPreservesExtensions) {
  TestOptimizerExprFactory factory;
  Expr orig = factory.NewIdent("x");
  (void)factory.Copy(orig);

  SourceInfo info;
  info.mutable_positions()[orig.id()] = 5;
  info.mutable_extensions().push_back(
      ExtensionSpec("cel_block", std::make_unique<ExtensionSpec::Version>(1, 0),
                    {ExtensionSpec::Component::kRuntime}));

  SourceInfo remapped = factory.RemapSourceInfo(info, 3);
  ASSERT_THAT(remapped.extensions(), SizeIs(1));
  EXPECT_EQ(remapped.extensions()[0].id(), "cel_block");
  EXPECT_EQ(remapped.extensions()[0].version().major(), 1);
}

TEST(OptimizerExprFactory, CopyAstSubtreeMergesMetadataTypesAndReferences) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(ValidationResult src_result,
                       compiler->Compile("[1].exists(x, x > 0)"));
  ASSERT_TRUE(src_result.IsValid());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> src_ast, src_result.ReleaseAst());
  src_ast->mutable_source_info().mutable_extensions().push_back(
      ExtensionSpec("test_ext", std::make_unique<ExtensionSpec::Version>(1, 0),
                    {ExtensionSpec::Component::kRuntime}));

  Ast basis;
  basis.mutable_root_expr().set_id(100);
  OptimizerExprFactory factory(std::move(basis));
  Ast& target_ast = factory.mutable_ast();

  ASSERT_OK_AND_ASSIGN(
      Expr copied, factory.CopyAstSubtree(*src_ast, target_ast, /*offset=*/10));
  EXPECT_GT(copied.id(), 100);
  EXPECT_TRUE(target_ast.source_info().macro_calls().contains(copied.id()));
  EXPECT_TRUE(target_ast.source_info().positions().contains(copied.id()));
  EXPECT_EQ(
      target_ast.source_info().positions().at(copied.id()),
      src_ast->source_info().positions().at(src_ast->root_expr().id()) + 10);
  ASSERT_THAT(target_ast.source_info().extensions(), SizeIs(1));
  EXPECT_EQ(target_ast.source_info().extensions()[0].id(), "test_ext");
  EXPECT_TRUE(target_ast.type_map().contains(copied.id()));
  EXPECT_FALSE(target_ast.reference_map().empty());

  // Second CopyAstSubtree produces disjoint IDs and deduplicates extensions.
  ASSERT_OK_AND_ASSIGN(Expr copied2, factory.CopyAstSubtree(
                                         *src_ast, target_ast, /*offset=*/20));
  EXPECT_NE(copied2.id(), copied.id());
  EXPECT_THAT(target_ast.source_info().extensions(), SizeIs(1));

  // Self-aliasing CopyAstSubtree (source_ast == target_ast) is safe.
  ASSERT_OK_AND_ASSIGN(Expr self_copied,
                       factory.CopyAstSubtree(target_ast, target_ast));
  EXPECT_NE(self_copied.id(), target_ast.root_expr().id());
}

TEST(OptimizerExprFactory, ExplicitSourceInfoOverloads) {
  TestOptimizerExprFactory factory;
  SourceInfo target_info;
  target_info.mutable_positions()[1] = 10;
  target_info.mutable_macro_calls()[1] =
      factory.NewCall("has", factory.NewIdent(1, "x"));
  target_info.mutable_macro_calls()[2] =
      factory.NewCall("outer", factory.NewUnspecified(1));

  // keep_metadata = true preserves positions[1] and macro_calls[1] while
  // updating outer macro reference.
  Expr idx = factory.NewBlockIndexIdent(0);
  factory.RecordReplacement(target_info, 1, idx, /*keep_metadata=*/true);
  EXPECT_TRUE(target_info.positions().contains(1));
  EXPECT_TRUE(target_info.macro_calls().contains(1));
  EXPECT_EQ(target_info.macro_calls().at(2).call_expr().args()[0].id(),
            idx.id());

  // keep_metadata = false prunes metadata and expands UnspecifiedExpr hole.
  SourceInfo target_info2;
  target_info2.mutable_positions()[1] = 10;
  target_info2.mutable_macro_calls()[1] =
      factory.NewCall("has", factory.NewIdent(1, "x"));
  target_info2.mutable_macro_calls()[2] =
      factory.NewCall("outer", factory.NewUnspecified(1));
  Expr replacement =
      factory.NewCall("_!=_", factory.NewIdent("x"), factory.NewNullConst());
  factory.RecordReplacement(target_info2, 1, replacement,
                            /*keep_metadata=*/false);
  EXPECT_FALSE(target_info2.positions().contains(1));
  EXPECT_FALSE(target_info2.macro_calls().contains(1));
  EXPECT_EQ(target_info2.macro_calls().at(2).call_expr().args()[0],
            replacement);

  // Explicit MergeSourceInfo does not mutate factory's own AST.
  SourceInfo external_info;
  SourceInfo incoming;
  incoming.mutable_positions()[7] = 77;
  ASSERT_THAT(factory.MergeSourceInfo(external_info, incoming), IsOk());
  EXPECT_EQ(external_info.positions().at(7), 77);
  EXPECT_FALSE(factory.ast().source_info().positions().contains(7));
}

TEST(OptimizerExprFactory, NewBlockAndIndexIdent) {
  OptimizerExprFactory factory;
  std::vector<ListExprElement> bindings;
  bindings.push_back(factory.NewListElement(factory.NewIntConst(42)));
  Expr block =
      factory.NewBlock(std::move(bindings), factory.NewBlockIndexIdent(0));
  ASSERT_TRUE(block.has_call_expr());
  EXPECT_EQ(block.call_expr().function(), "cel.@block");
  ASSERT_THAT(block.call_expr().args(), SizeIs(2));
  ASSERT_TRUE(block.call_expr().args()[0].has_list_expr());
  ASSERT_THAT(block.call_expr().args()[0].list_expr().elements(), SizeIs(1));
  ASSERT_TRUE(block.call_expr().args()[1].has_ident_expr());
  EXPECT_EQ(block.call_expr().args()[1].ident_expr().name(), "@index0");
}

TEST(OptimizerExprFactory, RemapSourceInfoCopiesMacroCallsInIdOrder) {
  constexpr int kMacroCount = 8;
  TestOptimizerExprFactory factory{Ast()};
  SourceInfo info;
  for (int i = 1; i <= kMacroCount; ++i) {
    // Old IDs 101..108 are copied to new IDs 1..8.
    Expr copied = factory.Copy(factory.NewIdent(100 + i, "foo"));
    ASSERT_EQ(copied.id(), i);
    // Each macro call holds a node that only exists in `macro_calls`.
    info.mutable_macro_calls()[100 + i] = factory.NewIdent(200 + i, "bar");
  }

  SourceInfo remapped = factory.RemapSourceInfo(info);

  ASSERT_THAT(remapped.macro_calls(), SizeIs(kMacroCount));
  for (int i = 1; i <= kMacroCount; ++i) {
    auto it = remapped.macro_calls().find(i);
    ASSERT_NE(it, remapped.macro_calls().end());
    EXPECT_EQ(it->second.id(), kMacroCount + i);
  }
}

TEST(OptimizerExprFactory, RecordReplacementWithReplacementKeepingOldId) {
  TestOptimizerExprFactory factory{Ast()};
  SourceInfo base_info;
  // macro_calls[20] is "baz(foo)", where "foo" has ID 10.
  base_info.mutable_macro_calls()[20] =
      factory.NewCall("baz", factory.NewIdent(10, "foo"));

  TestOptimizerExprFactory optimizer{Ast(Expr(), std::move(base_info))};

  // Replace ID 10 with "wrap(foo)", where the wrapped "foo" keeps ID 10.
  Expr replacement = factory.NewCall("wrap", factory.NewIdent(10, "foo"));
  optimizer.RecordReplacement(10, replacement, /*keep_metadata=*/true);

  auto it = optimizer.ast().source_info().macro_calls().find(20);
  ASSERT_NE(it, optimizer.ast().source_info().macro_calls().end());
  ASSERT_TRUE(it->second.has_call_expr());
  ASSERT_THAT(it->second.call_expr().args(), SizeIs(1));
  EXPECT_EQ(it->second.call_expr().args()[0], replacement);
}

TEST(OptimizerExprFactory, RecordReplacementReplacesEveryMatch) {
  TestOptimizerExprFactory factory{Ast()};
  SourceInfo base_info;
  // macro_calls[20] is "baz(foo, foo)", where both "foo" nodes have ID 10.
  base_info.mutable_macro_calls()[20] = factory.NewCall(
      "baz", factory.NewIdent(10, "foo"), factory.NewIdent(10, "foo"));

  TestOptimizerExprFactory optimizer{Ast(Expr(), std::move(base_info))};

  Expr replacement = factory.NewCall("wrap", factory.NewIdent(10, "foo"));
  optimizer.RecordReplacement(10, replacement, /*keep_metadata=*/true);

  auto it = optimizer.ast().source_info().macro_calls().find(20);
  ASSERT_NE(it, optimizer.ast().source_info().macro_calls().end());
  ASSERT_TRUE(it->second.has_call_expr());
  ASSERT_THAT(it->second.call_expr().args(), SizeIs(2));
  EXPECT_EQ(it->second.call_expr().args()[0], replacement);
  EXPECT_EQ(it->second.call_expr().args()[1], replacement);
}

TEST(OptimizerExprFactory, RecordReplacementWrappingMacroKeepsMacroHole) {
  TestOptimizerExprFactory factory{Ast()};
  SourceInfo base_info;
  // ID 10 is itself a macro expansion, referenced as a hole by macro_calls[20].
  base_info.mutable_macro_calls()[10] =
      factory.NewCall("inner", factory.NewIdent(11, "x"));
  base_info.mutable_macro_calls()[20] =
      factory.NewCall("outer", factory.NewUnspecified(10));

  TestOptimizerExprFactory optimizer{Ast(Expr(), std::move(base_info))};

  optimizer.RecordReplacement(
      10, factory.NewCall("wrap", factory.NewIdent(10, "expanded")),
      /*keep_metadata=*/true);

  const SourceInfo& result_info = optimizer.ast().source_info();
  EXPECT_NE(result_info.macro_calls().find(10),
            result_info.macro_calls().end());
  auto it = result_info.macro_calls().find(20);
  ASSERT_NE(it, result_info.macro_calls().end());
  ASSERT_TRUE(it->second.has_call_expr());
  ASSERT_THAT(it->second.call_expr().args(), SizeIs(1));
  const Expr& wrapped = it->second.call_expr().args()[0];
  ASSERT_TRUE(wrapped.has_call_expr());
  EXPECT_EQ(wrapped.call_expr().function(), "wrap");
  ASSERT_THAT(wrapped.call_expr().args(), SizeIs(1));
  EXPECT_EQ(wrapped.call_expr().args()[0], factory.NewUnspecified(10));
}

}  // namespace
}  // namespace cel
