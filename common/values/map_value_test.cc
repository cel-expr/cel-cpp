// Copyright 2023 Google LLC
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

#include <cstdint>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/cord.h"
#include "absl/strings/cord_test_helpers.h"
#include "absl/types/optional.h"
#include "common/value.h"
#include "common/value_testing.h"
#include "internal/testing.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::cel::test::ErrorValueIs;
using ::testing::EndsWith;
using ::testing::IsEmpty;
using ::testing::Le;
using ::testing::Not;
using ::testing::StartsWith;
using ::testing::UnorderedElementsAreArray;

TEST(MapValue, CheckKey) {
  EXPECT_THAT(CheckMapKey(BoolValue()), IsOk());
  EXPECT_THAT(CheckMapKey(IntValue()), IsOk());
  EXPECT_THAT(CheckMapKey(UintValue()), IsOk());
  EXPECT_THAT(CheckMapKey(StringValue()), IsOk());
  EXPECT_THAT(CheckMapKey(BytesValue()),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

class MapValueTest : public common_internal::ValueTest<> {
 public:
  template <typename... Args>
  absl::StatusOr<MapValue> NewIntDoubleMapValue(Args&&... args) {
    auto builder = NewMapValueBuilder(arena());
    (static_cast<void>(builder->Put(std::forward<Args>(args).first,
                                    std::forward<Args>(args).second)),
     ...);
    return std::move(*builder).Build();
  }

  template <typename... Args>
  absl::StatusOr<MapValue> NewJsonMapValue(Args&&... args) {
    auto builder = NewMapValueBuilder(arena());
    (static_cast<void>(builder->Put(std::forward<Args>(args).first,
                                    std::forward<Args>(args).second)),
     ...);
    return std::move(*builder).Build();
  }
};

TEST_F(MapValueTest, Default) {
  MapValue map_value;
  EXPECT_THAT(map_value.IsEmpty(), IsOkAndHolds(true));
  EXPECT_THAT(map_value.Size(), IsOkAndHolds(0));
  EXPECT_EQ(map_value.DebugString(), "{}");
  ASSERT_OK_AND_ASSIGN(
      auto list_value,
      map_value.ListKeys(descriptor_pool(), message_factory(), arena()));
  EXPECT_THAT(list_value.IsEmpty(), IsOkAndHolds(true));
  EXPECT_THAT(list_value.Size(), IsOkAndHolds(0));
  EXPECT_EQ(list_value.DebugString(), "[]");
  ASSERT_OK_AND_ASSIGN(auto iterator, map_value.NewIterator());
  EXPECT_FALSE(iterator->HasNext());
  EXPECT_THAT(iterator->Next(descriptor_pool(), message_factory(), arena()),
              StatusIs(absl::StatusCode::kFailedPrecondition));
}

TEST_F(MapValueTest, Kind) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      NewIntDoubleMapValue(std::pair{IntValue(0), DoubleValue(3.0)},
                           std::pair{IntValue(1), DoubleValue(4.0)},
                           std::pair{IntValue(2), DoubleValue(5.0)}));
  EXPECT_EQ(value.kind(), MapValue::kKind);
  EXPECT_EQ(Value(value).kind(), MapValue::kKind);
}

TEST_F(MapValueTest, DebugString) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      NewIntDoubleMapValue(std::pair{IntValue(0), DoubleValue(3.0)},
                           std::pair{IntValue(1), DoubleValue(4.0)},
                           std::pair{IntValue(2), DoubleValue(5.0)}));
  {
    std::ostringstream out;
    out << value;
    EXPECT_THAT(out.str(), Not(IsEmpty()));
  }
  {
    std::ostringstream out;
    out << Value(value);
    EXPECT_THAT(out.str(), Not(IsEmpty()));
  }
}

TEST_F(MapValueTest, IsEmpty) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      NewIntDoubleMapValue(std::pair{IntValue(0), DoubleValue(3.0)},
                           std::pair{IntValue(1), DoubleValue(4.0)},
                           std::pair{IntValue(2), DoubleValue(5.0)}));
  EXPECT_THAT(value.IsEmpty(), IsOkAndHolds(false));
}

TEST_F(MapValueTest, Size) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      NewIntDoubleMapValue(std::pair{IntValue(0), DoubleValue(3.0)},
                           std::pair{IntValue(1), DoubleValue(4.0)},
                           std::pair{IntValue(2), DoubleValue(5.0)}));
  EXPECT_THAT(value.Size(), IsOkAndHolds(3));
}

TEST_F(MapValueTest, Get) {
  ASSERT_OK_AND_ASSIGN(
      auto map_value,
      NewIntDoubleMapValue(std::pair{IntValue(0), DoubleValue(3.0)},
                           std::pair{IntValue(1), DoubleValue(4.0)},
                           std::pair{IntValue(2), DoubleValue(5.0)}));
  ASSERT_OK_AND_ASSIGN(auto value, map_value.Get(IntValue(0), descriptor_pool(),
                                                 message_factory(), arena()));
  ASSERT_TRUE(value.Is<DoubleValue>());
  ASSERT_EQ(value.Get<DoubleValue>().NativeValue(), 3.0);
  ASSERT_OK_AND_ASSIGN(value, map_value.Get(IntValue(1), descriptor_pool(),
                                            message_factory(), arena()));
  ASSERT_TRUE(value.Is<DoubleValue>());
  ASSERT_EQ(value.Get<DoubleValue>().NativeValue(), 4.0);
  ASSERT_OK_AND_ASSIGN(value, map_value.Get(IntValue(2), descriptor_pool(),
                                            message_factory(), arena()));
  ASSERT_TRUE(value.Is<DoubleValue>());
  ASSERT_EQ(value.Get<DoubleValue>().NativeValue(), 5.0);
  EXPECT_THAT(
      map_value.Get(IntValue(3), descriptor_pool(), message_factory(), arena()),
      IsOkAndHolds(ErrorValueIs(StatusIs(absl::StatusCode::kNotFound))));
}

TEST_F(MapValueTest, GetMissingLargeStringKeyTruncatesError) {
  ASSERT_OK_AND_ASSIGN(auto map_value, NewJsonMapValue(std::pair{
                                           StringValue::WrapUnsafe("present"),
                                           DoubleValue(1.0)}));
  // Missing 16 KiB string key (both flat and Cord-backed) must not produce a
  // multi-KiB heap StatusRep message.
  std::string large_key(16384, 'a');
  ASSERT_OK_AND_ASSIGN(
      Value flat_result,
      map_value.Get(StringValue::From(large_key, arena()), descriptor_pool(),
                    message_factory(), arena()));
  ASSERT_TRUE(flat_result.IsError());
  EXPECT_TRUE(IsNoSuchKey(flat_result.GetError()));
  EXPECT_THAT(flat_result.GetError().ToStatus().message().size(), Le(256));
  EXPECT_THAT(flat_result.GetError().ToStatus().message(),
              StartsWith("Key not found in map : \""));
  EXPECT_THAT(flat_result.GetError().ToStatus().message(), EndsWith("\"..."));

  // Key containing bytes that expand 4x under FormatStringLiteral ("\x01")
  // must be truncated BEFORE escaping so the message remains bounded.
  std::string control_key(16384, '\x01');
  ASSERT_OK_AND_ASSIGN(
      Value escaped_result,
      map_value.Get(StringValue::From(control_key, arena()), descriptor_pool(),
                    message_factory(), arena()));
  ASSERT_TRUE(escaped_result.IsError());
  EXPECT_THAT(escaped_result.GetError().ToStatus().message().size(), Le(600));
  EXPECT_THAT(escaped_result.GetError().ToStatus().message(),
              EndsWith("\"..."));

  // Fragmented Cord-backed key with a 3-byte UTF-8 character ('€') straddling
  // byte 128 is truncated on a UTF-8 boundary without flattening the Cord.
  std::string euros_prefix;
  for (int i = 0; i < 42; ++i) {
    euros_prefix.append("\xe2\x82\xac");
  }
  absl::Cord cord_key = absl::MakeFragmentedCord(
      {euros_prefix + "\xe2\x82", "\xac" + std::string(16384, 'c')});
  ASSERT_OK_AND_ASSIGN(
      Value cord_result,
      map_value.Get(StringValue::From(cord_key, arena()), descriptor_pool(),
                    message_factory(), arena()));
  ASSERT_TRUE(cord_result.IsError());
  EXPECT_THAT(cord_result.GetError().ToStatus().message().size(), Le(256));
  EXPECT_THAT(cord_result.GetError().ToStatus().message(),
              EndsWith("\xe2\x82\xac\"..."));

  // Non-string BytesValue passed to common_internal::MakeNoSuchKeyError is also
  // bounded without formatting the full 16 KiB payload.
  absl::Status bytes_err = common_internal::MakeNoSuchKeyError(
      BytesValue::From(std::string(16384, 'z'), arena()));
  EXPECT_THAT(bytes_err, StatusIs(absl::StatusCode::kNotFound));
  EXPECT_THAT(bytes_err.message().size(), Le(256));
  EXPECT_THAT(bytes_err.message(), EndsWith("\"..."));
}

TEST_F(MapValueTest, Find) {
  ASSERT_OK_AND_ASSIGN(
      auto map_value,
      NewIntDoubleMapValue(std::pair{IntValue(0), DoubleValue(3.0)},
                           std::pair{IntValue(1), DoubleValue(4.0)},
                           std::pair{IntValue(2), DoubleValue(5.0)}));
  absl::optional<Value> entry;
  ASSERT_OK_AND_ASSIGN(entry, map_value.Find(IntValue(0), descriptor_pool(),
                                             message_factory(), arena()));
  ASSERT_TRUE(entry);
  ASSERT_TRUE(entry->Is<DoubleValue>());
  ASSERT_EQ(entry->Get<DoubleValue>().NativeValue(), 3.0);
  ASSERT_OK_AND_ASSIGN(entry, map_value.Find(IntValue(1), descriptor_pool(),
                                             message_factory(), arena()));
  ASSERT_TRUE(entry);
  ASSERT_TRUE(entry->Is<DoubleValue>());
  ASSERT_EQ(entry->Get<DoubleValue>().NativeValue(), 4.0);
  ASSERT_OK_AND_ASSIGN(entry, map_value.Find(IntValue(2), descriptor_pool(),
                                             message_factory(), arena()));
  ASSERT_TRUE(entry);
  ASSERT_TRUE(entry->Is<DoubleValue>());
  ASSERT_EQ(entry->Get<DoubleValue>().NativeValue(), 5.0);
  ASSERT_OK_AND_ASSIGN(entry, map_value.Find(IntValue(3), descriptor_pool(),
                                             message_factory(), arena()));
  ASSERT_FALSE(entry);
}

TEST_F(MapValueTest, Has) {
  ASSERT_OK_AND_ASSIGN(
      auto map_value,
      NewIntDoubleMapValue(std::pair{IntValue(0), DoubleValue(3.0)},
                           std::pair{IntValue(1), DoubleValue(4.0)},
                           std::pair{IntValue(2), DoubleValue(5.0)}));
  ASSERT_OK_AND_ASSIGN(auto value, map_value.Has(IntValue(0), descriptor_pool(),
                                                 message_factory(), arena()));
  ASSERT_TRUE(value.Is<BoolValue>());
  ASSERT_TRUE(value.Get<BoolValue>().NativeValue());
  ASSERT_OK_AND_ASSIGN(value, map_value.Has(IntValue(1), descriptor_pool(),
                                            message_factory(), arena()));
  ASSERT_TRUE(value.Is<BoolValue>());
  ASSERT_TRUE(value.Get<BoolValue>().NativeValue());
  ASSERT_OK_AND_ASSIGN(value, map_value.Has(IntValue(2), descriptor_pool(),
                                            message_factory(), arena()));
  ASSERT_TRUE(value.Is<BoolValue>());
  ASSERT_TRUE(value.Get<BoolValue>().NativeValue());
  ASSERT_OK_AND_ASSIGN(value, map_value.Has(IntValue(3), descriptor_pool(),
                                            message_factory(), arena()));
  ASSERT_TRUE(value.Is<BoolValue>());
  ASSERT_FALSE(value.Get<BoolValue>().NativeValue());
}

TEST_F(MapValueTest, ListKeys) {
  ASSERT_OK_AND_ASSIGN(
      auto map_value,
      NewIntDoubleMapValue(std::pair{IntValue(0), DoubleValue(3.0)},
                           std::pair{IntValue(1), DoubleValue(4.0)},
                           std::pair{IntValue(2), DoubleValue(5.0)}));
  ASSERT_OK_AND_ASSIGN(
      auto list_keys,
      map_value.ListKeys(descriptor_pool(), message_factory(), arena()));
  std::vector<int64_t> keys;
  ASSERT_THAT(list_keys.ForEach(
                  [&keys](const Value& element) -> bool {
                    keys.push_back(element.Get<IntValue>().NativeValue());
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  EXPECT_THAT(keys, UnorderedElementsAreArray({0, 1, 2}));
}

TEST_F(MapValueTest, ForEach) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      NewIntDoubleMapValue(std::pair{IntValue(0), DoubleValue(3.0)},
                           std::pair{IntValue(1), DoubleValue(4.0)},
                           std::pair{IntValue(2), DoubleValue(5.0)}));
  std::vector<std::pair<int64_t, double>> entries;
  EXPECT_THAT(value.ForEach(
                  [&entries](const Value& key, const Value& value) {
                    entries.push_back(
                        std::pair{key.Get<IntValue>().NativeValue(),
                                  value.Get<DoubleValue>().NativeValue()});
                    return true;
                  },
                  descriptor_pool(), message_factory(), arena()),
              IsOk());
  EXPECT_THAT(entries,
              UnorderedElementsAreArray(
                  {std::pair{0, 3.0}, std::pair{1, 4.0}, std::pair{2, 5.0}}));
}

TEST_F(MapValueTest, NewIterator) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      NewIntDoubleMapValue(std::pair{IntValue(0), DoubleValue(3.0)},
                           std::pair{IntValue(1), DoubleValue(4.0)},
                           std::pair{IntValue(2), DoubleValue(5.0)}));
  ASSERT_OK_AND_ASSIGN(auto iterator, value.NewIterator());
  std::vector<int64_t> keys;
  while (iterator->HasNext()) {
    ASSERT_OK_AND_ASSIGN(
        auto element,
        iterator->Next(descriptor_pool(), message_factory(), arena()));
    ASSERT_TRUE(element.Is<IntValue>());
    keys.push_back(element.Get<IntValue>().NativeValue());
  }
  EXPECT_EQ(iterator->HasNext(), false);
  EXPECT_THAT(iterator->Next(descriptor_pool(), message_factory(), arena()),
              StatusIs(absl::StatusCode::kFailedPrecondition));
  EXPECT_THAT(keys, UnorderedElementsAreArray({0, 1, 2}));
}

TEST_F(MapValueTest, ConvertToJson) {
  ASSERT_OK_AND_ASSIGN(
      auto value,
      NewJsonMapValue(
          std::pair{StringValue::WrapUnsafe("0"), DoubleValue(3.0)},
          std::pair{StringValue::WrapUnsafe("1"), DoubleValue(4.0)},
          std::pair{StringValue::WrapUnsafe("2"), DoubleValue(5.0)}));
  auto* message = NewArenaValueMessage();
  EXPECT_THAT(
      value.ConvertToJson(descriptor_pool(), message_factory(), message),
      IsOk());
  EXPECT_THAT(*message, EqualsValueTextProto(R"pb(struct_value: {
                                                    fields: {
                                                      key: "0"
                                                      value: { number_value: 3 }
                                                    }
                                                    fields: {
                                                      key: "1"
                                                      value: { number_value: 4 }
                                                    }
                                                    fields: {
                                                      key: "2"
                                                      value: { number_value: 5 }
                                                    }
                                                  })pb"));
}

}  // namespace
}  // namespace cel
