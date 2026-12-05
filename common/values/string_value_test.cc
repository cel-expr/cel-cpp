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
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "absl/hash/hash.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/cord.h"
#include "absl/strings/cord_test_helpers.h"
#include "absl/strings/string_view.h"
#include "common/native_type.h"
#include "common/value.h"
#include "common/value_testing.h"
#include "common/values/int_value.h"
#include "internal/testing.h"
#include "runtime/internal/errors.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::cel::test::StringValueIs;
using ::testing::Eq;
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
  EXPECT_THAT(StringValue::Literal("Hello, World!"),
              StringValueIs("Hello, World!"));
}

TEST_F(StringValueTest, FragmentedCordStringOps) {
  // Fragment a multi-byte UTF-8 string across chunk boundaries so every Cord
  // scan path (IndexOf, LastIndexOf, Split(""), Replace("")) crosses chunks.
  absl::Cord fragmented = absl::MakeFragmentedCord(
      {"a\xe2", "\x82\xac", "b\xe2\x82", "\xac", "c\xf0\x9f", "\x98\x80"});
  StringValue value = StringValue::From(fragmented, arena());
  StringValue needle_view = StringValue::WrapUnsafe("€b");
  StringValue needle_cord =
      StringValue::From(absl::MakeFragmentedCord({"\xe2\x82",
                                                  "\xac"
                                                  "b"}),
                        arena());

  EXPECT_THAT(value.IndexOf(needle_view), Optional(Eq(1)));
  EXPECT_THAT(value.IndexOf(needle_cord), Optional(Eq(1)));
  EXPECT_THAT(value.IndexOf("€", 2), Optional(Eq(3)));
  EXPECT_THAT(value.IndexOf(absl::MakeFragmentedCord({"\xe2", "\x82\xac"}), 2),
              Optional(Eq(3)));
  EXPECT_THAT(value.IndexOf(""), Optional(Eq(0)));
  EXPECT_THAT(value.IndexOf("", 6), Optional(Eq(6)));
  EXPECT_EQ(value.IndexOf("", 7), std::nullopt);
  EXPECT_THAT(value.LastIndexOf("€"), Optional(Eq(3)));
  EXPECT_THAT(value.LastIndexOf(absl::MakeFragmentedCord({"\xe2", "\x82\xac"})),
              Optional(Eq(3)));
  EXPECT_THAT(value.LastIndexOf("€", 2), Optional(Eq(1)));
  EXPECT_THAT(
      value.LastIndexOf(absl::MakeFragmentedCord({"\xe2", "\x82\xac"}), 2),
      Optional(Eq(1)));
  EXPECT_THAT(value.LastIndexOf(""), Optional(Eq(6)));
  EXPECT_THAT(value.LastIndexOf("", 6), Optional(Eq(6)));

  ASSERT_OK_AND_ASSIGN(Value split_result,
                       value.Split(StringValue(), /*limit=*/-1, arena()));
  ASSERT_TRUE(split_result.IsList());
  EXPECT_THAT(split_result.GetList().Size(), IsOkAndHolds(6));
  ASSERT_OK_AND_ASSIGN(
      Value joined,
      StringValue().Join(split_result.GetList(), descriptor_pool(),
                         message_factory(), arena()));
  EXPECT_THAT(joined, StringValueIs("a€b€c\xf0\x9f\x98\x80"));

  ASSERT_OK_AND_ASSIGN(
      Value replace_result,
      value.Replace(StringValue(), StringValue::WrapUnsafe("-"), /*limit=*/-1,
                    arena()));
  EXPECT_THAT(replace_result, StringValueIs("-a-€-b-€-c-\xf0\x9f\x98\x80-"));
}

TEST_F(StringValueTest, LargeFragmentedCordOps) {
  // Slice an unaligned multi-byte UTF-8 stream ("a€😀" = 8 bytes, 3 code
  // points) into 256 chunks of 509 bytes (~130 KiB) so multi-byte sequences
  // cross chunk boundaries and absl::Cord forms a multi-level CordRepBtree.
  constexpr size_t kChunkCount = 256;
  constexpr size_t kChunkSize = 509;
  constexpr absl::string_view kPattern = "a\xe2\x82\xac\xf0\x9f\x98\x80";
  std::string flat;
  flat.reserve(kChunkCount * kChunkSize + kPattern.size());
  while (flat.size() < kChunkCount * kChunkSize) {
    flat.append(kPattern);
  }
  const size_t total_code_points = (flat.size() / kPattern.size()) * 3;
  std::vector<absl::string_view> chunks;
  chunks.reserve(kChunkCount + 1);
  for (size_t offset = 0; offset < flat.size(); offset += kChunkSize) {
    chunks.push_back(absl::string_view(flat).substr(offset, kChunkSize));
  }
  absl::Cord cord = absl::MakeFragmentedCord(chunks);
  StringValue value = StringValue::From(cord, arena());

  EXPECT_EQ(value.IndexOf("z"), std::nullopt);
  EXPECT_EQ(value.LastIndexOf("z"), std::nullopt);
  EXPECT_EQ(value.IndexOf(absl::Cord("z")), std::nullopt);
  EXPECT_EQ(value.LastIndexOf(absl::Cord("z")), std::nullopt);
  EXPECT_THAT(value.IndexOf("\xf0\x9f\x98\x80"), Optional(Eq(2)));
  EXPECT_THAT(value.LastIndexOf("\xf0\x9f\x98\x80"),
              Optional(Eq(total_code_points - 1)));

  ASSERT_OK_AND_ASSIGN(Value limited_split,
                       value.Split(StringValue(), /*limit=*/64, arena()));
  ASSERT_TRUE(limited_split.IsList());
  EXPECT_THAT(limited_split.GetList().Size(), IsOkAndHolds(64));

  ASSERT_OK_AND_ASSIGN(
      Value replace_result,
      value.Replace(StringValue(), StringValue(), /*limit=*/-1, arena()));
  ASSERT_TRUE(replace_result.IsString());
  EXPECT_EQ(replace_result.GetString().Size(), total_code_points);

  // Unlimited Split("") followed by Join("") verifies inline small StringValue
  // construction avoids O(N*C) per-element Cord walks.
  absl::Cord medium_cord =
      absl::MakeFragmentedCord({absl::string_view(flat).substr(0, 509),
                                absl::string_view(flat).substr(509, 509),
                                absl::string_view(flat).substr(1018, 509),
                                absl::string_view(flat).substr(1527, 509),
                                absl::string_view(flat).substr(2036, 509),
                                absl::string_view(flat).substr(2545, 509),
                                absl::string_view(flat).substr(3054, 509),
                                absl::string_view(flat).substr(3563, 533)});
  ASSERT_EQ(medium_cord.size(), 4096);
  StringValue medium_value = StringValue::From(medium_cord, arena());
  ASSERT_OK_AND_ASSIGN(
      Value unlimited_split,
      medium_value.Split(StringValue(), /*limit=*/-1, arena()));
  ASSERT_TRUE(unlimited_split.IsList());
  EXPECT_THAT(unlimited_split.GetList().Size(),
              IsOkAndHolds((4096 / kPattern.size()) * 3));
  ASSERT_OK_AND_ASSIGN(
      Value roundtrip,
      StringValue().Join(unlimited_split.GetList(), descriptor_pool(),
                         message_factory(), arena()));
  EXPECT_THAT(roundtrip, StringValueIs(flat.substr(0, 4096)));
}

}  // namespace
}  // namespace cel
