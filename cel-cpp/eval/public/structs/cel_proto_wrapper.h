#ifndef THIRD_PARTY_CEL_CPP_EVAL_PUBLIC_STRUCTS_CEL_PROTO_WRAPPER_H_
#define THIRD_PARTY_CEL_CPP_EVAL_PUBLIC_STRUCTS_CEL_PROTO_WRAPPER_H_

#include <optional>

#include "google/protobuf/duration.pb.h"
#include "google/protobuf/timestamp.pb.h"
#include "absl/base/nullability.h"
#include "cel-cpp/eval/public/cel_value.h"
#include "cel-cpp/internal/proto_time_encoding.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"

namespace google::api::expr::runtime {

class CelProtoWrapper {
 public:
  // CreateMessage creates CelValue from google::protobuf::Message.
  // As some of CEL basic types are subclassing google::protobuf::Message,
  // this method contains type checking and downcasts.
  static CelValue CreateMessage(const google::protobuf::Message* absl_nonnull value,
                                const google::protobuf::DescriptorPool* absl_nonnull pool,
                                google::protobuf::MessageFactory* absl_nonnull factory,
                                google::protobuf::Arena* absl_nonnull arena);

  // Prefer using the overload that takes an explicit descriptor pool and
  // message factory instead. This overload will use the ones associated with
  // the value.
  //
  // For backward compatibility, nullptr message is allowed and will result in
  // the CEL null_type value.
  static CelValue CreateMessage(const google::protobuf::Message* absl_nullable value,
                                google::protobuf::Arena* absl_nullable arena);

  // Internal utility for creating a CelValue wrapping a user defined type.
  // Assumes that the message has been properly unpacked.
  static CelValue InternalWrapMessage(const google::protobuf::Message* message);

  // CreateDuration creates CelValue from a non-null protobuf duration value.
  static CelValue CreateDuration(const google::protobuf::Duration* value) {
    return CelValue(cel::internal::DecodeDuration(*value));
  }

  // CreateTimestamp creates CelValue from a non-null protobuf timestamp value.
  static CelValue CreateTimestamp(const google::protobuf::Timestamp* value) {
    return CelValue(cel::internal::DecodeTime(*value));
  }

  // MaybeWrapValue attempts to wrap the input value in a proto message with
  // the given type_name. If the value can be wrapped, it is returned as a
  // CelValue pointing to the protobuf message. Otherwise, the result will be
  // empty.
  //
  // This method is the complement to CreateMessage which may unwrap a protobuf
  // message to native CelValue representation during a protobuf field read.
  // Just as CreateMessage should only be used when reading protobuf values,
  // MaybeWrapValue should only be used when assigning protobuf fields.
  static std::optional<CelValue> MaybeWrapValue(
      const google::protobuf::Descriptor* descriptor, google::protobuf::MessageFactory* factory,
      const CelValue& value, google::protobuf::Arena* arena);
};

}  // namespace google::api::expr::runtime

#endif  // THIRD_PARTY_CEL_CPP_EVAL_PUBLIC_STRUCTS_CEL_PROTO_WRAPPER_H_
