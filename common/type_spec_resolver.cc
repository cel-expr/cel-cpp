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

#include "common/type_spec_resolver.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/log/absl_check.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "common/ast.h"
#include "common/descriptor_pool_type_introspector.h"
#include "common/type.h"
#include "common/type_introspector.h"
#include "common/type_kind.h"
#include "internal/status_macros.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"

#undef GetMessage

namespace cel {

absl::StatusOr<std::optional<Type>> ResolveNamedType(
    absl::string_view name,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors) {
  std::optional<Type> type = FindWellKnownType(name);
  if (type.has_value()) {
    return type;
  }
  for (const TypeIntrospector* absl_nonnull introspector : type_introspectors) {
    ABSL_DCHECK(introspector != nullptr);
    CEL_ASSIGN_OR_RETURN(type, introspector->FindType(name));
    if (type.has_value()) {
      return type;
    }
  }
  return std::nullopt;
}

absl::StatusOr<Type> ConvertTypeSpecToType(
    const TypeSpec& type_spec,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors,
    google::protobuf::Arena* absl_nonnull arena) {
  if (type_spec.has_null()) return Type(NullType{});
  if (type_spec.has_dyn()) return Type(DynType{});

  if (type_spec.has_primitive()) {
    switch (type_spec.primitive()) {
      case PrimitiveType::kBool:
        return Type(BoolType{});
      case PrimitiveType::kInt64:
        return Type(IntType{});
      case PrimitiveType::kUint64:
        return Type(UintType{});
      case PrimitiveType::kDouble:
        return Type(DoubleType{});
      case PrimitiveType::kString:
        return Type(StringType{});
      case PrimitiveType::kBytes:
        return Type(BytesType{});
      default:
        return absl::InvalidArgumentError("Unsupported primitive type");
    }
  }

  if (type_spec.has_well_known()) {
    switch (type_spec.well_known()) {
      case WellKnownTypeSpec::kAny:
        return Type(AnyType{});
      case WellKnownTypeSpec::kTimestamp:
        return Type(TimestampType{});
      case WellKnownTypeSpec::kDuration:
        return Type(DurationType{});
      default:
        return absl::InvalidArgumentError("Unsupported well-known type");
    }
  }

  if (type_spec.has_wrapper()) {
    switch (type_spec.wrapper()) {
      case PrimitiveType::kBool:
        return Type(BoolWrapperType{});
      case PrimitiveType::kInt64:
        return Type(IntWrapperType{});
      case PrimitiveType::kUint64:
        return Type(UintWrapperType{});
      case PrimitiveType::kDouble:
        return Type(DoubleWrapperType{});
      case PrimitiveType::kString:
        return Type(StringWrapperType{});
      case PrimitiveType::kBytes:
        return Type(BytesWrapperType{});
      default:
        return absl::InvalidArgumentError("Unsupported wrapper type");
    }
  }

  if (type_spec.has_list_type()) {
    Type elem_type;
    if (type_spec.list_type().elem_type().is_specified()) {
      CEL_ASSIGN_OR_RETURN(
          elem_type, ConvertTypeSpecToType(type_spec.list_type().elem_type(),
                                           type_introspectors, arena));
    }
    return Type(ListType(arena, elem_type));
  }

  if (type_spec.has_map_type()) {
    Type key_type;
    if (type_spec.map_type().key_type().is_specified()) {
      CEL_ASSIGN_OR_RETURN(
          key_type, ConvertTypeSpecToType(type_spec.map_type().key_type(),
                                          type_introspectors, arena));
    }

    Type value_type;
    if (type_spec.map_type().value_type().is_specified()) {
      CEL_ASSIGN_OR_RETURN(
          value_type, ConvertTypeSpecToType(type_spec.map_type().value_type(),
                                            type_introspectors, arena));
    }
    return Type(MapType(arena, key_type, value_type));
  }

  if (type_spec.has_function()) {
    const auto& func_spec = type_spec.function();
    Type result_type;
    if (func_spec.result_type().is_specified()) {
      CEL_ASSIGN_OR_RETURN(result_type,
                           ConvertTypeSpecToType(func_spec.result_type(),
                                                 type_introspectors, arena));
    }
    std::vector<Type> arg_types;
    arg_types.reserve(func_spec.arg_types().size());
    for (const auto& arg_spec : func_spec.arg_types()) {
      CEL_ASSIGN_OR_RETURN(
          auto arg_type,
          ConvertTypeSpecToType(arg_spec, type_introspectors, arena));
      arg_types.push_back(std::move(arg_type));
    }
    return Type(FunctionType(arena, result_type, arg_types));
  }

  if (type_spec.has_type_param()) {
    const std::string& name = type_spec.type_param().type();
    auto* allocated_name = google::protobuf::Arena::Create<std::string>(arena, name);
    return Type(TypeParamType(absl::string_view(*allocated_name)));
  }

  if (type_spec.has_message_type()) {
    const std::string& name = type_spec.message_type().type();
    CEL_ASSIGN_OR_RETURN(std::optional<Type> type,
                         ResolveNamedType(name, type_introspectors));
    if (!type.has_value()) {
      return absl::InvalidArgumentError(absl::StrCat(
          "Message type '", name, "' not found in descriptor pool"));
    }
    return *type;
  }

  if (type_spec.has_abstract_type()) {
    const std::string& name = type_spec.abstract_type().name();
    const auto& param_specs = type_spec.abstract_type().parameter_types();

    CEL_ASSIGN_OR_RETURN(std::optional<Type> type,
                         ResolveNamedType(name, type_introspectors));
    if (type.has_value()) {
      if (param_specs.empty()) {
        return *type;
      }
      if (!type->IsOpaque()) {
        return absl::InvalidArgumentError(
            absl::StrCat("Type '", name, "' cannot have type parameters"));
      }
      if (!type->GetParameters().empty() &&
          param_specs.size() != type->GetParameters().size()) {
        return absl::InvalidArgumentError(absl::StrCat(
            "Type '", name, "' expects ", type->GetParameters().size(),
            " type parameter(s), got ", param_specs.size()));
      }
      // A resolved opaque type with type parameters at the use site is
      // instantiated with those parameters below, consistent with cel-go and
      // cel-java.
      //
      // The resolution is intentionally lenient: it accepts type parameters
      // for opaque types registered without any, and it does not check that
      // the use-site parameters match the registered ones beyond their count.
      // This function is also used at evaluation time (e.g. to resolve type
      // literals), where type parameterization is erased. Callers that
      // resolve type declarations, such as `cel::Env`, enforce stricter
      // checks.
    }

    // Otherwise fallback to OpaqueType
    std::vector<Type> params;
    params.reserve(param_specs.size());
    for (const auto& param_spec : param_specs) {
      CEL_ASSIGN_OR_RETURN(
          auto param,
          ConvertTypeSpecToType(param_spec, type_introspectors, arena));
      params.push_back(std::move(param));
    }
    absl::string_view resolved_name = type.has_value() ? type->name() : name;
    return Type(OpaqueType(
        arena, *google::protobuf::Arena::Create<std::string>(arena, resolved_name),
        params));
  }

  if (type_spec.has_type()) {
    if (!type_spec.type().is_specified()) {
      return Type(TypeType());
    }
    CEL_ASSIGN_OR_RETURN(
        auto contained_type,
        ConvertTypeSpecToType(type_spec.type(), type_introspectors, arena));
    if (contained_type.IsDyn()) {
      return Type(TypeType());
    }
    return Type(TypeType(arena, contained_type));
  }

  if (type_spec.has_error()) {
    return Type(ErrorType{});
  }

  return absl::InvalidArgumentError("Unknown TypeSpec kind");
}

absl::StatusOr<Type> ConvertTypeSpecToType(
    const TypeSpec& type_spec, const TypeIntrospector& type_introspector,
    google::protobuf::Arena* absl_nonnull arena) {
  const TypeIntrospector* absl_nonnull introspector = &type_introspector;
  return ConvertTypeSpecToType(type_spec, absl::MakeConstSpan(&introspector, 1),
                               arena);
}

absl::StatusOr<Type> ConvertTypeSpecToType(const TypeSpec& type_spec,
                                           const google::protobuf::DescriptorPool& pool,
                                           google::protobuf::Arena* absl_nonnull arena) {
  // In this configuration we will only ever reference objects backed by the
  // given DescriptorPool or global constants so it is safe for `introspector`
  // to go out of scope, but this is not sound for arbitrary TypeIntrospectors.
  DescriptorPoolTypeIntrospector introspector(&pool);
  return ConvertTypeSpecToType(type_spec, introspector, arena);
}

absl::StatusOr<TypeSpec> ConvertTypeToTypeSpec(const Type& type) {
  switch (type.kind()) {
    case TypeKind::kNull:
      return TypeSpec(NullTypeSpec{});
    case TypeKind::kDyn:
      return TypeSpec(DynTypeSpec{});
    case TypeKind::kBool:
      return TypeSpec(PrimitiveType::kBool);
    case TypeKind::kInt:
      return TypeSpec(PrimitiveType::kInt64);
    case TypeKind::kUint:
      return TypeSpec(PrimitiveType::kUint64);
    case TypeKind::kDouble:
      return TypeSpec(PrimitiveType::kDouble);
    case TypeKind::kString:
      return TypeSpec(PrimitiveType::kString);
    case TypeKind::kBytes:
      return TypeSpec(PrimitiveType::kBytes);
    case TypeKind::kAny:
      return TypeSpec(WellKnownTypeSpec::kAny);
    case TypeKind::kTimestamp:
      return TypeSpec(WellKnownTypeSpec::kTimestamp);
    case TypeKind::kDuration:
      return TypeSpec(WellKnownTypeSpec::kDuration);
    case TypeKind::kBoolWrapper:
      return TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kBool));
    case TypeKind::kIntWrapper:
      return TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kInt64));
    case TypeKind::kUintWrapper:
      return TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kUint64));
    case TypeKind::kDoubleWrapper:
      return TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kDouble));
    case TypeKind::kStringWrapper:
      return TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kString));
    case TypeKind::kBytesWrapper:
      return TypeSpec(PrimitiveTypeWrapper(PrimitiveType::kBytes));
    case TypeKind::kList: {
      CEL_ASSIGN_OR_RETURN(auto elem_type,
                           ConvertTypeToTypeSpec(type.GetList().element()));
      return TypeSpec(
          ListTypeSpec(std::make_unique<TypeSpec>(std::move(elem_type))));
    }
    case TypeKind::kMap: {
      CEL_ASSIGN_OR_RETURN(auto key_type,
                           ConvertTypeToTypeSpec(type.GetMap().key()));
      CEL_ASSIGN_OR_RETURN(auto value_type,
                           ConvertTypeToTypeSpec(type.GetMap().value()));
      return TypeSpec(
          MapTypeSpec(std::make_unique<TypeSpec>(std::move(key_type)),
                      std::make_unique<TypeSpec>(std::move(value_type))));
    }
    case TypeKind::kFunction: {
      auto func_type = type.GetFunction();
      CEL_ASSIGN_OR_RETURN(auto result_type,
                           ConvertTypeToTypeSpec(func_type.result()));
      std::vector<TypeSpec> arg_types;
      arg_types.reserve(func_type.args().size());
      for (const auto& arg : func_type.args()) {
        CEL_ASSIGN_OR_RETURN(auto arg_type, ConvertTypeToTypeSpec(arg));
        arg_types.push_back(std::move(arg_type));
      }
      return TypeSpec(
          FunctionTypeSpec(std::make_unique<TypeSpec>(std::move(result_type)),
                           std::move(arg_types)));
    }
    case TypeKind::kTypeParam:
      return TypeSpec(ParamTypeSpec(std::string(type.GetTypeParam().name())));
    case TypeKind::kStruct: {
      if (type.IsMessage()) {
        return TypeSpec(MessageTypeSpec(std::string(type.GetMessage().name())));
      }
      return absl::InvalidArgumentError("Unsupported struct type");
    }
    case TypeKind::kOpaque: {
      auto opaque_type = type.GetOpaque();
      std::vector<TypeSpec> params;
      params.reserve(opaque_type.GetParameters().size());
      for (const auto& param : opaque_type.GetParameters()) {
        CEL_ASSIGN_OR_RETURN(auto param_type, ConvertTypeToTypeSpec(param));
        params.push_back(std::move(param_type));
      }
      return TypeSpec(
          AbstractType(std::string(opaque_type.name()), std::move(params)));
    }
    case TypeKind::kType: {
      TypeType type_type = type.GetType();
      TypeParameters params = type_type.GetParameters();
      if (params.empty() || params[0].IsDyn()) {
        return TypeSpec(std::unique_ptr<TypeSpec>());
      }
      CEL_ASSIGN_OR_RETURN(auto nested_type, ConvertTypeToTypeSpec(params[0]));
      return TypeSpec(std::make_unique<TypeSpec>(std::move(nested_type)));
    }
    case TypeKind::kError:
      return TypeSpec(ErrorTypeSpec::kValue);
    case TypeKind::kEnum:
      return TypeSpec(
          AbstractType(std::string(type.GetEnum().name()), /*params=*/{}));
    default:
      return absl::InvalidArgumentError(absl::StrCat(
          "Unsupported Type kind: ", TypeKindToString(type.kind())));
  }
}

}  // namespace cel
