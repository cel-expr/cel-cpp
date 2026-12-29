// Copyright 2022 Google LLC
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      https://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "cel-cpp/eval/public/structs/protobuf_descriptor_type_provider.h"

#include <optional>

#include "google/protobuf/wrappers.pb.h"
#include "cel-cpp/eval/public/cel_value.h"
#include "cel-cpp/eval/public/structs/legacy_type_info_apis.h"
#include "cel-cpp/internal/testing.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"

namespace google::api::expr::runtime {
namespace {

TEST(ProtobufDescriptorProvider, Basic) {
  ProtobufDescriptorProvider provider(
      google::protobuf::DescriptorPool::generated_pool(),
      google::protobuf::MessageFactory::generated_factory());
  auto type_adapter = provider.ProvideLegacyType("google.protobuf.Int64Value");
  std::optional<const LegacyTypeInfoApis*> type_info =
      provider.ProvideLegacyTypeInfo("google.protobuf.Int64Value");

  ASSERT_TRUE(type_adapter.has_value());
  ASSERT_TRUE(type_adapter->access_apis() != nullptr);
  ASSERT_TRUE(type_info.has_value());
  ASSERT_TRUE(type_info != nullptr);

  google::protobuf::Int64Value int64_value;
  CelValue::MessageWrapper int64_cel_value(&int64_value, *type_info);
  EXPECT_EQ((*type_info)->GetTypename(int64_cel_value),
            "google.protobuf.Int64Value");
}

// This is an implementation detail, but testing for coverage.
TEST(ProtobufDescriptorProvider, MemoizesAdapters) {
  ProtobufDescriptorProvider provider(
      google::protobuf::DescriptorPool::generated_pool(),
      google::protobuf::MessageFactory::generated_factory());
  auto type_adapter = provider.ProvideLegacyType("google.protobuf.Int64Value");

  ASSERT_TRUE(type_adapter.has_value());
  ASSERT_TRUE(type_adapter->access_apis() != nullptr);

  auto type_adapter2 = provider.ProvideLegacyType("google.protobuf.Int64Value");
  ASSERT_TRUE(type_adapter2.has_value());

  EXPECT_EQ(type_adapter->access_apis(), type_adapter2->access_apis());
}

TEST(ProtobufDescriptorProvider, NotFound) {
  ProtobufDescriptorProvider provider(
      google::protobuf::DescriptorPool::generated_pool(),
      google::protobuf::MessageFactory::generated_factory());
  auto type_adapter = provider.ProvideLegacyType("UnknownType");
  auto type_info = provider.ProvideLegacyTypeInfo("UnknownType");

  ASSERT_FALSE(type_adapter.has_value());
  ASSERT_FALSE(type_info.has_value());
}

}  // namespace
}  // namespace google::api::expr::runtime
