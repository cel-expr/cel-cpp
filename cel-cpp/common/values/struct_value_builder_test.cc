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

#include "cel-cpp/common/values/struct_value_builder.h"

#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <utility>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/cord.h"
#include "absl/time/time.h"
#include "cel/expr/conformance/proto3/test_all_types.pb.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/common/value_testing.h"
#include "cel-cpp/common/values/legacy_struct_value.h"
#include "cel-cpp/common/values/value_builder.h"
#include "cel-cpp/eval/public/structs/proto_message_type_adapter.h"
#include "cel-cpp/internal/testing.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::cel::expr::conformance::proto3::TestAllTypes;
using ::cel::test::BoolValueIs;
using ::cel::test::BytesValueIs;
using ::cel::test::DoubleValueIs;
using ::cel::test::DurationValueIs;
using ::cel::test::ErrorValueIs;
using ::cel::test::IntValueIs;
using ::cel::test::IsNullValue;
using ::cel::test::ListValueElements;
using ::cel::test::ListValueIs;
using ::cel::test::MapValueElements;
using ::cel::test::MapValueIs;
using ::cel::test::StringValueIs;
using ::cel::test::StructValueFieldIs;
using ::cel::test::StructValueIs;
using ::cel::test::TimestampValueIs;
using ::cel::test::UintValueIs;
using ::testing::ElementsAre;
using ::testing::Eq;
using ::testing::IsNull;
using ::testing::NotNull;
using ::testing::Optional;
using ::testing::Pair;
using ::testing::UnorderedElementsAre;

using StructValueBuilderTest = common_internal::ValueTest<>;

TEST_F(StructValueBuilderTest, UnknownTypeReturnsNull) {
  EXPECT_THAT(common_internal::NewStructValueBuilder(
                  arena(), descriptor_pool(), message_factory(),
                  "cel.example.DoesNotExist"),
              IsNull());
  EXPECT_THAT(common_internal::NewValueBuilder(arena(), descriptor_pool(),
                                               message_factory(),
                                               "cel.example.DoesNotExist"),
              IsNull());
}

TEST_F(StructValueBuilderTest, UnknownFieldNameAndNumberErrors) {
  auto builder = common_internal::NewStructValueBuilder(
      arena(), descriptor_pool(), message_factory(),
      "cel.expr.conformance.proto3.TestAllTypes");
  ASSERT_THAT(builder, NotNull());

  EXPECT_THAT(builder->SetFieldByName("no_such_field", IntValue(1)),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kNotFound)))));
  EXPECT_THAT(builder->SetFieldByNumber(999999, IntValue(1)),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kNotFound)))));
  EXPECT_THAT(builder->SetFieldByNumber(
                  static_cast<int64_t>(std::numeric_limits<int32_t>::max()) + 1,
                  IntValue(1)),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kNotFound)))));
  EXPECT_THAT(builder->SetFieldByNumber(
                  static_cast<int64_t>(std::numeric_limits<int32_t>::min()) - 1,
                  IntValue(1)),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kNotFound)))));
}

TEST_F(StructValueBuilderTest, SingularPrimitivesAndEnums) {
  auto builder = common_internal::NewStructValueBuilder(
      arena(), descriptor_pool(), message_factory(),
      "cel.expr.conformance.proto3.TestAllTypes");
  ASSERT_THAT(builder, NotNull());

  EXPECT_THAT(builder->SetFieldByName("single_bool", BoolValue(true)),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_int32", IntValue(-42)),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_int64", IntValue(1234567890123)),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_uint32", UintValue(42u)),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("single_uint64", UintValue(1234567890123u)),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_float", DoubleValue(1.5)),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_double", DoubleValue(2.5)),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_string",
                                      StringValue::WrapUnsafe("inline")),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("single_bytes", BytesValue::WrapUnsafe("raw")),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("standalone_enum", IntValue(TestAllTypes::BAR)),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("null_value", NullValue()),
              IsOkAndHolds(Eq(std::nullopt)));

  // Field number lookup for an existing field.
  EXPECT_THAT(builder->SetFieldByNumber(
                  TestAllTypes::kOptionalStringFieldNumber,
                  StringValue::From(absl::Cord("cord-string"), arena())),
              IsOkAndHolds(Eq(std::nullopt)));

  // Overflow and type mismatches return CEL ErrorValue.
  EXPECT_THAT(
      builder->SetFieldByName("single_int32",
                              IntValue(std::numeric_limits<int64_t>::max())),
      IsOkAndHolds(
          Optional(ErrorValueIs(StatusIs(absl::StatusCode::kOutOfRange)))));
  EXPECT_THAT(
      builder->SetFieldByName("single_uint32",
                              UintValue(std::numeric_limits<uint64_t>::max())),
      IsOkAndHolds(
          Optional(ErrorValueIs(StatusIs(absl::StatusCode::kOutOfRange)))));
  EXPECT_THAT(builder->SetFieldByName("single_bool", IntValue(1)),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument)))));
  EXPECT_THAT(builder->SetFieldByName("single_string", BoolValue(false)),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument)))));
  EXPECT_THAT(builder->SetFieldByName("single_bytes", BoolValue(false)),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument)))));
  EXPECT_THAT(
      builder->SetFieldByName("standalone_enum",
                              IntValue(std::numeric_limits<int64_t>::max())),
      IsOkAndHolds(Optional(
          ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument)))));
  EXPECT_THAT(builder->SetFieldByName("null_value", BoolValue(true)),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument)))));

  ASSERT_OK_AND_ASSIGN(StructValue built, std::move(*builder).Build());
  EXPECT_THAT(
      built, StructValueFieldIs("single_bool", BoolValueIs(true),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_int32", IntValueIs(-42),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_int64", IntValueIs(1234567890123),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_uint32", UintValueIs(42u),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_uint64", UintValueIs(1234567890123u),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_float", DoubleValueIs(1.5),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_double", DoubleValueIs(2.5),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_string", StringValueIs("inline"),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_bytes", BytesValueIs("raw"),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("optional_string", StringValueIs("cord-string"),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(built, StructValueFieldIs(
                         "standalone_enum", IntValueIs(TestAllTypes::BAR),
                         descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(built,
              StructValueFieldIs("null_value", IsNullValue(), descriptor_pool(),
                                 message_factory(), arena()));
}

TEST_F(StructValueBuilderTest, SingularNestedMessageAndErrors) {
  auto nested_builder = common_internal::NewStructValueBuilder(
      arena(), descriptor_pool(), message_factory(),
      "cel.expr.conformance.proto3.TestAllTypes.NestedMessage");
  ASSERT_THAT(nested_builder, NotNull());
  EXPECT_THAT(nested_builder->SetFieldByName("bb", IntValue(77)),
              IsOkAndHolds(Eq(std::nullopt)));
  ASSERT_OK_AND_ASSIGN(StructValue nested_struct,
                       std::move(*nested_builder).Build());

  // Also test copying from a LegacyStructValue.
  TestAllTypes::NestedMessage legacy_msg;
  legacy_msg.set_bb(88);
  common_internal::LegacyStructValue legacy_struct(
      &legacy_msg,
      &google::api::expr::runtime::GetGenericProtoTypeInfoInstance());

  auto builder = common_internal::NewStructValueBuilder(
      arena(), descriptor_pool(), message_factory(),
      "cel.expr.conformance.proto3.TestAllTypes");
  ASSERT_THAT(builder, NotNull());
  EXPECT_THAT(builder->SetFieldByName("single_nested_message", nested_struct),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("standalone_message", legacy_struct),
              IsOkAndHolds(Eq(std::nullopt)));

  // Non-struct value and wrong message type fail with InvalidArgument
  // ErrorValue.
  EXPECT_THAT(builder->SetFieldByName("single_nested_message", IntValue(1)),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument)))));
  auto empty_builder = common_internal::NewStructValueBuilder(
      arena(), descriptor_pool(), message_factory(), "google.protobuf.Empty");
  ASSERT_THAT(empty_builder, NotNull());
  ASSERT_OK_AND_ASSIGN(StructValue empty_struct,
                       std::move(*empty_builder).Build());
  EXPECT_THAT(builder->SetFieldByName("single_nested_message", empty_struct),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument)))));

  ASSERT_OK_AND_ASSIGN(StructValue built, std::move(*builder).Build());
  Value nested_field;
  ASSERT_THAT(built.GetFieldByName("single_nested_message", descriptor_pool(),
                                   message_factory(), arena(), &nested_field),
              IsOk());
  EXPECT_THAT(nested_field, StructValueIs(StructValueFieldIs(
                                "bb", IntValueIs(77), descriptor_pool(),
                                message_factory(), arena())));

  Value standalone_field;
  ASSERT_THAT(
      built.GetFieldByName("standalone_message", descriptor_pool(),
                           message_factory(), arena(), &standalone_field),
      IsOk());
  EXPECT_THAT(standalone_field, StructValueIs(StructValueFieldIs(
                                    "bb", IntValueIs(88), descriptor_pool(),
                                    message_factory(), arena())));
}

TEST_F(StructValueBuilderTest, SingularWellKnownTypesAndJson) {
  auto builder = common_internal::NewStructValueBuilder(
      arena(), descriptor_pool(), message_factory(),
      "cel.expr.conformance.proto3.TestAllTypes");
  ASSERT_THAT(builder, NotNull());

  EXPECT_THAT(builder->SetFieldByName("single_bool_wrapper", BoolValue(true)),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_int32_wrapper", IntValue(12)),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_int64_wrapper", IntValue(34)),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_uint32_wrapper", UintValue(56u)),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_uint64_wrapper", UintValue(78u)),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("single_float_wrapper", DoubleValue(1.25)),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("single_double_wrapper", DoubleValue(2.5)),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_bytes_wrapper",
                                      BytesValue::WrapUnsafe("bytes")),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("single_string_wrapper",
                                      StringValue::WrapUnsafe("str")),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName(
                  "single_duration",
                  DurationValue(absl::Seconds(3) + absl::Nanoseconds(5))),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName(
                  "single_timestamp",
                  TimestampValue(absl::UnixEpoch() + absl::Seconds(10))),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("single_value", StringValue::WrapUnsafe("json")),
      IsOkAndHolds(Eq(std::nullopt)));

  auto list_builder = NewListValueBuilder(arena());
  ASSERT_THAT(list_builder->Add(IntValue(1)), IsOk());
  ASSERT_THAT(list_builder->Add(StringValue::WrapUnsafe("two")), IsOk());
  ListValue json_list = std::move(*list_builder).Build();
  EXPECT_THAT(builder->SetFieldByName("list_value", json_list),
              IsOkAndHolds(Eq(std::nullopt)));

  auto map_builder = NewMapValueBuilder(arena());
  ASSERT_THAT(map_builder->Put(StringValue::WrapUnsafe("k"), BoolValue(true)),
              IsOk());
  MapValue json_map = std::move(*map_builder).Build();
  EXPECT_THAT(builder->SetFieldByName("single_struct", json_map),
              IsOkAndHolds(Eq(std::nullopt)));

  // Assigning null to wrapper, duration, timestamp, and regular message fields
  // is accepted.
  EXPECT_THAT(builder->SetFieldByName("single_nested_message", NullValue()),
              IsOkAndHolds(Eq(std::nullopt)));

  // Wrapper type mismatches and int32/uint32 wrapper overflows.
  EXPECT_THAT(builder->SetFieldByName("single_bool_wrapper", IntValue(1)),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument)))));
  EXPECT_THAT(
      builder->SetFieldByName("single_int32_wrapper",
                              IntValue(std::numeric_limits<int64_t>::max())),
      StatusIs(absl::StatusCode::kOutOfRange));
  EXPECT_THAT(
      builder->SetFieldByName("single_uint32_wrapper",
                              UintValue(std::numeric_limits<uint64_t>::max())),
      StatusIs(absl::StatusCode::kOutOfRange));

  ASSERT_OK_AND_ASSIGN(StructValue built, std::move(*builder).Build());
  EXPECT_THAT(
      built, StructValueFieldIs("single_bool_wrapper", BoolValueIs(true),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_int32_wrapper", IntValueIs(12),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_int64_wrapper", IntValueIs(34),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_uint32_wrapper", UintValueIs(56u),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_uint64_wrapper", UintValueIs(78u),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_float_wrapper", DoubleValueIs(1.25),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_double_wrapper", DoubleValueIs(2.5),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_bytes_wrapper", BytesValueIs("bytes"),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_string_wrapper", StringValueIs("str"),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(built,
              StructValueFieldIs(
                  "single_duration",
                  DurationValueIs(absl::Seconds(3) + absl::Nanoseconds(5)),
                  descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(built,
              StructValueFieldIs(
                  "single_timestamp",
                  TimestampValueIs(absl::UnixEpoch() + absl::Seconds(10)),
                  descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built, StructValueFieldIs("single_value", StringValueIs("json"),
                                descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(built,
              StructValueFieldIs(
                  "list_value",
                  ListValueIs(ListValueElements(
                      ElementsAre(DoubleValueIs(1.0), StringValueIs("two")),
                      descriptor_pool(), message_factory(), arena())),
                  descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      built,
      StructValueFieldIs(
          "single_struct",
          MapValueIs(MapValueElements(
              UnorderedElementsAre(Pair(StringValueIs("k"), BoolValueIs(true))),
              descriptor_pool(), message_factory(), arena())),
          descriptor_pool(), message_factory(), arena()));
}

TEST_F(StructValueBuilderTest, SingularAnyPackingAndUnpacking) {
  auto roundtrip_any = [&](const Value& input, const test::ValueMatcher& m) {
    auto builder = common_internal::NewStructValueBuilder(
        arena(), descriptor_pool(), message_factory(),
        "cel.expr.conformance.proto3.TestAllTypes");
    ASSERT_THAT(builder, NotNull());
    ASSERT_THAT(builder->SetFieldByName("single_any", input),
                IsOkAndHolds(Eq(std::nullopt)));
    ASSERT_OK_AND_ASSIGN(StructValue built, std::move(*builder).Build());
    Value field_val;
    ASSERT_THAT(built.GetFieldByName("single_any", descriptor_pool(),
                                     message_factory(), arena(), &field_val),
                IsOk());
    EXPECT_THAT(field_val, m);
  };

  roundtrip_any(NullValue(), IsNullValue());
  roundtrip_any(BoolValue(true), BoolValueIs(true));
  roundtrip_any(IntValue(-99), IntValueIs(-99));
  roundtrip_any(UintValue(99u), UintValueIs(99u));
  roundtrip_any(DoubleValue(3.25), DoubleValueIs(3.25));
  roundtrip_any(BytesValue::WrapUnsafe("abc"), BytesValueIs("abc"));
  roundtrip_any(StringValue::WrapUnsafe("xyz"), StringValueIs("xyz"));
  roundtrip_any(DurationValue(absl::Seconds(5)),
                DurationValueIs(absl::Seconds(5)));
  roundtrip_any(TimestampValue(absl::UnixEpoch() + absl::Seconds(12)),
                TimestampValueIs(absl::UnixEpoch() + absl::Seconds(12)));

  auto list_builder = NewListValueBuilder(arena());
  ASSERT_THAT(list_builder->Add(StringValue::WrapUnsafe("el")), IsOk());
  roundtrip_any(std::move(*list_builder).Build(),
                ListValueIs(ListValueElements(ElementsAre(StringValueIs("el")),
                                              descriptor_pool(),
                                              message_factory(), arena())));

  auto map_builder = NewMapValueBuilder(arena());
  ASSERT_THAT(map_builder->Put(StringValue::WrapUnsafe("a"), IntValue(1)),
              IsOk());
  roundtrip_any(
      std::move(*map_builder).Build(),
      MapValueIs(MapValueElements(
          UnorderedElementsAre(Pair(StringValueIs("a"), DoubleValueIs(1.0))),
          descriptor_pool(), message_factory(), arena())));

  auto nested_builder = common_internal::NewStructValueBuilder(
      arena(), descriptor_pool(), message_factory(),
      "cel.expr.conformance.proto3.TestAllTypes.NestedMessage");
  ASSERT_THAT(nested_builder, NotNull());
  ASSERT_THAT(nested_builder->SetFieldByName("bb", IntValue(17)),
              IsOkAndHolds(Eq(std::nullopt)));
  ASSERT_OK_AND_ASSIGN(StructValue nested_struct,
                       std::move(*nested_builder).Build());
  roundtrip_any(nested_struct, StructValueIs(StructValueFieldIs(
                                   "bb", IntValueIs(17), descriptor_pool(),
                                   message_factory(), arena())));
}

TEST_F(StructValueBuilderTest, RepeatedFieldsAndErrors) {
  auto builder = common_internal::NewStructValueBuilder(
      arena(), descriptor_pool(), message_factory(),
      "cel.expr.conformance.proto3.TestAllTypes");
  ASSERT_THAT(builder, NotNull());

  auto make_list = [&](std::initializer_list<Value> values) {
    auto lb = NewListValueBuilder(arena());
    for (const Value& v : values) {
      EXPECT_THAT(lb->Add(v), IsOk());
    }
    return std::move(*lb).Build();
  };

  EXPECT_THAT(
      builder->SetFieldByName("repeated_bool",
                              make_list({BoolValue(true), BoolValue(false)})),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("repeated_int32",
                                      make_list({IntValue(1), IntValue(2)})),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("repeated_int64",
                                      make_list({IntValue(10), IntValue(20)})),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName(
                  "repeated_uint32", make_list({UintValue(3u), UintValue(4u)})),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("repeated_uint64",
                              make_list({UintValue(30u), UintValue(40u)})),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("repeated_float", make_list({DoubleValue(1.5)})),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("repeated_double", make_list({DoubleValue(2.5)})),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName(
                  "repeated_string", make_list({StringValue::WrapUnsafe("s")})),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("repeated_bytes",
                                      make_list({BytesValue::WrapUnsafe("b")})),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("repeated_nested_enum",
                                      make_list({IntValue(TestAllTypes::BAZ)})),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("repeated_null_value", make_list({NullValue()})),
      IsOkAndHolds(Eq(std::nullopt)));

  // Nested message list prunes null elements, while repeated_any keeps them.
  auto nested_builder = common_internal::NewStructValueBuilder(
      arena(), descriptor_pool(), message_factory(),
      "cel.expr.conformance.proto3.TestAllTypes.NestedMessage");
  ASSERT_THAT(nested_builder, NotNull());
  ASSERT_THAT(nested_builder->SetFieldByName("bb", IntValue(5)),
              IsOkAndHolds(Eq(std::nullopt)));
  ASSERT_OK_AND_ASSIGN(StructValue nested_struct,
                       std::move(*nested_builder).Build());

  EXPECT_THAT(builder->SetFieldByName("repeated_nested_message",
                                      make_list({NullValue(), nested_struct})),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName(
                  "repeated_any",
                  make_list({NullValue(), StringValue::WrapUnsafe("any_el")})),
              IsOkAndHolds(Eq(std::nullopt)));

  // Errors: non-list, element type mismatch, and overflow.
  EXPECT_THAT(builder->SetFieldByName("repeated_int32", IntValue(1)),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(builder->SetFieldByName(
                  "repeated_int32",
                  make_list({IntValue(std::numeric_limits<int64_t>::max())})),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kOutOfRange)))));
  EXPECT_THAT(builder->SetFieldByName(
                  "repeated_uint32",
                  make_list({UintValue(std::numeric_limits<uint64_t>::max())})),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kOutOfRange)))));
  EXPECT_THAT(
      builder->SetFieldByName("repeated_bool", make_list({IntValue(1)})),
      IsOkAndHolds(Optional(
          ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument)))));

  ASSERT_OK_AND_ASSIGN(StructValue built, std::move(*builder).Build());
  EXPECT_THAT(built, StructValueFieldIs(
                         "repeated_nested_message",
                         ListValueIs(ListValueElements(
                             ElementsAre(StructValueIs(StructValueFieldIs(
                                 "bb", IntValueIs(5), descriptor_pool(),
                                 message_factory(), arena()))),
                             descriptor_pool(), message_factory(), arena())),
                         descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(built,
              StructValueFieldIs(
                  "repeated_any",
                  ListValueIs(ListValueElements(
                      ElementsAre(IsNullValue(), StringValueIs("any_el")),
                      descriptor_pool(), message_factory(), arena())),
                  descriptor_pool(), message_factory(), arena()));
}

TEST_F(StructValueBuilderTest, MapFieldsAndErrors) {
  auto builder = common_internal::NewStructValueBuilder(
      arena(), descriptor_pool(), message_factory(),
      "cel.expr.conformance.proto3.TestAllTypes");
  ASSERT_THAT(builder, NotNull());

  auto make_map = [&](std::initializer_list<std::pair<Value, Value>> entries) {
    auto mb = NewMapValueBuilder(arena());
    for (const auto& [k, v] : entries) {
      EXPECT_THAT(mb->Put(k, v), IsOk());
    }
    return std::move(*mb).Build();
  };

  EXPECT_THAT(
      builder->SetFieldByName("map_bool_bool",
                              make_map({{BoolValue(true), BoolValue(false)}})),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName("map_int32_int32",
                                      make_map({{IntValue(1), IntValue(2)}})),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName(
                  "map_int64_string",
                  make_map({{IntValue(3), StringValue::WrapUnsafe("three")}})),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("map_uint32_uint32",
                              make_map({{UintValue(4u), UintValue(5u)}})),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("map_uint64_double",
                              make_map({{UintValue(6u), DoubleValue(6.5)}})),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      builder->SetFieldByName("map_string_bytes",
                              make_map({{StringValue::WrapUnsafe("k"),
                                         BytesValue::WrapUnsafe("v")}})),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName(
                  "map_string_enum", make_map({{StringValue::WrapUnsafe("e"),
                                                IntValue(TestAllTypes::BAR)}})),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName(
                  "map_string_null_value",
                  make_map({{StringValue::WrapUnsafe("n"), NullValue()}})),
              IsOkAndHolds(Eq(std::nullopt)));

  auto nested_builder = common_internal::NewStructValueBuilder(
      arena(), descriptor_pool(), message_factory(),
      "cel.expr.conformance.proto3.TestAllTypes.NestedMessage");
  ASSERT_THAT(nested_builder, NotNull());
  ASSERT_THAT(nested_builder->SetFieldByName("bb", IntValue(19)),
              IsOkAndHolds(Eq(std::nullopt)));
  ASSERT_OK_AND_ASSIGN(StructValue nested_struct,
                       std::move(*nested_builder).Build());

  // Null values are pruned for message map values, kept for Any map values.
  EXPECT_THAT(builder->SetFieldByName(
                  "map_string_message",
                  make_map({{StringValue::WrapUnsafe("keep"), nested_struct},
                            {StringValue::WrapUnsafe("drop"), NullValue()}})),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(builder->SetFieldByName(
                  "map_string_any",
                  make_map({{StringValue::WrapUnsafe("null_any"), NullValue()},
                            {StringValue::WrapUnsafe("str_any"),
                             StringValue::WrapUnsafe("ok")}})),
              IsOkAndHolds(Eq(std::nullopt)));

  // Non-map error, key overflow, value overflow, key/value type mismatches.
  EXPECT_THAT(builder->SetFieldByName("map_string_string", IntValue(1)),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument)))));
  EXPECT_THAT(builder->SetFieldByName(
                  "map_int32_int32",
                  make_map({{IntValue(std::numeric_limits<int64_t>::max()),
                             IntValue(1)}})),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kOutOfRange)))));
  EXPECT_THAT(builder->SetFieldByName(
                  "map_int32_int32",
                  make_map({{IntValue(1),
                             IntValue(std::numeric_limits<int64_t>::max())}})),
              IsOkAndHolds(Optional(
                  ErrorValueIs(StatusIs(absl::StatusCode::kOutOfRange)))));
  EXPECT_THAT(
      builder->SetFieldByName("map_uint32_uint32",
                              make_map({{BoolValue(true), UintValue(1u)}})),
      IsOkAndHolds(Optional(
          ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument)))));

  ASSERT_OK_AND_ASSIGN(StructValue built, std::move(*builder).Build());
  EXPECT_THAT(built, StructValueFieldIs(
                         "map_string_message",
                         MapValueIs(MapValueElements(
                             UnorderedElementsAre(Pair(
                                 StringValueIs("keep"),
                                 StructValueIs(StructValueFieldIs(
                                     "bb", IntValueIs(19), descriptor_pool(),
                                     message_factory(), arena())))),
                             descriptor_pool(), message_factory(), arena())),
                         descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(built,
              StructValueFieldIs(
                  "map_string_any",
                  MapValueIs(MapValueElements(
                      UnorderedElementsAre(
                          Pair(StringValueIs("null_any"), IsNullValue()),
                          Pair(StringValueIs("str_any"), StringValueIs("ok"))),
                      descriptor_pool(), message_factory(), arena())),
                  descriptor_pool(), message_factory(), arena()));
}

TEST_F(StructValueBuilderTest, NewValueBuilderBuildsValue) {
  auto builder = common_internal::NewValueBuilder(
      arena(), descriptor_pool(), message_factory(),
      "cel.expr.conformance.proto3.TestAllTypes.NestedMessage");
  ASSERT_THAT(builder, NotNull());
  EXPECT_THAT(builder->SetFieldByName("bb", IntValue(123)),
              IsOkAndHolds(Eq(std::nullopt)));
  ASSERT_OK_AND_ASSIGN(Value val, std::move(*builder).Build());
  EXPECT_THAT(val, StructValueIs(StructValueFieldIs(
                       "bb", IntValueIs(123), descriptor_pool(),
                       message_factory(), arena())));
}

}  // namespace
}  // namespace cel
