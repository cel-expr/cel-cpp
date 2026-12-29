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

#include "cel-cpp/extensions/protobuf/value.h"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "google/protobuf/any.pb.h"
#include "google/protobuf/duration.pb.h"
#include "google/protobuf/struct.pb.h"
#include "google/protobuf/timestamp.pb.h"
#include "google/protobuf/wrappers.pb.h"
#include "absl/log/absl_check.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/time/time.h"
#include "cel/expr/conformance/proto2/test_all_types.pb.h"
#include "cel-cpp/base/attribute.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/common/value_kind.h"
#include "cel-cpp/common/value_testing.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/testutil/test_external_extensions_descriptor_set.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/dynamic_message.h"
#include "google/protobuf/message.h"
#include "google/protobuf/text_format.h"

namespace cel::extensions {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::cel::expr::conformance::proto2::TestAllTypes;
using ::cel::test::BoolValueIs;
using ::cel::test::BytesValueIs;
using ::cel::test::DoubleValueIs;
using ::cel::test::DurationValueIs;
using ::cel::test::ErrorValueIs;
using ::cel::test::IntValueIs;
using ::cel::test::ListValueIs;
using ::cel::test::MapValueIs;
using ::cel::test::StringValueIs;
using ::cel::test::StructValueFieldHas;
using ::cel::test::StructValueFieldIs;
using ::cel::test::StructValueIs;
using ::cel::test::TimestampValueIs;
using ::cel::test::UintValueIs;
using ::cel::test::ValueKindIs;
using ::testing::_;
using ::testing::ElementsAre;
using ::testing::Eq;
using ::testing::HasSubstr;
using ::testing::IsTrue;
using ::testing::Pair;
using ::testing::UnorderedElementsAre;

template <typename T>
T ParseTextOrDie(absl::string_view text) {
  T proto;
  ABSL_CHECK(google::protobuf::TextFormat::ParseFromString(text, &proto));
  return proto;
}

using ProtoValueTest = common_internal::ValueTest<>;

class ProtoValueWrapTest : public ProtoValueTest {};

TEST_F(ProtoValueWrapTest, ProtoBoolValueToValue) {
  google::protobuf::BoolValue message;
  message.set_value(true);
  EXPECT_THAT(ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                                  arena()),
              IsOkAndHolds(BoolValueIs(Eq(true))));
  EXPECT_THAT(ProtoMessageToValue(std::move(message), descriptor_pool(),
                                  message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(Eq(true))));
}

TEST_F(ProtoValueWrapTest, ProtoInt32ValueToValue) {
  google::protobuf::Int32Value message;
  message.set_value(1);
  EXPECT_THAT(ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                                  arena()),
              IsOkAndHolds(IntValueIs(Eq(1))));
  EXPECT_THAT(ProtoMessageToValue(std::move(message), descriptor_pool(),
                                  message_factory(), arena()),
              IsOkAndHolds(IntValueIs(Eq(1))));
}

TEST_F(ProtoValueWrapTest, ProtoInt64ValueToValue) {
  google::protobuf::Int64Value message;
  message.set_value(1);
  EXPECT_THAT(ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                                  arena()),
              IsOkAndHolds(IntValueIs(Eq(1))));
  EXPECT_THAT(ProtoMessageToValue(std::move(message), descriptor_pool(),
                                  message_factory(), arena()),
              IsOkAndHolds(IntValueIs(Eq(1))));
}

TEST_F(ProtoValueWrapTest, ProtoUInt32ValueToValue) {
  google::protobuf::UInt32Value message;
  message.set_value(1);
  EXPECT_THAT(ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                                  arena()),
              IsOkAndHolds(UintValueIs(Eq(1))));
  EXPECT_THAT(ProtoMessageToValue(std::move(message), descriptor_pool(),
                                  message_factory(), arena()),
              IsOkAndHolds(UintValueIs(Eq(1))));
}

TEST_F(ProtoValueWrapTest, ProtoUInt64ValueToValue) {
  google::protobuf::UInt64Value message;
  message.set_value(1);
  EXPECT_THAT(ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                                  arena()),
              IsOkAndHolds(UintValueIs(Eq(1))));
  EXPECT_THAT(ProtoMessageToValue(std::move(message), descriptor_pool(),
                                  message_factory(), arena()),
              IsOkAndHolds(UintValueIs(Eq(1))));
}

TEST_F(ProtoValueWrapTest, ProtoFloatValueToValue) {
  google::protobuf::FloatValue message;
  message.set_value(1);
  EXPECT_THAT(ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                                  arena()),
              IsOkAndHolds(DoubleValueIs(Eq(1))));
  EXPECT_THAT(ProtoMessageToValue(std::move(message), descriptor_pool(),
                                  message_factory(), arena()),
              IsOkAndHolds(DoubleValueIs(Eq(1))));
}

TEST_F(ProtoValueWrapTest, ProtoDoubleValueToValue) {
  google::protobuf::DoubleValue message;
  message.set_value(1);
  EXPECT_THAT(ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                                  arena()),
              IsOkAndHolds(DoubleValueIs(Eq(1))));
  EXPECT_THAT(ProtoMessageToValue(std::move(message), descriptor_pool(),
                                  message_factory(), arena()),
              IsOkAndHolds(DoubleValueIs(Eq(1))));
}

TEST_F(ProtoValueWrapTest, ProtoBytesValueToValue) {
  google::protobuf::BytesValue message;
  message.set_value("foo");
  EXPECT_THAT(ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                                  arena()),
              IsOkAndHolds(BytesValueIs(Eq("foo"))));
  EXPECT_THAT(ProtoMessageToValue(std::move(message), descriptor_pool(),
                                  message_factory(), arena()),
              IsOkAndHolds(BytesValueIs(Eq("foo"))));
}

TEST_F(ProtoValueWrapTest, ProtoStringValueToValue) {
  google::protobuf::StringValue message;
  message.set_value("foo");
  EXPECT_THAT(ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                                  arena()),
              IsOkAndHolds(StringValueIs(Eq("foo"))));
  EXPECT_THAT(ProtoMessageToValue(std::move(message), descriptor_pool(),
                                  message_factory(), arena()),
              IsOkAndHolds(StringValueIs(Eq("foo"))));
}

TEST_F(ProtoValueWrapTest, ProtoDurationToValue) {
  google::protobuf::Duration message;
  message.set_seconds(1);
  message.set_nanos(1);
  EXPECT_THAT(ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                                  arena()),
              IsOkAndHolds(DurationValueIs(
                  Eq(absl::Seconds(1) + absl::Nanoseconds(1)))));
  EXPECT_THAT(ProtoMessageToValue(std::move(message), descriptor_pool(),
                                  message_factory(), arena()),
              IsOkAndHolds(DurationValueIs(
                  Eq(absl::Seconds(1) + absl::Nanoseconds(1)))));
}

TEST_F(ProtoValueWrapTest, ProtoTimestampToValue) {
  google::protobuf::Timestamp message;
  message.set_seconds(1);
  message.set_nanos(1);
  EXPECT_THAT(
      ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                          arena()),
      IsOkAndHolds(TimestampValueIs(
          Eq(absl::UnixEpoch() + absl::Seconds(1) + absl::Nanoseconds(1)))));
  EXPECT_THAT(
      ProtoMessageToValue(std::move(message), descriptor_pool(),
                          message_factory(), arena()),
      IsOkAndHolds(TimestampValueIs(
          Eq(absl::UnixEpoch() + absl::Seconds(1) + absl::Nanoseconds(1)))));
}

TEST_F(ProtoValueWrapTest, ProtoMessageToValue) {
  TestAllTypes message;
  EXPECT_THAT(ProtoMessageToValue(message, descriptor_pool(), message_factory(),
                                  arena()),
              IsOkAndHolds(ValueKindIs(Eq(ValueKind::kStruct))));
  EXPECT_THAT(ProtoMessageToValue(std::move(message), descriptor_pool(),
                                  message_factory(), arena()),
              IsOkAndHolds(ValueKindIs(Eq(ValueKind::kStruct))));
}

TEST_F(ProtoValueWrapTest, GetFieldByName) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(single_int32: 1,
                                   single_int64: 1
                                   single_uint32: 1
                                   single_uint64: 1
                                   single_float: 1
                                   single_double: 1
                                   single_bool: true
                                   single_string: "foo"
                                   single_bytes: "foo")pb"),
                          descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(value, StructValueIs(StructValueFieldIs(
                         "single_int32", IntValueIs(Eq(1)), descriptor_pool(),
                         message_factory(), arena())));
  EXPECT_THAT(value,
              StructValueIs(StructValueFieldHas("single_int32", IsTrue())));
  EXPECT_THAT(value, StructValueIs(StructValueFieldIs(
                         "single_int64", IntValueIs(Eq(1)), descriptor_pool(),
                         message_factory(), arena())));
  EXPECT_THAT(value,
              StructValueIs(StructValueFieldHas("single_int64", IsTrue())));
  EXPECT_THAT(value, StructValueIs(StructValueFieldIs(
                         "single_uint32", UintValueIs(Eq(1)), descriptor_pool(),
                         message_factory(), arena())));
  EXPECT_THAT(value,
              StructValueIs(StructValueFieldHas("single_uint32", IsTrue())));
  EXPECT_THAT(value, StructValueIs(StructValueFieldIs(
                         "single_uint64", UintValueIs(Eq(1)), descriptor_pool(),
                         message_factory(), arena())));
  EXPECT_THAT(value,
              StructValueIs(StructValueFieldHas("single_uint64", IsTrue())));
}

TEST_F(ProtoValueWrapTest, GetFieldNoSuchField) {
  ASSERT_OK_AND_ASSIGN(
      auto value, ProtoMessageToValue(
                      ParseTextOrDie<TestAllTypes>(R"pb(single_int32: 1)pb"),
                      descriptor_pool(), message_factory(), arena()));
  ASSERT_THAT(value, StructValueIs(_));

  StructValue struct_value = value.GetStruct();
  EXPECT_THAT(struct_value.GetFieldByName("does_not_exist", descriptor_pool(),
                                          message_factory(), arena()),
              IsOkAndHolds(ErrorValueIs(StatusIs(absl::StatusCode::kNotFound,
                                                 HasSubstr("no_such_field")))));
}

TEST_F(ProtoValueWrapTest, GetFieldByNumber) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(single_int32: 1,
                                   single_int64: 2
                                   single_uint32: 3
                                   single_uint64: 4
                                   single_float: 1.25
                                   single_double: 1.5
                                   single_bool: true
                                   single_string: "foo"
                                   single_bytes: "foo")pb"),
                          descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(value, StructValueIs(_));
  StructValue struct_value = value.GetStruct();

  EXPECT_THAT(struct_value.GetFieldByNumber(
                  TestAllTypes::kSingleInt32FieldNumber, descriptor_pool(),
                  message_factory(), arena()),
              IsOkAndHolds(IntValueIs(1)));
  EXPECT_THAT(struct_value.GetFieldByNumber(
                  TestAllTypes::kSingleInt64FieldNumber, descriptor_pool(),
                  message_factory(), arena()),
              IsOkAndHolds(IntValueIs(2)));
  EXPECT_THAT(struct_value.GetFieldByNumber(
                  TestAllTypes::kSingleUint32FieldNumber, descriptor_pool(),
                  message_factory(), arena()),
              IsOkAndHolds(UintValueIs(3)));
  EXPECT_THAT(struct_value.GetFieldByNumber(
                  TestAllTypes::kSingleUint64FieldNumber, descriptor_pool(),
                  message_factory(), arena()),
              IsOkAndHolds(UintValueIs(4)));

  EXPECT_THAT(struct_value.GetFieldByNumber(
                  TestAllTypes::kSingleFloatFieldNumber, descriptor_pool(),
                  message_factory(), arena()),
              IsOkAndHolds(DoubleValueIs(1.25)));

  EXPECT_THAT(struct_value.GetFieldByNumber(
                  TestAllTypes::kSingleDoubleFieldNumber, descriptor_pool(),
                  message_factory(), arena()),
              IsOkAndHolds(DoubleValueIs(1.5)));

  EXPECT_THAT(struct_value.GetFieldByNumber(
                  TestAllTypes::kSingleBoolFieldNumber, descriptor_pool(),
                  message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));

  EXPECT_THAT(struct_value.GetFieldByNumber(
                  TestAllTypes::kSingleStringFieldNumber, descriptor_pool(),
                  message_factory(), arena()),
              IsOkAndHolds(StringValueIs("foo")));

  EXPECT_THAT(struct_value.GetFieldByNumber(
                  TestAllTypes::kSingleBytesFieldNumber, descriptor_pool(),
                  message_factory(), arena()),
              IsOkAndHolds(BytesValueIs("foo")));
}

TEST_F(ProtoValueWrapTest, GetFieldByNumberNoSuchField) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(single_int32: 1,
                                   single_int64: 2
                                   single_uint32: 3
                                   single_uint64: 4
                                   single_float: 1.25
                                   single_double: 1.5
                                   single_bool: true
                                   single_string: "foo"
                                   single_bytes: "foo")pb"),
                          descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(value, StructValueIs(_));
  StructValue struct_value = value.GetStruct();

  EXPECT_THAT(struct_value.GetFieldByNumber(999, descriptor_pool(),
                                            message_factory(), arena()),
              IsOkAndHolds(ErrorValueIs(StatusIs(absl::StatusCode::kNotFound,
                                                 HasSubstr("no_such_field")))));

  // Out of range.
  EXPECT_THAT(struct_value.GetFieldByNumber(0x1ffffffff, descriptor_pool(),
                                            message_factory(), arena()),
              IsOkAndHolds(ErrorValueIs(StatusIs(absl::StatusCode::kNotFound,
                                                 HasSubstr("no_such_field")))));
}

TEST_F(ProtoValueWrapTest, HasFieldByNumber) {
  ASSERT_OK_AND_ASSIGN(
      auto value, ProtoMessageToValue(
                      ParseTextOrDie<TestAllTypes>(R"pb(single_int32: 1,
                                                        single_int64: 2)pb"),
                      descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(value, StructValueIs(_));
  StructValue struct_value = value.GetStruct();

  EXPECT_THAT(
      struct_value.HasFieldByNumber(TestAllTypes::kSingleInt32FieldNumber),
      IsOkAndHolds(BoolValue(true)));
  EXPECT_THAT(
      struct_value.HasFieldByNumber(TestAllTypes::kSingleInt64FieldNumber),
      IsOkAndHolds(BoolValue(true)));
  EXPECT_THAT(
      struct_value.HasFieldByNumber(TestAllTypes::kSingleStringFieldNumber),
      IsOkAndHolds(BoolValue(false)));
  EXPECT_THAT(
      struct_value.HasFieldByNumber(TestAllTypes::kSingleBytesFieldNumber),
      IsOkAndHolds(BoolValue(false)));
}

TEST_F(ProtoValueWrapTest, HasFieldByNumberNoSuchField) {
  ASSERT_OK_AND_ASSIGN(
      auto value, ProtoMessageToValue(
                      ParseTextOrDie<TestAllTypes>(R"pb(single_int32: 1,
                                                        single_int64: 2)pb"),
                      descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(value, StructValueIs(_));
  StructValue struct_value = value.GetStruct();

  // Has returns a status directly instead of a CEL error as in Get.
  EXPECT_THAT(
      struct_value.HasFieldByNumber(999),
      StatusIs(absl::StatusCode::kNotFound, HasSubstr("no_such_field")));
  EXPECT_THAT(
      struct_value.HasFieldByNumber(0x1ffffffff),
      StatusIs(absl::StatusCode::kNotFound, HasSubstr("no_such_field")));
}

TEST_F(ProtoValueWrapTest, ProtoMessageEqual) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(single_int32: 1, single_int64: 2
                              )pb"),
                          descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(
      auto value2,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(single_int32: 1, single_int64: 2
                              )pb"),
                          descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(value.Equal(value, descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));
  EXPECT_THAT(
      value2.Equal(value, descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(true)));
}

TEST_F(ProtoValueWrapTest, ProtoMessageEqualFalse) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(single_int32: 1, single_int64: 2
                              )pb"),
                          descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(
      auto value2,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(single_int32: 2, single_int64: 1
                              )pb"),
                          descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(
      value2.Equal(value, descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(false)));
}

TEST_F(ProtoValueWrapTest, ProtoMessageForEachField) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(single_int32: 1, single_int64: 2
                              )pb"),
                          descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(value, StructValueIs(_));
  StructValue struct_value = value.GetStruct();

  std::vector<std::string> fields;
  auto cb = [&fields](absl::string_view field,
                      const Value&) -> absl::StatusOr<bool> {
    fields.push_back(std::string(field));
    return true;
  };
  ASSERT_THAT(struct_value.ForEachField(cb, descriptor_pool(),
                                        message_factory(), arena()),
              IsOk());
  EXPECT_THAT(fields, UnorderedElementsAre("single_int32", "single_int64"));
}

TEST_F(ProtoValueWrapTest, ProtoMessageQualify) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(
                                standalone_message { bb: 42 }
                              )pb"),
                          descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(value, StructValueIs(_));
  StructValue struct_value = value.GetStruct();

  std::vector<SelectQualifier> qualifiers{
      FieldSpecifier{TestAllTypes::kStandaloneMessageFieldNumber,
                     "standalone_message"},
      FieldSpecifier{TestAllTypes::NestedMessage::kBbFieldNumber, "bb"}};

  Value scratch;
  int count;
  EXPECT_THAT(
      struct_value.Qualify(qualifiers,
                           /*presence_test=*/false, descriptor_pool(),
                           message_factory(), arena(), &scratch, &count),
      IsOk());

  EXPECT_THAT(scratch, IntValueIs(42));
}

TEST_F(ProtoValueWrapTest, ProtoMessageQualifyHas) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(
                                standalone_message { bb: 42 }
                              )pb"),
                          descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(value, StructValueIs(_));
  StructValue struct_value = value.GetStruct();

  std::vector<SelectQualifier> qualifiers{
      FieldSpecifier{TestAllTypes::kStandaloneMessageFieldNumber,
                     "standalone_message"},
      FieldSpecifier{TestAllTypes::NestedMessage::kBbFieldNumber, "bb"}};

  Value scratch;
  int count;
  EXPECT_THAT(
      struct_value.Qualify(qualifiers,
                           /*presence_test=*/true, descriptor_pool(),
                           message_factory(), arena(), &scratch, &count),
      IsOk());

  EXPECT_THAT(scratch, BoolValueIs(true));
}

TEST_F(ProtoValueWrapTest, ProtoInt64MapListKeys) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(
                                map_int64_int64 { key: 10 value: 20 })pb"),
                          descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(auto map_value, value.GetStruct().GetFieldByName(
                                           "map_int64_int64", descriptor_pool(),
                                           message_factory(), arena()));

  ASSERT_THAT(map_value, MapValueIs(_));

  ASSERT_OK_AND_ASSIGN(ListValue key_set,
                       map_value.GetMap().ListKeys(descriptor_pool(),
                                                   message_factory(), arena()));

  EXPECT_THAT(key_set.Size(), IsOkAndHolds(1));

  ASSERT_OK_AND_ASSIGN(Value key0, key_set.Get(0, descriptor_pool(),
                                               message_factory(), arena()));

  EXPECT_THAT(key0, IntValueIs(10));
}

TEST_F(ProtoValueWrapTest, ProtoInt32MapListKeys) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(
                                map_int32_int64 { key: 10 value: 20 })pb"),
                          descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(auto map_value, value.GetStruct().GetFieldByName(
                                           "map_int32_int64", descriptor_pool(),
                                           message_factory(), arena()));

  ASSERT_THAT(map_value, MapValueIs(_));

  ASSERT_OK_AND_ASSIGN(ListValue key_set,
                       map_value.GetMap().ListKeys(descriptor_pool(),
                                                   message_factory(), arena()));

  EXPECT_THAT(key_set.Size(), IsOkAndHolds(1));

  ASSERT_OK_AND_ASSIGN(Value key0, key_set.Get(0, descriptor_pool(),
                                               message_factory(), arena()));

  EXPECT_THAT(key0, IntValueIs(10));
}

TEST_F(ProtoValueWrapTest, ProtoBoolMapListKeys) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(
                                map_bool_int64 { key: false value: 20 })pb"),
                          descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(auto map_value, value.GetStruct().GetFieldByName(
                                           "map_bool_int64", descriptor_pool(),
                                           message_factory(), arena()));

  ASSERT_THAT(map_value, MapValueIs(_));

  ASSERT_OK_AND_ASSIGN(ListValue key_set,
                       map_value.GetMap().ListKeys(descriptor_pool(),
                                                   message_factory(), arena()));

  EXPECT_THAT(key_set.Size(), IsOkAndHolds(1));

  ASSERT_OK_AND_ASSIGN(Value key0, key_set.Get(0, descriptor_pool(),
                                               message_factory(), arena()));

  EXPECT_THAT(key0, BoolValueIs(false));
}

TEST_F(ProtoValueWrapTest, ProtoUint32MapListKeys) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(
                                map_uint32_int64 { key: 11 value: 20 })pb"),
                          descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(
      auto map_value,
      value.GetStruct().GetFieldByName("map_uint32_int64", descriptor_pool(),
                                       message_factory(), arena()));

  ASSERT_THAT(map_value, MapValueIs(_));

  ASSERT_OK_AND_ASSIGN(ListValue key_set,
                       map_value.GetMap().ListKeys(descriptor_pool(),
                                                   message_factory(), arena()));

  EXPECT_THAT(key_set.Size(), IsOkAndHolds(1));

  ASSERT_OK_AND_ASSIGN(Value key0, key_set.Get(0, descriptor_pool(),
                                               message_factory(), arena()));

  EXPECT_THAT(key0, UintValueIs(11));
}

TEST_F(ProtoValueWrapTest, ProtoUint64MapListKeys) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(
                                map_uint64_int64 { key: 11 value: 20 })pb"),
                          descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(
      auto map_value,
      value.GetStruct().GetFieldByName("map_uint64_int64", descriptor_pool(),
                                       message_factory(), arena()));

  ASSERT_THAT(map_value, MapValueIs(_));

  ASSERT_OK_AND_ASSIGN(ListValue key_set,
                       map_value.GetMap().ListKeys(descriptor_pool(),
                                                   message_factory(), arena()));

  EXPECT_THAT(key_set.Size(), IsOkAndHolds(1));

  ASSERT_OK_AND_ASSIGN(Value key0, key_set.Get(0, descriptor_pool(),
                                               message_factory(), arena()));

  EXPECT_THAT(key0, UintValueIs(11));
}

TEST_F(ProtoValueWrapTest, ProtoStringMapListKeys) {
  ASSERT_OK_AND_ASSIGN(
      auto value, ProtoMessageToValue(

                      ParseTextOrDie<TestAllTypes>(
                          R"pb(
                            map_string_int64 { key: "key1" value: 20 })pb"),
                      descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(
      auto map_value,
      value.GetStruct().GetFieldByName("map_string_int64", descriptor_pool(),
                                       message_factory(), arena()));

  ASSERT_THAT(map_value, MapValueIs(_));

  ASSERT_OK_AND_ASSIGN(ListValue key_set,
                       map_value.GetMap().ListKeys(descriptor_pool(),
                                                   message_factory(), arena()));

  EXPECT_THAT(key_set.Size(), IsOkAndHolds(1));

  ASSERT_OK_AND_ASSIGN(Value key0, key_set.Get(0, descriptor_pool(),
                                               message_factory(), arena()));

  EXPECT_THAT(key0, StringValueIs("key1"));
}

TEST_F(ProtoValueWrapTest, ProtoMapIterator) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(
                                map_int64_int64 { key: 10 value: 20 }
                                map_int64_int64 { key: 12 value: 24 }
                              )pb"),
                          descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(
      auto field_value,
      value.GetStruct().GetFieldByName("map_int64_int64", descriptor_pool(),
                                       message_factory(), arena()));

  ASSERT_THAT(field_value, MapValueIs(_));

  MapValue map_value = field_value.GetMap();

  std::vector<Value> keys;

  ASSERT_OK_AND_ASSIGN(auto iter, map_value.NewIterator());

  while (iter->HasNext()) {
    ASSERT_OK_AND_ASSIGN(
        keys.emplace_back(),
        iter->Next(descriptor_pool(), message_factory(), arena()));
  }

  EXPECT_THAT(keys, UnorderedElementsAre(IntValueIs(10), IntValueIs(12)));
}

TEST_F(ProtoValueWrapTest, ProtoMapForEach) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(
                                map_int64_int64 { key: 10 value: 20 }
                                map_int64_int64 { key: 12 value: 24 }
                              )pb"),
                          descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(
      auto field_value,
      value.GetStruct().GetFieldByName("map_int64_int64", descriptor_pool(),
                                       message_factory(), arena()));

  ASSERT_THAT(field_value, MapValueIs(_));

  MapValue map_value = field_value.GetMap();

  std::vector<std::pair<Value, Value>> pairs;

  auto cb = [&pairs](const Value& key,
                     const Value& value) -> absl::StatusOr<bool> {
    pairs.push_back(std::pair<Value, Value>(key, value));
    return true;
  };
  ASSERT_THAT(
      map_value.ForEach(cb, descriptor_pool(), message_factory(), arena()),
      IsOk());

  EXPECT_THAT(pairs,
              UnorderedElementsAre(Pair(IntValueIs(10), IntValueIs(20)),
                                   Pair(IntValueIs(12), IntValueIs(24))));
}

TEST_F(ProtoValueWrapTest, ProtoListIterator) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(
                                repeated_int64: 1 repeated_int64: 2
                              )pb"),
                          descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(
      auto field_value,
      value.GetStruct().GetFieldByName("repeated_int64", descriptor_pool(),
                                       message_factory(), arena()));

  ASSERT_THAT(field_value, ListValueIs(_));

  ListValue list_value = field_value.GetList();

  std::vector<Value> elements;

  ASSERT_OK_AND_ASSIGN(auto iter, list_value.NewIterator());

  while (iter->HasNext()) {
    ASSERT_OK_AND_ASSIGN(
        elements.emplace_back(),
        iter->Next(descriptor_pool(), message_factory(), arena()));
  }

  EXPECT_THAT(elements, ElementsAre(IntValueIs(1), IntValueIs(2)));
}

TEST_F(ProtoValueWrapTest, ProtoListForEachWithIndex) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(ParseTextOrDie<TestAllTypes>(
                              R"pb(
                                repeated_int64: 1 repeated_int64: 2
                              )pb"),
                          descriptor_pool(), message_factory(), arena()));
  ASSERT_OK_AND_ASSIGN(
      auto field_value,
      value.GetStruct().GetFieldByName("repeated_int64", descriptor_pool(),
                                       message_factory(), arena()));

  ASSERT_THAT(field_value, ListValueIs(_));

  ListValue list_value = field_value.GetList();

  std::vector<std::pair<size_t, Value>> elements;

  auto cb = [&elements](size_t index,
                        const Value& value) -> absl::StatusOr<bool> {
    elements.push_back(std::pair<size_t, Value>(index, value));
    return true;
  };

  ASSERT_THAT(
      list_value.ForEach(cb, descriptor_pool(), message_factory(), arena()),
      IsOk());

  EXPECT_THAT(elements,
              ElementsAre(Pair(0, IntValueIs(1)), Pair(1, IntValueIs(2))));
}

class ProtoValueUnwrapTest : public ProtoValueTest {};

TEST_F(ProtoValueUnwrapTest, SameDescriptor) {
  TestAllTypes src = ParseTextOrDie<TestAllTypes>(
      R"pb(single_int32: 1 single_int64: 2 single_string: "hello")pb");
  ASSERT_OK_AND_ASSIGN(
      auto value,
      ProtoMessageToValue(src, descriptor_pool(), message_factory(), arena()));
  TestAllTypes dest;
  ASSERT_THAT(ProtoMessageFromValue(value, dest), IsOk());
  EXPECT_EQ(dest.single_int32(), 1);
  EXPECT_EQ(dest.single_int64(), 2);
  EXPECT_EQ(dest.single_string(), "hello");
}

TEST_F(ProtoValueUnwrapTest, DifferentDescriptorSameFullName) {
  auto* dynamic_message =
      DynamicParseTextProto<TestAllTypes>(R"pb(single_int32: 42
                                               single_string: "dynamic")pb");
  Value value = Value::WrapMessage(dynamic_message, descriptor_pool(),
                                   message_factory(), arena());
  TestAllTypes dest;
  ASSERT_THAT(ProtoMessageFromValue(value, dest), IsOk());
  EXPECT_EQ(dest.single_int32(), 42);
  EXPECT_EQ(dest.single_string(), "dynamic");
}

TEST_F(ProtoValueUnwrapTest, TypeMismatch) {
  TestAllTypes::NestedMessage nested;
  nested.set_bb(100);
  Value value = Value::WrapMessage(&nested, descriptor_pool(),
                                   message_factory(), arena());
  TestAllTypes dest;
  EXPECT_THAT(ProtoMessageFromValue(value, dest),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST_F(ProtoValueUnwrapTest, NonMessageValue) {
  TestAllTypes dest;
  EXPECT_THAT(ProtoMessageFromValue(IntValue(42), dest),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(
      ProtoMessageFromValue(StringValue::WrapUnsafe("not a message"), dest),
      StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(ProtoMessageFromValue(NullValue(), dest),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

const google::protobuf::DescriptorPool&
GetTestExternalExtensionsDescriptorPoolUnderlay() {
  static const google::protobuf::DescriptorPool* pool = []() {
    auto pool = std::make_unique<google::protobuf::DescriptorPool>(
        google::protobuf::DescriptorPool::generated_pool());
    google::protobuf::LinkMessageReflection<TestAllTypes>();
    ABSL_CHECK(
        pool->BuildFile(test::GetTestExternalExtensionsFileDescriptor()));
    return pool.release();
  }();
  return *pool;
}

std::unique_ptr<google::protobuf::Message> MakeTestExtendedMessage(
    const google::protobuf::DescriptorPool& pool, google::protobuf::MessageFactory& factory) {
  const google::protobuf::Descriptor* desc =
      pool.FindMessageTypeByName("cel.expr.conformance.proto2.TestAllTypes");
  ABSL_CHECK(desc != nullptr);
  const google::protobuf::FieldDescriptor* ext_msg_field =
      pool.FindExtensionByPrintableName(
          desc, "cel.cpp.testutil.test_external_extensions_message");
  ABSL_CHECK(ext_msg_field != nullptr);
  const google::protobuf::Message* prototype = factory.GetPrototype(desc);
  ABSL_CHECK(prototype != nullptr);
  std::unique_ptr<google::protobuf::Message> dynamic_message(prototype->New());

  const auto* reflection = dynamic_message->GetReflection();
  reflection->SetInt32(dynamic_message.get(),
                       desc->FindFieldByName("single_int32"), 42);
  reflection->SetString(dynamic_message.get(),
                        desc->FindFieldByName("single_string"), "dynamic");
  google::protobuf::Message* ext = reflection->MutableMessage(dynamic_message.get(),
                                                    ext_msg_field, &factory);
  ext->GetReflection()->SetString(
      ext, ext->GetDescriptor()->FindFieldByName("string_field"),
      "external_string");
  return dynamic_message;
}

TEST_F(ProtoValueUnwrapTest, DynamicMessageFromUnderlayDescriptorPool) {
  GTEST_SKIP() << "TODO(b/562935074): Avoid use-after-free when unwrapping "
                  "messages with extensions from a different factory.";
  const auto& pool = GetTestExternalExtensionsDescriptorPoolUnderlay();
  TestAllTypes dest;
  {
    google::protobuf::DynamicMessageFactory factory(&pool);
    factory.SetDelegateToGeneratedFactory(false);
    std::unique_ptr<google::protobuf::Message> dynamic_message =
        MakeTestExtendedMessage(pool, factory);

    Value value =
        Value::WrapMessage(dynamic_message.get(), &pool, &factory, arena());
    ASSERT_THAT(ProtoMessageFromValue(value, dest), IsOk());
  }
  EXPECT_EQ(dest.single_int32(), 42);
  EXPECT_EQ(dest.single_string(), "dynamic");
  EXPECT_EQ(dest.unknown_fields().field_count(), 1);
}

using ProtoValueUnwrapTestDeathTest = ProtoValueUnwrapTest;

TEST_F(ProtoValueUnwrapTestDeathTest,
       DynamicMessageFromUnderlayDescriptorPoolDelegateToGeneratedFactory) {
#ifndef ADDRESS_SANITIZER
  GTEST_SKIP() << "Test requires ASAN enabled";
#else
  EXPECT_DEATH_IF_SUPPORTED(
      {
        const auto& pool = GetTestExternalExtensionsDescriptorPoolUnderlay();
        auto dest = std::make_unique<TestAllTypes>();
        {
          // The CEL runtime should not create a factory like this.
          // To get this to work, the caller would need to manage the
          // message factory, provide it to the runtime, and guarantee that it
          // outlives the CEL value or any derived messages.
          google::protobuf::DynamicMessageFactory factory(&pool);
          factory.SetDelegateToGeneratedFactory(true);

          std::unique_ptr<google::protobuf::Message> dynamic_message =
              MakeTestExtendedMessage(pool, factory);

          Value value = Value::WrapMessage(dynamic_message.get(), &pool,
                                           &factory, arena());
          ASSERT_THAT(ProtoMessageFromValue(value, *dest), IsOk());
        }

        EXPECT_EQ(dest->single_int32(), 42);
        EXPECT_EQ(dest->single_string(), "dynamic");
        EXPECT_TRUE(dest->GetReflection()->HasField(
            *dest, pool.FindExtensionByName(
                       "cel.cpp.testutil.test_external_extensions_message")));
        dest.reset();
      },
      "AddressSanitizer: heap-use-after-free");
#endif
}

}  // namespace
}  // namespace cel::extensions
