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

#include <sstream>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/base/attribute.h"
#include "cel-cpp/base/attribute_set.h"
#include "cel-cpp/common/internal/unknowns.h"
#include "cel-cpp/common/native_type.h"
#include "cel-cpp/common/unknown.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/common/value_testing.h"
#include "cel-cpp/internal/testing.h"
#include "google/protobuf/io/zero_copy_stream_impl_lite.h"

namespace cel {
namespace {

using ::absl_testing::StatusIs;
using testing::IsEmpty;
using testing::UnorderedElementsAre;

using UnknownValueTest = common_internal::ValueTest<>;

TEST_F(UnknownValueTest, Kind) {
  EXPECT_EQ(UnknownValue().kind(), UnknownValue::kKind);
  EXPECT_EQ(Value(UnknownValue()).kind(), UnknownValue::kKind);
}

TEST_F(UnknownValueTest, DebugString) {
  {
    std::ostringstream out;
    out << UnknownValue();
    EXPECT_EQ(out.str(), "");
  }
  {
    std::ostringstream out;
    out << Value(UnknownValue());
    EXPECT_EQ(out.str(), "");
  }
}

TEST_F(UnknownValueTest, SerializeTo) {
  google::protobuf::io::CordOutputStream output;
  EXPECT_THAT(
      UnknownValue().SerializeTo(descriptor_pool(), message_factory(), &output),
      StatusIs(absl::StatusCode::kFailedPrecondition));
}

TEST_F(UnknownValueTest, ConvertToJson) {
  auto* message = NewArenaValueMessage();
  EXPECT_THAT(UnknownValue().ConvertToJson(descriptor_pool(), message_factory(),
                                           message),
              StatusIs(absl::StatusCode::kFailedPrecondition));
}

TEST_F(UnknownValueTest, NativeTypeId) {
  EXPECT_EQ(NativeTypeId::Of(UnknownValue()),
            NativeTypeId::For<UnknownValue>());
  EXPECT_EQ(NativeTypeId::Of(Value(UnknownValue())),
            NativeTypeId::For<UnknownValue>());
}

TEST_F(UnknownValueTest, MatchAttribute) {
  EXPECT_EQ(UnknownValue().MatchAttribute(Attribute("user")),
            AttributePattern::MatchType::NONE);

  Attribute attr_user_email("user", {AttributeQualifier::OfInt(3),
                                     AttributeQualifier::OfString("email")});
  Attribute attr_var("x");
  Attribute attr_uint("m", {AttributeQualifier::OfUint(1)});
  Attribute attr_bool("m", {AttributeQualifier::OfBool(true)});
  UnknownValue unknown = common_internal::MakeUnknownValue(
      Unknown(AttributeSet({attr_user_email, attr_var, attr_uint, attr_bool})),
      arena());

  EXPECT_EQ(unknown.MatchAttribute(Attribute("")),
            AttributePattern::MatchType::NONE);
  EXPECT_EQ(unknown.MatchAttribute(Attribute("x", {AttributeQualifier()})),
            AttributePattern::MatchType::FULL);
  EXPECT_EQ(unknown.MatchAttribute(Attribute("other", {AttributeQualifier()})),
            AttributePattern::MatchType::NONE);
  EXPECT_EQ(unknown.MatchAttribute(Attribute("user")),
            AttributePattern::MatchType::PARTIAL);
  EXPECT_EQ(
      unknown.MatchAttribute(Attribute("user", {AttributeQualifier::OfInt(3)})),
      AttributePattern::MatchType::PARTIAL);
  EXPECT_EQ(unknown.MatchAttribute(attr_user_email),
            AttributePattern::MatchType::FULL);
  EXPECT_EQ(unknown.MatchAttribute(
                Attribute("user", {AttributeQualifier::OfInt(3),
                                   AttributeQualifier::OfString("email"),
                                   AttributeQualifier::OfString("sub")})),
            AttributePattern::MatchType::FULL);
  EXPECT_EQ(unknown.MatchAttribute(
                Attribute("user", {AttributeQualifier::OfInt(3),
                                   AttributeQualifier::OfString("name")})),
            AttributePattern::MatchType::NONE);
  EXPECT_EQ(
      unknown.MatchAttribute(Attribute("user", {AttributeQualifier::OfInt(4)})),
      AttributePattern::MatchType::NONE);
  EXPECT_EQ(unknown.MatchAttribute(
                Attribute("user", {AttributeQualifier::OfUint(3)})),
            AttributePattern::MatchType::NONE);
  EXPECT_EQ(unknown.MatchAttribute(
                Attribute("user", {AttributeQualifier::OfBool(true)})),
            AttributePattern::MatchType::NONE);
  EXPECT_EQ(unknown.MatchAttribute(Attribute("x")),
            AttributePattern::MatchType::FULL);
  EXPECT_EQ(unknown.MatchAttribute(
                Attribute("x", {AttributeQualifier::OfString("nested")})),
            AttributePattern::MatchType::FULL);
  EXPECT_EQ(unknown.MatchAttribute(attr_uint),
            AttributePattern::MatchType::FULL);
  EXPECT_EQ(
      unknown.MatchAttribute(Attribute("m", {AttributeQualifier::OfInt(1)})),
      AttributePattern::MatchType::NONE);
  EXPECT_EQ(unknown.MatchAttribute(attr_bool),
            AttributePattern::MatchType::FULL);
  EXPECT_EQ(unknown.MatchAttribute(
                Attribute("m", {AttributeQualifier::OfBool(false)})),
            AttributePattern::MatchType::NONE);
  EXPECT_EQ(unknown.MatchAttribute(Attribute("missing")),
            AttributePattern::MatchType::NONE);
  EXPECT_EQ(unknown.MatchAttribute(Attribute("user", {AttributeQualifier()})),
            AttributePattern::MatchType::NONE);
  EXPECT_EQ(unknown.MatchAttribute(Attribute(
                "user", {AttributeQualifier::OfInt(3), AttributeQualifier()})),
            AttributePattern::MatchType::NONE);
}

TEST_F(UnknownValueTest, MatchAttributeSharedRoot) {
  common_internal::UnknownTree tree(arena());
  common_internal::UnknownRoot* root = tree.Root();
  auto* node_a =
      root->Attributes()->Step(&tree, AttributeQualifierView::OfString("a"));
  auto* node_ab = node_a->Step(&tree, AttributeQualifierView::OfString("b"));
  auto* node_ac = node_a->Step(&tree, AttributeQualifierView::OfString("c"));
  auto* node_acd = node_ac->Step(&tree, AttributeQualifierView::OfString("d"));
  auto* node_x =
      root->Attributes()->Step(&tree, AttributeQualifierView::OfString("x"));

  UnknownValue first = common_internal::MakeUnknownValue(
      root, common_internal::CreateUnknownAttributeSet(node_ab, arena()),
      nullptr);
  const auto* second_attrs = common_internal::MergeUnknownAttributeSets(
      common_internal::CreateUnknownAttributeSet(node_x, arena()),
      common_internal::CreateUnknownAttributeSet(node_acd, arena()), arena());
  UnknownValue second =
      common_internal::MakeUnknownValue(root, second_attrs, nullptr);

  EXPECT_EQ(first.MatchAttribute(Attribute("a")),
            AttributePattern::MatchType::PARTIAL);
  EXPECT_EQ(
      first.MatchAttribute(Attribute("a", {AttributeQualifier::OfString("b")})),
      AttributePattern::MatchType::FULL);
  EXPECT_EQ(
      first.MatchAttribute(Attribute("a", {AttributeQualifier::OfString("c")})),
      AttributePattern::MatchType::NONE);
  EXPECT_EQ(
      first.MatchAttribute(Attribute("a", {AttributeQualifier::OfString("c"),
                                           AttributeQualifier::OfString("d")})),
      AttributePattern::MatchType::NONE);
  EXPECT_EQ(second.MatchAttribute(Attribute("x")),
            AttributePattern::MatchType::FULL);
  EXPECT_EQ(second.MatchAttribute(
                Attribute("a", {AttributeQualifier::OfString("c")})),
            AttributePattern::MatchType::PARTIAL);
  EXPECT_EQ(second.MatchAttribute(
                Attribute("a", {AttributeQualifier::OfString("b")})),
            AttributePattern::MatchType::NONE);
}

TEST_F(UnknownValueTest, ForEachAttributeString) {
  std::vector<std::string> attrs;
  UnknownValue().ForEachAttributeString(
      [&](absl::string_view s) { attrs.emplace_back(s); });
  EXPECT_THAT(attrs, IsEmpty());

  UnknownValue unknown = common_internal::MakeUnknownValue(
      Unknown(AttributeSet({
          Attribute("user", {AttributeQualifier::OfInt(3),
                             AttributeQualifier::OfString("email")}),
          Attribute("headers", {AttributeQualifier::OfString("content-type")}),
          Attribute("m", {AttributeQualifier::OfUint(1)}),
          Attribute("m", {AttributeQualifier::OfBool(true)}),
          Attribute("x"),
      })),
      arena());

  unknown.ForEachAttributeString(
      [&](absl::string_view s) { attrs.emplace_back(s); });

  EXPECT_THAT(
      attrs, UnorderedElementsAre("user[3].email", R"(headers["content-type"])",
                                  "m[1u]", "m[true]", "x"));
}

}  // namespace
}  // namespace cel
