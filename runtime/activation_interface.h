// Copyright 2022 Google LLC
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

#ifndef THIRD_PARTY_CEL_CPP_RUNTIME_ACTIVATION_INTERFACE_H_
#define THIRD_PARTY_CEL_CPP_RUNTIME_ACTIVATION_INTERFACE_H_

#include <vector>

#include "absl/base/nullability.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/optional.h"
#include "base/attribute.h"
#include "base/attribute_matcher.h"
#include "common/value.h"
#include "internal/status_macros.h"
#include "runtime/function_overload_reference.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"

namespace cel {

namespace runtime_internal {
class ActivationAttributeMatcherAccess;
}  // namespace runtime_internal

// Interface for providing runtime with variable lookups.
//
// Clients should prefer to use one of the concrete implementations provided by
// the CEL library rather than implementing this interface directly.
// TODO(uncreated-issue/40): After finalizing, make this public and add instructions
// for clients to migrate.
class ActivationInterface {
 public:
  virtual ~ActivationInterface() = default;

  // Find value for a string (possibly qualified) variable name.
  virtual absl::StatusOr<bool> FindVariable(
      absl::string_view name,
      const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
      google::protobuf::MessageFactory* absl_nonnull message_factory,
      google::protobuf::Arena* absl_nonnull arena, Value* absl_nonnull result) const = 0;
  absl::StatusOr<absl::optional<Value>> FindVariable(
      absl::string_view name,
      const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
      google::protobuf::MessageFactory* absl_nonnull message_factory,
      google::protobuf::Arena* absl_nonnull arena) const {
    Value result;
    CEL_ASSIGN_OR_RETURN(
        auto found,
        FindVariable(name, descriptor_pool, message_factory, arena, &result));
    if (found) {
      return result;
    }
    return absl::nullopt;
  }

  // Find a set of context function overloads by name.
  virtual std::vector<FunctionOverloadReference> FindFunctionOverloads(
      absl::string_view name) const = 0;

  // Find a single context function overload by name and overload ID.
  // Returns nullopt if not found or if overload_id is empty.
  virtual absl::optional<FunctionOverloadReference> FindFunctionOverloadById(
      absl::string_view name, absl::string_view overload_id) const {
    if (overload_id.empty()) {
      return absl::nullopt;
    }

    auto overloads = FindFunctionOverloads(name);
    absl::optional<FunctionOverloadReference> match;
    for (const auto& overload : overloads) {
      if (overload.descriptor.name() == name &&
          overload.descriptor.overload_id() == overload_id) {
        if (match.has_value()) {
          return absl::nullopt;
        }
        match.emplace(overload);
      }
    }
    return match;
  }

  // Return a list of unknown attribute patterns.
  //
  // If an attribute (select path) encountered during evaluation matches any of
  // the patterns, the value will be treated as unknown and propagated in an
  // unknown set.
  std::vector<cel::AttributePattern> GetUnknownAttributes() const {
    return GetUnknownAttributeMatcher().GetAttributes();
  }

  // Return a list of known attribute patterns.
  //
  // If an attribute (select path) encountered during evaluation matches any of
  // the patterns, the value will be treated as known.
  std::vector<cel::AttributePattern> GetKnownAttributes() const {
    return GetKnownAttributeMatcher().GetAttributes();
  }

  // Return a list of missing attribute patterns.
  //
  // If an attribute (select path) encountered during evaluation matches any of
  // the patterns, the value will be treated as missing and propagated as an
  // error.
  std::vector<cel::AttributePattern> GetMissingAttributes() const {
    return GetMissingAttributeMatcher().GetAttributes();
  }

  virtual const AttributeMatcher& GetUnknownAttributeMatcher() const {
    return EmptyAttributeMatcher();
  }

  virtual const cel::AttributeMatcher& GetKnownAttributeMatcher() const {
    return EmptyAttributeMatcher();
  }

  virtual const AttributeMatcher& GetMissingAttributeMatcher() const {
    return EmptyAttributeMatcher();
  }
};

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_RUNTIME_ACTIVATION_INTERFACE_H_
