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

#include "cel-cpp/checker/internal/type_inference_context.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/log/absl_check.h"
#include "absl/status/statusor.h"
#include "absl/types/optional.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/format_type_name.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/type_kind.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/internal/testing_descriptor_pool.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"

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

  Type generic = context.Generalize(map_type).value();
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
  ASSERT_EQ(context.IsAssignable(StringType(), TypeParamType("T%1")),
            Assignability::kAssignable);

  EXPECT_THAT(context.Generalize(map_type).value(),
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
  ASSERT_EQ(context.IsAssignable(TypeParamType("T%1"), TypeParamType("T%3")),
            Assignability::kAssignable);

  Type env_types[] = {env_type};
  Type generic = context.Generalize(map_type, env_types).value();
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

  EXPECT_THAT(context.Generalize(list_type).value(),
              IsListType(IsTypeKind(TypeKind::kInt)));
}

TEST(TypeInferenceContextTest, GeneralizedTypeIsIndependentOfInstances) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type generic = context
                     .Generalize(context.InstantiateTypeParams(
                         ListType(&arena, TypeParamType("E"))))
                     .value();

  // Binding one instance does not affect the generic type or other instances.
  Type instance1 = context.InstantiateTypeParams(generic);
  Type instance2 = context.InstantiateTypeParams(generic);
  ASSERT_EQ(context.IsAssignable(ListType(&arena, IntType()), instance1),
            Assignability::kAssignable);
  ASSERT_EQ(context.IsAssignable(ListType(&arena, StringType()), instance2),
            Assignability::kAssignable);
  EXPECT_THAT(context.FinalizeType(instance1).value(),
              IsListType(IsTypeKind(TypeKind::kInt)));
  EXPECT_THAT(context.FinalizeType(instance2).value(),
              IsListType(IsTypeKind(TypeKind::kString)));
  EXPECT_THAT(context.Generalize(generic).value(),
              IsListType(IsTypeParam("%G1")));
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
  EXPECT_EQ(context.IsAssignable(type, type), Assignability::kAssignable);
}

TEST(TypeInferenceContextTest, WrapperTypeAssignable) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  EXPECT_EQ(context.IsAssignable(StringType(), StringWrapperType()),
            Assignability::kAssignable);
  EXPECT_EQ(context.IsAssignable(NullType(), StringWrapperType()),
            Assignability::kAssignable);
}

TEST(TypeInferenceContextTest, MismatchedTypeNotAssignable) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  EXPECT_EQ(context.IsAssignable(IntType(), StringWrapperType()),
            Assignability::kNotAssignable);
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

  auto resolution = context
                        .ResolveOverload(decl, {IntType(), IntType()},
                                         /*is_receiver=*/false)
                        .resolution;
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

  auto resolution = context
                        .ResolveOverload(decl, {DynType(), DynType()},
                                         /*is_receiver=*/false)
                        .resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(resolution->result_type, IsTypeKind(TypeKind::kDyn));
  EXPECT_THAT(resolution->overloads, SizeIs(2));
}

MATCHER_P(IsOverloadDecl, name, "") {
  const OverloadDecl* got = arg;
  return got != nullptr && got->id() == name;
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
      context.ResolveOverload(decl, {IntType(), IntType()}, false).resolution;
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
      context.ResolveOverload(decl, {IntType(), DoubleType()}, false)
          .resolution;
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
      context.ResolveOverload(decl, {IntType(), DoubleType()}, false)
          .resolution;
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
      context.ResolveOverload(decl, {list_of_a, list_of_a}, false).resolution;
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
      context.ResolveOverload(decl, {list_of_a, list_of_int}, false).resolution;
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
      context.ResolveOverload(decl, {IntType(), IntType()}, false).resolution;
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
      context
          .ResolveOverload(
              decl, {list_of_a_instance, ListType(&arena, IntType())}, false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_TRUE(resolution->result_type.IsList());

  EXPECT_THAT(context.FinalizeType(resolution->result_type)
                  .value()
                  .AsList()
                  ->GetElement(),
              IsTypeKind(TypeKind::kInt))
      << context.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("add_list")));

  std::optional<TypeInferenceContext::OverloadResolution> resolution2 =
      context
          .ResolveOverload(
              decl, {ListType(&arena, IntType()), list_of_a_instance}, false)
          .resolution;
  ASSERT_TRUE(resolution2.has_value());
  EXPECT_TRUE(resolution2->result_type.IsList());

  EXPECT_THAT(context.FinalizeType(resolution2->result_type)
                  .value()
                  .AsList()
                  ->GetElement(),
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
      context.ResolveOverload(decl, {list_of_a_instance, IntType()}, false)
          .resolution;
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
      context
          .ResolveOverload(decl, {list_of_a_instance, list_of_a_instance},
                           false)
          .resolution;
  ASSERT_TRUE(resolution1.has_value());
  EXPECT_TRUE(resolution1->result_type.IsList());

  std::optional<TypeInferenceContext::OverloadResolution> resolution2 =
      context
          .ResolveOverload(
              decl, {resolution1->result_type, ListType(&arena, IntType())},
              false)
          .resolution;
  ASSERT_TRUE(resolution2.has_value());
  EXPECT_TRUE(resolution2->result_type.IsList());

  EXPECT_THAT(context.FinalizeType(resolution2->result_type)
                  .value()
                  .AsList()
                  ->GetElement(),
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
      context.ResolveOverload(decl, {list_of_int, list_of_int}, false)
          .resolution;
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
      context_
          .ResolveOverload(ternary_decl_,
                           {BoolType(), test_case.wrapper_type,
                            test_case.wrapped_primitive_type},
                           false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context_.FinalizeType(resolution->result_type).value(),
              IsTypeKind(test_case.wrapper_type.kind()))
      << context_.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("ternary")));
}

TEST_P(TypeInferenceContextWrapperTypesTest, ResolveWrapperArg) {
  const TypeInferenceContextWrapperTypesTestCase& test_case = GetParam();

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context_
          .ResolveOverload(
              ternary_decl_,
              {BoolType(), test_case.wrapper_type, test_case.wrapper_type},
              false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context_.FinalizeType(resolution->result_type).value(),
              IsTypeKind(test_case.wrapper_type.kind()))
      << context_.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("ternary")));
}

TEST_P(TypeInferenceContextWrapperTypesTest, ResolveNullArg) {
  const TypeInferenceContextWrapperTypesTestCase& test_case = GetParam();

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context_
          .ResolveOverload(ternary_decl_,
                           {BoolType(), test_case.wrapper_type, NullType()},
                           false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context_.FinalizeType(resolution->result_type).value(),
              IsTypeKind(test_case.wrapper_type.kind()))
      << context_.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("ternary")));
}

TEST_P(TypeInferenceContextWrapperTypesTest, NullWidens) {
  const TypeInferenceContextWrapperTypesTestCase& test_case = GetParam();

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context_
          .ResolveOverload(ternary_decl_,
                           {BoolType(), NullType(), test_case.wrapper_type},
                           false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context_.FinalizeType(resolution->result_type).value(),
              IsTypeKind(test_case.wrapper_type.kind()))
      << context_.DebugString();

  EXPECT_THAT(resolution->overloads, ElementsAre(IsOverloadDecl("ternary")));
}

TEST_P(TypeInferenceContextWrapperTypesTest, PrimitiveWidens) {
  const TypeInferenceContextWrapperTypesTestCase& test_case = GetParam();

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context_
          .ResolveOverload(ternary_decl_,
                           {BoolType(), test_case.wrapped_primitive_type,
                            test_case.wrapper_type},
                           false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context_.FinalizeType(resolution->result_type).value(),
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
      context
          .ResolveOverload(decl, {BoolType(), NullType(), IntWrapperType()},
                           false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());

  EXPECT_THAT(context.FinalizeType(resolution->result_type).value(),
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
      context.ResolveOverload(decl, {StringType()}, false).resolution;
  ASSERT_TRUE(resolution.has_value());

  auto result_type = context.FinalizeType(resolution->result_type).value();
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
      context.ResolveOverload(to_type_decl, {StringType()}, false).resolution;
  ASSERT_TRUE(resolution.has_value());

  auto lhs_result_type = resolution->result_type;
  ASSERT_THAT(lhs_result_type, IsTypeKind(TypeKind::kType));

  resolution =
      context.ResolveOverload(to_type_decl, {IntType()}, false).resolution;
  ASSERT_TRUE(resolution.has_value());

  auto rhs_result_type = resolution->result_type;
  ASSERT_THAT(rhs_result_type, IsTypeKind(TypeKind::kType));

  resolution = context
                   .ResolveOverload(equals_decl,
                                    {rhs_result_type, lhs_result_type}, false)
                   .resolution;
  ASSERT_TRUE(resolution.has_value());
  auto result_type = context.FinalizeType(resolution->result_type).value();
  ASSERT_THAT(result_type, IsTypeKind(TypeKind::kBool));

  auto inferred_lhs = context.FinalizeType(lhs_result_type).value();
  auto inferred_rhs = context.FinalizeType(rhs_result_type).value();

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
    EXPECT_EQ(assignability_context.IsAssignable(
                  IntType(), list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);
    EXPECT_EQ(assignability_context.IsAssignable(
                  IntType(), list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);
    EXPECT_EQ(assignability_context.IsAssignable(
                  IntWrapperType(), list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);

    assignability_context.UpdateInferredTypeAssignments();
  }
  Type resolved_type = context.FinalizeType(list_of_a_instance).value();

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
    EXPECT_EQ(assignability_context.IsAssignable(
                  OptionalType(&arena, IntType()),
                  list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);
    EXPECT_EQ(assignability_context.IsAssignable(
                  OptionalType(&arena, DynType()),
                  list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);

    assignability_context.UpdateInferredTypeAssignments();
  }
  Type resolved_type = context.FinalizeType(list_of_a_instance).value();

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
    EXPECT_EQ(assignability_context.IsAssignable(
                  OptionalType(&arena, IntType()),
                  list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);
    EXPECT_EQ(assignability_context.IsAssignable(
                  OptionalType(&arena, IntWrapperType()),
                  list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);

    assignability_context.UpdateInferredTypeAssignments();
  }
  Type resolved_type = context.FinalizeType(list_of_a_instance).value();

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
    EXPECT_EQ(assignability_context.IsAssignable(
                  IntType(), list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);
    EXPECT_EQ(assignability_context.IsAssignable(
                  IntType(), list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);
    EXPECT_EQ(assignability_context.IsAssignable(
                  IntWrapperType(), list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);
  }

  Type resolved_type = context.FinalizeType(list_of_a_instance).value();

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
    EXPECT_EQ(assignability_context.IsAssignable(
                  IntType(), list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);
    assignability_context.Reset();
    EXPECT_EQ(assignability_context.IsAssignable(
                  DoubleType(), list_of_a_instance.AsList()->GetElement()),
              Assignability::kAssignable);
    assignability_context.UpdateInferredTypeAssignments();
  }

  Type resolved_type = context.FinalizeType(list_of_a_instance).value();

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

  EXPECT_EQ(context.IsAssignable(int_type, string_type),
            Assignability::kAssignable);
  EXPECT_EQ(context.IsAssignable(string_type, int_type),
            Assignability::kAssignable);
}

TEST(TypeInferenceContextTest, TypeTypeAssignability_MapContainerErasure) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type map_int_uint = TypeType(&arena, MapType(&arena, IntType(), UintType()));
  Type map_dyn_dyn = TypeType(&arena, MapType(&arena, DynType(), DynType()));

  EXPECT_EQ(context.IsAssignable(map_int_uint, map_dyn_dyn),
            Assignability::kAssignable);
}

TEST(TypeInferenceContextTest, TypeTypeAssignability_ListContainerErasure) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_int = TypeType(&arena, ListType(&arena, IntType()));
  Type list_dyn = TypeType(&arena, ListType(&arena, DynType()));

  EXPECT_EQ(context.IsAssignable(list_int, list_dyn),
            Assignability::kAssignable);
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_TypeParamTarget_BindsConcreteType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type type_param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type from_type = TypeType(&arena, IntType());

  EXPECT_EQ(context.IsAssignable(from_type, type_param_t),
            Assignability::kAssignable);

  Type resolved_type = context.FinalizeType(type_param_t).value();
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

  EXPECT_EQ(context.IsAssignable(type_param_t, to_type),
            Assignability::kAssignable);

  Type resolved_type = context.FinalizeType(type_param_t).value();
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

  EXPECT_EQ(context.IsAssignable(type_param_t, type_param_r),
            Assignability::kAssignable);
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_DeeplyNestedTypeParam_BindsConcreteType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type from_type = TypeType(&arena, TypeType(&arena, IntType()));
  Type to_type = context.InstantiateTypeParams(
      TypeType(&arena, TypeType(&arena, TypeParamType("T"))));

  EXPECT_EQ(context.IsAssignable(from_type, to_type),
            Assignability::kAssignable);

  Type resolved_type = context.FinalizeType(to_type).value();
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

  EXPECT_EQ(context.IsAssignable(from_type, to_type),
            Assignability::kAssignable);

  Type resolved_type = context.FinalizeType(to_type).value();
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

  EXPECT_EQ(context.IsAssignable(from_type, to_type),
            Assignability::kAssignable);

  Type resolved_type = context.FinalizeType(to_type).value();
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

  EXPECT_EQ(context.IsAssignable(from_type, to_type),
            Assignability::kAssignable);

  Type resolved_type = context.FinalizeType(to_type).value();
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

  EXPECT_EQ(context.IsAssignable(from_type, to_type),
            Assignability::kNotAssignable);
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_ConflictingBoundTypeParam_ReturnsFalse) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  EXPECT_EQ(context.IsAssignable(TypeType(&arena, StringType()), param_t),
            Assignability::kAssignable);
  EXPECT_EQ(context.IsAssignable(param_t, TypeType(&arena, IntType())),
            Assignability::kNotAssignable);
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_OccursCheck_FailsOnSelfReference) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type to_type = TypeType(&arena, param_t);

  EXPECT_EQ(context.IsAssignable(param_t, to_type),
            Assignability::kNotAssignable);
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_OccursCheck_FailsOnTransitiveCycle) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type param_r =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("R")));

  EXPECT_EQ(context.IsAssignable(param_t, TypeType(&arena, param_r)),
            Assignability::kAssignable);
  EXPECT_EQ(context.IsAssignable(param_r, TypeType(&arena, param_t)),
            Assignability::kNotAssignable);
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_OccursCheck_MapTypeParamToTypeParam_ReturnsFalse) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type t_var = param_t.AsType()->GetType();
  Type map_type = TypeType(&arena, MapType(&arena, StringType(), t_var));

  EXPECT_EQ(context.IsAssignable(map_type, param_t),
            Assignability::kNotAssignable);
}

TEST(TypeInferenceContextTest,
     TypeTypeAssignability_OccursCheck_TypeParamToMapTypeParam_ReturnsFalse) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type param_t =
      context.InstantiateTypeParams(TypeType(&arena, TypeParamType("T")));
  Type t_var = param_t.AsType()->GetType();
  Type map_type = TypeType(&arena, MapType(&arena, StringType(), t_var));

  EXPECT_EQ(context.IsAssignable(param_t, map_type),
            Assignability::kNotAssignable);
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
      context
          .ResolveOverload(decl, {StringType(), TypeType(&arena, IntType())},
                           false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(context.FinalizeType(resolution->result_type).value(),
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
      context
          .ResolveOverload(decl, {IntType(), TypeType(&arena, StringType())},
                           false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(context.FinalizeType(resolution->result_type).value(),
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
      context
          .ResolveOverload(
              decl,
              {StringType(), TypeType(&arena, ListType(&arena, IntType()))},
              false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(context.FinalizeType(resolution->result_type).value(),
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
      context
          .ResolveOverload(
              decl, {TypeType(&arena, IntType()), TypeType(&arena, UintType())},
              false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_EQ(
      FormatTypeName(context.FinalizeType(resolution->result_type).value()),
      "type(dyn)");
}

TEST(TypeInferenceContextTest, TypeTypeJoinNested) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context
          .ResolveOverload(decl,
                           {ListType(&arena, TypeType(&arena, IntType())),
                            ListType(&arena, TypeType(&arena, UintType()))},
                           false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_EQ(
      FormatTypeName(context.FinalizeType(resolution->result_type).value()),
      "list(type(dyn))");
}

TEST(TypeInferenceContextTest, TypeTypeJoinSameType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context
          .ResolveOverload(
              decl, {TypeType(&arena, IntType()), TypeType(&arena, IntType())},
              false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_EQ(
      FormatTypeName(context.FinalizeType(resolution->result_type).value()),
      "type(int)");
}

TEST(TypeInferenceContextTest, TypeTypeJoinCoAssignableBindsTypeParam) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  Type type_of_list_t = context.InstantiateTypeParams(
      TypeType(&arena, ListType(&arena, TypeParamType("T"))));
  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context
          .ResolveOverload(
              decl,
              {type_of_list_t, TypeType(&arena, ListType(&arena, IntType()))},
              false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_EQ(
      FormatTypeName(context.FinalizeType(resolution->result_type).value()),
      "type(list(int))");
  EXPECT_EQ(FormatTypeName(context.FinalizeType(type_of_list_t).value()),
            "type(list(int))");
}

TEST(TypeInferenceContextTest, TypeTypeJoinMismatchedSiblingFails) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  Type int_map = MapType(&arena, IntType(), TypeType(&arena, IntType()));
  Type string_map = MapType(&arena, StringType(), TypeType(&arena, UintType()));
  // The type(...) values would decay to type(dyn), but the keys don't unify.
  EXPECT_FALSE(context.ResolveOverload(decl, {int_map, string_map}, false)
                   .resolution.has_value());
  EXPECT_FALSE(context.ResolveOverload(decl, {string_map, int_map}, false)
                   .resolution.has_value());
}

TEST(TypeInferenceContextTest, TypeTypeJoinNestedMismatchedSiblingFails) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  Type int_map =
      ListType(&arena, MapType(&arena, IntType(), TypeType(&arena, IntType())));
  Type string_map = ListType(
      &arena, MapType(&arena, StringType(), TypeType(&arena, UintType())));
  EXPECT_FALSE(context.ResolveOverload(decl, {int_map, string_map}, false)
                   .resolution.has_value());
}

TEST(TypeInferenceContextTest, TypeTypeJoinSiblingBindsTypeParam) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  Type map_of_k = context.InstantiateTypeParams(
      MapType(&arena, TypeParamType("K"), TypeType(&arena, IntType())));
  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context
          .ResolveOverload(decl,
                           {map_of_k, MapType(&arena, StringType(),
                                              TypeType(&arena, UintType()))},
                           false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_EQ(
      FormatTypeName(context.FinalizeType(resolution->result_type).value()),
      "map(string, type(dyn))");
  EXPECT_EQ(FormatTypeName(context.FinalizeType(map_of_k).value()),
            "map(string, type(int))");
}

TEST(TypeInferenceContextTest, TypeTypeJoinParameterlessType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());

  // A parameterless `type` is equivalent to type(dyn).
  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context
          .ResolveOverload(decl, {TypeType(), TypeType(&arena, IntType())},
                           false)
          .resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_TRUE(context.FinalizeType(resolution->result_type).value().IsType());
}

TEST(TypeInferenceContextTest, ConcreteTypeTypeParamsAreInterchangeable) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  // Declared (non type param) type(...) parameters accept any concrete type.
  EXPECT_EQ(context.IsAssignable(TypeType(&arena, IntType()),
                                 TypeType(&arena, StringType())),
            Assignability::kAssignable);
}

// Returns the finalized result type of `same(lhs, rhs)`, where `same` is
// declared as `same(A, A) -> A`: the join of `lhs` and `rhs`, in that order.
std::string JoinedTypeName(const Type& lhs, const Type& rhs) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  absl::StatusOr<FunctionDecl> decl = MakeSameTypeDecl();
  ABSL_CHECK_OK(decl.status());
  std::optional<TypeInferenceContext::OverloadResolution> resolution =
      context.ResolveOverload(*decl, {lhs, rhs}, false).resolution;
  if (!resolution.has_value()) {
    return "<no matching overload>";
  }
  return FormatTypeName(context.FinalizeType(resolution->result_type).value());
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
  ASSERT_EQ(
      context.IsAssignable(MapType(&arena, StringType(), UintType()), type_var),
      Assignability::kAssignable);

  EXPECT_EQ(
      context.IsAssignable(MapType(&arena, DynType(), IntType()), type_var),
      Assignability::kNotAssignable);

  EXPECT_EQ(FormatTypeName(context.FinalizeType(type_var).value()),
            "map(string, uint)");
}

TEST(TypeInferenceContextTest, JoinFailureInLaterParameterIsNotAssignable) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    ASSERT_EQ(assignability_context.IsAssignable(
                  MapType(&arena, StringType(), UintType()), type_var),
              Assignability::kAssignable);
    // The keys could be widened to dyn, but the values don't unify.
    EXPECT_EQ(assignability_context.IsAssignable(
                  MapType(&arena, DynType(), IntType()), type_var),
              Assignability::kNotAssignable);
    // The failed check leaves the earlier binding as it was.
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_EQ(FormatTypeName(context.FinalizeType(type_var).value()),
            "map(string, uint)");
}

TEST(TypeInferenceContextTest, JoinDoesNotWidenToRecursiveType) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    ASSERT_EQ(assignability_context.IsAssignable(NullType(), type_var),
              Assignability::kAssignable);
    // Widening null to optional(T) would make T refer to itself, so the
    // binding is left as is.
    EXPECT_EQ(assignability_context.IsAssignable(OptionalType(&arena, type_var),
                                                 type_var),
              Assignability::kAssignable);
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(type_var).value(),
              IsTypeKind(TypeKind::kNull));
}

TEST(TypeInferenceContextTest, JoinDoesNotWidenToRecursiveTypeInParameter) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    ASSERT_EQ(assignability_context.IsAssignable(ListType(&arena, NullType()),
                                                 type_var),
              Assignability::kAssignable);
    EXPECT_EQ(assignability_context.IsAssignable(
                  ListType(&arena, OptionalType(&arena, type_var)), type_var),
              Assignability::kAssignable);
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(type_var).value(),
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
    ASSERT_EQ(assignability_context.IsAssignable(IntType(), type_var_t),
              Assignability::kAssignable);
    // The keys are checked (binding U) before the values fail to match.
    EXPECT_EQ(assignability_context.IsAssignable(
                  MapType(&arena, StringType(), StringType()),
                  MapType(&arena, type_var_u, type_var_t)),
              Assignability::kNotAssignable);
    // U is free again, and T is still bound.
    EXPECT_EQ(assignability_context.IsAssignable(UintType(), type_var_u),
              Assignability::kAssignable);
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(type_var_t).value(),
              IsTypeKind(TypeKind::kInt));
  EXPECT_THAT(context.FinalizeType(type_var_u).value(),
              IsTypeKind(TypeKind::kUint));
}

TEST(TypeInferenceContextTest, FailedCheckRestoresReplacedBinding) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    ASSERT_EQ(assignability_context.IsAssignable(IntType(), type_var),
              Assignability::kAssignable);
    // The dyn key rebinds T to dyn before the values fail to match.
    EXPECT_EQ(assignability_context.IsAssignable(
                  MapType(&arena, DynType(), StringType()),
                  MapType(&arena, ListType(&arena, type_var), IntType())),
              Assignability::kNotAssignable);
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(type_var).value(),
              IsTypeKind(TypeKind::kInt));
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
    EXPECT_EQ(
        assignability_context.IsAssignable(
            OpaqueType(&arena, "opaque", {IntType(), DynType(), StringType()}),
            OpaqueType(&arena, "opaque", {unbound, unbound, IntType()})),
        Assignability::kNotAssignable);
    EXPECT_EQ(assignability_context.IsAssignable(StringType(), unbound),
              Assignability::kAssignable);

    // Start with U bound to int. Param 0 widens U to int_wrapper, param 1
    // widens U to dyn, and param 2 fails. Rolling back newest first restores
    // U to int rather than int_wrapper.
    ASSERT_EQ(assignability_context.IsAssignable(IntType(), bound),
              Assignability::kAssignable);
    EXPECT_EQ(assignability_context.IsAssignable(
                  OpaqueType(&arena, "opaque",
                             {IntWrapperType(), DynType(), StringType()}),
                  OpaqueType(&arena, "opaque", {bound, bound, IntType()})),
              Assignability::kNotAssignable);
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(unbound).value(),
              IsTypeKind(TypeKind::kString));
  EXPECT_THAT(context.FinalizeType(bound).value(), IsTypeKind(TypeKind::kInt));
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
    ASSERT_EQ(
        assignability_context.IsAssignable(
            nested_list_of_type(MapType(&arena, key_var, IntType())), elem_var),
        Assignability::kAssignable);
    // The failed unification is two levels below the join of the lists.
    EXPECT_EQ(
        assignability_context.IsAssignable(
            nested_list_of_type(MapType(&arena, StringType(), StringType())),
            elem_var),
        Assignability::kAssignable);
    // K is still free.
    EXPECT_EQ(assignability_context.IsAssignable(UintType(), key_var),
              Assignability::kAssignable);
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_EQ(FormatTypeName(context.FinalizeType(elem_var).value()),
            "list(list(type(dyn)))");
  EXPECT_THAT(context.FinalizeType(key_var).value(),
              IsTypeKind(TypeKind::kUint));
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
      context.ResolveOverload(decl, {DynType(), IntType()}, false).resolution;
  ASSERT_TRUE(resolution.has_value());
  EXPECT_THAT(resolution->overloads, SizeIs(2));
  EXPECT_EQ(
      FormatTypeName(context.FinalizeType(resolution->result_type).value()),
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
        context.ResolveOverload(decl, {arg, DynType()}, false).resolution;
    ASSERT_TRUE(resolution.has_value());
    EXPECT_THAT(resolution->overloads, SizeIs(2));
    EXPECT_EQ(
        FormatTypeName(context.FinalizeType(resolution->result_type).value()),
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
      context.ResolveOverload(decl, {arg, ListType(&arena, DynType())}, false)
          .resolution;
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
    ASSERT_EQ(assignability_context.IsAssignable(t1, t0),
              Assignability::kAssignable);
    ASSERT_EQ(assignability_context.IsAssignable(IntType(), t0),
              Assignability::kAssignable);
    EXPECT_EQ(
        assignability_context.IsAssignable(DynType(), OptionalType(&arena, t1)),
        Assignability::kAssignable);
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(t1).value(), IsTypeKind(TypeKind::kDyn));
  EXPECT_THAT(context.FinalizeType(t0).value(), IsTypeKind(TypeKind::kInt));
}

TEST(TypeInferenceContextTest, DynAssignmentKeepsTypeParamBoundByEarlierCheck) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type t0 = context.InstantiateTypeParams(TypeParamType("T0"));
  ASSERT_EQ(context.IsAssignable(IntType(), t0), Assignability::kAssignable);

  // T0 was inferred by an earlier check, so it isn't rebound.
  EXPECT_EQ(context.IsAssignable(DynType(), OptionalType(&arena, t0)),
            Assignability::kAssignable);

  EXPECT_THAT(context.FinalizeType(t0).value(), IsTypeKind(TypeKind::kInt));
}

TEST(TypeInferenceContextTest, DynParameterKeepsTypeParamBoundByEarlierCheck) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type t0 = context.InstantiateTypeParams(TypeParamType("T0"));
  Type t1 = context.InstantiateTypeParams(TypeParamType("T1"));
  ASSERT_EQ(context.IsAssignable(IntType(), t0), Assignability::kAssignable);
  ASSERT_EQ(
      context.IsAssignable(ListType(&arena, OptionalType(&arena, t0)), t1),
      Assignability::kAssignable);

  EXPECT_EQ(context.IsAssignable(ListType(&arena, DynType()), t1),
            Assignability::kAssignable);

  EXPECT_EQ(FormatTypeName(context.FinalizeType(t1).value()),
            "list(optional_type(int))");
}

TEST(TypeInferenceContextTest, ErrorArgLeavesTypeParamsFree) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type t0 = context.InstantiateTypeParams(TypeParamType("T0"));

  EXPECT_EQ(context.IsAssignable(ErrorType(), OptionalType(&arena, t0)),
            Assignability::kAssignable);

  EXPECT_THAT(context.FullySubstitute(t0).value(),
              IsTypeKind(TypeKind::kTypeParam));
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

// Returns a type var that is bound through a chain of `depth` type vars, each
// bound to a map from the next one to itself. Fully substituted, it is
// `NestedMapType(depth, <free type var>)`.
Type MakeNestedMapTypeVar(google::protobuf::Arena* arena, TypeInferenceContext& context,
                          int depth) {
  Type head = context.InstantiateTypeParams(TypeParamType("T"));
  Type type_var = head;
  for (int i = 0; i < depth; ++i) {
    Type next = context.InstantiateTypeParams(TypeParamType("T"));
    ABSL_CHECK(context.IsAssignable(MapType(arena, next, next), type_var) ==
               Assignability::kAssignable);
    type_var = next;
  }
  return head;
}

TEST(TypeInferenceContextTest, TypeComplexityLimitIsInclusive) {
  google::protobuf::Arena arena;
  // NestedMapType(3, ...) has 15 nodes.
  {
    TypeInferenceContext context(&arena,
                                 /*enable_legacy_null_assignment=*/true,
                                 /*max_type_complexity=*/15);
    Type type_var = MakeNestedMapTypeVar(&arena, context, 3);
    EXPECT_EQ(FormatTypeName(context.FinalizeType(type_var).value()),
              FormatTypeName(NestedMapType(&arena, 3, DynType())));
    EXPECT_TRUE(context.FullySubstitute(type_var).has_value());
    EXPECT_TRUE(context.Generalize(type_var).has_value());
    EXPECT_TRUE(context.GeneralizeWithCanonicalNames(type_var).has_value());
    // One node over.
    EXPECT_EQ(context.FinalizeType(ListType(&arena, type_var)), std::nullopt);
  }
  {
    TypeInferenceContext context(&arena,
                                 /*enable_legacy_null_assignment=*/true,
                                 /*max_type_complexity=*/14);
    Type type_var = MakeNestedMapTypeVar(&arena, context, 3);
    EXPECT_EQ(context.FinalizeType(type_var), std::nullopt);
    EXPECT_EQ(context.FullySubstitute(type_var), std::nullopt);
    EXPECT_EQ(context.Generalize(type_var), std::nullopt);
    EXPECT_EQ(context.Generalize(IntType(), {type_var}), std::nullopt);
    EXPECT_EQ(context.GeneralizeWithCanonicalNames(type_var), std::nullopt);
  }
}

TEST(TypeInferenceContextTest, IsAssignableLimitExceeded) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type lhs = MakeNestedMapTypeVar(&arena, context, 12);
  Type rhs = MakeNestedMapTypeVar(&arena, context, 12);

  EXPECT_EQ(context.IsAssignable(lhs, rhs), Assignability::kLimitExceeded);

  TypeInferenceContext::AssignabilityContext assignability_context =
      context.CreateAssignabilityContext();
  EXPECT_EQ(assignability_context.IsAssignable(lhs, rhs),
            Assignability::kLimitExceeded);

  // The limit applies to each check separately.
  EXPECT_EQ(assignability_context.IsAssignable(IntType(), IntType()),
            Assignability::kAssignable);
  EXPECT_EQ(context.IsAssignable(IntType(), StringType()),
            Assignability::kNotAssignable);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));
  EXPECT_EQ(context.IsAssignable(IntType(), type_var),
            Assignability::kAssignable);
  EXPECT_THAT(context.FinalizeType(type_var).value(),
              IsTypeKind(TypeKind::kInt));
}

TEST(TypeInferenceContextTest, IsAssignableLimitExceededLeavesBindings) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type lhs = MakeNestedMapTypeVar(&arena, context, 12);
  Type rhs = MakeNestedMapTypeVar(&arena, context, 12);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  // The first parameter binds the type var before the second one exceeds the
  // limit. Nothing is bound in the context.
  EXPECT_EQ(context.IsAssignable(MapType(&arena, IntType(), lhs),
                                 MapType(&arena, type_var, rhs)),
            Assignability::kLimitExceeded);

  EXPECT_THAT(context.FullySubstitute(type_var).value(),
              IsTypeKind(TypeKind::kTypeParam));
}

TEST(TypeInferenceContextTest,
     LimitExceededLeavesAssignabilityContextUnchanged) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type lhs = MakeNestedMapTypeVar(&arena, context, 12);
  Type rhs = MakeNestedMapTypeVar(&arena, context, 12);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  {
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    // The keys are checked (binding T) before the values exceed the limit.
    EXPECT_EQ(
        assignability_context.IsAssignable(MapType(&arena, IntType(), lhs),
                                           MapType(&arena, type_var, rhs)),
        Assignability::kLimitExceeded);
    // T is free again.
    EXPECT_EQ(assignability_context.IsAssignable(StringType(), type_var),
              Assignability::kAssignable);
    assignability_context.UpdateInferredTypeAssignments();
  }

  EXPECT_THAT(context.FinalizeType(type_var).value(),
              IsTypeKind(TypeKind::kString));
}

// Returns a list type nested `depth` levels deep: depth + 1 nodes.
Type NestedListType(google::protobuf::Arena* arena, int depth, const Type& leaf) {
  Type result = leaf;
  for (int i = 0; i < depth; ++i) {
    result = ListType(arena, result);
  }
  return result;
}

// Returns a type var that is bound through a chain of `depth` type vars, each
// bound to a list of the next one. Fully substituted, it is
// `NestedListType(depth, <free type var>)`.
Type MakeNestedListTypeVar(google::protobuf::Arena* arena, TypeInferenceContext& context,
                           int depth) {
  Type head = context.InstantiateTypeParams(TypeParamType("T"));
  Type type_var = head;
  for (int i = 0; i < depth; ++i) {
    Type next = context.InstantiateTypeParams(TypeParamType("T"));
    ABSL_CHECK(context.IsAssignable(ListType(arena, next), type_var) ==
               Assignability::kAssignable);
    type_var = next;
  }
  return head;
}

// A check is abandoned when the types involved are nested more deeply than a
// type within the type complexity limit can be, however few nodes it visits.
TEST(TypeInferenceContextTest, IsAssignableNestingLimitExceeded) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type nested = MakeNestedListTypeVar(&arena, context, 200);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  EXPECT_EQ(context.IsAssignable(nested, type_var),
            Assignability::kLimitExceeded);

  TypeInferenceContext::AssignabilityContext assignability_context =
      context.CreateAssignabilityContext();
  EXPECT_EQ(assignability_context.IsAssignable(nested, type_var),
            Assignability::kLimitExceeded);
  // The limit applies to each check separately.
  EXPECT_EQ(assignability_context.IsAssignable(IntType(), type_var),
            Assignability::kAssignable);
}

TEST(TypeInferenceContextTest, VeryDeeplyNestedTypeVarsExceedLimit) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());
  Type lhs = MakeNestedListTypeVar(&arena, context, 50000);
  Type rhs = MakeNestedListTypeVar(&arena, context, 50000);
  Type type_var = context.InstantiateTypeParams(TypeParamType("T"));

  EXPECT_EQ(context.IsAssignable(lhs, type_var), Assignability::kLimitExceeded);
  EXPECT_EQ(context.IsAssignable(lhs, rhs), Assignability::kLimitExceeded);
  EXPECT_TRUE(context.ResolveOverload(decl, {lhs, rhs}, false).limit_exceeded);
  EXPECT_EQ(context.FinalizeType(lhs), std::nullopt);
  EXPECT_EQ(context.Generalize(lhs), std::nullopt);
}

// Types within the type complexity limit can be joined, however deeply they are
// nested and whichever parts of them have to be widened.
TEST(TypeInferenceContextTest, JoinOfTypesAtComplexityLimit) {
  google::protobuf::Arena arena;
  // The most deeply nested type with 64 nodes.
  auto deep = [&arena](const Type& leaf) {
    return NestedListType(&arena, 63, leaf);
  };
  // NestedMapType(5, ...) has 63 nodes; with the list, 64.
  auto wide = [&arena](const Type& leaf) {
    return ListType(&arena, NestedMapType(&arena, 5, leaf));
  };
  auto wide_type_of = [&arena](const Type& type) {
    return NestedMapType(&arena, 4, TypeType(&arena, type));
  };

  struct TestCase {
    std::vector<Type> elements;
    Type expected;
  };
  std::vector<TestCase> test_cases = {
      {{deep(IntType()), deep(DynType())}, deep(DynType())},
      {{deep(IntWrapperType()), deep(IntType())}, deep(IntWrapperType())},
      {{deep(NullType()), deep(IntWrapperType())}, deep(IntWrapperType())},
      {{wide(IntType()), wide(DynType())}, wide(DynType())},
      {{wide(DynType()), wide(IntType())}, wide(DynType())},
      {{wide(IntType()), wide(IntWrapperType()), wide(NullType())},
       wide(IntWrapperType())},
      {{wide(NullType()), wide(IntWrapperType()), wide(IntType())},
       wide(IntWrapperType())},
      {{wide_type_of(IntType()), wide_type_of(UintType())},
       wide_type_of(DynType())},
  };
  for (const TestCase& test_case : test_cases) {
    TypeInferenceContext context(&arena);
    Type elem_type = context.InstantiateTypeParams(TypeParamType("E"));
    TypeInferenceContext::AssignabilityContext assignability_context =
        context.CreateAssignabilityContext();
    for (const Type& element : test_case.elements) {
      ASSERT_EQ(assignability_context.IsAssignable(element, elem_type),
                Assignability::kAssignable);
    }
    assignability_context.UpdateInferredTypeAssignments();

    std::optional<Type> finalized = context.FinalizeType(elem_type);
    ASSERT_TRUE(finalized.has_value());
    EXPECT_EQ(FormatTypeName(*finalized), FormatTypeName(test_case.expected));
  }
}

// As above, for the most deeply nested type, where each level is a `type`
// known only through a type var that was bound by an earlier check in the same
// context.
TEST(TypeInferenceContextTest,
     JoinOfMostDeeplyNestedTypeVarsAtComplexityLimit) {
  constexpr int kDepth = 63;
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  TypeInferenceContext::AssignabilityContext assignability_context =
      context.CreateAssignabilityContext();
  // Returns a type var that is `type` nested kDepth levels deep, with `leaf`
  // innermost.
  auto make_nested_type_var = [&](const Type& leaf) {
    Type head = context.InstantiateTypeParams(TypeParamType("T"));
    Type type_var = head;
    for (int i = 0; i < kDepth; ++i) {
      Type next = context.InstantiateTypeParams(TypeParamType("T"));
      ABSL_CHECK(assignability_context.IsAssignable(TypeType(&arena, next),
                                                    type_var) ==
                 Assignability::kAssignable);
      type_var = next;
    }
    ABSL_CHECK(assignability_context.IsAssignable(leaf, type_var) ==
               Assignability::kAssignable);
    return head;
  };
  Type lhs = make_nested_type_var(IntType());
  Type rhs = make_nested_type_var(IntWrapperType());

  EXPECT_EQ(assignability_context.IsAssignable(lhs, rhs),
            Assignability::kAssignable);
  assignability_context.UpdateInferredTypeAssignments();

  std::optional<Type> finalized = context.FinalizeType(rhs);
  ASSERT_TRUE(finalized.has_value());
  Type innermost = *finalized;
  for (int i = 0; i < kDepth; ++i) {
    ASSERT_TRUE(innermost.IsType());
    innermost = innermost.GetType().GetType();
  }
  EXPECT_THAT(innermost, IsTypeKind(TypeKind::kIntWrapper));
}

// Types within the type complexity limit can be joined if they are only known
// through type var bindings.
TEST(TypeInferenceContextTest, JoinOfTypeVarsAtComplexityLimit) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  ASSERT_OK_AND_ASSIGN(FunctionDecl decl, MakeSameTypeDecl());
  // 63 nodes each when fully substituted.
  Type lhs = MakeNestedMapTypeVar(&arena, context, 5);
  Type rhs = MakeNestedMapTypeVar(&arena, context, 5);

  TypeInferenceContext::OverloadResolutionResult result =
      context.ResolveOverload(decl, {lhs, rhs}, false);

  EXPECT_FALSE(result.limit_exceeded);
  ASSERT_TRUE(result.resolution.has_value());
  EXPECT_EQ(FormatTypeName(
                context.FinalizeType(result.resolution->result_type).value()),
            FormatTypeName(NestedMapType(&arena, 5, DynType())));
}

// Binding the type params of a type to dyn walks the whole type. A type over
// the type complexity limit abandons the check.
TEST(TypeInferenceContextTest, DynAssignmentToTypeOverComplexityLimit) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena,
                               /*enable_legacy_null_assignment=*/true,
                               /*max_type_complexity=*/4);
  Type within_limit = context.InstantiateTypeParams(TypeParamType("T"));
  Type over_limit = context.InstantiateTypeParams(TypeParamType("T"));

  // 4 nodes.
  EXPECT_EQ(
      context.IsAssignable(DynType(), NestedListType(&arena, 3, within_limit)),
      Assignability::kAssignable);
  EXPECT_THAT(context.FinalizeType(within_limit).value(),
              IsTypeKind(TypeKind::kDyn));
  // 5 nodes. The type param is left unbound.
  EXPECT_EQ(
      context.IsAssignable(DynType(), NestedListType(&arena, 4, over_limit)),
      Assignability::kLimitExceeded);
  EXPECT_THAT(context.FullySubstitute(over_limit).value(),
              IsTypeKind(TypeKind::kTypeParam));
}

// Checking that a `type(...)` is concrete walks the whole type. A type over
// the type complexity limit abandons the check.
TEST(TypeInferenceContextTest, TypeOfTypeOverComplexityLimit) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena,
                               /*enable_legacy_null_assignment=*/true,
                               /*max_type_complexity=*/4);

  // Concrete type values are interchangeable. 4 nodes each.
  EXPECT_EQ(context.IsAssignable(
                TypeType(&arena, NestedListType(&arena, 2, IntType())),
                TypeType(&arena, NestedListType(&arena, 2, StringType()))),
            Assignability::kAssignable);
  // 5 nodes each.
  EXPECT_EQ(context.IsAssignable(
                TypeType(&arena, NestedListType(&arena, 3, IntType())),
                TypeType(&arena, NestedListType(&arena, 3, StringType()))),
            Assignability::kLimitExceeded);
}

// Matching a later overload can bind a type param in the result of an earlier
// one, pushing that earlier result over the type complexity limit.
TEST(TypeInferenceContextTest,
     ResolveOverloadEarlierResultOverComplexityLimit) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena,
                               /*enable_legacy_null_assignment=*/true,
                               /*max_type_complexity=*/4);
  // 4 nodes.
  Type list_of_int = NestedListType(&arena, 3, IntType());
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl(
          "f",
          MakeOverloadDecl("f_generic", ListType(&arena, TypeParamType("A")),
                           TypeParamType("A"), DynType()),
          MakeOverloadDecl("f_specific", IntType(), list_of_int, IntType())));
  Type arg = context.InstantiateTypeParams(TypeParamType("X"));

  // The first overload matches with result list(X) (2 nodes). The second binds
  // X to list_of_int (4 nodes) with result int (1 node); updating the first
  // overload's result produces 5 nodes.
  TypeInferenceContext::OverloadResolutionResult result =
      context.ResolveOverload(decl, {arg, DynType()}, /*is_receiver=*/false);
  EXPECT_TRUE(result.limit_exceeded);
  EXPECT_EQ(result.resolution, std::nullopt);
}

TEST(TypeInferenceContextTest, InstantiateTypeParamsDeeplyNestedType) {
  constexpr int kDepth = 100000;
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  Type type = TypeParamType("T");
  for (int i = 0; i < kDepth; ++i) {
    type = ListType(&arena, type);
  }

  Type instantiated = context.InstantiateTypeParams(type);

  for (int i = 0; i < kDepth; ++i) {
    ASSERT_TRUE(instantiated.IsList());
    instantiated = instantiated.GetList().GetElement();
  }
  EXPECT_THAT(instantiated, IsTypeKind(TypeKind::kTypeParam));
}

TEST(TypeInferenceContextTest, SubstitutionNormalizesEnumsToInt) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);
  const google::protobuf::EnumDescriptor* enum_desc =
      cel::internal::GetSharedTestingDescriptorPool()->FindEnumTypeByName(
          "cel.expr.conformance.proto3.TestAllTypes.NestedEnum");
  ASSERT_NE(enum_desc, nullptr);
  Type enum_type = EnumType(enum_desc);

  for (const auto& [input, matcher] :
       std::vector<std::pair<Type, testing::Matcher<Type>>>{
           {enum_type, IsTypeKind(TypeKind::kInt)},
           {ListType(&arena, enum_type),
            IsListType(IsTypeKind(TypeKind::kInt))},
           {MapType(&arena, StringType(), enum_type),
            IsMapType(IsTypeKind(TypeKind::kString),
                      IsTypeKind(TypeKind::kInt))},
           {TypeType(&arena, enum_type),
            IsTypeType(IsTypeKind(TypeKind::kInt))},
       }) {
    EXPECT_THAT(context.FullySubstitute(input).value(), matcher);
    EXPECT_THAT(context.FinalizeType(input).value(), matcher);
    EXPECT_THAT(context.Generalize(input).value(), matcher);
    EXPECT_THAT(context.GeneralizeWithCanonicalNames(input).value(), matcher);
  }

  Type opt_enum = OptionalType(&arena, enum_type);
  for (const Type& result : {
           context.FullySubstitute(opt_enum).value(),
           context.FinalizeType(opt_enum).value(),
           context.Generalize(opt_enum).value(),
           context.GeneralizeWithCanonicalNames(opt_enum).value(),
       }) {
    ASSERT_THAT(result, IsTypeKind(TypeKind::kOpaque));
    EXPECT_EQ(result.GetOpaque().name(), "optional_type");
    EXPECT_THAT(result.GetOpaque().GetParameters(),
                ElementsAre(IsTypeKind(TypeKind::kInt)));
  }

  // Free type parameters are preserved alongside normalized enums.
  Type free_var = context.InstantiateTypeParams(TypeParamType("K"));
  Type map_with_var = MapType(&arena, free_var, enum_type);
  EXPECT_THAT(context.FullySubstitute(map_with_var).value(),
              IsMapType(IsTypeParam("T%1"), IsTypeKind(TypeKind::kInt)));
  EXPECT_THAT(
      context.FinalizeType(map_with_var).value(),
      IsMapType(IsTypeKind(TypeKind::kDyn), IsTypeKind(TypeKind::kInt)));
  EXPECT_THAT(context.Generalize(map_with_var).value(),
              IsMapType(IsTypeParam("%G1"), IsTypeKind(TypeKind::kInt)));
  EXPECT_THAT(context.GeneralizeWithCanonicalNames(map_with_var).value(),
              IsMapType(IsTypeParam("T1"), IsTypeKind(TypeKind::kInt)));
}

TEST(TypeInferenceContextTest, EnumTypesBehaveIdenticallyToInt) {
  google::protobuf::Arena arena;
  const google::protobuf::EnumDescriptor* nested_enum_desc =
      cel::internal::GetSharedTestingDescriptorPool()->FindEnumTypeByName(
          "cel.expr.conformance.proto3.TestAllTypes.NestedEnum");
  const google::protobuf::EnumDescriptor* global_enum_desc =
      cel::internal::GetSharedTestingDescriptorPool()->FindEnumTypeByName(
          "cel.expr.conformance.proto3.GlobalEnum");
  ASSERT_NE(nested_enum_desc, nullptr);
  ASSERT_NE(global_enum_desc, nullptr);
  Type nested_enum = EnumType(nested_enum_desc);
  Type global_enum = EnumType(global_enum_desc);

  // Distinct enums and int are mutually assignable and finalize to int.
  {
    TypeInferenceContext context(&arena);
    EXPECT_EQ(context.IsAssignable(nested_enum, global_enum),
              Assignability::kAssignable);
    EXPECT_EQ(context.IsAssignable(global_enum, nested_enum),
              Assignability::kAssignable);
    EXPECT_EQ(context.IsAssignable(ListType(&arena, nested_enum),
                                   ListType(&arena, global_enum)),
              Assignability::kAssignable);

    Type type_var = context.InstantiateTypeParams(TypeParamType("T"));
    ASSERT_EQ(context.IsAssignable(ListType(&arena, nested_enum), type_var),
              Assignability::kAssignable);
    EXPECT_EQ(context.IsAssignable(ListType(&arena, global_enum), type_var),
              Assignability::kAssignable);
    std::optional<Type> finalized = context.FinalizeType(type_var);
    ASSERT_TRUE(finalized.has_value());
    EXPECT_THAT(*finalized, IsListType(IsTypeKind(TypeKind::kInt)));
  }

  // Widening with wrapper(int) succeeds in either order at any depth and
  // resolves to wrapper(int).
  EXPECT_EQ(JoinedTypeName(nested_enum, IntWrapperType()), "wrapper(int)");
  EXPECT_EQ(JoinedTypeName(IntWrapperType(), nested_enum), "wrapper(int)");
  EXPECT_EQ(JoinedTypeName(ListType(&arena, nested_enum),
                           ListType(&arena, IntWrapperType())),
            "list(wrapper(int))");
  EXPECT_EQ(JoinedTypeName(ListType(&arena, IntWrapperType()),
                           ListType(&arena, nested_enum)),
            "list(wrapper(int))");
  EXPECT_EQ(JoinedTypeName(MapType(&arena, StringType(), nested_enum),
                           MapType(&arena, StringType(), IntWrapperType())),
            "map(string, wrapper(int))");
  EXPECT_EQ(JoinedTypeName(MapType(&arena, StringType(), IntWrapperType()),
                           MapType(&arena, StringType(), nested_enum)),
            "map(string, wrapper(int))");
  EXPECT_EQ(JoinedTypeName(TypeType(&arena, nested_enum),
                           TypeType(&arena, IntWrapperType())),
            "type(wrapper(int))");
  EXPECT_EQ(JoinedTypeName(TypeType(&arena, IntWrapperType()),
                           TypeType(&arena, nested_enum)),
            "type(wrapper(int))");
  EXPECT_EQ(JoinedTypeName(OptionalType(&arena, nested_enum),
                           OptionalType(&arena, IntWrapperType())),
            "optional_type(wrapper(int))");
  EXPECT_EQ(JoinedTypeName(OptionalType(&arena, IntWrapperType()),
                           OptionalType(&arena, nested_enum)),
            "optional_type(wrapper(int))");
  EXPECT_EQ(JoinedTypeName(nested_enum, global_enum), "int");
  EXPECT_EQ(JoinedTypeName(ListType(&arena, nested_enum),
                           ListType(&arena, global_enum)),
            "list(int)");

  // Overload resolution treats enum overloads and int overloads as equivalent.
  {
    TypeInferenceContext context(&arena);
    ASSERT_OK_AND_ASSIGN(
        FunctionDecl decl,
        MakeFunctionDecl(
            "f",
            MakeOverloadDecl("f_nested", ListType(&arena, nested_enum),
                             IntType()),
            MakeOverloadDecl("f_global", ListType(&arena, global_enum),
                             StringType())));
    TypeInferenceContext::OverloadResolutionResult result =
        context.ResolveOverload(decl, {DynType()}, /*is_receiver=*/false);
    ASSERT_TRUE(result.resolution.has_value());
    EXPECT_THAT(result.resolution->overloads, SizeIs(2));
    EXPECT_THAT(result.resolution->result_type,
                IsListType(IsTypeKind(TypeKind::kInt)));
  }
}

TEST(TypeInferenceContextTest, TransformReusesUnchangedParameterizedTypes) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type list_int = ListType(&arena, IntType());
  Type map_str_int = MapType(&arena, StringType(), IntType());
  Type type_int = TypeType(&arena, IntType());
  Type opaque_int = OpaqueType(&arena, "foo", {IntType()});
  Type opaque_empty = OpaqueType(&arena, "bar", {});
  Type bare_type = TypeType();

  const uint64_t space_before = arena.SpaceUsed();
  for (const Type& t :
       {list_int, map_str_int, type_int, opaque_int, opaque_empty, bare_type}) {
    EXPECT_EQ(context.InstantiateTypeParams(t), t);
    EXPECT_THAT(context.FullySubstitute(t), testing::Optional(t));
    EXPECT_THAT(context.FinalizeType(t), testing::Optional(t));
  }
  EXPECT_EQ(arena.SpaceUsed(), space_before);
}

TEST(TypeInferenceContextTest,
     TransformRebuildsParentWhileReusingUnchangedSubstitutedChild) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type var1 = context.InstantiateTypeParams(TypeParamType("T1"));
  Type list_int = ListType(&arena, IntType());
  Type map_type = MapType(&arena, StringType(), var1);

  ASSERT_EQ(context.IsAssignable(list_int, var1), Assignability::kAssignable);
  std::optional<Type> substituted_map = context.FinalizeType(map_type);
  ASSERT_TRUE(substituted_map.has_value());
  EXPECT_EQ(*substituted_map, MapType(&arena, StringType(), list_int));

  TypeInferenceContext nested_context(&arena);
  Type outer_var = nested_context.InstantiateTypeParams(TypeParamType("A"));
  Type inner_var = nested_context.InstantiateTypeParams(TypeParamType("B"));
  Type mid_list = ListType(&arena, inner_var);
  ASSERT_EQ(nested_context.IsAssignable(mid_list, outer_var),
            Assignability::kAssignable);
  ASSERT_EQ(nested_context.IsAssignable(IntType(), inner_var),
            Assignability::kAssignable);
  EXPECT_THAT(nested_context.FinalizeType(ListType(&arena, outer_var)),
              testing::Optional(ListType(&arena, list_int)));
}

TEST(TypeInferenceContextTest, ComplexityLimitEnforcedOnScalarRoot) {
  google::protobuf::Arena arena;
  {
    TypeInferenceContext context(&arena, /*enable_legacy_null_assignment=*/true,
                                 /*max_type_complexity=*/0);
    EXPECT_EQ(context.FinalizeType(IntType()), std::nullopt);
  }
  {
    TypeInferenceContext context(&arena, /*enable_legacy_null_assignment=*/true,
                                 /*max_type_complexity=*/1);
    EXPECT_THAT(context.FinalizeType(IntType()),
                testing::Optional(IsTypeKind(TypeKind::kInt)));
    EXPECT_EQ(context.FinalizeType(ListType(&arena, IntType())), std::nullopt);
  }
}

TEST(TypeInferenceContextTest, GeneralizePreservesEnvironmentVars) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  Type env_var = context.InstantiateTypeParams(TypeParamType("E"));
  Type list_env_var = ListType(&arena, env_var);
  const uint64_t space_before = arena.SpaceUsed();
  EXPECT_THAT(context.Generalize(list_env_var, {env_var}),
              testing::Optional(list_env_var));
  EXPECT_EQ(arena.SpaceUsed(), space_before);

  Type var1 = context.InstantiateTypeParams(TypeParamType("T"));
  ASSERT_EQ(context.IsAssignable(var1, env_var), Assignability::kAssignable);
  ASSERT_THAT(context.FullySubstitute(var1, /*free_to_dyn=*/false),
              testing::Optional(env_var));
  EXPECT_THAT(context.Generalize(ListType(&arena, var1), {env_var}),
              testing::Optional(list_env_var));
}

TEST(TypeInferenceContextTest, ResolveOverloadInstantiatesLazilyOnMatch) {
  google::protobuf::Arena arena;
  TypeInferenceContext context(&arena);

  // First overload mismatches on arg 0 so its parameterized arg 1 and result
  // should not allocate on the arena. Second overload has a parameterized
  // result with no arguments and must mint a fresh type var on match.
  ASSERT_OK_AND_ASSIGN(
      FunctionDecl decl,
      MakeFunctionDecl(
          "f",
          MakeOverloadDecl("f_pair", ListType(&arena, TypeParamType("A")),
                           StringType(), ListType(&arena, TypeParamType("A"))),
          MakeOverloadDecl("f_empty",
                           OptionalType(&arena, TypeParamType("V")))));

  Type list_int = ListType(&arena, IntType());
  const uint64_t space_before = arena.SpaceUsed();
  TypeInferenceContext::OverloadResolutionResult no_match =
      context.ResolveOverload(decl, {IntType(), list_int}, false);
  EXPECT_FALSE(no_match.resolution.has_value());
  EXPECT_EQ(arena.SpaceUsed(), space_before);

  ASSERT_OK_AND_ASSIGN(
      FunctionDecl zero_arg_decl,
      MakeFunctionDecl(
          "none", MakeOverloadDecl("none_v",
                                   OptionalType(&arena, TypeParamType("V")))));
  TypeInferenceContext::OverloadResolutionResult r1 =
      context.ResolveOverload(zero_arg_decl, {}, false);
  TypeInferenceContext::OverloadResolutionResult r2 =
      context.ResolveOverload(zero_arg_decl, {}, false);
  ASSERT_TRUE(r1.resolution.has_value());
  ASSERT_TRUE(r2.resolution.has_value());
  ASSERT_TRUE(r1.resolution->result_type.IsOptional());
  ASSERT_TRUE(r2.resolution->result_type.IsOptional());
  EXPECT_NE(r1.resolution->result_type.GetOptional().GetParameter(),
            r2.resolution->result_type.GetOptional().GetParameter());
}

}  // namespace
}  // namespace cel::checker_internal
