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

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "google/protobuf/struct.pb.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/time/time.h"
#include "cel/expr/conformance/proto3/test_all_types.pb.h"
#include "cel-cpp/common/memory.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/common/value_kind.h"
#include "cel-cpp/common/value_testing.h"
#include "cel-cpp/internal/parse_text_proto.h"
#include "cel-cpp/internal/testing.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/io/zero_copy_stream_impl_lite.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::cel::test::BoolValueIs;
using ::cel::test::BytesValueIs;
using ::cel::test::DoubleValueIs;
using ::cel::test::DurationValueIs;
using ::cel::test::ErrorValueIs;
using ::cel::test::IntValueIs;
using ::cel::test::IsNullValue;
using ::cel::test::StringValueIs;
using ::cel::test::UintValueIs;
using ::testing::_;
using ::testing::ElementsAre;
using ::testing::Eq;
using ::testing::IsEmpty;
using ::testing::Optional;
using ::testing::Pair;

using TestAllTypesProto3 = ::cel::expr::conformance::proto3::TestAllTypes;

using ParsedRepeatedFieldValueTest = common_internal::ValueTest<>;

TEST_F(ParsedRepeatedFieldValueTest, Field) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  EXPECT_TRUE(value);
}

TEST_F(ParsedRepeatedFieldValueTest, Kind) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  EXPECT_EQ(value.kind(), ParsedRepeatedFieldValue::kKind);
  EXPECT_EQ(value.kind(), ValueKind::kList);
}

TEST_F(ParsedRepeatedFieldValueTest, GetTypeName) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  EXPECT_EQ(value.GetTypeName(), ParsedRepeatedFieldValue::kName);
  EXPECT_EQ(value.GetTypeName(), "list");
}

TEST_F(ParsedRepeatedFieldValueTest, GetRuntimeType) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  EXPECT_EQ(value.GetRuntimeType(), ListType());
}

TEST_F(ParsedRepeatedFieldValueTest, DebugString) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  EXPECT_THAT(value.DebugString(), _);
}

TEST_F(ParsedRepeatedFieldValueTest, IsZeroValue) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  EXPECT_TRUE(value.IsZeroValue());
}

TEST_F(ParsedRepeatedFieldValueTest, SerializeTo) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  google::protobuf::io::CordOutputStream output;
  EXPECT_THAT(value.SerializeTo(descriptor_pool(), message_factory(), &output),
              IsOk());
  EXPECT_THAT(std::move(output).Consume(), IsEmpty());
}

TEST_F(ParsedRepeatedFieldValueTest, ConvertToJson) {
  auto json = DynamicParseTextProto<google::protobuf::Value>(R"pb()pb");
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  EXPECT_THAT(value.ConvertToJson(descriptor_pool(), message_factory(),
                                  cel::to_address(json)),
              IsOk());
  EXPECT_THAT(
      *json, EqualsTextProto<google::protobuf::Value>(R"pb(list_value: {})pb"));
}

TEST_F(ParsedRepeatedFieldValueTest, Equal_RepeatedField) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  EXPECT_THAT(
      value.Equal(BoolValue(), descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(
      value.Equal(
          ParsedRepeatedFieldValue(
              DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
              DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena()),
          descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(true)));
  EXPECT_THAT(
      value.Equal(ListValue(), descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(true)));
}

TEST_F(ParsedRepeatedFieldValueTest, Equal_JsonList) {
  ParsedRepeatedFieldValue repeated_value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_int64: 1
                                                     repeated_int64: 0)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  ParsedJsonListValue json_value(
      DynamicParseTextProto<google::protobuf::ListValue>(
          R"pb(
            values { number_value: 1 }
            values { number_value: 0 }
          )pb"),
      arena());
  EXPECT_THAT(repeated_value.Equal(json_value, descriptor_pool(),
                                   message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));
  EXPECT_THAT(json_value.Equal(repeated_value, descriptor_pool(),
                               message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));
}

TEST_F(ParsedRepeatedFieldValueTest, Empty) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  EXPECT_TRUE(value.IsEmpty());
}

TEST_F(ParsedRepeatedFieldValueTest, Size) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  EXPECT_EQ(value.Size(), 0);
}

TEST_F(ParsedRepeatedFieldValueTest, Get) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_bool: false
                                                     repeated_bool: true)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_bool"), arena());
  EXPECT_THAT(value.Get(0, descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(value.Get(1, descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));
  EXPECT_THAT(
      value.Get(2, descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument))));
}

TEST_F(ParsedRepeatedFieldValueTest, ForEach_Bool) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_bool: false
                                                     repeated_bool: true)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_bool"), arena());
  {
    std::vector<Value> values;
    EXPECT_THAT(value.ForEach(
                    [&](const Value& element) -> absl::StatusOr<bool> {
                      values.push_back(element);
                      return true;
                    },
                    descriptor_pool(), message_factory(), arena()),
                IsOk());
    EXPECT_THAT(values, ElementsAre(BoolValueIs(false), BoolValueIs(true)));
  }
  {
    std::vector<Value> values;
    EXPECT_THAT(value.ForEach(
                    [&](size_t, const Value& element) -> absl::StatusOr<bool> {
                      values.push_back(element);
                      return true;
                    },
                    descriptor_pool(), message_factory(), arena()),
                IsOk());
    EXPECT_THAT(values, ElementsAre(BoolValueIs(false), BoolValueIs(true)));
  }
}

TEST_F(ParsedRepeatedFieldValueTest, ForEach_Double) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_double: 1
                                                     repeated_double: 0)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_double"), arena());
  std::vector<Value> values;
  EXPECT_THAT(value.ForEach(
                  [&](const Value& element) -> absl::StatusOr<bool> {
                    values.push_back(element);
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  EXPECT_THAT(values, ElementsAre(DoubleValueIs(1), DoubleValueIs(0)));
}

TEST_F(ParsedRepeatedFieldValueTest, ForEach_Float) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_float: 1
                                                     repeated_float: 0)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_float"), arena());
  std::vector<Value> values;
  EXPECT_THAT(value.ForEach(
                  [&](const Value& element) -> absl::StatusOr<bool> {
                    values.push_back(element);
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  EXPECT_THAT(values, ElementsAre(DoubleValueIs(1), DoubleValueIs(0)));
}

TEST_F(ParsedRepeatedFieldValueTest, ForEach_UInt64) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_uint64: 1
                                                     repeated_uint64: 0)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_uint64"), arena());
  std::vector<Value> values;
  EXPECT_THAT(value.ForEach(
                  [&](const Value& element) -> absl::StatusOr<bool> {
                    values.push_back(element);
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  EXPECT_THAT(values, ElementsAre(UintValueIs(1), UintValueIs(0)));
}

TEST_F(ParsedRepeatedFieldValueTest, ForEach_Int32) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_int32: 1
                                                     repeated_int32: 0)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int32"), arena());
  std::vector<Value> values;
  EXPECT_THAT(value.ForEach(
                  [&](const Value& element) -> absl::StatusOr<bool> {
                    values.push_back(element);
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  EXPECT_THAT(values, ElementsAre(IntValueIs(1), IntValueIs(0)));
}

TEST_F(ParsedRepeatedFieldValueTest, ForEach_UInt32) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_uint32: 1
                                                     repeated_uint32: 0)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_uint32"), arena());
  std::vector<Value> values;
  EXPECT_THAT(value.ForEach(
                  [&](const Value& element) -> absl::StatusOr<bool> {
                    values.push_back(element);
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  EXPECT_THAT(values, ElementsAre(UintValueIs(1), UintValueIs(0)));
}

TEST_F(ParsedRepeatedFieldValueTest, ForEach_Duration) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(
          R"pb(repeated_duration: { seconds: 1 nanos: 1 }
               repeated_duration: {})pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_duration"), arena());
  std::vector<Value> values;
  EXPECT_THAT(value.ForEach(
                  [&](const Value& element) -> absl::StatusOr<bool> {
                    values.push_back(element);
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  EXPECT_THAT(values, ElementsAre(DurationValueIs(absl::Seconds(1) +
                                                  absl::Nanoseconds(1)),
                                  DurationValueIs(absl::ZeroDuration())));
}

TEST_F(ParsedRepeatedFieldValueTest, ForEach_Bytes) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(
          R"pb(repeated_bytes: "bar" repeated_bytes: "foo")pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_bytes"), arena());
  std::vector<Value> values;
  EXPECT_THAT(value.ForEach(
                  [&](const Value& element) -> absl::StatusOr<bool> {
                    values.push_back(element);
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  EXPECT_THAT(values, ElementsAre(BytesValueIs("bar"), BytesValueIs("foo")));
}

TEST_F(ParsedRepeatedFieldValueTest, ForEach_Enum) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(
          R"pb(repeated_nested_enum: BAR repeated_nested_enum: FOO)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_nested_enum"), arena());
  std::vector<Value> values;
  EXPECT_THAT(value.ForEach(
                  [&](const Value& element) -> absl::StatusOr<bool> {
                    values.push_back(element);
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  EXPECT_THAT(values, ElementsAre(IntValueIs(1), IntValueIs(0)));
}

TEST_F(ParsedRepeatedFieldValueTest, ForEach_Null) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_null_value:
                                                         NULL_VALUE
                                                     repeated_null_value:
                                                         NULL_VALUE)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_null_value"), arena());
  std::vector<Value> values;
  EXPECT_THAT(value.ForEach(
                  [&](const Value& element) -> absl::StatusOr<bool> {
                    values.push_back(element);
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  EXPECT_THAT(values, ElementsAre(IsNullValue(), IsNullValue()));
}

TEST_F(ParsedRepeatedFieldValueTest, NewIterator) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_bool: false
                                                     repeated_bool: true)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_bool"), arena());
  ASSERT_OK_AND_ASSIGN(auto iterator, value.NewIterator());
  ASSERT_TRUE(iterator->HasNext());
  EXPECT_THAT(iterator->Next(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(false)));
  ASSERT_TRUE(iterator->HasNext());
  EXPECT_THAT(iterator->Next(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));
  ASSERT_FALSE(iterator->HasNext());
  EXPECT_THAT(iterator->Next(descriptor_pool(), message_factory(), arena()),
              StatusIs(absl::StatusCode::kFailedPrecondition));
}

TEST_F(ParsedRepeatedFieldValueTest, NewIterator1) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_bool: false
                                                     repeated_bool: true)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_bool"), arena());
  ASSERT_OK_AND_ASSIGN(auto iterator, value.NewIterator());
  EXPECT_THAT(iterator->Next1(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(Optional(BoolValueIs(false))));
  EXPECT_THAT(iterator->Next1(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(Optional(BoolValueIs(true))));
  EXPECT_THAT(iterator->Next1(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));
}

TEST_F(ParsedRepeatedFieldValueTest, NewIterator2) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_bool: false
                                                     repeated_bool: true)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_bool"), arena());
  ASSERT_OK_AND_ASSIGN(auto iterator, value.NewIterator());
  EXPECT_THAT(iterator->Next2(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(Optional(Pair(IntValueIs(0), BoolValueIs(false)))));
  EXPECT_THAT(iterator->Next2(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(Optional(Pair(IntValueIs(1), BoolValueIs(true)))));
  EXPECT_THAT(iterator->Next2(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));
}

TEST_F(ParsedRepeatedFieldValueTest, Contains) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_bool: true)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_bool"), arena());
  EXPECT_THAT(value.Contains(BytesValue(), descriptor_pool(), message_factory(),
                             arena()),
              IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(value.Contains(NullValue(), descriptor_pool(), message_factory(),
                             arena()),
              IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(value.Contains(BoolValue(false), descriptor_pool(),
                             message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(value.Contains(BoolValue(true), descriptor_pool(),
                             message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));
  EXPECT_THAT(value.Contains(DoubleValue(0.0), descriptor_pool(),
                             message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(value.Contains(DoubleValue(1.0), descriptor_pool(),
                             message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(value.Contains(StringValue::WrapUnsafe("bar"), descriptor_pool(),
                             message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(value.Contains(StringValue::WrapUnsafe("foo"), descriptor_pool(),
                             message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(
      value.Contains(MapValue(), descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(false)));
}

TEST_F(ParsedRepeatedFieldValueTest, CloneDefault) {
  ParsedRepeatedFieldValue value;
  EXPECT_FALSE(value.Clone(arena()));
}

TEST_F(ParsedRepeatedFieldValueTest, CloneSameArena) {
  ParsedRepeatedFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(repeated_int64: 1
                                                     repeated_int64: 2)pb"),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), arena());
  auto cloned = value.Clone(arena());
  EXPECT_THAT(
      cloned.Equal(value, descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(true)));
}

TEST_F(ParsedRepeatedFieldValueTest, CloneDifferentArenaInt64) {
  google::protobuf::Arena other_arena;
  ParsedRepeatedFieldValue value(
      ::cel::internal::DynamicParseTextProto<TestAllTypesProto3>(
          &other_arena, R"pb(repeated_int64: 1 repeated_int64: 2)pb",
          descriptor_pool(), message_factory()),
      DynamicGetField<TestAllTypesProto3>("repeated_int64"), &other_arena);
  auto cloned = value.Clone(arena());
  EXPECT_THAT(
      cloned.Equal(value, descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(true)));
  EXPECT_EQ(cloned.Size(), 2);
  EXPECT_THAT(cloned.Get(0, descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(IntValueIs(1)));
  EXPECT_THAT(cloned.Get(1, descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(IntValueIs(2)));
}

TEST_F(ParsedRepeatedFieldValueTest, CloneDifferentArenaString) {
  google::protobuf::Arena other_arena;
  ParsedRepeatedFieldValue value(
      ::cel::internal::DynamicParseTextProto<TestAllTypesProto3>(
          &other_arena, R"pb(repeated_string: "foo" repeated_string: "bar")pb",
          descriptor_pool(), message_factory()),
      DynamicGetField<TestAllTypesProto3>("repeated_string"), &other_arena);
  auto cloned = value.Clone(arena());
  EXPECT_THAT(
      cloned.Equal(value, descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(true)));
  EXPECT_EQ(cloned.Size(), 2);
  EXPECT_THAT(cloned.Get(0, descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(StringValueIs("foo")));
  EXPECT_THAT(cloned.Get(1, descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(StringValueIs("bar")));
}

TEST_F(ParsedRepeatedFieldValueTest, CloneDifferentArenaMessage) {
  google::protobuf::Arena other_arena;
  ParsedRepeatedFieldValue value(
      ::cel::internal::DynamicParseTextProto<TestAllTypesProto3>(
          &other_arena,
          R"pb(repeated_nested_message: { bb: 1 }
               repeated_nested_message: { bb: 2 })pb",
          descriptor_pool(), message_factory()),
      DynamicGetField<TestAllTypesProto3>("repeated_nested_message"),
      &other_arena);
  auto cloned = value.Clone(arena());
  EXPECT_THAT(
      cloned.Equal(value, descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(true)));
  EXPECT_EQ(cloned.Size(), 2);
}

TEST_F(ParsedRepeatedFieldValueTest, UnsafeBorrowsMessageElements) {
  const google::protobuf::FieldDescriptor* field =
      TestAllTypesProto3::descriptor()->FindFieldByName(
          "repeated_nested_message");
  ASSERT_NE(field, nullptr);

  auto verify_unsafe = [&](const TestAllTypesProto3& message) {
    ParsedRepeatedFieldValue unsafe_value =
        UnsafeParsedRepeatedFieldValue(&message, field);

    ASSERT_OK_AND_ASSIGN(
        Value got,
        unsafe_value.Get(0, descriptor_pool(), message_factory(), arena()));
    ASSERT_TRUE(got.IsParsedMessage());
    EXPECT_EQ(got.GetParsedMessage().message(),
              &message.repeated_nested_message(0));

    std::vector<Value> foreach_values;
    ASSERT_THAT(unsafe_value.ForEach(
                    [&](const Value& element) -> absl::StatusOr<bool> {
                      foreach_values.push_back(element);
                      return true;
                    },
                    descriptor_pool(), message_factory(), arena()),
                IsOk());
    ASSERT_EQ(foreach_values.size(), 1);
    ASSERT_TRUE(foreach_values[0].IsParsedMessage());
    EXPECT_EQ(foreach_values[0].GetParsedMessage().message(),
              &message.repeated_nested_message(0));

    ASSERT_OK_AND_ASSIGN(ValueIteratorPtr it, unsafe_value.NewIterator());
    ASSERT_OK_AND_ASSIGN(Value next_val, it->Next(descriptor_pool(),
                                                  message_factory(), arena()));
    ASSERT_TRUE(next_val.IsParsedMessage());
    EXPECT_EQ(next_val.GetParsedMessage().message(),
              &message.repeated_nested_message(0));

    ASSERT_OK_AND_ASSIGN(ValueIteratorPtr it1, unsafe_value.NewIterator());
    ASSERT_OK_AND_ASSIGN(
        std::optional<Value> next1_val,
        it1->Next1(descriptor_pool(), message_factory(), arena()));
    ASSERT_TRUE(next1_val.has_value());
    ASSERT_TRUE(next1_val->IsParsedMessage());
    EXPECT_EQ(next1_val->GetParsedMessage().message(),
              &message.repeated_nested_message(0));

    using ValuePair = std::pair<Value, Value>;
    ASSERT_OK_AND_ASSIGN(ValueIteratorPtr it2, unsafe_value.NewIterator());
    ASSERT_OK_AND_ASSIGN(
        std::optional<ValuePair> next2_val,
        it2->Next2(descriptor_pool(), message_factory(), arena()));
    ASSERT_TRUE(next2_val.has_value());
    ASSERT_TRUE(next2_val->second.IsParsedMessage());
    EXPECT_EQ(next2_val->second.GetParsedMessage().message(),
              &message.repeated_nested_message(0));

    TestAllTypesProto3::NestedMessage needle;
    needle.set_bb(42);
    Value needle_val = Value::WrapMessageUnsafe(&needle, descriptor_pool(),
                                                message_factory(), arena());
    google::protobuf::Arena contains_arena;
    EXPECT_THAT(unsafe_value.Contains(needle_val, descriptor_pool(),
                                      message_factory(), &contains_arena),
                IsOkAndHolds(BoolValueIs(true)));
    EXPECT_EQ(contains_arena.SpaceUsed(), 0);
  };

  // Heap-allocated message (not on `arena()`).
  TestAllTypesProto3 heap_message;
  heap_message.add_repeated_nested_message()->set_bb(42);
  verify_unsafe(heap_message);

  // Message allocated on a different arena than `arena()`.
  google::protobuf::Arena other_arena;
  TestAllTypesProto3* other_arena_message =
      google::protobuf::Arena::Create<TestAllTypesProto3>(&other_arena);
  other_arena_message->add_repeated_nested_message()->set_bb(42);
  verify_unsafe(*other_arena_message);

  // Cloning an unsafe value copies onto the target arena.
  ParsedRepeatedFieldValue cloned =
      UnsafeParsedRepeatedFieldValue(other_arena_message, field).Clone(arena());
  ASSERT_OK_AND_ASSIGN(
      Value cloned_elem,
      cloned.Get(0, descriptor_pool(), message_factory(), arena()));
  ASSERT_TRUE(cloned_elem.IsParsedMessage());
  EXPECT_NE(cloned_elem.GetParsedMessage().message(),
            &other_arena_message->repeated_nested_message(0));
  EXPECT_EQ(cloned_elem.GetParsedMessage().message()->GetArena(), arena());

  // Safe wrapper copies onto `arena()`.
  ParsedRepeatedFieldValue safe_value(&heap_message, field, arena());
  ASSERT_OK_AND_ASSIGN(ValueIteratorPtr safe_it, safe_value.NewIterator());
  ASSERT_OK_AND_ASSIGN(
      Value safe_elem,
      safe_it->Next(descriptor_pool(), message_factory(), arena()));
  ASSERT_TRUE(safe_elem.IsParsedMessage());
  EXPECT_NE(safe_elem.GetParsedMessage().message(),
            &heap_message.repeated_nested_message(0));
  EXPECT_EQ(safe_elem.GetParsedMessage().message()->GetArena(), arena());

  TestAllTypesProto3::NestedMessage safe_needle;
  safe_needle.set_bb(42);
  Value safe_needle_val = Value::WrapMessageUnsafe(
      &safe_needle, descriptor_pool(), message_factory(), arena());
  google::protobuf::Arena safe_contains_arena;
  EXPECT_THAT(safe_value.Contains(safe_needle_val, descriptor_pool(),
                                  message_factory(), &safe_contains_arena),
              IsOkAndHolds(BoolValueIs(true)));
  EXPECT_GT(safe_contains_arena.SpaceUsed(), 0);
}

TEST_F(ParsedRepeatedFieldValueTest, UnsafeBorrowsStringAndBytesElements) {
  constexpr absl::string_view kLongString =
      "foo that is too big to be inlined into ByteString...";
  constexpr absl::string_view kLongBytes =
      "bar that is too big to be inlined into ByteString...";

  TestAllTypesProto3 message;
  message.add_repeated_string(std::string(kLongString));
  message.add_repeated_bytes(std::string(kLongBytes));

  const google::protobuf::FieldDescriptor* string_field =
      TestAllTypesProto3::descriptor()->FindFieldByName("repeated_string");
  const google::protobuf::FieldDescriptor* bytes_field =
      TestAllTypesProto3::descriptor()->FindFieldByName("repeated_bytes");
  ASSERT_NE(string_field, nullptr);
  ASSERT_NE(bytes_field, nullptr);

  // Unsafe string iteration aliases the message's string buffer.
  ParsedRepeatedFieldValue unsafe_strings =
      UnsafeParsedRepeatedFieldValue(&message, string_field);
  ASSERT_OK_AND_ASSIGN(ValueIteratorPtr str_it, unsafe_strings.NewIterator());
  ASSERT_OK_AND_ASSIGN(
      Value str_elem,
      str_it->Next(descriptor_pool(), message_factory(), arena()));
  ASSERT_TRUE(str_elem.IsString());
  std::string scratch;
  absl::string_view str_view = str_elem.GetString().ToStringView(&scratch);
  EXPECT_EQ(str_view, kLongString);
  EXPECT_EQ(str_view.data(), message.repeated_string(0).data());

  // Safe string iteration copies onto `arena()`.
  ParsedRepeatedFieldValue safe_strings(&message, string_field, arena());
  ASSERT_OK_AND_ASSIGN(ValueIteratorPtr safe_str_it,
                       safe_strings.NewIterator());
  ASSERT_OK_AND_ASSIGN(
      Value safe_str_elem,
      safe_str_it->Next(descriptor_pool(), message_factory(), arena()));
  ASSERT_TRUE(safe_str_elem.IsString());
  absl::string_view safe_str_view =
      safe_str_elem.GetString().ToStringView(&scratch);
  EXPECT_EQ(safe_str_view, kLongString);
  EXPECT_NE(safe_str_view.data(), message.repeated_string(0).data());

  // Unsafe bytes iteration aliases the message's bytes buffer.
  ParsedRepeatedFieldValue unsafe_bytes =
      UnsafeParsedRepeatedFieldValue(&message, bytes_field);
  ASSERT_OK_AND_ASSIGN(ValueIteratorPtr bytes_it, unsafe_bytes.NewIterator());
  ASSERT_OK_AND_ASSIGN(
      Value bytes_elem,
      bytes_it->Next(descriptor_pool(), message_factory(), arena()));
  ASSERT_TRUE(bytes_elem.IsBytes());
  absl::string_view bytes_view = bytes_elem.GetBytes().ToStringView(&scratch);
  EXPECT_EQ(bytes_view, kLongBytes);
  EXPECT_EQ(bytes_view.data(), message.repeated_bytes(0).data());

  // Safe bytes iteration copies onto `arena()`.
  ParsedRepeatedFieldValue safe_bytes(&message, bytes_field, arena());
  ASSERT_OK_AND_ASSIGN(ValueIteratorPtr safe_bytes_it,
                       safe_bytes.NewIterator());
  ASSERT_OK_AND_ASSIGN(
      Value safe_bytes_elem,
      safe_bytes_it->Next(descriptor_pool(), message_factory(), arena()));
  ASSERT_TRUE(safe_bytes_elem.IsBytes());
  absl::string_view safe_bytes_view =
      safe_bytes_elem.GetBytes().ToStringView(&scratch);
  EXPECT_EQ(safe_bytes_view, kLongBytes);
  EXPECT_NE(safe_bytes_view.data(), message.repeated_bytes(0).data());
}

}  // namespace
}  // namespace cel
