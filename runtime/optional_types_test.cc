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

#include "runtime/optional_types.h"

#include <cstdint>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "cel/expr/syntax.pb.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/types/optional.h"
#include "absl/types/span.h"
#include "common/function_descriptor.h"
#include "common/kind.h"
#include "common/value.h"
#include "common/value_testing.h"
#include "eval/public/activation.h"
#include "eval/public/builtin_func_registrar.h"
#include "eval/public/cel_expr_builder_factory.h"
#include "eval/public/cel_expression.h"
#include "eval/public/cel_options.h"
#include "eval/public/cel_value.h"
#include "extensions/protobuf/runtime_adapter.h"
#include "internal/testing.h"
#include "internal/testing_descriptor_pool.h"
#include "parser/options.h"
#include "parser/parser.h"
#include "runtime/activation.h"
#include "runtime/function.h"
#include "runtime/reference_resolver.h"
#include "runtime/runtime.h"
#include "runtime/runtime_builder.h"
#include "runtime/runtime_options.h"
#include "runtime/standard_runtime_builder_factory.h"
#include "google/protobuf/arena.h"

namespace cel::extensions {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::cel::extensions::ProtobufRuntimeAdapter;
using ::cel::test::BoolValueIs;
using ::cel::test::IntValueIs;
using ::cel::test::OptionalValueIs;
using ::cel::test::OptionalValueIsEmpty;
using ::cel::test::StringValueIs;
using ::cel::expr::ParsedExpr;
using ::google::api::expr::parser::Parse;
using ::google::api::expr::parser::ParserOptions;
using ::google::api::expr::runtime::CelValue;
using ::testing::ElementsAre;
using ::testing::HasSubstr;
using ::testing::TestWithParam;

MATCHER_P(MatchesOptionalReceiver1, name, "") {
  const FunctionDescriptor& descriptor = arg.descriptor;

  std::vector<Kind> types{Kind::kOpaque};
  return descriptor.name() == name && descriptor.receiver_style() == true &&
         descriptor.types() == types;
}

MATCHER_P2(MatchesOptionalReceiver2, name, kind, "") {
  const FunctionDescriptor& descriptor = arg.descriptor;

  std::vector<Kind> types{Kind::kOpaque, kind};
  return descriptor.name() == name && descriptor.receiver_style() == true &&
         descriptor.types() == types;
}

MATCHER_P2(MatchesOptionalSelect, kind1, kind2, "") {
  const FunctionDescriptor& descriptor = arg.descriptor;

  std::vector<Kind> types{kind1, kind2};
  return descriptor.name() == "_?._" && descriptor.receiver_style() == false &&
         descriptor.types() == types;
}

MATCHER_P2(MatchesOptionalIndex, kind1, kind2, "") {
  const FunctionDescriptor& descriptor = arg.descriptor;

  std::vector<Kind> types{kind1, kind2};
  return descriptor.name() == "_[?_]" && descriptor.receiver_style() == false &&
         descriptor.types() == types;
}

TEST(EnableOptionalTypes, HeterogeneousEqualityRequired) {
  ASSERT_OK_AND_ASSIGN(
      auto builder,
      CreateStandardRuntimeBuilder(
          internal::GetTestingDescriptorPool(),
          RuntimeOptions{.enable_qualified_type_identifiers = true,
                         .enable_heterogeneous_equality = false}));
  EXPECT_THAT(EnableOptionalTypes(builder),
              StatusIs(absl::StatusCode::kFailedPrecondition));
}

TEST(EnableOptionalTypes, QualifiedTypeIdentifiersRequired) {
  ASSERT_OK_AND_ASSIGN(
      auto builder,
      CreateStandardRuntimeBuilder(
          internal::GetTestingDescriptorPool(),
          RuntimeOptions{.enable_qualified_type_identifiers = false,
                         .enable_heterogeneous_equality = true}));
  EXPECT_THAT(EnableOptionalTypes(builder),
              StatusIs(absl::StatusCode::kFailedPrecondition));
}

TEST(EnableOptionalTypes, PreconditionsSatisfied) {
  ASSERT_OK_AND_ASSIGN(
      auto builder,
      CreateStandardRuntimeBuilder(
          internal::GetTestingDescriptorPool(),
          RuntimeOptions{.enable_qualified_type_identifiers = true,
                         .enable_heterogeneous_equality = true}));
  EXPECT_THAT(EnableOptionalTypes(builder), IsOk());
}

TEST(EnableOptionalTypes, Functions) {
  ASSERT_OK_AND_ASSIGN(
      auto builder,
      CreateStandardRuntimeBuilder(
          internal::GetTestingDescriptorPool(),
          RuntimeOptions{.enable_qualified_type_identifiers = true,
                         .enable_heterogeneous_equality = true}));
  ASSERT_THAT(EnableOptionalTypes(builder), IsOk());

  EXPECT_THAT(builder.function_registry().FindStaticOverloads("hasValue", true,
                                                              {Kind::kOpaque}),
              ElementsAre(MatchesOptionalReceiver1("hasValue")));

  EXPECT_THAT(builder.function_registry().FindStaticOverloads("value", true,
                                                              {Kind::kOpaque}),
              ElementsAre(MatchesOptionalReceiver1("value")));

  EXPECT_THAT(builder.function_registry().FindStaticOverloads(
                  "_?._", false, {Kind::kStruct, Kind::kString}),
              ElementsAre(MatchesOptionalSelect(Kind::kStruct, Kind::kString)));
  EXPECT_THAT(builder.function_registry().FindStaticOverloads(
                  "_?._", false, {Kind::kMap, Kind::kString}),
              ElementsAre(MatchesOptionalSelect(Kind::kMap, Kind::kString)));
  EXPECT_THAT(builder.function_registry().FindStaticOverloads(
                  "_?._", false, {Kind::kOpaque, Kind::kString}),
              ElementsAre(MatchesOptionalSelect(Kind::kOpaque, Kind::kString)));

  EXPECT_THAT(builder.function_registry().FindStaticOverloads(
                  "_[?_]", false, {Kind::kMap, Kind::kAny}),
              ElementsAre(MatchesOptionalIndex(Kind::kMap, Kind::kAny)));
  EXPECT_THAT(builder.function_registry().FindStaticOverloads(
                  "_[?_]", false, {Kind::kList, Kind::kInt}),
              ElementsAre(MatchesOptionalIndex(Kind::kList, Kind::kInt)));
  EXPECT_THAT(builder.function_registry().FindStaticOverloads(
                  "_[?_]", false, {Kind::kOpaque, Kind::kAny}),
              ElementsAre(MatchesOptionalIndex(Kind::kOpaque, Kind::kAny)));
}

struct EvaluateResultTestCase {
  std::string name;
  std::string expression;
  test::ValueMatcher value_matcher;

  template <typename S>
  friend void AbslStringify(S& sink, const EvaluateResultTestCase& tc) {
    sink.Append(tc.name);
  }
};

class OptionalTypesTest
    : public TestWithParam<std::tuple<EvaluateResultTestCase, bool>> {
 public:
  const EvaluateResultTestCase& GetTestCase() {
    return std::get<0>(GetParam());
  }

  bool EnableShortCircuiting() { return std::get<1>(GetParam()); }
};

TEST_P(OptionalTypesTest, Defaults) {
  RuntimeOptions opts;
  opts.enable_qualified_type_identifiers = true;
  opts.short_circuiting = EnableShortCircuiting();
  const EvaluateResultTestCase& test_case = GetTestCase();

  ASSERT_OK_AND_ASSIGN(
      auto builder,
      CreateStandardRuntimeBuilder(internal::GetTestingDescriptorPool(), opts));

  ASSERT_OK(EnableOptionalTypes(builder));
  ASSERT_OK(
      EnableReferenceResolver(builder, ReferenceResolverEnabled::kAlways));

  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(builder).Build());

  ASSERT_OK_AND_ASSIGN(ParsedExpr expr,
                       Parse(test_case.expression, "<input>",
                             ParserOptions{.enable_optional_syntax = true}));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       ProtobufRuntimeAdapter::CreateProgram(*runtime, expr));

  google::protobuf::Arena arena;
  Activation activation;

  ASSERT_OK_AND_ASSIGN(Value result, program->Evaluate(&arena, activation));

  EXPECT_THAT(result, test_case.value_matcher) << test_case.expression;
}

INSTANTIATE_TEST_SUITE_P(
    Basic, OptionalTypesTest,
    testing::Combine(
        testing::ValuesIn(std::vector<EvaluateResultTestCase>{
            {"optional_none_hasValue", "optional.none().hasValue()",
             BoolValueIs(false)},
            {"optional_of_hasValue", "optional.of(0).hasValue()",
             BoolValueIs(true)},
            {"optional_ofNonZeroValue_hasValue",
             "optional.ofNonZeroValue(0).hasValue()", BoolValueIs(false)},
            {"optional_or_absent",
             "optional.ofNonZeroValue(0).or(optional.ofNonZeroValue(0))",
             OptionalValueIsEmpty()},
            {"optional_or_present", "optional.of(1).or(optional.none())",
             OptionalValueIs(IntValueIs(1))},
            {"optional_orValue_absent", "optional.ofNonZeroValue(0).orValue(1)",
             IntValueIs(1)},
            {"optional_orValue_present", "optional.of(1).orValue(2)",
             IntValueIs(1)},
            {"list_of_optional", "[optional.of(1)][0].orValue(1)",
             IntValueIs(1)},
            {"list_unwrap_empty", "optional.unwrap([]) == []",
             BoolValueIs(true)},
            {"list_unwrap_empty_optional_none",
             "optional.unwrap([optional.none(), optional.none()]) == []",
             BoolValueIs(true)},
            {"list_unwrap_three_elements",
             "optional.unwrap([optional.of(42), optional.none(), "
             "optional.of(\"a\")]) == [42, \"a\"]",
             BoolValueIs(true)},
            {"list_unwrap_no_none",
             "optional.unwrap([optional.of(42), optional.of(\"a\")]) == [42, "
             "\"a\"]",
             BoolValueIs(true)},
            {"list_unwrapOpt_empty", "[].unwrapOpt() == []", BoolValueIs(true)},
            {"list_unwrapOpt_empty_optional_none",
             "[optional.none(), optional.none()].unwrapOpt() == []",
             BoolValueIs(true)},
            {"list_unwrapOpt_three_elements",
             "[optional.of(42), optional.none(), "
             "optional.of(\"a\")].unwrapOpt() == [42, \"a\"]",
             BoolValueIs(true)},
            {"list_unwrapOpt_no_none",
             "[optional.of(42), optional.of(\"a\")].unwrapOpt() == [42, \"a\"]",
             BoolValueIs(true)},
            {"list_first", "[1, 2, 3].first()", OptionalValueIs(IntValueIs(1))},
            {"list_first_empty", "[].first()", OptionalValueIsEmpty()},
            {"list_last", "[1, 2, 3].last()", OptionalValueIs(IntValueIs(3))},
            {"list_last_empty", "[].last()", OptionalValueIsEmpty()},
            {"list_empty_index_orValue", "optional.of([])[0].orValue(\"test\")",
             StringValueIs("test")},
        }),
        /*enable_short_circuiting*/ testing::Bool()));

class UnreachableFunction final : public cel::Function {
 public:
  explicit UnreachableFunction(int64_t* count) : count_(count) {}

  absl::StatusOr<Value> Invoke(absl::Span<const Value> args,
                               const InvokeContext& context) const override {
    ++(*count_);
    return ErrorValue::From(absl::CancelledError(), context.arena());
  }

 private:
  int64_t* const count_;
};

TEST(OptionalTypesTest, ErrorShortCircuiting) {
  RuntimeOptions opts{.enable_qualified_type_identifiers = true};
  google::protobuf::Arena arena;

  ASSERT_OK_AND_ASSIGN(
      auto builder,
      CreateStandardRuntimeBuilder(internal::GetTestingDescriptorPool(), opts));

  int64_t unreachable_count = 0;

  ASSERT_OK(EnableOptionalTypes(builder));
  ASSERT_OK(
      EnableReferenceResolver(builder, ReferenceResolverEnabled::kAlways));
  ASSERT_OK(builder.function_registry().Register(
      cel::FunctionDescriptor("unreachable", false, {}),
      std::make_unique<UnreachableFunction>(&unreachable_count)));

  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(builder).Build());

  ASSERT_OK_AND_ASSIGN(
      ParsedExpr expr,
      Parse("optional.of(1 / 0).orValue(unreachable())", "<input>",
            ParserOptions{.enable_optional_syntax = true}));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       ProtobufRuntimeAdapter::CreateProgram(*runtime, expr));

  Activation activation;

  ASSERT_OK_AND_ASSIGN(Value result, program->Evaluate(&arena, activation));

  EXPECT_EQ(unreachable_count, 0);
  ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
  EXPECT_THAT(result.GetError().NativeValue(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("divide by zero")));
}

TEST(OptionalTypesTest, CreateList_TypeConversionError) {
  RuntimeOptions opts{.enable_qualified_type_identifiers = true};
  google::protobuf::Arena arena;

  ASSERT_OK_AND_ASSIGN(
      auto builder,
      CreateStandardRuntimeBuilder(internal::GetTestingDescriptorPool(), opts));

  ASSERT_THAT(EnableOptionalTypes(builder), IsOk());
  ASSERT_THAT(
      EnableReferenceResolver(builder, ReferenceResolverEnabled::kAlways),
      IsOk());

  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(builder).Build());

  ASSERT_OK_AND_ASSIGN(ParsedExpr expr,
                       Parse("[?foo]", "<input>",
                             ParserOptions{.enable_optional_syntax = true}));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       ProtobufRuntimeAdapter::CreateProgram(*runtime, expr));

  Activation activation;
  activation.InsertOrAssignValue("foo", IntValue(1));

  ASSERT_OK_AND_ASSIGN(Value result, program->Evaluate(&arena, activation));

  ASSERT_TRUE(result.IsError()) << result.DebugString();
  EXPECT_THAT(result.GetError().ToStatus(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("type conversion error")));
}

TEST(OptionalTypesTest, CreateMap_TypeConversionError) {
  RuntimeOptions opts{.enable_qualified_type_identifiers = true};
  google::protobuf::Arena arena;

  ASSERT_OK_AND_ASSIGN(
      auto builder,
      CreateStandardRuntimeBuilder(internal::GetTestingDescriptorPool(), opts));

  ASSERT_THAT(EnableOptionalTypes(builder), IsOk());
  ASSERT_THAT(
      EnableReferenceResolver(builder, ReferenceResolverEnabled::kAlways),
      IsOk());

  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(builder).Build());

  ASSERT_OK_AND_ASSIGN(ParsedExpr expr,
                       Parse("{?1: foo}", "<input>",
                             ParserOptions{.enable_optional_syntax = true}));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       ProtobufRuntimeAdapter::CreateProgram(*runtime, expr));

  Activation activation;
  activation.InsertOrAssignValue("foo", IntValue(1));

  ASSERT_OK_AND_ASSIGN(Value result, program->Evaluate(&arena, activation));

  ASSERT_TRUE(result.IsError()) << result.DebugString();
  EXPECT_THAT(result.GetError().ToStatus(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("type conversion error")));
}

TEST(OptionalTypesTest, CreateStruct_KeyTypeConversionError) {
  RuntimeOptions opts{.enable_qualified_type_identifiers = true};
  google::protobuf::Arena arena;

  ASSERT_OK_AND_ASSIGN(
      auto builder,
      CreateStandardRuntimeBuilder(internal::GetTestingDescriptorPool(), opts));

  ASSERT_THAT(EnableOptionalTypes(builder), IsOk());
  ASSERT_THAT(
      EnableReferenceResolver(builder, ReferenceResolverEnabled::kAlways),
      IsOk());

  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(builder).Build());

  ASSERT_OK_AND_ASSIGN(
      ParsedExpr expr,
      Parse("cel.expr.conformance.proto2.TestAllTypes{?single_int32: foo}",
            "<input>", ParserOptions{.enable_optional_syntax = true}));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       ProtobufRuntimeAdapter::CreateProgram(*runtime, expr));

  Activation activation;
  activation.InsertOrAssignValue("foo", IntValue(1));

  ASSERT_OK_AND_ASSIGN(Value result, program->Evaluate(&arena, activation));

  ASSERT_TRUE(result.IsError()) << result.DebugString();
  EXPECT_THAT(result.GetError().ToStatus(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("type conversion error")));
}

// A legacy map that only has key "a", but returns a value for any key.
class DefaultingCelMap : public google::api::expr::runtime::CelMap {
 public:
  absl::optional<CelValue> operator[](CelValue key) const override {
    return CelValue::CreateInt64(IsA(key) ? 1 : 0);
  }
  absl::StatusOr<bool> Has(const CelValue& key) const override {
    return IsA(key);
  }
  int size() const override { return 1; }
  absl::StatusOr<const google::api::expr::runtime::CelList*> ListKeys()
      const override {
    return absl::UnimplementedError("ListKeys");
  }

 private:
  static bool IsA(const CelValue& key) {
    return key.IsString() && key.StringOrDie().value() == "a";
  }
};

using LegacyOptionalTypesTest = TestWithParam<std::string>;

TEST_P(LegacyOptionalTypesTest, EvaluatesToTrue) {
  google::api::expr::runtime::InterpreterOptions options;
  options.enable_qualified_type_identifiers = true;
  std::unique_ptr<google::api::expr::runtime::CelExpressionBuilder> builder =
      google::api::expr::runtime::CreateCelExpressionBuilder(options);
  ASSERT_THAT(google::api::expr::runtime::RegisterBuiltinFunctions(
                  builder->GetRegistry(), options),
              IsOk());
  ASSERT_THAT(EnableOptionalTypes(*builder), IsOk());
  ASSERT_OK_AND_ASSIGN(ParsedExpr expr,
                       Parse(GetParam(), "<input>",
                             ParserOptions{.enable_optional_syntax = true}));
  ASSERT_OK_AND_ASSIGN(auto expression, builder->CreateExpression(
                                            &expr.expr(), &expr.source_info()));
  DefaultingCelMap map;
  google::api::expr::runtime::Activation activation;
  activation.InsertValue("m", CelValue::CreateMap(&map));
  google::protobuf::Arena arena;
  ASSERT_OK_AND_ASSIGN(CelValue result,
                       expression->Evaluate(activation, &arena));
  EXPECT_TRUE(result.IsBool() && result.BoolOrDie()) << result.DebugString();
}

INSTANTIATE_TEST_SUITE_P(LegacyOptionalTypesTest, LegacyOptionalTypesTest,
                         testing::Values("m.?a.orValue(-1) == 1",
                                         "m.?b.orValue(-1) == -1",
                                         "m[?'b'].orValue(-1) == -1",
                                         "m.?b.or(m.?a).orValue(-1) == 1",
                                         "type(m.?a) == optional_type"));

TEST(LegacyOptionalTypes, RequiresQualifiedTypeIdentifiers) {
  std::unique_ptr<google::api::expr::runtime::CelExpressionBuilder> builder =
      google::api::expr::runtime::CreateCelExpressionBuilder(
          google::api::expr::runtime::InterpreterOptions());
  EXPECT_THAT(EnableOptionalTypes(*builder),
              StatusIs(absl::StatusCode::kFailedPrecondition));
}

}  // namespace
}  // namespace cel::extensions
