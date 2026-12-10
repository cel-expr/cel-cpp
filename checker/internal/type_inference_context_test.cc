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

#include "checker/internal/type_inference_context.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/log/absl_check.h"
#include "absl/status/statusor.h"
#include "absl/types/optional.h"
#include "common/decl.h"
#include "common/format_type_name.h"
#include "common/type.h"
#include "common/type_kind.h"
#include "internal/testing.h"
#include "google/protobuf/arena.h"

namespace cel::checker_internal {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::SafeMatcherCast;
using ::testing::SizeIs;

MATCHER_P(IsTypeParam, param, "") {
  const Type& got = arg;
  if (got.kind() != TypeKind::kTypeParam) {
    return false;
  }
  TypeParamType type = got.GetTypeParam();

  return type.name() == param;
}

MATCHER_P(IsListType, elems_matcher, "") {
  const Type& got = arg;
  if (got.kind() != TypeKind::kList) {
    return false;
  }
  ListType type = got.GetList();

  Type elem = type.element();
  return SafeMatcherCast<Type>(elems_matcher)
      .MatchAndExplain(elem, result_listener);
}

MATCHER_P2(IsMapType, key_matcher, value_matcher, "") {
  const Type& got = arg;
  if (got.kind() != TypeKind::kMap) {
    return false;
  }
  MapType type = got.GetMap();

  Type key = type.key();
  Type value = type.value();
  return SafeMatcherCast<Type>(key_matcher)
             .MatchAndExplain(key, result_listener) &&
         SafeMatcherCast<Type>(value_matcher)
             .MatchAndExplain(value, result_listener);
}

MATCHER_P(IsTypeKind, kind, "") {
  const Type& got = arg;
  TypeKind want_kind = kind;
  if (got.kind() == want_kind) {
    return true;
  }
  *result_listener << "got: " << TypeKindToString(got.kind());
  *result_listener << "\n";
  *result_listener << "wanted: " << TypeKindToString(want_kind);
  return false;
}

MATCHER_P(IsTypeType, matcher, "") {
  const Type& got = arg;

  if (got.kind() != TypeKind::kType) {
    return false;
  }

  TypeType type_type = got.GetType();
  if (type_type.GetParameters().size() != 1) {
    return false;
  }

  return SafeMatcherCast<Type>(matcher).MatchAndExplain(got.GetParameters()[0],
                                                        result_listener);
}

TEST(TypeInferenceContextTest, InstantiateTypeParams) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type = context.InstantiateTypeParams(TypeParamType("MyType"));
  EXPECT_THAT(type, IsTypeParam("T%1"));
  Type type2 = context.InstantiateTypeParams(TypeParamType("MyType"));
  EXPECT_THAT(type2, IsTypeParam("T%2"));
}

TEST(TypeInferenceContextTest, InstantiateTypeParamsWithSubstitutions) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  TypeInferenceContext::InstanceMap instance_map;
  Type type =
      context.InstantiateTypeParams(TypeParamType("MyType"), instance_map);
  EXPECT_THAT(type, IsTypeParam("T%1"));
  Type type2 =
      context.InstantiateTypeParams(TypeParamType("MyType"), instance_map);
  EXPECT_THAT(type2, IsTypeParam("T%1"));
}

TEST(TypeInferenceContextTest, InstantiateTypeParamsUnparameterized) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type type = context.InstantiateTypeParams(IntType());
  EXPECT_TRUE(type.IsInt());
}

TEST(TypeInferenceContextTest, InstantiateTypeParamsList) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type list_type = ListType(&arena, TypeParamType("MyType"));

  Type type = context.InstantiateTypeParams(list_type);
  EXPECT_THAT(type, IsListType(IsTypeParam("T%1")));
}

TEST(TypeInferenceContextTest, InstantiateTypeParamsListPrimitive) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type list_type = ListType(&arena, IntType());

  Type type = context.InstantiateTypeParams(list_type);
  EXPECT_THAT(type, IsListType(IsTypeKind(TypeKind::kInt)));
}

TEST(TypeInferenceContextTest, InstantiateTypeParamsMap) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type map_type = MapType(&arena, TypeParamType("K"), TypeParamType("V"));

  Type type = context.InstantiateTypeParams(map_type);
  EXPECT_THAT(type, IsMapType(IsTypeParam("T%1"), IsTypeParam("T%2")));
}

TEST(TypeInferenceContextTest, InstantiateTypeParamsMapSameParam) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type map_type = MapType(&arena, TypeParamType("E"), TypeParamType("E"));

  Type type = context.InstantiateTypeParams(map_type);
  EXPECT_THAT(type, IsMapType(IsTypeParam("T%1"), IsTypeParam("T%1")));
}

TEST(TypeInferenceContextTest, InstantiateTypeParamsMapPrimitive) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type map_type = MapType(&arena, StringType(), IntType());

  Type type = context.InstantiateTypeParams(map_type);
  EXPECT_THAT(type, IsMapType(IsTypeKind(TypeKind::kString),
                              IsTypeKind(TypeKind::kInt)));
}

TEST(TypeInferenceContextTest, InstantiateTypeParamsType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_type = TypeType(&arena, TypeParamType("T"));

  Type type = context.InstantiateTypeParams(type_type);
  EXPECT_THAT(type, IsTypeType(IsTypeParam("T%1")));
}

TEST(TypeInferenceContextTest, InstantiateTypeParamsTypeEmpty) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_type = TypeType();

  Type type = context.InstantiateTypeParams(type_type);
  EXPECT_THAT(type, IsTypeKind(TypeKind::kType));
  EXPECT_THAT(type.AsType()->GetParameters(), IsEmpty());
}

TEST(TypeInferenceContextTest, InstantiateTypeParamsOpaque) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  std::vector<Type> parameters = {TypeParamType("T"), IntType(),
                                  TypeParamType("U"), TypeParamType("T")};

  Type type_type = OpaqueType(&arena, "MyTuple", parameters);

  Type type = context.InstantiateTypeParams(type_type);
  ASSERT_THAT(type, IsTypeKind(TypeKind::kOpaque));
  EXPECT_EQ(type.AsOpaque()->name(), "MyTuple");
  EXPECT_THAT(type.AsOpaque()->GetParameters(),
              ElementsAre(IsTypeParam("T%1"), IsTypeKind(TypeKind::kInt),
                          IsTypeParam("T%2"), IsTypeParam("T%1")));
}

TEST(TypeInferenceContextTest, GeneralizeFreeTypeVars) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type map_type = context.InstantiateTypeParams(
      MapType(&arena, TypeParamType("K"), TypeParamType("K")));
  ASSERT_THAT(map_type, IsMapType(IsTypeParam("T%1"), IsTypeParam("T%1")));

  Type generic = context.Generalize(map_type);
  EXPECT_THAT(generic, IsMapType(IsTypeParam("%G1"), IsTypeParam("%G1")));

  // Each instantiation mints fresh type vars, preserving links between
  // positions.
  EXPECT_THAT(context.InstantiateTypeParams(generic),
              IsMapType(IsTypeParam("T%2"), IsTypeParam("T%2")));
  EXPECT_THAT(context.InstantiateTypeParams(generic),
              IsMapType(IsTypeParam("T%3"), IsTypeParam("T%3")));
}

TEST(TypeInferenceContextTest, GeneralizeSubstitutesBoundTypeVars) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type map_type = context.InstantiateTypeParams(
      MapType(&arena, TypeParamType("K"), TypeParamType("V")));
  ASSERT_THAT(map_type, IsMapType(IsTypeParam("T%1"), IsTypeParam("T%2")));
  ASSERT_TRUE(context.IsAssignable(StringType(), TypeParamType("T%1")));

  EXPECT_THAT(context.Generalize(map_type),
              IsMapType(IsTypeKind(TypeKind::kString), IsTypeParam("%G2")));
}

TEST(TypeInferenceContextTest, GeneralizeKeepsEnvironmentTypeVars) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type map_type = context.InstantiateTypeParams(
      MapType(&arena, TypeParamType("K"), TypeParamType("V")));
  ASSERT_THAT(map_type, IsMapType(IsTypeParam("T%1"), IsTypeParam("T%2")));
  // An enclosing variable's type references T%1 (via a binding to T%3).
  Type env_type =
      context.InstantiateTypeParams(ListType(&arena, TypeParamType("E")));
  ASSERT_THAT(env_type, IsListType(IsTypeParam("T%3")));
  ASSERT_TRUE(context.IsAssignable(TypeParamType("T%1"), TypeParamType("T%3")));

  Type env_types[] = {env_type};
  Type generic = context.Generalize(map_type, env_types);
  // T%1 is shared with the environment, so it stays monomorphic. Whether it is
  // reported as T%1 or T%3 depends on the binding direction.
  ASSERT_THAT(generic, IsTypeKind(TypeKind::kMap));
  Type key = generic.AsMap()->GetKey();
  ASSERT_THAT(key, IsTypeKind(TypeKind::kTypeParam));
  EXPECT_TRUE(key.AsTypeParam()->name() == "T%1" ||
              key.AsTypeParam()->name() == "T%3")
      << key.AsTypeParam()->name();
  EXPECT_THAT(generic.AsMap()->GetValue(), IsTypeParam("%G2"));

  // Instantiating keeps the shared var and mints a fresh one for the value.
  Type instance = context.InstantiateTypeParams(generic);
  EXPECT_EQ(instance.AsMap()->GetKey().AsTypeParam()->name(),
            key.AsTypeParam()->name());
  EXPECT_THAT(instance.AsMap()->GetValue(), IsTypeParam("T%4"));
}

TEST(TypeInferenceContextTest, GeneralizeConcreteTypeIsUnchanged) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type list_type = ListType(&arena, IntType());

  EXPECT_THAT(context.Generalize(list_type),
              IsListType(IsTypeKind(TypeKind::kInt)));
}

TEST(TypeInferenceContextTest, GeneralizedTypeIsIndependentOfInstances) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type generic = context.Generalize(
      context.InstantiateTypeParams(ListType(&arena, TypeParamType("E"))));

  // Binding one instance does not affect the generic type or other instances.
  Type instance1 = context.InstantiateTypeParams(generic);
  Type instance2 = context.InstantiateTypeParams(generic);
  ASSERT_TRUE(context.IsAssignable(ListType(&arena, IntType()), instance1));
  ASSERT_TRUE(context.IsAssignable(ListType(&arena, StringType()), instance2));
  EXPECT_THAT(context.FinalizeType(instance1),
              IsListType(IsTypeKind(TypeKind::kInt)));
  EXPECT_THAT(context.FinalizeType(instance2),
              IsListType(IsTypeKind(TypeKind::kString)));
  EXPECT_THAT(context.Generalize(generic), IsListType(IsTypeParam("%G1")));
}

// TODO(uncreated-issue/72): Does not consider any substitutions based on type
// inferences yet.
TEST(TypeInferenceContextTest, OpaqueTypeAssignable) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  std::vector<Type> parameters = {TypeParamType("T"), IntType()};

  Type type_type = OpaqueType(&arena, "MyTuple", parameters);

  Type type = context.InstantiateTypeParams(type_type);
  ASSERT_THAT(type, IsTypeKind(TypeKind::kOpaque));
  EXPECT_TRUE(context.IsAssignable(type, type));
}

TEST(TypeInferenceContextTest, WrapperTypeAssignable) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  EXPECT_TRUE(context.IsAssignable(StringType(), StringWrapperType()));
  EXPECT_TRUE(context.IsAssignable(NullType(), StringWrapperType()));
}

TEST(TypeInferenceContextTest, MismatchedTypeNotAssignable) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  EXPECT_FALSE(context.IsAssignable(IntType(), StringWrapperType()));
}

TEST(TypeInferenceContextTest, OverloadResolution) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      auto decl,
      MakeFunctionDecl(
          "foo",
          MakeOverloadDecl("foo_int_int", IntType(), IntType(), IntType()),
          MakeOverloadDecl("foo_double_double", DoubleType(), DoubleType(),
                           DoubleType())));

  auto resolution = context.ResolveOverload(decl, {IntType(), IntType()},
                                            /*is_receiver=*/false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(resolution->result_type, IsTypeKind(TypeKind::kInt));
  EXPECT_THAT(resolution->overloads, SizeIs(1));
}

TEST(TypeInferenceContextTest, MultipleOverloadsResultTypeDyn) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      auto decl,
      MakeFunctionDecl(
          "foo",
          MakeOverloadDecl("foo_int_int", IntType(), IntType(), IntType()),
          MakeOverloadDecl("foo_double_double", DoubleType(), DoubleType(),
                           DoubleType())));

  auto resolution = context.ResolveOverload(decl, {DynType(), DynType()},
                                            /*is_receiver=*/false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(resolution->result_type, IsTypeKind(TypeKind::kDyn));
  EXPECT_THAT(resolution->overloads, SizeIs(2));
}

MATCHER_P(IsOverloadDecl, name, "") {
  const OverloadDecl& got = arg;
  return got.id() == name;
}

TEST(TypeInferenceContextTest, ResolveOverloadBasic) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl(
          "_+_", MakeOverloadDecl("add_int", IntType(), IntType(), IntType()),
          MakeOverloadDecl("add_double", DoubleType(), DoubleType(),
                           DoubleType())));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {IntType(), IntType()}, false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(resolution->result_type, IsTypeKind(TypeKind::kInt));
  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("add_int")));
}

TEST(TypeInferenceContextTest, ResolveOverloadFails) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl(
          "_+_", MakeOverloadDecl("add_int", IntType(), IntType(), IntType()),
          MakeOverloadDecl("add_double", DoubleType(), DoubleType(),
                           DoubleType())));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {IntType(), DoubleType()}, false);
  ASSERT_FALSE(resolution.has_value());
}

TEST(TypeInferenceContextTest, ResolveOverloadWithParamsNoMatch) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl(
          "_==_", MakeOverloadDecl("equals", BoolType(), TypeParamType("A"),
                                   TypeParamType("A"))));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {IntType(), DoubleType()}, false);
  ASSERT_FALSE(resolution.has_value());
}

TEST(TypeInferenceContextTest, ResolveOverloadWithMixedParamsMatch) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_of_a = ListType(&arena, TypeParamType("A"));

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl(
          "_==_", MakeOverloadDecl("equals", BoolType(), TypeParamType("A"),
                                   TypeParamType("A"))));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {list_of_a, list_of_a}, false);
  ASSERT_TRUE(resolution.has_value()) << context.DebugString();
}

TEST(TypeInferenceContextTest, ResolveOverloadWithMixedParamsMatch2) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_of_a = ListType(&arena, TypeParamType("A"));
  Type list_of_int = ListType(&arena, IntType());

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl(
          "_==_", MakeOverloadDecl("equals", BoolType(), TypeParamType("A"),
                                   TypeParamType("A"))));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {list_of_a, list_of_int}, false);
  ASSERT_TRUE(resolution.has_value()) << context.DebugString();
  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("equals")));
}

TEST(TypeInferenceContextTest, ResolveOverloadWithParamsMatches) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl(
          "_==_", MakeOverloadDecl("equals", BoolType(), TypeParamType("A"),
                                   TypeParamType("A"))));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {IntType(), IntType()}, false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_TRUE(resolution->result_type.IsBool());
  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("equals")));
}

TEST(TypeInferenceContextTest, ResolveOverloadWithNestedParamsMatch) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_of_a = ListType(&arena, TypeParamType("A"));
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("_+_", MakeOverloadDecl("add_list", list_of_a, list_of_a,
                                               list_of_a)));

  Type list_of_a_instance = context.InstantiateTypeParams(list_of_a);

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(
          decl, {list_of_a_instance, ListType(&arena, IntType())}, false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_TRUE(resolution->result_type.IsList());

  EXPECT_THAT(
      context.FinalizeType(resolution->result_type).AsList()->GetElement(),
      IsTypeKind(TypeKind::kInt))
      << context.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("add_list")));

  std::optional<TypeInferenceContext::OverloadResolution> resolution2 =
      context.ResolveOverload(
          decl, {ListType(&arena, IntType()), list_of_a_instance}, false);
  ASSERT_TRUE(resolution2.has_value());
  EXPECT_TRUE(resolution2->result_type.IsList());

  EXPECT_THAT(
      context.FinalizeType(resolution2->result_type).AsList()->GetElement(),
      IsTypeKind(TypeKind::kInt))
      << context.DebugString();

  EXPECT_THAT(resolution2->overloads, ElementsAre(IsOverloadDecl("add_list")));
}

TEST(TypeInferenceContextTest, ResolveOverloadWithNestedParamsNoMatch) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_of_a = ListType(&arena, TypeParamType("A"));
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("_+_", MakeOverloadDecl("add_list", list_of_a, list_of_a,
                                               list_of_a)));

  Type list_of_a_instance = context.InstantiateTypeParams(list_of_a);

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {list_of_a_instance, IntType()}, false);
  EXPECT_FALSE(resolution.has_value());
}

TEST(TypeInferenceContextTest, InferencesAccumulate) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_of_a = ListType(&arena, TypeParamType("A"));
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("_+_", MakeOverloadDecl("add_list", list_of_a, list_of_a,
                                               list_of_a)));

  Type list_of_a_instance = context.InstantiateTypeParams(list_of_a);

  std::optional<TypeInferenceContext::OverloadResolution> resolution1 =
      context.ResolveOverload(decl, {list_of_a_instance, list_of_a_instance},
                              false);
  ASSERT_TRUE(resolution1.has_value());
  EXPECT_TRUE(resolution1->result_type.IsList());

  std::optional<TypeInferenceContext::OverloadResolution> resolution2 =
      context.ResolveOverload(
          decl, {resolution1->result_type, ListType(&arena, IntType())}, false);
  ASSERT_TRUE(resolution2.has_value());
  EXPECT_TRUE(resolution2->result_type.IsList());

  EXPECT_THAT(
      context.FinalizeType(resolution2->result_type).AsList()->GetElement(),
      IsTypeKind(TypeKind::kInt));

  EXPECT_THAT(resolution2->overloads, ElementsAre(IsOverloadDecl("add_list")));
}

TEST(TypeInferenceContextTest, DebugString) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_of_a = ListType(&arena, TypeParamType("A"));
  Type list_of_int = ListType(&arena, IntType());
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("_+_", MakeOverloadDecl("add_list", list_of_a, list_of_a,
                                               list_of_a)));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {list_of_int, list_of_int}, false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_TRUE(resolution->result_type.IsList());

  EXPECT_EQ(context.DebugString(), "type_parameter_bindings: T%1 (A) -> int");
}

struct TypeInferenceContextWrapperTypesTestCase {
  Type wrapper_type;
  Type wrapped_primitive_type;
};

class TypeInferenceContextWrapperTypesTest
    : public ::testing::TestWithParam<
          TypeInferenceContextWrapperTypesTestCase> {
 public:
  TypeInferenceContextWrapperTypesTest() : context_(&arena_) {
    auto decl = MakeFunctionDecl(
        "_?_:_",
        MakeOverloadDecl("ternary",
                         /*result_type=*/TypeParamType("A"), BoolType(),
                         TypeParamType("A"), TypeParamType("A")));

    ABSL_CHECK_OK(decl.status());
    ternary_decl_ = *std::move(decl);
  }

 protected:
  google::protobuf::Arena arena_;
  TypeInferenceContext context_{&arena_};
  FunctionDecl ternary_decl_;
};

TEST_P(TypeInferenceContextWrapperTypesTest, ResolvePrimitiveArg) {
  const TypeInferenceContextWrapperTypesTestCase& test_case = GetParam();

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context_.ResolveOverload(ternary_decl_,
                               {BoolType(), test_case.wrapper_type,
                                test_case.wrapped_primitive_type},
                               false);
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context_.FinalizeType(resolution->result_type),
              IsTypeKind(test_case.wrapper_type.kind()))
      << context_.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("ternary")));
}

TEST_P(TypeInferenceContextWrapperTypesTest, ResolveWrapperArg) {
  const TypeInferenceContextWrapperTypesTestCase& test_case = GetParam();

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context_.ResolveOverload(
          ternary_decl_,
          {BoolType(), test_case.wrapper_type, test_case.wrapper_type}, false);
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context_.FinalizeType(resolution->result_type),
              IsTypeKind(test_case.wrapper_type.kind()))
      << context_.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("ternary")));
}

TEST_P(TypeInferenceContextWrapperTypesTest, ResolveNullArg) {
  const TypeInferenceContextWrapperTypesTestCase& test_case = GetParam();

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context_.ResolveOverload(ternary_decl_,
                               {BoolType(), test_case.wrapper_type, NullType()},
                               false);
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context_.FinalizeType(resolution->result_type),
              IsTypeKind(test_case.wrapper_type.kind()))
      << context_.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("ternary")));
}

TEST_P(TypeInferenceContextWrapperTypesTest, NullWidens) {
  const TypeInferenceContextWrapperTypesTestCase& test_case = GetParam();

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context_.ResolveOverload(ternary_decl_,
                               {BoolType(), NullType(), test_case.wrapper_type},
                               false);
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context_.FinalizeType(resolution->result_type),
              IsTypeKind(test_case.wrapper_type.kind()))
      << context_.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("ternary")));
}

TEST_P(TypeInferenceContextWrapperTypesTest, PrimitiveWidens) {
  const TypeInferenceContextWrapperTypesTestCase& test_case = GetParam();

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context_.ResolveOverload(ternary_decl_,
                               {BoolType(), test_case.wrapped_primitive_type,
                                test_case.wrapper_type},
                               false);
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context_.FinalizeType(resolution->result_type),
              IsTypeKind(test_case.wrapper_type.kind()))
      << context_.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("ternary")));
}

INSTANTIATE_TEST_SUITE_P(
    Types, TypeInferenceContextWrapperTypesTest,
    ::testing::Values(
        TypeInferenceContextWrapperTypesTestCase{IntWrapperType(), IntType()},
        TypeInferenceContextWrapperTypesTestCase{UintWrapperType(), UintType()},
        TypeInferenceContextWrapperTypesTestCase{DoubleWrapperType(),
                                                 DoubleType()},
        TypeInferenceContextWrapperTypesTestCase{StringWrapperType(),
                                                 StringType()},
        TypeInferenceContextWrapperTypesTestCase{BytesWrapperType(),
                                                 BytesType()},
        TypeInferenceContextWrapperTypesTestCase{BoolWrapperType(), BoolType()},
        TypeInferenceContextWrapperTypesTestCase{DynType(), IntType()}));

TEST(TypeInferenceContextTest, ResolveOverloadWithUnionTypePromotion) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl(
          "_?_:_",
          MakeOverloadDecl("ternary",
                           /*result_type=*/TypeParamType("A"), BoolType(),
                           TypeParamType("A"), TypeParamType("A"))));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {BoolType(), NullType(), IntWrapperType()},
                              false);
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context.FinalizeType(resolution->result_type),
              IsTypeKind(TypeKind::kIntWrapper))
      << context.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("ternary")));
}

// TypeType has special handling (differently-parameterized type-types are
// always assignable for the sake of comparisons).
TEST(TypeInferenceContextTest, ResolveOverloadWithTypeType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("type",
                       MakeOverloadDecl("to_type",
                                        /*result_type=*/
                                        TypeType(&arena, TypeParamType("A")),
                                        TypeParamType("A"))));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {StringType()}, false);
  ASSERT_TRUE(resolution.has_value());

  auto result_type = context.FinalizeType(resolution->result_type);
  ASSERT_THAT(result_type, IsTypeKind(TypeKind::kType));

  EXPECT_THAT(result_type.AsType()->GetParameters(),
              ElementsAre(IsTypeKind(TypeKind::kString)));

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("to_type")));
}

TEST(TypeInferenceContextTest, ResolveOverloadWithInferredTypeType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl to_type_decl,
      MakeFunctionDecl("type",
                       MakeOverloadDecl("to_type",
                                        /*result_type=*/
                                        TypeType(&arena, TypeParamType("A")),
                                        TypeParamType("A"))));

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl equals_decl,
      MakeFunctionDecl("_==_", MakeOverloadDecl("equals",
                                                /*result_type=*/
                                                BoolType(), TypeParamType("A"),
                                                TypeParamType("A"))));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(to_type_decl, {StringType()}, false);
  ASSERT_TRUE(resolution.has_value());

  auto lhs_result_type = resolution->result_type;
  ASSERT_THAT(lhs_result_type, IsTypeKind(TypeKind::kType));

  resolution = context.ResolveOverload(to_type_decl, {IntType()}, false);
  ASSERT_TRUE(resolution.has_value());

  auto rhs_result_type = resolution->result_type;
  ASSERT_THAT(rhs_result_type, IsTypeKind(TypeKind::kType));

  resolution = context.ResolveOverload(
      equals_decl, {rhs_result_type, lhs_result_type}, false);
  ASSERT_TRUE(resolution.has_value());
  auto result_type = context.FinalizeType(resolution->result_type);
  ASSERT_THAT(result_type, IsTypeKind(TypeKind::kBool));

  auto inferred_lhs = context.FinalizeType(lhs_result_type);
  auto inferred_rhs = context.FinalizeType(rhs_result_type);

  ASSERT_THAT(inferred_rhs, IsTypeKind(TypeKind::kType));
  ASSERT_THAT(inferred_lhs, IsTypeKind(TypeKind::kType));

  ASSERT_THAT(inferred_lhs.AsType()->GetParameters(),
              ElementsAre(IsTypeKind(TypeKind::kString)));
  ASSERT_THAT(inferred_rhs.AsType()->GetParameters(),
              ElementsAre(IsTypeKind(TypeKind::kInt)));
}

TEST(TypeInferenceContextTest, AssignabilityContext) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_of_a = ListType(&arena, TypeParamType("A"));

  Type list_of_a_instance = context.InstantiateTypeParams(list_of_a);

  {
    auto assignability_context = context.CreateAssignabilityContext();
    EXPECT_TRUE(assignability_context.IsAssignable(
        IntType(), list_of_a_instance.AsList()->GetElement()));
    EXPECT_TRUE(assignability_context.IsAssignable(
        IntType(), list_of_a_instance.AsList()->GetElement()));
    EXPECT_TRUE(assignability_context.IsAssignable(
        IntWrapperType(), list_of_a_instance.AsList()->GetElement()));

    assignability_context.UpdateInferredTypeAssignments();
  }
  Type resolved_type = context.FinalizeType(list_of_a_instance);

  ASSERT_THAT(resolved_type, IsTypeKind(TypeKind::kList));
  EXPECT_THAT(resolved_type.AsList()->GetElement(),
              IsTypeKind(TypeKind::kIntWrapper));
}

TEST(TypeInferenceContextTest, AssignabilityContextAbstractType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_of_a = ListType(&arena, TypeParamType("A"));

  Type list_of_a_instance = context.InstantiateTypeParams(list_of_a);

  {
    auto assignability_context = context.CreateAssignabilityContext();
    EXPECT_TRUE(assignability_context.IsAssignable(
        OptionalType(&arena, IntType()),
        list_of_a_instance.AsList()->GetElement()));
    EXPECT_TRUE(assignability_context.IsAssignable(
        OptionalType(&arena, DynType()),
        list_of_a_instance.AsList()->GetElement()));

    assignability_context.UpdateInferredTypeAssignments();
  }
  Type resolved_type = context.FinalizeType(list_of_a_instance);

  ASSERT_THAT(resolved_type, IsTypeKind(TypeKind::kList));
  ASSERT_THAT(resolved_type.AsList()->GetElement(),
              IsTypeKind(TypeKind::kOpaque));
  EXPECT_THAT(resolved_type.AsList()->GetElement().AsOpaque()->name(),
              "optional_type");
  EXPECT_THAT(resolved_type.AsList()->GetElement().AsOpaque()->GetParameters(),
              ElementsAre(IsTypeKind(TypeKind::kDyn)));
}

TEST(TypeInferenceContextTest, AssignabilityContextAbstractTypeWrapper) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_of_a = ListType(&arena, TypeParamType("A"));

  Type list_of_a_instance = context.InstantiateTypeParams(list_of_a);

  {
    auto assignability_context = context.CreateAssignabilityContext();
    EXPECT_TRUE(assignability_context.IsAssignable(
        OptionalType(&arena, IntType()),
        list_of_a_instance.AsList()->GetElement()));
    EXPECT_TRUE(assignability_context.IsAssignable(
        OptionalType(&arena, IntWrapperType()),
        list_of_a_instance.AsList()->GetElement()));

    assignability_context.UpdateInferredTypeAssignments();
  }
  Type resolved_type = context.FinalizeType(list_of_a_instance);

  ASSERT_THAT(resolved_type, IsTypeKind(TypeKind::kList));
  ASSERT_THAT(resolved_type.AsList()->GetElement(),
              IsTypeKind(TypeKind::kOpaque));
  EXPECT_THAT(resolved_type.AsList()->GetElement().AsOpaque()->name(),
              "optional_type");
  EXPECT_THAT(resolved_type.AsList()->GetElement().AsOpaque()->GetParameters(),
              ElementsAre(IsTypeKind(TypeKind::kIntWrapper)));
}

TEST(TypeInferenceContextTest, AssignabilityContextNotApplied) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_of_a = ListType(&arena, TypeParamType("A"));

  Type list_of_a_instance = context.InstantiateTypeParams(list_of_a);

  {
    auto assignability_context = context.CreateAssignabilityContext();
    EXPECT_TRUE(assignability_context.IsAssignable(
        IntType(), list_of_a_instance.AsList()->GetElement()));
    EXPECT_TRUE(assignability_context.IsAssignable(
        IntType(), list_of_a_instance.AsList()->GetElement()));
    EXPECT_TRUE(assignability_context.IsAssignable(
        IntWrapperType(), list_of_a_instance.AsList()->GetElement()));
  }

  Type resolved_type = context.FinalizeType(list_of_a_instance);

  ASSERT_THAT(resolved_type, IsTypeKind(TypeKind::kList));
  EXPECT_THAT(resolved_type.AsList()->GetElement(), IsTypeKind(TypeKind::kDyn));
}

TEST(TypeInferenceContextTest, AssignabilityContextReset) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_of_a = ListType(&arena, TypeParamType("A"));

  Type list_of_a_instance = context.InstantiateTypeParams(list_of_a);

  {
    auto assignability_context = context.CreateAssignabilityContext();
    EXPECT_TRUE(assignability_context.IsAssignable(
        IntType(), list_of_a_instance.AsList()->GetElement()));
    assignability_context.Reset();
    EXPECT_TRUE(assignability_context.IsAssignable(
        DoubleType(), list_of_a_instance.AsList()->GetElement()));
    assignability_context.UpdateInferredTypeAssignments();
  }

  Type resolved_type = context.FinalizeType(list_of_a_instance);

  ASSERT_THAT(resolved_type, IsTypeKind(TypeKind::kList));
  EXPECT_THAT(resolved_type.AsList()->GetElement(),
              IsTypeKind(TypeKind::kDouble));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_ConcreteTypes_Coassignable) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type int_type = TypeType(&arena, IntType());
  Type string_type = TypeType(&arena, StringType());

  EXPECT_TRUE(context.IsAssignable(int_type, string_type));
  EXPECT_TRUE(context.IsAssignable(string_type, int_type));
}

TEST(TypeInferenceContextTest, TypeTypeAssignability_MapContainerErasure) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type map_int_uint = TypeType(&arena, MapType(&arena, IntType(), UintType()));
  Type map_dyn_dyn = TypeType(&arena, MapType(&arena, DynType(), DynType()));

  EXPECT_TRUE(context.IsAssignable(map_int_uint, map_dyn_dyn));
}

TEST(TypeInferenceContextTest, TypeTypeAssignability_ListContainerErasure) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_int = TypeType(&arena, ListType(&arena, IntType()));
  Type list_dyn = TypeType(&arena, ListType(&arena, DynType()));

  EXPECT_TRUE(context.IsAssignable(list_int, list_dyn));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_TypeParamTarget_BindsConcreteType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type type_param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type from_type = TypeType(&arena, IntType());

  EXPECT_TRUE(context.IsAssignable(from_type, type_param_t));

  Type resolved_type = context.FinalizeType(type_param_t);
  ASSERT_THAT(resolved_type, IsTypeKind(TypeKind::kType));
  EXPECT_THAT(resolved_type.AsType()->GetParameters(),
              ElementsAre(IsTypeKind(TypeKind::kInt)));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_TypeParamSource_BindsConcreteType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type type_param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type to_type = TypeType(&arena, IntType());

  EXPECT_TRUE(context.IsAssignable(type_param_t, to_type));

  Type resolved_type = context.FinalizeType(type_param_t);
  ASSERT_THAT(resolved_type, IsTypeKind(TypeKind::kType));
  EXPECT_THAT(resolved_type.AsType()->GetParameters(),
              ElementsAre(IsTypeKind(TypeKind::kInt)));
}

TEST(TypeInferenceContextTest, TypeTypeAssignability_NestedTypeParam_Unifies) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type type_param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type type_param_r = context.InstantiateTypeParams(
      TypeType(&arena, TypeType(&arena, TypeParamType("R"))));

  EXPECT_TRUE(context.IsAssignable(type_param_t, type_param_r));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_DeeplyNestedTypeParam_BindsConcreteType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type from_type = TypeType(&arena, TypeType(&arena, IntType()));
  Type to_type = context.InstantiateTypeParams(
      TypeType(&arena, TypeType(&arena, TypeParamType("T"))));

  EXPECT_TRUE(context.IsAssignable(from_type, to_type));

  Type resolved_type = context.FinalizeType(to_type);
  ASSERT_THAT(resolved_type, IsTypeKind(TypeKind::kType));
  Type inner_type = resolved_type.AsType()->GetType();
  ASSERT_THAT(inner_type, IsTypeKind(TypeKind::kType));
  EXPECT_THAT(inner_type.AsType()->GetParameters(),
              ElementsAre(IsTypeKind(TypeKind::kInt)));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_CompositeListTypeParam_BindsConcreteType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type from_type = TypeType(&arena, ListType(&arena, IntType()));
  Type to_type = context.InstantiateTypeParams(
      TypeType(&arena, ListType(&arena, TypeParamType("T"))));

  EXPECT_TRUE(context.IsAssignable(from_type, to_type));

  Type resolved_type = context.FinalizeType(to_type);
  ASSERT_THAT(resolved_type, IsTypeKind(TypeKind::kType));
  Type inner_type = resolved_type.AsType()->GetType();
  ASSERT_THAT(inner_type, IsTypeKind(TypeKind::kList));
  EXPECT_THAT(inner_type.AsList()->GetElement(), IsTypeKind(TypeKind::kInt));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_CompositeMapTypeParam_BindsConcreteTypes) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type from_type = TypeType(&arena, MapType(&arena, StringType(), IntType()));
  Type to_type = context.InstantiateTypeParams(TypeType(
      &arena, MapType(&arena, TypeParamType("K"), TypeParamType("V"))));

  EXPECT_TRUE(context.IsAssignable(from_type, to_type));

  Type resolved_type = context.FinalizeType(to_type);
  ASSERT_THAT(resolved_type, IsTypeKind(TypeKind::kType));
  Type inner_type = resolved_type.AsType()->GetType();
  ASSERT_THAT(inner_type, IsTypeKind(TypeKind::kMap));
  EXPECT_THAT(inner_type.AsMap()->GetKey(), IsTypeKind(TypeKind::kString));
  EXPECT_THAT(inner_type.AsMap()->GetValue(), IsTypeKind(TypeKind::kInt));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_OptionalTypeParam_Unifies) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type from_type = TypeType(&arena, OptionalType(&arena, IntType()));
  Type to_type = context.InstantiateTypeParams(
      TypeType(&arena, OptionalType(&arena, TypeParamType("T"))));

  EXPECT_TRUE(context.IsAssignable(from_type, to_type));

  Type resolved_type = context.FinalizeType(to_type);
  ASSERT_THAT(resolved_type, IsTypeKind(TypeKind::kType));
  Type inner_type = resolved_type.AsType()->GetType();
  ASSERT_THAT(inner_type, IsTypeKind(TypeKind::kOpaque));
  EXPECT_THAT(inner_type.AsOpaque()->GetParameters(),
              ElementsAre(IsTypeKind(TypeKind::kInt)));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_IncompatibleTypeParams_ReturnsFalse) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type from_type = context.InstantiateTypeParams(
      TypeType(&arena, ListType(&arena, TypeParamType("T"))));
  Type to_type = TypeType(&arena, IntType());

  EXPECT_FALSE(context.IsAssignable(from_type, to_type));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_ConflictingBoundTypeParam_ReturnsFalse) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  EXPECT_TRUE(context.IsAssignable(TypeType(&arena, StringType()), param_t));
  EXPECT_FALSE(context.IsAssignable(param_t, TypeType(&arena, IntType())));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_OccursCheck_FailsOnSelfReference) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type to_type = TypeType(&arena, param_t);

  EXPECT_FALSE(context.IsAssignable(param_t, to_type));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_OccursCheck_FailsOnTransitiveCycle) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type param_r =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("R")));

  EXPECT_TRUE(context.IsAssignable(param_t, TypeType(&arena, param_r)));
  EXPECT_FALSE(context.IsAssignable(param_r, TypeType(&arena, param_t)));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_OccursCheck_MapTypeParamToTypeParam_ReturnsFalse) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type t_var = param_t.AsType()->GetType();
  Type map_type = TypeType(&arena, MapType(&arena, StringType(), t_var));

  EXPECT_FALSE(context.IsAssignable(map_type, param_t));
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_OccursCheck_TypeParamToMapTypeParam_ReturnsFalse) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type t_var = param_t.AsType()->GetType();
  Type map_type = TypeType(&arena, MapType(&arena, StringType(), t_var));

  EXPECT_FALSE(context.IsAssignable(param_t, map_type));
}

TEST(TypeInferenceContextTest,
     TypeTypeOverloadResolution_TypeParamInTypeType_ResolvesReturnTypeInt) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("cast",
                       MakeOverloadDecl("cast_t", TypeParamType("T"), DynType(),
                                        TypeType(&arena, TypeParamType("T")))));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {StringType(), TypeType(&arena, IntType())},
                              false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(context.FinalizeType(resolution->result_type),
              IsTypeKind(TypeKind::kInt));
}

TEST(TypeInferenceContextTest,
     TypeTypeOverloadResolution_TypeParamInTypeType_ResolvesReturnTypeString) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("cast",
                       MakeOverloadDecl("cast_t", TypeParamType("T"), DynType(),
                                        TypeType(&arena, TypeParamType("T")))));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {IntType(), TypeType(&arena, StringType())},
                              false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(context.FinalizeType(resolution->result_type),
              IsTypeKind(TypeKind::kString));
}

TEST(TypeInferenceContextTest,
     TypeTypeOverloadResolution_TypeParamInComposite_ResolvesReturnType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl(
          "first_elem_type",
          MakeOverloadDecl(
              "first_elem_type_overload", TypeParamType("T"), DynType(),
              TypeType(&arena, ListType(&arena, TypeParamType("T"))))));

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(
          decl, {StringType(), TypeType(&arena, ListType(&arena, IntType()))},
          false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(context.FinalizeType(resolution->result_type),
              IsTypeKind(TypeKind::kInt));
}

absl::StatusOr<FunctionDecl> MakeSameTypeDecl() {
  return MakeFunctionDecl(
      "same", MakeOverloadDecl("same", TypeParamType("A"), TypeParamType("A"),
                               TypeParamType("A")));
}

TEST(TypeInferenceContextTest, TypeTypeJoinToTypeDyn) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(
          decl, {TypeType(&arena, IntType()), TypeType(&arena, UintType())},
          false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_EQ(FormatTypeName(context.FinalizeType(resolution->result_type)),
            "type(dyn)");
}

TEST(TypeInferenceContextTest, TypeTypeJoinNested) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl,
                              {ListType(&arena, TypeType(&arena, IntType())),
                               ListType(&arena, TypeType(&arena, UintType()))},
                              false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_EQ(FormatTypeName(context.FinalizeType(resolution->result_type)),
            "list(type(dyn))");
}

TEST(TypeInferenceContextTest, TypeTypeJoinSameType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(
          decl, {TypeType(&arena, IntType()), TypeType(&arena, IntType())},
          false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_EQ(FormatTypeName(context.FinalizeType(resolution->result_type)),
            "type(int)");
}

TEST(TypeInferenceContextTest, TypeTypeJoinCoAssignableBindsTypeParam) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  Type type_of_list_t = context.InstantiateTypeParams(
      TypeType(&arena, ListType(&arena, TypeParamType("T"))));
  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(
          decl, {type_of_list_t, TypeType(&arena, ListType(&arena, IntType()))},
          false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_EQ(FormatTypeName(context.FinalizeType(resolution->result_type)),
            "type(list(int))");
  EXPECT_EQ(FormatTypeName(context.FinalizeType(type_of_list_t)),
            "type(list(int))");
}

TEST(TypeInferenceContextTest, TypeTypeJoinMismatchedSiblingFails) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  Type int_map = MapType(&arena, IntType(), TypeType(&arena, IntType()));
  Type string_map = MapType(&arena, StringType(), TypeType(&arena, UintType()));
  // The type(...) values would decay to type(dyn), but the keys don't unify.
  EXPECT_FALSE(
      context.ResolveOverload(decl, {int_map, string_map}, false).has_value());
  EXPECT_FALSE(
      context.ResolveOverload(decl, {string_map, int_map}, false).has_value());
}

TEST(TypeInferenceContextTest, TypeTypeJoinNestedMismatchedSiblingFails) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  Type int_map =
      ListType(&arena, MapType(&arena, IntType(), TypeType(&arena, IntType())));
  Type string_map = ListType(
      &arena, MapType(&arena, StringType(), TypeType(&arena, UintType())));
  EXPECT_FALSE(
      context.ResolveOverload(decl, {int_map, string_map}, false).has_value());
}

TEST(TypeInferenceContextTest, TypeTypeJoinSiblingBindsTypeParam) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  Type map_of_k = context.InstantiateTypeParams(
      MapType(&arena, TypeParamType("K"), TypeType(&arena, IntType())));
  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl,
                              {map_of_k, MapType(&arena, StringType(),
                                                 TypeType(&arena, UintType()))},
                              false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_EQ(FormatTypeName(context.FinalizeType(resolution->result_type)),
            "map(string, type(dyn))");
  EXPECT_EQ(FormatTypeName(context.FinalizeType(map_of_k)),
            "map(string, type(int))");
}

TEST(TypeInferenceContextTest, TypeTypeJoinParameterlessType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  // A parameterless `type` is equivalent to type(dyn).
  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {TypeType(), TypeType(&arena, IntType())},
                              false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_TRUE(context.FinalizeType(resolution->result_type).IsType());
}

TEST(TypeInferenceContextTest, ConcreteTypeTypeParamsAreInterchangeable) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  // Declared (non type param) type(...) parameters accept any concrete type.
  EXPECT_TRUE(context.IsAssignable(TypeType(&arena, IntType()),
                                   TypeType(&arena, StringType())));
}

// Returns the finalized result type of `same(lhs, rhs)`, where `same` is
// declared as `same(A, A) -> A`: the join of `lhs` and `rhs`, in that order.
std::string JoinedTypeName(const Type& lhs, const Type& rhs) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  absl::StatusOr<FunctionDecl> decl = MakeSameTypeDecl();
  ABSL_CHECK_OK(decl.status());
  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(*decl, {lhs, rhs}, false);
  if (!resolution.has_value()) {
    return "<no matching overload>";
  }
  return FormatTypeName(context.FinalizeType(resolution->result_type));
}

TEST(TypeInferenceContextTest, JoinAsymmetricDynOpaqueTypes) {
  google::protobuf::Arena arena;
  std::vector<Type> dyn_int = {DynType(), IntType()};
  std::vector<Type> string_dyn = {StringType(), DynType()};
  Type pair_dyn_int = OpaqueType(&arena, "pair", dyn_int);
  Type pair_string_dyn = OpaqueType(&arena, "pair", string_dyn);

  EXPECT_EQ(JoinedTypeName(pair_dyn_int, pair_string_dyn), "pair(dyn, dyn)");
  EXPECT_EQ(JoinedTypeName(pair_string_dyn, pair_dyn_int), "pair(dyn, dyn)");
}

TEST(TypeInferenceContextTest, TypeTypeJoinWithParameterlessTypeIsTypeDyn) {
  google::protobuf::Arena arena;
  Type type_of_int = TypeType(&arena, IntType());

  // A parameterless `type` is equivalent to type(dyn).
  EXPECT_EQ(JoinedTypeName(TypeType(), type_of_int), "type(dyn)");
  EXPECT_EQ(JoinedTypeName(type_of_int, TypeType()), "type(dyn)");
}

constexpr char kNoMatchingOverload[] = "<no matching overload>";

TEST(TypeInferenceContextTest, JoinFailsForMismatchedOpaqueTypes) {
  google::protobuf::Arena arena;
  std::vector<Type> dyn_param = {DynType()};
  std::vector<Type> int_param = {IntType()};
  std::vector<Type> int_int_params = {IntType(), IntType()};

  EXPECT_EQ(JoinedTypeName(OpaqueType(&arena, "foo", dyn_param),
                           OpaqueType(&arena, "bar", int_param)),
            kNoMatchingOverload);
  EXPECT_EQ(JoinedTypeName(OpaqueType(&arena, "tuple", dyn_param),
                           OpaqueType(&arena, "tuple", int_int_params)),
            kNoMatchingOverload);
}

TEST(TypeInferenceContextTest, FailedJoinLeavesBindingUnchanged) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));
  ASSERT_TRUE(context.IsAssignable(MapType(&arena, StringType(), UintType()),
                                   type_var));

  EXPECT_FALSE(
      context.IsAssignable(MapType(&arena, DynType(), IntType()), type_var));

  EXPECT_EQ(FormatTypeName(context.FinalizeType(type_var)),
            "map(string, uint)");
}

TEST(TypeInferenceContextTest, JoinFailureInLaterParameterIsNotAssignable) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    ASSERT_TRUE(assignability_context.IsAssignable(
        MapType(&arena, StringType(), UintType()), type_var));
    // The keys could be widened to dyn, but the values don't unify.
    EXPECT_FALSE(assignability_context.IsAssignable(
        MapType(&arena, DynType(), IntType()), type_var));
    // The failed check leaves the earlier binding as it was.
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_EQ(FormatTypeName(context.FinalizeType(type_var)),
            "map(string, uint)");
}

TEST(TypeInferenceContextTest, JoinDoesNotWidenToRecursiveType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    ASSERT_TRUE(assignability_context.IsAssignable(NullType(), type_var));
    // Widening null to optional(T) would make T refer to itself, so the
    // binding is left as is.
    EXPECT_TRUE(assignability_context.IsAssignable(
        OptionalType(&arena, type_var), type_var));
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(type_var), IsTypeKind(TypeKind::kNull));
}

TEST(TypeInferenceContextTest, JoinDoesNotWidenToRecursiveTypeInParameter) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    ASSERT_TRUE(assignability_context.IsAssignable(ListType(&arena, NullType()),
                                                   type_var));
    EXPECT_TRUE(assignability_context.IsAssignable(
        ListType(&arena, OptionalType(&arena, type_var)), type_var));
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(type_var),
              IsListType(IsTypeKind(TypeKind::kNull)));
}

TEST(TypeInferenceContextTest, JoinWithErrorDoesNotWiden) {
  google::protobuf::Arena arena;
  Type list_of_int = ListType(&arena, IntType());
  Type list_of_error = ListType(&arena, ErrorType());

  // An error is assignable in either direction and leaves the binding as is.
  EXPECT_EQ(JoinedTypeName(IntType(), ErrorType()), "int");
  EXPECT_EQ(JoinedTypeName(ErrorType(), IntType()), "*error*");
  EXPECT_EQ(JoinedTypeName(ErrorType(), DynType()), "*error*");
  EXPECT_EQ(JoinedTypeName(list_of_int, list_of_error), "list(int)");
  EXPECT_EQ(JoinedTypeName(list_of_error, list_of_int), "list(*error*)");
}

TEST(TypeInferenceContextTest, FailedCheckKeepsBindingsOfEarlierChecks) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_var_t = context.InstantiateTypeParams(TypeParamType("T"));
  Type type_var_u = context.InstantiateTypeParams(TypeParamType("U"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    ASSERT_TRUE(assignability_context.IsAssignable(IntType(), type_var_t));
    // The keys are checked (binding U) before the values fail to match.
    EXPECT_FALSE(assignability_context.IsAssignable(
        MapType(&arena, StringType(), StringType()),
        MapType(&arena, type_var_u, type_var_t)));
    // U is free again, and T is still bound.
    EXPECT_TRUE(assignability_context.IsAssignable(UintType(), type_var_u));
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(type_var_t), IsTypeKind(TypeKind::kInt));
  EXPECT_THAT(context.FinalizeType(type_var_u), IsTypeKind(TypeKind::kUint));
}

TEST(TypeInferenceContextTest, FailedCheckRestoresReplacedBinding) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    ASSERT_TRUE(assignability_context.IsAssignable(IntType(), type_var));
    // The dyn key rebinds T to dyn before the values fail to match.
    EXPECT_FALSE(assignability_context.IsAssignable(
        MapType(&arena, DynType(), StringType()),
        MapType(&arena, ListType(&arena, type_var), IntType())));
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(type_var), IsTypeKind(TypeKind::kInt));
}

TEST(TypeInferenceContextTest, FailedCheckUnwindsMultipleChangesInOrder) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type unbound = context.InstantiateTypeParams(TypeParamType("T"));
  Type bound = context.InstantiateTypeParams(TypeParamType("U"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    // Param 0 binds T to int, param 1 widens T to dyn, and param 2 fails.
    // Rolling back newest first leaves T unbound rather than bound to int.
    EXPECT_FALSE(assignability_context.IsAssignable(
        OpaqueType(&arena, "opaque", {IntType(), DynType(), StringType()}),
        OpaqueType(&arena, "opaque", {unbound, unbound, IntType()})));
    EXPECT_TRUE(assignability_context.IsAssignable(StringType(), unbound));

    // Start with U bound to int. Param 0 widens U to int_wrapper, param 1
    // widens U to dyn, and param 2 fails. Rolling back newest first restores
    // U to int rather than int_wrapper.
    ASSERT_TRUE(assignability_context.IsAssignable(IntType(), bound));
    EXPECT_FALSE(assignability_context.IsAssignable(
        OpaqueType(&arena, "opaque",
                   {IntWrapperType(), DynType(), StringType()}),
        OpaqueType(&arena, "opaque", {bound, bound, IntType()})));
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(unbound), IsTypeKind(TypeKind::kString));
  EXPECT_THAT(context.FinalizeType(bound), IsTypeKind(TypeKind::kInt));
}

TEST(TypeInferenceContextTest, NestedJoinDiscardsBindingsOfFailedUnification) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type elem_var = context.InstantiateTypeParams(TypeParamType("E"));
  Type key_var = context.InstantiateTypeParams(TypeParamType("K"));
  auto nested_list_of_type = [&arena](const Type& type) {
    return ListType(&arena, ListType(&arena, TypeType(&arena, type)));
  };

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    ASSERT_TRUE(assignability_context.IsAssignable(
        nested_list_of_type(MapType(&arena, key_var, IntType())), elem_var));
    // The failed unification is two levels below the join of the lists.
    EXPECT_TRUE(assignability_context.IsAssignable(
        nested_list_of_type(MapType(&arena, StringType(), StringType())),
        elem_var));
    // K is still free.
    EXPECT_TRUE(assignability_context.IsAssignable(UintType(), key_var));
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_EQ(FormatTypeName(context.FinalizeType(elem_var)),
            "list(list(type(dyn)))");
  EXPECT_THAT(context.FinalizeType(key_var), IsTypeKind(TypeKind::kUint));
}

TEST(TypeInferenceContextTest, DynArgWithMultipleOverloadsKeepsCommonResult) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type optional_of_v = OptionalType(&arena, TypeParamType("V"));
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl(
          "_[?_]",
          MakeOverloadDecl("list_optindex_optional_int", optional_of_v,
                           ListType(&arena, TypeParamType("V")), IntType()),
          MakeOverloadDecl(
              "map_optindex_optional_value", optional_of_v,
              MapType(&arena, TypeParamType("K"), TypeParamType("V")),
              TypeParamType("K"))));

  // Both overloads match and resolve to optional(dyn), so the result isn't
  // widened to dyn.
  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {DynType(), IntType()}, false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(resolution->overloads, SizeIs(2));
  EXPECT_EQ(FormatTypeName(context.FinalizeType(resolution->result_type)),
            "optional_type(dyn)");
}

TEST(TypeInferenceContextTest, ResolveOverloadResultIndependentOfOrder) {
  google::protobuf::Arena arena;
  Type list_of_a = ListType(&arena, TypeParamType("A"));
  Type list_of_string = ListType(&arena, StringType());
  OverloadDecl generic =
      MakeOverloadDecl("f_list_int", list_of_a, list_of_a, IntType());
  OverloadDecl specific = MakeOverloadDecl("f_list_string", list_of_string,
                                           list_of_string, StringType());

  for (bool generic_first : {true, false}) {
    TypeInferenceContext context(&arena);
    ASSERT_OK_AND_ASSIGN(FunctionDecl decl,
                         generic_first
                             ? MakeFunctionDecl("f", generic, specific)
                             : MakeFunctionDecl("f", specific, generic));
    Type arg = context.InstantiateTypeParams(TypeParamType("X"));

    // Both overloads match and agree on list(string) once the argument is
    // bound.
    std::optional<TypeInferenceContext::OverloadResolution> resolution =
        context.ResolveOverload(decl, {arg, DynType()}, false);
    ASSERT_TRUE(resolution.has_value());
    EXPECT_THAT(resolution->overloads, SizeIs(2));
    EXPECT_EQ(FormatTypeName(context.FinalizeType(resolution->result_type)),
              "list(string)")
        << "generic_first: " << generic_first;
  }
}

TEST(TypeInferenceContextTest, ResolveOverloadKeepsCommonResultWithFreeParam) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type list_of_a = ListType(&arena, TypeParamType("A"));
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl("g",
                       MakeOverloadDecl("g_int_keys", list_of_a, list_of_a,
                                        ListType(&arena, IntType())),
                       MakeOverloadDecl("g_string_keys", list_of_a, list_of_a,
                                        ListType(&arena, StringType()))));
  Type arg =
      context.InstantiateTypeParams(ListType(&arena, TypeParamType("X")));

  // Both overloads return the list they are given, whose element type is
  // still free.
  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(decl, {arg, ListType(&arena, DynType())}, false);
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(resolution->overloads, SizeIs(2));
  EXPECT_THAT(resolution->result_type,
              IsListType(IsTypeKind(TypeKind::kTypeParam)));
}

TEST(TypeInferenceContextTest, DynAssignmentOnlyRebindsTargetTypeParam) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type t0 = context.InstantiateTypeParams(TypeParamType("T0"));
  Type t1 = context.InstantiateTypeParams(TypeParamType("T1"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    // T1 -> T0 -> int.
    ASSERT_TRUE(assignability_context.IsAssignable(t1, t0));
    ASSERT_TRUE(assignability_context.IsAssignable(IntType(), t0));
    EXPECT_TRUE(assignability_context.IsAssignable(DynType(),
                                                   OptionalType(&arena, t1)));
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(t1), IsTypeKind(TypeKind::kDyn));
  EXPECT_THAT(context.FinalizeType(t0), IsTypeKind(TypeKind::kInt));
}

TEST(TypeInferenceContextTest, DynAssignmentKeepsTypeParamBoundByEarlierCheck) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type t0 = context.InstantiateTypeParams(TypeParamType("T0"));
  ASSERT_TRUE(context.IsAssignable(IntType(), t0));

  // T0 was inferred by an earlier check, so it isn't rebound.
  EXPECT_TRUE(context.IsAssignable(DynType(), OptionalType(&arena, t0)));

  EXPECT_THAT(context.FinalizeType(t0), IsTypeKind(TypeKind::kInt));
}

TEST(TypeInferenceContextTest, DynParameterKeepsTypeParamBoundByEarlierCheck) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type t0 = context.InstantiateTypeParams(TypeParamType("T0"));
  Type t1 = context.InstantiateTypeParams(TypeParamType("T1"));
  ASSERT_TRUE(context.IsAssignable(IntType(), t0));
  ASSERT_TRUE(
      context.IsAssignable(ListType(&arena, OptionalType(&arena, t0)), t1));

  EXPECT_TRUE(context.IsAssignable(ListType(&arena, DynType()), t1));

  EXPECT_EQ(FormatTypeName(context.FinalizeType(t1)),
            "list(optional_type(int))");
}

TEST(TypeInferenceContextTest, ErrorArgLeavesTypeParamsFree) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type t0 = context.InstantiateTypeParams(TypeParamType("T0"));

  EXPECT_TRUE(context.IsAssignable(ErrorType(), OptionalType(&arena, t0)));

  EXPECT_THAT(context.FullySubstitute(t0), IsTypeKind(TypeKind::kTypeParam));
}

}  // namespace
}  // namespace cel::checker_internal
