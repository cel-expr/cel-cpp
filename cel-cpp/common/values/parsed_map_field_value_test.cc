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

#include <limits>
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
#include "cel-cpp/internal/protobuf_runtime_version.h"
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
using ::testing::AnyOf;
using ::testing::Eq;
using ::testing::IsEmpty;
using ::testing::Optional;
using ::testing::Pair;

using TestAllTypesProto3 = ::cel::expr::conformance::proto3::TestAllTypes;

using ParsedMapFieldValueTest = common_internal::ValueTest<>;

TEST_F(ParsedMapFieldValueTest, Field) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  EXPECT_TRUE(value);
}

TEST_F(ParsedMapFieldValueTest, Kind) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  EXPECT_EQ(value.kind(), ParsedMapFieldValue::kKind);
  EXPECT_EQ(value.kind(), ValueKind::kMap);
}

TEST_F(ParsedMapFieldValueTest, GetTypeName) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  EXPECT_EQ(value.GetTypeName(), ParsedMapFieldValue::kName);
  EXPECT_EQ(value.GetTypeName(), "map");
}

TEST_F(ParsedMapFieldValueTest, GetRuntimeType) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  EXPECT_EQ(value.GetRuntimeType(), MapType());
}

TEST_F(ParsedMapFieldValueTest, DebugString) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  EXPECT_THAT(value.DebugString(), _);
}

TEST_F(ParsedMapFieldValueTest, IsZeroValue) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  EXPECT_TRUE(value.IsZeroValue());
}

TEST_F(ParsedMapFieldValueTest, SerializeToEmpty) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  google::protobuf::io::CordOutputStream output;
  EXPECT_THAT(value.SerializeTo(descriptor_pool(), message_factory(), &output),
              IsOk());
  EXPECT_THAT(std::move(output).Consume(), IsEmpty());
}

TEST_F(ParsedMapFieldValueTest, SerializeTo) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(
          R"pb(map_string_string { key: "foo" value: "bar" })pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_string"), arena());
  google::protobuf::io::CordOutputStream output;
  EXPECT_THAT(value.SerializeTo(descriptor_pool(), message_factory(), &output),
              IsOk());
  google::protobuf::Struct actual;
  EXPECT_TRUE(actual.ParsePartialFromString(std::move(output).Consume()));
  EXPECT_THAT(actual, EqualsTextProto<google::protobuf::Struct>(
                          R"pb(fields {
                                 key: "foo"
                                 value { string_value: "bar" }
                               })pb"));
}

TEST_F(ParsedMapFieldValueTest, ConvertToJson) {
  auto json = DynamicParseTextProto<google::protobuf::Value>(R"pb()pb");
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  EXPECT_THAT(value.ConvertToJson(descriptor_pool(), message_factory(),
                                  cel::to_address(json)),
              IsOk());
  EXPECT_THAT(*json, EqualsTextProto<google::protobuf::Value>(
                         R"pb(struct_value: {})pb"));
}

TEST_F(ParsedMapFieldValueTest, Equal_MapField) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  EXPECT_THAT(
      value.Equal(BoolValue(), descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(
      value.Equal(
          ParsedMapFieldValue(
              DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
              DynamicGetField<TestAllTypesProto3>("map_int32_int32"), arena()),
          descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(true)));
  EXPECT_THAT(
      value.Equal(MapValue(), descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(true)));
}

TEST_F(ParsedMapFieldValueTest, Equal_JsonMap) {
  ParsedMapFieldValue map_value(
      DynamicParseTextProto<TestAllTypesProto3>(
          R"pb(map_string_string { key: "foo" value: "bar" }
               map_string_string { key: "bar" value: "foo" })pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_string"), arena());
  ParsedJsonMapValue json_value(DynamicParseTextProto<google::protobuf::Struct>(
                                    R"pb(
                                      fields {
                                        key: "foo"
                                        value { string_value: "bar" }
                                      }
                                      fields {
                                        key: "bar"
                                        value { string_value: "foo" }
                                      }
                                    )pb"),
                                arena());
  EXPECT_THAT(map_value.Equal(json_value, descriptor_pool(), message_factory(),
                              arena()),
              IsOkAndHolds(BoolValueIs(true)));
  EXPECT_THAT(json_value.Equal(map_value, descriptor_pool(), message_factory(),
                               arena()),
              IsOkAndHolds(BoolValueIs(true)));
}

TEST_F(ParsedMapFieldValueTest, Empty) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  EXPECT_TRUE(value.IsEmpty());
}

TEST_F(ParsedMapFieldValueTest, Size) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb()pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  EXPECT_EQ(value.Size(), 0);
}

TEST_F(ParsedMapFieldValueTest, Get) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_bool { key: "foo" value: false }
        map_string_bool { key: "bar" value: true }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_bool"), arena());
  EXPECT_THAT(
      value.Get(BoolValue(), descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(ErrorValueIs(StatusIs(absl::StatusCode::kNotFound))));
  EXPECT_THAT(value.Get(StringValue::WrapUnsafe("foo"), descriptor_pool(),
                        message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(value.Get(StringValue::WrapUnsafe("bar"), descriptor_pool(),
                        message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));
  EXPECT_THAT(
      value.Get(StringValue::WrapUnsafe("baz"), descriptor_pool(),
                message_factory(), arena()),
      IsOkAndHolds(ErrorValueIs(StatusIs(absl::StatusCode::kNotFound))));
}

TEST_F(ParsedMapFieldValueTest, Find) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_bool { key: "foo" value: false }
        map_string_bool { key: "bar" value: true }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_bool"), arena());
  EXPECT_THAT(
      value.Find(BoolValue(), descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(value.Find(StringValue::WrapUnsafe("foo"), descriptor_pool(),
                         message_factory(), arena()),
              IsOkAndHolds(Optional(BoolValueIs(false))));
  EXPECT_THAT(value.Find(StringValue::WrapUnsafe("bar"), descriptor_pool(),
                         message_factory(), arena()),
              IsOkAndHolds(Optional(BoolValueIs(true))));
  EXPECT_THAT(value.Find(StringValue::WrapUnsafe("baz"), descriptor_pool(),
                         message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));
}

TEST_F(ParsedMapFieldValueTest, FindDoubleKeyConversion) {
  // Lookups on integer-keyed maps coerce double keys following CEL's numeric
  // semantics ({1: 'x'}[1.0] resolves to key 1). A double that is out of range,
  // negative for an unsigned key, or non-finite must be reported as absent
  // rather than narrowed to the key type: converting such a double straight to
  // an integer with static_cast is undefined behaviour.
  ParsedMapFieldValue int64_map(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_int64_int64 { key: 1 value: 100 }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_int64"), arena());
  EXPECT_THAT(int64_map.Find(DoubleValue(1.0), descriptor_pool(),
                             message_factory(), arena()),
              IsOkAndHolds(Optional(IntValueIs(100))));
  EXPECT_THAT(int64_map.Find(DoubleValue(1e19), descriptor_pool(),
                             message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(int64_map.Find(DoubleValue(-1e19), descriptor_pool(),
                             message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      int64_map.Find(DoubleValue(std::numeric_limits<double>::infinity()),
                     descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(
      int64_map.Find(DoubleValue(std::numeric_limits<double>::quiet_NaN()),
                     descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(Eq(std::nullopt)));

  ParsedMapFieldValue uint64_map(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_uint64_uint64 { key: 1 value: 100 }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_uint64_uint64"), arena());
  EXPECT_THAT(uint64_map.Find(DoubleValue(1.0), descriptor_pool(),
                              message_factory(), arena()),
              IsOkAndHolds(Optional(UintValueIs(100))));
  EXPECT_THAT(uint64_map.Find(DoubleValue(-1.0), descriptor_pool(),
                              message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(uint64_map.Find(DoubleValue(1e20), descriptor_pool(),
                              message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));

  ParsedMapFieldValue int32_map(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_int32_int32 { key: 1 value: 100 }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_int32_int32"), arena());
  EXPECT_THAT(int32_map.Find(DoubleValue(1.0), descriptor_pool(),
                             message_factory(), arena()),
              IsOkAndHolds(Optional(IntValueIs(100))));
  EXPECT_THAT(int32_map.Find(DoubleValue(1e19), descriptor_pool(),
                             message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));

  ParsedMapFieldValue uint32_map(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_uint32_uint32 { key: 1 value: 100 }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_uint32_uint32"), arena());
  EXPECT_THAT(uint32_map.Find(DoubleValue(1.0), descriptor_pool(),
                              message_factory(), arena()),
              IsOkAndHolds(Optional(UintValueIs(100))));
  EXPECT_THAT(uint32_map.Find(DoubleValue(-1.0), descriptor_pool(),
                              message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));
  EXPECT_THAT(uint32_map.Find(DoubleValue(1e19), descriptor_pool(),
                              message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));
}

TEST_F(ParsedMapFieldValueTest, Has) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_bool { key: "foo" value: false }
        map_string_bool { key: "bar" value: true }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_bool"), arena());
  EXPECT_THAT(
      value.Has(BoolValue(), descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(value.Has(StringValue::WrapUnsafe("foo"), descriptor_pool(),
                        message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));
  EXPECT_THAT(value.Has(StringValue::WrapUnsafe("bar"), descriptor_pool(),
                        message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));
  EXPECT_THAT(value.Has(StringValue::WrapUnsafe("baz"), descriptor_pool(),
                        message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(false)));
}

TEST_F(ParsedMapFieldValueTest, ListKeys) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_bool { key: "foo" value: false }
        map_string_bool { key: "bar" value: true }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_bool"), arena());
  ASSERT_OK_AND_ASSIGN(
      auto keys, value.ListKeys(descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(keys.Size(), IsOkAndHolds(2));
  EXPECT_THAT(keys.DebugString(),
              AnyOf("[\"foo\", \"bar\"]", "[\"bar\", \"foo\"]"));
  EXPECT_THAT(
      keys.Contains(BoolValue(), descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(keys.Contains(StringValue::WrapUnsafe("bar"), descriptor_pool(),
                            message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));
  EXPECT_THAT(keys.Get(0, descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(AnyOf(StringValueIs("foo"), StringValueIs("bar"))));
  EXPECT_THAT(keys.Get(1, descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(AnyOf(StringValueIs("foo"), StringValueIs("bar"))));
}

TEST_F(ParsedMapFieldValueTest, ForEach_StringBool) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_bool { key: "foo" value: false }
        map_string_bool { key: "bar" value: true }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_bool"), arena());
  std::vector<std::pair<Value, Value>> entries;
  EXPECT_THAT(
      value.ForEach(
          [&](const Value& key, const Value& value) -> absl::StatusOr<bool> {
            entries.push_back(std::pair{std::move(key), std::move(value)});
            return true;
          },
          descriptor_pool(), message_factory(), arena()),
      IsOk());
  EXPECT_THAT(entries, UnorderedElementsAre(
                           Pair(StringValueIs("foo"), BoolValueIs(false)),
                           Pair(StringValueIs("bar"), BoolValueIs(true))));
}

TEST_F(ParsedMapFieldValueTest, ForEach_Int32Double) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_int32_double { key: 1 value: 2 }
        map_int32_double { key: 2 value: 1 }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_int32_double"), arena());
  std::vector<std::pair<Value, Value>> entries;
  EXPECT_THAT(
      value.ForEach(
          [&](const Value& key, const Value& value) -> absl::StatusOr<bool> {
            entries.push_back(std::pair{std::move(key), std::move(value)});
            return true;
          },
          descriptor_pool(), message_factory(), arena()),
      IsOk());
  EXPECT_THAT(entries,
              UnorderedElementsAre(Pair(IntValueIs(1), DoubleValueIs(2)),
                                   Pair(IntValueIs(2), DoubleValueIs(1))));
}

TEST_F(ParsedMapFieldValueTest, ForEach_Int64Float) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_int64_float { key: 1 value: 2 }
        map_int64_float { key: 2 value: 1 }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_int64_float"), arena());
  std::vector<std::pair<Value, Value>> entries;
  EXPECT_THAT(
      value.ForEach(
          [&](const Value& key, const Value& value) -> absl::StatusOr<bool> {
            entries.push_back(std::pair{std::move(key), std::move(value)});
            return true;
          },
          descriptor_pool(), message_factory(), arena()),
      IsOk());
  EXPECT_THAT(entries,
              UnorderedElementsAre(Pair(IntValueIs(1), DoubleValueIs(2)),
                                   Pair(IntValueIs(2), DoubleValueIs(1))));
}

TEST_F(ParsedMapFieldValueTest, ForEach_UInt32UInt64) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_uint32_uint64 { key: 1 value: 2 }
        map_uint32_uint64 { key: 2 value: 1 }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_uint32_uint64"), arena());
  std::vector<std::pair<Value, Value>> entries;
  EXPECT_THAT(
      value.ForEach(
          [&](const Value& key, const Value& value) -> absl::StatusOr<bool> {
            entries.push_back(std::pair{std::move(key), std::move(value)});
            return true;
          },
          descriptor_pool(), message_factory(), arena()),
      IsOk());
  EXPECT_THAT(entries,
              UnorderedElementsAre(Pair(UintValueIs(1), UintValueIs(2)),
                                   Pair(UintValueIs(2), UintValueIs(1))));
}

TEST_F(ParsedMapFieldValueTest, ForEach_UInt64Int32) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_uint64_int32 { key: 1 value: 2 }
        map_uint64_int32 { key: 2 value: 1 }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_uint64_int32"), arena());
  std::vector<std::pair<Value, Value>> entries;
  EXPECT_THAT(
      value.ForEach(
          [&](const Value& key, const Value& value) -> absl::StatusOr<bool> {
            entries.push_back(std::pair{std::move(key), std::move(value)});
            return true;
          },
          descriptor_pool(), message_factory(), arena()),
      IsOk());
  EXPECT_THAT(entries,
              UnorderedElementsAre(Pair(UintValueIs(1), IntValueIs(2)),
                                   Pair(UintValueIs(2), IntValueIs(1))));
}

TEST_F(ParsedMapFieldValueTest, ForEach_BoolUInt32) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_bool_uint32 { key: true value: 2 }
        map_bool_uint32 { key: false value: 1 }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_bool_uint32"), arena());
  std::vector<std::pair<Value, Value>> entries;
  EXPECT_THAT(
      value.ForEach(
          [&](const Value& key, const Value& value) -> absl::StatusOr<bool> {
            entries.push_back(std::pair{std::move(key), std::move(value)});
            return true;
          },
          descriptor_pool(), message_factory(), arena()),
      IsOk());
  EXPECT_THAT(entries,
              UnorderedElementsAre(Pair(BoolValueIs(true), UintValueIs(2)),
                                   Pair(BoolValueIs(false), UintValueIs(1))));
}

TEST_F(ParsedMapFieldValueTest, ForEach_StringString) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_string { key: "foo" value: "bar" }
        map_string_string { key: "bar" value: "foo" }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_string"), arena());
  std::vector<std::pair<Value, Value>> entries;
  EXPECT_THAT(
      value.ForEach(
          [&](const Value& key, const Value& value) -> absl::StatusOr<bool> {
            entries.push_back(std::pair{std::move(key), std::move(value)});
            return true;
          },
          descriptor_pool(), message_factory(), arena()),
      IsOk());
  EXPECT_THAT(entries, UnorderedElementsAre(
                           Pair(StringValueIs("foo"), StringValueIs("bar")),
                           Pair(StringValueIs("bar"), StringValueIs("foo"))));
}

TEST_F(ParsedMapFieldValueTest, ForEach_StringDuration) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_duration {
          key: "foo"
          value: { seconds: 1 nanos: 1 }
        }
        map_string_duration {
          key: "bar"
          value: {}
        }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_duration"), arena());
  std::vector<std::pair<Value, Value>> entries;
  EXPECT_THAT(
      value.ForEach(
          [&](const Value& key, const Value& value) -> absl::StatusOr<bool> {
            entries.push_back(std::pair{std::move(key), std::move(value)});
            return true;
          },
          descriptor_pool(), message_factory(), arena()),
      IsOk());
  EXPECT_THAT(
      entries,
      UnorderedElementsAre(
          Pair(StringValueIs("foo"),
               DurationValueIs(absl::Seconds(1) + absl::Nanoseconds(1))),
          Pair(StringValueIs("bar"), DurationValueIs(absl::ZeroDuration()))));
}

TEST_F(ParsedMapFieldValueTest, ForEach_StringBytes) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_bytes { key: "foo" value: "bar" }
        map_string_bytes { key: "bar" value: "foo" }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_bytes"), arena());
  std::vector<std::pair<Value, Value>> entries;
  EXPECT_THAT(
      value.ForEach(
          [&](const Value& key, const Value& value) -> absl::StatusOr<bool> {
            entries.push_back(std::pair{std::move(key), std::move(value)});
            return true;
          },
          descriptor_pool(), message_factory(), arena()),
      IsOk());
  EXPECT_THAT(entries, UnorderedElementsAre(
                           Pair(StringValueIs("foo"), BytesValueIs("bar")),
                           Pair(StringValueIs("bar"), BytesValueIs("foo"))));
}

TEST_F(ParsedMapFieldValueTest, ForEach_StringEnum) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_enum { key: "foo" value: BAR }
        map_string_enum { key: "bar" value: FOO }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_enum"), arena());
  std::vector<std::pair<Value, Value>> entries;
  EXPECT_THAT(
      value.ForEach(
          [&](const Value& key, const Value& value) -> absl::StatusOr<bool> {
            entries.push_back(std::pair{std::move(key), std::move(value)});
            return true;
          },
          descriptor_pool(), message_factory(), arena()),
      IsOk());
  EXPECT_THAT(entries,
              UnorderedElementsAre(Pair(StringValueIs("foo"), IntValueIs(1)),
                                   Pair(StringValueIs("bar"), IntValueIs(0))));
}

TEST_F(ParsedMapFieldValueTest, ForEach_StringNull) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_null_value { key: "foo" value: NULL_VALUE }
        map_string_null_value { key: "bar" value: NULL_VALUE }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_null_value"), arena());
  std::vector<std::pair<Value, Value>> entries;
  EXPECT_THAT(
      value.ForEach(
          [&](const Value& key, const Value& value) -> absl::StatusOr<bool> {
            entries.push_back(std::pair{std::move(key), std::move(value)});
            return true;
          },
          descriptor_pool(), message_factory(), arena()),
      IsOk());
  EXPECT_THAT(entries,
              UnorderedElementsAre(Pair(StringValueIs("foo"), IsNullValue()),
                                   Pair(StringValueIs("bar"), IsNullValue())));
}

TEST_F(ParsedMapFieldValueTest, NewIterator) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_bool { key: "foo" value: false }
        map_string_bool { key: "bar" value: true }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_bool"), arena());
  ASSERT_OK_AND_ASSIGN(auto iterator, value.NewIterator());
  ASSERT_TRUE(iterator->HasNext());
  EXPECT_THAT(iterator->Next(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(AnyOf(StringValueIs("foo"), StringValueIs("bar"))));
  ASSERT_TRUE(iterator->HasNext());
  EXPECT_THAT(iterator->Next(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(AnyOf(StringValueIs("foo"), StringValueIs("bar"))));
  ASSERT_FALSE(iterator->HasNext());
  EXPECT_THAT(iterator->Next(descriptor_pool(), message_factory(), arena()),
              StatusIs(absl::StatusCode::kFailedPrecondition));
}

TEST_F(ParsedMapFieldValueTest, NewIterator1) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_bool { key: "foo" value: false }
        map_string_bool { key: "bar" value: true }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_bool"), arena());
  ASSERT_OK_AND_ASSIGN(auto iterator, value.NewIterator());
  EXPECT_THAT(iterator->Next1(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(
                  Optional(AnyOf(StringValueIs("foo"), StringValueIs("bar")))));
  EXPECT_THAT(iterator->Next1(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(
                  Optional(AnyOf(StringValueIs("foo"), StringValueIs("bar")))));
  EXPECT_THAT(iterator->Next1(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));
}

TEST_F(ParsedMapFieldValueTest, NewIterator2) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_bool { key: "foo" value: false }
        map_string_bool { key: "bar" value: true }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_bool"), arena());
  ASSERT_OK_AND_ASSIGN(auto iterator, value.NewIterator());
  EXPECT_THAT(iterator->Next2(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(Optional(
                  AnyOf(Pair(StringValueIs("foo"), BoolValueIs(false)),
                        Pair(StringValueIs("bar"), BoolValueIs(true))))));
  EXPECT_THAT(iterator->Next2(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(Optional(
                  AnyOf(Pair(StringValueIs("foo"), BoolValueIs(false)),
                        Pair(StringValueIs("bar"), BoolValueIs(true))))));
  EXPECT_THAT(iterator->Next2(descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(Eq(std::nullopt)));
}

TEST_F(ParsedMapFieldValueTest, CloneDefault) {
  ParsedMapFieldValue value;
  EXPECT_FALSE(value.Clone(arena()));
}

TEST_F(ParsedMapFieldValueTest, CloneSameArena) {
  ParsedMapFieldValue value(
      DynamicParseTextProto<TestAllTypesProto3>(R"pb(
        map_string_string { key: "foo" value: "bar" }
        map_string_string { key: "bar" value: "foo" }
      )pb"),
      DynamicGetField<TestAllTypesProto3>("map_string_string"), arena());
  auto cloned = value.Clone(arena());
  EXPECT_THAT(
      cloned.Equal(value, descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(true)));
}

TEST_F(ParsedMapFieldValueTest, CloneDifferentArena) {
  google::protobuf::Arena other_arena;
  ParsedMapFieldValue value(
      ::cel::internal::DynamicParseTextProto<TestAllTypesProto3>(
          &other_arena,
          R"pb(
            map_string_string { key: "foo" value: "bar" }
            map_string_string { key: "bar" value: "foo" }
          )pb",
          descriptor_pool(), message_factory()),
      DynamicGetField<TestAllTypesProto3>("map_string_string"), &other_arena);
  auto cloned = value.Clone(arena());
  EXPECT_THAT(
      cloned.Equal(value, descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(true)));
  EXPECT_EQ(cloned.Size(), 2);
  EXPECT_THAT(cloned.Get(StringValue::WrapUnsafe("foo"), descriptor_pool(),
                         message_factory(), arena()),
              IsOkAndHolds(StringValueIs("bar")));
  EXPECT_THAT(cloned.Get(StringValue::WrapUnsafe("bar"), descriptor_pool(),
                         message_factory(), arena()),
              IsOkAndHolds(StringValueIs("foo")));
}

TEST_F(ParsedMapFieldValueTest, UnsafeBorrowsMessageEntries) {
  constexpr absl::string_view kLongKey =
      "key that is too big to be inlined into ByteString...";
  const google::protobuf::FieldDescriptor* field =
      TestAllTypesProto3::descriptor()->FindFieldByName("map_string_message");
  ASSERT_NE(field, nullptr);

  auto verify_unsafe = [&](const TestAllTypesProto3& message) {
    const auto map_it =
        message.map_string_message().find(std::string(kLongKey));
    ASSERT_NE(map_it, message.map_string_message().end());
    ParsedMapFieldValue unsafe_value =
        UnsafeParsedMapFieldValue(&message, field);

    ASSERT_OK_AND_ASSIGN(
        std::optional<Value> found,
        unsafe_value.Find(StringValue::WrapUnsafe(kLongKey), descriptor_pool(),
                          message_factory(), arena()));
    ASSERT_TRUE(found.has_value());
    ASSERT_TRUE(found->IsParsedMessage());
    EXPECT_EQ(found->GetParsedMessage().message(), &map_it->second);

    std::string scratch;
    ASSERT_OK_AND_ASSIGN(
        ListValue keys,
        unsafe_value.ListKeys(descriptor_pool(), message_factory(), arena()));
    ASSERT_OK_AND_ASSIGN(
        Value key0, keys.Get(0, descriptor_pool(), message_factory(), arena()));
    ASSERT_TRUE(key0.IsString());
    absl::string_view key0_view = key0.GetString().ToStringView(&scratch);
    EXPECT_EQ(key0_view, kLongKey);
#if CEL_INTERNAL_PROTOBUF_OSS_VERSION_PREREQ(5, 30, 0)
    EXPECT_EQ(key0_view.data(), map_it->first.data());
#endif

    std::vector<std::pair<Value, Value>> entries;
    ASSERT_THAT(
        unsafe_value.ForEach(
            [&](const Value& k, const Value& v) -> absl::StatusOr<bool> {
              entries.emplace_back(k, v);
              return true;
            },
            descriptor_pool(), message_factory(), arena()),
        IsOk());
    ASSERT_EQ(entries.size(), 1);
    ASSERT_TRUE(entries[0].first.IsString());
    absl::string_view foreach_key_view =
        entries[0].first.GetString().ToStringView(&scratch);
    EXPECT_EQ(foreach_key_view, kLongKey);
#if CEL_INTERNAL_PROTOBUF_OSS_VERSION_PREREQ(5, 30, 0)
    EXPECT_EQ(foreach_key_view.data(), map_it->first.data());
#endif
    ASSERT_TRUE(entries[0].second.IsParsedMessage());
    EXPECT_EQ(entries[0].second.GetParsedMessage().message(), &map_it->second);

    ASSERT_OK_AND_ASSIGN(ValueIteratorPtr it_next, unsafe_value.NewIterator());
    ASSERT_OK_AND_ASSIGN(
        Value next_key,
        it_next->Next(descriptor_pool(), message_factory(), arena()));
    ASSERT_TRUE(next_key.IsString());
    absl::string_view next_key_view =
        next_key.GetString().ToStringView(&scratch);
    EXPECT_EQ(next_key_view, kLongKey);
#if CEL_INTERNAL_PROTOBUF_OSS_VERSION_PREREQ(5, 30, 0)
    EXPECT_EQ(next_key_view.data(), map_it->first.data());
#endif

    ASSERT_OK_AND_ASSIGN(ValueIteratorPtr it1, unsafe_value.NewIterator());
    ASSERT_OK_AND_ASSIGN(
        std::optional<Value> next1_key,
        it1->Next1(descriptor_pool(), message_factory(), arena()));
    ASSERT_TRUE(next1_key.has_value());
    ASSERT_TRUE(next1_key->IsString());
    absl::string_view next1_key_view =
        next1_key->GetString().ToStringView(&scratch);
    EXPECT_EQ(next1_key_view, kLongKey);
#if CEL_INTERNAL_PROTOBUF_OSS_VERSION_PREREQ(5, 30, 0)
    EXPECT_EQ(next1_key_view.data(), map_it->first.data());
#endif

    using ValuePair = std::pair<Value, Value>;
    ASSERT_OK_AND_ASSIGN(ValueIteratorPtr it, unsafe_value.NewIterator());
    ASSERT_OK_AND_ASSIGN(
        std::optional<ValuePair> next2,
        it->Next2(descriptor_pool(), message_factory(), arena()));
    ASSERT_TRUE(next2.has_value());
    ASSERT_TRUE(next2->first.IsString());
    absl::string_view iter_key_view =
        next2->first.GetString().ToStringView(&scratch);
    EXPECT_EQ(iter_key_view, kLongKey);
#if CEL_INTERNAL_PROTOBUF_OSS_VERSION_PREREQ(5, 30, 0)
    EXPECT_EQ(iter_key_view.data(), map_it->first.data());
#endif
    ASSERT_TRUE(next2->second.IsParsedMessage());
    EXPECT_EQ(next2->second.GetParsedMessage().message(), &map_it->second);
  };

  // Heap-allocated message (not on `arena()`).
  TestAllTypesProto3 heap_message;
  (*heap_message.mutable_map_string_message())[std::string(kLongKey)].set_bb(
      42);
  verify_unsafe(heap_message);

  // Message allocated on a different arena than `arena()`.
  google::protobuf::Arena other_arena;
  TestAllTypesProto3* other_arena_message =
      google::protobuf::Arena::Create<TestAllTypesProto3>(&other_arena);
  (*other_arena_message->mutable_map_string_message())[std::string(kLongKey)]
      .set_bb(42);
  verify_unsafe(*other_arena_message);

  // Cloning an unsafe value copies onto the target arena.
  ParsedMapFieldValue cloned =
      UnsafeParsedMapFieldValue(other_arena_message, field).Clone(arena());
  ASSERT_OK_AND_ASSIGN(
      std::optional<Value> cloned_entry,
      cloned.Find(StringValue::WrapUnsafe(kLongKey), descriptor_pool(),
                  message_factory(), arena()));
  ASSERT_TRUE(cloned_entry.has_value());
  ASSERT_TRUE(cloned_entry->IsParsedMessage());
  EXPECT_NE(
      cloned_entry->GetParsedMessage().message(),
      &other_arena_message->map_string_message().at(std::string(kLongKey)));
  EXPECT_EQ(cloned_entry->GetParsedMessage().message()->GetArena(), arena());

  // Safe wrapper copies keys and values onto `arena()`.
  const auto heap_map_it =
      heap_message.map_string_message().find(std::string(kLongKey));
  ASSERT_NE(heap_map_it, heap_message.map_string_message().end());
  using ValuePair = std::pair<Value, Value>;
  ParsedMapFieldValue safe_value(&heap_message, field, arena());
  ASSERT_OK_AND_ASSIGN(ValueIteratorPtr safe_it, safe_value.NewIterator());
  ASSERT_OK_AND_ASSIGN(
      std::optional<ValuePair> safe_entry,
      safe_it->Next2(descriptor_pool(), message_factory(), arena()));
  ASSERT_TRUE(safe_entry.has_value());
  ASSERT_TRUE(safe_entry->first.IsString());
  std::string safe_scratch;
  absl::string_view safe_key_view =
      safe_entry->first.GetString().ToStringView(&safe_scratch);
  EXPECT_EQ(safe_key_view, kLongKey);
  EXPECT_NE(safe_key_view.data(), heap_map_it->first.data());
  ASSERT_TRUE(safe_entry->second.IsParsedMessage());
  EXPECT_NE(safe_entry->second.GetParsedMessage().message(),
            &heap_map_it->second);
  EXPECT_EQ(safe_entry->second.GetParsedMessage().message()->GetArena(),
            arena());
}

TEST_F(ParsedMapFieldValueTest, UnsafeBorrowsStringAndBytesValues) {
  constexpr absl::string_view kLongKey =
      "key that is too big to be inlined into ByteString...";
  constexpr absl::string_view kLongString =
      "foo that is too big to be inlined into ByteString...";
  constexpr absl::string_view kLongBytes =
      "bar that is too big to be inlined into ByteString...";

  TestAllTypesProto3 message;
  (*message.mutable_map_string_string())[std::string(kLongKey)] =
      std::string(kLongString);
  (*message.mutable_map_string_bytes())[std::string(kLongKey)] =
      std::string(kLongBytes);

  const google::protobuf::FieldDescriptor* string_field =
      TestAllTypesProto3::descriptor()->FindFieldByName("map_string_string");
  const google::protobuf::FieldDescriptor* bytes_field =
      TestAllTypesProto3::descriptor()->FindFieldByName("map_string_bytes");
  ASSERT_NE(string_field, nullptr);
  ASSERT_NE(bytes_field, nullptr);

  using ValuePair = std::pair<Value, Value>;
  std::string scratch;
  ParsedMapFieldValue unsafe_strings =
      UnsafeParsedMapFieldValue(&message, string_field);
  ASSERT_OK_AND_ASSIGN(ValueIteratorPtr str_it, unsafe_strings.NewIterator());
  ASSERT_OK_AND_ASSIGN(
      std::optional<ValuePair> str_entry,
      str_it->Next2(descriptor_pool(), message_factory(), arena()));
  ASSERT_TRUE(str_entry.has_value());
  ASSERT_TRUE(str_entry->second.IsString());
  absl::string_view str_view =
      str_entry->second.GetString().ToStringView(&scratch);
  EXPECT_EQ(str_view, kLongString);
  EXPECT_EQ(str_view.data(),
            message.map_string_string().at(std::string(kLongKey)).data());

  ParsedMapFieldValue safe_strings(&message, string_field, arena());
  ASSERT_OK_AND_ASSIGN(ValueIteratorPtr safe_str_it,
                       safe_strings.NewIterator());
  ASSERT_OK_AND_ASSIGN(
      std::optional<ValuePair> safe_str_entry,
      safe_str_it->Next2(descriptor_pool(), message_factory(), arena()));
  ASSERT_TRUE(safe_str_entry.has_value());
  ASSERT_TRUE(safe_str_entry->second.IsString());
  absl::string_view safe_str_view =
      safe_str_entry->second.GetString().ToStringView(&scratch);
  EXPECT_EQ(safe_str_view, kLongString);
  EXPECT_NE(safe_str_view.data(),
            message.map_string_string().at(std::string(kLongKey)).data());

  ParsedMapFieldValue unsafe_bytes =
      UnsafeParsedMapFieldValue(&message, bytes_field);
  ASSERT_OK_AND_ASSIGN(ValueIteratorPtr bytes_it, unsafe_bytes.NewIterator());
  ASSERT_OK_AND_ASSIGN(
      std::optional<ValuePair> bytes_entry,
      bytes_it->Next2(descriptor_pool(), message_factory(), arena()));
  ASSERT_TRUE(bytes_entry.has_value());
  ASSERT_TRUE(bytes_entry->second.IsBytes());
  absl::string_view bytes_view =
      bytes_entry->second.GetBytes().ToStringView(&scratch);
  EXPECT_EQ(bytes_view, kLongBytes);
  EXPECT_EQ(bytes_view.data(),
            message.map_string_bytes().at(std::string(kLongKey)).data());

  ParsedMapFieldValue safe_bytes(&message, bytes_field, arena());
  ASSERT_OK_AND_ASSIGN(ValueIteratorPtr safe_bytes_it,
                       safe_bytes.NewIterator());
  ASSERT_OK_AND_ASSIGN(
      std::optional<ValuePair> safe_bytes_entry,
      safe_bytes_it->Next2(descriptor_pool(), message_factory(), arena()));
  ASSERT_TRUE(safe_bytes_entry.has_value());
  ASSERT_TRUE(safe_bytes_entry->second.IsBytes());
  absl::string_view safe_bytes_view =
      safe_bytes_entry->second.GetBytes().ToStringView(&scratch);
  EXPECT_EQ(safe_bytes_view, kLongBytes);
  EXPECT_NE(safe_bytes_view.data(),
            message.map_string_bytes().at(std::string(kLongKey)).data());
}

}  // namespace
}  // namespace cel
