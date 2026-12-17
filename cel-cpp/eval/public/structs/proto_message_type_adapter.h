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

#ifndef THIRD_PARTY_CEL_CPP_EVAL_PUBLIC_STRUCTS_PROTO_MESSAGE_TYPE_ADAPTER_H_
#define THIRD_PARTY_CEL_CPP_EVAL_PUBLIC_STRUCTS_PROTO_MESSAGE_TYPE_ADAPTER_H_

#include <string>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/status/status.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "cel-cpp/base/attribute.h"
#include "cel-cpp/common/memory.h"
#include "cel-cpp/eval/public/cel_options.h"
#include "cel-cpp/eval/public/cel_value.h"
#include "cel-cpp/eval/public/structs/legacy_type_adapter.h"
#include "cel-cpp/eval/public/structs/legacy_type_info_apis.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"

namespace google::api::expr::runtime {

// Implementation for legacy struct (message) type apis using reflection.
//
// Note: The type info API implementation attached to message values is
// generally the duck-typed instance to support the default behavior of
// deferring to the protobuf reflection apis on the message instance.
class ProtoMessageTypeAdapter : public LegacyTypeInfoApis,
                                public LegacyTypeAccessApis {
 public:
  explicit ProtoMessageTypeAdapter(
      const google::protobuf::Descriptor* absl_nonnull descriptor,
      google::protobuf::MessageFactory* message_factory = nullptr)
      : descriptor_(descriptor) {}

  ~ProtoMessageTypeAdapter() override = default;

  // Implement LegacyTypeInfoApis
  std::string DebugString(const MessageWrapper& wrapped_message) const override;

  absl::string_view GetTypename(
      const MessageWrapper& wrapped_message) const override;

  const google::protobuf::Descriptor* absl_nullable GetDescriptor(
      const MessageWrapper& wrapped_message [[maybe_unused]]) const override {
    return descriptor_;
  }

  const LegacyTypeAccessApis* GetAccessApis(
      const MessageWrapper& wrapped_message) const override;

  absl::optional<LegacyTypeInfoApis::FieldDescription> FindFieldByName(
      absl::string_view field_name) const override;

  // Implement LegacyTypeAccessAPIs.
  absl::StatusOr<CelValue> GetField(
      absl::string_view field_name, const CelValue::MessageWrapper& instance,
      ProtoWrapperTypeOptions unboxing_option,
      cel::MemoryManagerRef memory_manager) const override;

  absl::StatusOr<bool> HasField(
      absl::string_view field_name,
      const CelValue::MessageWrapper& value) const override;

  absl::StatusOr<LegacyTypeAccessApis::LegacyQualifyResult> Qualify(
      absl::Span<const cel::SelectQualifier> qualifiers,
      const CelValue::MessageWrapper& instance, bool presence_test,
      cel::MemoryManagerRef memory_manager) const override;

  bool IsEqualTo(const CelValue::MessageWrapper& instance,
                 const CelValue::MessageWrapper& other_instance) const override;

  std::vector<absl::string_view> ListFields(
      const CelValue::MessageWrapper& instance) const override;

  const google::protobuf::Descriptor* absl_nonnull descriptor() const {
    return descriptor_;
  }

 private:
  const google::protobuf::Descriptor* absl_nonnull descriptor_;
};

// Creates a CelValue from the given field on the proto message. This is the
// shared implementation for ProtoMessageTypeAdapter and
// DucktypedMessageAdapter.
absl::StatusOr<CelValue> CreateCelValueFromField(
    const google::protobuf::Message* message, const google::protobuf::FieldDescriptor* field_desc,
    ProtoWrapperTypeOptions unboxing_option, google::protobuf::Arena* arena);

// Returns a TypeInfo provider representing an arbitrary message.
// This allows for the legacy duck-typed behavior of messages on field access
// instead of expecting a particular message type given a TypeInfo.
const LegacyTypeInfoApis& GetGenericProtoTypeInfoInstance();

}  // namespace google::api::expr::runtime

#endif  // THIRD_PARTY_CEL_CPP_EVAL_PUBLIC_STRUCTS_PROTO_MESSAGE_TYPE_ADAPTER_H_
