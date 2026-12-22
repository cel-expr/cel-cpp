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

#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "google/protobuf/wrappers.pb.h"
#include "absl/hash/hash.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/cord.h"
#include "absl/strings/cord_test_helpers.h"
#include "absl/strings/string_view.h"
#include "absl/types/optional.h"
#include "cel/expr/conformance/proto3/test_all_types.pb.h"
#include "cel-cpp/common/native_type.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/common/value_testing.h"
#include "cel-cpp/common/values/int_value.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/runtime/internal/errors.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::cel::expr::conformance::proto3::TestAllTypes;
using ::testing::ElementsAre;
using ::testing::Eq;
using ::testing::HasSubstr;
using ::testing::Optional;

using StringValueTest = common_internal::ValueTest<>;

TEST_F(StringValueTest, Kind) {
  EXPECT_EQ(StringValue::WrapUnsafe("foo").kind(), StringValue::kKind);
  EXPECT_EQ(Value(StringValue::From(absl::Cord("foo"), arena())).kind(),
            StringValue::kKind);
}

TEST_F(StringValueTest, DebugString) {
  {
    std::ostringstream out;
    out << StringValue::WrapUnsafe("foo");
    EXPECT_EQ(out.str(), "\"foo\"");
  }
  {
    std::ostringstream out;
    out << StringValue::From(absl::MakeFragmentedCord({"f", "o", "o"}),
                             arena());
    EXPECT_EQ(out.str(), "\"foo\"");
  }
  {
    std::ostringstream out;
    out << Value(StringValue::From(absl::Cord("foo"), arena()));
    EXPECT_EQ(out.str(), "\"foo\"");
  }
}

TEST_F(StringValueTest, ConvertToJson) {
  auto* message = NewArenaValueMessage();
  EXPECT_THAT(StringValue::WrapUnsafe("foo").ConvertToJson(
                  descriptor_pool(), message_factory(), message),
              IsOk());
  EXPECT_THAT(*message, EqualsValueTextProto(R"pb(string_value: "foo")pb"));
}

TEST_F(StringValueTest, NativeValue) {
  std::string scratch;
  EXPECT_EQ(StringValue::WrapUnsafe("foo").NativeString(), "foo");
  EXPECT_EQ(StringValue::WrapUnsafe("foo").NativeString(scratch), "foo");
  EXPECT_EQ(StringValue::WrapUnsafe("foo").NativeCord(), "foo");
}

TEST_F(StringValueTest, TryFlat) {
  EXPECT_THAT(StringValue::WrapUnsafe("foo").TryFlat(), Optional(Eq("foo")));
  EXPECT_THAT(
      StringValue::From(
          absl::MakeFragmentedCord({"Hello, World!", "World, Hello!"}), arena())
          .TryFlat(),
      Eq(std::nullopt));
}

TEST_F(StringValueTest, ToString) {
  EXPECT_EQ(StringValue::WrapUnsafe("foo").ToString(), "foo");
  EXPECT_EQ(
      StringValue::From(absl::MakeFragmentedCord({"f", "o", "o"}), arena())
          .ToString(),
      "foo");
}

TEST_F(StringValueTest, CopyToString) {
  std::string out;
  StringValue::WrapUnsafe("foo").CopyToString(&out);
  EXPECT_EQ(out, "foo");
  StringValue::From(absl::MakeFragmentedCord({"f", "o", "o"}), arena())
      .CopyToString(&out);
  EXPECT_EQ(out, "foo");
}

TEST_F(StringValueTest, AppendToString) {
  std::string out;
  StringValue::WrapUnsafe("foo").AppendToString(&out);
  EXPECT_EQ(out, "foo");
  StringValue::From(absl::MakeFragmentedCord({"f", "o", "o"}), arena())
      .AppendToString(&out);
  EXPECT_EQ(out, "foofoo");
}

TEST_F(StringValueTest, ToCord) {
  EXPECT_EQ(StringValue::WrapUnsafe("foo").ToCord(), "foo");
  EXPECT_EQ(
      StringValue::From(absl::MakeFragmentedCord({"f", "o", "o"}), arena())
          .ToCord(),
      "foo");
}

TEST_F(StringValueTest, CopyToCord) {
  absl::Cord out;
  StringValue::WrapUnsafe("foo").CopyToCord(&out);
  EXPECT_EQ(out, "foo");
  StringValue::From(absl::MakeFragmentedCord({"f", "o", "o"}), arena())
      .CopyToCord(&out);
  EXPECT_EQ(out, "foo");
}

TEST_F(StringValueTest, AppendToCord) {
  absl::Cord out;
  StringValue::WrapUnsafe("foo").AppendToCord(&out);
  EXPECT_EQ(out, "foo");
  StringValue::From(absl::MakeFragmentedCord({"f", "o", "o"}), arena())
      .AppendToCord(&out);
  EXPECT_EQ(out, "foofoo");
}

TEST_F(StringValueTest, NativeTypeId) {
  EXPECT_EQ(NativeTypeId::Of(StringValue::WrapUnsafe("foo")),
            NativeTypeId::For<StringValue>());
  EXPECT_EQ(
      NativeTypeId::Of(Value(StringValue::From(absl::Cord("foo"), arena()))),
      NativeTypeId::For<StringValue>());
}

TEST_F(StringValueTest, HashValue) {
  EXPECT_EQ(absl::HashOf(StringValue::WrapUnsafe("foo")),
            absl::HashOf(absl::string_view("foo")));
  EXPECT_EQ(absl::HashOf(StringValue::WrapUnsafe(absl::string_view("foo"))),
            absl::HashOf(absl::string_view("foo")));
  EXPECT_EQ(absl::HashOf(StringValue::From(absl::Cord("foo"), arena())),
            absl::HashOf(absl::string_view("foo")));
}

TEST_F(StringValueTest, Equality) {
  EXPECT_NE(StringValue::WrapUnsafe("foo"), "bar");
  EXPECT_NE("bar", StringValue::WrapUnsafe("foo"));
  EXPECT_NE(StringValue::WrapUnsafe("foo"), StringValue::WrapUnsafe("bar"));
  EXPECT_NE(StringValue::WrapUnsafe("foo"), absl::Cord("bar"));
  EXPECT_NE(absl::Cord("bar"), StringValue::WrapUnsafe("foo"));
}

TEST_F(StringValueTest, LessThan) {
  EXPECT_LT(StringValue::WrapUnsafe("bar"), "foo");
  EXPECT_LT("bar", StringValue::WrapUnsafe("foo"));
  EXPECT_LT(StringValue::WrapUnsafe("bar"), StringValue::WrapUnsafe("foo"));
  EXPECT_LT(StringValue::WrapUnsafe("bar"), absl::Cord("foo"));
  EXPECT_LT(absl::Cord("bar"), StringValue::WrapUnsafe("foo"));
}

TEST_F(StringValueTest, StartsWith) {
  EXPECT_TRUE(
      StringValue::WrapUnsafe(
          "This string is large enough to not be stored inline!")
          .StartsWith(StringValue::WrapUnsafe("This string is large enough")));
  EXPECT_TRUE(StringValue::WrapUnsafe(
                  "This string is large enough to not be stored inline!")
                  .StartsWith(StringValue::From(
                      absl::Cord("This string is large enough"), arena())));
  EXPECT_TRUE(
      StringValue::From(
          absl::Cord("This string is large enough to not be stored inline!"),
          arena())
          .StartsWith(StringValue::WrapUnsafe("This string is large enough")));
  EXPECT_TRUE(
      StringValue::From(
          absl::Cord("This string is large enough to not be stored inline!"),
          arena())
          .StartsWith(StringValue::From(
              absl::Cord("This string is large enough"), arena())));
}

TEST_F(StringValueTest, EndsWith) {
  EXPECT_TRUE(
      StringValue::WrapUnsafe(
          "This string is large enough to not be stored inline!")
          .EndsWith(StringValue::WrapUnsafe("to not be stored inline!")));
  EXPECT_TRUE(StringValue::WrapUnsafe(
                  "This string is large enough to not be stored inline!")
                  .EndsWith(StringValue::From(
                      absl::Cord("to not be stored inline!"), arena())));
  EXPECT_TRUE(
      StringValue::From(
          absl::Cord("This string is large enough to not be stored inline!"),
          arena())
          .EndsWith(StringValue::WrapUnsafe("to not be stored inline!")));
  EXPECT_TRUE(
      StringValue::From(
          absl::Cord("This string is large enough to not be stored inline!"),
          arena())
          .EndsWith(StringValue::From(absl::Cord("to not be stored inline!"),
                                      arena())));
}

TEST_F(StringValueTest, Contains) {
  EXPECT_TRUE(StringValue::WrapUnsafe(
                  "This string is large enough to not be stored inline!")
                  .Contains(StringValue::WrapUnsafe("string is large enough")));
  EXPECT_TRUE(StringValue::WrapUnsafe(
                  "This string is large enough to not be stored inline!")
                  .Contains(StringValue::From(
                      absl::Cord("string is large enough"), arena())));
  EXPECT_TRUE(
      StringValue::From(
          absl::Cord("This string is large enough to not be stored inline!"),
          arena())
          .Contains(StringValue::WrapUnsafe("string is large enough")));
  EXPECT_TRUE(
      StringValue::From(
          absl::Cord("This string is large enough to not be stored inline!"),
          arena())
          .Contains(StringValue::From(absl::Cord("string is large enough"),
                                      arena())));
}

TEST_F(StringValueTest, IndexOf) {
  StringValue big_string = StringValue::WrapUnsafe(
      "This string is large enough to not be stored inline!");
  StringValue big_string_cord = StringValue::From(
      absl::Cord("This string is large enough to not be stored inline!"),
      arena());
  StringValue small_string = StringValue::WrapUnsafe("is");
  StringValue small_string_cord = StringValue::From(absl::Cord("is"), arena());

  EXPECT_THAT(big_string.IndexOf(small_string), Optional(Eq(2)));
  EXPECT_THAT(big_string.IndexOf(small_string_cord), Optional(Eq(2)));
  EXPECT_THAT(big_string_cord.IndexOf(small_string), Optional(Eq(2)));
  EXPECT_THAT(big_string_cord.IndexOf(small_string_cord), Optional(Eq(2)));

  EXPECT_THAT(big_string.IndexOf("is"), Optional(Eq(2)));
  EXPECT_THAT(big_string_cord.IndexOf("is"), Optional(Eq(2)));
  EXPECT_THAT(big_string_cord.IndexOf("not found"), Eq(std::nullopt));

  EXPECT_THAT(big_string.IndexOf(small_string, 4), Optional(Eq(12)));
  EXPECT_THAT(big_string.IndexOf(small_string_cord, 4), Optional(Eq(12)));
  EXPECT_THAT(big_string_cord.IndexOf(small_string, 4), Optional(Eq(12)));
  EXPECT_THAT(big_string_cord.IndexOf(small_string_cord, 4), Optional(Eq(12)));

  EXPECT_THAT(big_string.IndexOf("is", 4), Optional(Eq(12)));
  EXPECT_THAT(big_string_cord.IndexOf("is", 4), Optional(Eq(12)));

  EXPECT_THAT(big_string.IndexOf(small_string, 13), Eq(std::nullopt));
  EXPECT_THAT(big_string.IndexOf(small_string_cord, 13), Eq(std::nullopt));
  EXPECT_THAT(big_string_cord.IndexOf(small_string, 13), Eq(std::nullopt));
  EXPECT_THAT(big_string_cord.IndexOf(small_string_cord, 13), Eq(std::nullopt));

  EXPECT_THAT(big_string.IndexOf(absl::Cord("is"), 4), Optional(Eq(12)));
  EXPECT_THAT(big_string_cord.IndexOf(absl::Cord("is"), 4), Optional(Eq(12)));
  EXPECT_THAT(big_string.IndexOf(absl::Cord("is"), 13), Eq(std::nullopt));
  EXPECT_THAT(big_string_cord.IndexOf(absl::Cord("is"), 13), Eq(std::nullopt));
}

TEST_F(StringValueTest, LowerAscii) {
  EXPECT_EQ(StringValue::WrapUnsafe("UPPER lower").LowerAscii(arena()),
            "upper lower");
  EXPECT_EQ(
      StringValue::From(absl::Cord("UPPER lower"), arena()).LowerAscii(arena()),
      "upper lower");
  EXPECT_EQ(StringValue::WrapUnsafe("upper lower").LowerAscii(arena()),
            "upper lower");
  EXPECT_EQ(
      StringValue::From(absl::Cord("upper lower"), arena()).LowerAscii(arena()),
      "upper lower");
  EXPECT_EQ(StringValue::WrapUnsafe("").LowerAscii(arena()), "");
  EXPECT_EQ(StringValue::From(absl::Cord(""), arena()).LowerAscii(arena()), "");
  const std::string kLongMixed =
      "A long STRING with MiXeD case to test conversion to lower case!";
  const std::string kLongLower =
      "a long string with mixed case to test conversion to lower case!";
  EXPECT_EQ(
      StringValue::From(absl::Cord(kLongMixed), arena()).LowerAscii(arena()),
      kLongLower);
  std::string very_long_mixed(10000, 'A');
  std::string very_long_lower(10000, 'a');
  EXPECT_EQ(StringValue::From(
                absl::MakeFragmentedCord({very_long_mixed.substr(0, 5000),
                                          very_long_mixed.substr(5000)}),
                arena())
                .LowerAscii(arena()),
            very_long_lower);
  EXPECT_EQ(
      StringValue::From(absl::MakeFragmentedCord({"hello", "WORLD"}), arena())
          .LowerAscii(arena()),
      "helloworld");
}

TEST_F(StringValueTest, UpperAscii) {
  EXPECT_EQ(StringValue::WrapUnsafe("UPPER lower").UpperAscii(arena()),
            "UPPER LOWER");
  EXPECT_EQ(
      StringValue::From(absl::Cord("UPPER lower"), arena()).UpperAscii(arena()),
      "UPPER LOWER");
  EXPECT_EQ(StringValue::WrapUnsafe("UPPER LOWER").UpperAscii(arena()),
            "UPPER LOWER");
  EXPECT_EQ(
      StringValue::From(absl::Cord("UPPER LOWER"), arena()).UpperAscii(arena()),
      "UPPER LOWER");
  EXPECT_EQ(StringValue::WrapUnsafe("").UpperAscii(arena()), "");
  EXPECT_EQ(StringValue::From(absl::Cord(""), arena()).UpperAscii(arena()), "");
  const std::string kLongMixed =
      "A long STRING with MiXeD case to test conversion to UPPER case!";
  const std::string kLongUpper =
      "A LONG STRING WITH MIXED CASE TO TEST CONVERSION TO UPPER CASE!";
  EXPECT_EQ(
      StringValue::From(absl::Cord(kLongMixed), arena()).UpperAscii(arena()),
      kLongUpper);
  std::string very_long_mixed(10000, 'a');
  std::string very_long_upper(10000, 'A');
  EXPECT_EQ(StringValue::From(
                absl::MakeFragmentedCord({very_long_mixed.substr(0, 5000),
                                          very_long_mixed.substr(5000)}),
                arena())
                .UpperAscii(arena()),
            very_long_upper);
  EXPECT_EQ(
      StringValue::From(absl::MakeFragmentedCord({"HELLO", "world"}), arena())
          .UpperAscii(arena()),
      "HELLOWORLD");
}

TEST_F(StringValueTest, LastIndexOf) {
  StringValue big_string = StringValue::WrapUnsafe(
      "This string is large enough to not be stored inline!");
  StringValue big_string_cord = StringValue::From(
      absl::Cord("This string is large enough to not be stored inline!"),
      arena());
  StringValue small_string = StringValue::WrapUnsafe("is");
  StringValue small_string_cord = StringValue::From(absl::Cord("is"), arena());

  EXPECT_THAT(big_string.LastIndexOf(small_string), Optional(Eq(12)));
  EXPECT_THAT(big_string.LastIndexOf(small_string_cord), Optional(Eq(12)));
  EXPECT_THAT(big_string_cord.LastIndexOf(small_string), Optional(Eq(12)));
  EXPECT_THAT(big_string_cord.LastIndexOf(small_string_cord), Optional(Eq(12)));

  EXPECT_THAT(big_string.LastIndexOf("is"), Optional(Eq(12)));
  EXPECT_THAT(big_string_cord.LastIndexOf("is"), Optional(Eq(12)));
  EXPECT_THAT(big_string_cord.LastIndexOf("not found"), Eq(std::nullopt));

  EXPECT_THAT(big_string.LastIndexOf(small_string, 4), Optional(Eq(2)));
  EXPECT_THAT(big_string.LastIndexOf(small_string_cord, 4), Optional(Eq(2)));
  EXPECT_THAT(big_string_cord.LastIndexOf(small_string, 4), Optional(Eq(2)));
  EXPECT_THAT(big_string_cord.LastIndexOf(small_string_cord, 4),
              Optional(Eq(2)));

  EXPECT_THAT(big_string.LastIndexOf("is", 4), Optional(Eq(2)));
  EXPECT_THAT(big_string_cord.LastIndexOf("is", 4), Optional(Eq(2)));

  EXPECT_THAT(big_string.LastIndexOf(small_string, 100), Optional(Eq(12)));
  EXPECT_THAT(big_string.LastIndexOf(small_string_cord, 100), Optional(Eq(12)));
  EXPECT_THAT(big_string_cord.LastIndexOf(small_string, 100), Optional(Eq(12)));
  EXPECT_THAT(big_string_cord.LastIndexOf(small_string_cord, 100),
              Optional(Eq(12)));
  EXPECT_THAT(big_string.LastIndexOf(absl::Cord("is"), 4), Optional(Eq(2)));
  EXPECT_THAT(big_string_cord.LastIndexOf(absl::Cord("is"), 4),
              Optional(Eq(2)));
  EXPECT_THAT(big_string.LastIndexOf(absl::Cord("is"), 100), Optional(Eq(12)));
  EXPECT_THAT(big_string_cord.LastIndexOf(absl::Cord("is"), 100),
              Optional(Eq(12)));
  EXPECT_THAT(big_string.LastIndexOf(absl::Cord(""), 100), Optional(Eq(52)));
  EXPECT_THAT(big_string_cord.LastIndexOf(absl::Cord(""), 100),
              Optional(Eq(52)));
}

TEST_F(StringValueTest, Trim) {
  using ::cel::test::StringValueIs;
  StringValue unpadded = StringValue::WrapUnsafe("no padding");
  StringValue front_padded = StringValue::WrapUnsafe(" \t\r\nno padding");
  StringValue back_padded = StringValue::WrapUnsafe("no padding \t\r\n");
  StringValue both_padded = StringValue::WrapUnsafe(" \t\r\nno padding \t\r\n");
  StringValue whitespace = StringValue::WrapUnsafe(" \t\r\n");
  StringValue empty = StringValue::WrapUnsafe("");

  EXPECT_THAT(unpadded.Trim(), StringValueIs("no padding"));
  EXPECT_THAT(front_padded.Trim(), StringValueIs("no padding"));
  EXPECT_THAT(back_padded.Trim(), StringValueIs("no padding"));
  EXPECT_THAT(both_padded.Trim(), StringValueIs("no padding"));
  EXPECT_THAT(whitespace.Trim(), StringValueIs(""));
  EXPECT_THAT(empty.Trim(), StringValueIs(""));

  StringValue unpadded_cord =
      StringValue::From(absl::Cord("no padding"), arena());
  StringValue front_padded_cord =
      StringValue::From(absl::Cord(" \t\r\nno padding"), arena());
  StringValue back_padded_cord =
      StringValue::From(absl::Cord("no padding \t\r\n"), arena());
  StringValue both_padded_cord =
      StringValue::From(absl::Cord(" \t\r\nno padding \t\r\n"), arena());
  StringValue whitespace_cord =
      StringValue::From(absl::Cord(" \t\r\n"), arena());
  StringValue empty_cord = StringValue::From(absl::Cord(""), arena());

  EXPECT_THAT(unpadded_cord.Trim(), StringValueIs("no padding"));
  EXPECT_THAT(front_padded_cord.Trim(), StringValueIs("no padding"));
  EXPECT_THAT(back_padded_cord.Trim(), StringValueIs("no padding"));
  EXPECT_THAT(both_padded_cord.Trim(), StringValueIs("no padding"));
  EXPECT_THAT(whitespace_cord.Trim(), StringValueIs(""));
  EXPECT_THAT(empty_cord.Trim(), StringValueIs(""));
}

TEST_F(StringValueTest, CharAt) {
  using ::cel::test::ErrorValueIs;
  using ::cel::test::StringValueIs;
  StringValue big_string = StringValue::WrapUnsafe(
      "This string is large enough to not be stored inline!");
  StringValue big_string_cord = StringValue::From(
      absl::Cord("This string is large enough to not be stored inline!"),
      arena());
  StringValue small_string = StringValue::WrapUnsafe("abc");
  StringValue small_string_cord = StringValue::From(absl::Cord("abc"), arena());
  StringValue unicode_string = StringValue::WrapUnsafe("aμc");
  StringValue unicode_string_cord =
      StringValue::From(absl::Cord("aμc"), arena());

  EXPECT_THAT(big_string.CharAt(0, arena()), StringValueIs("T"));
  EXPECT_THAT(big_string_cord.CharAt(0, arena()), StringValueIs("T"));
  EXPECT_THAT(small_string.CharAt(1, arena()), StringValueIs("b"));
  EXPECT_THAT(small_string_cord.CharAt(1, arena()), StringValueIs("b"));
  EXPECT_THAT(unicode_string.CharAt(1, arena()), StringValueIs("μ"));
  EXPECT_THAT(unicode_string_cord.CharAt(1, arena()), StringValueIs("μ"));

  EXPECT_THAT(
      big_string.CharAt(100, arena()),
      ErrorValueIs(absl::InvalidArgumentError(
          "<string>.charAt(<pos>): <pos> is greater than <string>.size()")));
  EXPECT_THAT(
      big_string_cord.CharAt(100, arena()),
      ErrorValueIs(absl::InvalidArgumentError(
          "<string>.charAt(<pos>): <pos> is greater than <string>.size()")));
  EXPECT_THAT(big_string.CharAt(-1, arena()),
              ErrorValueIs(absl::InvalidArgumentError(
                  "<string>.charAt(<pos>): <pos> is less than 0")));
  EXPECT_THAT(big_string_cord.CharAt(-1, arena()),
              ErrorValueIs(absl::InvalidArgumentError(
                  "<string>.charAt(<pos>): <pos> is less than 0")));
}

TEST_F(StringValueTest, Substring) {
  using ::cel::test::ErrorValueIs;
  using ::cel::test::StringValueIs;

  // Each '€' is three bytes, so the cord built here is 18 bytes and is stored
  // as a large (cord-backed) value. The substring length must be measured in
  // code units, not code points, otherwise the cord overload truncates a
  // multi-byte character or underflows the length.
  StringValue unicode_cord = StringValue::From(absl::Cord("€€€€€€"), arena());
  StringValue unicode_view = StringValue::WrapUnsafe("€€€€€€");

  EXPECT_THAT(unicode_cord.Substring(0, 2, arena()), StringValueIs("€€"));
  EXPECT_THAT(unicode_view.Substring(0, 2, arena()), StringValueIs("€€"));
  EXPECT_THAT(unicode_cord.Substring(1, 2, arena()), StringValueIs("€"));
  EXPECT_THAT(unicode_view.Substring(1, 2, arena()), StringValueIs("€"));
  EXPECT_THAT(unicode_cord.Substring(2, 4, arena()), StringValueIs("€€"));
  EXPECT_THAT(unicode_view.Substring(2, 4, arena()), StringValueIs("€€"));
  EXPECT_THAT(unicode_cord.Substring(4, 6, arena()), StringValueIs("€€"));
  EXPECT_THAT(unicode_view.Substring(4, 6, arena()), StringValueIs("€€"));
  EXPECT_THAT(unicode_cord.Substring(0, 6, arena()), StringValueIs("€€€€€€"));
  EXPECT_THAT(unicode_view.Substring(0, 6, arena()), StringValueIs("€€€€€€"));
  EXPECT_THAT(unicode_cord.Substring(6, 6, arena()), StringValueIs(""));
  EXPECT_THAT(unicode_view.Substring(6, 6, arena()), StringValueIs(""));
  EXPECT_THAT(unicode_cord.Substring(2, arena()), StringValueIs("€€€€"));
  EXPECT_THAT(unicode_view.Substring(2, arena()), StringValueIs("€€€€"));

  EXPECT_THAT(unicode_cord.Substring(0, 7, arena()),
              ErrorValueIs(absl::InvalidArgumentError(
                  "<string>.substring(<start>, <end>): <start> or <end> is "
                  "greater than <string>.size()")));
  EXPECT_THAT(unicode_cord.Substring(-1, arena()),
              ErrorValueIs(absl::InvalidArgumentError(
                  "<string>.substring(<start>): <start> is less than 0")));
}

TEST_F(StringValueTest, Join) {
  using ::cel::runtime_internal::CreateNoMatchingOverloadError;
  using ::cel::test::ErrorValueIs;
  using ::cel::test::StringValueIs;

  StringValue separator = StringValue::WrapUnsafe(",");
  Value result;

  // Empty list.
  auto list_builder0 = NewListValueBuilder(arena());
  auto list0 = std::move(*list_builder0).Build();
  EXPECT_THAT(separator.Join(list0, descriptor_pool(), message_factory(),
                             arena(), &result),
              IsOk());
  EXPECT_THAT(result, StringValueIs(""));

  // Single element list.
  auto list_builder1 = NewListValueBuilder(arena());
  ASSERT_THAT(list_builder1->Add(StringValue::WrapUnsafe("foo")), IsOk());
  auto list1 = std::move(*list_builder1).Build();
  EXPECT_THAT(separator.Join(list1, descriptor_pool(), message_factory(),
                             arena(), &result),
              IsOk());
  EXPECT_THAT(result, StringValueIs("foo"));

  // Multi element list.
  auto list_builder2 = NewListValueBuilder(arena());
  ASSERT_THAT(list_builder2->Add(StringValue::WrapUnsafe("foo")), IsOk());
  ASSERT_THAT(list_builder2->Add(StringValue::WrapUnsafe("bar")), IsOk());
  ASSERT_THAT(list_builder2->Add(StringValue::WrapUnsafe("baz")), IsOk());
  auto list2 = std::move(*list_builder2).Build();
  EXPECT_THAT(separator.Join(list2, descriptor_pool(), message_factory(),
                             arena(), &result),
              IsOk());
  EXPECT_THAT(result, StringValueIs("foo,bar,baz"));

  // List with non-string.
  auto list_builder3 = NewListValueBuilder(arena());
  ASSERT_THAT(list_builder3->Add(IntValue(1)), IsOk());
  auto list3 = std::move(*list_builder3).Build();
  EXPECT_THAT(separator.Join(list3, descriptor_pool(), message_factory(),
                             arena(), &result),
              IsOk());
  EXPECT_THAT(result, ErrorValueIs(CreateNoMatchingOverloadError("join")));

  // List with string and non-string.
  auto list_builder4 = NewListValueBuilder(arena());
  ASSERT_THAT(list_builder4->Add(StringValue::WrapUnsafe("foo")), IsOk());
  ASSERT_THAT(list_builder4->Add(IntValue(1)), IsOk());
  auto list4 = std::move(*list_builder4).Build();
  EXPECT_THAT(separator.Join(list4, descriptor_pool(), message_factory(),
                             arena(), &result),
              IsOk());
  EXPECT_THAT(result, ErrorValueIs(CreateNoMatchingOverloadError("join")));
}

TEST_F(StringValueTest, JoinRepeatedAnyUnpackError) {
  using ::cel::test::ErrorValueIs;

  StringValue separator = StringValue::WrapUnsafe(",");
  const auto* repeated_any_field =
      TestAllTypes::descriptor()->FindFieldByName("repeated_any");
  ASSERT_NE(repeated_any_field, nullptr);

  {
    TestAllTypes message;
    message.add_repeated_any()->set_type_url(
        "type.googleapis.com/example.UnknownType");
    Value list =
        ParsedRepeatedFieldValue(&message, repeated_any_field, arena());
    ASSERT_TRUE(list.IsList());

    Value result;
    ASSERT_THAT(separator.Join(list.GetList(), descriptor_pool(),
                               message_factory(), arena(), &result),
                IsOk());
    EXPECT_THAT(result,
                ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument,
                                      HasSubstr("unable to find descriptor"))));
  }

  {
    TestAllTypes message;
    google::protobuf::StringValue packed_string;
    packed_string.set_value("hello");
    ASSERT_TRUE(message.add_repeated_any()->PackFrom(packed_string));
    message.add_repeated_any()->set_type_url(
        "type.googleapis.com/example.UnknownType");
    Value list =
        ParsedRepeatedFieldValue(&message, repeated_any_field, arena());
    ASSERT_TRUE(list.IsList());

    Value result;
    ASSERT_THAT(separator.Join(list.GetList(), descriptor_pool(),
                               message_factory(), arena(), &result),
                IsOk());
    EXPECT_THAT(result,
                ErrorValueIs(StatusIs(absl::StatusCode::kInvalidArgument,
                                      HasSubstr("unable to find descriptor"))));
  }
}

TEST_F(StringValueTest, Reverse) {
  using ::cel::test::StringValueIs;

  EXPECT_THAT(StringValue().Reverse(arena()), StringValueIs(""));
  EXPECT_THAT(StringValue::WrapUnsafe("").Reverse(arena()), StringValueIs(""));
  EXPECT_THAT(StringValue::WrapUnsafe("hello").Reverse(arena()),
              StringValueIs("olleh"));
  EXPECT_THAT(StringValue::WrapUnsafe("aμc").Reverse(arena()),
              StringValueIs("cμa"));
  EXPECT_THAT(
      StringValue::WrapUnsafe(
          "This string is large enough to not be stored inline!")
          .Reverse(arena()),
      StringValueIs("!enilni derots eb ton ot hguone egral si gnirts sihT"));
  EXPECT_THAT(StringValue::From(absl::Cord("hello"), arena()).Reverse(arena()),
              StringValueIs("olleh"));
  EXPECT_THAT(StringValue::From(absl::Cord("aμc"), arena()).Reverse(arena()),
              StringValueIs("cμa"));
  EXPECT_THAT(
      StringValue::From(
          absl::Cord("This string is large enough to not be stored inline!"),
          arena())
          .Reverse(arena()),
      StringValueIs("!enilni derots eb ton ot hguone egral si gnirts sihT"));
}

TEST_F(StringValueTest, Literal) {
  using ::cel::test::StringValueIs;

  EXPECT_THAT(StringValue::Literal("Hello, World!"),
              StringValueIs("Hello, World!"));
}

TEST_F(StringValueTest, IndexOfFragmentedCord) {
  // Multi-byte UTF-8 ("a€😀b€😀c" padded > kSmallByteStringCapacity so
  // StringValue stays Cord-backed) split mid-character across chunk boundaries.
  const std::string flat_text =
      "0123456789"
      "a\xe2\x82\xac\xf0\x9f\x98\x80"
      "b\xe2\x82\xac\xf0\x9f\x98\x80"
      "c"
      "0123456789";
  StringValue flat = StringValue::WrapUnsafe(flat_text);
  absl::Cord fragmented_cord = absl::MakeFragmentedCord(
      {"01234", "56789", "a\xe2", "\x82\xac\xf0\x9f",
       "\x98\x80"
       "b",
       "\xe2\x82", "\xac\xf0", "\x9f\x98\x80", "c0123", "456789"});
  ASSERT_EQ(fragmented_cord.TryFlat(), absl::nullopt);
  StringValue fragmented = StringValue::From(fragmented_cord, arena());
  ASSERT_EQ(fragmented.TryFlat(), absl::nullopt);

  const std::string needle_text = "\xe2\x82\xac\xf0\x9f\x98\x80";
  absl::Cord needle_cord =
      absl::MakeFragmentedCord({"\xe2\x82", "\xac\xf0\x9f", "\x98\x80"});
  ASSERT_EQ(needle_cord.TryFlat(), absl::nullopt);
  StringValue needle_flat = StringValue::WrapUnsafe(needle_text);

  // Fragmented StringValue needle (> kSmallByteStringCapacity) matching at the
  // end of the haystack (covering rem == 0 in CordStartsWith).
  const std::string long_needle_text =
      "b\xe2\x82\xac\xf0\x9f\x98\x80"
      "c0123456789";
  absl::Cord long_needle_cord =
      absl::MakeFragmentedCord({"b\xe2", "\x82\xac\xf0",
                                "\x9f\x98\x80"
                                "c01",
                                "23456", "789"});
  // Pad to exceed kSmallByteStringCapacity (23 bytes).
  absl::Cord suffix_needle_cord = absl::MakeFragmentedCord(
      {"\xe2\x82", "\xac\xf0\x9f\x98\x80", "b\xe2\x82\xac", "\xf0\x9f\x98\x80",
       "c0123", "456789"});
  ASSERT_EQ(suffix_needle_cord.TryFlat(), absl::nullopt);
  StringValue needle_fragmented =
      StringValue::From(suffix_needle_cord, arena());
  ASSERT_EQ(needle_fragmented.TryFlat(), absl::nullopt);

  // Partial-prefix mismatch across chunks for both string_view and Cord needle.
  const std::string partial_mismatch_sv = "012345678X";
  absl::Cord partial_mismatch_cord =
      absl::MakeFragmentedCord({"01234", "56789", "a\xe2",
                                "\x82\xac"
                                "ZZZZZZZZZZ"});
  ASSERT_EQ(partial_mismatch_cord.TryFlat(), absl::nullopt);

  EXPECT_THAT(fragmented.IndexOf(needle_text), Optional(Eq(11)));
  EXPECT_THAT(fragmented.IndexOf(needle_cord), Optional(Eq(11)));
  EXPECT_THAT(fragmented.IndexOf(needle_flat), Optional(Eq(11)));
  EXPECT_THAT(fragmented.IndexOf(long_needle_text), Optional(Eq(13)));
  EXPECT_THAT(fragmented.IndexOf(long_needle_cord), Optional(Eq(13)));
  EXPECT_THAT(fragmented.IndexOf(needle_fragmented), Optional(Eq(11)));
  EXPECT_THAT(fragmented.IndexOf(""), Optional(Eq(0)));
  EXPECT_THAT(fragmented.IndexOf(absl::Cord("")), Optional(Eq(0)));
  EXPECT_THAT(fragmented.IndexOf("missing"), Eq(absl::nullopt));
  EXPECT_THAT(fragmented.IndexOf(partial_mismatch_sv), Eq(absl::nullopt));
  EXPECT_THAT(fragmented.IndexOf(partial_mismatch_cord), Eq(absl::nullopt));
  EXPECT_THAT(fragmented.IndexOf(absl::MakeFragmentedCord({"miss", "ing"})),
              Eq(absl::nullopt));

  // Verify parity with flat representation across all code-point positions,
  // including out-of-range and empty-needle edge cases.
  for (int64_t pos = -1; pos <= 29; ++pos) {
    EXPECT_EQ(fragmented.IndexOf(needle_text, pos),
              flat.IndexOf(needle_text, pos));
    EXPECT_EQ(fragmented.IndexOf(needle_cord, pos),
              flat.IndexOf(needle_cord, pos));
    EXPECT_EQ(fragmented.IndexOf(needle_fragmented, pos),
              flat.IndexOf(needle_fragmented, pos));
    EXPECT_EQ(fragmented.IndexOf("", pos), flat.IndexOf("", pos));
    EXPECT_EQ(fragmented.IndexOf(absl::Cord(""), pos),
              flat.IndexOf(absl::Cord(""), pos));
    EXPECT_EQ(fragmented.IndexOf("9", pos), flat.IndexOf("9", pos));
  }
}

TEST_F(StringValueTest, LastIndexOfFragmentedCord) {
  const std::string flat_text =
      "0123456789"
      "a\xe2\x82\xac\xf0\x9f\x98\x80"
      "b\xe2\x82\xac\xf0\x9f\x98\x80"
      "c"
      "0123456789";
  StringValue flat = StringValue::WrapUnsafe(flat_text);
  absl::Cord fragmented_cord = absl::MakeFragmentedCord(
      {"01234", "56789", "a\xe2", "\x82\xac\xf0\x9f",
       "\x98\x80"
       "b",
       "\xe2\x82", "\xac\xf0", "\x9f\x98\x80", "c0123", "456789"});
  ASSERT_EQ(fragmented_cord.TryFlat(), absl::nullopt);
  StringValue fragmented = StringValue::From(fragmented_cord, arena());
  ASSERT_EQ(fragmented.TryFlat(), absl::nullopt);

  const std::string needle_text = "\xe2\x82\xac\xf0\x9f\x98\x80";
  absl::Cord needle_cord =
      absl::MakeFragmentedCord({"\xe2\x82", "\xac\xf0\x9f", "\x98\x80"});
  ASSERT_EQ(needle_cord.TryFlat(), absl::nullopt);
  StringValue needle_flat = StringValue::WrapUnsafe(needle_text);

  absl::Cord suffix_needle_cord = absl::MakeFragmentedCord(
      {"\xe2\x82", "\xac\xf0\x9f\x98\x80", "b\xe2\x82\xac", "\xf0\x9f\x98\x80",
       "c0123", "456789"});
  ASSERT_EQ(suffix_needle_cord.TryFlat(), absl::nullopt);
  StringValue needle_fragmented =
      StringValue::From(suffix_needle_cord, arena());
  ASSERT_EQ(needle_fragmented.TryFlat(), absl::nullopt);

  EXPECT_THAT(fragmented.LastIndexOf(needle_text), Optional(Eq(14)));
  EXPECT_THAT(fragmented.LastIndexOf(needle_cord), Optional(Eq(14)));
  EXPECT_THAT(fragmented.LastIndexOf(needle_flat), Optional(Eq(14)));
  EXPECT_THAT(fragmented.LastIndexOf(needle_fragmented), Optional(Eq(11)));
  EXPECT_THAT(fragmented.LastIndexOf(""), Optional(Eq(27)));
  EXPECT_THAT(fragmented.LastIndexOf(absl::Cord("")), Optional(Eq(27)));
  EXPECT_THAT(fragmented.LastIndexOf("missing"), Eq(absl::nullopt));
  EXPECT_THAT(fragmented.LastIndexOf(absl::MakeFragmentedCord({"miss", "ing"})),
              Eq(absl::nullopt));

  for (int64_t pos = -1; pos <= 29; ++pos) {
    EXPECT_EQ(fragmented.LastIndexOf(needle_text, pos),
              flat.LastIndexOf(needle_text, pos));
    EXPECT_EQ(fragmented.LastIndexOf(needle_cord, pos),
              flat.LastIndexOf(needle_cord, pos));
    EXPECT_EQ(fragmented.LastIndexOf(needle_fragmented, pos),
              flat.LastIndexOf(needle_fragmented, pos));
    EXPECT_EQ(fragmented.LastIndexOf("", pos), flat.LastIndexOf("", pos));
    EXPECT_EQ(fragmented.LastIndexOf(absl::Cord(""), pos),
              flat.LastIndexOf(absl::Cord(""), pos));
    EXPECT_EQ(fragmented.LastIndexOf("a", pos), flat.LastIndexOf("a", pos));
  }
}

TEST_F(StringValueTest, SplitFragmentedCord) {
  using ::cel::test::ListValueElements;
  using ::cel::test::ListValueIs;
  using ::cel::test::StringValueIs;

  // Include false-positive ':' bytes (mid-string and trailing) and exceed
  // kSmallByteStringCapacity so StringValue stays Cord-backed.
  const std::string flat_text =
      "a:x\xe2\x82\xac::b\xf0\x9f\x98\x80::c0123456789:::";
  StringValue fragmented = StringValue::From(
      absl::MakeFragmentedCord({"a:x\xe2", "\x82\xac:", ":b\xf0\x9f",
                                "\x98\x80:", ":c0123", "456789:", "::"}),
      arena());
  ASSERT_EQ(fragmented.TryFlat(), absl::nullopt);
  StringValue flat_delim = StringValue::WrapUnsafe("::");
  StringValue empty_delim = StringValue::WrapUnsafe("");

  // Non-empty delimiter straddling chunk boundaries across limit = 0, 1, 2, -1.
  EXPECT_THAT(
      fragmented.Split(flat_delim, 0, arena()),
      IsOkAndHolds(ListValueIs(ListValueElements(
          ElementsAre(), descriptor_pool(), message_factory(), arena()))));
  EXPECT_THAT(fragmented.Split(flat_delim, 1, arena()),
              IsOkAndHolds(ListValueIs(ListValueElements(
                  ElementsAre(StringValueIs(flat_text)), descriptor_pool(),
                  message_factory(), arena()))));
  EXPECT_THAT(
      fragmented.Split(flat_delim, 2, arena()),
      IsOkAndHolds(ListValueIs(ListValueElements(
          ElementsAre(StringValueIs("a:x\xe2\x82\xac"),
                      StringValueIs("b\xf0\x9f\x98\x80::c0123456789:::")),
          descriptor_pool(), message_factory(), arena()))));
  EXPECT_THAT(fragmented.Split(flat_delim, -1, arena()),
              IsOkAndHolds(ListValueIs(ListValueElements(
                  ElementsAre(StringValueIs("a:x\xe2\x82\xac"),
                              StringValueIs("b\xf0\x9f\x98\x80"),
                              StringValueIs("c0123456789"), StringValueIs(":")),
                  descriptor_pool(), message_factory(), arena()))));

  // Missing delimiter hitting false-positive first-byte near end and npos path.
  EXPECT_THAT(fragmented.Split(StringValue::WrapUnsafe(":!"), -1, arena()),
              IsOkAndHolds(ListValueIs(ListValueElements(
                  ElementsAre(StringValueIs(flat_text)), descriptor_pool(),
                  message_factory(), arena()))));
  EXPECT_THAT(fragmented.Split(StringValue::WrapUnsafe("QQ"), -1, arena()),
              IsOkAndHolds(ListValueIs(ListValueElements(
                  ElementsAre(StringValueIs(flat_text)), descriptor_pool(),
                  message_factory(), arena()))));

  // Fragmented Cord-backed delimiter (> kSmallByteStringCapacity).
  StringValue long_delim =
      StringValue::From(absl::MakeFragmentedCord(
                            {"---DELIM_", "PART_1_", "---DELIM_", "PART_2---"}),
                        arena());
  ASSERT_EQ(long_delim.TryFlat(), absl::nullopt);
  StringValue long_haystack = StringValue::From(
      absl::MakeFragmentedCord(
          {"head---X", "---DELIM_PART_1_", "---DELIM_PART_2---", "tail---"}),
      arena());
  ASSERT_EQ(long_haystack.TryFlat(), absl::nullopt);
  EXPECT_THAT(
      long_haystack.Split(long_delim, -1, arena()),
      IsOkAndHolds(ListValueIs(ListValueElements(
          ElementsAre(StringValueIs("head---X"), StringValueIs("tail---")),
          descriptor_pool(), message_factory(), arena()))));

  // Empty delimiter splits by UTF-8 code point across chunk boundaries on a
  // Cord-backed StringValue (> kSmallByteStringCapacity).
  StringValue utf8_cord_val =
      StringValue::From(absl::MakeFragmentedCord({"a\xe2", "\x82\xac\xf0\x9f",
                                                  "\x98\x80"
                                                  "012345",
                                                  "6789abcdef", "ghijkl"}),
                        arena());
  ASSERT_EQ(utf8_cord_val.TryFlat(), absl::nullopt);
  EXPECT_THAT(utf8_cord_val.Split(empty_delim, 3, arena()),
              IsOkAndHolds(ListValueIs(ListValueElements(
                  ElementsAre(StringValueIs("a"), StringValueIs("\xe2\x82\xac"),
                              StringValueIs("\xf0\x9f\x98\x80"
                                            "0123456789abcdefghijkl")),
                  descriptor_pool(), message_factory(), arena()))));
  ASSERT_OK_AND_ASSIGN(Value all_chars,
                       utf8_cord_val.Split(empty_delim, -1, arena()));
  EXPECT_THAT(all_chars.GetList().Size(), IsOkAndHolds(Eq(25)));
}

TEST_F(StringValueTest, ReplaceFragmentedCord) {
  using ::cel::test::StringValueIs;

  // Exceed kSmallByteStringCapacity with false-positive ':' bytes so
  // StringValue stays Cord-backed and exercises CordFindOffset fallback paths.
  const std::string flat_text =
      "a:x\xe2\x82\xac::b\xf0\x9f\x98\x80::c0123456789:";
  StringValue flat = StringValue::WrapUnsafe(flat_text);
  StringValue fragmented = StringValue::From(
      absl::MakeFragmentedCord({"a:x\xe2", "\x82\xac:", ":b\xf0\x9f",
                                "\x98\x80:", ":c0123", "456789:"}),
      arena());
  ASSERT_EQ(fragmented.TryFlat(), absl::nullopt);
  StringValue flat_needle = StringValue::WrapUnsafe("::");
  StringValue empty_needle = StringValue::WrapUnsafe("");
  StringValue replacement = StringValue::WrapUnsafe("/");

  for (int64_t limit : {-1, 0, 1, 2, 10}) {
    ASSERT_OK_AND_ASSIGN(
        Value flat_res, flat.Replace(flat_needle, replacement, limit, arena()));
    EXPECT_THAT(fragmented.Replace(flat_needle, replacement, limit, arena()),
                IsOkAndHolds(StringValueIs(flat_res.GetString().ToString())));

    ASSERT_OK_AND_ASSIGN(
        Value flat_empty_res,
        flat.Replace(empty_needle, replacement, limit, arena()));
    EXPECT_THAT(
        fragmented.Replace(empty_needle, replacement, limit, arena()),
        IsOkAndHolds(StringValueIs(flat_empty_res.GetString().ToString())));
  }

  // Fragmented Cord-backed needle (> kSmallByteStringCapacity).
  StringValue long_needle =
      StringValue::From(absl::MakeFragmentedCord({"---NEEDLE_", "PART_1_",
                                                  "---NEEDLE_", "PART_2---"}),
                        arena());
  ASSERT_EQ(long_needle.TryFlat(), absl::nullopt);
  StringValue long_haystack = StringValue::From(
      absl::MakeFragmentedCord(
          {"pre---X", "---NEEDLE_PART_1_", "---NEEDLE_PART_2---", "post---"}),
      arena());
  ASSERT_EQ(long_haystack.TryFlat(), absl::nullopt);
  EXPECT_THAT(long_haystack.Replace(long_needle, replacement, -1, arena()),
              IsOkAndHolds(StringValueIs("pre---X/post---")));
  EXPECT_THAT(long_haystack.Replace(StringValue::WrapUnsafe("post---!"),
                                    replacement, -1, arena()),
              IsOkAndHolds(StringValueIs(
                  "pre---X---NEEDLE_PART_1_---NEEDLE_PART_2---post---")));
}

TEST_F(StringValueTest, FragmentedCordLargeInput) {
  using ::cel::test::StringValueIs;

  // Build a deeply fragmented Cord with thousands of small chunks to verify
  // linear-time traversal without repeated Subcord/RemovePrefix tree rebuilds.
  constexpr size_t kNumChunks = 4096;
  std::vector<std::string> chunks;
  chunks.reserve(kNumChunks + 1);
  for (size_t i = 0; i < kNumChunks; ++i) {
    chunks.push_back((i % 2 == 0) ? "ab" : "cd");
  }
  chunks.push_back("Z");
  std::vector<absl::string_view> chunk_views(chunks.begin(), chunks.end());
  absl::Cord large_cord = absl::MakeFragmentedCord(chunk_views);
  ASSERT_EQ(large_cord.TryFlat(), absl::nullopt);
  StringValue value = StringValue::From(large_cord, arena());

  EXPECT_THAT(value.IndexOf("Z"), Optional(Eq(2 * kNumChunks)));
  EXPECT_THAT(value.LastIndexOf("Z"), Optional(Eq(2 * kNumChunks)));
  EXPECT_THAT(value.IndexOf("bcd"), Optional(Eq(1)));
  EXPECT_THAT(value.LastIndexOf("bcd"), Optional(Eq(2 * kNumChunks - 3)));

  ASSERT_OK_AND_ASSIGN(Value split_res,
                       value.Split(StringValue::WrapUnsafe("bc"), -1, arena()));
  ASSERT_OK_AND_ASSIGN(size_t split_size, split_res.GetList().Size());
  EXPECT_EQ(split_size, kNumChunks / 2 + 1);

  ASSERT_OK_AND_ASSIGN(
      Value replace_res,
      value.Replace(StringValue::WrapUnsafe("abcd"),
                    StringValue::WrapUnsafe("X"), -1, arena()));
  EXPECT_THAT(replace_res,
              StringValueIs(std::string(kNumChunks / 2, 'X') + "Z"));
}

}  // namespace
}  // namespace cel
