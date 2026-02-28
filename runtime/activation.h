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

#ifndef THIRD_PARTY_CEL_CPP_RUNTIME_ACTIVATION_H_
#define THIRD_PARTY_CEL_CPP_RUNTIME_ACTIVATION_H_

#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/container/flat_hash_map.h"
#include "absl/functional/any_invocable.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/synchronization/mutex.h"
#include "absl/types/optional.h"
#include "absl/types/span.h"
#include "base/attribute.h"
#include "base/attribute_matcher.h"
#include "common/function_descriptor.h"
#include "common/value.h"
#include "internal/status_macros.h"
#include "runtime/activation_interface.h"
#include "runtime/function.h"
#include "runtime/function_overload_reference.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"

namespace cel {

namespace runtime_internal {
class ActivationAttributeMatcherAccess;
}

// Thread-compatible implementation of a CEL Activation.
//
// Values can either be provided eagerly or via a provider.
class Activation final : public ActivationInterface {
 public:
  // Definition for value providers.
  using ValueProvider =
      absl::AnyInvocable<absl::StatusOr<absl::optional<Value>>(
          absl::string_view, const google::protobuf::DescriptorPool* absl_nonnull,
          google::protobuf::MessageFactory* absl_nonnull, google::protobuf::Arena* absl_nonnull)>;

  Activation() = default;

  // Move only.
  Activation(Activation&& other);

  Activation& operator=(Activation&& other);

  // Implements ActivationInterface.
  absl::StatusOr<bool> FindVariable(
      absl::string_view name,
      const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
      google::protobuf::MessageFactory* absl_nonnull message_factory,
      google::protobuf::Arena* absl_nonnull arena,
      Value* absl_nonnull result) const override;
  using ActivationInterface::FindVariable;

  std::vector<FunctionOverloadReference> FindFunctionOverloads(
      absl::string_view name) const override;

  absl::optional<FunctionOverloadReference> FindFunctionOverloadById(
      absl::string_view name, absl::string_view overload_id) const override;

  // Bind a value to a named variable.
  //
  // Returns false if the entry for name was overwritten.
  bool InsertOrAssignValue(absl::string_view name, Value value);

  // Bind a provider to a named variable. The result of the provider may be
  // memoized by the activation.
  //
  // Returns false if the entry for name was overwritten.
  bool InsertOrAssignValueProvider(absl::string_view name,
                                   ValueProvider provider);

  absl::Status AddUnknownPattern(const cel::AttributePattern& pattern) {
    // This function used to return void, thus they could not fail. We use
    // upsert because it just works most of the time, especially if the caller
    // provided overlapped attribute patterns. Ideally we would use insert.
    return unknown_attributes_.UpsertAttribute(pattern);
  }

  absl::Status SetUnknownPatterns(
      absl::Span<const cel::AttributePattern> patterns) {
    AttributeMatcher matcher;
    for (const auto& pattern : patterns) {
      // This function used to return void, thus they could not fail. We use
      // upsert because it just works most of the time, especially if the caller
      // provided overlapped attribute patterns. Ideally we would use insert.
      CEL_RETURN_IF_ERROR(matcher.UpsertAttribute(pattern));
    }
    unknown_attributes_ = std::move(matcher);
    return absl::OkStatus();
  }

  absl::Status AddMissingPattern(const cel::AttributePattern& pattern) {
    // This function used to return void, thus they could not fail. We use
    // upsert because it just works most of the time, especially if the caller
    // provided overlapped attribute patterns. Ideally we would use insert.
    return missing_attributes_.UpsertAttribute(pattern);
  }

  absl::Status SetMissingPatterns(
      absl::Span<const cel::AttributePattern> patterns) {
    AttributeMatcher matcher;
    for (const auto& pattern : patterns) {
      // This function used to return void, thus they could not fail. We use
      // upsert because it just works most of the time, especially if the caller
      // provided overlapped attribute patterns. Ideally we would use insert.
      CEL_RETURN_IF_ERROR(matcher.UpsertAttribute(pattern));
    }
    missing_attributes_ = std::move(matcher);
    return absl::OkStatus();
  }

  absl::Status AddKnownPattern(const cel::AttributePattern& pattern) {
    // This function used to return void, thus they could not fail. We use
    // upsert because it just works most of the time, especially if the caller
    // provided overlapped attribute patterns. Ideally we would use insert.
    return known_attributes_.UpsertAttribute(pattern);
  }

  absl::Status SetKnownPatterns(
      absl::Span<const cel::AttributePattern> patterns) {
    AttributeMatcher matcher;
    for (const auto& pattern : patterns) {
      // This function used to return void, thus they could not fail. We use
      // upsert because it just works most of the time, especially if the caller
      // provided overlapped attribute patterns. Ideally we would use insert.
      CEL_RETURN_IF_ERROR(matcher.UpsertAttribute(pattern));
    }
    known_attributes_ = std::move(matcher);
    return absl::OkStatus();
  }

  // Returns true if the function was inserted (no other registered function has
  // a matching descriptor).
  bool InsertFunction(const cel::FunctionDescriptor& descriptor,
                      std::unique_ptr<cel::Function> impl);

  const AttributeMatcher& GetUnknownAttributeMatcher() const final {
    return unknown_attributes_;
  }

  const AttributeMatcher& GetKnownAttributeMatcher() const final {
    return known_attributes_;
  }

  const AttributeMatcher& GetMissingAttributeMatcher() const final {
    return missing_attributes_;
  }

 private:
  struct ValueEntry {
    // If provider is present, then access must be synchronized to maintain
    // thread-compatible semantics for the lazily provided value.
    absl::optional<Value> value;
    absl::optional<ValueProvider> provider;
  };

  struct OverloadEntry {
    std::unique_ptr<cel::FunctionDescriptor> descriptor;
    std::unique_ptr<cel::Function> implementation;
  };

  struct FunctionEntry {
    std::deque<OverloadEntry> overloads;
    // O(1) lookup by overload ID within this function name.
    absl::flat_hash_map<std::string, OverloadEntry*> overloads_by_id;
  };

  friend void swap(Activation& a, Activation& b) {
    using std::swap;
    swap(a.values_, b.values_);
    swap(a.functions_, b.functions_);
    swap(a.unknown_attributes_, b.unknown_attributes_);
    swap(a.known_attributes_, b.known_attributes_);
    swap(a.missing_attributes_, b.missing_attributes_);
  }

  // Internal getter for provided values.
  // Assumes entry for name is present and is a provided value.
  // Handles synchronization for caching the provided value.
  absl::StatusOr<bool> ProvideValue(
      absl::string_view name,
      const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
      google::protobuf::MessageFactory* absl_nonnull message_factory,
      google::protobuf::Arena* absl_nonnull arena, Value* absl_nonnull result) const;

  // mutex_ used for safe caching of provided variables
  mutable absl::Mutex mutex_;
  mutable absl::flat_hash_map<std::string, ValueEntry> values_;

  AttributeMatcher unknown_attributes_;
  AttributeMatcher known_attributes_;
  AttributeMatcher missing_attributes_;

  absl::flat_hash_map<std::string, FunctionEntry> functions_;
};

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_RUNTIME_ACTIVATION_H_
