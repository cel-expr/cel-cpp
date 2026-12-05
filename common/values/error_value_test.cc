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

#include "absl/status/status.h"
#include "common/native_type.h"
#include "common/value.h"
#include "common/value_testing.h"
#include "internal/testing.h"
#include "internal/utf8.h"
#include "runtime/internal/errors.h"
#include "google/protobuf/io/zero_copy_stream_impl_lite.h"

namespace cel {
namespace {

using ::absl_testing::StatusIs;
using ::testing::_;
using ::testing::EndsWith;
using ::testing::IsEmpty;
using ::testing::Le;
using ::testing::Not;
using ::testing::StartsWith;

using ErrorValueTest = common_internal::ValueTest<>;

TEST_F(ErrorValueTest, Default) {
  ErrorValue value;
  EXPECT_THAT(value.ToStatus(), StatusIs(absl::StatusCode::kUnknown));
}

TEST_F(ErrorValueTest, OkStatus) {
  EXPECT_DEBUG_DEATH(
      static_cast<void>(ErrorValue::From(absl::OkStatus(), arena())), _);
}

TEST_F(ErrorValueTest, Kind) {
  EXPECT_EQ(ErrorValue::From(absl::CancelledError(), arena()).kind(),
            ErrorValue::kKind);
  EXPECT_EQ(Value(ErrorValue::From(absl::CancelledError(), arena())).kind(),
            ErrorValue::kKind);
}

TEST_F(ErrorValueTest, DebugString) {
  {
    std::ostringstream out;
    out << ErrorValue::From(absl::CancelledError(), arena());
    EXPECT_THAT(out.str(), Not(IsEmpty()));
  }
  {
    std::ostringstream out;
    out << Value(ErrorValue::From(absl::CancelledError(), arena()));
    EXPECT_THAT(out.str(), Not(IsEmpty()));
  }
}

TEST_F(ErrorValueTest, SerializeTo) {
  google::protobuf::io::CordOutputStream output;
  EXPECT_THAT(
      ErrorValue().SerializeTo(descriptor_pool(), message_factory(), &output),
      StatusIs(absl::StatusCode::kFailedPrecondition));
}

TEST_F(ErrorValueTest, ConvertToJson) {
  auto* message = NewArenaValueMessage();
  EXPECT_THAT(
      ErrorValue().ConvertToJson(descriptor_pool(), message_factory(), message),
      StatusIs(absl::StatusCode::kFailedPrecondition));
}

TEST_F(ErrorValueTest, NativeTypeId) {
  EXPECT_EQ(NativeTypeId::Of(ErrorValue::From(absl::CancelledError(), arena())),
            NativeTypeId::For<ErrorValue>());
  EXPECT_EQ(NativeTypeId::Of(
                Value(ErrorValue::From(absl::CancelledError(), arena()))),
            NativeTypeId::For<ErrorValue>());
}

TEST_F(ErrorValueTest, NoSuchKeyErrorTruncatesLargeKey) {
  std::string large_key(16384, 'k');
  ErrorValue error = NoSuchKeyError(large_key, arena());
  EXPECT_TRUE(IsNoSuchKey(error));
  EXPECT_THAT(error.ToStatus(), StatusIs(absl::StatusCode::kNotFound));
  EXPECT_THAT(error.ToStatus().message().size(), Le(256));
  EXPECT_THAT(error.ToStatus().message(),
              StartsWith("Key not found in map : "));
  EXPECT_THAT(error.ToStatus().message(), EndsWith("..."));

  // Runtime internal helper truncates identically.
  absl::Status runtime_err = runtime_internal::CreateNoSuchKeyError(large_key);
  EXPECT_THAT(runtime_err, StatusIs(absl::StatusCode::kNotFound));
  EXPECT_THAT(runtime_err.message().size(), Le(256));
  EXPECT_THAT(runtime_err.message(), EndsWith("..."));

  // Short keys are preserved verbatim without ellipsis.
  ErrorValue short_err = NoSuchKeyError("short_key", arena());
  EXPECT_EQ(short_err.ToStatus().message(), "Key not found in map : short_key");

  // Truncation respects multi-byte UTF-8 boundaries (3-byte '€' = 0xe2 0x82
  // 0xac; 43 * 3 = 129 bytes > 128, so truncates cleanly to 42 * 3 = 126).
  std::string utf8_key;
  for (int i = 0; i < 60; ++i) {
    utf8_key.append("\xe2\x82\xac");
  }
  ErrorValue utf8_err = NoSuchKeyError(utf8_key, arena());
  EXPECT_TRUE(internal::Utf8IsValid(utf8_err.ToStatus().message()));
  EXPECT_THAT(utf8_err.ToStatus().message(), EndsWith("\xe2\x82\xac..."));
  EXPECT_THAT(utf8_err.ToStatus().message().size(), Le(256));
}

}  // namespace
}  // namespace cel
