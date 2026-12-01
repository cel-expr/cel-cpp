// Copyright 2024 Google LLC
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

#include "checker/internal/type_inference_context.h"

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/no_destructor.h"
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "absl/functional/function_ref.h"
#include "absl/log/absl_check.h"
#include "absl/log/absl_log.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/string_view.h"
#include "absl/types/optional.h"
#include "absl/types/span.h"
#include "checker/internal/builtins_arena.h"
#include "common/decl.h"
#include "common/format_type_name.h"
#include "common/standard_definitions.h"
#include "common/type.h"
#include "common/type_kind.h"
#include "google/protobuf/arena.h"

namespace cel::checker_internal {
namespace {

// Returns `type(dyn)`. A parameterless `type` is equivalent to `type(dyn)`.
const Type& TypeOfDyn() {
  static const absl::NoDestructor<Type> kInstance(
      TypeType(BuiltinsArena(), DynType()));
  return *kInstance;
}

bool IsWildCardType(Type type) {
  switch (type.kind()) {
    case TypeKind::kAny:
    case TypeKind::kDyn:
    case TypeKind::kError:
      return true;
    default:
      return false;
  }
}

// Returns true if the given type is a legacy nullable type.
//
// Historically, structs and abstract types were considered nullable. This is
// inconsistent with CEL's usual interpretation of null as a literal JSON null.
//
// TODO(uncreated-issue/74): Need a concrete plan for updating existing CEL expressions
// that depend on the old behavior.
bool IsLegacyNullable(Type type) {
  switch (type.kind()) {
    case TypeKind::kStruct:
    case TypeKind::kDuration:
    case TypeKind::kTimestamp:
    case TypeKind::kAny:
    case TypeKind::kOpaque:
      return true;
    default:
      return false;
  }
}

bool IsTypeVar(absl::string_view name) { return absl::StartsWith(name, "T%"); }

bool IsUnionType(Type t) {
  switch (t.kind()) {
    case TypeKind::kAny:
    case TypeKind::kBoolWrapper:
    case TypeKind::kBytesWrapper:
    case TypeKind::kDyn:
    case TypeKind::kDoubleWrapper:
    case TypeKind::kIntWrapper:
    case TypeKind::kStringWrapper:
    case TypeKind::kUintWrapper:
      return true;
    default:
      return false;
  }
}

// Returns true if `a` is a subset of `b`.
// (b is more general than a and admits a).
bool IsSubsetOf(Type a, Type b) {
  switch (b.kind()) {
    case TypeKind::kAny:
      // Any only unifies with itself; joining it with any other type widens to
      // dyn.
      return false;
    case TypeKind::kBoolWrapper:
      return a.IsBool() || a.IsNull();
    case TypeKind::kBytesWrapper:
      return a.IsBytes() || a.IsNull();
    case TypeKind::kDoubleWrapper:
      return a.IsDouble() || a.IsNull();
    case TypeKind::kDyn:
      return true;
    case TypeKind::kIntWrapper:
      return a.IsInt() || a.IsNull();
    case TypeKind::kStringWrapper:
      return a.IsString() || a.IsNull();
    case TypeKind::kUintWrapper:
      return a.IsUint() || a.IsNull();
    default:
      return false;
  }
}

struct FunctionOverloadInstance {
  Type result_type;
  std::vector<Type> param_types;
};

FunctionOverloadInstance InstantiateFunctionOverload(
    TypeInferenceContext& inference_context, const OverloadDecl& ovl) {
  FunctionOverloadInstance result;
  result.param_types.reserve(ovl.args().size());

  TypeInferenceContext::InstanceMap substitutions;
  result.result_type =
      inference_context.InstantiateTypeParams(ovl.result(), substitutions);

  for (int i = 0; i < ovl.args().size(); ++i) {
    result.param_types.push_back(
        inference_context.InstantiateTypeParams(ovl.args()[i], substitutions));
  }
  return result;
}

// Converts a wrapper type to its corresponding primitive type.
// Returns nullopt if the type is not a wrapper type.
std::optional<Type> WrapperToPrimitive(const Type& t) {
  switch (t.kind()) {
    case TypeKind::kBoolWrapper:
      return BoolType();
    case TypeKind::kBytesWrapper:
      return BytesType();
    case TypeKind::kDoubleWrapper:
      return DoubleType();
    case TypeKind::kStringWrapper:
      return StringType();
    case TypeKind::kIntWrapper:
      return IntType();
    case TypeKind::kUintWrapper:
      return UintType();
    default:
      return std::nullopt;
  }
}

// Tests whether the type contains any type params directly or transitively.
bool HasTypeParam(const Type& type) {
  if (type.kind() == TypeKind::kTypeParam) {
    return true;
  }
  for (const auto& param : type.GetParameters()) {
    if (HasTypeParam(param)) {
      return true;
    }
  }
  return false;
}

// Binds every type param that occurs in `type` (directly or transitively) to
// dyn in `substitutions`, replacing any existing binding.
//
// Bindings are not followed: a type param that another one is bound to keeps
// its own binding.
void BindTypeParamsToDyn(
    const Type& type,
    absl::flat_hash_map<absl::string_view, Type>& substitutions) {
  if (type.kind() == TypeKind::kTypeParam) {
    TypeParamType type_param = type.GetTypeParam();
    substitutions[type_param.name()] = DynType();
    return;
  }
  for (const Type& param : type.GetParameters()) {
    BindTypeParamsToDyn(param, substitutions);
  }
}

// Returns a copy of `type` with `transform` applied to every type in it, in
// pre-order: first to `type` itself (updating it in place), then recursively
// to each type parameter of the result (the element type of a list, the key
// and value types of a map, the parameter of a `type`, or the parameters of an
// opaque type), in order.
//
// Recursion follows the transformed type, so a replacement may introduce more
// types to transform (e.g. substituting a type variable with `list(T%2)`).
Type TransformTypeRecursively(google::protobuf::Arena* arena, const Type& type,
                              absl::FunctionRef<void(Type&)> transform) {
  Type result = type;
  transform(result);
  switch (result.kind()) {
    case TypeKind::kType: {
      if (result.GetParameters().empty()) {
        return result;
      }
      Type param = TransformTypeRecursively(arena, result.GetType().GetType(),
                                            transform);
      return TypeType(arena, param);
    }
    case TypeKind::kList: {
      Type elem = TransformTypeRecursively(arena, result.GetList().GetElement(),
                                           transform);
      return ListType(arena, elem);
    }
    case TypeKind::kMap: {
      Type key =
          TransformTypeRecursively(arena, result.GetMap().GetKey(), transform);
      Type value = TransformTypeRecursively(arena, result.GetMap().GetValue(),
                                            transform);
      return MapType(arena, key, value);
    }
    case TypeKind::kOpaque: {
      OpaqueType opaque_type = result.GetOpaque();
      std::vector<Type> params;
      params.reserve(opaque_type.GetParameters().size());
      for (const Type& param : opaque_type.GetParameters()) {
        params.push_back(TransformTypeRecursively(arena, param, transform));
      }
      return OpaqueType(arena, opaque_type.name(), params);
    }
    default:
      return result;
  }
}

}  // namespace

Type TypeInferenceContext::InstantiateTypeParams(const Type& type) {
  InstanceMap substitutions;
  return InstantiateTypeParams(type, substitutions);
}

Type TypeInferenceContext::InstantiateTypeParams(
    const Type& type,
    absl::flat_hash_map<std::string, absl::string_view>& substitutions) {
  return TransformTypeRecursively(arena_, type, [&](Type& t) {
    switch (t.kind()) {
      // Unparameterized types -- just forward.
      case TypeKind::kAny:
      case TypeKind::kBool:
      case TypeKind::kBoolWrapper:
      case TypeKind::kBytes:
      case TypeKind::kBytesWrapper:
      case TypeKind::kDouble:
      case TypeKind::kDoubleWrapper:
      case TypeKind::kDuration:
      case TypeKind::kDyn:
      case TypeKind::kError:
      case TypeKind::kInt:
      case TypeKind::kNull:
      case TypeKind::kString:
      case TypeKind::kStringWrapper:
      case TypeKind::kStruct:
      case TypeKind::kTimestamp:
      case TypeKind::kUint:
      case TypeKind::kIntWrapper:
      case TypeKind::kUintWrapper:
      case TypeKind::kEnum:
      // Parameterized types -- parameters are instantiated recursively.
      case TypeKind::kList:
      case TypeKind::kMap:
      case TypeKind::kOpaque:
        return;
      case TypeKind::kType:
        if (t.GetParameters().size() > 1) {
          t = ErrorType();
        }
        return;
      case TypeKind::kTypeParam: {
        TypeParamType type_param = t.GetTypeParam();
        absl::string_view name = type_param.name();
        if (IsTypeVar(name)) {
          // Already instantiated (e.g. list comprehension variable).
          return;
        }
        if (auto it = substitutions.find(name); it != substitutions.end()) {
          t = TypeParamType(it->second);
          return;
        }
        absl::string_view substitution = NewTypeVar(name);
        substitutions[name] = substitution;
        t = TypeParamType(substitution);
        return;
      }
      default:
        t = ErrorType();
        return;
    }
  });
}

bool TypeInferenceContext::IsAssignable(const Type& from, const Type& to) {
  SubstitutionMap prospective_substitutions;
  bool result = IsAssignableInternal(from, to, prospective_substitutions);
  if (result) {
    UpdateTypeParameterBindings(prospective_substitutions);
  }
  return result;
}

bool TypeInferenceContext::IsAssignableInternal(
    const Type& from, const Type& to,
    SubstitutionMap& prospective_substitutions) {
  Type to_subs = Substitute(to, prospective_substitutions);
  Type from_subs = Substitute(from, prospective_substitutions);

  // Types always assignable to themselves.
  // Remainder is checking for assignability across different types.
  if (to_subs == from_subs) {
    return true;
  }

  // Resolve free type parameters.
  if (to_subs.kind() == TypeKind::kTypeParam ||
      from_subs.kind() == TypeKind::kTypeParam) {
    return IsAssignableWithConstraints(from_subs, to_subs,
                                       prospective_substitutions);
  }

  // Maybe widen a prospective type binding if another potential binding is
  // more general and admits the previous binding.
  if (
      // Checking assignability to a specific type var
      // that has a prospective type assignment.
      to.kind() == TypeKind::kTypeParam &&
      prospective_substitutions.contains(to.GetTypeParam().name())) {
    TypeParamType to_param = to.GetTypeParam();
    absl::string_view to_name = to_param.name();
    // Widen the binding to the join of the two types if either one needs to be
    // widened to a union type (dyn, a wrapper, or type(dyn)) at any depth, e.g.
    // map(dyn, int) and map(string, dyn) unify to map(dyn, dyn).
    SubstitutionMap join_subs = prospective_substitutions;
    if (std::optional<Type> joined = JoinTypes(from_subs, to_subs, join_subs);
        joined.has_value() && !OccursWithin(to_name, *joined, join_subs)) {
      join_subs[to_name] = *std::move(joined);
      prospective_substitutions = std::move(join_subs);
      return true;
    }
    SubstitutionMap prospective_subs_cpy = prospective_substitutions;
    if (CompareGenerality(from_subs, to_subs, prospective_subs_cpy) ==
        RelativeGenerality::kMoreGeneral) {
      if (IsAssignableInternal(to_subs, from_subs, prospective_subs_cpy) &&
          !OccursWithin(to_name, from_subs, prospective_subs_cpy)) {
        prospective_subs_cpy[to_name] = from_subs;
        prospective_substitutions = std::move(prospective_subs_cpy);
        return true;
      }
      // otherwise, continue with normal assignability check.
    }
  }

  // Concrete type values are interchangeable for declared (non type param)
  // `type(...)` parameters, e.g. type(1) is accepted where type(string) is
  // declared.
  if (from_subs.IsType() && to_subs.IsType() &&
      to.kind() != TypeKind::kTypeParam && !HasTypeParam(from_subs) &&
      !HasTypeParam(to_subs)) {
    return true;
  }

  // Type is as concrete as it can be under current substitutions.
  if (std::optional<Type> wrapped_type = WrapperToPrimitive(to_subs);
      wrapped_type.has_value()) {
    return from_subs.IsNull() ||
           IsAssignableInternal(*wrapped_type, from_subs,
                                prospective_substitutions);
  }

  // Wrapper types are assignable to their corresponding primitive type (
  // somewhat similar to auto unboxing). This is a bit odd with CEL's null_type,
  // but there isn't a dedicated syntax for narrowing from the nullable.
  if (auto from_wrapper = WrapperToPrimitive(from_subs);
      from_wrapper.has_value()) {
    return IsAssignableInternal(*from_wrapper, to_subs,
                                prospective_substitutions);
  }

  if (enable_legacy_null_assignment_) {
    if (from_subs.IsNull() && IsLegacyNullable(to_subs)) {
      return true;
    }

    if (to_subs.IsNull() && IsLegacyNullable(from_subs)) {
      return true;
    }
  }

  if (to_subs.kind() == TypeKind::kEnum && from_subs.kind() == TypeKind::kInt) {
    return true;
  }

  if (from_subs.kind() == TypeKind::kEnum && to_subs.kind() == TypeKind::kInt) {
    return true;
  }

  if (IsWildCardType(from_subs) || IsWildCardType(to_subs)) {
    // A dyn (or any) value may hold any instance of a parameterized type, so
    // its type params can't be inferred from other arguments, e.g.
    // `dyn(optional.of('foo')).orValue(1)` is dyn, not int. Only the type
    // params that `to` names are rebound: if `to` is itself a bound type param,
    // the type params in its binding belong to another expression.
    if ((from_subs.kind() == TypeKind::kDyn ||
         from_subs.kind() == TypeKind::kAny) &&
        to.kind() != TypeKind::kTypeParam) {
      BindTypeParamsToDyn(to_subs, prospective_substitutions);
    }
    return true;
  }

  if (to_subs.kind() != from_subs.kind() ||
      to_subs.name() != from_subs.name()) {
    return false;
  }

  // Recurse for the type parameters.
  auto to_params = to_subs.GetParameters();
  auto from_params = from_subs.GetParameters();
  const auto params_size = to_params.size();

  if (params_size != from_params.size()) {
    return false;
  }
  for (size_t i = 0; i < params_size; ++i) {
    if (!IsAssignableInternal(from_params[i], to_params[i],
                              prospective_substitutions)) {
      return false;
    }
  }
  return true;
}

Type TypeInferenceContext::Substitute(
    const Type& type, const SubstitutionMap& substitutions) const {
  Type subs = type;
  while (subs.kind() == TypeKind::kTypeParam) {
    TypeParamType t = subs.GetTypeParam();
    if (auto it = substitutions.find(t.name()); it != substitutions.end()) {
      subs = it->second;
      continue;
    }
    if (auto it = type_parameter_bindings_.find(t.name());
        it != type_parameter_bindings_.end()) {
      if (it->second.type.has_value()) {
        subs = *it->second.type;
        continue;
      }
    }
    break;
  }
  // A parameterless `type` is equivalent to `type(dyn)`. Normalize so
  // structural comparisons treat them alike.
  if (subs.IsType() && subs.GetParameters().empty()) {
    return TypeOfDyn();
  }
  return subs;
}

std::optional<Type> TypeInferenceContext::JoinTypes(
    const Type& from, const Type& to,
    SubstitutionMap& prospective_substitutions) {
  Type from_subs = Substitute(from, prospective_substitutions);
  Type to_subs = Substitute(to, prospective_substitutions);
  if (from_subs == to_subs) {
    return std::nullopt;
  }
  // Free type params are bound by ordinary unification, and errors don't
  // constrain the other type.
  if (from_subs.kind() == TypeKind::kTypeParam ||
      to_subs.kind() == TypeKind::kTypeParam ||
      from_subs.kind() == TypeKind::kError ||
      to_subs.kind() == TypeKind::kError) {
    return std::nullopt;
  }
  if (to_subs.kind() == TypeKind::kDyn) {
    // Already the most general type.
    return std::nullopt;
  }
  // Any is only preserved when joined with itself.
  if (from_subs.kind() == TypeKind::kDyn ||
      from_subs.kind() == TypeKind::kAny || to_subs.kind() == TypeKind::kAny) {
    return DynType();
  }
  // A wrapper admits its primitive type and null.
  if (IsUnionType(from_subs) && IsSubsetOf(to_subs, from_subs)) {
    return from_subs;
  }
  if (from_subs.IsType() && to_subs.IsType()) {
    SubstitutionMap scratch = prospective_substitutions;
    if (IsAssignableInternal(from_subs.GetType().GetType(),
                             to_subs.GetType().GetType(), scratch)) {
      // Co-assignable: ordinary unification applies.
      return std::nullopt;
    }
    return TypeOfDyn();
  }
  if (from_subs.kind() != to_subs.kind() ||
      from_subs.name() != to_subs.name()) {
    return std::nullopt;
  }
  TypeParameters from_params = from_subs.GetParameters();
  TypeParameters to_params = to_subs.GetParameters();
  if (to_params.empty() || from_params.size() != to_params.size()) {
    return std::nullopt;
  }
  SubstitutionMap scratch = prospective_substitutions;
  bool changed = false;
  std::vector<Type> joined;
  joined.reserve(to_params.size());
  for (size_t i = 0; i < to_params.size(); ++i) {
    std::optional<Type> param =
        JoinTypes(from_params[i], to_params[i], scratch);
    if (param.has_value()) {
      changed = true;
      joined.push_back(*std::move(param));
    } else if (IsAssignableInternal(from_params[i], to_params[i], scratch)) {
      // Positions that don't need widening must still be assignable. Keep the
      // more general of the two (e.g. a legacy nullable type over null).
      joined.push_back(
          CompareGenerality(from_params[i], to_params[i], scratch) ==
                  RelativeGenerality::kMoreGeneral
              ? from_params[i]
              : to_params[i]);
    } else {
      return std::nullopt;
    }
  }
  if (!changed) {
    return std::nullopt;
  }
  std::optional<Type> result;
  switch (to_subs.kind()) {
    case TypeKind::kList:
      result = ListType(arena_, joined[0]);
      break;
    case TypeKind::kMap:
      result = MapType(arena_, joined[0], joined[1]);
      break;
    case TypeKind::kOpaque:
      result = OpaqueType(arena_, to_subs.GetOpaque().name(), joined);
      break;
    default:
      return std::nullopt;
  }
  prospective_substitutions = std::move(scratch);
  return result;
}

TypeInferenceContext::RelativeGenerality
TypeInferenceContext::CompareGenerality(
    const Type& from, const Type& to,
    const SubstitutionMap& prospective_substitutions) const {
  Type from_subs = Substitute(from, prospective_substitutions);
  Type to_subs = Substitute(to, prospective_substitutions);

  if (from_subs == to_subs) {
    return RelativeGenerality::kEquivalent;
  }

  if (IsUnionType(from_subs) && IsSubsetOf(to_subs, from_subs)) {
    return RelativeGenerality::kMoreGeneral;
  }

  if (IsUnionType(to_subs)) {
    return RelativeGenerality::kLessGeneral;
  }

  if (enable_legacy_null_assignment_ && IsLegacyNullable(from_subs) &&
      to_subs.IsNull()) {
    return RelativeGenerality::kMoreGeneral;
  }

  // Not a polytype. Check if it is a parameterized type and all parameters are
  // equivalent and at least one is more general.
  if (from_subs.IsList() && to_subs.IsList()) {
    return CompareGenerality(from_subs.AsList()->GetElement(),
                             to_subs.AsList()->GetElement(),
                             prospective_substitutions);
  }

  if (from_subs.IsMap() && to_subs.IsMap()) {
    RelativeGenerality key_generality =
        CompareGenerality(from_subs.AsMap()->GetKey(),
                          to_subs.AsMap()->GetKey(), prospective_substitutions);
    RelativeGenerality value_generality = CompareGenerality(
        from_subs.AsMap()->GetValue(), to_subs.AsMap()->GetValue(),
        prospective_substitutions);
    if (key_generality == RelativeGenerality::kLessGeneral ||
        value_generality == RelativeGenerality::kLessGeneral) {
      return RelativeGenerality::kLessGeneral;
    }
    if (key_generality == RelativeGenerality::kMoreGeneral ||
        value_generality == RelativeGenerality::kMoreGeneral) {
      return RelativeGenerality::kMoreGeneral;
    }
    return RelativeGenerality::kEquivalent;
  }

  if (from_subs.IsOpaque() && to_subs.IsOpaque() &&
      from_subs.AsOpaque()->name() == to_subs.AsOpaque()->name() &&
      from_subs.AsOpaque()->GetParameters().size() ==
          to_subs.AsOpaque()->GetParameters().size()) {
    RelativeGenerality max_generality = RelativeGenerality::kEquivalent;
    for (int i = 0; i < from_subs.AsOpaque()->GetParameters().size(); ++i) {
      RelativeGenerality generality = CompareGenerality(
          from_subs.AsOpaque()->GetParameters()[i],
          to_subs.AsOpaque()->GetParameters()[i], prospective_substitutions);
      if (generality == RelativeGenerality::kLessGeneral) {
        return RelativeGenerality::kLessGeneral;
      }
      if (generality == RelativeGenerality::kMoreGeneral) {
        max_generality = RelativeGenerality::kMoreGeneral;
      }
    }
    return max_generality;
  }

  // Default not comparable. Since we ruled out polytypes, they should be
  // equivalent for the purposes of deciding the most general eligible
  // substitution.
  return RelativeGenerality::kEquivalent;
}

bool TypeInferenceContext::OccursWithin(
    absl::string_view var_name, const Type& type,
    const SubstitutionMap& substitutions) const {
  // This is difficult to trigger in normal CEL expressions, but may
  // happen with comprehensions where we can potentially reference a variable
  // with a free type var in different ways.
  //
  // This check guarantees that we don't introduce a recursive type definition
  // (a cycle in the substitution map).
  //
  // We can't reuse Substitute here because it does the pointer chasing and
  // might hide a cycle.
  //
  // E.g.
  // T2 in T3 when
  // T3 -> T2 -> null_type;
  Type substitution = type;
  while (substitution.kind() == TypeKind::kTypeParam) {
    TypeParamType type_param = substitution.GetTypeParam();
    absl::string_view param_name = type_param.name();
    if (param_name == var_name) {
      return true;
    }

    if (auto it = substitutions.find(param_name); it != substitutions.end()) {
      substitution = it->second;
      continue;
    }
    if (auto it = type_parameter_bindings_.find(param_name);
        it != type_parameter_bindings_.end() && it->second.type.has_value()) {
      substitution = it->second.type.value();
      continue;
    }

    // Type parameter is free.
    return false;
  }

  for (const auto& param : substitution.GetParameters()) {
    if (OccursWithin(var_name, param, substitutions)) {
      return true;
    }
  }
  return false;
}

bool TypeInferenceContext::IsAssignableWithConstraints(
    const Type& from, const Type& to,
    SubstitutionMap& prospective_substitutions) {
  if (to.kind() == TypeKind::kTypeParam &&
      from.kind() == TypeKind::kTypeParam) {
    TypeParamType to_param = to.GetTypeParam();
    TypeParamType from_param = from.GetTypeParam();
    absl::string_view from_name = from_param.name();
    if (to_param.name() != from_name) {
      // Simple case, bind from to 'to' if both are free.
      prospective_substitutions[from_name] = to;
    }
    return true;
  }

  if (to.kind() == TypeKind::kTypeParam) {
    TypeParamType to_param = to.GetTypeParam();
    absl::string_view name = to_param.name();
    if (!OccursWithin(name, from, prospective_substitutions)) {
      prospective_substitutions[name] = from;
      return true;
    }
  }

  if (from.kind() == TypeKind::kTypeParam) {
    TypeParamType from_param = from.GetTypeParam();
    absl::string_view name = from_param.name();
    if (!OccursWithin(name, to, prospective_substitutions)) {
      prospective_substitutions[name] = to;
      return true;
    }
  }

  // If either types are wild cards but we weren't able to specialize,
  // assume assignable and continue.
  if (IsWildCardType(from) || IsWildCardType(to)) {
    return true;
  }

  return false;
}

std::optional<TypeInferenceContext::OverloadResolution>
TypeInferenceContext::ResolveOverload(const FunctionDecl& decl,
                                      absl::Span<const Type> argument_types,
                                      bool is_receiver) {
  std::optional<Type> result_type;

  bool is_logical_op = (decl.name() == cel::StandardFunctions::kAnd ||
                        decl.name() == cel::StandardFunctions::kOr) &&
                       argument_types.size() >= 2;

  std::vector<OverloadDecl> matching_overloads;
  for (const auto& ovl : decl.overloads()) {
    if (ovl.member() != is_receiver ||
        (!is_logical_op && argument_types.size() != ovl.args().size())) {
      continue;
    }

    auto call_type_instance = InstantiateFunctionOverload(*this, ovl);
    if (!is_logical_op) {
      ABSL_DCHECK_EQ(argument_types.size(),
                     call_type_instance.param_types.size());
    }
    bool is_match = true;
    AssignabilityContext assignability_context = CreateAssignabilityContext();
    for (int i = 0; i < argument_types.size(); ++i) {
      int param_index = is_logical_op ? 0 : i;
      if (!assignability_context.IsAssignable(
              argument_types[i], call_type_instance.param_types[param_index])) {
        is_match = false;
        break;
      }
    }

    if (is_match) {
      matching_overloads.push_back(ovl);
      assignability_context.UpdateInferredTypeAssignments();
      // Compare the result types with the inferred bindings applied: each
      // overload is instantiated with its own type params, so overloads that
      // agree on the result (e.g. optional(dyn) for a dyn operand) would
      // otherwise never compare equal.
      Type overload_result_type = FullySubstitute(
          call_type_instance.result_type, /*free_to_dyn=*/false);
      if (!result_type.has_value()) {
        result_type = overload_result_type;
      } else {
        if (!TypeEquivalent(*result_type, overload_result_type)) {
          result_type = DynType();
        }
      }
    }
  }

  if (!result_type.has_value() || matching_overloads.empty()) {
    return std::nullopt;
  }
  return OverloadResolution{
      .result_type = FullySubstitute(*result_type, /*free_to_dyn=*/false),
      .overloads = std::move(matching_overloads),
  };
}

void TypeInferenceContext::UpdateTypeParameterBindings(
    const SubstitutionMap& prospective_substitutions) {
  if (prospective_substitutions.empty()) {
    return;
  }
  for (auto iter = prospective_substitutions.begin();
       iter != prospective_substitutions.end(); ++iter) {
    if (auto binding_iter = type_parameter_bindings_.find(iter->first);
        binding_iter != type_parameter_bindings_.end()) {
      binding_iter->second.type = iter->second;
    } else {
      ABSL_LOG(WARNING) << "Uninstantiated type parameter: " << iter->first;
    }
  }
}

bool TypeInferenceContext::TypeEquivalent(const Type& a, const Type& b) {
  return a == b;
}

Type TypeInferenceContext::FullySubstitute(const Type& type,
                                           bool free_to_dyn) const {
  return TransformTypeRecursively(arena_, type, [&](Type& t) {
    if (t.kind() != TypeKind::kTypeParam) {
      return;
    }
    // The substitution may itself contain type params; they are substituted
    // as the transform recurses into it.
    t = Substitute(t, {});
    if (free_to_dyn && t.kind() == TypeKind::kTypeParam) {
      t = DynType();
    }
  });
}

Type TypeInferenceContext::SubstituteFreeVars(
    const Type& type,
    absl::FunctionRef<Type(absl::string_view)> replace_free_var) const {
  return TransformTypeRecursively(arena_, type, [&](Type& t) {
    if (t.kind() != TypeKind::kTypeParam) {
      return;
    }
    // The substitution may itself contain type params; they are handled as
    // the transform recurses into it.
    t = Substitute(t, {});
    if (t.kind() == TypeKind::kTypeParam &&
        IsTypeVar(t.GetTypeParam().name())) {
      t = replace_free_var(t.GetTypeParam().name());
    }
  });
}

Type TypeInferenceContext::Generalize(const Type& type,
                                      absl::Span<const Type> env_types) {
  // Free type vars that occur in the environment stay monomorphic.
  absl::flat_hash_set<absl::string_view> env_free_vars;
  for (const Type& env_type : env_types) {
    SubstituteFreeVars(env_type, [&](absl::string_view var_name) -> Type {
      env_free_vars.insert(var_name);
      return DynType();
    });
  }
  return SubstituteFreeVars(type, [&](absl::string_view var_name) -> Type {
    if (env_free_vars.contains(var_name)) {
      // var_name refers to the key in type_parameter_bindings_, so it is
      // stable.
      return TypeParamType(var_name);
    }
    // Type vars are named "T%<id>"; the generic parameter is "%G<id>", which
    // can't collide with declared type parameter names and is not treated as
    // an instantiated type var by InstantiateTypeParams.
    auto it =
        generic_type_param_names_.insert(absl::StrCat("%G", var_name.substr(2)))
            .first;
    return TypeParamType(*it);
  });
}

Type TypeInferenceContext::GeneralizeWithCanonicalNames(
    const Type& type) const {
  absl::flat_hash_map<absl::string_view, absl::string_view> names;
  return SubstituteFreeVars(type, [&](absl::string_view var_name) -> Type {
    auto [it, inserted] = names.try_emplace(var_name);
    if (inserted) {
      it->second = *google::protobuf::Arena::Create<std::string>(
          arena_, absl::StrCat("T", names.size()));
    }
    return TypeParamType(it->second);
  });
}

bool TypeInferenceContext::AssignabilityContext::IsAssignable(const Type& from,
                                                              const Type& to) {
  return inference_context_.IsAssignableInternal(from, to,
                                                 prospective_substitutions_);
}

std::string TypeInferenceContext::DebugString() const {
  return absl::StrCat(
      "type_parameter_bindings: ",
      absl::StrJoin(type_parameter_bindings_, "\n ",
                    [](std::string* out, const auto& binding) {
                      absl::StrAppend(
                          out, binding.first, " (", binding.second.name,
                          ") -> ",
                          cel::FormatTypeName(binding.second.type.value_or(
                              Type(TypeParamType("none")))));
                    }));
}

void TypeInferenceContext::AssignabilityContext::
    UpdateInferredTypeAssignments() {
  inference_context_.UpdateTypeParameterBindings(prospective_substitutions_);
  prospective_substitutions_.clear();
}

void TypeInferenceContext::AssignabilityContext::Reset() {
  prospective_substitutions_.clear();
}

}  // namespace cel::checker_internal
