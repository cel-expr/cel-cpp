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

#include "cel-cpp/checker/internal/type_checker_builder_impl.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "cel-cpp/checker/checker_options.h"
#include "cel-cpp/checker/internal/test_ast_helpers.h"
#include "cel-cpp/checker/optional.h"
#include "cel-cpp/checker/standard_library.h"
#include "cel-cpp/checker/type_checker.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/container.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/type_introspector.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/internal/testing_descriptor_pool.h"
#include "google/protobuf/arena.h"

namespace cel::checker_internal {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;

struct ContextDeclsTestCase {
  std::string expr;
  TypeSpec expected_type;
};

class ContextDeclsFieldsDefinedTest
    : public testing::TestWithParam<ContextDeclsTestCase> {};

TEST_P(ContextDeclsFieldsDefinedTest, ContextDeclsFieldsDefined) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddContextDeclaration("cel.expr.conformance.proto3.TestAllTypes"),
      IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> type_checker,
                       builder.Build());
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst(GetParam().expr));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       type_checker->Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());

  EXPECT_EQ(result.GetAst()->GetReturnType(), GetParam().expected_type);
}

INSTANTIATE_TEST_SUITE_P(
    TestAllTypes, ContextDeclsFieldsDefinedTest,
    testing::Values(
        ContextDeclsTestCase{"single_int64", TypeSpec(PrimitiveType::kInt64)},
        ContextDeclsTestCase{"single_uint32", TypeSpec(PrimitiveType::kUint64)},
        ContextDeclsTestCase{"single_double", TypeSpec(PrimitiveType::kDouble)},
        ContextDeclsTestCase{"single_string", TypeSpec(PrimitiveType::kString)},
        ContextDeclsTestCase{"single_any", TypeSpec(WellKnownTypeSpec::kAny)},
        ContextDeclsTestCase{"single_duration",
                             TypeSpec(WellKnownTypeSpec::kDuration)},
        ContextDeclsTestCase{
            "single_bool_wrapper",
            TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kBool))},
        ContextDeclsTestCase{
            "list_value",
            TypeSpec(ListTypeSpec(std::make_unique<TypeSpec>(DynTypeSpec())))},
        ContextDeclsTestCase{
            "standalone_message",
            TypeSpec(MessageTypeSpec(
                "cel.expr.conformance.proto3.TestAllTypes.NestedMessage"))},
        ContextDeclsTestCase{"standalone_enum",
                             TypeSpec(PrimitiveType::kInt64)},
        ContextDeclsTestCase{"repeated_bytes",
                             TypeSpec(ListTypeSpec(std::make_unique<TypeSpec>(
                                 PrimitiveType::kBytes)))},
        ContextDeclsTestCase{"repeated_nested_enum",
                             TypeSpec(ListTypeSpec(std::make_unique<TypeSpec>(
                                 PrimitiveType::kInt64)))},
        ContextDeclsTestCase{
            "repeated_nested_message",
            TypeSpec(ListTypeSpec(std::make_unique<TypeSpec>(MessageTypeSpec(
                "cel.expr.conformance.proto3.TestAllTypes.NestedMessage"))))},
        ContextDeclsTestCase{
            "map_int32_timestamp",
            TypeSpec(MapTypeSpec(
                std::make_unique<TypeSpec>(PrimitiveType::kInt64),
                std::make_unique<TypeSpec>(WellKnownTypeSpec::kTimestamp)))},
        ContextDeclsTestCase{
            "single_struct",
            TypeSpec(
                MapTypeSpec(std::make_unique<TypeSpec>(PrimitiveType::kString),
                            std::make_unique<TypeSpec>(DynTypeSpec())))}));

TEST(ContextDeclsWithProtoTypeMaskTest, ErrorOnEmptyFieldPaths) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddContextDeclarationWithProtoTypeMask(
                  "cel.expr.conformance.proto3.TestAllTypes", {}),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "field paths cannot be the empty set"));
}

TEST(ContextDeclsWithProtoTypeMaskTest, ErrorOnUnknownFieldPath) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddContextDeclarationWithProtoTypeMask(
          "cel.expr.conformance.proto3.TestAllTypes", {"unknown_field"}),
      StatusIs(absl::StatusCode::kInvalidArgument,
               "could not select field 'unknown_field' from type "
               "'cel.expr.conformance.proto3.TestAllTypes'"));
}

class ContextDeclsWithProtoTypeMaskFieldsDefinedTest
    : public testing::TestWithParam<ContextDeclsTestCase> {};

std::string LogFieldName(absl::string_view field_name, absl::string_view expr) {
  return absl::StrCat("field_name: ", field_name, ", expr: ", expr);
}

TEST_P(ContextDeclsWithProtoTypeMaskFieldsDefinedTest,
       ContextDeclsWithProtoTypeMaskFieldsDefined) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddContextDeclarationWithProtoTypeMask(
          "cel.expr.conformance.proto3.TestAllTypes", {GetParam().expr}),
      IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> type_checker,
                       builder.Build());
  std::vector<std::string> field_names = {"single_int64",
                                          "single_uint32",
                                          "single_double",
                                          "single_string",
                                          "single_any",
                                          "single_duration",
                                          "single_bool_wrapper",
                                          "list_value",
                                          "standalone_message",
                                          "standalone_enum",
                                          "repeated_bytes",
                                          "repeated_nested_enum",
                                          "repeated_nested_message",
                                          "map_int32_timestamp",
                                          "single_struct"};
  for (auto& field_name : field_names) {
    ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst(field_name));
    ASSERT_OK_AND_ASSIGN(ValidationResult result,
                         type_checker->Check(std::move(ast)));
    if (field_name == GetParam().expr) {
      // The field name that is part of the proto type mask is visible.
      ASSERT_TRUE(result.IsValid())
          << LogFieldName(field_name, GetParam().expr);
      EXPECT_EQ(result.GetAst()->GetReturnType(), GetParam().expected_type)
          << LogFieldName(field_name, GetParam().expr);
    } else {
      // The field names that are not part of the proto type mask are not
      // visible.
      EXPECT_FALSE(result.IsValid())
          << LogFieldName(field_name, GetParam().expr);
    }
  }
}

INSTANTIATE_TEST_SUITE_P(
    TestAllTypes, ContextDeclsWithProtoTypeMaskFieldsDefinedTest,
    testing::Values(
        ContextDeclsTestCase{"single_int64", TypeSpec(PrimitiveType::kInt64)},
        ContextDeclsTestCase{"single_uint32", TypeSpec(PrimitiveType::kUint64)},
        ContextDeclsTestCase{"single_double", TypeSpec(PrimitiveType::kDouble)},
        ContextDeclsTestCase{"single_string", TypeSpec(PrimitiveType::kString)},
        ContextDeclsTestCase{"single_any", TypeSpec(WellKnownTypeSpec::kAny)},
        ContextDeclsTestCase{"single_duration",
                             TypeSpec(WellKnownTypeSpec::kDuration)},
        ContextDeclsTestCase{
            "single_bool_wrapper",
            TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kBool))},
        ContextDeclsTestCase{
            "list_value",
            TypeSpec(ListTypeSpec(std::make_unique<TypeSpec>(DynTypeSpec())))},
        ContextDeclsTestCase{
            "standalone_message",
            TypeSpec(MessageTypeSpec(
                "cel.expr.conformance.proto3.TestAllTypes.NestedMessage"))},
        ContextDeclsTestCase{"standalone_enum",
                             TypeSpec(PrimitiveType::kInt64)},
        ContextDeclsTestCase{"repeated_bytes",
                             TypeSpec(ListTypeSpec(std::make_unique<TypeSpec>(
                                 PrimitiveType::kBytes)))},
        ContextDeclsTestCase{"repeated_nested_enum",
                             TypeSpec(ListTypeSpec(std::make_unique<TypeSpec>(
                                 PrimitiveType::kInt64)))},
        ContextDeclsTestCase{
            "repeated_nested_message",
            TypeSpec(ListTypeSpec(std::make_unique<TypeSpec>(MessageTypeSpec(
                "cel.expr.conformance.proto3.TestAllTypes.NestedMessage"))))},
        ContextDeclsTestCase{
            "map_int32_timestamp",
            TypeSpec(MapTypeSpec(
                std::make_unique<TypeSpec>(PrimitiveType::kInt64),
                std::make_unique<TypeSpec>(WellKnownTypeSpec::kTimestamp)))},
        ContextDeclsTestCase{
            "single_struct",
            TypeSpec(
                MapTypeSpec(std::make_unique<TypeSpec>(PrimitiveType::kString),
                            std::make_unique<TypeSpec>(DynTypeSpec())))}));

TEST(ContextDeclsTest, RepeatedEnumContextFieldWidensWithWrapperToInt) {
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddContextDeclaration("cel.expr.conformance.proto3.TestAllTypes"),
      IsOk());
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl index_op,
      MakeFunctionDecl(
          "_[_]",
          MakeOverloadDecl("index_list", TypeParamType("A"),
                           ListType(&arena, TypeParamType("A")), IntType())));
  ASSERT_THAT(builder.AddFunction(std::move(index_op)), IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> type_checker,
                       builder.Build());

  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<Ast> ast,
      MakeTestParsedAst("[repeated_nested_enum[0], single_int64_wrapper]"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       type_checker->Check(std::move(ast), &arena));
  ASSERT_TRUE(result.IsValid()) << result.FormatError();
  EXPECT_EQ(result.GetAst()->GetReturnType(),
            TypeSpec(ListTypeSpec(std::make_unique<TypeSpec>(
                PrimitiveTypeWrapper(PrimitiveType::kInt64)))));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> enum_ast,
                       MakeTestParsedAst("repeated_nested_enum[0]"));
  ASSERT_OK_AND_ASSIGN(ValidationResult enum_result,
                       type_checker->Check(std::move(enum_ast), &arena));
  ASSERT_TRUE(enum_result.IsValid()) << enum_result.FormatError();
  EXPECT_TRUE(enum_result.GetResolvedTypeMap()
                  .at(enum_result.GetAst()->root_expr().id())
                  .IsInt());
}

TEST(ContextDeclsWithProtoTypeMaskTest, FieldsInMaskAreVisibleFieldAccess) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddContextDeclarationWithProtoTypeMask(
                  "cel.expr.conformance.proto3.NestedTestAllTypes",
                  {"payload.standalone_message.bb", "payload.single_int32"}),
              IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> type_checker,
                       builder.Build());
  // Visible field: standalone_message.bb
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("payload.standalone_message.bb"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       type_checker->Check(std::move(ast)));
  ASSERT_TRUE(result.IsValid());
  EXPECT_EQ(result.GetAst()->GetReturnType(), TypeSpec(PrimitiveType::kInt64));
  // Visible field: single_int32
  ASSERT_OK_AND_ASSIGN(ast, MakeTestParsedAst("payload.single_int32"));
  ASSERT_OK_AND_ASSIGN(result, type_checker->Check(std::move(ast)));
  ASSERT_TRUE(result.IsValid());
  EXPECT_EQ(result.GetAst()->GetReturnType(), TypeSpec(PrimitiveType::kInt64));
  // Not Visible field: single_int64
  ASSERT_OK_AND_ASSIGN(ast, MakeTestParsedAst("payload.single_int64"));
  ASSERT_OK_AND_ASSIGN(result, type_checker->Check(std::move(ast)));
  ASSERT_FALSE(result.IsValid());
}

TEST(ContextDeclsWithProtoTypeMaskTest, FieldsInMaskAreVisibleFieldAssignment) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddContextDeclarationWithProtoTypeMask(
                  "cel.expr.conformance.proto3.NestedTestAllTypes",
                  {"payload.standalone_message.bb", "payload.single_int32"}),
              IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> type_checker,
                       builder.Build());
  // Visible field: standalone_message.bb
  ASSERT_OK_AND_ASSIGN(
      auto ast,
      MakeTestParsedAst(
          R"(cel.expr.conformance.proto3.TestAllTypes.NestedMessage{bb: 12345})"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       type_checker->Check(std::move(ast)));
  ASSERT_TRUE(result.IsValid());
  // Visible field: single_int32
  ASSERT_OK_AND_ASSIGN(
      ast,
      MakeTestParsedAst(
          R"(cel.expr.conformance.proto3.TestAllTypes{single_int32: 12345})"));
  ASSERT_OK_AND_ASSIGN(result, type_checker->Check(std::move(ast)));
  ASSERT_TRUE(result.IsValid());
  // Not Visible field: single_int64
  ASSERT_OK_AND_ASSIGN(
      ast,
      MakeTestParsedAst(
          R"(cel.expr.conformance.proto3.TestAllTypes{single_int64: 12345})"));
  ASSERT_OK_AND_ASSIGN(result, type_checker->Check(std::move(ast)));
  ASSERT_FALSE(result.IsValid());
}

TEST(ContextDeclsTest, ErrorOnDuplicateContextDeclaration) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddContextDeclaration("cel.expr.conformance.proto3.TestAllTypes"),
      IsOk());
  EXPECT_THAT(
      builder.AddContextDeclaration("cel.expr.conformance.proto3.TestAllTypes"),
      StatusIs(absl::StatusCode::kAlreadyExists,
               "context declaration 'cel.expr.conformance.proto3.TestAllTypes' "
               "already exists"));
}

TEST(ContextDeclsWithProtoTypeMaskTest, ErrorOnDuplicateContextDeclaration) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddContextDeclarationWithProtoTypeMask(
          "cel.expr.conformance.proto3.TestAllTypes", {"standalone_message"}),
      IsOk());
  EXPECT_THAT(
      builder.AddContextDeclaration("cel.expr.conformance.proto3.TestAllTypes"),
      StatusIs(absl::StatusCode::kAlreadyExists,
               "context declaration 'cel.expr.conformance.proto3.TestAllTypes' "
               "already exists"));
}

TEST(ContextDeclsTest, ErrorOnContextDeclarationNotFound) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  EXPECT_THAT(
      builder.AddContextDeclaration("com.example.UnknownType"),
      StatusIs(absl::StatusCode::kNotFound,
               "context declaration 'com.example.UnknownType' not found"));
}

TEST(ContextDeclsWithProtoTypeMaskTest, ErrorOnContextDeclarationNotFound) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  EXPECT_THAT(
      builder.AddContextDeclarationWithProtoTypeMask("com.example.UnknownType",
                                                     {"any_field_name"}),
      StatusIs(absl::StatusCode::kNotFound,
               "context declaration 'com.example.UnknownType' not found"));
}

TEST(ContextDeclsTest, ErrorOnNonStructMessageType) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  EXPECT_THAT(
      builder.AddContextDeclaration("google.protobuf.Timestamp"),
      StatusIs(
          absl::StatusCode::kInvalidArgument,
          "context declaration 'google.protobuf.Timestamp' is not a struct"));
}

TEST(ContextDeclsWithProtoTypeMaskTest, ErrorOnNonStructMessageType) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  EXPECT_THAT(
      builder.AddContextDeclarationWithProtoTypeMask(
          "google.protobuf.Timestamp", {"any_field_name"}),
      StatusIs(
          absl::StatusCode::kInvalidArgument,
          "context declaration 'google.protobuf.Timestamp' is not a struct"));
}

TEST(ContextDeclsTest, CustomStructNotSupported) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  class MyTypeProvider : public cel::TypeIntrospector {
   public:
    absl::StatusOr<std::optional<Type>> FindTypeImpl(
        absl::string_view name) const override {
      if (name == "com.example.MyStruct") {
        return common_internal::MakeBasicStructType("com.example.MyStruct");
      }
      return std::nullopt;
    }
  };

  builder.AddTypeProvider(std::make_unique<MyTypeProvider>());

  EXPECT_THAT(builder.AddContextDeclaration("com.example.MyStruct"),
              StatusIs(absl::StatusCode::kNotFound,
                       "context declaration 'com.example.MyStruct' not found"));
}

TEST(ContextDeclsWithProtoTypeMaskTest, CustomStructNotSupported) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  class MyTypeProvider : public cel::TypeIntrospector {
   public:
    absl::StatusOr<std::optional<Type>> FindTypeImpl(
        absl::string_view name) const override {
      if (name == "com.example.MyStruct") {
        return common_internal::MakeBasicStructType("com.example.MyStruct");
      }
      return std::nullopt;
    }
  };

  builder.AddTypeProvider(std::make_unique<MyTypeProvider>());

  EXPECT_THAT(builder.AddContextDeclarationWithProtoTypeMask(
                  "com.example.MyStruct", {"any_field_name"}),
              StatusIs(absl::StatusCode::kNotFound,
                       "context declaration 'com.example.MyStruct' not found"));
}

TEST(ContextDeclsTest, ErrorOnOverlappingContextDeclaration) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddContextDeclaration("cel.expr.conformance.proto3.TestAllTypes"),
      IsOk());
  // We resolve the context declaration variables at the Build() call, so the
  // error surfaces then.
  ASSERT_THAT(
      builder.AddContextDeclaration("cel.expr.conformance.proto2.TestAllTypes"),
      IsOk());

  EXPECT_THAT(
      builder.Build(),
      StatusIs(absl::StatusCode::kAlreadyExists,
               "variable 'single_int32' declared multiple times (from context "
               "declaration: 'cel.expr.conformance.proto2.TestAllTypes')"));
}

TEST(ContextDeclsWithProtoTypeMaskTest, ErrorOnOverlappingContextDeclaration) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddContextDeclaration("cel.expr.conformance.proto3.TestAllTypes"),
      IsOk());
  // We resolve the context declaration variables at the Build() call, so the
  // error surfaces then.
  ASSERT_THAT(builder.AddContextDeclarationWithProtoTypeMask(
                  "cel.expr.conformance.proto2.TestAllTypes", {"single_int32"}),
              IsOk());

  EXPECT_THAT(
      builder.Build(),
      StatusIs(absl::StatusCode::kAlreadyExists,
               "variable 'single_int32' declared multiple times (from context "
               "declaration: 'cel.expr.conformance.proto2.TestAllTypes')"));
}

TEST(ContextDeclsWithProtoTypeMaskTest,
     ErrorOnOverlappingContextDeclarationBothProtoTypeMasks) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddContextDeclarationWithProtoTypeMask(
                  "cel.expr.conformance.proto3.TestAllTypes", {"single_int32"}),
              IsOk());
  // We resolve the context declaration variables at the Build() call, so the
  // error surfaces then.
  ASSERT_THAT(builder.AddContextDeclarationWithProtoTypeMask(
                  "cel.expr.conformance.proto2.TestAllTypes", {"single_int32"}),
              IsOk());

  EXPECT_THAT(
      builder.Build(),
      StatusIs(absl::StatusCode::kAlreadyExists,
               "variable 'single_int32' declared multiple times (from context "
               "declaration: 'cel.expr.conformance.proto2.TestAllTypes')"));
}

TEST(ContextDeclsWithProtoTypeMaskTest,
     NonOverlappingContextDeclarationBothProtoTypeMasks) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddContextDeclarationWithProtoTypeMask(
                  "cel.expr.conformance.proto3.TestAllTypes", {"single_int32"}),
              IsOk());
  // We resolve the context declaration variables at the Build() call, so the
  // error surfaces then.
  ASSERT_THAT(builder.AddContextDeclarationWithProtoTypeMask(
                  "cel.expr.conformance.proto2.NestedTestAllTypes",
                  {"payload.single_int64"}),
              IsOk());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> type_checker,
                       builder.Build());
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("single_int32"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       type_checker->Check(std::move(ast)));
  ASSERT_TRUE(result.IsValid());
  ASSERT_OK_AND_ASSIGN(ast, MakeTestParsedAst("payload.single_int64"));
  ASSERT_OK_AND_ASSIGN(result, type_checker->Check(std::move(ast)));
}

TEST(ContextDeclsTest, ErrorOnOverlappingVariableDeclaration) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddContextDeclaration("cel.expr.conformance.proto3.TestAllTypes"),
      IsOk());
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl("single_int64", IntType())),
              IsOk());

  EXPECT_THAT(builder.Build(),
              StatusIs(absl::StatusCode::kAlreadyExists,
                       "variable 'single_int64' declared multiple times"));
}

TEST(ContextDeclsWithProtoTypeMaskTest, ErrorOnOverlappingVariableDeclaration) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddContextDeclarationWithProtoTypeMask(
                  "cel.expr.conformance.proto3.TestAllTypes", {"single_int64"}),
              IsOk());
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl("single_int64", IntType())),
              IsOk());

  EXPECT_THAT(builder.Build(),
              StatusIs(absl::StatusCode::kAlreadyExists,
                       "variable 'single_int64' declared multiple times"));
}

TEST(ContextDeclsWithProtoTypeMaskTest, NonOverlappingVariableDeclaration) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddContextDeclarationWithProtoTypeMask(
                  "cel.expr.conformance.proto3.TestAllTypes", {"single_int32"}),
              IsOk());
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl("single_int64", IntType())),
              IsOk());

  EXPECT_THAT(builder.Build(), IsOk());
}

TEST(TypeCheckerBuilderImplTest,
     InvalidTypeParamNameVariableValidationDisabled) {
  CheckerOptions options;
  options.enable_type_parameter_name_validation = false;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 options);
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl("x", TypeParamType(""))),
              IsOk());
  ASSERT_THAT(builder.AddOrReplaceVariable(
                  MakeVariableDecl("x", TypeParamType("T% foo"))),
              IsOk());
}

TEST(TypeCheckerBuilderImplTest, ErrorOnUnspecifiedMessageType) {
  CheckerOptions options;
  options.enable_type_parameter_name_validation = true;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 options);
  ASSERT_THAT(
      builder.AddVariable(MakeVariableDecl("x", MessageType())),
      StatusIs(absl::StatusCode::kInvalidArgument,
               "an empty message type cannot be used in a type declaration"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnEmptyOpaqueTypeVariable) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddVariable(MakeVariableDecl("x", OpaqueType())),
      StatusIs(absl::StatusCode::kInvalidArgument,
               "an empty opaque type cannot be used in a type declaration"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnEmptyOpaqueTypeFunction) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("f",
                       MakeOverloadDecl("f_empty", OpaqueType(), IntType())));
  ASSERT_THAT(
      builder.AddFunction(decl),
      StatusIs(absl::StatusCode::kInvalidArgument,
               "an empty opaque type cannot be used in a type declaration"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnNestedEmptyOpaqueTypeVariable) {
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddVariable(
          MakeVariableDecl("x", ListType(&arena, OpaqueType()))),
      StatusIs(absl::StatusCode::kInvalidArgument,
               "an empty opaque type cannot be used in a type declaration"));
  ASSERT_THAT(
      builder.AddVariable(
          MakeVariableDecl("y", OpaqueType(&arena, "foo", {OpaqueType()}))),
      StatusIs(absl::StatusCode::kInvalidArgument,
               "an empty opaque type cannot be used in a type declaration"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnEmptyEnumTypeVariable) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddVariable(MakeVariableDecl("x", EnumType())),
      StatusIs(absl::StatusCode::kInvalidArgument,
               "an empty enum type cannot be used in a type declaration"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnEmptyEnumTypeFunction) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("f",
                       MakeOverloadDecl("f_empty", EnumType(), IntType())));
  ASSERT_THAT(
      builder.AddFunction(decl),
      StatusIs(absl::StatusCode::kInvalidArgument,
               "an empty enum type cannot be used in a type declaration"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnEmptyBasicStructTypeVariable) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddVariable(
          MakeVariableDecl("x", common_internal::BasicStructType())),
      StatusIs(absl::StatusCode::kInvalidArgument,
               "an empty struct type cannot be used in a type declaration"));
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl(
                  "y", common_internal::MakeBasicStructType("foo.Bar"))),
              IsOk());
}

TEST(TypeCheckerBuilderImplTest, ErrorOnEmptyFunctionTypeVariable) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl("x", FunctionType())),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "a function type cannot be used in a type declaration"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnEmptyFunctionTypeFunction) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("f",
                       MakeOverloadDecl("f_empty", FunctionType(), IntType())));
  ASSERT_THAT(builder.AddFunction(decl),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "a function type cannot be used in a type declaration"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnFunctionTypeVariable) {
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl(
                  "x", FunctionType(&arena, IntType(), {StringType()}))),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "a function type cannot be used in a type declaration"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnFunctionTypeFunction) {
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  FunctionType func_type(&arena, IntType(), {StringType()});
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl_res,
      MakeFunctionDecl("f", MakeOverloadDecl("f_res", func_type, IntType())));
  ASSERT_THAT(builder.AddFunction(decl_res),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "a function type cannot be used in a type declaration"));

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl_arg,
      MakeFunctionDecl("f", MakeOverloadDecl("f_arg", IntType(), func_type)));
  ASSERT_THAT(builder.AddFunction(decl_arg),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "a function type cannot be used in a type declaration"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnNestedFunctionTypeVariable) {
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl(
                  "x", ListType(&arena, FunctionType(&arena, IntType(),
                                                     {StringType()})))),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "a function type cannot be used in a type declaration"));
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl(
                  "y", OpaqueType(&arena, "foo", {FunctionType()}))),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "a function type cannot be used in a type declaration"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnInvalidTypeParamNameVariable) {
  CheckerOptions options;
  options.enable_type_parameter_name_validation = true;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 options);
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl("x", TypeParamType(""))),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "type parameter name '' is not a valid identifier"));
  ASSERT_THAT(
      builder.AddOrReplaceVariable(
          MakeVariableDecl("x", TypeParamType("T% foo"))),
      StatusIs(absl::StatusCode::kInvalidArgument,
               "type parameter name 'T% foo' is not a valid identifier"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnTooDeepTypeNestingVariable) {
  CheckerOptions options;
  options.max_type_decl_nesting = 2;
  google::protobuf::Arena arena;

  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 options);
  ASSERT_THAT(builder.AddVariable(
                  MakeVariableDecl("x", TypeType(&arena, TypeParamType("T")))),
              IsOk());
  ASSERT_THAT(
      builder.AddOrReplaceVariable(MakeVariableDecl(
          "x", TypeType(&arena, TypeType(&arena, TypeParamType("T% foo"))))),
      StatusIs(absl::StatusCode::kInvalidArgument,
               "type nesting limit of 2 exceeded"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnInvalidTypeParamNameFunction) {
  CheckerOptions options;
  options.enable_type_parameter_name_validation = true;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 options);
  google::protobuf::Arena arena;

  ASSERT_OK_AND_ASSIGN(
      auto fn_decl,
      MakeFunctionDecl(
          "type2",
          MakeOverloadDecl("type2", TypeType(&arena, TypeParamType("")),
                           TypeParamType(""))));
  ASSERT_THAT(builder.AddFunction(fn_decl),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "type parameter name '' is not a valid identifier"));
}

TEST(TypeCheckerBuilderImplTest, ErrorOnTooDeepTypeNestingFunction) {
  CheckerOptions options;
  options.max_type_decl_nesting = 2;
  google::protobuf::Arena arena;

  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 options);
  ASSERT_OK_AND_ASSIGN(
      auto fn_decl,
      MakeFunctionDecl(
          "add", MakeOverloadDecl("add_int", IntType(), IntType(), IntType())));
  ASSERT_THAT(builder.AddFunction(fn_decl), IsOk());

  Type list_type = ListType(&arena, ListType(&arena, IntType()));

  ASSERT_OK_AND_ASSIGN(
      fn_decl,
      MakeFunctionDecl("add", MakeOverloadDecl("add_list_list_int", list_type,
                                               list_type, list_type)));

  ASSERT_THAT(builder.MergeFunction(fn_decl),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "type nesting limit of 2 exceeded"));
}

TEST(TypeCheckerBuilderImplTest, ReplaceVariable) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(
      builder.AddContextDeclaration("cel.expr.conformance.proto3.TestAllTypes"),
      IsOk());
  ASSERT_THAT(builder.AddOrReplaceVariable(
                  MakeVariableDecl("single_int64", StringType())),
              IsOk());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> type_checker,
                       builder.Build());
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("single_int64"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       type_checker->Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());

  const auto& checked_ast = *result.GetAst();

  EXPECT_EQ(checked_ast.GetReturnType(), TypeSpec(PrimitiveType::kString));
}

TEST(TypeCheckerBuilderImplTest, LazyArenaInitialization) {
  auto builder = std::make_unique<TypeCheckerBuilderImpl>(
      internal::GetSharedTestingDescriptorPool(), CheckerOptions{});

  ASSERT_THAT(builder->AddLibrary(CheckerLibrary{
                  .id = "test_lib",
                  .configure = [](TypeCheckerBuilder& builder) -> absl::Status {
                    auto l = ListType(builder.arena(), IntType());
                    return builder.AddVariable(MakeVariableDecl("foo", l));
                  },
              }),
              IsOk());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> type_checker,
                       builder->Build());
  builder.reset();
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("foo"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       type_checker->Check(std::move(ast)));

  ASSERT_TRUE(result.IsValid());

  const auto& checked_ast = *result.GetAst();

  EXPECT_EQ(checked_ast.GetReturnType(),
            TypeSpec(ListTypeSpec(
                std::make_unique<TypeSpec>(PrimitiveType::kInt64))));
}

TEST(TypeCheckerBuilderImplTest, MergeFunctionIgnoresIdenticalOverload) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 CheckerOptions{});

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl fn_decl,
      MakeFunctionDecl("my_fn",
                       MakeOverloadDecl("my_fn_int", IntType(), IntType())));

  ASSERT_THAT(builder.MergeFunction(fn_decl), IsOk());
  ASSERT_THAT(builder.MergeFunction(fn_decl), IsOk());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> type_checker,
                       builder.Build());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, MakeTestParsedAst("my_fn(1)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       type_checker->Check(std::move(ast)));
  EXPECT_TRUE(result.IsValid());
}

TEST(TypeCheckerBuilderImplTest, MergeFunctionRejectsSameIdDifferentSignature) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 CheckerOptions{});

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl fn_int,
      MakeFunctionDecl("my_fn",
                       MakeOverloadDecl("my_fn_int", IntType(), IntType())));
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl fn_string,
      MakeFunctionDecl("my_fn",
                       MakeOverloadDecl("my_fn_int", IntType(), StringType())));

  ASSERT_THAT(builder.MergeFunction(fn_int), IsOk());
  ASSERT_THAT(builder.MergeFunction(fn_string), IsOk());

  EXPECT_THAT(builder.Build(), StatusIs(absl::StatusCode::kAlreadyExists));
}

class TestCustomTypeProvider : public cel::TypeIntrospector {
 public:
  TestCustomTypeProvider()
      : custom_type_(OpaqueType(&arena_, "com.example.CustomType", {})) {}

 private:
  absl::StatusOr<std::optional<Type>> FindTypeImpl(
      absl::string_view name) const override {
    if (name == "com.example.CustomType") {
      return custom_type_;
    }
    return std::nullopt;
  }

  google::protobuf::Arena arena_;
  Type custom_type_;
};

TEST(TypeCheckerBuilderImplTest, AddTypeProviderSharedPtr) {
  auto provider = std::make_shared<const TestCustomTypeProvider>();
  auto builder1 = std::make_unique<TypeCheckerBuilderImpl>(
      internal::GetSharedTestingDescriptorPool(), CheckerOptions{});
  auto builder2 = std::make_unique<TypeCheckerBuilderImpl>(
      internal::GetSharedTestingDescriptorPool(), CheckerOptions{});

  TypeCheckerBuilder& interface1 = *builder1;
  TypeCheckerBuilder& interface2 = *builder2;
  interface1.AddTypeProvider(provider);
  interface2.AddTypeProvider(provider);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> checker1,
                       builder1->Build());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> checker2,
                       builder2->Build());
  builder1.reset();
  builder2.reset();
  provider.reset();

  for (const TypeChecker* checker : {checker1.get(), checker2.get()}) {
    ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("com.example.CustomType"));
    ASSERT_OK_AND_ASSIGN(ValidationResult result,
                         checker->Check(std::move(ast)));
    ASSERT_TRUE(result.IsValid()) << result.FormatError();
    EXPECT_EQ(result.GetAst()->GetReturnType(),
              TypeSpec(std::make_unique<TypeSpec>(
                  AbstractType("com.example.CustomType", {}))));
  }
}

TEST(TypeCheckerBuilderImplTest, AddTypeProviderUniquePtr) {
  auto builder = std::make_unique<TypeCheckerBuilderImpl>(
      internal::GetSharedTestingDescriptorPool(), CheckerOptions{});
  TypeCheckerBuilder& interface = *builder;
  interface.AddTypeProvider(std::make_unique<TestCustomTypeProvider>());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> checker, builder->Build());
  builder.reset();

  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("com.example.CustomType"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, checker->Check(std::move(ast)));
  ASSERT_TRUE(result.IsValid()) << result.FormatError();
  EXPECT_EQ(result.GetAst()->GetReturnType(),
            TypeSpec(std::make_unique<TypeSpec>(
                AbstractType("com.example.CustomType", {}))));
}

TEST(TypeCheckerBuilderImplTest, SetExpectedTypeFromLibrary) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddLibrary(CheckerLibrary{
                  .id = "expected_type_lib",
                  .configure = [](TypeCheckerBuilder& b) -> absl::Status {
                    b.SetExpectedType(IntType());
                    return absl::OkStatus();
                  },
              }),
              IsOk());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> checker, builder.Build());
  ASSERT_OK_AND_ASSIGN(auto int_ast, MakeTestParsedAst("1"));
  ASSERT_OK_AND_ASSIGN(ValidationResult int_result,
                       checker->Check(std::move(int_ast)));
  EXPECT_TRUE(int_result.IsValid());

  ASSERT_OK_AND_ASSIGN(auto str_ast, MakeTestParsedAst("'hello'"));
  ASSERT_OK_AND_ASSIGN(ValidationResult str_result,
                       checker->Check(std::move(str_ast)));
  EXPECT_FALSE(str_result.IsValid());
}

TEST(TypeCheckerBuilderImplTest, DirectSetExpectedTypeOverridesLibrary) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  builder.SetExpectedType(StringType());
  ASSERT_THAT(builder.AddLibrary(CheckerLibrary{
                  .id = "expected_type_lib",
                  .configure = [](TypeCheckerBuilder& b) -> absl::Status {
                    b.SetExpectedType(IntType());
                    return absl::OkStatus();
                  },
              }),
              IsOk());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> checker, builder.Build());
  ASSERT_OK_AND_ASSIGN(auto str_ast, MakeTestParsedAst("'hello'"));
  ASSERT_OK_AND_ASSIGN(ValidationResult str_result,
                       checker->Check(std::move(str_ast)));
  EXPECT_TRUE(str_result.IsValid());

  ASSERT_OK_AND_ASSIGN(auto int_ast, MakeTestParsedAst("1"));
  ASSERT_OK_AND_ASSIGN(ValidationResult int_result,
                       checker->Check(std::move(int_ast)));
  EXPECT_FALSE(int_result.IsValid());
}

TEST(TypeCheckerBuilderImplTest,
     SetExpectedTypeAnonymousLibraryBeforeNamedLibrary) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddLibrary(CheckerLibrary{
                  .id = "",
                  .configure = [](TypeCheckerBuilder& b) -> absl::Status {
                    b.SetExpectedType(IntType());
                    return absl::OkStatus();
                  },
              }),
              IsOk());
  ASSERT_THAT(builder.AddLibrary(CheckerLibrary{
                  .id = "named_lib",
                  .configure = [](TypeCheckerBuilder& b) -> absl::Status {
                    b.SetExpectedType(StringType());
                    return absl::OkStatus();
                  },
              }),
              IsOk());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> checker, builder.Build());
  ASSERT_OK_AND_ASSIGN(auto str_ast, MakeTestParsedAst("'hello'"));
  ASSERT_OK_AND_ASSIGN(ValidationResult str_result,
                       checker->Check(std::move(str_ast)));
  EXPECT_TRUE(str_result.IsValid());

  ASSERT_OK_AND_ASSIGN(auto int_ast, MakeTestParsedAst("1"));
  ASSERT_OK_AND_ASSIGN(ValidationResult int_result,
                       checker->Check(std::move(int_ast)));
  EXPECT_FALSE(int_result.IsValid());
}

TEST(TypeCheckerBuilderImplTest,
     SetExpectedTypeNamedLibraryBeforeAnonymousLibrary) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddLibrary(CheckerLibrary{
                  .id = "named_lib",
                  .configure = [](TypeCheckerBuilder& b) -> absl::Status {
                    b.SetExpectedType(IntType());
                    return absl::OkStatus();
                  },
              }),
              IsOk());
  ASSERT_THAT(builder.AddLibrary(CheckerLibrary{
                  .id = "",
                  .configure = [](TypeCheckerBuilder& b) -> absl::Status {
                    b.SetExpectedType(StringType());
                    return absl::OkStatus();
                  },
              }),
              IsOk());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> checker, builder.Build());
  ASSERT_OK_AND_ASSIGN(auto str_ast, MakeTestParsedAst("'hello'"));
  ASSERT_OK_AND_ASSIGN(ValidationResult str_result,
                       checker->Check(std::move(str_ast)));
  EXPECT_TRUE(str_result.IsValid());

  ASSERT_OK_AND_ASSIGN(auto int_ast, MakeTestParsedAst("1"));
  ASSERT_OK_AND_ASSIGN(ValidationResult int_result,
                       checker->Check(std::move(int_ast)));
  EXPECT_FALSE(int_result.IsValid());
}

// Serves `com.example.Declared`, `com.example.Container<~T>`,
// `com.example.Pair<~T, ~T>`, `com.example.Complex<~T, list<~T>>`,
// `com.example.FnContainer<function(~T, ~T)>`, `com.example.NestedEmpty<...>`,
// non-opaque `com.example.NonOpaque`, empty opaque `com.example.EmptyOpaque`,
// and returns an internal error for `com.example.Error`.
class DeclaredOpaqueTypeProvider : public cel::TypeIntrospector {
 public:
  explicit DeclaredOpaqueTypeProvider(int* lookup_count = nullptr)
      : lookup_count_(lookup_count),
        declared_(OpaqueType(&arena_, "com.example.Declared", {})),
        container_(
            OpaqueType(&arena_, "com.example.Container", {TypeParamType("T")})),
        pair_(OpaqueType(&arena_, "com.example.Pair",
                         {TypeParamType("T"), TypeParamType("T")})),
        complex_(OpaqueType(
            &arena_, "com.example.Complex",
            {TypeParamType("T"), ListType(&arena_, TypeParamType("T"))})),
        fn_container_(OpaqueType(
            &arena_, "com.example.FnContainer",
            {FunctionType(&arena_, TypeParamType("T"), {TypeParamType("T")})})),
        nested_empty_(OpaqueType(&arena_, "com.example.NestedEmpty",
                                 {ListType(&arena_, OpaqueType())})) {}

 private:
  absl::StatusOr<std::optional<Type>> FindTypeImpl(
      absl::string_view name) const override {
    if (lookup_count_ != nullptr) {
      ++(*lookup_count_);
    }
    if (name == "com.example.Declared") {
      return declared_;
    }
    if (name == "com.example.Container") {
      return container_;
    }
    if (name == "com.example.Pair") {
      return pair_;
    }
    if (name == "com.example.Complex") {
      return complex_;
    }
    if (name == "com.example.FnContainer") {
      return fn_container_;
    }
    if (name == "com.example.NestedEmpty") {
      return nested_empty_;
    }
    if (name == "com.example.NonOpaque") {
      return IntType();
    }
    if (name == "com.example.EmptyOpaque") {
      return Type(OpaqueType());
    }
    if (name == "com.example.Error") {
      return absl::InternalError("provider failure");
    }
    return std::nullopt;
  }

  int* const lookup_count_;
  google::protobuf::Arena arena_;
  Type declared_;
  Type container_;
  Type pair_;
  Type complex_;
  Type fn_container_;
  Type nested_empty_;
};

CheckerOptions OpaqueTypeValidationOptions(
    std::optional<int> max_type_decl_nesting = std::nullopt) {
  CheckerOptions options;
  options.enable_opaque_type_validation = true;
  if (max_type_decl_nesting.has_value()) {
    options.max_type_decl_nesting = *max_type_decl_nesting;
  }
  return options;
}

// Arena backing the types used in the parameterized opaque type validation
// error cases. Intentionally leaked so that the types outlive test
// registration.
google::protobuf::Arena* OpaqueValidationTestArena() {
  static google::protobuf::Arena* const arena = new google::protobuf::Arena();
  return arena;
}

Type Opaque(absl::string_view name, absl::Span<const Type> params = {}) {
  return OpaqueType(OpaqueValidationTestArena(), name, params);
}

Type List(Type elem) { return ListType(OpaqueValidationTestArena(), elem); }

Type Map(Type key, Type value) {
  return MapType(OpaqueValidationTestArena(), key, value);
}

Type TypeOf(Type param) { return TypeType(OpaqueValidationTestArena(), param); }

Type Optional(Type param) {
  return OptionalType(OpaqueValidationTestArena(), param);
}

Type Fn(Type result, absl::Span<const Type> args) {
  return FunctionType(OpaqueValidationTestArena(), result, args);
}

struct FunctionDeclSpec {
  std::string name;
  std::vector<OverloadDecl> overloads;
};

struct CheckerLibrarySpec {
  std::string id;
  std::function<absl::Status(TypeCheckerBuilder&)> configure;
};

struct OpaqueTypeValidationErrorTestCase {
  std::string name;
  CheckerOptions options = OpaqueTypeValidationOptions();
  bool add_type_provider = false;
  std::vector<VariableDecl> variables;
  std::vector<FunctionDeclSpec> functions;
  std::vector<CheckerLibrarySpec> libraries;
  std::optional<Type> expected_type;
  absl::StatusCode expected_code = absl::StatusCode::kInvalidArgument;
  std::string expected_message;
};

class OpaqueTypeValidationErrorTest
    : public testing::TestWithParam<OpaqueTypeValidationErrorTestCase> {};

TEST_P(OpaqueTypeValidationErrorTest, BuildFails) {
  const OpaqueTypeValidationErrorTestCase& test_case = GetParam();
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 test_case.options);
  if (test_case.add_type_provider) {
    builder.AddTypeProvider(std::make_unique<DeclaredOpaqueTypeProvider>());
  }
  for (const VariableDecl& var : test_case.variables) {
    ASSERT_THAT(builder.AddVariable(var), IsOk());
  }
  for (const FunctionDeclSpec& fn_spec : test_case.functions) {
    FunctionDecl decl;
    decl.set_name(fn_spec.name);
    for (const OverloadDecl& ovl : fn_spec.overloads) {
      ASSERT_THAT(decl.AddOverload(ovl), IsOk());
    }
    ASSERT_THAT(builder.AddFunction(decl), IsOk());
  }
  for (const CheckerLibrarySpec& lib_spec : test_case.libraries) {
    ASSERT_THAT(builder.AddLibrary(CheckerLibrary{
                    .id = lib_spec.id, .configure = lib_spec.configure}),
                IsOk());
  }
  if (test_case.expected_type.has_value()) {
    builder.SetExpectedType(*test_case.expected_type);
  }

  EXPECT_THAT(builder.Build(),
              StatusIs(test_case.expected_code, test_case.expected_message));
}

TEST(OpaqueTypeValidationTest, DisabledByDefault) {
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl(
                  "x", OpaqueType(&arena, "com.example.Undeclared", {}))),
              IsOk());

  EXPECT_THAT(builder.Build(), IsOk());
}

TEST(OpaqueTypeValidationTest, OpaqueTypeDeclaredAsTypeVariableAccepted) {
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 OpaqueTypeValidationOptions());
  Type net_addr = OpaqueType(&arena, "net.Address", {});
  Type my_box = OpaqueType(&arena, "my.Box", {TypeParamType("T")});
  ASSERT_THAT(builder.AddVariable(
                  MakeVariableDecl("net.Address", TypeType(&arena, net_addr))),
              IsOk());
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl("addr", net_addr)), IsOk());
  ASSERT_THAT(
      builder.AddVariable(MakeVariableDecl("my.Box", TypeType(&arena, my_box))),
      IsOk());
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl(
                  "box", OpaqueType(&arena, "my.Box", {IntType()}))),
              IsOk());
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("check_addr", MakeOverloadDecl("check_addr_net",
                                                      BoolType(), net_addr)));
  ASSERT_THAT(builder.AddFunction(decl), IsOk());

  EXPECT_THAT(builder.Build(), IsOk());
}

TEST(OpaqueTypeValidationTest, DeclaredExpectedTypeAccepted) {
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 OpaqueTypeValidationOptions());
  builder.AddTypeProvider(std::make_unique<DeclaredOpaqueTypeProvider>());
  builder.SetExpectedType(OpaqueType(&arena, "com.example.Declared", {}));

  EXPECT_THAT(builder.Build(), IsOk());
}

TEST(OpaqueTypeValidationTest, LookupMemoizedAcrossMultipleReferences) {
  int lookup_count = 0;
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 OpaqueTypeValidationOptions());
  builder.AddTypeProvider(
      std::make_unique<DeclaredOpaqueTypeProvider>(&lookup_count));
  Type declared = OpaqueType(&arena, "com.example.Declared", {});
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl("x1", declared)), IsOk());
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl("x2", declared)), IsOk());
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl("x3", declared)), IsOk());

  EXPECT_THAT(builder.Build(), IsOk());
  EXPECT_EQ(lookup_count, 1);
}

TEST(OpaqueTypeValidationTest,
     ToBuilderReEnablingValidationAfterDisabledStepValidatesAll) {
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 OpaqueTypeValidationOptions());
  builder.AddTypeProvider(std::make_unique<DeclaredOpaqueTypeProvider>());
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl(
                  "x", OpaqueType(&arena, "com.example.Declared", {}))),
              IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> base_checker,
                       builder.Build());

  std::unique_ptr<TypeCheckerBuilder> ext_disabled = base_checker->ToBuilder();
  ext_disabled->mutable_options().enable_opaque_type_validation = false;
  ASSERT_THAT(ext_disabled->AddVariable(MakeVariableDecl(
                  "u", OpaqueType(&arena, "com.example.Undeclared", {}))),
              IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> intermediate,
                       ext_disabled->Build());

  std::unique_ptr<TypeCheckerBuilder> ext_enabled = intermediate->ToBuilder();
  ext_enabled->mutable_options().enable_opaque_type_validation = true;
  EXPECT_THAT(ext_enabled->Build(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       "variable 'u' has invalid type: undefined type name: "
                       "'com.example.Undeclared'"));
}

TEST(OpaqueTypeValidationTest, DeclaredTypesAccepted) {
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 OpaqueTypeValidationOptions());
  builder.AddTypeProvider(std::make_unique<DeclaredOpaqueTypeProvider>());
  Type declared = OpaqueType(&arena, "com.example.Declared", {});
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl("x", declared)), IsOk());
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl(
                  "opt", OptionalType(&arena, ListType(&arena, declared)))),
              IsOk());
  ASSERT_THAT(builder.AddVariable(MakeVariableDecl(
                  "msg", MessageType(internal::GetSharedTestingDescriptorPool()
                                         ->FindMessageTypeByName(
                                             "cel.expr.conformance.proto3."
                                             "TestAllTypes")))),
              IsOk());
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("f", MakeOverloadDecl("f_declared", declared,
                                             TypeParamType("T"), declared)));
  ASSERT_THAT(builder.AddFunction(decl), IsOk());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> type_checker,
                       builder.Build());
  ASSERT_OK_AND_ASSIGN(auto ast, MakeTestParsedAst("f(opt, x)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       type_checker->Check(std::move(ast)));
  EXPECT_TRUE(result.IsValid());
}

TEST(OpaqueTypeValidationTest, TypeProviderFromLibrary) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 OpaqueTypeValidationOptions());
  ASSERT_THAT(
      builder.AddLibrary(CheckerLibrary{
          .id = "test_lib",
          .configure = [](TypeCheckerBuilder& builder) -> absl::Status {
            builder.AddTypeProvider(
                std::make_unique<DeclaredOpaqueTypeProvider>());
            return builder.AddVariable(MakeVariableDecl(
                "x", OpaqueType(builder.arena(), "com.example.Declared", {})));
          },
      }),
      IsOk());

  EXPECT_THAT(builder.Build(), IsOk());
}

TEST(OpaqueTypeValidationTest, DisabledByDefaultAllowsUndeclaredExpectedType) {
  google::protobuf::Arena arena;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  builder.SetExpectedType(OpaqueType(&arena, "com.example.Undeclared", {}));
  EXPECT_THAT(builder.Build(), IsOk());
}

TEST(OpaqueTypeValidationTest, DisabledByDefaultAllowsEmptyOpaqueExpectedType) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  builder.SetExpectedType(OpaqueType());
  EXPECT_THAT(builder.Build(), IsOk());
}

TEST(OpaqueTypeValidationTest,
     DisabledByDefaultAllowsEmptyFunctionExpectedType) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  builder.SetExpectedType(FunctionType());
  EXPECT_THAT(builder.Build(), IsOk());
}

TEST(OpaqueTypeValidationTest,
     StandardAndOptionalCheckerLibrariesAcceptedWithValidation) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 OpaqueTypeValidationOptions());
  ASSERT_THAT(builder.AddLibrary(StandardCheckerLibrary()), IsOk());
  ASSERT_THAT(builder.AddLibrary(OptionalCheckerLibrary()), IsOk());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> checker, builder.Build());
  ASSERT_OK_AND_ASSIGN(auto ast,
                       MakeTestParsedAst("optional.of(1).orValue(0)"));
  ASSERT_OK_AND_ASSIGN(ValidationResult result, checker->Check(std::move(ast)));
  EXPECT_TRUE(result.IsValid()) << result.FormatError();
}

std::vector<OpaqueTypeValidationErrorTestCase>
OpaqueTypeValidationErrorTestCases() {
  return {
      // Variables.
      {
          .name = "UndeclaredVariableType",
          .variables = {
              MakeVariableDecl("x", Opaque("com.example.Undeclared"))},
          .expected_message =
              "variable 'x' has invalid type: undefined type name: "
              "'com.example.Undeclared'",
      },
      {
          .name = "UndeclaredNestedTypeParameter",
          .add_type_provider = true,
          .variables = {MakeVariableDecl(
              "x", Map(StringType(),
                       List(Opaque("com.example.Container",
                                   {Opaque("com.example.Undeclared")}))))},
          .expected_message =
              "variable 'x' has invalid type: undefined type name: "
              "'com.example.Undeclared'",
      },
      {
          .name = "UndeclaredTypeOfType",
          .variables = {
              MakeVariableDecl("x", TypeOf(Opaque("com.example.Undeclared")))},
          .expected_message =
              "variable 'x' has invalid type: undefined type name: "
              "'com.example.Undeclared'",
      },
      {
          .name = "UndeclaredOptionalTypeParameter",
          .variables = {MakeVariableDecl(
              "x", Optional(Opaque("com.example.Undeclared")))},
          .expected_message =
              "variable 'x' has invalid type: undefined type name: "
              "'com.example.Undeclared'",
      },
      {
          .name = "UndeclaredMapKeyType",
          .variables = {MakeVariableDecl(
              "x", Map(Opaque("com.example.Undeclared"), StringType()))},
          .expected_message =
              "variable 'x' has invalid type: undefined type name: "
              "'com.example.Undeclared'",
      },
      {
          .name = "OptionalTypeWithNoParametersRejected",
          .variables = {MakeVariableDecl("x", Opaque("optional_type"))},
          .expected_message =
              "variable 'x' has invalid type: type 'optional_type' expects 1 "
              "type parameter, got 0",
      },
      {
          .name = "OptionalTypeWithTooManyParametersRejected",
          .variables = {MakeVariableDecl(
              "x", Opaque("optional_type", {IntType(), StringType()}))},
          .expected_message =
              "variable 'x' has invalid type: type 'optional_type' expects 1 "
              "type parameter, got 2",
      },
      {
          .name = "PrimitiveTypeNameAsOpaqueRejected",
          .variables = {MakeVariableDecl("x", Opaque("int"))},
          .expected_message =
              "variable 'x' has invalid type: type 'int' is not an opaque type",
      },
      {
          .name = "MessageTypeNameAsOpaqueRejected",
          .variables = {MakeVariableDecl(
              "x", Opaque("cel.expr.conformance.proto3.TestAllTypes"))},
          .expected_message =
              "variable 'x' has invalid type: type "
              "'cel.expr.conformance.proto3.TestAllTypes' is not an opaque "
              "type",
      },
      {
          .name = "TypeProviderNonOpaqueTypeRejected",
          .add_type_provider = true,
          .variables = {MakeVariableDecl("x", Opaque("com.example.NonOpaque"))},
          .expected_message =
              "variable 'x' has invalid type: type 'com.example.NonOpaque' is "
              "not an opaque type",
      },
      {
          .name = "TypeProviderEmptyOpaqueTypeRejected",
          .add_type_provider = true,
          .variables = {
              MakeVariableDecl("x", Opaque("com.example.EmptyOpaque"))},
          .expected_message =
              "variable 'x' has invalid type: type 'com.example.EmptyOpaque' "
              "resolved to an empty opaque type",
      },
      {
          .name = "TypeProviderReturningNestedEmptyOpaqueDoesNotCrash",
          .add_type_provider = true,
          .variables = {MakeVariableDecl(
              "x", Opaque("com.example.NestedEmpty", {List(IntType())}))},
          .expected_message =
              "variable 'x' has invalid type: type 'com.example.NestedEmpty' "
              "declared type parameter 1 ('list(*error*)') must be a type "
              "parameter",
      },
      {
          .name = "TypeIntrospectorErrorCodePreservedForVariable",
          .add_type_provider = true,
          .variables = {MakeVariableDecl("x", Opaque("com.example.Error"))},
          .expected_code = absl::StatusCode::kInternal,
          .expected_message = "variable 'x' has invalid type: provider failure",
      },
      {
          .name = "NonTypeVariableDoesNotDeclareOpaqueType",
          .variables = {MakeVariableDecl("foo.Bar", IntType()),
                        MakeVariableDecl("x", Opaque("foo.Bar"))},
          .expected_message =
              "variable 'x' has invalid type: undefined type name: 'foo.Bar'",
      },
      {
          .name = "AliasedTypeVariableDoesNotDeclareOpaqueType",
          .add_type_provider = true,
          .variables = {MakeVariableDecl(
                            "foo.Bar", TypeOf(Opaque("com.example.Declared"))),
                        MakeVariableDecl("x", Opaque("foo.Bar"))},
          .expected_message =
              "variable 'x' has invalid type: undefined type name: 'foo.Bar'",
      },
      {
          .name = "EmptyTypeTypeVariableDoesNotDeclareOpaqueType",
          .variables = {MakeVariableDecl("foo.Bar", TypeType()),
                        MakeVariableDecl("x", Opaque("foo.Bar"))},
          .expected_message =
              "variable 'x' has invalid type: undefined type name: 'foo.Bar'",
      },
      {
          .name = "NonOpaqueTypeTypeVariableDoesNotDeclareOpaqueType",
          .variables = {MakeVariableDecl("foo.Bar", TypeOf(IntType())),
                        MakeVariableDecl("x", Opaque("foo.Bar"))},
          .expected_message =
              "variable 'x' has invalid type: undefined type name: 'foo.Bar'",
      },
      {
          .name = "TypeProviderPrecedesConflictingTypeVariableDeclaration",
          .add_type_provider = true,
          .variables = {
              MakeVariableDecl("a",
                               Opaque("com.example.Container", {IntType()})),
              MakeVariableDecl("com.example.Container",
                               TypeOf(Opaque("com.example.Container")))},
          .expected_message =
              "variable 'com.example.Container' has invalid type: type "
              "'com.example.Container' expects 1 type parameter(s), got 0",
      },
      {
          .name = "UnexpectedTypeParametersRejected",
          .add_type_provider = true,
          .variables = {MakeVariableDecl(
              "x", Opaque("com.example.Declared", {IntType()}))},
          .expected_message =
              "variable 'x' has invalid type: type 'com.example.Declared' "
              "cannot have type parameters",
      },
      {
          .name = "MissingTypeParametersRejected",
          .add_type_provider = true,
          .variables = {MakeVariableDecl("x", Opaque("com.example.Container"))},
          .expected_message =
              "variable 'x' has invalid type: type 'com.example.Container' "
              "expects 1 type parameter(s), got 0",
      },
      {
          .name = "RepeatedTypeParameterMismatchRejected",
          .add_type_provider = true,
          .variables = {MakeVariableDecl(
              "x", Opaque("com.example.Pair", {IntType(), StringType()}))},
          .expected_message =
              "variable 'x' has invalid type: type 'com.example.Pair' expects "
              "type parameter 2 to be 'int', got 'string'",
      },
      {
          .name = "CompositeDeclaredParameterRejected",
          .add_type_provider = true,
          .variables = {MakeVariableDecl(
              "x",
              Opaque("com.example.Complex", {IntType(), List(IntType())}))},
          .expected_message =
              "variable 'x' has invalid type: type 'com.example.Complex' "
              "declared type parameter 2 ('list(T)') must be a type parameter",
      },
      {
          .name = "FunctionDeclaredParameterRejected",
          .add_type_provider = true,
          .variables = {MakeVariableDecl(
              "x", Opaque("com.example.FnContainer", {IntType()}))},
          .expected_message =
              "variable 'x' has invalid type: type 'com.example.FnContainer' "
              "declared type parameter 1 ('*error*') must be a type parameter",
      },
      {
          .name = "DeterministicErrorOrderingForVariables",
          .variables = {
              MakeVariableDecl("z", Opaque("com.example.Undeclared")),
              MakeVariableDecl("a", Opaque("com.example.Undeclared")),
              MakeVariableDecl("m", Opaque("com.example.Undeclared"))},
          .expected_message =
              "variable 'a' has invalid type: undefined type name: "
              "'com.example.Undeclared'",
      },
      {
          .name = "TypeVariableInvalidDeclaredParameterRejected",
          .variables = {
              MakeVariableDecl("my.Box", TypeOf(Opaque("my.Box", {IntType()}))),
              MakeVariableDecl("box", Opaque("my.Box", {IntType()}))},
          .expected_message =
              "variable 'box' has invalid type: type 'my.Box' declared type "
              "parameter 1 ('int') must be a type parameter",
      },
      {
          .name = "TypeVariableParameterCountMismatchRejected",
          .variables = {
              MakeVariableDecl("my.Box",
                               TypeOf(Opaque("my.Box", {TypeParamType("T")}))),
              MakeVariableDecl("box", Opaque("my.Box"))},
          .expected_message =
              "variable 'box' has invalid type: type 'my.Box' expects 1 type "
              "parameter(s), got 0",
      },
      {
          .name = "TypeVariableRepeatedParameterMismatchRejected",
          .variables = {
              MakeVariableDecl("my.Pair",
                               TypeOf(Opaque("my.Pair", {TypeParamType("T"),
                                                         TypeParamType("T")}))),
              MakeVariableDecl("pair",
                               Opaque("my.Pair", {IntType(), StringType()}))},
          .expected_message =
              "variable 'pair' has invalid type: type 'my.Pair' expects type "
              "parameter 2 to be 'int', got 'string'",
      },
      // Functions.
      {
          .name = "TypeIntrospectorErrorCodePreservedForFunction",
          .add_type_provider = true,
          .functions = {{
              .name = "f",
              .overloads = {MakeOverloadDecl("f_err", IntType(),
                                             Opaque("com.example.Error"))},
          }},
          .expected_code = absl::StatusCode::kInternal,
          .expected_message =
              "function 'f' overload 'f_err' has invalid type: provider "
              "failure",
      },
      {
          .name = "DeterministicErrorOrderingForFunctions",
          .functions = {
              {
                  .name = "z_fn",
                  .overloads = {MakeOverloadDecl(
                      "ovl", IntType(), Opaque("com.example.Undeclared"))},
              },
              {
                  .name = "a_fn",
                  .overloads = {MakeOverloadDecl(
                      "ovl", IntType(), Opaque("com.example.Undeclared"))},
              }},
          .expected_message =
              "function 'a_fn' overload 'ovl' has invalid type: undefined type "
              "name: 'com.example.Undeclared'",
      },
      {
          .name = "UndeclaredFunctionArgType",
          .functions = {{
              .name = "f",
              .overloads = {MakeOverloadDecl("f_undeclared", IntType(),
                                             Opaque("com.example.Undeclared"))},
          }},
          .expected_message =
              "function 'f' overload 'f_undeclared' has invalid type: "
              "undefined type name: 'com.example.Undeclared'",
      },
      {
          .name = "UndeclaredFunctionResultType",
          .functions = {{
              .name = "f",
              .overloads = {MakeOverloadDecl(
                  "f_undeclared", Opaque("com.example.Undeclared"), IntType())},
          }},
          .expected_message =
              "function 'f' overload 'f_undeclared' has invalid type: "
              "undefined type name: 'com.example.Undeclared'",
      },
      // Expected types.
      {
          .name = "UndeclaredExpectedTypeRejected",
          .expected_type = Opaque("com.example.Undeclared"),
          .expected_message = "expected type is invalid: undefined type name: "
                              "'com.example.Undeclared'",
      },
      {
          .name = "EmptyOpaqueExpectedTypeRejected",
          .expected_type = OpaqueType(),
          .expected_message =
              "expected type is invalid: an empty opaque type cannot be "
              "used in a type declaration",
      },
      {
          .name = "EmptyFunctionExpectedTypeRejected",
          .expected_type = FunctionType(),
          .expected_message =
              "expected type is invalid: a function type cannot be used "
              "in a type declaration",
      },
      {
          .name = "TooDeepExpectedTypeRejected",
          .options = OpaqueTypeValidationOptions(/*max_type_decl_nesting=*/2),
          .expected_type = List(List(IntType())),
          .expected_message =
              "expected type is invalid: type nesting limit of 2 "
              "exceeded",
      },
      {
          .name = "EmptyMessageExpectedTypeRejected",
          .expected_type = MessageType(),
          .expected_message =
              "expected type is invalid: an empty message type cannot be "
              "used in a type declaration",
      },
      {
          .name = "EmptyEnumExpectedTypeRejected",
          .expected_type = EnumType(),
          .expected_message =
              "expected type is invalid: an empty enum type cannot be "
              "used in a type declaration",
      },
      {
          .name = "EmptyBasicStructExpectedTypeRejected",
          .expected_type = common_internal::BasicStructType(),
          .expected_message =
              "expected type is invalid: an empty struct type cannot be "
              "used in a type declaration",
      },
      {
          .name = "NonEmptyFunctionExpectedTypeRejected",
          .expected_type = Fn(IntType(), {StringType()}),
          .expected_message =
              "expected type is invalid: a function type cannot be used "
              "in a type declaration",
      },
      {
          .name = "NestedUndeclaredExpectedTypeRejected",
          .expected_type = List(Opaque("com.example.Undeclared")),
          .expected_message = "expected type is invalid: undefined type name: "
                              "'com.example.Undeclared'",
      },
      {
          .name = "SetExpectedTypeFromLibraryValidated",
          .libraries = {{
              .id = "expected_type_lib",
              .configure = [](TypeCheckerBuilder& b) -> absl::Status {
                b.SetExpectedType(
                    OpaqueType(b.arena(), "com.example.Undeclared", {}));
                return absl::OkStatus();
              },
          }},
          .expected_message = "expected type is invalid: undefined type name: "
                              "'com.example.Undeclared'",
      },
  };
}

INSTANTIATE_TEST_SUITE_P(
    OpaqueTypeValidationErrorTest, OpaqueTypeValidationErrorTest,
    testing::ValuesIn(OpaqueTypeValidationErrorTestCases()),
    [](const testing::TestParamInfo<OpaqueTypeValidationErrorTestCase>& info) {
      return info.param.name;
    });

struct OpaqueTypeValidationToBuilderTestCase {
  std::string name;
  CheckerOptions base_options = OpaqueTypeValidationOptions();
  bool base_add_type_provider = false;
  std::function<void(TypeCheckerBuilder&)> configure_base;
  std::function<void(TypeCheckerBuilder&)> configure_ext;
  absl::StatusCode expected_code = absl::StatusCode::kOk;
  std::string expected_message;
  bool expect_no_extra_lookups = false;
};

class OpaqueTypeValidationToBuilderTest
    : public testing::TestWithParam<OpaqueTypeValidationToBuilderTestCase> {};

TEST_P(OpaqueTypeValidationToBuilderTest, Build) {
  const OpaqueTypeValidationToBuilderTestCase& test_case = GetParam();
  int lookup_count = 0;
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 test_case.base_options);
  if (test_case.base_add_type_provider) {
    builder.AddTypeProvider(
        std::make_unique<DeclaredOpaqueTypeProvider>(&lookup_count));
  }
  if (test_case.configure_base != nullptr) {
    ASSERT_NO_FATAL_FAILURE(test_case.configure_base(builder));
  }
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> base_checker,
                       builder.Build());
  const int base_lookups = lookup_count;
  if (test_case.expect_no_extra_lookups) {
    EXPECT_GT(base_lookups, 0);
  }

  std::unique_ptr<TypeCheckerBuilder> ext = base_checker->ToBuilder();
  if (test_case.configure_ext != nullptr) {
    ASSERT_NO_FATAL_FAILURE(test_case.configure_ext(*ext));
  }

  if (test_case.expected_code == absl::StatusCode::kOk) {
    EXPECT_THAT(ext->Build(), IsOk());
    if (test_case.expect_no_extra_lookups) {
      EXPECT_EQ(lookup_count, base_lookups);
    }
  } else {
    EXPECT_THAT(ext->Build(),
                StatusIs(test_case.expected_code, test_case.expected_message));
  }
}

std::vector<OpaqueTypeValidationToBuilderTestCase>
OpaqueTypeValidationToBuilderTestCases() {
  return {
      {
          .name = "SkipsRevalidatingUnchangedDeclarations",
          .base_add_type_provider = true,
          .configure_base = [](TypeCheckerBuilder& b) {
            ASSERT_THAT(b.AddVariable(MakeVariableDecl(
                            "x", Opaque("com.example.Declared"))),
                        IsOk());
          },
          .configure_ext = [](TypeCheckerBuilder& ext) {
            ASSERT_THAT(ext.AddVariable(MakeVariableDecl("y", IntType())),
                        IsOk());
          },
          .expect_no_extra_lookups = true,
      },
      {
          .name = "RejectsAddedUndeclaredVariable",
          .base_add_type_provider = true,
          .configure_base = [](TypeCheckerBuilder& b) {
            ASSERT_THAT(b.AddVariable(MakeVariableDecl(
                            "x", Opaque("com.example.Declared"))),
                        IsOk());
          },
          .configure_ext = [](TypeCheckerBuilder& ext) {
            ASSERT_THAT(ext.AddVariable(MakeVariableDecl(
                            "bad", Opaque("com.example.Undeclared"))),
                        IsOk());
          },
          .expected_code = absl::StatusCode::kInvalidArgument,
          .expected_message =
              "variable 'bad' has invalid type: undefined type name: "
              "'com.example.Undeclared'",
      },
      {
          .name = "ReplacingTypeVariableForcesFullRevalidation",
          .configure_base = [](TypeCheckerBuilder& b) {
            Type net_addr = Opaque("net.Address");
            ASSERT_THAT(b.AddVariable(
                            MakeVariableDecl("net.Address", TypeOf(net_addr))),
                        IsOk());
            ASSERT_THAT(b.AddVariable(MakeVariableDecl("addr", net_addr)),
                        IsOk());
          },
          .configure_ext = [](TypeCheckerBuilder& ext) {
            ASSERT_THAT(ext.AddOrReplaceVariable(
                            MakeVariableDecl("net.Address", IntType())),
                        IsOk());
          },
          .expected_code = absl::StatusCode::kInvalidArgument,
          .expected_message =
              "variable 'addr' has invalid type: undefined type name: "
              "'net.Address'",
      },
      {
          .name = "AddTypeProviderForcesFullRevalidation",
          .configure_base = [](TypeCheckerBuilder& b) {
            Type net_addr = Opaque("net.Address");
            ASSERT_THAT(b.AddVariable(
                            MakeVariableDecl("net.Address", TypeOf(net_addr))),
                        IsOk());
            ASSERT_THAT(b.AddVariable(MakeVariableDecl("addr", net_addr)),
                        IsOk());
          },
          .configure_ext = [](TypeCheckerBuilder& ext) {
            class ShadowingProvider : public cel::TypeIntrospector {
             private:
              absl::StatusOr<std::optional<Type>> FindTypeImpl(
                  absl::string_view name) const override {
                if (name == "net.Address") {
                  return IntType();
                }
                return std::nullopt;
              }
            };
            ext.AddTypeProvider(std::make_unique<ShadowingProvider>());
          },
          .expected_code = absl::StatusCode::kInvalidArgument,
          .expected_message =
              "variable 'addr' has invalid type: type 'net.Address' is not an "
              "opaque type",
      },
      {
          .name = "EnablingValidationValidatesInheritedVariables",
          .base_options = {},
          .configure_base = [](TypeCheckerBuilder& b) {
            ASSERT_THAT(b.AddVariable(MakeVariableDecl(
                            "x", Opaque("com.example.Undeclared"))),
                        IsOk());
          },
          .configure_ext = [](TypeCheckerBuilder& ext) {
            ext.mutable_options().enable_opaque_type_validation = true;
          },
          .expected_code = absl::StatusCode::kInvalidArgument,
          .expected_message =
              "variable 'x' has invalid type: undefined type name: "
              "'com.example.Undeclared'",
      },
      {
          .name = "EnablingValidationValidatesInheritedExpectedType",
          .base_options = {},
          .configure_base = [](TypeCheckerBuilder& b) {
            b.SetExpectedType(Opaque("com.example.Undeclared"));
          },
          .configure_ext = [](TypeCheckerBuilder& ext) {
            ext.mutable_options().enable_opaque_type_validation = true;
          },
          .expected_code = absl::StatusCode::kInvalidArgument,
          .expected_message = "expected type is invalid: undefined type name: "
                              "'com.example.Undeclared'",
      },
      {
          .name = "IncrementalValidationForValidFunction",
          .base_add_type_provider = true,
          .configure_base = [](TypeCheckerBuilder& b) {
            ASSERT_THAT(b.AddVariable(MakeVariableDecl(
                            "x", Opaque("com.example.Declared"))),
                        IsOk());
          },
          .configure_ext = [](TypeCheckerBuilder& ext) {
            ASSERT_OK_AND_ASSIGN(
                FunctionDecl fn,
                MakeFunctionDecl(
                    "f", MakeOverloadDecl("f_int", IntType(), IntType())));
            ASSERT_THAT(ext.AddFunction(fn), IsOk());
          },
          .expect_no_extra_lookups = true,
      },
      {
          .name = "IncrementalValidationRejectsAddedUndeclaredFunction",
          .base_add_type_provider = true,
          .configure_base = [](TypeCheckerBuilder& b) {
            ASSERT_THAT(b.AddVariable(MakeVariableDecl(
                            "x", Opaque("com.example.Declared"))),
                        IsOk());
          },
          .configure_ext = [](TypeCheckerBuilder& ext) {
            ASSERT_OK_AND_ASSIGN(
                FunctionDecl bad_fn,
                MakeFunctionDecl(
                    "bad_fn",
                    MakeOverloadDecl("bad_ovl", IntType(),
                                     Opaque("com.example.Undeclared"))));
            ASSERT_THAT(ext.AddFunction(bad_fn), IsOk());
          },
          .expected_code = absl::StatusCode::kInvalidArgument,
          .expected_message =
              "function 'bad_fn' overload 'bad_ovl' has invalid type: "
              "undefined type name: 'com.example.Undeclared'",
      },
      {
          .name = "IncrementalValidationRejectsMergedUndeclaredFunction",
          .configure_base = [](TypeCheckerBuilder& b) {
            ASSERT_OK_AND_ASSIGN(
                FunctionDecl base_fn,
                MakeFunctionDecl(
                    "f", MakeOverloadDecl("f_int", IntType(), IntType())));
            ASSERT_THAT(b.AddFunction(base_fn), IsOk());
          },
          .configure_ext = [](TypeCheckerBuilder& ext) {
            ASSERT_OK_AND_ASSIGN(
                FunctionDecl merged_fn,
                MakeFunctionDecl(
                    "f", MakeOverloadDecl("f_bad", IntType(),
                                          Opaque("com.example.Undeclared"))));
            ASSERT_THAT(ext.MergeFunction(merged_fn), IsOk());
          },
          .expected_code = absl::StatusCode::kInvalidArgument,
          .expected_message =
              "function 'f' overload 'f_bad' has invalid type: undefined type "
              "name: 'com.example.Undeclared'",
      },
      {
          .name = "IncrementalValidationForExpectedType",
          .configure_ext = [](TypeCheckerBuilder& ext) {
            ext.SetExpectedType(Opaque("com.example.Undeclared"));
          },
          .expected_code = absl::StatusCode::kInvalidArgument,
          .expected_message = "expected type is invalid: undefined type name: "
                              "'com.example.Undeclared'",
      },
      {
          .name = "LibraryExpectedTypeValidatedIncrementally",
          .configure_ext = [](TypeCheckerBuilder& ext) {
            ASSERT_THAT(
                ext.AddLibrary(CheckerLibrary{
                    .id = "expected_lib",
                    .configure = [](TypeCheckerBuilder& b) -> absl::Status {
                      b.SetExpectedType(Opaque("com.example.Undeclared"));
                      return absl::OkStatus();
                    },
                }),
                IsOk());
          },
          .expected_code = absl::StatusCode::kInvalidArgument,
          .expected_message = "expected type is invalid: undefined type name: "
                              "'com.example.Undeclared'",
      },
      {
          .name = "LoweringNestingLimitDoesNotRevalidateInheritedExpectedType",
          .base_options =
              OpaqueTypeValidationOptions(/*max_type_decl_nesting=*/4),
          .base_add_type_provider = true,
          .configure_base = [](TypeCheckerBuilder& b) {
            b.SetExpectedType(List(List(Opaque("com.example.Declared"))));
          },
          .configure_ext = [](TypeCheckerBuilder& ext) {
            ext.mutable_options().max_type_decl_nesting = 2;
            ext.AddTypeProvider(std::make_unique<DeclaredOpaqueTypeProvider>());
          },
      },
  };
}

INSTANTIATE_TEST_SUITE_P(
    OpaqueTypeValidationToBuilderTest, OpaqueTypeValidationToBuilderTest,
    testing::ValuesIn(OpaqueTypeValidationToBuilderTestCases()),
    [](const testing::TestParamInfo<OpaqueTypeValidationToBuilderTestCase>&
           info) { return info.param.name; });

TEST(TypeCheckerBuilderImplTest, ExpressionContainerGetterAndToBuilder) {
  TypeCheckerBuilderImpl builder(internal::GetSharedTestingDescriptorPool(),
                                 {});
  EXPECT_EQ(builder.expression_container().container(), "");
  EXPECT_TRUE(builder.expression_container().ListAliases().empty());

  builder.set_container("cel.expr.conformance.proto2");
  EXPECT_EQ(builder.expression_container().container(),
            "cel.expr.conformance.proto2");

  ASSERT_OK_AND_ASSIGN(ExpressionContainer container,
                       MakeExpressionContainer("cel.expr.conformance.proto3",
                                               "google.protobuf.Timestamp"));
  ASSERT_THAT(
      container.AddAlias("SpecMsg", "cel.expr.conformance.proto3.TestAllTypes"),
      IsOk());
  builder.SetExpressionContainer(std::move(container));

  EXPECT_EQ(builder.expression_container().container(),
            "cel.expr.conformance.proto3");
  EXPECT_EQ(builder.expression_container().FindAlias("Timestamp"),
            "google.protobuf.Timestamp");
  EXPECT_EQ(builder.expression_container().FindAlias("SpecMsg"),
            "cel.expr.conformance.proto3.TestAllTypes");

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<TypeChecker> checker, builder.Build());
  std::unique_ptr<TypeCheckerBuilder> ext_builder = checker->ToBuilder();
  EXPECT_EQ(ext_builder->expression_container().container(),
            "cel.expr.conformance.proto3");
  EXPECT_EQ(ext_builder->expression_container().FindAlias("Timestamp"),
            "google.protobuf.Timestamp");
  EXPECT_EQ(ext_builder->expression_container().FindAlias("SpecMsg"),
            "cel.expr.conformance.proto3.TestAllTypes");
}

}  // namespace
}  // namespace cel::checker_internal
