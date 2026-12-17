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

#include "cel-cpp/eval/public/structs/legacy_type_adapter.h"

#include "cel-cpp/eval/public/structs/proto_message_type_adapter.h"
#include "cel-cpp/eval/testutil/test_message.pb.h"
#include "cel-cpp/internal/testing.h"

namespace google::api::expr::runtime {
namespace {

TEST(LegacyTypeAdapter, Basic) {
  ProtoMessageTypeAdapter adapter(TestMessage::descriptor(), nullptr);
  LegacyTypeAdapter type_adapter(&adapter);

  EXPECT_EQ(type_adapter.access_apis(), &adapter);
}

}  // namespace
}  // namespace google::api::expr::runtime
