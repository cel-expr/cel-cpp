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

// IWYU pragma: private, include "cel-cpp/common/type.h"
// IWYU pragma: friend "cel-cpp/common/type.h"
// IWYU pragma: friend "cel-cpp/common/types/optional_type.h"

#ifndef THIRD_PARTY_CEL_CPP_COMMON_TYPES_OPAQUE_TYPE_H_
#define THIRD_PARTY_CEL_CPP_COMMON_TYPES_OPAQUE_TYPE_H_

#include <ostream>
#include <string>
#include <type_traits>

#include "absl/base/attributes.h"
#include "absl/base/nullability.h"
#include "absl/strings/string_view.h"
#include "absl/types/optional.h"
#include "absl/types/span.h"
#include "cel-cpp/common/type_kind.h"
#include "google/protobuf/arena.h"

namespace cel {

class Type;
class OptionalType;
class TypeParameters;

namespace common_internal {
struct OpaqueTypeData;
}  // namespace common_internal

// `OpaqueType` represents a user-defined custom CEL type identified by a name
// and optional type parameters (for example, `optional_type(T)`).
//
// To use an opaque type in CEL expressions:
// - Use the `OpaqueType` in variable and function declarations on the type
//   checker. Registering a `type(T)` variable or custom `TypeIntrospector` is
//   not strictly required unless the type name needs to be referenceable in
//   expressions (e.g. `type(x) == my_type`) or
//   `CheckerOptions::enable_opaque_type_validation` is enabled.
// - Provide matching runtime values using `cel::OpaqueValue` and register any
//   extension functions operating on those values. If expressions reference
//   the type name at runtime (e.g. `type(x) == my_type`), also register the
//   `OpaqueType` via `RuntimeBuilder::type_registry().RegisterType(...)`.
class OpaqueType final {
 public:
  static constexpr TypeKind kKind = TypeKind::kOpaque;

  // Allocates internal storage for the type on `arena`. Both `arena` and the
  // backing storage of `name` must outlive the `OpaqueType` and any copies.
  OpaqueType(google::protobuf::Arena* absl_nonnull arena, absl::string_view name,
             absl::Span<const Type> parameters);

  // NOLINTNEXTLINE(google-explicit-constructor)
  OpaqueType(OptionalType type);

  // NOLINTNEXTLINE(google-explicit-constructor)
  OpaqueType& operator=(OptionalType type);

  OpaqueType() = default;
  OpaqueType(const OpaqueType&) = default;
  OpaqueType(OpaqueType&&) = default;
  OpaqueType& operator=(const OpaqueType&) = default;
  OpaqueType& operator=(OpaqueType&&) = default;

  static TypeKind kind() { return kKind; }

  absl::string_view name() const ABSL_ATTRIBUTE_LIFETIME_BOUND;

  std::string DebugString() const;

  TypeParameters GetParameters() const ABSL_ATTRIBUTE_LIFETIME_BOUND;

  explicit operator bool() const { return data_ != nullptr; }

  bool IsOptional() const;

  template <typename T>
  std::enable_if_t<std::is_same_v<OptionalType, T>, bool> Is() const {
    return IsOptional();
  }

  absl::optional<OptionalType> AsOptional() const;

  template <typename T>
  std::enable_if_t<std::is_same_v<OptionalType, T>,
                   absl::optional<OptionalType>>
  As() const;

  OptionalType GetOptional() const;

  template <typename T>
  std::enable_if_t<std::is_same_v<OptionalType, T>, OptionalType> Get() const;

 private:
  friend class OptionalType;
  friend class Type;

  constexpr explicit OpaqueType(
      const common_internal::OpaqueTypeData* absl_nullable data)
      : data_(data) {}

  const common_internal::OpaqueTypeData* absl_nullable data_ = nullptr;
};

bool operator==(const OpaqueType& lhs, const OpaqueType& rhs);

inline bool operator!=(const OpaqueType& lhs, const OpaqueType& rhs) {
  return !operator==(lhs, rhs);
}

template <typename H>
H AbslHashValue(H state, const OpaqueType& type);

inline std::ostream& operator<<(std::ostream& out, const OpaqueType& type) {
  return out << type.DebugString();
}

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_COMMON_TYPES_OPAQUE_TYPE_H_
