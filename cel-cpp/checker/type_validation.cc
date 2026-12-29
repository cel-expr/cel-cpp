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

#include "cel-cpp/checker/type_validation.h"

#include <cstddef>
#include "absl/container/flat_hash_map.h"
#include "absl/status/status.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "cel-cpp/common/format_type_name.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/type_kind.h"
#include "cel-cpp/internal/lexis.h"
#include "cel-cpp/internal/status_macros.h"

namespace cel {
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

absl::Status ValidateOpaqueTypeParameters(
    absl::string_view name, absl::Span<const Type> declared_params,
    absl::Span<const Type> use_params) {
  if (declared_params.empty()) {
    if (!use_params.empty()) {
      return absl::InvalidArgumentError(
          absl::StrCat("type '", name, "' cannot have type parameters"));
    }
    return absl::OkStatus();
  }
  for (size_t i = 0; i < declared_params.size(); ++i) {
    if (!declared_params[i].IsTypeParam()) {
      return absl::InvalidArgumentError(absl::StrCat(
          "type '", name, "' declared type parameter ", i + 1, " ('",
          FormatTypeName(declared_params[i]), "') must be a type parameter"));
    }
  }
  if (use_params.size() != declared_params.size()) {
    return absl::InvalidArgumentError(
        absl::StrCat("type '", name, "' expects ", declared_params.size(),
                     " type parameter(s), got ", use_params.size()));
  }
  if (use_params.size() <= 1) {
    return absl::OkStatus();
  }
  if (use_params.size() == 2) {
    if (declared_params[0].name() == declared_params[1].name() &&
        use_params[0] != use_params[1]) {
      return absl::InvalidArgumentError(
          absl::StrCat("type '", name, "' expects type parameter 2 to be '",
                       FormatTypeName(use_params[0]), "', got '",
                       FormatTypeName(use_params[1]), "'"));
    }
    return absl::OkStatus();
  }
  absl::flat_hash_map<absl::string_view, Type> type_param_bindings;
  type_param_bindings.reserve(use_params.size());
  for (size_t i = 0; i < use_params.size(); ++i) {
    absl::string_view param_name = declared_params[i].name();
    auto [it, inserted] =
        type_param_bindings.emplace(param_name, use_params[i]);
    if (!inserted && it->second != use_params[i]) {
      return absl::InvalidArgumentError(
          absl::StrCat("type '", name, "' expects type parameter ", i + 1,
                       " to be '", FormatTypeName(it->second), "', got '",
                       FormatTypeName(use_params[i]), "'"));
    }
  }
  return absl::OkStatus();
}

}  // namespace cel
