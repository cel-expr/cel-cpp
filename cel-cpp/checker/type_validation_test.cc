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

#include "cel-cpp/checker/type_validation.h"

#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/internal/testing.h"
#include "google/protobuf/arena.h"

namespace cel {
namespace {

using absl_testing::IsOk;
using absl_testing::StatusIs;
using testing::HasSubstr;
using testing::ValuesIn;

// Arena backing the types used in the parameterized test cases. Intentionally
// leaked so that the types outlive test registration.
google::protobuf::Arena* TestArena() {
  static google::protobuf::Arena* const arena = new google::protobuf::Arena();
  return arena;
}

Type T() { return TypeParamType("T"); }
Type K() { return TypeParamType("K"); }
Type V() { return TypeParamType("V"); }
Type Int() { return IntType(); }
Type Str() { return StringType(); }
Type List(Type elem) { return ListType(TestArena(), elem); }
Type Map(Type key, Type value) { return MapType(TestArena(), key, value); }
Type TypeOf(Type param) { return TypeType(TestArena(), param); }
Type Opaque(absl::string_view name, absl::Span<const Type> params) {
  return OpaqueType(TestArena(), name, params);
}
Type Fn(Type result, absl::Span<const Type> args) {
  return FunctionType(TestArena(), result, args);
}

struct TestCase {
  std::string name;
  std::vector<Type> declared;
  std::vector<Type> use;
  // Empty if the validation is expected to succeed.
  std::string error;
};

class ValidateOpaqueTypeParametersTest
    : public testing::TestWithParam<TestCase> {};

TEST_P(ValidateOpaqueTypeParametersTest, Validate) {
  const TestCase& test_case = GetParam();
  absl::Status status =
      ValidateOpaqueTypeParameters("X", test_case.declared, test_case.use);
  if (test_case.error.empty()) {
    EXPECT_THAT(status, IsOk());
  } else {
    EXPECT_THAT(status, StatusIs(absl::StatusCode::kInvalidArgument,
                                 HasSubstr(test_case.error)));
  }
}

std::vector<TestCase> TestCases() {
  return {
      // Parameter count.
      {"NoParams", {}, {}, ""},
      {"UndeclaredParams", {}, {Int()}, "type 'X' cannot have type parameters"},
      {"TooFewParams",
       {T(), T()},
       {Int()},
       "type 'X' expects 2 type parameter(s), got 1"},
      {"TooManyParams",
       {T()},
       {Int(), Int()},
       "type 'X' expects 1 type parameter(s), got 2"},
      // Type parameter binding.
      {"TypeParamAcceptsAnything", {T()}, {Map(Str(), List(Int()))}, ""},
      {"RepeatedTypeParamMatch", {T(), T()}, {Int(), Int()}, ""},
      {"RepeatedTypeParamMismatch",
       {T(), T()},
       {Int(), Str()},
       "type 'X' expects type parameter 2 to be 'int', got 'string'"},
      {"DistinctTypeParams", {K(), V()}, {Int(), Str()}, ""},
      {"UseSiteTypeParamMatch", {T(), K()}, {V(), Int()}, ""},
      {"UseSiteTypeParamMismatch",
       {T(), T()},
       {K(), Int()},
       "type 'X' expects type parameter 2 to be 'K', got 'int'"},
      // Non-kTypeParam declared parameters are rejected.
      {"PrimitiveDeclaredParamRejected",
       {Int()},
       {Int()},
       "type 'X' declared type parameter 1 ('int') must be a type parameter"},
      {"ListDeclaredParamRejected",
       {List(T())},
       {List(Int())},
       "type 'X' declared type parameter 1 ('list(T)') must be a type "
       "parameter"},
      {"MapDeclaredParamRejected",
       {Map(K(), V())},
       {Map(Int(), Str())},
       "type 'X' declared type parameter 1 ('map(K, V)') must be a type "
       "parameter"},
      {"TypeTypeDeclaredParamRejected",
       {TypeOf(T())},
       {TypeOf(Int())},
       "type 'X' declared type parameter 1 ('type(T)') must be a type "
       "parameter"},
      {"OpaqueDeclaredParamRejected",
       {Opaque("foo.Inner", {T()})},
       {Opaque("foo.Inner", {Int()})},
       "type 'X' declared type parameter 1 ('foo.Inner(T)') must be a type "
       "parameter"},
      {"SecondDeclaredParamNonTypeParamRejected",
       {T(), Str()},
       {Int(), Str()},
       "type 'X' declared type parameter 2 ('string') must be a type "
       "parameter"},
      {"NonTypeParamDeclaredParamCheckedBeforeArity",
       {Int(), T()},
       {Int()},
       "type 'X' declared type parameter 1 ('int') must be a type parameter"},
      {"EmptyOpaqueDeclaredParamRejected",
       {OpaqueType()},
       {OpaqueType()},
       "type 'X' declared type parameter 1 ('*error*') must be a type "
       "parameter"},
      {"NestedEmptyOpaqueDeclaredParamRejected",
       {List(OpaqueType())},
       {List(OpaqueType())},
       "type 'X' declared type parameter 1 ('list(*error*)') must be a type "
       "parameter"},
      {"EmptyFunctionDeclaredParamRejected",
       {FunctionType()},
       {FunctionType()},
       "type 'X' declared type parameter 1 ('*error*') must be a type "
       "parameter"},
      {"FunctionDeclaredParamRejected",
       {Fn(T(), {T()})},
       {Fn(Int(), {Int()})},
       "type 'X' declared type parameter 1 ('*error*') must be a type "
       "parameter"},
      // Empty and composite use-site types in repeated parameters.
      {"RepeatedTypeParamEmptyOpaqueMatch",
       {T(), T()},
       {OpaqueType(), OpaqueType()},
       ""},
      {"RepeatedTypeParamEmptyOpaqueVsNonEmptyMismatch",
       {T(), T()},
       {OpaqueType(), Opaque("a", {})},
       "type 'X' expects type parameter 2 to be '*error*', got 'a'"},
      {"RepeatedTypeParamNonEmptyVsEmptyOpaqueMismatch",
       {T(), T()},
       {Opaque("a", {}), OpaqueType()},
       "type 'X' expects type parameter 2 to be 'a', got '*error*'"},
      {"RepeatedTypeParamNestedEmptyOpaqueMatch",
       {T(), T()},
       {List(OpaqueType()), List(OpaqueType())},
       ""},
      {"RepeatedTypeParamNestedEmptyOpaqueMismatch",
       {T(), T()},
       {List(OpaqueType()), List(Int())},
       "type 'X' expects type parameter 2 to be 'list(*error*)', got "
       "'list(int)'"},
      {"RepeatedTypeParamEmptyFunctionMatch",
       {T(), T()},
       {FunctionType(), FunctionType()},
       ""},
      {"RepeatedTypeParamEmptyFunctionVsNonEmptyMismatch",
       {T(), T()},
       {FunctionType(), Fn(Int(), {Str()})},
       "type 'X' expects type parameter 2 to be '*error*', got '*error*'"},
      {"RepeatedTypeParamNonEmptyFunctionMatch",
       {T(), T()},
       {Fn(Int(), {Str()}), Fn(Int(), {Str()})},
       ""},
      {"RepeatedTypeParamNonEmptyFunctionResultMismatch",
       {T(), T()},
       {Fn(Int(), {Str()}), Fn(Str(), {Str()})},
       "type 'X' expects type parameter 2 to be '*error*', got '*error*'"},
      {"RepeatedTypeParamNonEmptyFunctionArgMismatch",
       {T(), T()},
       {Fn(Int(), {Str()}), Fn(Int(), {Int()})},
       "type 'X' expects type parameter 2 to be '*error*', got '*error*'"},
      {"RepeatedTypeParamNonEmptyFunctionArityMismatch",
       {T(), T()},
       {Fn(Int(), {Str()}), Fn(Int(), {})},
       "type 'X' expects type parameter 2 to be '*error*', got '*error*'"},
      {"RepeatedTypeParamBareTypeMatch",
       {T(), T()},
       {TypeType(), TypeType()},
       ""},
      {"RepeatedTypeParamBareTypeVsTypeDynMismatch",
       {T(), T()},
       {TypeType(), TypeOf(DynType())},
       "type 'X' expects type parameter 2 to be 'type', got 'type(dyn)'"},
      {"RepeatedTypeParamTypeOfMatch",
       {T(), T()},
       {TypeOf(Int()), TypeOf(Int())},
       ""},
      {"RepeatedTypeParamTypeOfMismatch",
       {T(), T()},
       {TypeOf(Int()), TypeOf(Str())},
       "type 'X' expects type parameter 2 to be 'type(int)', got "
       "'type(string)'"},
      {"RepeatedTypeParamOpaqueMatch",
       {T(), T()},
       {Opaque("a", {Int()}), Opaque("a", {Int()})},
       ""},
      {"RepeatedTypeParamOpaqueNameMismatch",
       {T(), T()},
       {Opaque("a", {Int()}), Opaque("b", {Int()})},
       "type 'X' expects type parameter 2 to be 'a(int)', got 'b(int)'"},
      {"RepeatedTypeParamOpaqueParamCountMismatch",
       {T(), T()},
       {Opaque("a", {Int()}), Opaque("a", {Int(), Str()})},
       "type 'X' expects type parameter 2 to be 'a(int)', got "
       "'a(int, string)'"},
      {"RepeatedTypeParamOpaqueParamTypeMismatch",
       {T(), T()},
       {Opaque("a", {Int()}), Opaque("a", {Str()})},
       "type 'X' expects type parameter 2 to be 'a(int)', got 'a(string)'"},
      {"RepeatedTypeParamMapMatch",
       {T(), T()},
       {Map(Int(), Str()), Map(Int(), Str())},
       ""},
      {"RepeatedTypeParamMapKeyMismatch",
       {T(), T()},
       {Map(Int(), Str()), Map(Str(), Str())},
       "type 'X' expects type parameter 2 to be 'map(int, string)', got "
       "'map(string, string)'"},
      {"RepeatedTypeParamMapValueMismatch",
       {T(), T()},
       {Map(Int(), Str()), Map(Int(), Int())},
       "type 'X' expects type parameter 2 to be 'map(int, string)', got "
       "'map(int, int)'"},
      // 3+ parameters with non-adjacent repeated type parameters.
      {"ThreeParamsNonAdjacentMatch",
       {T(), K(), T()},
       {Int(), Str(), Int()},
       ""},
      {"ThreeParamsNonAdjacentMismatch",
       {T(), K(), T()},
       {Int(), Str(), Str()},
       "type 'X' expects type parameter 3 to be 'int', got 'string'"},
      {"ThreeParamsDistinct", {T(), K(), V()}, {Int(), Str(), List(Int())}, ""},
      {"ThreeParamsRepeatedEmptyOpaqueMatch",
       {T(), K(), T()},
       {OpaqueType(), Int(), OpaqueType()},
       ""},
      {"ThreeParamsRepeatedEmptyOpaqueMismatch",
       {T(), K(), T()},
       {OpaqueType(), Int(), Opaque("a", {})},
       "type 'X' expects type parameter 3 to be '*error*', got 'a'"},
  };
}

INSTANTIATE_TEST_SUITE_P(ValidateOpaqueTypeParametersTest,
                         ValidateOpaqueTypeParametersTest,
                         ValuesIn(TestCases()),
                         [](const testing::TestParamInfo<TestCase>& info) {
                           return info.param.name;
                         });

constexpr int kDeepNesting = 10000;

Type DeepList(google::protobuf::Arena* arena, Type innermost) {
  Type type = innermost;
  for (int i = 0; i < kDeepNesting; ++i) {
    type = ListType(arena, type);
  }
  return type;
}

Type DeepOpaque(google::protobuf::Arena* arena, Type innermost) {
  Type type = innermost;
  for (int i = 0; i < kDeepNesting; ++i) {
    type = OpaqueType(arena, "foo.Opaque", {type});
  }
  return type;
}

Type DeepMap(google::protobuf::Arena* arena, Type innermost) {
  Type type = innermost;
  for (int i = 0; i < kDeepNesting; ++i) {
    type = MapType(arena, IntType(), type);
  }
  return type;
}

TEST(ValidateOpaqueTypeParametersDeepTest, DeepRepeatedTypeParamBinding) {
  google::protobuf::Arena arena;
  Type deep_int = DeepList(&arena, IntType());
  Type other_deep_int = DeepList(&arena, IntType());
  Type deep_string = DeepList(&arena, StringType());
  EXPECT_THAT(ValidateOpaqueTypeParameters(
                  "X", {TypeParamType("T"), TypeParamType("T")},
                  {deep_int, other_deep_int}),
              IsOk());
  EXPECT_THAT(ValidateOpaqueTypeParameters(
                  "X", {TypeParamType("T"), TypeParamType("T")},
                  {deep_int, deep_string}),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("type 'X' expects type parameter 2 to be "
                                 "'list(")));
}

TEST(ValidateOpaqueTypeParametersDeepTest, DeepRepeatedOpaqueTypeParamBinding) {
  google::protobuf::Arena arena;
  Type deep_int = DeepOpaque(&arena, IntType());
  Type other_deep_int = DeepOpaque(&arena, IntType());
  Type deep_string = DeepOpaque(&arena, StringType());
  EXPECT_THAT(ValidateOpaqueTypeParameters(
                  "X", {TypeParamType("T"), TypeParamType("T")},
                  {deep_int, other_deep_int}),
              IsOk());
  EXPECT_THAT(ValidateOpaqueTypeParameters(
                  "X", {TypeParamType("T"), TypeParamType("T")},
                  {deep_int, deep_string}),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("type 'X' expects type parameter 2 to be "
                                 "'foo.Opaque(")));
}

TEST(ValidateOpaqueTypeParametersDeepTest, DeepRepeatedMapTypeParamBinding) {
  google::protobuf::Arena arena;
  Type deep_int = DeepMap(&arena, IntType());
  Type other_deep_int = DeepMap(&arena, IntType());
  Type deep_string = DeepMap(&arena, StringType());
  EXPECT_THAT(ValidateOpaqueTypeParameters(
                  "X", {TypeParamType("T"), TypeParamType("T")},
                  {deep_int, other_deep_int}),
              IsOk());
  EXPECT_THAT(ValidateOpaqueTypeParameters(
                  "X", {TypeParamType("T"), TypeParamType("T")},
                  {deep_int, deep_string}),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("type 'X' expects type parameter 2 to be "
                                 "'map(int, ")));
}

TEST(ValidateOpaqueTypeParametersDeepTest, DeepDeclaredListRejected) {
  google::protobuf::Arena arena;
  Type declared = DeepList(&arena, TypeParamType("T"));
  Type use = DeepList(&arena, IntType());
  EXPECT_THAT(
      ValidateOpaqueTypeParameters("X", {declared}, {use}),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("type 'X' declared type parameter 1 ('list(")));
}

}  // namespace
}  // namespace cel
