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

#include "common/type_spec_resolver.h"

#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "absl/base/no_destructor.h"
#include "absl/base/nullability.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "common/ast.h"
#include "common/type.h"
#include "common/type_introspector.h"
#include "common/type_kind.h"
#include "internal/testing.h"
#include "internal/testing_descriptor_pool.h"
#include "google/protobuf/arena.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::cel::internal::GetTestingDescriptorPool;
using ::testing::HasSubstr;
using ::testing::SizeIs;
using ::testing::TestWithParam;

google::protobuf::Arena* GetTestArena() {
  static absl::NoDestructor<google::protobuf::Arena> arena;
  return &*arena;
}

TEST(TypeSpecResolverTest, NullTypeSpec) {
  TypeSpec spec(NullTypeSpec{});
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsNull());
}

TEST(TypeSpecResolverTest, DynTypeSpec) {
  TypeSpec spec(DynTypeSpec{});
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsDyn());
}

using ConversionTest = testing::TestWithParam<std::tuple<TypeSpec, TypeKind>>;

TEST_P(ConversionTest, TestTypeSpecConversion) {
  ASSERT_OK_AND_ASSIGN(
      auto t,
      ConvertTypeSpecToType(std::get<0>(GetParam()),
                            *GetTestingDescriptorPool(), GetTestArena()));
  EXPECT_EQ(t.kind(), std::get<1>(GetParam()));
  EXPECT_THAT(ConvertTypeToTypeSpec(t), IsOkAndHolds(std::get<0>(GetParam())));
}

INSTANTIATE_TEST_SUITE_P(
    TypeSpecResolverTest, ConversionTest,
    testing::Values(
        std::make_tuple(TypeSpec(PrimitiveType::kBool), TypeKind::kBool),
        std::make_tuple(TypeSpec(PrimitiveType::kInt64), TypeKind::kInt),
        std::make_tuple(TypeSpec(PrimitiveType::kUint64), TypeKind::kUint),
        std::make_tuple(TypeSpec(PrimitiveType::kDouble), TypeKind::kDouble),
        std::make_tuple(TypeSpec(PrimitiveType::kString), TypeKind::kString),
        std::make_tuple(TypeSpec(PrimitiveType::kBytes), TypeKind::kBytes),
        std::make_tuple(TypeSpec(WellKnownTypeSpec::kAny), TypeKind::kAny),
        std::make_tuple(TypeSpec(WellKnownTypeSpec::kTimestamp),
                        TypeKind::kTimestamp),
        std::make_tuple(TypeSpec(WellKnownTypeSpec::kDuration),
                        TypeKind::kDuration),
        std::make_tuple(TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kBool)),
                        TypeKind::kBoolWrapper),
        std::make_tuple(TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kInt64)),
                        TypeKind::kIntWrapper),
        std::make_tuple(TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kUint64)),
                        TypeKind::kUintWrapper),
        std::make_tuple(TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kDouble)),
                        TypeKind::kDoubleWrapper),
        std::make_tuple(TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kString)),
                        TypeKind::kStringWrapper),
        std::make_tuple(TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kBytes)),
                        TypeKind::kBytesWrapper)));

TEST(TypeSpecResolverTest, ListTypeConversion) {
  auto elem = std::make_unique<TypeSpec>(PrimitiveType::kInt64);
  TypeSpec spec(ListTypeSpec(std::move(elem)));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsList());
  EXPECT_TRUE(t->GetList().element().IsInt());
  ASSERT_OK_AND_ASSIGN(auto spec2, ConvertTypeToTypeSpec(*t));
  EXPECT_EQ(spec2, spec);
}

TEST(TypeSpecResolverTest, MapTypeConversion) {
  auto key = std::make_unique<TypeSpec>(PrimitiveType::kString);
  auto val = std::make_unique<TypeSpec>(PrimitiveType::kBytes);
  TypeSpec spec(MapTypeSpec(std::move(key), std::move(val)));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsMap());
  EXPECT_TRUE(t->GetMap().key().IsString());
  EXPECT_TRUE(t->GetMap().value().IsBytes());
  ASSERT_OK_AND_ASSIGN(auto spec2, ConvertTypeToTypeSpec(*t));
  EXPECT_EQ(spec2, spec);
}

TEST(TypeSpecResolverTest, FunctionTypeConversion) {
  auto result = std::make_unique<TypeSpec>(PrimitiveType::kBool);
  std::vector<TypeSpec> args;
  args.push_back(TypeSpec(PrimitiveType::kString));
  TypeSpec spec(FunctionTypeSpec(std::move(result), std::move(args)));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsFunction());
  EXPECT_EQ(t->GetFunction().args().size(), 1);
  EXPECT_TRUE(t->GetFunction().result().IsBool());
  ASSERT_OK_AND_ASSIGN(auto spec2, ConvertTypeToTypeSpec(*t));
  EXPECT_EQ(spec2, spec);
}

TEST(TypeSpecResolverTest, TypeParamConversion) {
  TypeSpec spec(ParamTypeSpec("T"));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsTypeParam());
  EXPECT_EQ(t->GetTypeParam().name(), "T");
  ASSERT_OK_AND_ASSIGN(auto spec2, ConvertTypeToTypeSpec(*t));
  EXPECT_EQ(spec2, spec);
}

TEST(TypeSpecResolverTest, MessageTypeConversion) {
  TypeSpec spec(
      AbstractType("cel.expr.conformance.proto3.TestAllTypes", /*params=*/{}));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsMessage());
  EXPECT_EQ(t->name(), "cel.expr.conformance.proto3.TestAllTypes");
  ASSERT_OK_AND_ASSIGN(auto spec2, ConvertTypeToTypeSpec(*t));
  EXPECT_EQ(
      spec2,
      TypeSpec(MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes")));
}

TEST(TypeSpecResolverTest, MessageTypeWithParamsError) {
  std::vector<TypeSpec> params;
  params.push_back(TypeSpec(PrimitiveType::kInt64));
  TypeSpec spec(AbstractType("cel.expr.conformance.proto3.TestAllTypes",
                             std::move(params)));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  EXPECT_THAT(t, StatusIs(absl::StatusCode::kInvalidArgument,
                          HasSubstr("cannot have type parameters")));
}

TEST(TypeSpecResolverTest, UnresolvedAbstractTypeFallbackToOpaque) {
  std::vector<TypeSpec> params;
  params.push_back(TypeSpec(PrimitiveType::kInt64));
  TypeSpec spec(AbstractType("my.custom.OpaqueType", std::move(params)));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsOpaque());
  EXPECT_EQ(t->name(), "my.custom.OpaqueType");
  EXPECT_EQ(t->GetParameters().size(), 1);
  EXPECT_TRUE(t->GetParameters()[0].IsInt());
  ASSERT_OK_AND_ASSIGN(auto spec2, ConvertTypeToTypeSpec(*t));
  EXPECT_EQ(spec2, spec);
}

TEST(TypeSpecResolverTest, OptionalType) {
  std::vector<TypeSpec> params;
  params.push_back(TypeSpec(PrimitiveType::kInt64));
  TypeSpec spec(AbstractType("optional_type", std::move(params)));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsOpaque());
  EXPECT_EQ(t->name(), "optional_type");
  EXPECT_EQ(t->GetParameters().size(), 1);
  EXPECT_TRUE(t->GetParameters()[0].IsInt());
  EXPECT_TRUE(t->IsOptional());
  ASSERT_OK_AND_ASSIGN(auto spec2, ConvertTypeToTypeSpec(*t));
  EXPECT_EQ(spec2, spec);
}

TEST(TypeSpecResolverTest, TypeTypeConversion) {
  auto nested = std::make_unique<TypeSpec>(PrimitiveType::kInt64);
  TypeSpec spec(std::move(nested));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsType());
  EXPECT_TRUE(t->GetType().GetType().IsInt());
  ASSERT_OK_AND_ASSIGN(auto spec2, ConvertTypeToTypeSpec(*t));
  EXPECT_EQ(spec2, spec);
}

TEST(TypeSpecResolverTest, ParameterlessAndDynTypeTypeCanonicalization) {
  TypeSpec bare_spec(std::unique_ptr<TypeSpec>{});
  TypeSpec unset_spec(std::make_unique<TypeSpec>());
  TypeSpec dyn_spec(std::make_unique<TypeSpec>(DynTypeSpec()));
  TypeSpec value_spec(
      std::make_unique<TypeSpec>(AbstractType("google.protobuf.Value", {})));

  for (const TypeSpec& spec : {bare_spec, unset_spec, dyn_spec, value_spec}) {
    ASSERT_OK_AND_ASSIGN(
        Type t, ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(),
                                      GetTestArena()));
    EXPECT_TRUE(t.IsType());
    EXPECT_TRUE(t.GetType().GetParameters().empty());
    EXPECT_EQ(t, Type(TypeType()));
  }

  EXPECT_THAT(ConvertTypeToTypeSpec(Type(TypeType())), IsOkAndHolds(bare_spec));
  EXPECT_THAT(ConvertTypeToTypeSpec(Type(TypeType(GetTestArena(), DynType()))),
              IsOkAndHolds(bare_spec));

  TypeSpec nested_bare(
      std::make_unique<TypeSpec>(TypeSpec(std::unique_ptr<TypeSpec>{})));
  ASSERT_OK_AND_ASSIGN(
      Type nested_t,
      ConvertTypeSpecToType(nested_bare, *GetTestingDescriptorPool(),
                            GetTestArena()));
  EXPECT_TRUE(nested_t.IsType());
  ASSERT_THAT(nested_t.GetType().GetParameters(), SizeIs(1));
  EXPECT_TRUE(nested_t.GetType().GetParameters()[0].IsType());
  EXPECT_TRUE(
      nested_t.GetType().GetParameters()[0].GetType().GetParameters().empty());
  EXPECT_THAT(ConvertTypeToTypeSpec(nested_t), IsOkAndHolds(nested_bare));
}

TEST(TypeSpecResolverTest, ErrorTypeConversion) {
  TypeSpec spec(ErrorTypeSpec::kValue);
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsError());
  ASSERT_OK_AND_ASSIGN(auto spec2, ConvertTypeToTypeSpec(*t));
  EXPECT_EQ(spec2, spec);
}

TEST(TypeSpecResolverTest, MessageTypeSpecConversion) {
  TypeSpec spec(MessageTypeSpec("cel.expr.conformance.proto3.TestAllTypes"));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsMessage());
  EXPECT_EQ(t->name(), "cel.expr.conformance.proto3.TestAllTypes");
  ASSERT_OK_AND_ASSIGN(auto spec2, ConvertTypeToTypeSpec(*t));
  EXPECT_EQ(spec2, spec);
}

TEST(TypeSpecResolverTest, MessageTypeSpecNotFoundError) {
  TypeSpec spec(MessageTypeSpec("cel.expr.conformance.proto3.NonExistentType"));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  EXPECT_THAT(t, StatusIs(absl::StatusCode::kInvalidArgument,
                          HasSubstr("not found in descriptor pool")));
}

TEST(TypeSpecResolverTest, EnumTypeConversion) {
  TypeSpec spec(AbstractType(
      "cel.expr.conformance.proto3.TestAllTypes.NestedEnum", /*params=*/{}));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  ASSERT_THAT(t, IsOk());
  EXPECT_TRUE(t->IsEnum());
  EXPECT_EQ(t->name(), "cel.expr.conformance.proto3.TestAllTypes.NestedEnum");
  ASSERT_OK_AND_ASSIGN(auto spec2, ConvertTypeToTypeSpec(*t));
  EXPECT_EQ(spec2, spec);
}

TEST(TypeSpecResolverTest, EnumTypeWithParamsError) {
  std::vector<TypeSpec> params;
  params.push_back(TypeSpec(PrimitiveType::kInt64));
  TypeSpec spec(
      AbstractType("cel.expr.conformance.proto3.TestAllTypes.NestedEnum",
                   std::move(params)));
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  EXPECT_THAT(t, StatusIs(absl::StatusCode::kInvalidArgument,
                          HasSubstr("cannot have type parameters")));
}

TEST(TypeSpecResolverTest, WellKnownMessageTypeFiltering) {
  TypeSpec message_spec(MessageTypeSpec("google.protobuf.Timestamp"));
  ASSERT_OK_AND_ASSIGN(
      auto message_type,
      ConvertTypeSpecToType(message_spec, *GetTestingDescriptorPool(),
                            GetTestArena()));
  EXPECT_TRUE(message_type.IsTimestamp());

  TypeSpec abstract_spec(
      AbstractType("google.protobuf.Duration", /*params=*/{}));
  ASSERT_OK_AND_ASSIGN(
      auto abstract_type,
      ConvertTypeSpecToType(abstract_spec, *GetTestingDescriptorPool(),
                            GetTestArena()));
  EXPECT_TRUE(abstract_type.IsDuration());

  std::vector<TypeSpec> params;
  params.push_back(TypeSpec(PrimitiveType::kInt64));
  TypeSpec abstract_with_params(
      AbstractType("google.protobuf.Timestamp", std::move(params)));
  EXPECT_THAT(
      ConvertTypeSpecToType(abstract_with_params, *GetTestingDescriptorPool(),
                            GetTestArena()),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("cannot have type parameters")));
}

TEST(TypeSpecResolverTest, WellKnownTypeIntrospector) {
  WellKnownTypeIntrospector introspector;

  TypeSpec message_spec(MessageTypeSpec("google.protobuf.Timestamp"));
  ASSERT_OK_AND_ASSIGN(
      auto message_type,
      ConvertTypeSpecToType(message_spec, introspector, GetTestArena()));
  EXPECT_TRUE(message_type.IsTimestamp());

  TypeSpec abstract_spec(
      AbstractType("google.protobuf.Duration", /*params=*/{}));
  ASSERT_OK_AND_ASSIGN(
      auto abstract_type,
      ConvertTypeSpecToType(abstract_spec, introspector, GetTestArena()));
  EXPECT_TRUE(abstract_type.IsDuration());

  TypeSpec primitive_spec(PrimitiveType::kInt64);
  ASSERT_OK_AND_ASSIGN(
      auto primitive_type,
      ConvertTypeSpecToType(primitive_spec, introspector, GetTestArena()));
  EXPECT_TRUE(primitive_type.IsInt());

  TypeSpec custom_spec(MessageTypeSpec("custom.UnknownMessage"));
  EXPECT_THAT(
      ConvertTypeSpecToType(custom_spec, introspector, GetTestArena()),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Message type 'custom.UnknownMessage' not found")));
}

// Serves the opaque types `foo.Baz<~K,string>` (also under alias
// `foo.BazAlias`) and `foo.Unparameterized`, and list type `custom.IntList`.
class OpaqueTypeIntrospector : public TypeIntrospector {
 private:
  absl::StatusOr<std::optional<Type>> FindTypeImpl(
      absl::string_view name) const override {
    if (name == "foo.Baz" || name == "foo.BazAlias") {
      return Type(OpaqueType(GetTestArena(), "foo.Baz",
                             {Type(TypeParamType("K")), Type(StringType())}));
    }
    if (name == "foo.Unparameterized") {
      return Type(OpaqueType(GetTestArena(), "foo.Unparameterized", {}));
    }
    if (name == "custom.IntList") {
      return Type(ListType(GetTestArena(), IntType()));
    }
    return std::nullopt;
  }
};

// Serves `foo.Unparameterized` as `int` (to test precedence when chained after
// `OpaqueTypeIntrospector`), `bar.Custom` as an opaque type, and `bar.Error`
// as an internal error.
class SecondaryOpaqueTypeIntrospector : public TypeIntrospector {
 private:
  absl::StatusOr<std::optional<Type>> FindTypeImpl(
      absl::string_view name) const override {
    if (name == "foo.Unparameterized") {
      return Type(IntType());
    }
    if (name == "bar.Custom") {
      return Type(OpaqueType(GetTestArena(), "bar.Custom", {}));
    }
    if (name == "bar.Error") {
      return absl::InternalError("secondary error");
    }
    return std::nullopt;
  }
};

TEST(TypeSpecResolverTest, ResolvedOpaqueTypeWithoutParams) {
  OpaqueTypeIntrospector introspector;
  TypeSpec spec(AbstractType("foo.Baz", /*params=*/{}));
  ASSERT_OK_AND_ASSIGN(
      Type t, ConvertTypeSpecToType(spec, introspector, GetTestArena()));
  ASSERT_TRUE(t.IsOpaque());
  EXPECT_EQ(t.name(), "foo.Baz");
  ASSERT_THAT(t.GetParameters(), SizeIs(2));
  ASSERT_TRUE(t.GetParameters()[0].IsTypeParam());
  EXPECT_EQ(t.GetParameters()[0].GetTypeParam().name(), "K");
  EXPECT_TRUE(t.GetParameters()[1].IsString());
}

TEST(TypeSpecResolverTest, ResolvedOpaqueTypeKeepsUseSiteParams) {
  OpaqueTypeIntrospector introspector;
  TypeSpec spec(AbstractType("foo.Baz", {TypeSpec(PrimitiveType::kInt64),
                                         TypeSpec(PrimitiveType::kBytes)}));
  ASSERT_OK_AND_ASSIGN(
      Type t, ConvertTypeSpecToType(spec, introspector, GetTestArena()));
  ASSERT_TRUE(t.IsOpaque());
  EXPECT_EQ(t.name(), "foo.Baz");
  ASSERT_THAT(t.GetParameters(), SizeIs(2));
  EXPECT_TRUE(t.GetParameters()[0].IsInt());
  EXPECT_TRUE(t.GetParameters()[1].IsBytes());
}

TEST(TypeSpecResolverTest, ResolvedOpaqueTypeUsesCanonicalName) {
  OpaqueTypeIntrospector introspector;
  TypeSpec spec(AbstractType(
      "foo.BazAlias",
      {TypeSpec(PrimitiveType::kInt64), TypeSpec(PrimitiveType::kBytes)}));
  ASSERT_OK_AND_ASSIGN(
      Type t, ConvertTypeSpecToType(spec, introspector, GetTestArena()));
  ASSERT_TRUE(t.IsOpaque());
  EXPECT_EQ(t.name(), "foo.Baz");
  ASSERT_THAT(t.GetParameters(), SizeIs(2));
  EXPECT_TRUE(t.GetParameters()[0].IsInt());
  EXPECT_TRUE(t.GetParameters()[1].IsBytes());
}

TEST(TypeSpecResolverTest,
     ResolvedUnparameterizedOpaqueTypeAcceptsUseSiteParams) {
  OpaqueTypeIntrospector introspector;
  TypeSpec spec(
      AbstractType("foo.Unparameterized", {TypeSpec(PrimitiveType::kInt64)}));
  ASSERT_OK_AND_ASSIGN(
      Type t, ConvertTypeSpecToType(spec, introspector, GetTestArena()));
  ASSERT_TRUE(t.IsOpaque());
  EXPECT_EQ(t.name(), "foo.Unparameterized");
  ASSERT_THAT(t.GetParameters(), SizeIs(1));
  EXPECT_TRUE(t.GetParameters()[0].IsInt());
}

TEST(TypeSpecResolverTest, ResolvedOpaqueTypeTooFewParamsError) {
  OpaqueTypeIntrospector introspector;
  EXPECT_THAT(
      ConvertTypeSpecToType(
          TypeSpec(AbstractType("foo.Baz", {TypeSpec(PrimitiveType::kInt64)})),
          introspector, GetTestArena()),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Type 'foo.Baz' expects 2 type parameter(s), got 1")));
}

TEST(TypeSpecResolverTest, ResolvedOpaqueTypeTooManyParamsError) {
  OpaqueTypeIntrospector introspector;
  EXPECT_THAT(
      ConvertTypeSpecToType(
          TypeSpec(AbstractType("foo.Baz", {TypeSpec(PrimitiveType::kInt64),
                                            TypeSpec(PrimitiveType::kString),
                                            TypeSpec(PrimitiveType::kBool)})),
          introspector, GetTestArena()),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Type 'foo.Baz' expects 2 type parameter(s), got 3")));
}

TEST(TypeSpecResolverTest, ResolvedListTypeWithParamsError) {
  OpaqueTypeIntrospector introspector;
  EXPECT_THAT(
      ConvertTypeSpecToType(
          TypeSpec(AbstractType("custom.IntList",
                                {TypeSpec(PrimitiveType::kString)})),
          introspector, GetTestArena()),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Type 'custom.IntList' cannot have type parameters")));
}

TEST(TypeSpecResolverTest, ResolvedWellKnownTypeWithParamsError) {
  OpaqueTypeIntrospector introspector;
  EXPECT_THAT(
      ConvertTypeSpecToType(
          TypeSpec(AbstractType("google.protobuf.ListValue",
                                {TypeSpec(PrimitiveType::kInt64)})),
          introspector, GetTestArena()),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Type 'google.protobuf.ListValue' cannot have type "
                         "parameters")));
}

TEST(TypeSpecResolverTest, ResolvedOpaqueTypeAsMessageTypeSpec) {
  OpaqueTypeIntrospector introspector;
  TypeSpec spec(MessageTypeSpec("foo.Baz"));
  ASSERT_OK_AND_ASSIGN(
      Type t, ConvertTypeSpecToType(spec, introspector, GetTestArena()));
  ASSERT_TRUE(t.IsOpaque());
  EXPECT_THAT(t.GetParameters(), SizeIs(2));
}

TEST(TypeSpecResolverTest, ResolveNamedTypePrefersWellKnownTypes) {
  OpaqueTypeIntrospector introspector;
  ASSERT_OK_AND_ASSIGN(
      std::optional<Type> type,
      ResolveNamedType("google.protobuf.Struct", {&introspector}));
  ASSERT_TRUE(type.has_value());
  EXPECT_TRUE(type->IsMap());
}

TEST(TypeSpecResolverTest, ResolveNamedTypeFallsBackToIntrospector) {
  OpaqueTypeIntrospector introspector;
  ASSERT_OK_AND_ASSIGN(std::optional<Type> type,
                       ResolveNamedType("foo.BazAlias", {&introspector}));
  ASSERT_TRUE(type.has_value());
  ASSERT_TRUE(type->IsOpaque());
  EXPECT_EQ(type->name(), "foo.Baz");
}

TEST(TypeSpecResolverTest, ResolveNamedTypeNotFound) {
  OpaqueTypeIntrospector introspector;
  EXPECT_THAT(ResolveNamedType("foo.Unknown", {&introspector}),
              IsOkAndHolds(std::nullopt));
}

TEST(TypeSpecResolverTest, ResolveNamedTypeSpanPrecedenceAndFallback) {
  OpaqueTypeIntrospector first;
  SecondaryOpaqueTypeIntrospector second;
  const std::vector<const TypeIntrospector* absl_nonnull> introspectors = {
      &first, &second};

  ASSERT_OK_AND_ASSIGN(
      std::optional<Type> well_known,
      ResolveNamedType("google.protobuf.Struct", introspectors));
  ASSERT_TRUE(well_known.has_value());
  EXPECT_TRUE(well_known->IsMap());

  ASSERT_OK_AND_ASSIGN(std::optional<Type> shadowed,
                       ResolveNamedType("foo.Unparameterized", introspectors));
  ASSERT_TRUE(shadowed.has_value());
  EXPECT_TRUE(shadowed->IsOpaque());

  ASSERT_OK_AND_ASSIGN(std::optional<Type> fallback,
                       ResolveNamedType("bar.Custom", introspectors));
  ASSERT_TRUE(fallback.has_value());
  ASSERT_TRUE(fallback->IsOpaque());
  EXPECT_EQ(fallback->name(), "bar.Custom");

  EXPECT_THAT(ResolveNamedType("bar.Unknown", introspectors),
              IsOkAndHolds(std::nullopt));
  EXPECT_THAT(
      ResolveNamedType("bar.Error", introspectors),
      StatusIs(absl::StatusCode::kInternal, HasSubstr("secondary error")));
}

TEST(TypeSpecResolverTest, ResolveNamedTypeEmptySpan) {
  absl::Span<const TypeIntrospector* absl_nonnull const> empty;
  ASSERT_OK_AND_ASSIGN(std::optional<Type> well_known,
                       ResolveNamedType("google.protobuf.Struct", empty));
  ASSERT_TRUE(well_known.has_value());
  EXPECT_TRUE(well_known->IsMap());

  EXPECT_THAT(ResolveNamedType("foo.Unknown", empty),
              IsOkAndHolds(std::nullopt));
}

TEST(TypeSpecResolverTest, ConvertTypeSpecToTypeSpanComposite) {
  OpaqueTypeIntrospector first;
  SecondaryOpaqueTypeIntrospector second;
  const std::vector<const TypeIntrospector* absl_nonnull> introspectors = {
      &first, &second};

  // Combines `foo.BazAlias` from `first` with `bar.Custom` from `second`, and
  // verifies `foo.Unparameterized` from `first` shadows `second`.
  std::vector<TypeSpec> params;
  params.push_back(TypeSpec(AbstractType("bar.Custom", /*params=*/{})));
  params.push_back(
      TypeSpec(AbstractType("foo.Unparameterized", /*params=*/{})));
  TypeSpec spec(AbstractType("foo.BazAlias", std::move(params)));

  ASSERT_OK_AND_ASSIGN(
      Type t, ConvertTypeSpecToType(spec, introspectors, GetTestArena()));
  ASSERT_TRUE(t.IsOpaque());
  EXPECT_EQ(t.name(), "foo.Baz");
  ASSERT_THAT(t.GetParameters(), SizeIs(2));
  ASSERT_TRUE(t.GetParameters()[0].IsOpaque());
  EXPECT_EQ(t.GetParameters()[0].name(), "bar.Custom");
  ASSERT_TRUE(t.GetParameters()[1].IsOpaque());
  EXPECT_EQ(t.GetParameters()[1].name(), "foo.Unparameterized");
}

TEST(TypeSpecResolverTest, ConvertTypeSpecToTypeEmptySpan) {
  absl::Span<const TypeIntrospector* absl_nonnull const> empty;
  ASSERT_OK_AND_ASSIGN(
      Type timestamp,
      ConvertTypeSpecToType(
          TypeSpec(MessageTypeSpec("google.protobuf.Timestamp")), empty,
          GetTestArena()));
  EXPECT_TRUE(timestamp.IsTimestamp());

  ASSERT_OK_AND_ASSIGN(
      Type unknown_opaque,
      ConvertTypeSpecToType(TypeSpec(AbstractType("my.Opaque", /*params=*/{})),
                            empty, GetTestArena()));
  EXPECT_TRUE(unknown_opaque.IsOpaque());
  EXPECT_EQ(unknown_opaque.name(), "my.Opaque");
}

TEST(TypeSpecResolverTest, UnknownTypeSpecKindError) {
  TypeSpec spec;
  auto t =
      ConvertTypeSpecToType(spec, *GetTestingDescriptorPool(), GetTestArena());
  EXPECT_THAT(t, StatusIs(absl::StatusCode::kInvalidArgument,
                          HasSubstr("Unknown TypeSpec kind")));
}

}  // namespace
}  // namespace cel
