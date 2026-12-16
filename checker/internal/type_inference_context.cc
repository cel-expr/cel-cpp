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
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/attributes.h"
#include "absl/base/no_destructor.h"
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "absl/container/inlined_vector.h"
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

// Returns true if `b` is a wrapper type and `a` is a subset of it: the
// wrapper's primitive type or null.
bool IsSubsetOf(Type a, Type b) {
  switch (b.kind()) {
    case TypeKind::kBoolWrapper:
      return a.IsBool() || a.IsNull();
    case TypeKind::kBytesWrapper:
      return a.IsBytes() || a.IsNull();
    case TypeKind::kDoubleWrapper:
      return a.IsDouble() || a.IsNull();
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

// Returns the type parameters of `type` that `TransformTypePreorder` visits
// and may rebuild, or an empty `TypeParameters` if none.
TypeParameters GetTransformableParameters(
    const Type& type ABSL_ATTRIBUTE_LIFETIME_BOUND) {
  switch (type.kind()) {
    case TypeKind::kList:
    case TypeKind::kMap:
    case TypeKind::kType:
      return type.GetParameters();
    case TypeKind::kOpaque:
      return static_cast<bool>(type.GetOpaque()) ? type.GetParameters()
                                                 : TypeParameters{};
    default:
      return {};
  }
}

// Returns `type` with `transform` applied to every type in it, in pre-order:
// first to `type` itself, then to each type parameter of the result (the
// element type of a list, the key and value types of a map, the parameter of a
// `type`, or the parameters of an opaque type), in order.
//
// `transform` returns the replacement type if modified, or nullopt if
// unchanged. Unchanged subtrees reuse the existing `Type` handle without
// allocating on `arena`.
//
// The traversal follows the transformed type, so a replacement may introduce
// more types to transform (e.g. substituting a type variable with
// `list(T%2)`).
//
// If `max_nodes` is set, returns nullopt if the transformed type has more than
// `*max_nodes` nodes.
std::optional<Type> TransformTypePreorder(
    google::protobuf::Arena* arena, const Type& type,
    absl::FunctionRef<std::optional<Type>(const Type&)> transform,
    std::optional<int64_t> max_nodes) {
  if (max_nodes.has_value()) {
    if (*max_nodes <= 0) {
      return std::nullopt;
    }
    --*max_nodes;
  }
  std::optional<Type> replaced_root = transform(type);
  const Type& root = replaced_root.has_value() ? *replaced_root : type;
  TypeParameters root_params = GetTransformableParameters(root);
  if (root_params.empty()) {
    return root;
  }

  struct WorkItem {
    Type type;
    // If false, `type` is still to be transformed. If true, `type` has been
    // transformed and so have its parameters: they are the last entries of
    // `transformed`, and `type` is rebuilt from them if any changed.
    bool rebuild = false;
    // Whether `transform` changed `type` before queueing its parameters.
    bool changed = false;
  };
  struct TransformedItem {
    Type type;
    bool changed = false;
  };
  // The types still to be handled. The next one is at the back.
  std::vector<WorkItem> pending;
  // The transformed types that have not been used to rebuild the type they
  // are a parameter of yet, in the order they were completed.
  std::vector<TransformedItem> transformed;
  auto enqueue_parameters = [&pending](const Type& current, bool changed,
                                       const TypeParameters& params) {
    pending.push_back(WorkItem{current, /*rebuild=*/true, changed});
    // The parameters are pushed in reverse so that they are handled in order,
    // each one completely before the next.
    for (size_t i = params.size(); i > 0; --i) {
      pending.push_back(WorkItem{params[i - 1]});
    }
  };

  enqueue_parameters(root, replaced_root.has_value(), root_params);
  while (!pending.empty()) {
    WorkItem item = pending.back();
    pending.pop_back();
    if (item.rebuild) {
      switch (item.type.kind()) {
        case TypeKind::kType: {
          TransformedItem& param = transformed.back();
          if (param.changed) {
            param = TransformedItem{TypeType(arena, param.type), true};
          } else {
            param = TransformedItem{item.type, item.changed};
          }
          break;
        }
        case TypeKind::kList: {
          TransformedItem& elem = transformed.back();
          if (elem.changed) {
            elem = TransformedItem{ListType(arena, elem.type), true};
          } else {
            elem = TransformedItem{item.type, item.changed};
          }
          break;
        }
        case TypeKind::kMap: {
          TransformedItem value = transformed.back();
          transformed.pop_back();
          TransformedItem& key = transformed.back();
          if (key.changed || value.changed) {
            key = TransformedItem{MapType(arena, key.type, value.type), true};
          } else {
            key = TransformedItem{item.type, item.changed};
          }
          break;
        }
        case TypeKind::kOpaque: {
          OpaqueType opaque_type = item.type.GetOpaque();
          const size_t param_count = opaque_type.GetParameters().size();
          ABSL_DCHECK_GE(transformed.size(), param_count);
          const size_t start = transformed.size() - param_count;
          bool child_changed = false;
          for (size_t i = start; i < transformed.size(); ++i) {
            if (transformed[i].changed) {
              child_changed = true;
              break;
            }
          }
          if (child_changed) {
            absl::InlinedVector<Type, 2> params;
            params.reserve(param_count);
            for (size_t i = start; i < transformed.size(); ++i) {
              params.push_back(transformed[i].type);
            }
            Type rebuilt = OpaqueType(arena, opaque_type.name(), params);
            transformed.erase(transformed.begin() + start, transformed.end());
            transformed.push_back(TransformedItem{rebuilt, /*changed=*/true});
          } else {
            transformed.erase(transformed.begin() + start, transformed.end());
            transformed.push_back(TransformedItem{item.type, item.changed});
          }
          break;
        }
        default:
          // Only the kinds above are queued to be rebuilt.
          ABSL_LOG(DFATAL) << "unexpected type kind";
          transformed.push_back(TransformedItem{item.type, item.changed});
          break;
      }
      continue;
    }
    if (max_nodes.has_value()) {
      if (*max_nodes <= 0) {
        return std::nullopt;
      }
      --*max_nodes;
    }
    std::optional<Type> replaced = transform(item.type);
    const Type& current = replaced.has_value() ? *replaced : item.type;
    TypeParameters params = GetTransformableParameters(current);
    if (!params.empty()) {
      enqueue_parameters(current, replaced.has_value(), params);
    } else {
      transformed.push_back(TransformedItem{current, replaced.has_value()});
    }
  }
  ABSL_DCHECK_EQ(transformed.size(), 1);
  return transformed.back().type;
}

// Visits `type` and each of its parameters transitively in pre-order, calling
// `visit` on each type.
//
// Returns false without visiting the rest of `type` if it has more than
// `max_nodes` nodes; otherwise returns true.
bool VisitTypePreorder(const Type& type,
                       absl::FunctionRef<void(const Type&)> visit,
                       int64_t max_nodes) {
  if (max_nodes <= 0) {
    return false;
  }
  --max_nodes;
  visit(type);
  TypeParameters root_params = type.GetParameters();
  if (root_params.empty()) {
    return true;
  }
  // The types still to be visited. The next one is at the back.
  absl::InlinedVector<Type, 2> pending;
  for (size_t i = root_params.size(); i > 0; --i) {
    pending.push_back(root_params[i - 1]);
  }
  while (!pending.empty()) {
    Type current = pending.back();
    pending.pop_back();
    if (max_nodes <= 0) {
      return false;
    }
    --max_nodes;
    visit(current);
    // The parameters are pushed in reverse so that they are visited in order,
    // each one completely before the next.
    TypeParameters params = current.GetParameters();
    for (size_t i = params.size(); i > 0; --i) {
      pending.push_back(params[i - 1]);
    }
  }
  return true;
}

// Returns whether `type` contains any type params, directly or transitively.
// Type var bindings are not followed.
//
// Returns nullopt if `type` has more than `max_nodes` nodes.
std::optional<bool> HasTypeParam(const Type& type, int64_t max_nodes) {
  bool has_type_param = false;
  if (!VisitTypePreorder(
          type,
          [&has_type_param](const Type& t) {
            if (t.kind() == TypeKind::kTypeParam) {
              has_type_param = true;
            }
          },
          max_nodes)) {
    return std::nullopt;
  }
  return has_type_param;
}

}  // namespace

Type TypeInferenceContext::InstantiateTypeParams(const Type& type) {
  InstanceMap substitutions;
  return InstantiateTypeParams(type, substitutions);
}

Type TypeInferenceContext::InstantiateTypeParams(
    const Type& type,
    absl::flat_hash_map<std::string, absl::string_view>& substitutions) {
  auto transform = [&](const Type& t) -> std::optional<Type> {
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
      // Parameterized types -- parameters are visited in pre-order.
      case TypeKind::kList:
      case TypeKind::kMap:
      case TypeKind::kOpaque:
        return std::nullopt;
      case TypeKind::kType:
        if (t.GetParameters().size() > 1) {
          return ErrorType();
        }
        return std::nullopt;
      case TypeKind::kTypeParam: {
        TypeParamType type_param = t.GetTypeParam();
        absl::string_view name = type_param.name();
        if (IsTypeVar(name)) {
          // Already instantiated (e.g. list comprehension variable).
          return std::nullopt;
        }
        if (auto it = substitutions.find(name); it != substitutions.end()) {
          return TypeParamType(it->second);
        }
        absl::string_view substitution = NewTypeVar(name);
        substitutions[name] = substitution;
        return TypeParamType(substitution);
      }
      default:
        return ErrorType();
    }
  };
  // Declared types are not subject to the type complexity limit.
  std::optional<Type> result = TransformTypePreorder(
      arena_, type, transform, /*max_nodes=*/std::nullopt);
  ABSL_DCHECK(result.has_value());
  return result.value_or(ErrorType());
}

std::optional<Type> TypeInferenceContext::SubstitutionTracker::Get(
    absl::string_view name) const {
  auto it = bindings_.find(name);
  if (it == bindings_.end()) {
    return std::nullopt;
  }
  return it->second;
}

void TypeInferenceContext::SubstitutionTracker::Insert(absl::string_view name,
                                                       const Type& type) {
  ABSL_DCHECK(!bindings_.contains(name));
  Set(name, type);
}

void TypeInferenceContext::SubstitutionTracker::Set(absl::string_view name,
                                                    const Type& type) {
  // Without an open checkpoint there is nothing to restore.
  const bool record = checkpoint_depth_ > 0;
  auto [it, inserted] = bindings_.try_emplace(name, type);
  if (inserted) {
    if (record) {
      undo_log_.push_back(Change{name, std::nullopt});
    }
    return;
  }
  if (record) {
    undo_log_.push_back(Change{name, it->second});
  }
  it->second = type;
}

size_t TypeInferenceContext::SubstitutionTracker::Checkpoint() {
  ++checkpoint_depth_;
  return undo_log_.size();
}

void TypeInferenceContext::SubstitutionTracker::Rollback(size_t mark) {
  ABSL_DCHECK_GT(checkpoint_depth_, 0);
  ABSL_DCHECK_GE(undo_log_.size(), mark);
  --checkpoint_depth_;
  // Undo the changes newest first, so that a type var changed more than once
  // ends up with its oldest value.
  while (undo_log_.size() > mark) {
    Change& change = undo_log_.back();
    if (change.previous.has_value()) {
      bindings_.insert_or_assign(change.name, *std::move(change.previous));
    } else {
      bindings_.erase(change.name);
    }
    undo_log_.pop_back();
  }
}

void TypeInferenceContext::SubstitutionTracker::Commit() {
  ABSL_DCHECK_GT(checkpoint_depth_, 0);
  --checkpoint_depth_;
  if (checkpoint_depth_ == 0) {
    // Nothing can be rolled back anymore.
    undo_log_.clear();
  }
}

void TypeInferenceContext::SubstitutionTracker::Clear() {
  ABSL_DCHECK_EQ(checkpoint_depth_, 0);
  bindings_.clear();
  undo_log_.clear();
}

Assignability TypeInferenceContext::IsAssignable(const Type& from,
                                                 const Type& to) {
  SubstitutionTracker tracker(MaxAssignabilitySteps(), MaxAssignabilityDepth());
  Assignability result =
      ToAssignability(IsAssignableInternal(from, to, tracker), tracker);
  if (result == Assignability::kAssignable) {
    UpdateTypeParameterBindings(tracker.bindings());
  }
  return result;
}

bool TypeInferenceContext::IsAssignableInternal(const Type& from,
                                                const Type& to,
                                                SubstitutionTracker& tracker) {
  SubstitutionTracker::ScopedStep step(tracker);
  if (!step.ok()) {
    return false;
  }
  Type to_subs = Substitute(to, tracker.bindings());
  Type from_subs = Substitute(from, tracker.bindings());

  // Types always assignable to themselves.
  // Remainder is checking for assignability across different types.
  if (to_subs == from_subs) {
    return true;
  }

  // Resolve free type parameters.
  if (to_subs.kind() == TypeKind::kTypeParam ||
      from_subs.kind() == TypeKind::kTypeParam) {
    return IsAssignableWithConstraints(from_subs, to_subs, tracker);
  }

  // Maybe widen a prospective type binding if another potential binding is
  // more general and admits the previous binding.
  if (
      // Checking assignability to a specific type var
      // that has a prospective type assignment.
      to.kind() == TypeKind::kTypeParam &&
      tracker.Get(to.GetTypeParam().name()).has_value()) {
    TypeParamType to_param = to.GetTypeParam();
    absl::string_view to_name = to_param.name();
    // Widen the binding to the join of the two types if either one needs to be
    // widened to a more general type (dyn, a wrapper, type(dyn), or a legacy
    // nullable type) at any depth, e.g. map(dyn, int) and map(string, dyn)
    // unify to map(dyn, dyn).
    //
    // The join decides assignability for the whole of both types, including
    // their parameters.
    //
    // The bindings made by the join are only kept if it is used.
    ScopedCheckpoint checkpoint(tracker);
    JoinResult joined = JoinTypes(from, to, tracker);
    if (!joined.assignable) {
      return false;
    }
    if (!joined.widened.has_value()) {
      checkpoint.Commit();
      return true;
    }
    if (!OccursWithin(to_name, *joined.widened, tracker)) {
      tracker.Set(to_name, *joined.widened);
      checkpoint.Commit();
      return true;
    }
    // The widened type would be recursive. Continue with the assignability
    // check without widening; `checkpoint` rolls back on scope exit.
  }

  return IsAssignableSubstituted(from_subs, to_subs,
                                 to.kind() == TypeKind::kTypeParam, tracker);
}

bool TypeInferenceContext::IsAssignableSubstituted(
    const Type& from_subs, const Type& to_subs, bool to_is_type_param,
    SubstitutionTracker& tracker) {
  // Concrete type values are interchangeable for declared (non type param)
  // `type(...)` parameters, e.g. type(1) is accepted where type(string) is
  // declared.
  if (from_subs.IsType() && to_subs.IsType() && !to_is_type_param) {
    std::optional<bool> from_has_type_param =
        HasTypeParam(from_subs, max_type_complexity_);
    std::optional<bool> to_has_type_param =
        HasTypeParam(to_subs, max_type_complexity_);
    if (!from_has_type_param.has_value() || !to_has_type_param.has_value()) {
      tracker.SetLimitExceeded();
      return false;
    }
    if (!*from_has_type_param && !*to_has_type_param) {
      return true;
    }
  }

  // Type is as concrete as it can be under current substitutions.
  if (std::optional<Type> wrapped_type = WrapperToPrimitive(to_subs);
      wrapped_type.has_value()) {
    return from_subs.IsNull() ||
           IsAssignableInternal(*wrapped_type, from_subs, tracker);
  }

  // Wrapper types are assignable to their corresponding primitive type (
  // somewhat similar to auto unboxing). This is a bit odd with CEL's null_type,
  // but there isn't a dedicated syntax for narrowing from the nullable.
  if (auto from_wrapper = WrapperToPrimitive(from_subs);
      from_wrapper.has_value()) {
    return IsAssignableInternal(*from_wrapper, to_subs, tracker);
  }

  if (enable_legacy_null_assignment_) {
    if (from_subs.IsNull() && IsLegacyNullable(to_subs)) {
      return true;
    }

    if (to_subs.IsNull() && IsLegacyNullable(from_subs)) {
      return true;
    }
  }

  ABSL_DCHECK(!from_subs.IsEnum() && !to_subs.IsEnum());

  if (IsWildCardType(from_subs) || IsWildCardType(to_subs)) {
    // A dyn (or any) value may hold any instance of a parameterized type, so
    // its type params can't be inferred from other arguments, e.g.
    // `dyn(optional.of('foo')).orValue(1)` is dyn, not int. Type params that
    // were bound by an earlier check are left as is.
    if (from_subs.kind() == TypeKind::kDyn ||
        from_subs.kind() == TypeKind::kAny) {
      BindTypeParamsToDyn(to_subs, tracker);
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
    if (!IsAssignableInternal(from_params[i], to_params[i], tracker)) {
      return false;
    }
  }
  return true;
}

void TypeInferenceContext::BindTypeParamsToDyn(
    const Type& type, SubstitutionTracker& tracker) const {
  if (!VisitTypePreorder(
          type,
          [&](const Type& t) {
            if (t.kind() != TypeKind::kTypeParam) {
              return;
            }
            TypeParamType type_param = t.GetTypeParam();
            absl::string_view name = type_param.name();
            if (!tracker.Get(name).has_value()) {
              if (auto it = type_parameter_bindings_.find(name);
                  it != type_parameter_bindings_.end() &&
                  it->second.type.has_value()) {
                // Inferred by an earlier check.
                return;
              }
            }
            tracker.Set(name, DynType());
          },
          max_type_complexity_)) {
    tracker.SetLimitExceeded();
  }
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
  // Enums are treated as ints until strong enum typing is specified.
  if (subs.IsEnum()) {
    return IntType();
  }
  // A parameterless `type` is equivalent to `type(dyn)`. Normalize so
  // structural comparisons treat them alike.
  if (subs.IsType() && subs.GetParameters().empty()) {
    return TypeOfDyn();
  }
  return subs;
}

TypeInferenceContext::JoinResult TypeInferenceContext::JoinTypes(
    const Type& from, const Type& to, SubstitutionTracker& tracker) {
  SubstitutionTracker::ScopedStep step(tracker);
  if (!step.ok()) {
    return JoinResult{};
  }
  Type from_subs = Substitute(from, tracker.bindings());
  Type to_subs = Substitute(to, tracker.bindings());
  if (from_subs == to_subs) {
    return JoinResult{.assignable = true};
  }
  // Free type params are bound instead of widened.
  if (from_subs.kind() == TypeKind::kTypeParam ||
      to_subs.kind() == TypeKind::kTypeParam) {
    return JoinResult{
        .assignable = IsAssignableWithConstraints(from_subs, to_subs, tracker)};
  }
  const bool to_is_type_param = to.kind() == TypeKind::kTypeParam;
  // Errors don't constrain the other type.
  if (from_subs.kind() == TypeKind::kError ||
      to_subs.kind() == TypeKind::kError) {
    return JoinResult{.assignable = IsAssignableSubstituted(
                          from_subs, to_subs, to_is_type_param, tracker)};
  }
  if (to_subs.kind() == TypeKind::kDyn) {
    // Already the most general type.
    return JoinResult{.assignable = true};
  }
  // Any is only preserved when joined with itself.
  if (from_subs.kind() == TypeKind::kDyn ||
      from_subs.kind() == TypeKind::kAny || to_subs.kind() == TypeKind::kAny) {
    return JoinResult{.assignable = true, .widened = DynType()};
  }
  // A wrapper admits its primitive type and null.
  if (IsSubsetOf(to_subs, from_subs)) {
    return JoinResult{.assignable = true, .widened = from_subs};
  }
  // A legacy nullable type admits null.
  if (enable_legacy_null_assignment_ && IsLegacyNullable(from_subs) &&
      to_subs.IsNull()) {
    return JoinResult{.assignable = true, .widened = from_subs};
  }
  if (from_subs.IsType() && to_subs.IsType()) {
    Type from_param = from_subs.GetType().GetType();
    Type to_param = to_subs.GetType().GetType();
    // type(dyn) absorbs any other type(...) as is: the other parameter is not
    // joined, so its type params are left alone.
    if (Substitute(to_param, tracker.bindings()).IsDyn()) {
      return JoinResult{.assignable = true};
    }
    if (Substitute(from_param, tracker.bindings()).IsDyn()) {
      return JoinResult{.assignable = true, .widened = TypeOfDyn()};
    }
    // Join the parameters. Any two type values are admitted, so parameters that
    // don't join decay to type(dyn).
    ScopedCheckpoint checkpoint(tracker);
    JoinResult param = JoinTypes(from_param, to_param, tracker);
    if (!param.assignable) {
      // The bindings made by the failed join are rolled back.
      return JoinResult{.assignable = true, .widened = TypeOfDyn()};
    }
    checkpoint.Commit();
    if (param.widened.has_value()) {
      return JoinResult{.assignable = true,
                        .widened = TypeType(arena_, *param.widened)};
    }
    return JoinResult{.assignable = true};
  }
  TypeParameters from_params = from_subs.GetParameters();
  TypeParameters to_params = to_subs.GetParameters();
  const bool joins_parameters =
      (to_subs.IsList() || to_subs.IsMap() || to_subs.IsOpaque()) &&
      from_subs.kind() == to_subs.kind() &&
      from_subs.name() == to_subs.name() && !to_params.empty() &&
      from_params.size() == to_params.size();
  if (!joins_parameters) {
    // Nothing to widen: the ordinary rules decide.
    return JoinResult{.assignable = IsAssignableSubstituted(
                          from_subs, to_subs, to_is_type_param, tracker)};
  }
  // Join each parameter. Every parameter must be assignable, and the type is
  // widened if any of them is.
  bool widened = false;
  std::vector<Type> joined;
  joined.reserve(to_params.size());
  for (size_t i = 0; i < to_params.size(); ++i) {
    JoinResult param = JoinTypes(from_params[i], to_params[i], tracker);
    if (!param.assignable) {
      return JoinResult{};
    }
    if (param.widened.has_value()) {
      widened = true;
      joined.push_back(*std::move(param.widened));
    } else {
      joined.push_back(to_params[i]);
    }
  }
  if (!widened) {
    return JoinResult{.assignable = true};
  }
  if (to_subs.IsList()) {
    return JoinResult{.assignable = true,
                      .widened = ListType(arena_, joined[0])};
  }
  if (to_subs.IsMap()) {
    return JoinResult{.assignable = true,
                      .widened = MapType(arena_, joined[0], joined[1])};
  }
  return JoinResult{
      .assignable = true,
      .widened = OpaqueType(arena_, to_subs.GetOpaque().name(), joined)};
}

bool TypeInferenceContext::OccursWithin(absl::string_view var_name,
                                        const Type& type,
                                        SubstitutionTracker& tracker) const {
  SubstitutionTracker::ScopedStep step(tracker);
  if (!step.ok()) {
    // Not known. The check is abandoned.
    return true;
  }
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

    if (std::optional<Type> binding = tracker.Get(param_name);
        binding.has_value()) {
      substitution = *std::move(binding);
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
    if (OccursWithin(var_name, param, tracker)) {
      return true;
    }
  }
  return false;
}

bool TypeInferenceContext::IsAssignableWithConstraints(
    const Type& from, const Type& to, SubstitutionTracker& tracker) {
  if (to.kind() == TypeKind::kTypeParam &&
      from.kind() == TypeKind::kTypeParam) {
    TypeParamType to_param = to.GetTypeParam();
    TypeParamType from_param = from.GetTypeParam();
    absl::string_view from_name = from_param.name();
    if (to_param.name() != from_name) {
      // Simple case, bind from to 'to' if both are free.
      tracker.Insert(from_name, to);
    }
    return true;
  }

  if (to.kind() == TypeKind::kTypeParam) {
    TypeParamType to_param = to.GetTypeParam();
    absl::string_view name = to_param.name();
    if (!OccursWithin(name, from, tracker)) {
      tracker.Insert(name, from);
      return true;
    }
  }

  if (from.kind() == TypeKind::kTypeParam) {
    TypeParamType from_param = from.GetTypeParam();
    absl::string_view name = from_param.name();
    if (!OccursWithin(name, to, tracker)) {
      tracker.Insert(name, to);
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

TypeInferenceContext::OverloadResolutionResult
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
      Assignability assignability = assignability_context.IsAssignable(
          argument_types[i], call_type_instance.param_types[param_index]);
      if (assignability == Assignability::kLimitExceeded) {
        // Don't try the remaining overloads: which overloads apply must not
        // depend on the limit.
        return OverloadResolutionResult{.limit_exceeded = true};
      }
      if (assignability != Assignability::kAssignable) {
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
      std::optional<Type> overload_result_type = FullySubstitute(
          call_type_instance.result_type, /*free_to_dyn=*/false);
      if (!overload_result_type.has_value()) {
        return OverloadResolutionResult{.limit_exceeded = true};
      }
      if (!result_type.has_value()) {
        result_type = *overload_result_type;
      } else {
        // Matching this overload may have bound type params in the result of
        // the earlier ones.
        result_type = FullySubstitute(*result_type, /*free_to_dyn=*/false);
        if (!result_type.has_value()) {
          return OverloadResolutionResult{.limit_exceeded = true};
        }
        if (!TypeEquivalent(*result_type, *overload_result_type)) {
          result_type = DynType();
        }
      }
    }
  }

  if (!result_type.has_value() || matching_overloads.empty()) {
    return OverloadResolutionResult{};
  }
  return OverloadResolutionResult{
      .resolution = OverloadResolution{
          .result_type = *std::move(result_type),
          .overloads = std::move(matching_overloads),
      },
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

std::optional<Type> TypeInferenceContext::FullySubstitute(
    const Type& type, bool free_to_dyn) const {
  return TransformTypePreorder(
      arena_, type,
      [&](const Type& t) -> std::optional<Type> {
        if (t.IsEnum()) {
          return IntType();
        }
        if (t.kind() != TypeKind::kTypeParam) {
          return std::nullopt;
        }
        TypeParamType orig_param = t.GetTypeParam();
        // The substitution may itself contain type params; they are
        // substituted as the traversal visits them.
        Type substituted = Substitute(t, {});
        if (free_to_dyn && substituted.kind() == TypeKind::kTypeParam) {
          return DynType();
        }
        if (substituted.kind() == TypeKind::kTypeParam &&
            substituted.GetTypeParam().name() == orig_param.name()) {
          return std::nullopt;
        }
        return substituted;
      },
      /*max_nodes=*/max_type_complexity_);
}

std::optional<Type> TypeInferenceContext::SubstituteFreeVars(
    const Type& type,
    absl::FunctionRef<std::optional<Type>(absl::string_view)> replace_free_var)
    const {
  return TransformTypePreorder(
      arena_, type,
      [&](const Type& t) -> std::optional<Type> {
        if (t.IsEnum()) {
          return IntType();
        }
        if (t.kind() != TypeKind::kTypeParam) {
          return std::nullopt;
        }
        TypeParamType orig_param = t.GetTypeParam();
        // The substitution may itself contain type params; they are handled
        // as the traversal visits them.
        Type substituted = Substitute(t, {});
        if (substituted.kind() == TypeKind::kTypeParam) {
          TypeParamType sub_param = substituted.GetTypeParam();
          if (IsTypeVar(sub_param.name())) {
            if (std::optional<Type> replaced =
                    replace_free_var(sub_param.name());
                replaced.has_value()) {
              return replaced;
            }
          }
          if (sub_param.name() == orig_param.name()) {
            return std::nullopt;
          }
        }
        return substituted;
      },
      /*max_nodes=*/max_type_complexity_);
}

std::optional<Type> TypeInferenceContext::Generalize(
    const Type& type, absl::Span<const Type> env_types) {
  // Free type vars that occur in the environment stay monomorphic.
  absl::flat_hash_set<absl::string_view> env_free_vars;
  for (const Type& env_type : env_types) {
    std::optional<Type> substituted = SubstituteFreeVars(
        env_type, [&](absl::string_view var_name) -> std::optional<Type> {
          env_free_vars.insert(var_name);
          return std::nullopt;
        });
    if (!substituted.has_value()) {
      return std::nullopt;
    }
  }
  return SubstituteFreeVars(
      type, [&](absl::string_view var_name) -> std::optional<Type> {
        if (env_free_vars.contains(var_name)) {
          return std::nullopt;
        }
        // Type vars are named "T%<id>"; the generic parameter is "%G<id>",
        // which can't collide with declared type parameter names and is not
        // treated as an instantiated type var by InstantiateTypeParams.
        auto it = generic_type_param_names_
                      .insert(absl::StrCat("%G", var_name.substr(2)))
                      .first;
        return TypeParamType(*it);
      });
}

std::optional<Type> TypeInferenceContext::GeneralizeWithCanonicalNames(
    const Type& type) const {
  absl::flat_hash_map<absl::string_view, absl::string_view> names;
  return SubstituteFreeVars(
      type, [&](absl::string_view var_name) -> std::optional<Type> {
        auto [it, inserted] = names.try_emplace(var_name);
        if (inserted) {
          it->second = *google::protobuf::Arena::Create<std::string>(
              arena_, absl::StrCat("T", names.size()));
        }
        return TypeParamType(it->second);
      });
}

Assignability TypeInferenceContext::AssignabilityContext::IsAssignable(
    const Type& from, const Type& to) {
  tracker_.BeginCheck();
  // A check that fails or exceeds a limit leaves no bindings behind.
  ScopedCheckpoint checkpoint(tracker_);
  Assignability result = ToAssignability(
      inference_context_.IsAssignableInternal(from, to, tracker_), tracker_);
  if (result == Assignability::kAssignable) {
    checkpoint.Commit();
  }
  return result;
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
  inference_context_.UpdateTypeParameterBindings(tracker_.bindings());
  tracker_.Clear();
}

void TypeInferenceContext::AssignabilityContext::Reset() { tracker_.Clear(); }

}  // namespace cel::checker_internal
