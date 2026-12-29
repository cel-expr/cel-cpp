// Copyright 2021 Google LLC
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

#include "cel-cpp/internal/utf8.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

#include "absl/base/macros.h"
#include "absl/base/nullability.h"
#include "absl/base/optimization.h"
#include "absl/log/absl_check.h"
#include "absl/strings/cord.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/internal/unicode.h"

// Implementation is based on
// https://go.googlesource.com/go/+/refs/heads/master/src/unicode/utf8/utf8.go
// but adapted for C++.

namespace cel::internal {

namespace {

constexpr uint8_t kUtf8RuneSelf = 0x80;
constexpr size_t kUtf8Max = 4;

constexpr uint8_t kLow = 0x80;
constexpr uint8_t kHigh = 0xbf;

constexpr uint8_t kMaskX = 0x3f;
constexpr uint8_t kMask2 = 0x1f;
constexpr uint8_t kMask3 = 0xf;
constexpr uint8_t kMask4 = 0x7;

constexpr uint8_t kTX = 0x80;
constexpr uint8_t kT2 = 0xc0;
constexpr uint8_t kT3 = 0xe0;
constexpr uint8_t kT4 = 0xf0;

constexpr uint8_t kXX = 0xf1;
constexpr uint8_t kAS = 0xf0;
constexpr uint8_t kS1 = 0x02;
constexpr uint8_t kS2 = 0x13;
constexpr uint8_t kS3 = 0x03;
constexpr uint8_t kS4 = 0x23;
constexpr uint8_t kS5 = 0x34;
constexpr uint8_t kS6 = 0x04;
constexpr uint8_t kS7 = 0x44;

// NOLINTBEGIN
// clang-format off
constexpr uint8_t kLeading[256] = {
  //   1    2    3    4    5    6    7    8    9    A    B    C    D    E    F
  kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, // 0x00-0x0F
  kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, // 0x10-0x1F
  kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, // 0x20-0x2F
  kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, // 0x30-0x3F
  kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, // 0x40-0x4F
  kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, // 0x50-0x5F
  kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, // 0x60-0x6F
  kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, kAS, // 0x70-0x7F
  //   1    2    3    4    5    6    7    8    9    A    B    C    D    E    F
  kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, // 0x80-0x8F
  kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, // 0x90-0x9F
  kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, // 0xA0-0xAF
  kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, // 0xB0-0xBF
  kXX, kXX, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, // 0xC0-0xCF
  kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, kS1, // 0xD0-0xDF
  kS2, kS3, kS3, kS3, kS3, kS3, kS3, kS3, kS3, kS3, kS3, kS3, kS3, kS4, kS3, kS3, // 0xE0-0xEF
  kS5, kS6, kS6, kS6, kS7, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, kXX, // 0xF0-0xFF
};
// clang-format on
// NOLINTEND

constexpr std::pair<const uint8_t, const uint8_t> kAccept[16] = {
    {kLow, kHigh}, {0xa0, kHigh}, {kLow, 0x9f}, {0x90, kHigh},
    {kLow, 0x8f},  {0x0, 0x0},    {0x0, 0x0},   {0x0, 0x0},
    {0x0, 0x0},    {0x0, 0x0},    {0x0, 0x0},   {0x0, 0x0},
    {0x0, 0x0},    {0x0, 0x0},    {0x0, 0x0},   {0x0, 0x0},
};

class StringReader final {
 public:
  constexpr explicit StringReader(absl::string_view input) : input_(input) {}

  size_t Remaining() const { return input_.size(); }

  bool HasRemaining() const { return !input_.empty(); }

  absl::string_view Peek(size_t n) {
    ABSL_ASSERT(n <= Remaining());
    return input_.substr(0, n);
  }

  char Read() {
    ABSL_ASSERT(HasRemaining());
    char value = input_.front();
    input_.remove_prefix(1);
    return value;
  }

  void Advance(size_t n) {
    ABSL_ASSERT(n <= Remaining());
    input_.remove_prefix(n);
  }

  void Reset(absl::string_view input) { input_ = input; }

 private:
  absl::string_view input_;
};

class CordReader final {
 public:
  explicit CordReader(const absl::Cord& input)
      : it_(input.char_begin()), remaining_(input.size()) {}

  size_t Remaining() const { return remaining_; }

  bool HasRemaining() const { return remaining_ != 0; }

  absl::string_view Peek(size_t n) {
    ABSL_ASSERT(n > 0);
    ABSL_ASSERT(n <= Remaining());
    ABSL_ASSERT(n <= kUtf8Max - 1);
    absl::string_view chunk = absl::Cord::ChunkRemaining(it_);
    if (ABSL_PREDICT_TRUE(n <= chunk.size())) {
      return chunk.substr(0, n);
    }
    // The requested bytes span multiple chunks. Copy at most kUtf8Max - 1
    // bytes into a small stack buffer without mutating the underlying Cord.
    size_t copied = chunk.size();
    std::memcpy(scratch_, chunk.data(), copied);
    absl::Cord::CharIterator next = it_;
    absl::Cord::Advance(&next, copied);
    while (copied < n) {
      chunk = absl::Cord::ChunkRemaining(next);
      size_t to_copy = std::min(n - copied, chunk.size());
      std::memcpy(scratch_ + copied, chunk.data(), to_copy);
      copied += to_copy;
      if (copied < n) {
        absl::Cord::Advance(&next, to_copy);
      }
    }
    return absl::string_view(scratch_, n);
  }

  char Read() {
    ABSL_ASSERT(HasRemaining());
    char value = *it_;
    ++it_;
    --remaining_;
    return value;
  }

  void Advance(size_t n) {
    ABSL_ASSERT(n <= Remaining());
    absl::Cord::Advance(&it_, n);
    remaining_ -= n;
  }

  void Reset(const absl::Cord& input) {
    it_ = input.char_begin();
    remaining_ = input.size();
  }

 private:
  absl::Cord::CharIterator it_;
  size_t remaining_ = 0;
  char scratch_[kUtf8Max - 1];
};

template <typename BufferedByteReader>
bool Utf8IsValidImpl(BufferedByteReader* reader) {
  while (reader->HasRemaining()) {
    const auto b = static_cast<uint8_t>(reader->Read());
    if (b < kUtf8RuneSelf) {
      continue;
    }
    const auto leading = kLeading[b];
    if (leading == kXX) {
      return false;
    }
    const auto size = static_cast<size_t>(leading & 7) - 1;
    if (size > reader->Remaining()) {
      return false;
    }
    const absl::string_view segment = reader->Peek(size);
    const auto& accept = kAccept[leading >> 4];
    if (static_cast<uint8_t>(segment[0]) < accept.first ||
        static_cast<uint8_t>(segment[0]) > accept.second) {
      return false;
    } else if (size == 1) {
    } else if (static_cast<uint8_t>(segment[1]) < kLow ||
               static_cast<uint8_t>(segment[1]) > kHigh) {
      return false;
    } else if (size == 2) {
    } else if (static_cast<uint8_t>(segment[2]) < kLow ||
               static_cast<uint8_t>(segment[2]) > kHigh) {
      return false;
    }
    reader->Advance(size);
  }
  return true;
}

template <typename BufferedByteReader>
size_t Utf8CodePointCountImpl(BufferedByteReader* reader) {
  size_t count = 0;
  while (reader->HasRemaining()) {
    count++;
    const auto b = static_cast<uint8_t>(reader->Read());
    if (b < kUtf8RuneSelf) {
      continue;
    }
    const auto leading = kLeading[b];
    if (leading == kXX) {
      continue;
    }
    auto size = static_cast<size_t>(leading & 7) - 1;
    if (size > reader->Remaining()) {
      continue;
    }
    const absl::string_view segment = reader->Peek(size);
    const auto& accept = kAccept[leading >> 4];
    if (static_cast<uint8_t>(segment[0]) < accept.first ||
        static_cast<uint8_t>(segment[0]) > accept.second) {
      size = 0;
    } else if (size == 1) {
    } else if (static_cast<uint8_t>(segment[1]) < kLow ||
               static_cast<uint8_t>(segment[1]) > kHigh) {
      size = 0;
    } else if (size == 2) {
    } else if (static_cast<uint8_t>(segment[2]) < kLow ||
               static_cast<uint8_t>(segment[2]) > kHigh) {
      size = 0;
    }
    reader->Advance(size);
  }
  return count;
}

template <typename BufferedByteReader>
std::pair<size_t, bool> Utf8ValidateImpl(BufferedByteReader* reader) {
  size_t count = 0;
  while (reader->HasRemaining()) {
    const auto b = static_cast<uint8_t>(reader->Read());
    if (b < kUtf8RuneSelf) {
      count++;
      continue;
    }
    const auto leading = kLeading[b];
    if (leading == kXX) {
      return {count, false};
    }
    const auto size = static_cast<size_t>(leading & 7) - 1;
    if (size > reader->Remaining()) {
      return {count, false};
    }
    const absl::string_view segment = reader->Peek(size);
    const auto& accept = kAccept[leading >> 4];
    if (static_cast<uint8_t>(segment[0]) < accept.first ||
        static_cast<uint8_t>(segment[0]) > accept.second) {
      return {count, false};
    } else if (size == 1) {
      count++;
    } else if (static_cast<uint8_t>(segment[1]) < kLow ||
               static_cast<uint8_t>(segment[1]) > kHigh) {
      return {count, false};
    } else if (size == 2) {
      count++;
    } else if (static_cast<uint8_t>(segment[2]) < kLow ||
               static_cast<uint8_t>(segment[2]) > kHigh) {
      return {count, false};
    } else {
      count++;
    }
    reader->Advance(size);
  }
  return {count, true};
}

}  // namespace

bool Utf8IsValid(absl::string_view str) {
  StringReader reader(str);
  bool valid = Utf8IsValidImpl(&reader);
  ABSL_ASSERT((reader.Reset(str), valid == Utf8ValidateImpl(&reader).second));
  return valid;
}

bool Utf8IsValid(const absl::Cord& str) {
  CordReader reader(str);
  bool valid = Utf8IsValidImpl(&reader);
  ABSL_ASSERT((reader.Reset(str), valid == Utf8ValidateImpl(&reader).second));
  return valid;
}

size_t Utf8CodePointCount(absl::string_view str) {
  StringReader reader(str);
  return Utf8CodePointCountImpl(&reader);
}

size_t Utf8CodePointCount(const absl::Cord& str) {
  CordReader reader(str);
  return Utf8CodePointCountImpl(&reader);
}

std::pair<size_t, bool> Utf8Validate(absl::string_view str) {
  StringReader reader(str);
  auto result = Utf8ValidateImpl(&reader);
  ABSL_ASSERT((reader.Reset(str), result.second == Utf8IsValidImpl(&reader)));
  return result;
}

std::pair<size_t, bool> Utf8Validate(const absl::Cord& str) {
  CordReader reader(str);
  auto result = Utf8ValidateImpl(&reader);
  ABSL_ASSERT((reader.Reset(str), result.second == Utf8IsValidImpl(&reader)));
  return result;
}

namespace {

size_t Utf8DecodeImpl(uint8_t b, uint8_t leading, size_t size,
                      absl::string_view str,
                      char32_t* absl_nullable code_point) {
  const auto& accept = kAccept[leading >> 4];
  const auto b1 = static_cast<uint8_t>(str.front());
  if (ABSL_PREDICT_FALSE(b1 < accept.first || b1 > accept.second)) {
    if (code_point != nullptr) {
      *code_point = kUnicodeReplacementCharacter;
    }
    return 1;
  }
  if (size <= 1) {
    if (code_point != nullptr) {
      *code_point = (static_cast<char32_t>(b & kMask2) << 6) |
                    static_cast<char32_t>(b1 & kMaskX);
    }
    return 2;
  }
  str.remove_prefix(1);
  const auto b2 = static_cast<uint8_t>(str.front());
  if (ABSL_PREDICT_FALSE(b2 < kLow || b2 > kHigh)) {
    if (code_point != nullptr) {
      *code_point = kUnicodeReplacementCharacter;
    }
    return 1;
  }
  if (size <= 2) {
    if (code_point != nullptr) {
      *code_point = (static_cast<char32_t>(b & kMask3) << 12) |
                    (static_cast<char32_t>(b1 & kMaskX) << 6) |
                    static_cast<char32_t>(b2 & kMaskX);
    }
    return 3;
  }
  str.remove_prefix(1);
  const auto b3 = static_cast<uint8_t>(str.front());
  if (ABSL_PREDICT_FALSE(b3 < kLow || b3 > kHigh)) {
    if (code_point != nullptr) {
      *code_point = kUnicodeReplacementCharacter;
    }
    return 1;
  }
  if (code_point != nullptr) {
    *code_point = (static_cast<char32_t>(b & kMask4) << 18) |
                  (static_cast<char32_t>(b1 & kMaskX) << 12) |
                  (static_cast<char32_t>(b2 & kMaskX) << 6) |
                  static_cast<char32_t>(b3 & kMaskX);
  }
  return 4;
}

}  // namespace

size_t Utf8Decode(absl::string_view str, char32_t* absl_nullable code_point) {
  ABSL_DCHECK(!str.empty());
  const auto b = static_cast<uint8_t>(str.front());
  if (b < kUtf8RuneSelf) {
    if (code_point != nullptr) {
      *code_point = static_cast<char32_t>(b);
    }
    return 1;
  }
  const auto leading = kLeading[b];
  if (ABSL_PREDICT_FALSE(leading == kXX)) {
    if (code_point != nullptr) {
      *code_point = kUnicodeReplacementCharacter;
    }
    return 1;
  }
  auto size = static_cast<size_t>(leading & 7) - 1;
  str.remove_prefix(1);
  if (ABSL_PREDICT_FALSE(size > str.size())) {
    if (code_point != nullptr) {
      *code_point = kUnicodeReplacementCharacter;
    }
    return 1;
  }
  return Utf8DecodeImpl(b, leading, size, str, code_point);
}

size_t Utf8Decode(const absl::Cord::CharIterator& it,
                  const absl::Cord::CharIterator& end,
                  char32_t* absl_nullable code_point) {
  ABSL_DCHECK_NE(it, end);
  absl::string_view str = absl::Cord::ChunkRemaining(it);
  const auto b = static_cast<uint8_t>(str.front());
  if (b < kUtf8RuneSelf) {
    if (code_point != nullptr) {
      *code_point = static_cast<char32_t>(b);
    }
    return 1;
  }
  const auto leading = kLeading[b];
  if (ABSL_PREDICT_FALSE(leading == kXX)) {
    if (code_point != nullptr) {
      *code_point = kUnicodeReplacementCharacter;
    }
    return 1;
  }
  auto size = static_cast<size_t>(leading & 7) - 1;
  str.remove_prefix(1);
  if (ABSL_PREDICT_TRUE(size <= str.size())) {
    // Fast path.
    return Utf8DecodeImpl(b, leading, size, str, code_point);
  }
  absl::Cord::CharIterator current = it;
  absl::Cord::Advance(&current, 1);
  if (static_cast<size_t>(absl::Cord::Distance(current, end)) < size) {
    if (code_point != nullptr) {
      *code_point = kUnicodeReplacementCharacter;
    }
    return 1;
  }
  char buffer[3];
  size_t buffer_len = 0;
  while (buffer_len < size) {
    str = absl::Cord::ChunkRemaining(current);
    size_t to_copy = std::min(size_t{3} - buffer_len, str.size());
    std::memcpy(buffer + buffer_len, str.data(), to_copy);
    buffer_len += to_copy;
    absl::Cord::Advance(&current, to_copy);
  }
  return Utf8DecodeImpl(b, leading, size, absl::string_view(buffer, buffer_len),
                        code_point);
}

size_t Utf8Encode(char32_t code_point, std::string* absl_nonnull buffer) {
  ABSL_DCHECK(buffer != nullptr);

  char storage[4];
  size_t storage_len = Utf8Encode(code_point, storage);
  buffer->append(storage, storage_len);
  return storage_len;
}

size_t Utf8Encode(char32_t code_point, char* absl_nonnull buffer) {
  ABSL_DCHECK(buffer != nullptr);

  if (ABSL_PREDICT_FALSE(!UnicodeIsValid(code_point))) {
    code_point = kUnicodeReplacementCharacter;
  }
  size_t storage_len = 0;
  if (code_point <= 0x7f) {
    buffer[storage_len++] = static_cast<char>(static_cast<uint8_t>(code_point));
  } else if (code_point <= 0x7ff) {
    buffer[storage_len++] =
        static_cast<char>(kT2 | static_cast<uint8_t>(code_point >> 6));
    buffer[storage_len++] =
        static_cast<char>(kTX | (static_cast<uint8_t>(code_point) & kMaskX));
  } else if (code_point <= 0xffff) {
    buffer[storage_len++] =
        static_cast<char>(kT3 | static_cast<uint8_t>(code_point >> 12));
    buffer[storage_len++] = static_cast<char>(
        kTX | (static_cast<uint8_t>(code_point >> 6) & kMaskX));
    buffer[storage_len++] =
        static_cast<char>(kTX | (static_cast<uint8_t>(code_point) & kMaskX));
  } else {
    buffer[storage_len++] =
        static_cast<char>(kT4 | static_cast<uint8_t>(code_point >> 18));
    buffer[storage_len++] = static_cast<char>(
        kTX | (static_cast<uint8_t>(code_point >> 12) & kMaskX));
    buffer[storage_len++] = static_cast<char>(
        kTX | (static_cast<uint8_t>(code_point >> 6) & kMaskX));
    buffer[storage_len++] =
        static_cast<char>(kTX | (static_cast<uint8_t>(code_point) & kMaskX));
  }
  return storage_len;
}

}  // namespace cel::internal
