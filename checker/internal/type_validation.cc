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

#include "checker/internal/type_validation.h"

#include "absl/status/status.h"
#include "absl/strings/str_cat.h"
#include "common/type.h"
#include "common/type_kind.h"
#include "internal/lexis.h"
#include "internal/status_macros.h"

namespace cel::checker_internal {
namespace {

absl::Status ValidateType(const Type& t, bool check_type_param_name,
                          int depth_limit, int remaining_depth) {
  if (remaining_depth-- <= 0) {
    return absl::InvalidArgumentError(
        absl::StrCat("type nesting limit of ", depth_limit, " exceeded"));
  }
  switch (t.kind()) {
    case TypeKind::kTypeParam: {
      if (!check_type_param_name) {
        return absl::OkStatus();
      }
      const TypeParamType& type_param = t.GetTypeParam();
      if (!internal::LexisIsIdentifier(type_param.name())) {
        return absl::InvalidArgumentError(
            absl::StrCat("type parameter name '", type_param.name(),
                         "' is not a valid identifier"));
      }
      return absl::OkStatus();
    }
    case TypeKind::kList: {
      Type element_type = t.AsList()->GetElement();
      return ValidateType(element_type, check_type_param_name, depth_limit,
                          remaining_depth);
    }
    case TypeKind::kMap: {
      Type key_type = t.AsMap()->GetKey();
      Type value_type = t.AsMap()->GetValue();
      CEL_RETURN_IF_ERROR(ValidateType(key_type, check_type_param_name,
                                       depth_limit, remaining_depth));
      return ValidateType(value_type, check_type_param_name, depth_limit,
                          remaining_depth);
    }
    case TypeKind::kEnum: {
      EnumType enum_type = t.GetEnum();
      if (!static_cast<bool>(enum_type)) {
        return absl::InvalidArgumentError(
            "an empty enum type cannot be used in a type declaration");
      }
      return absl::OkStatus();
    }
    case TypeKind::kStruct: {
      auto message_type = t.AsMessage();
      if (message_type.has_value() && !static_cast<bool>(*message_type)) {
        return absl::InvalidArgumentError(
            "an empty message type cannot be used in a type declaration");
      }
      if (!static_cast<bool>(t.GetStruct())) {
        return absl::InvalidArgumentError(
            "an empty struct type cannot be used in a type declaration");
      }
      return absl::OkStatus();
    }
    case TypeKind::kOpaque: {
      OpaqueType opaque_type = t.GetOpaque();
      if (!static_cast<bool>(opaque_type)) {
        return absl::InvalidArgumentError(
            "an empty opaque type cannot be used in a type declaration");
      }
      for (Type type_param : opaque_type.GetParameters()) {
        CEL_RETURN_IF_ERROR(ValidateType(type_param, check_type_param_name,
                                         depth_limit, remaining_depth));
      }
      return absl::OkStatus();
    }
    case TypeKind::kType: {
      TypeType type_type = t.GetType();
      for (Type type_param : type_type.GetParameters()) {
        CEL_RETURN_IF_ERROR(ValidateType(type_param, check_type_param_name,
                                         depth_limit, remaining_depth));
      }
      return absl::OkStatus();
    }
    case TypeKind::kFunction:
      return absl::InvalidArgumentError(
          "a function type cannot be used in a type declaration");
    default:
      break;
  }
  return absl::OkStatus();
}

}  // namespace

absl::Status ValidateTypeForDeclaration(const Type& type,
                                        bool check_type_param_name,
                                        int depth_limit) {
  return ValidateType(type, check_type_param_name, depth_limit, depth_limit);
}

}  // namespace cel::checker_internal
