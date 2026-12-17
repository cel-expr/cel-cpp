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

#include <utility>

#include "google/protobuf/field_mask.pb.h"
#include "google/protobuf/struct.pb.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/cord.h"
#include "absl/strings/string_view.h"
#include "cel/expr/conformance/proto3/test_all_types.pb.h"
#include "cel-cpp/base/attribute.h"
#include "cel-cpp/common/memory.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/common/value_kind.h"
#include "cel-cpp/common/value_testing.h"
#include "cel-cpp/internal/testing.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/io/zero_copy_stream_impl_lite.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::cel::test::BoolValueIs;
using ::testing::_;
using ::testing::IsEmpty;

using TestAllTypesProto3 = ::cel::expr::conformance::proto3::TestAllTypes;

using ParsedMessageValueTest = common_internal::ValueTest<>;

TEST_F(ParsedMessageValueTest, Kind) {
  ParsedMessageValue value = MakeParsedMessage<TestAllTypesProto3>();
  EXPECT_EQ(value.kind(), ParsedMessageValue::kKind);
  EXPECT_EQ(value.kind(), ValueKind::kStruct);
}

TEST_F(ParsedMessageValueTest, GetTypeName) {
  ParsedMessageValue value = MakeParsedMessage<TestAllTypesProto3>();
  EXPECT_EQ(value.GetTypeName(), "cel.expr.conformance.proto3.TestAllTypes");
}

TEST_F(ParsedMessageValueTest, GetRuntimeType) {
  ParsedMessageValue value = MakeParsedMessage<TestAllTypesProto3>();
  EXPECT_EQ(value.GetRuntimeType(), MessageType(value.GetDescriptor()));
}

TEST_F(ParsedMessageValueTest, DebugString) {
  ParsedMessageValue value = MakeParsedMessage<TestAllTypesProto3>();
  EXPECT_THAT(value.DebugString(), _);
}

TEST_F(ParsedMessageValueTest, IsZeroValue) {
  MessageValue value = MakeParsedMessage<TestAllTypesProto3>();
  EXPECT_TRUE(value.IsZeroValue());
}

TEST_F(ParsedMessageValueTest, SerializeTo) {
  MessageValue value = MakeParsedMessage<TestAllTypesProto3>();
  google::protobuf::io::CordOutputStream output;
  EXPECT_THAT(value.SerializeTo(descriptor_pool(), message_factory(), &output),
              IsOk());
  EXPECT_THAT(std::move(output).Consume(), IsEmpty());
}

TEST_F(ParsedMessageValueTest, ConvertToJson) {
  MessageValue value = MakeParsedMessage<TestAllTypesProto3>();
  auto json = DynamicParseTextProto<google::protobuf::Value>(R"pb()pb");
  EXPECT_THAT(value.ConvertToJson(descriptor_pool(), message_factory(),
                                  cel::to_address(json)),
              IsOk());
  EXPECT_THAT(*json, EqualsTextProto<google::protobuf::Value>(
                         R"pb(struct_value: {})pb"));
}

TEST_F(ParsedMessageValueTest, ConvertToJsonFieldMask) {
  ParsedMessageValue value =
      MakeParsedMessage<google::protobuf::FieldMask>(R"pb(paths: "foo.bar"
                                                          paths: "baz")pb");
  google::protobuf::Message* json =
      DynamicParseTextProto<google::protobuf::Value>(R"pb()pb");
  ASSERT_THAT(value.ConvertToJson(descriptor_pool(), message_factory(),
                                  cel::to_address(json)),
              IsOk());
  EXPECT_THAT(*json, EqualsTextProto<google::protobuf::Value>(
                         R"pb(string_value: "foo.bar,baz")pb"));
}

TEST_F(ParsedMessageValueTest, Equal) {
  MessageValue value = MakeParsedMessage<TestAllTypesProto3>();
  EXPECT_THAT(
      value.Equal(BoolValue(), descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(false)));
  EXPECT_THAT(value.Equal(MakeParsedMessage<TestAllTypesProto3>(),
                          descriptor_pool(), message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(true)));
}

TEST_F(ParsedMessageValueTest, GetFieldByName) {
  MessageValue value = MakeParsedMessage<TestAllTypesProto3>();
  EXPECT_THAT(value.GetFieldByName("single_bool", descriptor_pool(),
                                   message_factory(), arena()),
              IsOkAndHolds(BoolValueIs(false)));
}

TEST_F(ParsedMessageValueTest, GetFieldByNumber) {
  MessageValue value = MakeParsedMessage<TestAllTypesProto3>();
  EXPECT_THAT(
      value.GetFieldByNumber(13, descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(BoolValueIs(false)));
}

// A message that is not owned by the evaluation arena, wrapped via the unsafe
// (borrowing) API, must not be deep-copied onto the arena when fields are
// selected through `Qualify()`.
TEST_F(ParsedMessageValueTest, QualifyUnsafeBorrowsMessageField) {
  TestAllTypesProto3 message;  // Heap-allocated, not on `arena()`.
  message.mutable_standalone_message()->set_bb(42);
  Value wrapped = Value::WrapMessageUnsafe(&message, descriptor_pool(),
                                           message_factory(), arena());
  ASSERT_TRUE(wrapped.IsParsedMessage());

  const SelectQualifier qualifiers[] = {FieldSpecifier{
      TestAllTypesProto3::kStandaloneMessageFieldNumber, "standalone_message"}};
  Value result;
  int count = 0;
  ASSERT_THAT(wrapped.GetParsedMessage().Qualify(
                  qualifiers, /*presence_test=*/false, descriptor_pool(),
                  message_factory(), arena(), &result, &count),
              IsOk());
  ASSERT_TRUE(result.IsParsedMessage());
  EXPECT_EQ(result.GetParsedMessage().message(), &message.standalone_message());

  ParsedMessageValue safe_wrapped(&message, arena());
  ASSERT_THAT(safe_wrapped.Qualify(qualifiers, /*presence_test=*/false,
                                   descriptor_pool(), message_factory(),
                                   arena(), &result, &count),
              IsOk());
  ASSERT_TRUE(result.IsParsedMessage());
  EXPECT_NE(result.GetParsedMessage().message(), &message.standalone_message());
  EXPECT_EQ(result.GetParsedMessage().message()->GetArena(), arena());
}

TEST_F(ParsedMessageValueTest, QualifyUnsafeBorrowsRepeatedMessageField) {
  TestAllTypesProto3 message;  // Heap-allocated, not on `arena()`.
  message.add_repeated_nested_message()->set_bb(42);
  Value wrapped = Value::WrapMessageUnsafe(&message, descriptor_pool(),
                                           message_factory(), arena());
  ASSERT_TRUE(wrapped.IsParsedMessage());

  const SelectQualifier qualifiers[] = {
      FieldSpecifier{TestAllTypesProto3::kRepeatedNestedMessageFieldNumber,
                     "repeated_nested_message"},
      AttributeQualifier::OfInt(0)};
  Value result;
  int count = 0;
  ASSERT_THAT(wrapped.GetParsedMessage().Qualify(
                  qualifiers, /*presence_test=*/false, descriptor_pool(),
                  message_factory(), arena(), &result, &count),
              IsOk());
  ASSERT_TRUE(result.IsParsedMessage());
  EXPECT_EQ(result.GetParsedMessage().message(),
            &message.repeated_nested_message(0));

  ParsedMessageValue safe_wrapped(&message, arena());
  ASSERT_THAT(safe_wrapped.Qualify(qualifiers, /*presence_test=*/false,
                                   descriptor_pool(), message_factory(),
                                   arena(), &result, &count),
              IsOk());
  ASSERT_TRUE(result.IsParsedMessage());
  EXPECT_NE(result.GetParsedMessage().message(),
            &message.repeated_nested_message(0));
  EXPECT_EQ(result.GetParsedMessage().message()->GetArena(), arena());
}

TEST_F(ParsedMessageValueTest, QualifyUnsafeBorrowsMapMessageField) {
  TestAllTypesProto3 message;  // Heap-allocated, not on `arena()`.
  (*message.mutable_map_string_message())["key"].set_bb(42);
  Value wrapped = Value::WrapMessageUnsafe(&message, descriptor_pool(),
                                           message_factory(), arena());
  ASSERT_TRUE(wrapped.IsParsedMessage());

  const SelectQualifier qualifiers[] = {
      FieldSpecifier{TestAllTypesProto3::kMapStringMessageFieldNumber,
                     "map_string_message"},
      AttributeQualifier::OfString("key")};
  Value result;
  int count = 0;
  ASSERT_THAT(wrapped.GetParsedMessage().Qualify(
                  qualifiers, /*presence_test=*/false, descriptor_pool(),
                  message_factory(), arena(), &result, &count),
              IsOk());
  ASSERT_TRUE(result.IsParsedMessage());
  EXPECT_EQ(result.GetParsedMessage().message(),
            &message.map_string_message().at("key"));

  ParsedMessageValue safe_wrapped(&message, arena());
  ASSERT_THAT(safe_wrapped.Qualify(qualifiers, /*presence_test=*/false,
                                   descriptor_pool(), message_factory(),
                                   arena(), &result, &count),
              IsOk());
  ASSERT_TRUE(result.IsParsedMessage());
  EXPECT_NE(result.GetParsedMessage().message(),
            &message.map_string_message().at("key"));
  EXPECT_EQ(result.GetParsedMessage().message()->GetArena(), arena());
}

TEST_F(ParsedMessageValueTest, ForEachFieldUnsafeBorrowsMessageField) {
  auto verify_unsafe = [&](const TestAllTypesProto3& message) {
    Value wrapped = Value::WrapMessageUnsafe(&message, descriptor_pool(),
                                             message_factory(), arena());
    ASSERT_TRUE(wrapped.IsParsedMessage());

    Value unsafe_field;
    ASSERT_THAT(wrapped.GetParsedMessage().ForEachField(
                    [&](absl::string_view name,
                        const Value& value) -> absl::StatusOr<bool> {
                      if (name == "standalone_message") {
                        unsafe_field = value;
                      }
                      return true;
                    },
                    descriptor_pool(), message_factory(), arena()),
                IsOk());
    ASSERT_TRUE(unsafe_field.IsParsedMessage());
    EXPECT_EQ(unsafe_field.GetParsedMessage().message(),
              &message.standalone_message());
  };

  TestAllTypesProto3 heap_message;  // Heap-allocated, not on `arena()`.
  heap_message.mutable_standalone_message()->set_bb(42);
  verify_unsafe(heap_message);

  google::protobuf::Arena other_arena;
  TestAllTypesProto3* other_arena_message =
      google::protobuf::Arena::Create<TestAllTypesProto3>(&other_arena);
  other_arena_message->mutable_standalone_message()->set_bb(42);
  verify_unsafe(*other_arena_message);

  ParsedMessageValue safe_wrapped(&heap_message, arena());
  Value safe_field;
  ASSERT_THAT(safe_wrapped.ForEachField(
                  [&](absl::string_view name,
                      const Value& value) -> absl::StatusOr<bool> {
                    if (name == "standalone_message") {
                      safe_field = value;
                    }
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  ASSERT_TRUE(safe_field.IsParsedMessage());
  EXPECT_NE(safe_field.GetParsedMessage().message(),
            &heap_message.standalone_message());
  EXPECT_EQ(safe_field.GetParsedMessage().message()->GetArena(), arena());
}

}  // namespace
}  // namespace cel
