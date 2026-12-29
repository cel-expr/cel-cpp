// Copyright 2024 Google LLC
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      https://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "cel-cpp/checker/internal/type_checker_impl.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/no_destructor.h"
#include "absl/base/nullability.h"
#include "absl/container/flat_hash_set.h"
#include "absl/log/absl_check.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/str_replace.h"
#include "cel/expr/conformance/proto2/test_all_types.pb.h"
#include "cel/expr/conformance/proto3/test_all_types.pb.h"
#include "cel-cpp/checker/checker_options.h"
#include "cel-cpp/checker/internal/test_ast_helpers.h"
#include "cel-cpp/checker/internal/type_check_env.h"
#include "cel-cpp/checker/type_check_issue.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/ast_proto.h"
#include "cel-cpp/common/container.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/format_type_name.h"
#include "cel-cpp/common/source.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/type_introspector.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/internal/testing_descriptor_pool.h"
#include "cel-cpp/parser/macro_registry.h"
#include "cel-cpp/parser/parser.h"
#include "cel-cpp/testutil/baseline_tests.h"
#include "cel-cpp/testutil/test_macros.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"
#include "google/protobuf/text_format.h"

namespace cel {
namespace checker_internal {

namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::cel::Reference;
using ::cel::expr::conformance::proto3::TestAllTypes;
using ::cel::internal::GetSharedTestingDescriptorPool;
using ::testing::_;
using ::testing::Contains;
using ::testing::ElementsAre;
using ::testing::Eq;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Not;
using ::testing::Pair;
using ::testing::Property;
using ::testing::SizeIs;

using AstType = cel::TypeSpec;
using Severity = TypeCheckIssue::Severity;

namespace testpb3 = ::cel::expr::conformance::proto3;
namespace testpb2 = ::cel::expr::conformance::proto2;

std::string SevString(Severity severity) {
  switch (severity) {
    case Severity::kDeprecated:
      return "Deprecated";
    case Severity::kError:
      return "Error";
    case Severity::kWarning:
      return "Warning";
    case Severity::kInformation:
      return "Information";
  }
}

}  // namespace
}  // namespace checker_internal

template <typename Sink>
void AbslStringify(Sink& sink, const TypeCheckIssue& issue) {
  absl::Format(&sink, "TypeCheckIssue(%s): %s",
               checker_internal::SevString(issue.severity()), issue.message());
}

namespace checker_internal {
namespace {

google::protobuf::Arena* absl_nonnull TestTypeArena() {
  static absl::NoDestructor<google::protobuf::Arena> kArena;
  return &(*kArena);
}

absl::StatusOr<std::unique_ptr<Ast>> MakeTestParsedAstWithMacros(
    absl::string_view expression, const cel::MacroRegistry& registry) {
  CEL_ASSIGN_OR_RETURN(
      auto source,
      cel::NewSource(expression, /*description=*/std::string(expression)));
  CEL_ASSIGN_OR_RETURN(auto parsed_expr, google::api::expr::parser::Parse(
                                             *source, registry,
                                             {.enable_optional_syntax = true}));
  return cel::CreateAstFromParsedExpr(parsed_expr);
}

FunctionDecl MakeIdentFunction() {
  auto decl = MakeFunctionDecl(
      "identity",
      MakeOverloadDecl("identity", TypeParamType("A"), TypeParamType("A")));
  ABSL_CHECK_OK(decl.status());
  return decl.value();
}

MATCHER_P2(IsIssueWithSubstring, severity, substring, "") {
  const TypeCheckIssue& issue = arg;
  if (issue.severity() == severity &&
      absl::StrContains(issue.message(), substring)) {
    return true;
  }

  *result_listener << "expected: " << SevString(severity) << " " << substring
                   << "\nactual: " << SevString(issue.severity()) << " "
                   << issue.message();

  return false;
}

MATCHER_P(IsVariableReference, var_name, "") {
  const Reference& reference = arg;
  if (reference.name() == var_name) {
    return true;
  }
  *result_listener << "expected: " << var_name
                   << "\nactual: " << reference.name();

  return false;
}

MATCHER_P2(IsFunctionReference, fn_name, overloads, "") {
  const Reference& reference = arg;

  absl::flat_hash_set<std::string> got_overload_set(
      reference.overload_id().begin(), reference.overload_id().end());
  absl::flat_hash_set<std::string> want_overload_set(overloads.begin(),
                                                     overloads.end());

  if (got_overload_set != want_overload_set) {
    *result_listener << "reference to " << fn_name << "\n"
                     << "expected overload_ids: "
                     << absl::StrJoin(want_overload_set, ",")
                     << "\nactual: " << absl::StrJoin(got_overload_set, ",");
  }

  return got_overload_set == want_overload_set;
}

absl::Status RegisterMinimalBuiltins(google::protobuf::Arena* absl_nonnull arena,
                                     TypeCheckEnv& env) {
  Type list_of_a = ListType(arena, TypeParamType("A"));

  FunctionDecl add_op;

  add_op.set_name("_+_");
  CEL_RETURN_IF_ERROR(add_op.AddOverload(
      MakeOverloadDecl("add_int_int", IntType(), IntType(), IntType())));
  CEL_RETURN_IF_ERROR(add_op.AddOverload(
      MakeOverloadDecl("add_uint_uint", UintType(), UintType(), UintType())));
  CEL_RETURN_IF_ERROR(add_op.AddOverload(MakeOverloadDecl(
      "add_double_double", DoubleType(), DoubleType(), DoubleType())));

  CEL_RETURN_IF_ERROR(add_op.AddOverload(
      MakeOverloadDecl("add_list", list_of_a, list_of_a, list_of_a)));

  FunctionDecl not_op;
  not_op.set_name("!_");
  CEL_RETURN_IF_ERROR(not_op.AddOverload(
      MakeOverloadDecl("logical_not",
                       /*return_type=*/BoolType{}, BoolType{})));
  FunctionDecl not_strictly_false;
  not_strictly_false.set_name("@not_strictly_false");
  CEL_RETURN_IF_ERROR(not_strictly_false.AddOverload(
      MakeOverloadDecl("not_strictly_false",
                       /*return_type=*/BoolType{}, DynType{})));
  FunctionDecl mult_op;
  mult_op.set_name("_*_");
  CEL_RETURN_IF_ERROR(mult_op.AddOverload(
      MakeOverloadDecl("mult_int_int",
                       /*return_type=*/IntType(), IntType(), IntType())));
  FunctionDecl or_op;
  or_op.set_name("_||_");
  CEL_RETURN_IF_ERROR(or_op.AddOverload(
      MakeOverloadDecl("logical_or",
                       /*return_type=*/BoolType{}, BoolType{}, BoolType{})));

  FunctionDecl and_op;
  and_op.set_name("_&&_");
  CEL_RETURN_IF_ERROR(and_op.AddOverload(
      MakeOverloadDecl("logical_and",
                       /*return_type=*/BoolType{}, BoolType{}, BoolType{})));

  FunctionDecl lt_op;
  lt_op.set_name("_<_");
  CEL_RETURN_IF_ERROR(lt_op.AddOverload(
      MakeOverloadDecl("lt_int_int",
                       /*return_type=*/BoolType{}, IntType(), IntType())));

  FunctionDecl gt_op;
  gt_op.set_name("_>_");
  CEL_RETURN_IF_ERROR(gt_op.AddOverload(
      MakeOverloadDecl("gt_int_int",
                       /*return_type=*/BoolType{}, IntType(), IntType())));

  FunctionDecl eq_op;
  eq_op.set_name("_==_");
  CEL_RETURN_IF_ERROR(eq_op.AddOverload(MakeOverloadDecl(
      "equals",
      /*return_type=*/BoolType{}, TypeParamType("A"), TypeParamType("A"))));

  FunctionDecl ne_op;
  ne_op.set_name("_!=_");
  CEL_RETURN_IF_ERROR(ne_op.AddOverload(MakeOverloadDecl(
      "not_equals",
      /*return_type=*/BoolType{}, TypeParamType("A"), TypeParamType("A"))));

  FunctionDecl ternary_op;
  ternary_op.set_name("_?_:_");
  CEL_RETURN_IF_ERROR(ternary_op.AddOverload(MakeOverloadDecl(
      "conditional",
      /*return_type=*/
      TypeParamType("A"), BoolType{}, TypeParamType("A"), TypeParamType("A"))));

  FunctionDecl index_op;
  index_op.set_name("_[_]");
  CEL_RETURN_IF_ERROR(index_op.AddOverload(MakeOverloadDecl(
      "index",
      /*return_type=*/
      TypeParamType("A"), ListType(arena, TypeParamType("A")), IntType())));
  CEL_RETURN_IF_ERROR(index_op.AddOverload(
      MakeOverloadDecl("index_map",
                       /*return_type=*/
                       TypeParamType("B"),
                       MapType(arena, TypeParamType("A"), TypeParamType("B")),
                       TypeParamType("A"))));

  FunctionDecl to_int;
  to_int.set_name("int");
  CEL_RETURN_IF_ERROR(to_int.AddOverload(
      MakeOverloadDecl("to_int",
                       /*return_type=*/IntType(), DynType())));

  FunctionDecl to_duration;
  to_duration.set_name("duration");
  CEL_RETURN_IF_ERROR(to_duration.AddOverload(
      MakeOverloadDecl("to_duration",
                       /*return_type=*/DurationType(), StringType())));

  FunctionDecl to_timestamp;
  to_timestamp.set_name("timestamp");
  CEL_RETURN_IF_ERROR(to_timestamp.AddOverload(
      MakeOverloadDecl("to_timestamp",
                       /*return_type=*/TimestampType(), IntType())));

  FunctionDecl to_dyn;
  to_dyn.set_name("dyn");
  CEL_RETURN_IF_ERROR(to_dyn.AddOverload(
      MakeOverloadDecl("to_dyn",
                       /*return_type=*/DynType(), TypeParamType("A"))));

  FunctionDecl to_type;
  to_type.set_name("type");
  CEL_RETURN_IF_ERROR(to_type.AddOverload(
      MakeOverloadDecl("to_type",
                       /*return_type=*/TypeType(arena, TypeParamType("A")),
                       TypeParamType("A"))));

  Type kParam(TypeParamType("T"));
  CEL_ASSIGN_OR_RETURN(
      auto block_decl,
      MakeFunctionDecl("cel.@block", MakeOverloadDecl("cel_block_list", kParam,
                                                      ListType(), kParam)));

  env.InsertFunctionIfAbsent(std::move(not_op));
  env.InsertFunctionIfAbsent(std::move(not_strictly_false));
  env.InsertFunctionIfAbsent(std::move(add_op));
  env.InsertFunctionIfAbsent(std::move(mult_op));
  env.InsertFunctionIfAbsent(std::move(or_op));
  env.InsertFunctionIfAbsent(std::move(and_op));
  env.InsertFunctionIfAbsent(std::move(lt_op));
  env.InsertFunctionIfAbsent(std::move(gt_op));
  env.InsertFunctionIfAbsent(std::move(to_int));
  env.InsertFunctionIfAbsent(std::move(eq_op));
  env.InsertFunctionIfAbsent(std::move(ne_op));
  env.InsertFunctionIfAbsent(std::move(ternary_op));
  env.InsertFunctionIfAbsent(std::move(index_op));
  env.InsertFunctionIfAbsent(std::move(to_dyn));
  env.InsertFunctionIfAbsent(std::move(to_type));
  env.InsertFunctionIfAbsent(std::move(to_duration));
  env.InsertFunctionIfAbsent(std::move(to_timestamp));
  env.InsertFunctionIfAbsent(std::move(block_decl));

  return absl::OkStatus();
}

TEST(TypeCheckerImplTest, SmokeTest) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("1 + 2"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
}

TEST(TypeCheckerImplTest, BlockMacroSupport) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  MacroRegistry registry;
  ASSERT_THAT(cel::test::RegisterTestMacros(registry), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(
      auto ast,
      MakeTestParsedAstWithMacros(
          "cel.block([1, 2], cel.index(0) + cel.index(1))", registry));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());
  EXPECT_THAT(result.GetIssues(), IsEmpty());

  // Overall type should be int.
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  auto root_id = checked_ast->root_expr().id();
  EXPECT_EQ(checked_ast->type_map().at(root_id).primitive(),
            PrimitiveType::kInt64);
}

TEST(TypeCheckerImplTest, BlockMacroSupportMixedTypes) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  MacroRegistry registry;
  ASSERT_THAT(cel::test::RegisterTestMacros(registry), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(
      auto ast, MakeTestParsedAstWithMacros("cel.block([1, 'a'], cel.index(1))",
                                            registry));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());
  EXPECT_THAT(result.GetIssues(), IsEmpty());

  // cel.index(1) refers to 'a' which is string.
  // So overall type should be string.
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  auto root_id = checked_ast->root_expr().id();
  EXPECT_EQ(checked_ast->type_map().at(root_id).primitive(),
            PrimitiveType::kString);
}

TEST(TypeCheckerImplTest, BadIndex) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  MacroRegistry registry;
  ASSERT_THAT(cel::test::RegisterTestMacros(registry), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(
      auto ast, MakeTestParsedAstWithMacros("cel.block([1, 'a'], cel.index(2))",
                                            registry));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.FormatError(),
              HasSubstr("undeclared reference to '@index2' (in container"));
}

TEST(TypeCheckerImplTest, SimpleIdentsResolved) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("y", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x + y"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
}

TEST(TypeCheckerImplTest, ReportMissingIdentDecl) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x + y"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());

  EXPECT_THAT(result.GetIssues(),
              ElementsAre(IsIssueWithSubstring(Severity::kError,
                                               "undeclared reference to 'y'")));
}

TEST(TypeCheckerImplTest, ErrorLimitInclusive) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  CheckerOptions options;
  options.max_error_issues = 1;

  TypeCheckerImpl impl(std::move(env), options);
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("1 + y"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              ElementsAre(IsIssueWithSubstring(Severity::kError,
                                               "undeclared reference to 'y'")));
  ASSERT_OK_AND_ASSIGN(ast, MakeTestParsedAst("x + y + z"));
  ASSERT_OK_AND_ASSIGN(result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(
      result.GetIssues(),
      ElementsAre(
          IsIssueWithSubstring(Severity::kError, "undeclared reference to 'x'"),
          IsIssueWithSubstring(Severity::kError, "undeclared reference to 'y'"),
          IsIssueWithSubstring(Severity::kError,
                               "maximum number of ERROR issues exceeded: 1")));
}

MATCHER_P3(IsIssueWithLocation, line, column, message, "") {
  const TypeCheckIssue& issue = arg;
  if (issue.location().line == line && issue.location().column == column &&
      absl::StrContains(issue.message(), message)) {
    return true;
  }
  return false;
}

TEST(TypeCheckerImplTest, LocationCalculation) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto source, NewSource("a ||\n"
                                              "b ||\n"
                                              " c ||\n"
                                              " d"));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst(source->content().ToString()));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());

  EXPECT_THAT(
      result.GetIssues(),
      ElementsAre(IsIssueWithLocation(1, 0, "undeclared reference to 'a'"),
                  IsIssueWithLocation(2, 0, "undeclared reference to 'b'"),
                  IsIssueWithLocation(3, 1, "undeclared reference to 'c'"),
                  IsIssueWithLocation(4, 1, "undeclared reference to 'd'")))
      << absl::StrJoin(result.GetIssues(), "\n",
                       [&](std::string* out, const TypeCheckIssue& issue) {
                         absl::StrAppend(out, issue.ToDisplayString(*source));
                       });
}

TEST(TypeCheckerImplTest, QualifiedIdentsResolved) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x.y", IntType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("x.z", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x.y + x.z"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
}

TEST(TypeCheckerImplTest, ReportMissingQualifiedIdentDecl) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("y.x"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());

  EXPECT_THAT(result.GetIssues(),
              ElementsAre(IsIssueWithSubstring(
                  Severity::kError, "undeclared reference to 'y.x'")));
}

TEST(TypeCheckerImplTest, ResolveMostQualfiedIdent) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("x.y", MapType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x.y.z"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_THAT(checked_ast->reference_map(),
              Contains(Pair(_, IsVariableReference("x.y"))));
}

TEST(TypeCheckerImplTest, MemberFunctionCallResolved) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));

  env.InsertVariableIfAbsent(MakeVariableDecl("y", IntType()));
  FunctionDecl foo;
  foo.set_name("foo");
  ASSERT_THAT(foo.AddOverload(MakeMemberOverloadDecl("int_foo_int",
                                                     /*return_type=*/IntType(),
                                                     IntType(), IntType())),
              IsOk());
  env.InsertFunctionIfAbsent(std::move(foo));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x.foo(y)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
}

TEST(TypeCheckerImplTest, MemberFunctionCallNotDeclared) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("y", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x.foo(y)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());

  EXPECT_THAT(result.GetIssues(),
              ElementsAre(IsIssueWithSubstring(
                  Severity::kError, "undeclared reference to 'foo'")));
}

TEST(TypeCheckerImplTest, FunctionShapeMismatch) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  // foo(int, int) -> int
  ASSERT_OK_AND_ASSIGN(
      auto foo,
      MakeFunctionDecl("foo", MakeOverloadDecl("foo_int_int", IntType(),
                                               IntType(), IntType())));
  env.InsertFunctionIfAbsent(foo);
  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("foo(1, 2, 3)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());

  EXPECT_THAT(result.GetIssues(),
              ElementsAre(IsIssueWithSubstring(
                  Severity::kError, "undeclared reference to 'foo'")));
}

TEST(TypeCheckerImplTest, NamespaceFunctionCallResolved) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  // Variables
  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("y", IntType()));

  // add x.foo as a namespaced function.
  FunctionDecl foo;
  foo.set_name("x.foo");
  ASSERT_THAT(
      foo.AddOverload(MakeOverloadDecl("x_foo_int",
                                       /*return_type=*/IntType(), IntType())),
      IsOk());
  env.InsertFunctionIfAbsent(std::move(foo));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x.foo(y)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());
  EXPECT_THAT(result.GetIssues(), IsEmpty());

  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_TRUE(checked_ast->root_expr().has_call_expr())
      << absl::StrCat("kind: ", checked_ast->root_expr().kind().index());
  EXPECT_EQ(checked_ast->root_expr().call_expr().function(), "x.foo");
  EXPECT_FALSE(checked_ast->root_expr().call_expr().has_target());
}

TEST(TypeCheckerImplTest, NamespacedFunctionSkipsFieldCheck) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  // Variables
  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));

  // add x.foo as a namespaced function.
  FunctionDecl foo;
  foo.set_name("x.y.foo");
  ASSERT_THAT(
      foo.AddOverload(MakeOverloadDecl("x_y_foo_int",
                                       /*return_type=*/IntType(), IntType())),
      IsOk());
  env.InsertFunctionIfAbsent(std::move(foo));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x.y.foo(x)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());
  EXPECT_THAT(result.GetIssues(), IsEmpty());

  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_TRUE(checked_ast->root_expr().has_call_expr())
      << absl::StrCat("kind: ", checked_ast->root_expr().kind().index());
  EXPECT_EQ(checked_ast->root_expr().call_expr().function(), "x.y.foo");
  EXPECT_FALSE(checked_ast->root_expr().call_expr().has_target());
}

TEST(TypeCheckerImplTest, NamespacedFunctionWithAbbreviation) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  // Variables
  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));

  FunctionDecl foo;
  foo.set_name("x.y.foo");
  ASSERT_THAT(
      foo.AddOverload(MakeOverloadDecl("x_y_foo_int",
                                       /*return_type=*/IntType(), IntType())),
      IsOk());
  env.InsertFunctionIfAbsent(std::move(foo));
  env.set_container(*MakeExpressionContainer("", "x.y.foo"));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("foo(x)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());
  EXPECT_THAT(result.GetIssues(), IsEmpty());

  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_TRUE(checked_ast->root_expr().has_call_expr())
      << absl::StrCat("kind: ", checked_ast->root_expr().kind().index());
  EXPECT_EQ(checked_ast->root_expr().call_expr().function(), "x.y.foo");
  EXPECT_FALSE(checked_ast->root_expr().call_expr().has_target());
}

TEST(TypeCheckerImplTest, MixedListTypeToDyn) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("[1, 'a']"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
  EXPECT_TRUE(
      result.GetAst()->type_map().at(1).list_type().elem_type().has_dyn());
}

TEST(TypeCheckerImplTest, FreeListTypeToDyn) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("[]"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
  EXPECT_TRUE(
      result.GetAst()->type_map().at(1).list_type().elem_type().has_dyn());
}

TEST(TypeCheckerImplTest, FreeMapValueTypeToDyn) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("{}.field"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
  auto root_id = result.GetAst()->root_expr().id();
  EXPECT_TRUE(result.GetAst()->type_map().at(root_id).has_dyn());
}

TEST(TypeCheckerImplTest, FreeMapTypeToDyn) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("{}"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_TRUE(checked_ast->type_map().at(1).map_type().key_type().has_dyn());
  EXPECT_TRUE(checked_ast->type_map().at(1).map_type().value_type().has_dyn());
}

struct TypeDecayTestCase {
  std::string expr;
  std::string expected_type;
  // If set, the expression is expected to fail type checking with an error
  // containing this substring.
  std::string error_substring = "";
};

class TypeDecayTest : public testing::TestWithParam<TypeDecayTestCase> {};

TEST_P(TypeDecayTest, Check) {
  const TypeDecayTestCase& test_case = GetParam();
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  google::protobuf::LinkMessageReflection<testpb3::TestAllTypes>();
  ASSERT_TRUE(env.InsertVariableIfAbsent(MakeVariableDecl(
      "test_msg", MessageType(testpb3::TestAllTypes::descriptor()))));
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst(test_case.expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       impl.Check(std::move(ast), &arena));

  if (!test_case.error_substring.empty()) {
    EXPECT_FALSE(result.IsValid());
    EXPECT_THAT(result.FormatError(), HasSubstr(test_case.error_substring));
    return;
  }
  ASSERT_TRUE(result.IsValid()) << result.FormatError();
  auto it = result.GetResolvedTypeMap().find(result.GetAst()->root_expr().id());
  ASSERT_TRUE(it != result.GetResolvedTypeMap().end());
  EXPECT_EQ(FormatTypeName(it->second), test_case.expected_type);
}

INSTANTIATE_TEST_SUITE_P(
    TypeDecayTest, TypeDecayTest,
    testing::Values(
        TypeDecayTestCase{"[type(1), type(2)]", "list(type(int))"},
        TypeDecayTestCase{"[type(1), type(true)]", "list(type(dyn))"},
        TypeDecayTestCase{"[type(1), type(true), type(1u)]", "list(type(dyn))"},
        TypeDecayTestCase{"true ? type(1) : type(1u)", "type(dyn)"},
        TypeDecayTestCase{"[[type(1)], [type(1u)]]", "list(list(type(dyn)))"},
        TypeDecayTestCase{"[type([]), type(1)]", "list(type(dyn))"},
        TypeDecayTestCase{"[type(1), type([])]", "list(type(dyn))"},
        TypeDecayTestCase{"type(1) == type('a')", "bool"},
        // Comparing with type(dyn(...)) doesn't change an element type that was
        // already inferred from an earlier subexpression.
        TypeDecayTestCase{
            "[type([])].map(t, (t == type([1]) && t == type(dyn(1))) ? t : t)",
            "list(type(list(int)))"},
        // type(dyn(...)) is compared while the element type is still free, and
        // leaves it free: it is inferred from the later comparison.
        TypeDecayTestCase{
            "[type([])].map(t, (t == type(dyn(1)) && t == type([1])) ? t : t)",
            "list(type(list(int)))"},
        TypeDecayTestCase{
            "[type([])].map(t, (type(dyn(1)) == t && t == type([1])) ? t : t)",
            "list(type(list(int)))"},
        // type(dyn) absorbs any other type(...), in either order.
        TypeDecayTestCase{"[type(1), type(dyn(1))]", "list(type(dyn))"},
        TypeDecayTestCase{"[type(dyn(1)), type(1)]", "list(type(dyn))"},
        TypeDecayTestCase{"true ? type([1]) : type(dyn(1))", "type(dyn)"},
        TypeDecayTestCase{"true ? type(dyn(1)) : type([1])", "type(dyn)"},
        // type(dyn) doesn't constrain the parameter of the other type(...):
        // the element type is inferred from the later comparison.
        TypeDecayTestCase{
            "[].map(x, (type(x) == type(dyn(1)) && x == 1) ? x : x)",
            "list(int)"},
        TypeDecayTestCase{
            "[].map(x, (type(dyn(1)) == type(x) && x == 1) ? x : x)",
            "list(int)"},
        // The type(...) parameters are joined, independent of the order.
        TypeDecayTestCase{"[type(null), type(test_msg.single_int64_wrapper)]",
                          "list(type(wrapper(int)))"},
        TypeDecayTestCase{"[type(test_msg.single_int64_wrapper), type(null)]",
                          "list(type(wrapper(int)))"},
        TypeDecayTestCase{
            "true ? type(null) : type(test_msg.single_int64_wrapper)",
            "type(wrapper(int))"},
        TypeDecayTestCase{
            "true ? type(test_msg.single_int64_wrapper) : type(null)",
            "type(wrapper(int))"},
        TypeDecayTestCase{"[type(1), type(test_msg.single_int64_wrapper)]",
                          "list(type(wrapper(int)))"},
        TypeDecayTestCase{"[type(test_msg.single_int64_wrapper), type(1)]",
                          "list(type(wrapper(int)))"},
        TypeDecayTestCase{"[type(test_msg.repeated_nested_enum[0]), "
                          "type(test_msg.single_int64_wrapper)]",
                          "list(type(wrapper(int)))"},
        TypeDecayTestCase{"[type(test_msg.single_int64_wrapper), "
                          "type(test_msg.repeated_nested_enum[0])]",
                          "list(type(wrapper(int)))"},
        TypeDecayTestCase{
            "[cel.expr.conformance.proto3.TestAllTypes.NestedEnum, "
            "type(test_msg.single_int64_wrapper)]",
            "list(type(wrapper(int)))"},
        TypeDecayTestCase{
            "[cel.expr.conformance.proto3.TestAllTypes.NestedEnum, "
            "cel.expr.conformance.proto3.GlobalEnum]",
            "list(type(int))"},
        TypeDecayTestCase{"[type([dyn(1)]), type([1])]",
                          "list(type(list(dyn)))"},
        TypeDecayTestCase{"[type([1]), type([dyn(1)])]",
                          "list(type(list(dyn)))"},
        TypeDecayTestCase{"[type({dyn(1): 1}), type({'a': dyn(1)})]",
                          "list(type(map(dyn, dyn)))"},
        TypeDecayTestCase{"[type({'a': dyn(1)}), type({dyn(1): 1})]",
                          "list(type(map(dyn, dyn)))"},
        TypeDecayTestCase{"[type(null), type(test_msg.single_duration)]",
                          "list(type(google.protobuf.Duration))"},
        TypeDecayTestCase{"[type(test_msg.single_duration), type(null)]",
                          "list(type(google.protobuf.Duration))"},
        TypeDecayTestCase{"[type(type(1)), type(type('a'))]",
                          "list(type(type(dyn)))"},
        // Any is only kept when joined with itself.
        TypeDecayTestCase{"[type(test_msg.single_any), type(1)]",
                          "list(type(dyn))"},
        TypeDecayTestCase{"[type(1), type(test_msg.single_any)]",
                          "list(type(dyn))"},
        TypeDecayTestCase{"[{1: type(1)}, {1: type(1u)}]",
                          "list(map(int, type(dyn)))"},
        TypeDecayTestCase{"true ? {1: type(1)} : {1: type(1u)}",
                          "map(int, type(dyn))"},
        // Mismatched non-type(...) parameters do not unify, even if sibling
        // type(...) parameters decay.
        TypeDecayTestCase{"[{1: type(1)}, {'a': type(1u)}]", "list(dyn)"},
        TypeDecayTestCase{"true ? {1: type(1)} : {'a': type(1u)}", "",
                          "no matching overload for '_?_:_'"},
        TypeDecayTestCase{"{1: type(1)} == {'a': type(1u)}", "",
                          "no matching overload for '_==_'"},
        TypeDecayTestCase{"[{1: type(1)}] == [{'a': type(1u)}]", "",
                          "no matching overload for '_==_'"},
        TypeDecayTestCase{"true ? [{1: type(1)}] : [{'a': type(1u)}]", "",
                          "no matching overload for '_?_:_'"}));

// Builds expressions with unique ids for hand-constructed test ASTs.
class TestExprBuilder {
 public:
  Expr IntConst(int64_t value) {
    Expr expr = NewExpr();
    expr.mutable_const_expr().set_int_value(value);
    return expr;
  }

  Expr BoolConst(bool value) {
    Expr expr = NewExpr();
    expr.mutable_const_expr().set_bool_value(value);
    return expr;
  }

  Expr StringConst(absl::string_view value) {
    Expr expr = NewExpr();
    expr.mutable_const_expr().set_string_value(value);
    return expr;
  }

  Expr Ident(absl::string_view name) {
    Expr expr = NewExpr();
    expr.mutable_ident_expr().set_name(name);
    return expr;
  }

  template <typename... Args>
  Expr Call(absl::string_view function, Args&&... args) {
    Expr expr = NewExpr();
    CallExpr& call = expr.mutable_call_expr();
    call.set_function(function);
    ((call.add_args() = std::forward<Args>(args)), ...);
    return expr;
  }

  template <typename... Args>
  Expr List(Args&&... elements) {
    Expr expr = NewExpr();
    ListExpr& list = expr.mutable_list_expr();
    (list.add_elements().set_expr(std::forward<Args>(elements)), ...);
    return expr;
  }

  // Builds a comprehension over the range `[1, 2]` (iteration variable `i`)
  // with the given accu_init, loop_condition and loop_step, and result
  // `__result__`.
  std::unique_ptr<Ast> ComprehensionAst(Expr accu_init, Expr loop_condition,
                                        Expr loop_step) {
    Expr result = Ident("__result__");
    return ComprehensionAst(std::move(accu_init), std::move(loop_condition),
                            std::move(loop_step), std::move(result));
  }

  // Builds a comprehension over the range `[1, 2]` (iteration variable `i`,
  // accumulator `__result__`) with the given accu_init, loop_condition,
  // loop_step and result.
  std::unique_ptr<Ast> ComprehensionAst(Expr accu_init, Expr loop_condition,
                                        Expr loop_step, Expr result) {
    Expr expr = NewExpr();
    ComprehensionExpr& comprehension = expr.mutable_comprehension_expr();
    comprehension.set_iter_var("i");
    comprehension.set_iter_range(List(IntConst(1), IntConst(2)));
    comprehension.set_accu_var("__result__");
    comprehension.set_accu_init(std::move(accu_init));
    comprehension.set_loop_condition(std::move(loop_condition));
    comprehension.set_loop_step(std::move(loop_step));
    comprehension.set_result(std::move(result));
    return std::make_unique<Ast>(std::move(expr), SourceInfo());
  }

 private:
  Expr NewExpr() {
    Expr expr;
    expr.set_id(next_id_++);
    return expr;
  }

  int64_t next_id_ = 1;
};

TEST(TypeCheckerImplTest, ComprehensionLoopConditionNotBool) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));

  TestExprBuilder b;
  std::unique_ptr<Ast> ast =
      b.ComprehensionAst(/*accu_init=*/b.IntConst(0),
                         /*loop_condition=*/b.IntConst(1),
                         /*loop_step=*/b.IntConst(1));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              Contains(IsIssueWithSubstring(
                  Severity::kError, "expected type 'bool' but found 'int'")));
}

TEST(TypeCheckerImplTest, ComprehensionLoopConditionDynIsAccepted) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));

  TestExprBuilder b;
  std::unique_ptr<Ast> ast = b.ComprehensionAst(
      /*accu_init=*/b.IntConst(0),
      /*loop_condition=*/b.Call("dyn", b.BoolConst(true)),
      /*loop_step=*/b.IntConst(1));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
  EXPECT_TRUE(result.IsValid()) << result.FormatError();
}

TEST(TypeCheckerImplTest, ComprehensionLoopStepTypeMismatch) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));

  TestExprBuilder b;
  std::unique_ptr<Ast> ast =
      b.ComprehensionAst(/*accu_init=*/b.IntConst(0),
                         /*loop_condition=*/b.BoolConst(true),
                         /*loop_step=*/b.StringConst("a"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              Contains(IsIssueWithSubstring(
                  Severity::kError, "expected type 'int' but found 'string'")));
}

TEST(TypeCheckerImplTest, ComprehensionLoopStepErrorNoDuplicateIssue) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));

  // The loop step does not type check, so its type is an error (a wildcard);
  // only the original issue should be reported.
  TestExprBuilder b;
  std::unique_ptr<Ast> ast =
      b.ComprehensionAst(/*accu_init=*/b.IntConst(0),
                         /*loop_condition=*/b.BoolConst(true),
                         /*loop_step=*/b.Ident("undeclared"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              ElementsAre(IsIssueWithSubstring(Severity::kError,
                                               "undeclared reference")));
}

TEST(TypeCheckerImplTest, MalformedComprehensionMissingFields) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));

  TestExprBuilder b;
  std::unique_ptr<Ast> ast =
      b.ComprehensionAst(/*accu_init=*/b.IntConst(0),
                         /*loop_condition=*/b.BoolConst(true),
                         /*loop_step=*/b.IntConst(1));
  ComprehensionExpr& comprehension =
      ast->mutable_root_expr().mutable_comprehension_expr();
  (void)comprehension.release_accu_var();
  (void)comprehension.release_accu_init();
  (void)comprehension.release_loop_step();

  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              Contains(IsIssueWithSubstring(
                  Severity::kError,
                  "malformed comprehension: missing accu_var, accu_init, "
                  "loop_step")));
}

TEST(TypeCheckerImplTest, MalformedComprehensionMissingIterVarAndRange) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));

  TestExprBuilder b;
  std::unique_ptr<Ast> ast =
      b.ComprehensionAst(/*accu_init=*/b.IntConst(0),
                         /*loop_condition=*/b.BoolConst(true),
                         /*loop_step=*/b.IntConst(1));
  ComprehensionExpr& comprehension =
      ast->mutable_root_expr().mutable_comprehension_expr();
  (void)comprehension.release_iter_var();
  (void)comprehension.release_iter_range();
  (void)comprehension.release_loop_condition();
  (void)comprehension.release_result();

  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              Contains(IsIssueWithSubstring(
                  Severity::kError,
                  "malformed comprehension: missing iter_var, iter_range, "
                  "loop_condition, result")));
}

// Equivalent to `[1, 2].fold([], true, [@accu], @accu)`: the loop step wraps
// the accumulator in a list, which would require a recursive type
// (list(T) where T = list(T)), so the loop step is not assignable.
TEST(TypeCheckerImplTest, ComprehensionRecursiveAccumulatorIsError) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));

  TestExprBuilder b;
  std::unique_ptr<Ast> ast =
      b.ComprehensionAst(/*accu_init=*/b.List(),
                         /*loop_condition=*/b.BoolConst(true),
                         /*loop_step=*/b.List(b.Ident("__result__")));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              Contains(IsIssueWithSubstring(Severity::kError,
                                            "expected type 'list(dyn)' but "
                                            "found 'list(list(dyn))'")));
}

// For a bind-shaped comprehension (loop step is the accumulator), references
// to the accumulator in the result are inferred independently.
TEST(TypeCheckerImplTest, BindShapedComprehensionAccumulatorIsGeneralized) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  CheckerOptions options;
  options.use_polymorphic_bind = true;
  TypeCheckerImpl impl(std::move(env), options);

  // [__result__ + [1], __result__ + ['a']]
  TestExprBuilder b;
  Expr result_expr =
      b.List(b.Call("_+_", b.Ident("__result__"), b.List(b.IntConst(1))),
             b.Call("_+_", b.Ident("__result__"), b.List(b.StringConst("a"))));
  std::unique_ptr<Ast> ast = b.ComprehensionAst(
      /*accu_init=*/b.List(), /*loop_condition=*/b.BoolConst(false),
      /*loop_step=*/b.Ident("__result__"), std::move(result_expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       impl.Check(std::move(ast), &arena));
  ASSERT_TRUE(result.IsValid()) << result.FormatError();
  const Expr& root = result.GetAst()->root_expr();
  EXPECT_EQ(FormatTypeName(result.GetResolvedTypeMap().at(root.id())),
            "list(dyn)");
  // The accumulator init is not constrained by the references.
  EXPECT_EQ(FormatTypeName(result.GetResolvedTypeMap().at(
                root.comprehension_expr().accu_init().id())),
            "list(dyn)");
}

// Without CheckerOptions::use_polymorphic_bind, references to the accumulator
// of a bind-shaped comprehension share its type params.
TEST(TypeCheckerImplTest,
     BindShapedComprehensionAccumulatorNotGeneralizedByDefault) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));

  // [__result__ + [1], __result__ + ['a']]
  TestExprBuilder b;
  Expr result_expr =
      b.List(b.Call("_+_", b.Ident("__result__"), b.List(b.IntConst(1))),
             b.Call("_+_", b.Ident("__result__"), b.List(b.StringConst("a"))));
  std::unique_ptr<Ast> ast = b.ComprehensionAst(
      /*accu_init=*/b.List(), /*loop_condition=*/b.BoolConst(false),
      /*loop_step=*/b.Ident("__result__"), std::move(result_expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              Contains(IsIssueWithSubstring(Severity::kError,
                                            "no matching overload for '_+_'")));
}

// Other comprehensions keep a single (monomorphic) accumulator type, even if
// the loop step leaves it unconstrained.
TEST(TypeCheckerImplTest, NonBindComprehensionAccumulatorIsNotGeneralized) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));

  // loop step: __result__ + []
  // result: [__result__ + [1], __result__ + ['a']]
  TestExprBuilder b;
  Expr result_expr =
      b.List(b.Call("_+_", b.Ident("__result__"), b.List(b.IntConst(1))),
             b.Call("_+_", b.Ident("__result__"), b.List(b.StringConst("a"))));
  std::unique_ptr<Ast> ast = b.ComprehensionAst(
      /*accu_init=*/b.List(), /*loop_condition=*/b.BoolConst(true),
      /*loop_step=*/b.Call("_+_", b.Ident("__result__"), b.List()),
      std::move(result_expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              Contains(IsIssueWithSubstring(Severity::kError,
                                            "no matching overload for '_+_'")));
}

TEST(TypeCheckerImplTest, MapTypeWithMixedKeys) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("{'a': 1, 2: 3}"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
  const auto* checked_ast = result.GetAst();
  EXPECT_TRUE(checked_ast->type_map().at(1).map_type().key_type().has_dyn());
  EXPECT_EQ(checked_ast->type_map().at(1).map_type().value_type().primitive(),
            PrimitiveType::kInt64);
}

TEST(TypeCheckerImplTest, MapTypeUnsupportedKeyWarns) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("{{}: 'a'}"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(),
              ElementsAre(IsIssueWithSubstring(Severity::kWarning,
                                               "unsupported map key type:")));
}

TEST(TypeCheckerImplTest, MapTypeWithMixedValues) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("{'a': 1, 'b': '2'}"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_EQ(checked_ast->type_map().at(1).map_type().key_type().primitive(),
            PrimitiveType::kString);
  EXPECT_TRUE(checked_ast->type_map().at(1).map_type().value_type().has_dyn());
}

TEST(TypeCheckerImplTest, ComprehensionVariablesResolved) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("[1, 2, 3].exists(x, x * x > 10)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
}

TEST(TypeCheckerImplTest, MapComprehensionVariablesResolved) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("{1: 3, 2: 4}.exists(x, x == 2)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
}

TEST(TypeCheckerImplTest, NestedComprehensions) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(
      auto ast,
      MakeTestParsedAst("[1, 2].all(x, ['1', '2'].exists(y, int(y) == x))"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
}

TEST(TypeCheckerImplTest, ComprehensionVarsShadowNamespacePriorityRules) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  env.set_container(*MakeExpressionContainer("com"));
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  // Namespace compre var shadows com.x
  env.InsertVariableIfAbsent(MakeVariableDecl("com.x", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("['1', '2'].exists(x, x == '2')"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_THAT(checked_ast->reference_map(),
              Not(Contains(Pair(_, IsVariableReference("com.x")))));
}

TEST(TypeCheckerImplTest, ComprehensionVarsShadowsQualifiedIdent) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x.y", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("[{'y': '2'}].all(x, x.y == '2')"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_THAT(checked_ast->reference_map(),
              Not(Contains(Pair(_, IsVariableReference("x.y")))));
}

TEST(TypeCheckerImplTest, ComprehensionVarsShadowsQualifiedIdentTypeError) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x.y", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("[0].all(x, x.y == 0)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());

  EXPECT_THAT(
      result.FormatError(),
      HasSubstr("type 'int' cannot be the operand of a select operation"));
}

TEST(TypeCheckerImplTest, ComprehensionVarsDisamgiguatesQualifiedIdent) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x.y", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("[{'y': 0}].all(x, .x.y == 2)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_THAT(checked_ast->reference_map(),
              Contains(Pair(_, IsVariableReference(".x.y"))));
}

TEST(TypeCheckerImplTest, ComprehensionVarsDisamgiguatesQualifiedIdentMixed) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x.y", StringType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("[{'y': 0}].all(x, .x.y != x.y)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(
      result.FormatError(),
      HasSubstr("no matching overload for '_!=_' applied to '(string, int)'"));
}

TEST(TypeCheckerImplTest, ComprehensionVarsDisamgiguatesIdent) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("['foo'].all(x, .x == 2)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_THAT(checked_ast->reference_map(),
              Contains(Pair(_, IsVariableReference(".x"))));
}

TEST(TypeCheckerImplTest, ComprehensionVarsCyclicParamAssignability) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  // This is valid because the list construction in the transform will resolve
  // to list(dyn) since candidates E1 -> E2 and list(E1) -> E2 don't agree.
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("[].map(c, [ c, [c] ])"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());

  // Remainder are conceptually the same, but confirm generality.
  ASSERT_OK_AND_ASSIGN(ast, MakeTestParsedAst("[].map(c, [ c, [[c]] ])"));
  ASSERT_OK_AND_ASSIGN(result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  ASSERT_OK_AND_ASSIGN(ast, MakeTestParsedAst("[].map(c, [ [c], [[c]] ])"));
  ASSERT_OK_AND_ASSIGN(result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  ASSERT_OK_AND_ASSIGN(ast, MakeTestParsedAst("[].map(c, [ c, c ])"));
  ASSERT_OK_AND_ASSIGN(result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  ASSERT_OK_AND_ASSIGN(ast, MakeTestParsedAst("[].map(c, [ [c], c ])"));
  ASSERT_OK_AND_ASSIGN(result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  ASSERT_OK_AND_ASSIGN(ast, MakeTestParsedAst("[].map(c, [ [[c]], c ])"));
  ASSERT_OK_AND_ASSIGN(result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  ASSERT_OK_AND_ASSIGN(ast, MakeTestParsedAst("[].map(c, [ c, type(c) ])"));
  ASSERT_OK_AND_ASSIGN(result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());
}

struct PrimitiveLiteralsTestCase {
  std::string expr;
  PrimitiveType expected_type;
};

class PrimitiveLiteralsTest
    : public testing::TestWithParam<PrimitiveLiteralsTestCase> {};

TEST_P(PrimitiveLiteralsTest, LiteralsTypeInferred) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  const PrimitiveLiteralsTestCase& test_case = GetParam();
  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst(test_case.expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_EQ(checked_ast->mutable_type_map()[1].primitive(),
            test_case.expected_type);
}

INSTANTIATE_TEST_SUITE_P(PrimitiveLiteralsTests, PrimitiveLiteralsTest,
                         ::testing::Values(
                             PrimitiveLiteralsTestCase{
                                 .expr = "1",
                                 .expected_type = PrimitiveType::kInt64,
                             },
                             PrimitiveLiteralsTestCase{
                                 .expr = "1.0",
                                 .expected_type = PrimitiveType::kDouble,
                             },
                             PrimitiveLiteralsTestCase{
                                 .expr = "1u",
                                 .expected_type = PrimitiveType::kUint64,
                             },
                             PrimitiveLiteralsTestCase{
                                 .expr = "'string'",
                                 .expected_type = PrimitiveType::kString,
                             },
                             PrimitiveLiteralsTestCase{
                                 .expr = "b'bytes'",
                                 .expected_type = PrimitiveType::kBytes,
                             },
                             PrimitiveLiteralsTestCase{
                                 .expr = "false",
                                 .expected_type = PrimitiveType::kBool,
                             }));
struct AstTypeConversionTestCase {
  Type decl_type;
  TypeSpec expected_type;
};

class AstTypeConversionTest
    : public testing::TestWithParam<AstTypeConversionTestCase> {};

TEST_P(AstTypeConversionTest, TypeConversion) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_TRUE(
      env.InsertVariableIfAbsent(MakeVariableDecl("x", GetParam().decl_type)));
  const AstTypeConversionTestCase& test_case = GetParam();
  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_EQ(checked_ast->mutable_type_map()[1], test_case.expected_type)
      << GetParam().decl_type.DebugString();
}

INSTANTIATE_TEST_SUITE_P(
    Primitives, AstTypeConversionTest,
    ::testing::Values(
        AstTypeConversionTestCase{
            .decl_type = NullType(),
            .expected_type = AstType(NullTypeSpec()),
        },
        AstTypeConversionTestCase{
            .decl_type = DynType(),
            .expected_type = AstType(DynTypeSpec()),
        },
        AstTypeConversionTestCase{
            .decl_type = BoolType(),
            .expected_type = AstType(PrimitiveType::kBool),
        },
        AstTypeConversionTestCase{
            .decl_type = IntType(),
            .expected_type = AstType(PrimitiveType::kInt64),
        },
        AstTypeConversionTestCase{
            .decl_type = UintType(),
            .expected_type = AstType(PrimitiveType::kUint64),
        },
        AstTypeConversionTestCase{
            .decl_type = DoubleType(),
            .expected_type = AstType(PrimitiveType::kDouble),
        },
        AstTypeConversionTestCase{
            .decl_type = StringType(),
            .expected_type = AstType(PrimitiveType::kString),
        },
        AstTypeConversionTestCase{
            .decl_type = BytesType(),
            .expected_type = AstType(PrimitiveType::kBytes),
        },
        AstTypeConversionTestCase{
            .decl_type = TimestampType(),
            .expected_type = AstType(WellKnownTypeSpec::kTimestamp),
        },
        AstTypeConversionTestCase{
            .decl_type = DurationType(),
            .expected_type = AstType(WellKnownTypeSpec::kDuration),
        }));

INSTANTIATE_TEST_SUITE_P(
    Wrappers, AstTypeConversionTest,
    ::testing::Values(
        AstTypeConversionTestCase{
            .decl_type = IntWrapperType(),
            .expected_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kInt64)),
        },
        AstTypeConversionTestCase{
            .decl_type = UintWrapperType(),
            .expected_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kUint64)),
        },
        AstTypeConversionTestCase{
            .decl_type = DoubleWrapperType(),
            .expected_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kDouble)),
        },
        AstTypeConversionTestCase{
            .decl_type = BoolWrapperType(),
            .expected_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kBool)),
        },
        AstTypeConversionTestCase{
            .decl_type = StringWrapperType(),
            .expected_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kString)),
        },
        AstTypeConversionTestCase{
            .decl_type = BytesWrapperType(),
            .expected_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kBytes)),
        }));

INSTANTIATE_TEST_SUITE_P(
    ComplexTypes, AstTypeConversionTest,
    ::testing::Values(
        AstTypeConversionTestCase{
            .decl_type = ListType(TestTypeArena(), IntType()),
            .expected_type = AstType(
                ListTypeSpec(std::make_unique<AstType>(PrimitiveType::kInt64))),
        },
        AstTypeConversionTestCase{
            .decl_type = MapType(TestTypeArena(), IntType(), IntType()),
            .expected_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kInt64),
                            std::make_unique<AstType>(PrimitiveType::kInt64))),
        },
        AstTypeConversionTestCase{
            .decl_type = TypeType(TestTypeArena(), IntType()),
            .expected_type =
                AstType(std::make_unique<AstType>(PrimitiveType::kInt64)),
        },
        AstTypeConversionTestCase{
            .decl_type = OpaqueType(TestTypeArena(), "tuple",
                                    {IntType(), IntType()}),
            .expected_type = AstType(
                AbstractType("tuple", {AstType(PrimitiveType::kInt64),
                                       AstType(PrimitiveType::kInt64)})),
        },
        AstTypeConversionTestCase{
            .decl_type = StructType(MessageType(TestAllTypes::descriptor())),
            .expected_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes"))}));

TEST(TypeCheckerImplTest, NullLiteral) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("null"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_TRUE(checked_ast->mutable_type_map()[1].has_null());
}

TEST(TypeCheckerImplTest, ExpressionLimitInclusive) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  CheckerOptions options;
  options.max_expression_node_count = 2;
  TypeCheckerImpl impl(std::move(env), options);
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("{}.foo"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());

  ASSERT_OK_AND_ASSIGN(ast, MakeTestParsedAst("{}.foo.bar"));
  EXPECT_THAT(impl.Check(std::move(ast)),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("expression node count exceeded: 2")));
}

TEST(TypeCheckerImplTest, ComprehensionUnsupportedRange) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("y", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("'abc'.all(x, y == 2)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), Contains(IsIssueWithSubstring(
                                      Severity::kError,
                                      "expression of type 'string' cannot be "
                                      "the range of a comprehension")));
}

TEST(TypeCheckerImplTest, ComprehensionDynRange) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("range", DynType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("range.all(x, x == 2)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());
}

TEST(TypeCheckerImplTest, EmptyListRangeNestedListComprehension) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("[].map(x, x.map(y, y))"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid()) << result.FormatError();
  EXPECT_THAT(result.GetIssues(), IsEmpty());

  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_EQ(checked_ast->GetReturnType(),
            AstType(ListTypeSpec(std::make_unique<AstType>(
                ListTypeSpec(std::make_unique<AstType>(DynTypeSpec()))))));
}

TEST(TypeCheckerImplTest, EmptyMapRangeNestedComprehension) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("{}.map(k, k.map(y, y))"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid()) << result.FormatError();
  EXPECT_THAT(result.GetIssues(), IsEmpty());

  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_EQ(checked_ast->GetReturnType(),
            AstType(ListTypeSpec(std::make_unique<AstType>(
                ListTypeSpec(std::make_unique<AstType>(DynTypeSpec()))))));
}

TEST(TypeCheckerImplTest, EmptyRangeNestedComprehensionPredicate) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("[].all(x, x.all(y, y == 1))"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid()) << result.FormatError();
  EXPECT_THAT(result.GetIssues(), IsEmpty());

  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_EQ(checked_ast->GetReturnType(), AstType(PrimitiveType::kBool));
}

TEST(TypeCheckerImplTest, EmptyRangeNestedComprehensionBeforeConstraint) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(
      auto ast, MakeTestParsedAst("[].all(x, x.all(y, y == 1) && x == 1)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid()) << result.FormatError();
  EXPECT_THAT(result.GetIssues(), IsEmpty());

  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_EQ(checked_ast->GetReturnType(), AstType(PrimitiveType::kBool));
}

TEST(TypeCheckerImplTest, BasicOvlResolution) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", DoubleType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("y", DoubleType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x + y"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());

  // Assumes parser numbering: + should always be id 2.
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_THAT(checked_ast->mutable_reference_map()[2],
              IsFunctionReference(
                  "_+_", std::vector<std::string>{"add_double_double"}));
}

TEST(TypeCheckerImplTest, OvlResolutionMultipleOverloads) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", DoubleType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("y", DoubleType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("dyn(x) + dyn(y)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());

  // Assumes parser numbering: + should always be id 3.
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_THAT(checked_ast->mutable_reference_map()[3],
              IsFunctionReference("_+_", std::vector<std::string>{
                                             "add_double_double", "add_int_int",
                                             "add_list", "add_uint_uint"}));
}

TEST(TypeCheckerImplTest, BasicFunctionResultTypeResolution) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", DoubleType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("y", DoubleType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("z", DoubleType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x + y + z"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());

  EXPECT_THAT(result.GetIssues(), IsEmpty());

  // Assumes parser numbering: + should always be id 2 and 4.
  ASSERT_OK_AND_ASSIGN(auto checked_ast, result.ReleaseAst());
  EXPECT_THAT(checked_ast->mutable_reference_map()[2],
              IsFunctionReference(
                  "_+_", std::vector<std::string>{"add_double_double"}));
  EXPECT_THAT(checked_ast->mutable_reference_map()[4],
              IsFunctionReference(
                  "_+_", std::vector<std::string>{"add_double_double"}));
  int64_t root_id = checked_ast->root_expr().id();
  EXPECT_EQ(checked_ast->mutable_type_map()[root_id].primitive(),
            PrimitiveType::kDouble);
}

TEST(TypeCheckerImplTest, BasicOvlResolutionNoMatch) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("y", StringType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x + y"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());

  EXPECT_THAT(result.GetIssues(),
              Contains(IsIssueWithSubstring(Severity::kError,
                                            "no matching overload for '_+_'"
                                            " applied to '(int, string)'")));
}

TEST(TypeCheckerImplTest, ParmeterizedOvlResolutionMatch) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("y", StringType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("([x] + []) == [x]"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid());
}

TEST(TypeCheckerImplTest, AliasedTypeVarSameType) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("[].exists(x, x == 10 || x == '10')"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(
      result.GetIssues(),
      ElementsAre(IsIssueWithSubstring(
          Severity::kError, "no matching overload for '_==_' applied to")));
}

TEST(TypeCheckerImplTest, TypeVarRange) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;

  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  env.InsertFunctionIfAbsent(MakeIdentFunction());
  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("identity([]).exists(x, x == 10 )"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_TRUE(result.IsValid()) << absl::StrJoin(result.GetIssues(), "\n");
}

TEST(TypeCheckerImplTest, WellKnownTypeCreation) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  env.AddTypeProvider(std::make_unique<TypeIntrospector>());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(
      auto ast, MakeTestParsedAst("google.protobuf.Int32Value{value: 10}"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  EXPECT_THAT(
      checked_ast->type_map(),
      Contains(Pair(checked_ast->root_expr().id(),
                    Eq(AstType(PrimitiveTypeWrapper(PrimitiveType::kInt64))))));
  EXPECT_THAT(
      checked_ast->reference_map(),
      Contains(Pair(checked_ast->root_expr().id(),
                    Property(&Reference::name, "google.protobuf.Int32Value"))));
}

TEST(TypeCheckerImplTest, TypeInferredFromStructCreation) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  env.AddTypeProvider(std::make_unique<TypeIntrospector>());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("google.protobuf.Struct{fields: {}}"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());
  int64_t map_expr_id =
      checked_ast->root_expr().struct_expr().fields().at(0).value().id();
  ASSERT_NE(map_expr_id, 0);
  EXPECT_THAT(
      checked_ast->type_map(),
      Contains(Pair(map_expr_id,
                    Eq(AstType(MapTypeSpec(
                        std::make_unique<AstType>(PrimitiveType::kString),
                        std::make_unique<AstType>(DynTypeSpec())))))));
}

struct VariadicLogicalCheckerTestCase {
  std::string expr;
};

class VariadicLogicalCheckerTest
    : public testing::TestWithParam<VariadicLogicalCheckerTestCase> {};

TEST_P(VariadicLogicalCheckerTest, Check) {
  const auto& test_case = GetParam();

  auto builder = cel::NewParserBuilder();
  builder->GetOptions().enable_variadic_logical_operators = true;
  ASSERT_OK_AND_ASSIGN(auto parser, std::move(*builder).Build());
  ASSERT_OK_AND_ASSIGN(auto source, cel::NewSource(test_case.expr));
  ASSERT_OK_AND_ASSIGN(auto parsed_ast, parser->Parse(*source));

  google::protobuf::Arena arena;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));
  auto checker_builder = impl.ToBuilder();
  ASSERT_THAT(checker_builder->AddVariable(MakeVariableDecl("a", BoolType())),
              IsOk());
  ASSERT_THAT(checker_builder->AddVariable(MakeVariableDecl("b", BoolType())),
              IsOk());
  ASSERT_THAT(checker_builder->AddVariable(MakeVariableDecl("c", BoolType())),
              IsOk());
  ASSERT_THAT(checker_builder->AddVariable(MakeVariableDecl("d", BoolType())),
              IsOk());
  ASSERT_THAT(checker_builder->AddVariable(MakeVariableDecl("e", BoolType())),
              IsOk());

  ASSERT_OK_AND_ASSIGN(auto checker, checker_builder->Build());
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       checker->Check(std::move(parsed_ast)));

  ASSERT_TRUE(result.IsValid())
      << absl::StrJoin(result.GetIssues(), "\n",
                       [](std::string* out, const TypeCheckIssue& issue) {
                         absl::StrAppend(out, issue.message());
                       });

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());
  EXPECT_THAT(checked_ast->type_map(),
              Contains(Pair(checked_ast->root_expr().id(),
                            Eq(AstType(PrimitiveType::kBool)))));
}

INSTANTIATE_TEST_SUITE_P(
    VariadicLogicalChecker, VariadicLogicalCheckerTest,
    testing::Values(VariadicLogicalCheckerTestCase{"true && false && true"},
                    VariadicLogicalCheckerTestCase{"a && b && c && d"},
                    VariadicLogicalCheckerTestCase{"a || b || c || d"},
                    VariadicLogicalCheckerTestCase{"a && b && (c || d || e)"},
                    VariadicLogicalCheckerTestCase{"a && b && c"},
                    VariadicLogicalCheckerTestCase{"a || b || c"},
                    VariadicLogicalCheckerTestCase{"[a, b, c].exists(x, x)"},
                    VariadicLogicalCheckerTestCase{"[a, b, c].all(x, x)"}));

TEST(TypeCheckerImplTest, VariadicLogicalOperatorsError) {
  cel::expr::ParsedExpr parsed_expr;
  ASSERT_TRUE(google::protobuf::TextFormat::ParseFromString(
      R"pb(
        expr {
          call_expr {
            function: "_&&_"
            args { const_expr { bool_value: true } }
          }
        }
      )pb",
      &parsed_expr));
  ASSERT_OK_AND_ASSIGN(auto parsed_ast,
                       cel::CreateAstFromParsedExpr(parsed_expr));

  google::protobuf::Arena arena;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       impl.Check(std::move(parsed_ast)));

  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(
      result.GetIssues(),
      Contains(IsIssueWithSubstring(Severity::kError, "undeclared reference")));
}

TEST(TypeCheckerImplTest, ExpectedTypeMatches) {
  google::protobuf::Arena arena;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  env.set_expected_type(MapType(&arena, StringType(), StringType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("{}"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  EXPECT_THAT(
      checked_ast->type_map(),
      Contains(Pair(checked_ast->root_expr().id(),
                    Eq(AstType(MapTypeSpec(
                        std::make_unique<AstType>(PrimitiveType::kString),
                        std::make_unique<AstType>(PrimitiveType::kString)))))));
}

TEST(TypeCheckerImplTest, ExpectedTypeDoesntMatch) {
  google::protobuf::Arena arena;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  env.set_expected_type(MapType(&arena, StringType(), StringType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("{'abc': 123}"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(
      result.GetIssues(),
      Contains(IsIssueWithSubstring(
          Severity::kError,
          "expected type 'map(string, string)' but found 'map(string, int)'")));
}

TEST(TypeCheckerImplTest, ToBuilder) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  TypeCheckerImpl impl(std::move(env));
  auto builder = impl.ToBuilder();
  ASSERT_THAT(builder->AddVariable(MakeVariableDecl("x", IntType())), IsOk());
  ASSERT_OK_AND_ASSIGN(auto new_checker, builder->Build());

  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("x"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       new_checker->Check(std::move(ast)));
  EXPECT_TRUE(result.IsValid());
}

TEST(TypeCheckerImplTest, ToBuilderPropagatesArena) {
  auto arena = std::make_shared<google::protobuf::Arena>();

  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  env.set_arena(arena);

  Type list_type = ListType(arena.get(), IntType());
  ASSERT_TRUE(
      env.InsertVariableIfAbsent(MakeVariableDecl("my_list", list_type)));

  auto base_checker = std::make_unique<TypeCheckerImpl>(std::move(env));

  std::unique_ptr<TypeCheckerBuilder> builder = base_checker->ToBuilder();

  base_checker.reset();
  arena.reset();

  ASSERT_OK_AND_ASSIGN(auto derived_checker, builder->Build());

  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("my_list"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       derived_checker->Check(std::move(ast)));
  EXPECT_TRUE(result.IsValid());
}

TEST(TypeCheckerImplTest, BadSourcePosition) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("foo"));
  ast->mutable_source_info().mutable_positions()[1] = -42;
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
  ASSERT_OK_AND_ASSIGN(auto source, NewSource("foo"));

  EXPECT_FALSE(result.IsValid());
  ASSERT_THAT(result.GetIssues(), SizeIs(1));

  EXPECT_EQ(
      result.GetIssues()[0].ToDisplayString(*source),
      "ERROR: <input>:-1:-1: undeclared reference to 'foo' (in container '')");
}

// Check that the TypeChecker will fail if no type is deduced for a
// subexpression. This is meant to be a guard against failing to account for new
// types of expressions in the type checker logic.
TEST(TypeCheckerImplTest, FailsIfNoTypeDeduced) {
  google::protobuf::Arena arena;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  env.InsertVariableIfAbsent(MakeVariableDecl("a", BoolType()));
  env.InsertVariableIfAbsent(MakeVariableDecl("b", BoolType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("a || b"));

  // Assume that an unspecified expr kind is not deducible.
  Expr unspecified_expr;
  unspecified_expr.set_id(3);
  ast->mutable_root_expr().mutable_call_expr().mutable_args()[1] =
      std::move(unspecified_expr);

  ASSERT_THAT(impl.Check(std::move(ast)),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "Could not deduce type for expression id: 3"));
}

TEST(TypeCheckerImplTest, BadLineOffsets) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto source, NewSource("\nfoo"));

  {
    ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("\nfoo"));
    ast->mutable_source_info().mutable_line_offsets()[1] = 1;
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

    EXPECT_FALSE(result.IsValid());
    ASSERT_THAT(result.GetIssues(), SizeIs(1));

    EXPECT_EQ(result.GetIssues()[0].ToDisplayString(*source),
              "ERROR: <input>:-1:-1: undeclared reference to 'foo' (in "
              "container '')");
  }
  {
    ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("\nfoo"));
    ast->mutable_source_info().mutable_line_offsets().clear();
    ast->mutable_source_info().mutable_line_offsets().push_back(-1);
    ast->mutable_source_info().mutable_line_offsets().push_back(2);

    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

    EXPECT_FALSE(result.IsValid());
    ASSERT_THAT(result.GetIssues(), SizeIs(1));

    EXPECT_EQ(result.GetIssues()[0].ToDisplayString(*source),
              "ERROR: <input>:-1:-1: undeclared reference to 'foo' (in "
              "container '')");
  }
}

TEST(TypeCheckerImplTest, ContainerLookupForMessageCreation) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  env.set_container(*MakeExpressionContainer("google.protobuf"));
  env.AddTypeProvider(std::make_unique<TypeIntrospector>());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("Int32Value{value: 10}"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  EXPECT_THAT(
      checked_ast->type_map(),
      Contains(Pair(checked_ast->root_expr().id(),
                    Eq(AstType(PrimitiveTypeWrapper(PrimitiveType::kInt64))))));
  EXPECT_THAT(
      checked_ast->reference_map(),
      Contains(Pair(checked_ast->root_expr().id(),
                    Property(&Reference::name, "google.protobuf.Int32Value"))));
}

TEST(TypeCheckerImplTest, ContainerLookupForMessageCreationNoRewrite) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  env.set_container(*MakeExpressionContainer("google.protobuf"));
  env.AddTypeProvider(std::make_unique<TypeIntrospector>());

  CheckerOptions options;
  options.update_struct_type_names = false;
  TypeCheckerImpl impl(std::move(env), options);
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("Int32Value{value: 10}"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  EXPECT_THAT(
      checked_ast->type_map(),
      Contains(Pair(checked_ast->root_expr().id(),
                    Eq(AstType(PrimitiveTypeWrapper(PrimitiveType::kInt64))))));
  EXPECT_THAT(
      checked_ast->reference_map(),
      Contains(Pair(checked_ast->root_expr().id(),
                    Property(&Reference::name, "google.protobuf.Int32Value"))));
  EXPECT_THAT(checked_ast->root_expr().struct_expr(),
              Property(&StructExpr::name, "Int32Value"));
}

TEST(TypeCheckerImplTest, EnumValueCopiedToReferenceMap) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  env.set_container(*MakeExpressionContainer("cel.expr.conformance.proto3"));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("TestAllTypes.NestedEnum.BAZ"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  auto ref_iter =
      checked_ast->reference_map().find(checked_ast->root_expr().id());
  ASSERT_NE(ref_iter, checked_ast->reference_map().end());
  EXPECT_EQ(ref_iter->second.name(),
            "cel.expr.conformance.proto3.TestAllTypes.NestedEnum.BAZ");
  EXPECT_EQ(ref_iter->second.value().int_value(), 2);
}

struct CheckedExprTestCase {
  std::string expr;
  TypeSpec expected_result_type;
  std::string error_substring;
};

class WktCreationTest : public testing::TestWithParam<CheckedExprTestCase> {};

TEST_P(WktCreationTest, MessageCreation) {
  google::protobuf::Arena arena;
  const CheckedExprTestCase& test_case = GetParam();
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  env.AddTypeProvider(std::make_unique<TypeIntrospector>());
  env.set_container(*MakeExpressionContainer("google.protobuf"));

  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst(test_case.expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  if (!test_case.error_substring.empty()) {
    EXPECT_THAT(result.GetIssues(),
                Contains(IsIssueWithSubstring(Severity::kError,
                                              test_case.error_substring)));
    return;
  }

  ASSERT_TRUE(result.IsValid())
      << absl::StrJoin(result.GetIssues(), "\n",
                       [](std::string* out, const TypeCheckIssue& issue) {
                         absl::StrAppend(out, issue.message());
                       });

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  EXPECT_THAT(checked_ast->type_map(),
              Contains(Pair(checked_ast->root_expr().id(),
                            Eq(test_case.expected_result_type))));
}

INSTANTIATE_TEST_SUITE_P(
    WellKnownTypes, WktCreationTest,
    ::testing::Values(
        CheckedExprTestCase{
            .expr = "google.protobuf.Int32Value{value: 10}",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kInt64)),
        },
        CheckedExprTestCase{
            .expr = ".google.protobuf.Int32Value{value: 10}",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kInt64)),
        },
        CheckedExprTestCase{
            .expr = "Int32Value{value: 10}",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kInt64)),
        },
        CheckedExprTestCase{
            .expr = "google.protobuf.Int32Value{value: '10'}",
            .expected_result_type = AstType(),
            .error_substring = "expected type of field 'value' is 'int' but "
                               "provided type is 'string'"},
        CheckedExprTestCase{
            .expr = "google.protobuf.Int32Value{not_a_field: '10'}",
            .expected_result_type = AstType(),
            .error_substring = "undefined field 'not_a_field' not found in "
                               "struct 'google.protobuf.Int32Value'"},
        CheckedExprTestCase{
            .expr = "NotAType{not_a_field: '10'}",
            .expected_result_type = AstType(),
            .error_substring =
                "undeclared reference to 'NotAType' (in container "
                "'google.protobuf')"},
        CheckedExprTestCase{
            .expr = ".protobuf.Int32Value{value: 10}",
            .expected_result_type = AstType(),
            .error_substring =
                "undeclared reference to '.protobuf.Int32Value' (in container "
                "'google.protobuf')"},
        CheckedExprTestCase{
            .expr = "Int32Value{value: 10}.value",
            .expected_result_type = AstType(),
            .error_substring =
                "expression of type 'wrapper(int)' cannot be the "
                "operand of a select operation"},
        CheckedExprTestCase{
            .expr = "Int64Value{value: 10}",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kInt64)),
        },
        CheckedExprTestCase{
            .expr = "BoolValue{value: true}",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kBool)),
        },
        CheckedExprTestCase{
            .expr = "UInt64Value{value: 10u}",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kUint64)),
        },
        CheckedExprTestCase{
            .expr = "UInt32Value{value: 10u}",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kUint64)),
        },
        CheckedExprTestCase{
            .expr = "FloatValue{value: 1.25}",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kDouble)),
        },
        CheckedExprTestCase{
            .expr = "DoubleValue{value: 1.25}",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kDouble)),
        },
        CheckedExprTestCase{
            .expr = "StringValue{value: 'test'}",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kString)),
        },
        CheckedExprTestCase{
            .expr = "BytesValue{value: b'test'}",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kBytes)),
        },
        CheckedExprTestCase{
            .expr = "Duration{seconds: 10, nanos: 11}",
            .expected_result_type = AstType(WellKnownTypeSpec::kDuration),
        },
        CheckedExprTestCase{
            .expr = "Timestamp{seconds: 10, nanos: 11}",
            .expected_result_type = AstType(WellKnownTypeSpec::kTimestamp),
        },
        CheckedExprTestCase{
            .expr = "Struct{fields: {'key': 'value'}}",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kString),
                            std::make_unique<AstType>(DynTypeSpec()))),
        },
        CheckedExprTestCase{
            .expr = "ListValue{values: [1, 2, 3]}",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(DynTypeSpec()))),
        },
        CheckedExprTestCase{
            .expr = R"cel(
              Any{
                type_url:'type.googleapis.com/google.protobuf.Int32Value',
                value: b''
              })cel",
            .expected_result_type = AstType(WellKnownTypeSpec::kAny),
        },
        CheckedExprTestCase{
            .expr = "Int64Value{value: 10} + 1",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "BoolValue{value: false} || true",
            .expected_result_type = AstType(PrimitiveType::kBool),
        }));

TEST(AliasTest, ImportVariable) {
  google::protobuf::Arena arena;

  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_OK_AND_ASSIGN(ExpressionContainer container,
                       MakeExpressionContainer("cel.expr.conformance",
                                               "com.example.TestVariable1",
                                               "com.example.TestVariable2"));
  env.set_container(std::move(container));

  google::protobuf::LinkMessageReflection<testpb3::TestAllTypes>();
  google::protobuf::LinkMessageReflection<testpb2::TestAllTypes>();

  ASSERT_TRUE(env.InsertVariableIfAbsent(
      MakeVariableDecl("com.example.TestVariable1",
                       MessageType(testpb3::TestAllTypes::descriptor()))));
  ASSERT_TRUE(env.InsertVariableIfAbsent(
      MakeVariableDecl("com.example.TestVariable2",
                       MessageType(testpb2::TestAllTypes::descriptor()))));

  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(
      auto ast,
      MakeTestParsedAst(
          "TestVariable1.single_int64 == TestVariable2.single_int64"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid()) << result.FormatError();

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  ASSERT_TRUE(checked_ast->root_expr().has_call_expr());
  ASSERT_EQ(checked_ast->root_expr().call_expr().function(), "_==_");
  ASSERT_THAT(checked_ast->root_expr().call_expr().args(), SizeIs(2));
  ASSERT_EQ(checked_ast->root_expr()
                .call_expr()
                .args()[0]
                .select_expr()
                .operand()
                .ident_expr()
                .name(),
            "com.example.TestVariable1");
  ASSERT_EQ(checked_ast->root_expr()
                .call_expr()
                .args()[1]
                .select_expr()
                .operand()
                .ident_expr()
                .name(),
            "com.example.TestVariable2");
}

TEST(AliasTest, AliasToContainerResolvesMessage) {
  google::protobuf::Arena arena;

  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ExpressionContainer container;
  ASSERT_THAT(container.AddAlias("pb3", "cel.expr.conformance.proto3"), IsOk());

  env.set_container(std::move(container));

  google::protobuf::LinkMessageReflection<testpb3::TestAllTypes>();

  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("pb3.TestAllTypes{single_int64: 10}"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid()) << result.FormatError();

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  EXPECT_THAT(
      checked_ast->type_map(),
      Contains(Pair(checked_ast->root_expr().id(),
                    Eq(AstType(MessageTypeSpec(
                        "cel.expr.conformance.proto3.TestAllTypes"))))));

  EXPECT_THAT(
      checked_ast->reference_map(),
      Contains(Pair(checked_ast->root_expr().id(),
                    Property(&Reference::name,
                             "cel.expr.conformance.proto3.TestAllTypes"))));

  EXPECT_EQ(checked_ast->root_expr().struct_expr().name(),
            "cel.expr.conformance.proto3.TestAllTypes");
}

TEST(AliasTest, AliasSimpleName) {
  google::protobuf::Arena arena;

  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ExpressionContainer container;
  ASSERT_THAT(container.AddAlias("foo", "bar"), IsOk());

  env.set_container(std::move(container));

  google::protobuf::LinkMessageReflection<testpb3::TestAllTypes>();

  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  env.InsertOrReplaceVariable(MakeVariableDecl("bar", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("foo"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid()) << result.FormatError();

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  EXPECT_EQ(checked_ast->root_expr().ident_expr().name(), "bar");
}

TEST(AliasTest, AliasPreventsContainerResolution) {
  google::protobuf::Arena arena;

  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_OK_AND_ASSIGN(ExpressionContainer container,
                       MakeExpressionContainer("cel.expr"));
  ASSERT_THAT(container.AddAlias("pb3", "cel.expr.conformance.proto3"), IsOk());
  env.set_container(std::move(container));

  ASSERT_TRUE(env.InsertVariableIfAbsent(
      MakeVariableDecl("cel.expr.pb3.FooVariable", IntType())));

  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));

  {
    ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("FooVariable"));
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
    EXPECT_FALSE(result.IsValid());
    EXPECT_THAT(
        result.GetIssues(),
        Contains(IsIssueWithSubstring(
            Severity::kError, "undeclared reference to 'FooVariable'")));
  }

  {
    ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("pb3.FooVariable"));
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
    EXPECT_FALSE(result.IsValid());
    EXPECT_THAT(
        result.GetIssues(),
        Contains(IsIssueWithSubstring(
            Severity::kError, "undeclared reference to 'pb3.FooVariable'")));
  }

  {
    ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("expr.pb3.FooVariable"));
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
    ASSERT_TRUE(result.IsValid()) << result.FormatError();
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());
    EXPECT_EQ(checked_ast->root_expr().ident_expr().name(),
              "cel.expr.pb3.FooVariable");
  }
}

TEST(AliasTest, AliasPreventsDisambiguation) {
  // Copying behavior from cel-go and cel-java.
  google::protobuf::Arena arena;

  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ExpressionContainer container;
  ASSERT_THAT(container.AddAlias("pb3", "cel.expr.conformance.proto3"), IsOk());
  env.set_container(std::move(container));
  env.InsertOrReplaceVariable(MakeVariableDecl("pb3.Foo", IntType()));
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));

  {
    ASSERT_OK_AND_ASSIGN(
        auto ast, MakeTestParsedAst("pb3.TestAllTypes{single_int64: 10}"));
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
    ASSERT_TRUE(result.IsValid()) << result.FormatError();
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());
    EXPECT_EQ(checked_ast->root_expr().struct_expr().name(),
              "cel.expr.conformance.proto3.TestAllTypes");
  }
  {
    ASSERT_OK_AND_ASSIGN(
        auto ast, MakeTestParsedAst(".pb3.TestAllTypes{single_int64: 10}"));
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
    ASSERT_TRUE(result.IsValid()) << result.FormatError();
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());
    EXPECT_EQ(checked_ast->root_expr().struct_expr().name(),
              "cel.expr.conformance.proto3.TestAllTypes");
  }
  {
    ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("pb3.Foo"));
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
    ASSERT_FALSE(result.IsValid());
    EXPECT_THAT(result.GetIssues(),
                Contains(IsIssueWithSubstring(
                    Severity::kError, "undeclared reference to 'pb3.Foo'")));
  }
  {
    ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst(".pb3.Foo"));
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
    ASSERT_FALSE(result.IsValid());
    EXPECT_THAT(result.GetIssues(),
                Contains(IsIssueWithSubstring(
                    Severity::kError, "undeclared reference to '.pb3.Foo'")));
  }
}

bool ContainsEnumType(const Type& type) {
  if (type.IsEnum()) {
    return true;
  }
  for (const Type& param : type.GetParameters()) {
    if (ContainsEnumType(param)) {
      return true;
    }
  }
  return false;
}

void ExpectNoResolvedEnumTypes(const ValidationResult& result) {
  for (const auto& [id, type] : result.GetResolvedTypeMap()) {
    EXPECT_FALSE(ContainsEnumType(type))
        << "expr id " << id << " has enum type " << type.DebugString();
  }
}

class GenericMessagesTest : public testing::TestWithParam<CheckedExprTestCase> {
};

TEST_P(GenericMessagesTest, TypeChecksProto3Imports) {
  const CheckedExprTestCase& test_case = GetParam();
  google::protobuf::Arena arena;

  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  env.set_container(*MakeExpressionContainer(
      "", "cel.expr.conformance.proto3.TestAllTypes",
      "cel.expr.conformance.proto3.NestedTestAllTypes"));
  google::protobuf::LinkMessageReflection<testpb3::TestAllTypes>();

  ASSERT_TRUE(env.InsertVariableIfAbsent(MakeVariableDecl(
      "test_msg", MessageType(testpb3::TestAllTypes::descriptor()))));
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast,
                       MakeTestParsedAst(test_case.expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       impl.Check(std::move(ast), &arena));

  if (!test_case.error_substring.empty()) {
    EXPECT_THAT(result.GetIssues(),
                Contains(IsIssueWithSubstring(Severity::kError,
                                              test_case.error_substring)));
    return;
  }

  ASSERT_TRUE(result.IsValid()) << result.FormatError();
  EXPECT_THAT(result.GetIssues(), IsEmpty());
  ExpectNoResolvedEnumTypes(result);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  EXPECT_THAT(checked_ast->type_map(),
              Contains(Pair(checked_ast->root_expr().id(),
                            Eq(test_case.expected_result_type))))
      << cel::test::FormatBaselineAst(*checked_ast);
}

TEST_P(GenericMessagesTest, TypeChecksProto3Container) {
  const CheckedExprTestCase& test_case = GetParam();
  google::protobuf::Arena arena;

  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  env.set_container(*MakeExpressionContainer("cel.expr.conformance.proto3"));
  google::protobuf::LinkMessageReflection<testpb3::TestAllTypes>();

  ASSERT_TRUE(env.InsertVariableIfAbsent(MakeVariableDecl(
      "test_msg", MessageType(testpb3::TestAllTypes::descriptor()))));
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast,
                       MakeTestParsedAst(test_case.expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       impl.Check(std::move(ast), &arena));

  if (!test_case.error_substring.empty()) {
    EXPECT_THAT(result.GetIssues(),
                Contains(IsIssueWithSubstring(Severity::kError,
                                              test_case.error_substring)));
    return;
  }

  ASSERT_TRUE(result.IsValid()) << result.FormatError();
  EXPECT_THAT(result.GetIssues(), IsEmpty());
  ExpectNoResolvedEnumTypes(result);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  EXPECT_THAT(checked_ast->type_map(),
              Contains(Pair(checked_ast->root_expr().id(),
                            Eq(test_case.expected_result_type))))
      << cel::test::FormatBaselineAst(*checked_ast);
}

INSTANTIATE_TEST_SUITE_P(
    TestAllTypesCreation, GenericMessagesTest,
    ::testing::Values(
        CheckedExprTestCase{
            .expr = "TestAllTypes{not_a_field: 10}",
            .expected_result_type = AstType(),
            .error_substring =
                "undefined field 'not_a_field' not found in "
                "struct 'cel.expr.conformance.proto3.TestAllTypes'"},
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_int64: 10}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_int64: 'string'}",
            .expected_result_type = AstType(),
            .error_substring =
                "expected type of field 'single_int64' is 'int' but "
                "provided type is 'string'"},
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_int32: 10}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_uint64: 10u}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_uint32: 10u}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_sint64: 10}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_sint32: 10}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_fixed64: 10u}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_fixed32: 10u}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_sfixed64: 10}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_sfixed32: 10}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_double: 1.25}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_float: 1.25}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_string: 'string'}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_bool: true}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_bytes: b'string'}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        // Well-known
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_any: TestAllTypes{single_int64: 10}}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_any: 1}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_any: 'string'}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_any: ['string']}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{repeated_nested_message: "
                    "[TestAllTypes.NestedMessage{bb: 42}]}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_duration: duration('1s')}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_timestamp: timestamp(0)}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_struct: {}}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_struct: {'key': 'value'}}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_struct: {1: 2}}",
            .expected_result_type = AstType(),
            .error_substring = "expected type of field 'single_struct' is "
                               "'map(string, dyn)' but "
                               "provided type is 'map(int, int)'"},
        CheckedExprTestCase{
            .expr = "TestAllTypes{list_value: [1, 2, 3]}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{list_value: []}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{list_value: 1}",
            .expected_result_type = AstType(),
            .error_substring =
                "expected type of field 'list_value' is 'list(dyn)' but "
                "provided type is 'int'"},
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_int64_wrapper: 1}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_int64_wrapper: null}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_value: null}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_value: 1.0}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_value: 'string'}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_value: {'string': 'string'}}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_value: ['string']}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{repeated_int64: [1, 2, 3]}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{repeated_int64: ['string']}",
            .expected_result_type = AstType(),
            .error_substring =
                "expected type of field 'repeated_int64' is 'list(int)'"},
        CheckedExprTestCase{
            .expr = "TestAllTypes{map_string_int64: ['string']}",
            .expected_result_type = AstType(),
            .error_substring = "expected type of field 'map_string_int64' is "
                               "'map(string, int)'"},
        CheckedExprTestCase{
            .expr = "TestAllTypes{map_string_int64: {'string': 1}}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_nested_enum: 1}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr =
                "TestAllTypes{single_nested_enum: TestAllTypes.NestedEnum.BAR}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes.NestedEnum.BAR",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes",
            .expected_result_type = AstType(std::make_unique<AstType>(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes"))),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes == type(TestAllTypes{})",
            .expected_result_type = AstType(PrimitiveType::kBool),
        },
        // Special case for the NullValue enum.
        CheckedExprTestCase{
            .expr = "TestAllTypes{null_value: 0}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        // Legacy nullability behaviors.
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_duration: null}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_timestamp: null}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_nested_message: null}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{}.single_duration == null",
            .expected_result_type = AstType(PrimitiveType::kBool),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{}.single_timestamp == null",
            .expected_result_type = AstType(PrimitiveType::kBool),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{}.single_nested_message == null",
            .expected_result_type = AstType(PrimitiveType::kBool),
        }));

// The type of a comprehension variable over an empty list is only known from
// how the variable is used. A field selection is checked against the type that
// was inferred for the variable so far.
INSTANTIATE_TEST_SUITE_P(
    FieldSelectionOnInferredType, GenericMessagesTest,
    ::testing::Values(
        CheckedExprTestCase{
            .expr = "[].map(x, (x == [] && x.foo == 1) ? x : x)",
            .expected_result_type = AstType(),
            .error_substring = "expression of type 'list(dyn)' cannot be the "
                               "operand of a select operation",
        },
        CheckedExprTestCase{
            .expr = "[].map(x, (x == 1 && x.foo == 1) ? x : x)",
            .expected_result_type = AstType(),
            .error_substring = "expression of type 'int' cannot be the operand "
                               "of a select operation",
        },
        CheckedExprTestCase{
            .expr = "[].map(x, x == 1 && has(x.foo))",
            .expected_result_type = AstType(),
            .error_substring = "expression of type 'int' cannot be the operand "
                               "of a select operation",
        },
        CheckedExprTestCase{
            .expr = "[].map(x, (x == {'a': 1}) ? x.a : 2)",
            .expected_result_type = AstType(
                ListTypeSpec(std::make_unique<AstType>(PrimitiveType::kInt64))),
        },
        CheckedExprTestCase{
            .expr = "[].map(x, (x == test_msg) ? x.single_int64 : 2)",
            .expected_result_type = AstType(
                ListTypeSpec(std::make_unique<AstType>(PrimitiveType::kInt64))),
        },
        CheckedExprTestCase{
            .expr = "[].map(x, x == test_msg && x.not_a_field == 1)",
            .expected_result_type = AstType(),
            .error_substring =
                "undefined field 'not_a_field' not found in struct "
                "'cel.expr.conformance.proto3.TestAllTypes'",
        },
        // If nothing is known about the variable yet, the selection fixes its
        // type as dyn.
        CheckedExprTestCase{
            .expr = "[].map(x, (x.foo == 1 && x == [1]) ? x : x)",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(DynTypeSpec()))),
        }));

// A field selection from an operand that is already an error is not reported
// again.
class SelectFromErrorOperandTest : public testing::TestWithParam<std::string> {
};

TEST_P(SelectFromErrorOperandTest, ReportsOnlyOperandError) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst(GetParam()));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              ElementsAre(IsIssueWithSubstring(
                  Severity::kError, "undeclared reference to 'undeclared_")))
      << result.FormatError();
}

INSTANTIATE_TEST_SUITE_P(
    SelectFromErrorOperandTest, SelectFromErrorOperandTest,
    testing::Values(
        // The type inferred for the comprehension variable is an error.
        "[].map(x, x == undeclared_var && x.not_a_field == 1)",
        "[].map(x, x == undeclared_var && has(x.not_a_field))",
        "undeclared_fn().not_a_field == 1",
        "[undeclared_var][0].not_a_field == 1"));

INSTANTIATE_TEST_SUITE_P(
    TestAllTypesFieldSelection, GenericMessagesTest,
    ::testing::Values(
        CheckedExprTestCase{
            .expr = "test_msg.not_a_field",
            .expected_result_type = AstType(),
            .error_substring =
                "undefined field 'not_a_field' not found in "
                "struct 'cel.expr.conformance.proto3.TestAllTypes'"},
        CheckedExprTestCase{
            .expr = "test_msg.single_int64",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_nested_enum",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_nested_enum == 1",
            .expected_result_type = AstType(PrimitiveType::kBool),
        },
        CheckedExprTestCase{
            .expr =
                "test_msg.single_nested_enum == TestAllTypes.NestedEnum.BAR",
            .expected_result_type = AstType(PrimitiveType::kBool),
        },
        CheckedExprTestCase{
            .expr = "has(test_msg.not_a_field)",
            .expected_result_type = AstType(),
            .error_substring =
                "undefined field 'not_a_field' not found in "
                "struct 'cel.expr.conformance.proto3.TestAllTypes'"},
        CheckedExprTestCase{
            .expr = "has(test_msg.single_int64)",
            .expected_result_type = AstType(PrimitiveType::kBool),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_int32",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_uint64",
            .expected_result_type = AstType(PrimitiveType::kUint64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_uint32",
            .expected_result_type = AstType(PrimitiveType::kUint64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_sint64",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_sint32",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_fixed64",
            .expected_result_type = AstType(PrimitiveType::kUint64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_fixed32",
            .expected_result_type = AstType(PrimitiveType::kUint64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_sfixed64",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_sfixed32",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_float",
            .expected_result_type = AstType(PrimitiveType::kDouble),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_double",
            .expected_result_type = AstType(PrimitiveType::kDouble),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_string",
            .expected_result_type = AstType(PrimitiveType::kString),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_bool",
            .expected_result_type = AstType(PrimitiveType::kBool),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_bytes",
            .expected_result_type = AstType(PrimitiveType::kBytes),
        },
        // Basic tests for containers. This is covered in more detail in
        // conformance tests and the type provider implementation.
        CheckedExprTestCase{
            .expr = "test_msg.repeated_int32",
            .expected_result_type = AstType(
                ListTypeSpec(std::make_unique<AstType>(PrimitiveType::kInt64))),
        },
        CheckedExprTestCase{
            .expr = "test_msg.repeated_string",
            .expected_result_type = AstType(ListTypeSpec(
                std::make_unique<AstType>(PrimitiveType::kString))),
        },
        CheckedExprTestCase{
            .expr = "test_msg.map_bool_bool",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kBool),
                            std::make_unique<AstType>(PrimitiveType::kBool))),
        },
        // Note: The Go type checker permits this so C++ does as well. Some
        // test cases expect that field selection on a map is always allowed,
        // even if a specific, non-string key type is known.
        CheckedExprTestCase{
            .expr = "test_msg.map_bool_bool.field_like_key",
            .expected_result_type = AstType(PrimitiveType::kBool),
        },
        CheckedExprTestCase{
            .expr = "test_msg.map_string_int64",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kString),
                            std::make_unique<AstType>(PrimitiveType::kInt64))),
        },
        CheckedExprTestCase{
            .expr = "test_msg.map_string_int64.field_like_key",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        // Well-known
        CheckedExprTestCase{
            .expr = "test_msg.single_duration",
            .expected_result_type = AstType(WellKnownTypeSpec::kDuration),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_timestamp",
            .expected_result_type = AstType(WellKnownTypeSpec::kTimestamp),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_any",
            .expected_result_type = AstType(WellKnownTypeSpec::kAny),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_int64_wrapper",
            .expected_result_type =
                AstType(PrimitiveTypeWrapper(PrimitiveType::kInt64)),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_struct",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kString),
                            std::make_unique<AstType>(DynTypeSpec()))),
        },
        CheckedExprTestCase{
            .expr = "test_msg.list_value",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(DynTypeSpec()))),
        },
        CheckedExprTestCase{
            .expr = "test_msg.list_value",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(DynTypeSpec()))),
        },
        // Basic tests for nested messages.
        CheckedExprTestCase{
            .expr = "NestedTestAllTypes{}.child.child.payload.single_int64",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.single_struct.field.nested_field",
            .expected_result_type = AstType(DynTypeSpec()),
        },
        CheckedExprTestCase{
            .expr = "{}.field.nested_field",
            .expected_result_type = AstType(DynTypeSpec()),
        }));

INSTANTIATE_TEST_SUITE_P(
    TypeInferences, GenericMessagesTest,
    ::testing::Values(
        CheckedExprTestCase{.expr = "[1, test_msg.single_int64_wrapper]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(PrimitiveTypeWrapper(
                                    PrimitiveType::kInt64))))},
        CheckedExprTestCase{.expr = "[1, 2, test_msg.single_int64_wrapper]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(PrimitiveTypeWrapper(
                                    PrimitiveType::kInt64))))},
        CheckedExprTestCase{.expr = "[test_msg.single_int64_wrapper, 1]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(PrimitiveTypeWrapper(
                                    PrimitiveType::kInt64))))},
        CheckedExprTestCase{.expr = "[test_msg.repeated_nested_enum[0], "
                                    "test_msg.single_int64_wrapper]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(PrimitiveTypeWrapper(
                                    PrimitiveType::kInt64))))},
        CheckedExprTestCase{.expr = "[test_msg.single_int64_wrapper, "
                                    "test_msg.repeated_nested_enum[0]]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(PrimitiveTypeWrapper(
                                    PrimitiveType::kInt64))))},
        CheckedExprTestCase{.expr = "[test_msg.repeated_nested_enum[0], "
                                    "test_msg.single_int64_wrapper, null]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(PrimitiveTypeWrapper(
                                    PrimitiveType::kInt64))))},
        CheckedExprTestCase{
            .expr = "[test_msg.repeated_nested_enum, "
                    "[test_msg.single_int64_wrapper]]",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(
                    ListTypeSpec(std::make_unique<AstType>(
                        PrimitiveTypeWrapper(PrimitiveType::kInt64))))))},
        CheckedExprTestCase{.expr = "true ? test_msg.repeated_nested_enum : "
                                    "[test_msg.single_int64_wrapper]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(PrimitiveTypeWrapper(
                                    PrimitiveType::kInt64))))},
        CheckedExprTestCase{
            .expr = "{'a': test_msg.map_string_enum['a'], 'b': "
                    "test_msg.single_int64_wrapper}",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kString),
                            std::make_unique<AstType>(
                                PrimitiveTypeWrapper(PrimitiveType::kInt64))))},
        CheckedExprTestCase{
            .expr = "{'a': test_msg.map_string_enum.a, 'b': "
                    "test_msg.single_int64_wrapper}",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kString),
                            std::make_unique<AstType>(
                                PrimitiveTypeWrapper(PrimitiveType::kInt64))))},
        CheckedExprTestCase{
            .expr = "[test_msg.map_string_enum, {'a': "
                    "test_msg.single_int64_wrapper}]",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(MapTypeSpec(
                    std::make_unique<AstType>(PrimitiveType::kString),
                    std::make_unique<AstType>(
                        PrimitiveTypeWrapper(PrimitiveType::kInt64))))))},
        CheckedExprTestCase{
            .expr = "[1, 2, test_msg.single_int64_wrapper, dyn(1)]",
            .expected_result_type = AstType(
                ListTypeSpec(std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{.expr = "[null, test_msg][0]",
                            .expected_result_type = AstType(MessageTypeSpec(
                                "cel.expr.conformance.proto3.TestAllTypes"))},
        CheckedExprTestCase{.expr = "[{'k': dyn(1)}, {dyn('k'): 1}][0]",
                            // Each parameter is joined independently.
                            .expected_result_type = AstType(MapTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec()),
                                std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{.expr = "false ? {dyn(1): 1} : {'b': dyn('c')}",
                            .expected_result_type = AstType(MapTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec()),
                                std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{
            .expr = "[test_msg.single_any, test_msg.single_any]",
            .expected_result_type = AstType(ListTypeSpec(
                std::make_unique<AstType>(WellKnownTypeSpec::kAny)))},
        CheckedExprTestCase{.expr = "[test_msg.single_any, 1]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{.expr = "[1, test_msg.single_any]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{.expr = "[dyn(1), test_msg.single_any]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{.expr = "true ? test_msg.single_any : 1",
                            .expected_result_type = AstType(DynTypeSpec())},
        CheckedExprTestCase{.expr = "true ? test_msg.single_any : null",
                            .expected_result_type = AstType(DynTypeSpec())},
        CheckedExprTestCase{.expr = "true ? null : test_msg.single_any",
                            .expected_result_type = AstType(DynTypeSpec())},
        CheckedExprTestCase{.expr = "true ? [test_msg.single_any] : [1]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{.expr = "true ? [1] : [test_msg.single_any]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{.expr = "['a'] + dyn([1])",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{.expr = "dyn([1]) + ['a']",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{.expr = "test_msg.single_any + ['a']",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec())))},
        // A wrapper is widened to below a parameterized type, in either order.
        CheckedExprTestCase{
            .expr = "true ? [test_msg.single_int64_wrapper] : [1]",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(
                    PrimitiveTypeWrapper(PrimitiveType::kInt64))))},
        CheckedExprTestCase{
            .expr = "true ? [1] : [test_msg.single_int64_wrapper]",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(
                    PrimitiveTypeWrapper(PrimitiveType::kInt64))))},
        CheckedExprTestCase{.expr = "[test_msg.single_int64_wrapper] + [1]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(PrimitiveTypeWrapper(
                                    PrimitiveType::kInt64))))},
        CheckedExprTestCase{.expr = "[1] + [test_msg.single_int64_wrapper]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(PrimitiveTypeWrapper(
                                    PrimitiveType::kInt64))))},
        // The innermost type is widened through the type params bound by the
        // earlier elements.
        CheckedExprTestCase{
            .expr = "[[[]], [[1]], [[test_msg.single_int64_wrapper]]]",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(
                    ListTypeSpec(std::make_unique<AstType>(
                        ListTypeSpec(std::make_unique<AstType>(
                            PrimitiveTypeWrapper(PrimitiveType::kInt64))))))))},
        CheckedExprTestCase{.expr = "[test_msg.single_int64_wrapper, 1, null]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(PrimitiveTypeWrapper(
                                    PrimitiveType::kInt64))))},
        CheckedExprTestCase{
            // Elements are joined left to right: int and null join to dyn
            // before the wrapper is seen.
            .expr = "[1, null, test_msg.single_int64_wrapper]",
            .expected_result_type = AstType(
                ListTypeSpec(std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{
            .expr = "[{'k': 1}, {dyn('k'): 1}][0]",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(DynTypeSpec()),
                            std::make_unique<AstType>(PrimitiveType::kInt64)))},
        CheckedExprTestCase{
            .expr = "[{dyn('k'): 1}, {'k': 1}][0]",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(DynTypeSpec()),
                            std::make_unique<AstType>(PrimitiveType::kInt64)))},
        CheckedExprTestCase{
            .expr = "[{'k': 1}, {'k': dyn(1)}][0]",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kString),
                            std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{.expr = "[{'k': 1}, {dyn('k'): dyn(1)}][0]",
                            .expected_result_type = AstType(MapTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec()),
                                std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{
            .expr =
                "[{'k': 1.0}, {dyn('k'): test_msg.single_int64_wrapper}][0]",
            .expected_result_type = AstType(DynTypeSpec())},
        // Element types that don't unify are not widened parameter-wise: the
        // whole element type falls back to dyn.
        CheckedExprTestCase{.expr = "[[1], [1u]]",
                            .expected_result_type = AstType(ListTypeSpec(
                                std::make_unique<AstType>(DynTypeSpec())))},
        // Outside of aggregate literals there is no dyn fallback.
        CheckedExprTestCase{
            .expr = "false ? [1u] : [2]",
            .expected_result_type = AstType(),
            .error_substring = "no matching overload for '_?_:_'"},
        CheckedExprTestCase{
            .expr = "false ? {dyn(1): 1} : {'b': 1u}",
            .expected_result_type = AstType(),
            .error_substring = "no matching overload for '_?_:_'"},
        CheckedExprTestCase{
            .expr = "true ? test_msg.single_int64_wrapper : 'a'",
            .expected_result_type = AstType(),
            .error_substring = "no matching overload for '_?_:_'"},
        CheckedExprTestCase{
            .expr = "true ? 'a' : test_msg.single_int64_wrapper",
            .expected_result_type = AstType(),
            .error_substring = "no matching overload for '_?_:_'"},
        // A dyn argument doesn't change a type param that was bound by an
        // earlier subexpression.
        CheckedExprTestCase{
            .expr = "[[]].map(x, (x == [1] && x == dyn(1)) ? x : x)",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(ListTypeSpec(
                    std::make_unique<AstType>(PrimitiveType::kInt64)))))},
        // Neither does passing it to a dyn parameter.
        CheckedExprTestCase{
            .expr = "[[]].map(x, (x == [1] && int(x) == 1) ? x : x)",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(ListTypeSpec(
                    std::make_unique<AstType>(PrimitiveType::kInt64)))))},
        // A free type param that is unified with the type param of a
        // parameter is bound to dyn along with it.
        CheckedExprTestCase{
            .expr = "[[]].map(x, x + dyn([]))",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(
                    ListTypeSpec(std::make_unique<AstType>(DynTypeSpec())))))},
        // Legacy nullable types are kept when joined with null.
        CheckedExprTestCase{
            .expr = "false ? [null] : [test_msg]",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(MessageTypeSpec(
                    "cel.expr.conformance.proto3.TestAllTypes"))))},
        CheckedExprTestCase{
            .expr = "false ? [test_msg] : [null]",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(MessageTypeSpec(
                    "cel.expr.conformance.proto3.TestAllTypes"))))},
        // Map values are joined like list elements, independent of entry order.
        CheckedExprTestCase{
            .expr = "{'a': 1, 'b': dyn('c')}",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kString),
                            std::make_unique<AstType>(DynTypeSpec())))},
        CheckedExprTestCase{
            .expr = "{'a': 1, 'b': test_msg.single_int64_wrapper}",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kString),
                            std::make_unique<AstType>(
                                PrimitiveTypeWrapper(PrimitiveType::kInt64))))},
        CheckedExprTestCase{
            .expr = "test_msg.single_int64",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "[[1], {1: 2u}][0]",
            .expected_result_type = AstType(DynTypeSpec()),
        },
        CheckedExprTestCase{
            .expr = "[{1: 2u}, [1]][0]",
            .expected_result_type = AstType(DynTypeSpec()),
        },
        CheckedExprTestCase{
            .expr = "[test_msg.single_int64_wrapper,"
                    " test_msg.single_string_wrapper][0]",
            .expected_result_type = AstType(DynTypeSpec()),
        }));

INSTANTIATE_TEST_SUITE_P(
    EnumResolution, GenericMessagesTest,
    ::testing::Values(
        CheckedExprTestCase{
            .expr = "test_msg.repeated_nested_enum",
            .expected_result_type = AstType(
                ListTypeSpec(std::make_unique<AstType>(PrimitiveType::kInt64))),
        },
        CheckedExprTestCase{
            .expr = "test_msg.repeated_nested_enum[0]",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "test_msg.map_string_enum",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kString),
                            std::make_unique<AstType>(PrimitiveType::kInt64))),
        },
        CheckedExprTestCase{
            .expr = "test_msg.map_string_enum.a",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes.NestedEnum",
            .expected_result_type =
                AstType(std::make_unique<AstType>(PrimitiveType::kInt64)),
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{repeated_nested_enum: []}",
            .expected_result_type = AstType(
                MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")),
        },
        CheckedExprTestCase{
            .expr = "[].map(x, TestAllTypes{single_nested_enum: x})",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(MessageTypeSpec(
                    "cel.expr.conformance.proto3.TestAllTypes")))),
        },
        CheckedExprTestCase{
            .expr = "{test_msg.repeated_nested_enum[0]: 'a'}",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kInt64),
                            std::make_unique<AstType>(PrimitiveType::kString))),
        },
        CheckedExprTestCase{
            .expr = "{test_msg.single_nested_enum: 'a'}",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kInt64),
                            std::make_unique<AstType>(PrimitiveType::kString))),
        },
        CheckedExprTestCase{
            .expr = "{test_msg.map_string_enum.a: 'a'}",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kInt64),
                            std::make_unique<AstType>(PrimitiveType::kString))),
        },
        CheckedExprTestCase{
            .expr = "[].map(x, x == 1 ? {x: 'a'} : {})",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(MapTypeSpec(
                    std::make_unique<AstType>(PrimitiveType::kInt64),
                    std::make_unique<AstType>(PrimitiveType::kString))))),
        }));

class StrictNullAssignmentTest
    : public testing::TestWithParam<CheckedExprTestCase> {};

TEST_P(StrictNullAssignmentTest, TypeChecksProto3) {
  const CheckedExprTestCase& test_case = GetParam();
  google::protobuf::Arena arena;

  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  env.set_container(*MakeExpressionContainer("cel.expr.conformance.proto3"));
  google::protobuf::LinkMessageReflection<testpb3::TestAllTypes>();

  ASSERT_TRUE(env.InsertVariableIfAbsent(MakeVariableDecl(
      "test_msg", MessageType(testpb3::TestAllTypes::descriptor()))));
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  CheckerOptions options;
  options.enable_legacy_null_assignment = false;
  TypeCheckerImpl impl(std::move(env), options);
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst(test_case.expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  if (!test_case.error_substring.empty()) {
    EXPECT_THAT(result.GetIssues(),
                Contains(IsIssueWithSubstring(Severity::kError,
                                              test_case.error_substring)));
    return;
  }

  ASSERT_TRUE(result.IsValid())
      << absl::StrJoin(result.GetIssues(), "\n",
                       [](std::string* out, const TypeCheckIssue& issue) {
                         absl::StrAppend(out, issue.message());
                       });

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  EXPECT_THAT(checked_ast->type_map(),
              Contains(Pair(checked_ast->root_expr().id(),
                            Eq(test_case.expected_result_type))));
}

INSTANTIATE_TEST_SUITE_P(
    TestStrictNullAssignment, StrictNullAssignmentTest,
    ::testing::Values(
        // Legacy nullability behaviors rejected.
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_duration: null}",
            .expected_result_type = AstType(),
            .error_substring =
                "'single_duration' is 'google.protobuf.Duration' but provided "
                "type is 'null_type'"},
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_timestamp: null}",
            .expected_result_type = AstType(),
            .error_substring =
                "'single_timestamp' is 'google.protobuf.Timestamp' but "
                "provided type is 'null_type'"},
        CheckedExprTestCase{
            .expr = "TestAllTypes{single_nested_message: null}",
            .expected_result_type = AstType(),
            // Debug string includes descriptor address.
            .error_substring = "but provided type is 'null_type'"},
        CheckedExprTestCase{
            .expr = "TestAllTypes{}.single_duration == null",
            .expected_result_type = AstType(),
            .error_substring = "no matching overload for '_==_'",
        },
        CheckedExprTestCase{
            .expr = "TestAllTypes{}.single_timestamp == null",
            .expected_result_type = AstType(),
            .error_substring = "no matching overload for '_==_'"},
        CheckedExprTestCase{
            .expr = "TestAllTypes{}.single_nested_message == null",
            .expected_result_type = AstType(),
            .error_substring = "no matching overload for '_==_'",
        },
        CheckedExprTestCase{
            .expr = "false ? [null] : [TestAllTypes{}.single_duration]",
            .expected_result_type = AstType(),
            .error_substring = "no matching overload for '_?_:_'",
        }));

// Returns `innermost` between `depth` repetitions of `prefix` and of `suffix`,
// e.g. Nested("[", "1", "]", 2) is `[[1]]`.
std::string Nested(absl::string_view prefix, absl::string_view innermost,
                   absl::string_view suffix, int depth) {
  std::string result;
  for (int i = 0; i < depth; ++i) {
    absl::StrAppend(&result, prefix);
  }
  absl::StrAppend(&result, innermost);
  for (int i = 0; i < depth; ++i) {
    absl::StrAppend(&result, suffix);
  }
  return result;
}

// Returns a list literal with `count` elements, each nested one level deeper
// than the last: `Nested(prefix, innermost, suffix, depth)` for each depth
// from 0.
std::string IncreasinglyNestedElements(absl::string_view prefix,
                                       absl::string_view innermost,
                                       absl::string_view suffix, int count) {
  std::vector<std::string> elements;
  for (int depth = 0; depth < count; ++depth) {
    elements.push_back(Nested(prefix, innermost, suffix, depth));
  }
  return absl::StrCat("[", absl::StrJoin(elements, ", "), "]");
}

// Each element of these literals is nested one level deeper than the last, so
// the element type is inferred as a chain of bound type params.
INSTANTIATE_TEST_SUITE_P(
    IncreasinglyNestedLiterals, TypeDecayTest,
    testing::Values(
        // [[], [[]], [[[]]], ...]
        TypeDecayTestCase{IncreasinglyNestedElements("[", "[]", "]", 24),
                          Nested("list(", "dyn", ")", 25)},
        // [{}, {'a': {}}, {'a': {'a': {}}}, ...]
        TypeDecayTestCase{
            IncreasinglyNestedElements("{'a': ", "{}", "}", 20),
            absl::StrCat("list(",
                         Nested("map(string, ", "map(dyn, dyn)", ")", 19),
                         ")")}));

TEST(TypeCheckerImplTest, RecheckClearsStaleMetadata) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), absl_testing::IsOk());

  env.InsertVariableIfAbsent(MakeVariableDecl("x", IntType()));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, MakeTestParsedAst("x"));

  // Artificially inject stale metadata for IDs that do not exist.
  constexpr int64_t kStaleId = 9999;
  ast->mutable_reference_map()[kStaleId] =
      Reference("stale_ref", {}, Constant());
  ast->mutable_type_map()[kStaleId] = TypeSpec(PrimitiveType::kInt64);

  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));
  EXPECT_TRUE(result.IsValid());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());

  EXPECT_EQ(checked_ast->reference_map().find(kStaleId),
            checked_ast->reference_map().end());
  EXPECT_EQ(checked_ast->type_map().find(kStaleId),
            checked_ast->type_map().end());
}

// Returns an expression in which the type deduced for `x0` is a map nested
// `depth` levels deep in both its key and its value: 2^(depth + 1) - 1 nodes.
//
// `body` is a bool expression with `x0` to `x<depth>` in scope.
std::string NestedMapTypeExpr(int depth, absl::string_view body) {
  std::string expr;
  for (int i = 0; i < depth; ++i) {
    absl::StrAppend(&expr, "x", i, " == {x", i + 1, ": x", i + 1, "} && ");
  }
  absl::StrAppend(&expr, body);
  for (int i = depth; i >= 0; --i) {
    expr = absl::StrCat("[].all(x", i, ", ", expr, ")");
  }
  return expr;
}

// Returns a list type nested `depth` levels deep: depth + 1 nodes.
Type NestedListType(google::protobuf::Arena* arena, int depth, const Type& leaf) {
  Type result = leaf;
  for (int i = 0; i < depth; ++i) {
    result = ListType(arena, result);
  }
  return result;
}

// Returns a map type nested `depth` levels deep in both its key and its value,
// with `leaf` at the leaves: 2^(depth + 1) - 1 nodes.
Type NestedMapType(google::protobuf::Arena* arena, int depth, const Type& leaf) {
  if (depth == 0) {
    return leaf;
  }
  Type param = NestedMapType(arena, depth - 1, leaf);
  return MapType(arena, param, param);
}

std::vector<TypeCheckIssue> ErrorIssues(const ValidationResult& result) {
  std::vector<TypeCheckIssue> errors;
  for (const TypeCheckIssue& issue : result.GetIssues()) {
    if (issue.severity() == Severity::kError) {
      errors.push_back(issue);
    }
  }
  return errors;
}

struct TypeComplexityLimitOptionTestCase {
  std::string expr;
  int max_type_complexity;
  // The column of the expected error. Unset if the expression is valid.
  std::optional<int> error_column;
};

class TypeComplexityLimitOptionTest
    : public testing::TestWithParam<TypeComplexityLimitOptionTestCase> {};

TEST_P(TypeComplexityLimitOptionTest, Check) {
  const TypeComplexityLimitOptionTestCase& test_case = GetParam();
  google::protobuf::Arena arena;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  // 5 nodes.
  env.InsertVariableIfAbsent(
      MakeVariableDecl("list_of_int", NestedListType(&arena, 4, IntType())));
  // 41 nodes each, nested 40 deep.
  env.InsertVariableIfAbsent(MakeVariableDecl(
      "deep_list_of_int", NestedListType(&arena, 40, IntType())));
  env.InsertVariableIfAbsent(MakeVariableDecl(
      "deep_list_of_string", NestedListType(&arena, 40, StringType())));
  // 31 nodes each.
  env.InsertVariableIfAbsent(
      MakeVariableDecl("map_of_int", NestedMapType(&arena, 4, IntType())));
  env.InsertVariableIfAbsent(
      MakeVariableDecl("map_of_dyn", NestedMapType(&arena, 4, DynType())));
  CheckerOptions options;
  options.max_type_complexity = test_case.max_type_complexity;
  MacroRegistry registry;
  ASSERT_THAT(cel::test::RegisterTestMacros(registry), IsOk());
  TypeCheckerImpl impl(std::move(env), options);
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAstWithMacros(test_case.expr, registry));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  if (!test_case.error_column.has_value()) {
    EXPECT_TRUE(result.IsValid()) << result.FormatError();
    return;
  }
  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              ElementsAre(IsIssueWithLocation(
                  1, *test_case.error_column,
                  absl::StrCat("maximum type complexity exceeded: ",
                               test_case.max_type_complexity))));
}

INSTANTIATE_TEST_SUITE_P(
    TypeComplexityLimitOptionTest, TypeComplexityLimitOptionTest,
    testing::Values(
        // The limit is inclusive.
        TypeComplexityLimitOptionTestCase{"[[[1]]]", 4, std::nullopt},
        // Reported once, for the innermost list over the limit.
        TypeComplexityLimitOptionTestCase{"[[[[[[1]]]]]]", 4, 2},
        // The limit also applies to declared types.
        TypeComplexityLimitOptionTestCase{"list_of_int", 4, 0},
        // The first element of a list. The list is not deduced as list(dyn).
        TypeComplexityLimitOptionTestCase{"[deep_list_of_int] == []", 4, 1},
        // Binding the element type to the type of the first element is within
        // the limit. Widening it for the second one is not. The list is not
        // deduced as list(dyn).
        TypeComplexityLimitOptionTestCase{"[map_of_int, map_of_dyn] == []", 5,
                                          13},
        // As above, for map values. The map is not deduced as map(int, dyn).
        TypeComplexityLimitOptionTestCase{
            "{1: map_of_int, 2: map_of_dyn} == {}", 5, 19},
        // Reporting an optional element that isn't an optional. The rest of
        // the elements are not checked.
        TypeComplexityLimitOptionTestCase{"[?[[[1]]], ?1]", 4, 2},
        // As above, for an optional map entry.
        TypeComplexityLimitOptionTestCase{"{?1: [[[1]]], ?2: 1}", 4, 5},
        // Joining the arguments of a call. Not reported as a missing overload.
        TypeComplexityLimitOptionTestCase{
            "deep_list_of_int == deep_list_of_string", 4, 17},
        // A cel.@block initializer exceeding the limit stops before later ones.
        TypeComplexityLimitOptionTestCase{
            "cel.block([list_of_int, undefined_var], cel.index(0))", 4, 11}));

TEST(TypeCheckerImplTest, TypeComplexityLimitStopsChecking) {
  google::protobuf::Arena arena;
  CheckerOptions options;
  options.max_type_complexity = 4;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env), options);
  ASSERT_OK_AND_ASSIGN(
      auto ast, MakeTestParsedAst("[undefined1, [[[[[1]]]]], undefined2]"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  // Issues found before the limit was exceeded are kept. The rest of the
  // expression is not checked.
  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(
      result.GetIssues(),
      ElementsAre(
          IsIssueWithSubstring(Severity::kError,
                               "undeclared reference to 'undefined1'"),
          IsIssueWithLocation(1, 14, "maximum type complexity exceeded: 4")));
}

TEST(TypeCheckerImplTest, TypeComplexityLimitDefault) {
  google::protobuf::Arena arena;
  {
    TypeCheckEnv env(GetSharedTestingDescriptorPool());
    ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
    TypeCheckerImpl impl(std::move(env));
    // 63 nodes.
    ASSERT_OK_AND_ASSIGN(auto ast,
                         MakeTestParsedAst(NestedMapTypeExpr(
                             5, "(true ? x0 : x0) == x0 && [x0] == [x0]")));
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

    EXPECT_TRUE(result.IsValid()) << result.FormatError();
  }
  {
    TypeCheckEnv env(GetSharedTestingDescriptorPool());
    ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
    TypeCheckerImpl impl(std::move(env));
    // 127 nodes.
    ASSERT_OK_AND_ASSIGN(auto ast,
                         MakeTestParsedAst(NestedMapTypeExpr(6, "true")));
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

    EXPECT_FALSE(result.IsValid());
    EXPECT_THAT(ErrorIssues(result),
                ElementsAre(IsIssueWithSubstring(
                    Severity::kError, "maximum type complexity exceeded: 64")));
  }
}

struct TypeComplexityLimitTestCase {
  // A bool expression with `x0` in scope, whose type has 127 nodes.
  std::string body;
  // The expected location of the error, as a column in `body`.
  int column;
};

class TypeComplexityLimitTest
    : public testing::TestWithParam<TypeComplexityLimitTestCase> {};

TEST_P(TypeComplexityLimitTest, ReportsErrorOnce) {
  const TypeComplexityLimitTestCase& test_case = GetParam();
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  TypeCheckerImpl impl(std::move(env));
  std::string expr = NestedMapTypeExpr(6, test_case.body);
  int body_offset = static_cast<int>(expr.find(test_case.body));
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst(expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(ErrorIssues(result), ElementsAre(IsIssueWithLocation(
                                       1, body_offset + test_case.column,
                                       "maximum type complexity exceeded: 64")))
      << result.FormatError();
}

INSTANTIATE_TEST_SUITE_P(
    TypeComplexityLimitTest, TypeComplexityLimitTest,
    testing::Values(
        // The result of a call.
        TypeComplexityLimitTestCase{"(true ? x0 : x0) == x0", 6},
        // The argument of a call is the error; the call is not reported.
        TypeComplexityLimitTestCase{"[true ? x0 : x0] == []", 6},
        // A list literal.
        TypeComplexityLimitTestCase{"[x0] == []", 0},
        // A map literal.
        TypeComplexityLimitTestCase{"{1: x0} == {}", 0},
        // The result of a comprehension.
        TypeComplexityLimitTestCase{"[1].map(y, x0) == []", 7},
        // The range of a comprehension.
        TypeComplexityLimitTestCase{"x0.all(y, true)", 0},
        // The operand of a field selection.
        TypeComplexityLimitTestCase{"x0.foo == 1", 0},
        // The rest of a chain of field selections is not checked.
        TypeComplexityLimitTestCase{"x0.f.g.h == 1", 0},
        // As above, where the chain is the target of a call.
        TypeComplexityLimitTestCase{"x0.f.g.undefined()", 0}));

TEST(TypeCheckerImplTest, TypeComplexityLimitReplacesTypeMismatch) {
  google::protobuf::Arena arena;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  env.InsertVariableIfAbsent(
      MakeVariableDecl("a", NestedListType(&arena, 4, IntType())));
  env.set_expected_type(StringType());
  CheckerOptions options;
  options.max_type_complexity = 4;
  TypeCheckerImpl impl(std::move(env), options);
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("a"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  // The mismatch can't be described without writing out the type.
  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              ElementsAre(IsIssueWithLocation(
                  1, 0, "maximum type complexity exceeded: 4")));
}

TEST(TypeCheckerImplTest, TypeComplexityLimitOnExpectedTypeAssignability) {
  google::protobuf::Arena arena;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  // Inverted from a realistic case (where the expression's inferred type would
  // be large rather than the expected type): checking a small expression (`[]`)
  // against a deeply nested expected type ensures the expression itself passes
  // checking and `AssertExpectedType` hits `Assignability::kLimitExceeded`
  // directly in `CheckAssignable`.
  env.set_expected_type(NestedListType(&arena, 17, IntType()));
  CheckerOptions options;
  options.max_type_complexity = 4;
  TypeCheckerImpl impl(std::move(env), options);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, MakeTestParsedAst("[]"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  EXPECT_FALSE(result.IsValid());
  EXPECT_THAT(result.GetIssues(),
              ElementsAre(IsIssueWithLocation(
                  1, 0, "maximum type complexity exceeded: 4")));
}

// Returns `count` conditions on a single variable `x0`. With n conditions, the
// type deduced for `x0` is a map nested n + 1 levels deep in both its key and
// its value: 2^(n + 2) - 1 nodes.
std::string NestedMapConditions(int count) {
  std::vector<std::string> conditions;
  std::string operand = "x0";
  for (int i = 0; i < count; ++i) {
    conditions.push_back(absl::StrCat(operand, "[", operand, "[{}]] == {}"));
    absl::StrAppend(&operand, "[{}]");
  }
  return absl::StrJoin(conditions, " && ");
}

absl::Status RegisterMapIndex(google::protobuf::Arena* arena, TypeCheckEnv& env) {
  FunctionDecl index_op;
  index_op.set_name("_[_]");
  CEL_RETURN_IF_ERROR(index_op.AddOverload(
      MakeOverloadDecl("index_list",
                       /*return_type=*/TypeParamType("A"),
                       ListType(arena, TypeParamType("A")), IntType())));
  CEL_RETURN_IF_ERROR(index_op.AddOverload(
      MakeOverloadDecl("index_map",
                       /*return_type=*/TypeParamType("B"),
                       MapType(arena, TypeParamType("A"), TypeParamType("B")),
                       TypeParamType("A"))));
  env.InsertOrReplaceFunction(std::move(index_op));
  return absl::OkStatus();
}

struct NestedMapConditionsTestCase {
  // `%s` is replaced by the conditions.
  std::string format;
  // The number of conditions that puts the largest deduced type exactly at
  // the default limit.
  int conditions_at_limit;
};

class NestedMapConditionsTest
    : public testing::TestWithParam<NestedMapConditionsTestCase> {};

TEST_P(NestedMapConditionsTest, DefaultLimit) {
  const NestedMapConditionsTestCase& test_case = GetParam();
  google::protobuf::Arena arena;
  {
    TypeCheckEnv env(GetSharedTestingDescriptorPool());
    ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
    ASSERT_THAT(RegisterMapIndex(&arena, env), IsOk());
    TypeCheckerImpl impl(std::move(env));
    ASSERT_OK_AND_ASSIGN(
        auto ast,
        MakeTestParsedAst(absl::StrReplaceAll(
            test_case.format,
            {{"%s", NestedMapConditions(test_case.conditions_at_limit)}})));
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

    EXPECT_TRUE(result.IsValid()) << result.FormatError();
  }
  {
    TypeCheckEnv env(GetSharedTestingDescriptorPool());
    ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
    ASSERT_THAT(RegisterMapIndex(&arena, env), IsOk());
    TypeCheckerImpl impl(std::move(env));
    ASSERT_OK_AND_ASSIGN(
        auto ast,
        MakeTestParsedAst(absl::StrReplaceAll(
            test_case.format,
            {{"%s", NestedMapConditions(test_case.conditions_at_limit + 1)}})));
    ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

    EXPECT_FALSE(result.IsValid());
    EXPECT_THAT(result.GetIssues(),
                ElementsAre(IsIssueWithSubstring(
                    Severity::kError, "maximum type complexity exceeded: 64")));
  }
}

INSTANTIATE_TEST_SUITE_P(
    NestedMapConditionsTest, NestedMapConditionsTest,
    testing::Values(
        // The type of `x0` is only written out after the whole expression is
        // checked. 63 nodes with 4 conditions.
        NestedMapConditionsTestCase{"[{}].all(x0, %s)", 4},
        // The result is a list of `x0`: 64 nodes with 4 conditions.
        NestedMapConditionsTestCase{"[{}].map(x0, (%s) ? x0 : x0)", 4}));

class DeclaredEnumTypesTest
    : public testing::TestWithParam<CheckedExprTestCase> {};

TEST_P(DeclaredEnumTypesTest, Check) {
  const CheckedExprTestCase& test_case = GetParam();
  google::protobuf::Arena arena;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_OK_AND_ASSIGN(ExpressionContainer container,
                       MakeExpressionContainer("cel.expr.conformance.proto3"));
  env.set_container(std::move(container));
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  const google::protobuf::EnumDescriptor* nested_desc =
      GetSharedTestingDescriptorPool()->FindEnumTypeByName(
          "cel.expr.conformance.proto3.TestAllTypes.NestedEnum");
  const google::protobuf::EnumDescriptor* global_desc =
      GetSharedTestingDescriptorPool()->FindEnumTypeByName(
          "cel.expr.conformance.proto3.GlobalEnum");
  ASSERT_NE(nested_desc, nullptr);
  ASSERT_NE(global_desc, nullptr);
  Type nested_enum = EnumType(nested_desc);
  Type global_enum = EnumType(global_desc);

  ASSERT_TRUE(
      env.InsertVariableIfAbsent(MakeVariableDecl("nested_enum", nested_enum)));
  ASSERT_TRUE(
      env.InsertVariableIfAbsent(MakeVariableDecl("global_enum", global_enum)));
  ASSERT_TRUE(env.InsertVariableIfAbsent(
      MakeVariableDecl("nested_enums", ListType(&arena, nested_enum))));
  ASSERT_TRUE(env.InsertVariableIfAbsent(
      MakeVariableDecl("global_enums", ListType(&arena, global_enum))));
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl fn_decl,
      MakeFunctionDecl(
          "takes_global",
          MakeOverloadDecl("takes_global", global_enum, global_enum)));
  ASSERT_TRUE(env.InsertFunctionIfAbsent(std::move(fn_decl)));

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast,
                       MakeTestParsedAst(test_case.expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       impl.Check(std::move(ast), &arena));
  ASSERT_TRUE(result.IsValid())
      << test_case.expr << ": " << result.FormatError();
  EXPECT_THAT(result.GetIssues(), IsEmpty()) << test_case.expr;
  ExpectNoResolvedEnumTypes(result);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());
  EXPECT_THAT(checked_ast->type_map(),
              Contains(Pair(checked_ast->root_expr().id(),
                            Eq(test_case.expected_result_type))))
      << cel::test::FormatBaselineAst(*checked_ast);
}

INSTANTIATE_TEST_SUITE_P(
    DeclaredEnumTypes, DeclaredEnumTypesTest,
    ::testing::Values(
        CheckedExprTestCase{
            .expr = "{nested_enum: 'a'}",
            .expected_result_type = AstType(
                MapTypeSpec(std::make_unique<AstType>(PrimitiveType::kInt64),
                            std::make_unique<AstType>(PrimitiveType::kString))),
        },
        CheckedExprTestCase{
            .expr = "nested_enum == global_enum",
            .expected_result_type = AstType(PrimitiveType::kBool),
        },
        CheckedExprTestCase{
            .expr = "[nested_enum, global_enum]",
            .expected_result_type = AstType(
                ListTypeSpec(std::make_unique<AstType>(PrimitiveType::kInt64))),
        },
        CheckedExprTestCase{
            .expr = "[nested_enums, global_enums]",
            .expected_result_type =
                AstType(ListTypeSpec(std::make_unique<AstType>(ListTypeSpec(
                    std::make_unique<AstType>(PrimitiveType::kInt64))))),
        },
        CheckedExprTestCase{
            .expr = "takes_global(nested_enum)",
            .expected_result_type = AstType(PrimitiveType::kInt64),
        }));

TEST(TypeCheckerImplTest, ExpectedEnumTypeNormalizesInferredTypeToInt) {
  google::protobuf::Arena arena;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  const google::protobuf::EnumDescriptor* nested_desc =
      GetSharedTestingDescriptorPool()->FindEnumTypeByName(
          "cel.expr.conformance.proto3.TestAllTypes.NestedEnum");
  ASSERT_NE(nested_desc, nullptr);
  env.set_expected_type(ListType(&arena, EnumType(nested_desc)));
  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, MakeTestParsedAst("[]"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       impl.Check(std::move(ast), &arena));
  ASSERT_TRUE(result.IsValid()) << result.FormatError();
  EXPECT_THAT(result.GetIssues(), IsEmpty());
  ExpectNoResolvedEnumTypes(result);
  Type resolved =
      result.GetResolvedTypeMap().at(result.GetAst()->root_expr().id());
  ASSERT_TRUE(resolved.IsList());
  EXPECT_TRUE(resolved.GetList().GetElement().IsInt());
}

TEST(TypeCheckerImplTest, BoundTypeVarInOptionalContainerLiteral) {
  google::protobuf::Arena arena;
  TypeCheckEnv env(GetSharedTestingDescriptorPool());
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());
  ASSERT_TRUE(env.InsertVariableIfAbsent(
      MakeVariableDecl("opt_int", OptionalType(&arena, IntType()))));
  TypeCheckerImpl impl(std::move(env));

  {
    ASSERT_OK_AND_ASSIGN(
        std::unique_ptr<Ast> ast,
        MakeTestParsedAst("[].map(x, x == opt_int ? [?x] : [])"));
    ASSERT_OK_AND_ASSIGN(ValidationResult result,
                         impl.Check(std::move(ast), &arena));
    ASSERT_TRUE(result.IsValid()) << result.FormatError();
    EXPECT_THAT(result.GetIssues(), IsEmpty());
    ExpectNoResolvedEnumTypes(result);
    Type resolved =
        result.GetResolvedTypeMap().at(result.GetAst()->root_expr().id());
    ASSERT_TRUE(resolved.IsList());
    ASSERT_TRUE(resolved.GetList().GetElement().IsList());
    EXPECT_TRUE(resolved.GetList().GetElement().GetList().GetElement().IsInt());
  }

  {
    ASSERT_OK_AND_ASSIGN(
        std::unique_ptr<Ast> ast,
        MakeTestParsedAst("[].map(x, x == opt_int ? {?'a': x} : {})"));
    ASSERT_OK_AND_ASSIGN(ValidationResult result,
                         impl.Check(std::move(ast), &arena));
    ASSERT_TRUE(result.IsValid()) << result.FormatError();
    EXPECT_THAT(result.GetIssues(), IsEmpty());
    ExpectNoResolvedEnumTypes(result);
    Type resolved =
        result.GetResolvedTypeMap().at(result.GetAst()->root_expr().id());
    ASSERT_TRUE(resolved.IsList());
    ASSERT_TRUE(resolved.GetList().GetElement().IsMap());
    EXPECT_TRUE(resolved.GetList().GetElement().GetMap().GetKey().IsString());
    EXPECT_TRUE(resolved.GetList().GetElement().GetMap().GetValue().IsInt());
  }
}

TEST(TypeCheckerImplTest, ChainedBlockBindingsResolveInOrder) {
  TypeCheckEnv env(GetSharedTestingDescriptorPool());

  google::protobuf::Arena arena;
  ASSERT_THAT(RegisterMinimalBuiltins(&arena, env), IsOk());

  MacroRegistry registry;
  ASSERT_THAT(cel::test::RegisterTestMacros(registry), IsOk());

  TypeCheckerImpl impl(std::move(env));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast,
                       MakeTestParsedAstWithMacros(
                           "cel.block([1, cel.index(0) + 2, cel.index(1) + 3, "
                           "cel.index(2) > 5, cel.index(3) ? 10 : 20, "
                           "cel.index(4) + 1], cel.index(5) == 11)",
                           registry));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, impl.Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid()) << result.FormatError();
  EXPECT_THAT(result.GetIssues(), IsEmpty());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> checked_ast, result.ReleaseAst());
  EXPECT_EQ(
      checked_ast->type_map().at(checked_ast->root_expr().id()).primitive(),
      PrimitiveType::kBool);
}

}  // namespace
}  // namespace checker_internal
}  // namespace cel
