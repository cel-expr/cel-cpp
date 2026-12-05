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
#include "base/attribute.h"
#include "base/attribute_set.h"
#include "base/function_result.h"
#include "base/function_result_set.h"
#include "common/internal/unknowns.h"
#include "common/native_type.h"
#include "common/unknown.h"
#include "common/value.h"
#include "common/value_testing.h"
#include "internal/testing.h"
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

  UnknownValue funcs_only = common_internal::MakeUnknownValue(
      Unknown(FunctionResultSet({FunctionResult("f")})), arena());
  EXPECT_EQ(funcs_only.MatchAttribute(Attribute("user")),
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

TEST_F(UnknownValueTest, ContainsFunction) {
  EXPECT_FALSE(UnknownValue().ContainsFunction("foo"));

  common_internal::UnknownTree tree(arena());
  common_internal::UnknownRoot* root = tree.Root();
  auto* foo_node = root->SetFunction(&tree, "foo");
  EXPECT_NE(root->SetFunction(&tree, "baz"), nullptr);

  UnknownValue first = common_internal::MakeUnknownValue(
      root, nullptr,
      common_internal::CreateUnknownFunctionSet(foo_node, arena()));
  EXPECT_TRUE(first.ContainsFunction("foo"));
  EXPECT_FALSE(first.ContainsFunction("baz"));
  EXPECT_FALSE(first.ContainsFunction("missing"));
}

TEST_F(UnknownValueTest, ForEachAttributeStringAndFunction) {
  std::vector<std::string> attrs;
  std::vector<std::string> funcs;
  UnknownValue().ForEachAttributeString(
      [&](absl::string_view s) { attrs.emplace_back(s); });
  UnknownValue().ForEachFunction(
      [&](absl::string_view s) { funcs.emplace_back(s); });
  EXPECT_THAT(attrs, IsEmpty());
  EXPECT_THAT(funcs, IsEmpty());

  UnknownValue unknown = common_internal::MakeUnknownValue(
      Unknown(
          AttributeSet({
              Attribute("user", {AttributeQualifier::OfInt(3),
                                 AttributeQualifier::OfString("email")}),
              Attribute("headers",
                        {AttributeQualifier::OfString("content-type")}),
              Attribute("m", {AttributeQualifier::OfUint(1)}),
              Attribute("m", {AttributeQualifier::OfBool(true)}),
              Attribute("x"),
          }),
          FunctionResultSet({FunctionResult("foo"), FunctionResult("bar")})),
      arena());

  unknown.ForEachAttributeString(
      [&](absl::string_view s) { attrs.emplace_back(s); });
  unknown.ForEachFunction([&](absl::string_view s) { funcs.emplace_back(s); });

  EXPECT_THAT(
      attrs, UnorderedElementsAre("user[3].email", R"(headers["content-type"])",
                                  "m[1u]", "m[true]", "x"));
  EXPECT_THAT(funcs, UnorderedElementsAre("foo", "bar"));
}

TEST_F(UnknownValueTest, Equality) {
  EXPECT_EQ(UnknownValue(), UnknownValue());

  UnknownValue same_root_a = common_internal::MakeUnknownValue(
      Unknown(
          AttributeSet({Attribute("a", {AttributeQualifier::OfString("b")})}),
          FunctionResultSet({FunctionResult("f1")})),
      arena());
  UnknownValue same_root_copy = same_root_a;
  EXPECT_EQ(same_root_a, same_root_copy);
  EXPECT_NE(same_root_a, UnknownValue());

  UnknownValue diff_root_a = common_internal::MakeUnknownValue(
      Unknown(
          AttributeSet({Attribute("a", {AttributeQualifier::OfString("b")})}),
          FunctionResultSet({FunctionResult("f1")})),
      arena());
  EXPECT_EQ(same_root_a, diff_root_a);

  UnknownValue ancestor = common_internal::MakeUnknownValue(
      Unknown(AttributeSet({Attribute("a")}),
              FunctionResultSet({FunctionResult("f1")})),
      arena());
  EXPECT_NE(same_root_a, ancestor);

  UnknownValue diff_func = common_internal::MakeUnknownValue(
      Unknown(
          AttributeSet({Attribute("a", {AttributeQualifier::OfString("b")})}),
          FunctionResultSet({FunctionResult("f2")})),
      arena());
  EXPECT_NE(same_root_a, diff_func);

  UnknownValue extra_attr = common_internal::MakeUnknownValue(
      Unknown(AttributeSet({Attribute("a", {AttributeQualifier::OfString("b")}),
                            Attribute("c")}),
              FunctionResultSet({FunctionResult("f1")})),
      arena());
  EXPECT_NE(same_root_a, extra_attr);

  UnknownValue extra_func = common_internal::MakeUnknownValue(
      Unknown(
          AttributeSet({Attribute("a", {AttributeQualifier::OfString("b")})}),
          FunctionResultSet({FunctionResult("f1"), FunctionResult("f2")})),
      arena());
  EXPECT_NE(same_root_a, extra_func);

  UnknownValue diff_root_ac = common_internal::MakeUnknownValue(
      Unknown(
          AttributeSet({Attribute("a", {AttributeQualifier::OfString("c")})}),
          FunctionResultSet({FunctionResult("f1")})),
      arena());
  EXPECT_NE(same_root_a, diff_root_ac);

  UnknownValue attr_prefix_and_cd = common_internal::MakeUnknownValue(
      Unknown(
          AttributeSet({Attribute("a"),
                        Attribute("c", {AttributeQualifier::OfString("d")})})),
      arena());
  UnknownValue attr_ab_and_cd = common_internal::MakeUnknownValue(
      Unknown(
          AttributeSet({Attribute("a", {AttributeQualifier::OfString("b")}),
                        Attribute("c", {AttributeQualifier::OfString("d")})})),
      arena());
  EXPECT_NE(attr_prefix_and_cd, attr_ab_and_cd);
  EXPECT_NE(attr_ab_and_cd, attr_prefix_and_cd);

  common_internal::UnknownTree tree(arena());
  common_internal::UnknownRoot* root = tree.Root();
  auto* node_a =
      root->Attributes()->Step(&tree, AttributeQualifierView::OfString("a"));
  auto* node_ab = node_a->Step(&tree, AttributeQualifierView::OfString("b"));
  auto* node_ac = node_a->Step(&tree, AttributeQualifierView::OfString("c"));
  auto* f1_node = root->SetFunction(&tree, "f1");
  auto* f2_node = root->SetFunction(&tree, "f2");

  const auto* ab_set =
      common_internal::CreateUnknownAttributeSet(node_ab, arena());
  const auto* ac_set =
      common_internal::CreateUnknownAttributeSet(node_ac, arena());
  const auto* f1_set =
      common_internal::CreateUnknownFunctionSet(f1_node, arena());
  const auto* f2_set =
      common_internal::CreateUnknownFunctionSet(f2_node, arena());

  UnknownValue shared_ab_f1 =
      common_internal::MakeUnknownValue(root, ab_set, f1_set);
  UnknownValue shared_ab_f1_distinct_sets = common_internal::MakeUnknownValue(
      root, common_internal::CreateUnknownAttributeSet(node_ab, arena()),
      common_internal::CreateUnknownFunctionSet(f1_node, arena()));
  UnknownValue shared_ac_f1 =
      common_internal::MakeUnknownValue(root, ac_set, f1_set);
  UnknownValue shared_ab_f2 =
      common_internal::MakeUnknownValue(root, ab_set, f2_set);
  EXPECT_EQ(shared_ab_f1, shared_ab_f1_distinct_sets);
  EXPECT_NE(shared_ab_f1, shared_ac_f1);
  EXPECT_NE(shared_ab_f1, shared_ab_f2);
  EXPECT_NE(diff_root_a, shared_ac_f1);

  UnknownValue shared_funcs_f1 =
      common_internal::MakeUnknownValue(root, nullptr, f1_set);
  UnknownValue shared_funcs_f1_copy =
      common_internal::MakeUnknownValue(root, nullptr, f1_set);
  UnknownValue shared_funcs_f2 =
      common_internal::MakeUnknownValue(root, nullptr, f2_set);
  UnknownValue diff_root_funcs_f1 = common_internal::MakeUnknownValue(
      Unknown(FunctionResultSet({FunctionResult("f1")})), arena());
  UnknownValue diff_root_funcs_f2 = common_internal::MakeUnknownValue(
      Unknown(FunctionResultSet({FunctionResult("f2")})), arena());
  EXPECT_EQ(shared_funcs_f1, shared_funcs_f1_copy);
  EXPECT_NE(shared_funcs_f1, shared_funcs_f2);
  EXPECT_EQ(shared_funcs_f1, diff_root_funcs_f1);
  EXPECT_NE(shared_funcs_f1, diff_root_funcs_f2);
  EXPECT_NE(diff_root_funcs_f1, shared_funcs_f2);
}

}  // namespace
}  // namespace cel
