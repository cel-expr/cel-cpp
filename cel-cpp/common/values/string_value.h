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

// IWYU pragma: private, include "cel-cpp/common/value.h"
// IWYU pragma: friend "cel-cpp/common/value.h"

#ifndef THIRD_PARTY_CEL_CPP_COMMON_VALUES_STRING_VALUE_H_
#define THIRD_PARTY_CEL_CPP_COMMON_VALUES_STRING_VALUE_H_

#include <cstddef>
#include <cstdint>
#include <ostream>
#include <string>
#include <type_traits>
#include <utility>

#include "absl/base/attributes.h"
#include "absl/base/nullability.h"
#include "absl/log/absl_check.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/cord.h"
#include "absl/strings/string_view.h"
#include "absl/types/optional.h"
#include "cel-cpp/common/internal/byte_string.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/value_kind.h"
#include "cel-cpp/common/values/values.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/io/zero_copy_stream.h"
#include "google/protobuf/message.h"

#if ABSL_HAVE_ATTRIBUTE(enable_if)
#define CEL_COMMON_INTERNAL_REQUIRE_CONSTEXPR_STRING_VIEW(array)               \
  __attribute__((                                                              \
      enable_if(::cel::common_internal::IsWellFormedStringValueLiteral(array), \
                "Argument '" #array "' must be a 'constexpr char[N]' or a "    \
                "'constexpr absl::string_view'.")))
#else
#define CEL_COMMON_INTERNAL_REQUIRE_CONSTEXPR_STRING_VIEW(array)
#endif

namespace cel {

class Value;
class ListValue;
class StringValue;

namespace common_internal {
absl::string_view LegacyStringValue(const StringValue& value, bool stable,
                                    google::protobuf::Arena* absl_nonnull arena);
constexpr bool IsWellFormedStringValueLiteral(absl::string_view string) {
  for (char c : string) {
    if (c == '\0') {
      return false;
    }
  }
  return true;
}
}  // namespace common_internal

// `StringValue` represents values of the primitive `string` type.
class StringValue final : private common_internal::ValueMixin<StringValue> {
 public:
  static constexpr ValueKind kKind = ValueKind::kString;

  static StringValue From(const char* absl_nullable value,
                          google::protobuf::Arena* absl_nonnull arena
                              ABSL_ATTRIBUTE_LIFETIME_BOUND) {
    return StringValue(common_internal::ByteString::From(value, arena));
  }
  static StringValue From(absl::string_view value,
                          google::protobuf::Arena* absl_nonnull arena
                              ABSL_ATTRIBUTE_LIFETIME_BOUND) {
    return StringValue(common_internal::ByteString::From(value, arena));
  }
  static StringValue From(const absl::Cord& value,
                          google::protobuf::Arena* absl_nonnull arena
                              ABSL_ATTRIBUTE_LIFETIME_BOUND) {
    return StringValue(common_internal::ByteString::From(value, arena));
  }
  static StringValue From(std::string&& value,
                          google::protobuf::Arena* absl_nonnull arena
                              ABSL_ATTRIBUTE_LIFETIME_BOUND) {
    return StringValue(
        common_internal::ByteString::From(std::move(value), arena));
  }

  static StringValue Wrap(absl::string_view value,
                          google::protobuf::Arena* absl_nullable arena
                              ABSL_ATTRIBUTE_LIFETIME_BOUND) {
    return StringValue(common_internal::ByteString::Wrap(value, arena));
  }
  static StringValue Wrap(
      const absl::Cord* absl_nonnull value ABSL_ATTRIBUTE_LIFETIME_BOUND,
      google::protobuf::Arena* absl_nullable arena ABSL_ATTRIBUTE_LIFETIME_BOUND) {
    return StringValue(common_internal::ByteString::Wrap(value, arena));
  }
  static StringValue Wrap(std::nullptr_t, google::protobuf::Arena*) = delete;
  static StringValue Wrap(std::string&& value, google::protobuf::Arena*) = delete;

  // Returns a StringValue that aliases the provided string. Caller must ensure
  // the provided string outlives the use of the returned StringValue.
  static StringValue WrapUnsafe(absl::string_view value) {
    return StringValue(common_internal::ByteString::WrapUnsafe(value));
  }
  static StringValue WrapUnsafe(const absl::Cord* absl_nonnull value) {
    return StringValue(common_internal::ByteString::WrapUnsafe(value));
  }
  static StringValue WrapUnsafe(std::nullptr_t) = delete;

  // Returns a StringValue that aliases the provided string, which must be a
  // compile time constant. This is enforced during compilation when using
  // Clang.
  template <size_t N>
  static StringValue Literal(const char (&value)[N])
      CEL_COMMON_INTERNAL_REQUIRE_CONSTEXPR_STRING_VIEW(value) {
    static_assert(N > 0);
    ABSL_DCHECK_EQ(value[N - 1], '\0');
    return StringValue(common_internal::ByteString::Literal(value));
  }
  static StringValue Literal(absl::string_view value)
      CEL_COMMON_INTERNAL_REQUIRE_CONSTEXPR_STRING_VIEW(value) {
    return StringValue(common_internal::ByteString::Literal(value));
  }
  static StringValue Literal(const std::string&) = delete;
  static StringValue Literal(std::string&&) = delete;

  static StringValue Concat(const StringValue& lhs, const StringValue& rhs,
                            google::protobuf::Arena* absl_nonnull arena
                                ABSL_ATTRIBUTE_LIFETIME_BOUND);

  StringValue() = default;
  StringValue(const StringValue&) = default;
  StringValue(StringValue&&) = default;
  StringValue& operator=(const StringValue&) = default;
  StringValue& operator=(StringValue&&) = default;

  explicit StringValue(const BytesValue& other);

  constexpr ValueKind kind() const { return kKind; }

  absl::string_view GetTypeName() const { return StringType::kName; }

  std::string DebugString() const;

  // See Value::SerializeTo().
  absl::Status SerializeTo(
      const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
      google::protobuf::MessageFactory* absl_nonnull message_factory,
      google::protobuf::io::ZeroCopyOutputStream* absl_nonnull output) const;

  // See Value::ConvertToJson().
  absl::Status ConvertToJson(
      const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
      google::protobuf::MessageFactory* absl_nonnull message_factory,
      google::protobuf::Message* absl_nonnull json) const;

  absl::Status Equal(const Value& other,
                     const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
                     google::protobuf::MessageFactory* absl_nonnull message_factory,
                     google::protobuf::Arena* absl_nonnull arena,
                     Value* absl_nonnull result) const;
  using ValueMixin::Equal;

  StringValue Clone(google::protobuf::Arena* absl_nonnull arena) const {
    return StringValue(value_.Clone(arena));
  }

  bool IsZeroValue() const { return value_.empty(); }

  ABSL_DEPRECATED("Use ToString()")
  std::string NativeString() const { return value_.ToString(); }

  ABSL_DEPRECATED("Use ToStringView()")
  absl::string_view NativeString(
      std::string& scratch
          ABSL_ATTRIBUTE_LIFETIME_BOUND) const ABSL_ATTRIBUTE_LIFETIME_BOUND {
    return value_.ToStringView(&scratch);
  }

  ABSL_DEPRECATED("Use ToCord()")
  absl::Cord NativeCord() const { return value_.ToCord(); }

  template <typename Visitor>
  ABSL_DEPRECATED("Use TryFlat()")
  std::common_type_t<
      std::invoke_result_t<Visitor, absl::string_view>,
      std::invoke_result_t<Visitor, const absl::Cord&>> NativeValue(Visitor&&
                                                                        visitor)
      const {
    return value_.Visit(std::forward<Visitor>(visitor));
  }

  friend void swap(StringValue& lhs, StringValue& rhs) noexcept {
    using std::swap;
    swap(lhs.value_, rhs.value_);
  }

  size_t Size() const;

  bool IsEmpty() const { return value_.empty(); }

  bool Equals(absl::string_view string) const { return value_.Equals(string); }
  bool Equals(const absl::Cord& string) const { return value_.Equals(string); }
  bool Equals(const StringValue& string) const {
    return value_.Equals(string.value_);
  }

  int Compare(absl::string_view string) const { return value_.Compare(string); }
  int Compare(const absl::Cord& string) const { return value_.Compare(string); }
  int Compare(const StringValue& string) const {
    return value_.Compare(string.value_);
  }

  bool StartsWith(absl::string_view string) const {
    return value_.StartsWith(string);
  }
  bool StartsWith(const absl::Cord& string) const {
    return value_.StartsWith(string);
  }
  bool StartsWith(const StringValue& string) const {
    return value_.StartsWith(string.value_);
  }

  bool EndsWith(absl::string_view string) const {
    return value_.EndsWith(string);
  }
  bool EndsWith(const absl::Cord& string) const {
    return value_.EndsWith(string);
  }
  bool EndsWith(const StringValue& string) const {
    return value_.EndsWith(string.value_);
  }

  bool Contains(absl::string_view string) const;
  bool Contains(const absl::Cord& string) const;
  bool Contains(const StringValue& string) const;

  // Returns the 0-based index of the first occurrence of `string` in this
  // string, or `absl::nullopt` if `string` is not found.
  absl::optional<int64_t> IndexOf(absl::string_view string) const;
  absl::optional<int64_t> IndexOf(const absl::Cord& string) const;
  absl::optional<int64_t> IndexOf(const StringValue& string) const;
  // Returns the 0-based index of the first occurrence of `string` in this
  // string at or after `pos`, or `absl::nullopt` if `string` is not found.
  absl::optional<int64_t> IndexOf(absl::string_view string, int64_t pos) const;
  absl::optional<int64_t> IndexOf(const absl::Cord& string, int64_t pos) const;
  absl::optional<int64_t> IndexOf(const StringValue& string, int64_t pos) const;

  // Returns the 0-based index of the last occurrence of `string` in this
  // string, or `absl::nullopt` if `string` is not found.
  absl::optional<int64_t> LastIndexOf(absl::string_view string) const;
  absl::optional<int64_t> LastIndexOf(const absl::Cord& string) const;
  absl::optional<int64_t> LastIndexOf(const StringValue& string) const;
  // Returns the 0-based index of the last occurrence of `string` in this
  // string at or before `pos`, or `absl::nullopt` if `string` is not found.
  absl::optional<int64_t> LastIndexOf(absl::string_view string,
                                      int64_t pos) const;
  absl::optional<int64_t> LastIndexOf(const absl::Cord& string,
                                      int64_t pos) const;
  absl::optional<int64_t> LastIndexOf(const StringValue& string,
                                      int64_t pos) const;

  Value Substring(int64_t start, google::protobuf::Arena* absl_nonnull arena) const;

  Value Substring(int64_t start, int64_t end,
                  google::protobuf::Arena* absl_nonnull arena) const;

  // Returns a new `StringValue` with all lowercase ASCII characters
  // converted to lowercase.
  StringValue LowerAscii(google::protobuf::Arena* absl_nonnull arena) const;

  // Returns a new `StringValue` with all lowercase ASCII characters
  // converted to uppercase.
  StringValue UpperAscii(google::protobuf::Arena* absl_nonnull arena) const;

  StringValue Trim() const;

  // Returns a new `StringValue` with the string surrounded by double quotes.
  StringValue Quote(google::protobuf::Arena* absl_nonnull arena) const;

  // Returns a new `StringValue` with the characters in reverse order.
  StringValue Reverse(google::protobuf::Arena* absl_nonnull arena) const;

  // Joins the elements of `list` with this string using `separator` as the
  // separator.
  absl::Status Join(const ListValue& list,
                    const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
                    google::protobuf::MessageFactory* absl_nonnull message_factory,
                    google::protobuf::Arena* absl_nonnull arena,
                    Value* absl_nonnull result) const;
  absl::StatusOr<Value> Join(
      const ListValue& list,
      const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
      google::protobuf::MessageFactory* absl_nonnull message_factory,
      google::protobuf::Arena* absl_nonnull arena) const;

  // Splits this string on `delimiter`, returning a list of strings. If `limit`
  // is provided and non-negative, the string is split into at most `limit`
  // substrings.
  absl::Status Split(const StringValue& delimiter, int64_t limit,
                     google::protobuf::Arena* absl_nonnull arena,
                     Value* absl_nonnull result) const;
  absl::StatusOr<Value> Split(const StringValue& delimiter, int64_t limit,
                              google::protobuf::Arena* absl_nonnull arena) const;
  absl::Status Split(const StringValue& delimiter,
                     google::protobuf::Arena* absl_nonnull arena,
                     Value* absl_nonnull result) const;
  absl::StatusOr<Value> Split(const StringValue& delimiter,
                              google::protobuf::Arena* absl_nonnull arena) const;

  // Replaces occurrences of `needle` with `replacement`. If `limit` is provided
  // and non-negative, only the first `limit` occurrences are replaced.
  absl::Status Replace(const StringValue& needle,
                       const StringValue& replacement, int64_t limit,
                       google::protobuf::Arena* absl_nonnull arena,
                       Value* absl_nonnull result) const;
  absl::StatusOr<Value> Replace(const StringValue& needle,
                                const StringValue& replacement, int64_t limit,
                                google::protobuf::Arena* absl_nonnull arena) const;
  absl::Status Replace(const StringValue& needle,
                       const StringValue& replacement,
                       google::protobuf::Arena* absl_nonnull arena,
                       Value* absl_nonnull result) const;
  absl::StatusOr<Value> Replace(const StringValue& needle,
                                const StringValue& replacement,
                                google::protobuf::Arena* absl_nonnull arena) const;

  // Returns the character at `pos` as a new `StringValue`. `pos` is a
  // 0-based index based on Unicode code points. Returns `ErrorValue` if `pos`
  // is out of range.
  Value CharAt(int64_t pos, google::protobuf::Arena* absl_nonnull arena) const;

  absl::optional<absl::string_view> TryFlat() const
      ABSL_ATTRIBUTE_LIFETIME_BOUND {
    return value_.TryFlat();
  }

  std::string ToString() const { return value_.ToString(); }

  void CopyToString(std::string* absl_nonnull out) const {
    value_.CopyToString(out);
  }

  void AppendToString(std::string* absl_nonnull out) const {
    value_.AppendToString(out);
  }

  absl::Cord ToCord() const { return value_.ToCord(); }

  void CopyToCord(absl::Cord* absl_nonnull out) const {
    value_.CopyToCord(out);
  }

  void AppendToCord(absl::Cord* absl_nonnull out) const {
    value_.AppendToCord(out);
  }

  absl::string_view ToStringView(
      std::string* absl_nonnull scratch
          ABSL_ATTRIBUTE_LIFETIME_BOUND) const ABSL_ATTRIBUTE_LIFETIME_BOUND {
    return value_.ToStringView(scratch);
  }

  template <typename H>
  friend H AbslHashValue(H state, const StringValue& string) {
    return H::combine(std::move(state), string.value_);
  }

  friend bool operator==(const StringValue& lhs, const StringValue& rhs) {
    return lhs.value_ == rhs.value_;
  }

  friend bool operator<(const StringValue& lhs, const StringValue& rhs) {
    return lhs.value_ < rhs.value_;
  }

 private:
  friend class BytesValue;
  friend class common_internal::ValueMixin<StringValue>;
  friend absl::string_view common_internal::LegacyStringValue(
      const StringValue& value, bool stable, google::protobuf::Arena* absl_nonnull arena);

  explicit StringValue(common_internal::ByteString value) noexcept
      : value_(std::move(value)) {}

  common_internal::ByteString value_;
};

inline bool operator==(const StringValue& lhs, absl::string_view rhs) {
  return lhs.Equals(rhs);
}

inline bool operator==(absl::string_view lhs, const StringValue& rhs) {
  return rhs == lhs;
}

inline bool operator==(const StringValue& lhs, const absl::Cord& rhs) {
  return lhs.Equals(rhs);
}

inline bool operator==(const absl::Cord& lhs, const StringValue& rhs) {
  return rhs == lhs;
}

inline bool operator!=(const StringValue& lhs, absl::string_view rhs) {
  return !operator==(lhs, rhs);
}

inline bool operator!=(absl::string_view lhs, const StringValue& rhs) {
  return !operator==(lhs, rhs);
}

inline bool operator!=(const StringValue& lhs, const absl::Cord& rhs) {
  return !operator==(lhs, rhs);
}

inline bool operator!=(const absl::Cord& lhs, const StringValue& rhs) {
  return !operator==(lhs, rhs);
}

inline bool operator!=(const StringValue& lhs, const StringValue& rhs) {
  return !operator==(lhs, rhs);
}

inline bool operator<(const StringValue& lhs, absl::string_view rhs) {
  return lhs.Compare(rhs) < 0;
}

inline bool operator<(absl::string_view lhs, const StringValue& rhs) {
  return rhs.Compare(lhs) > 0;
}

inline bool operator<(const StringValue& lhs, const absl::Cord& rhs) {
  return lhs.Compare(rhs) < 0;
}

inline bool operator<(const absl::Cord& lhs, const StringValue& rhs) {
  return rhs.Compare(lhs) > 0;
}

inline std::ostream& operator<<(std::ostream& out, const StringValue& value) {
  return out << value.DebugString();
}

namespace common_internal {

inline absl::string_view LegacyStringValue(const StringValue& value,
                                           bool stable,
                                           google::protobuf::Arena* absl_nonnull arena) {
  return LegacyByteString(value.value_, stable, arena);
}

}  // namespace common_internal

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_COMMON_VALUES_STRING_VALUE_H_
