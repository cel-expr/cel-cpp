// Copyright 2026 Google LLC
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

#include "cel-cpp/internal/re2_options.h"

#include <cstdint>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/internal/testing.h"
#include "re2/re2.h"

namespace cel::internal {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::testing::HasSubstr;

TEST(Re2OptionsTest, MakeRE2OptionsDisablesLogErrors) {
  EXPECT_FALSE(MakeRE2Options().log_errors());
}

TEST(Re2OptionsTest, ValidRegexPasses) {
  RE2 re("[a-z]+", MakeRE2Options());
  EXPECT_THAT(CheckRE2(re, /*max_program_size=*/0), IsOk());
  EXPECT_THAT(CheckRE2(re, /*max_program_size=*/-1), IsOk());
  EXPECT_THAT(CheckRE2(re, /*max_program_size=*/100), IsOk());
}

TEST(Re2OptionsTest, InvalidRegexReturnsInvalidArgument) {
  RE2 re("[unclosed", MakeRE2Options());
  EXPECT_THAT(CheckRE2(re, /*max_program_size=*/0),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("invalid regular expression")));
}

TEST(Re2OptionsTest, PatternTooLargeReturnsInvalidArgument) {
  RE2::Options options = MakeRE2Options();
  // Use max_mem >= 3 so (max_mem * 2 / 3) > 0; values yielding 0 fall back to
  // RE2's default 100k instruction limit.
  options.set_max_mem(64);
  RE2 re("[a-z]{500}", options);
  ASSERT_EQ(re.error_code(), RE2::ErrorPatternTooLarge);
  EXPECT_THAT(CheckRE2(re, /*max_program_size=*/0),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("regular expression too large")));
}

TEST(Re2OptionsTest, ExceedsMaxProgramSizeReturnsInvalidArgument) {
  RE2 re("a{150}", MakeRE2Options());
  ASSERT_TRUE(re.ok());
  EXPECT_THAT(CheckRE2(re, /*max_program_size=*/100),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("exceeds max allowed size")));
}

TEST(Re2OptionsTest, ExceedsMaxReverseProgramSizeReturnsInvalidArgument) {
  // Start-anchored pattern omits the leading DotStar in forward Prog, while
  // the reversed Prog is unanchored and adds DotStar, so
  // ReverseProgramSize() > ProgramSize().
  RE2 re("^(?:a|b){20}", MakeRE2Options());
  ASSERT_TRUE(re.ok());
  ASSERT_GT(re.ReverseProgramSize(), re.ProgramSize());

  EXPECT_THAT(CheckRE2(re, /*max_program_size=*/re.ProgramSize()),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("exceeds max allowed size")));
  EXPECT_THAT(CheckRE2(re, /*max_program_size=*/re.ReverseProgramSize()),
              IsOk());
}

TEST(Re2OptionsTest, ReverseProgramFailureRejectedWhenBounded) {
  // Forward Prog gets 2/3 of max_mem while ReverseProg gets 1/3. Binary-search
  // for the minimum max_mem where forward compilation succeeds so the test is
  // invariant to sizeof(Prog), sizeof(Prog::Inst), and RE2 version.
  constexpr absl::string_view kPattern = "a{500}";
  // Start at 3 so both (max_mem * 2 / 3) and (max_mem / 3) are >= 1.
  int64_t low = 3;
  int64_t high = 1 << 20;
  while (low < high) {
    int64_t mid = low + (high - low) / 2;
    RE2::Options probe_options = MakeRE2Options();
    probe_options.set_max_mem(mid);
    if (RE2(kPattern, probe_options).ok()) {
      high = mid;
    } else {
      low = mid + 1;
    }
  }
  RE2::Options options = MakeRE2Options();
  options.set_max_mem(low);
  RE2 re(kPattern, options);
  ASSERT_TRUE(re.ok());
  ASSERT_GT(re.ProgramSize(), 0);
  ASSERT_LT(re.ProgramSize(), 10000);
  ASSERT_EQ(re.ReverseProgramSize(), -1);

  EXPECT_THAT(CheckRE2(re, /*max_program_size=*/0), IsOk());
  EXPECT_THAT(CheckRE2(re, /*max_program_size=*/-1), IsOk());
  EXPECT_THAT(CheckRE2(re, /*max_program_size=*/10000),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("exceeds max allowed size")));
}

}  // namespace
}  // namespace cel::internal
