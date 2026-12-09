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

#ifndef THIRD_PARTY_CEL_CPP_CHECKER_INTERNAL_TYPE_INFERENCE_CONTEXT_H_
#define THIRD_PARTY_CEL_CPP_CHECKER_INTERNAL_TYPE_INFERENCE_CONTEXT_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "absl/container/node_hash_map.h"
#include "absl/container/node_hash_set.h"
#include "absl/functional/function_ref.h"
#include "absl/log/absl_check.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/optional.h"
#include "absl/types/span.h"
#include "common/decl.h"
#include "common/type.h"
#include "google/protobuf/arena.h"

namespace cel::checker_internal {

// Class manages context for type inferences in the type checker.
// TODO(uncreated-issue/72): for now, just checks assignability for concrete types.
// Support for finding substitutions of type parameters will be added in a
// follow-up CL.
class TypeInferenceContext {
 public:
  // Convenience alias for an instance map for type parameters mapped to type
  // vars in a given context.
  //
  // This should be treated as opaque, the client should not manually modify.
  using InstanceMap = absl::flat_hash_map<std::string, absl::string_view>;

  struct OverloadResolution {
    Type result_type;
    std::vector<OverloadDecl> overloads;
  };

 private:
  // Alias for a map from type var name to the type it is bound to.
  //
  // Used for prospective substitutions during type inference to make progress
  // without affecting final assigned types.
  using SubstitutionMap = absl::flat_hash_map<absl::string_view, Type>;

 public:
  // Helper class for managing several dependent type assignability checks.
  //
  // Note: while allowed, updating multiple AssignabilityContexts concurrently
  // can lead to inconsistencies in the final type bindings.
  class AssignabilityContext {
   public:
    // Checks if `from` is assignable to `to` with the current type
    // substitutions and any additional prospective substitutions in the parent
    // inference context.
    //
    // If this returns false, the context may be left holding substitutions
    // from the parts of the types that were checked before the mismatch. The
    // caller must not apply them: discard the context or call `Reset()`.
    bool IsAssignable(const Type& from, const Type& to);

    // Applies any prospective type assignments to the parent inference context.
    //
    // This should only be called after all assignability checks have completed
    // and succeeded.
    //
    // Leaves the AssignabilityContext in the starting state (i.e. no
    // prospective substitutions).
    void UpdateInferredTypeAssignments();

    // Return the AssignabilityContext to the starting state (i.e. no
    // prospective substitutions).
    void Reset();

   private:
    explicit AssignabilityContext(TypeInferenceContext& inference_context)
        : inference_context_(inference_context) {}

    AssignabilityContext(const AssignabilityContext&) = delete;
    AssignabilityContext& operator=(const AssignabilityContext&) = delete;
    AssignabilityContext(AssignabilityContext&&) = delete;
    AssignabilityContext& operator=(AssignabilityContext&&) = delete;

    friend class TypeInferenceContext;

    TypeInferenceContext& inference_context_;
    SubstitutionMap prospective_substitutions_;
  };

  explicit TypeInferenceContext(google::protobuf::Arena* arena,
                                bool enable_legacy_null_assignment = true)
      : arena_(arena),
        enable_legacy_null_assignment_(enable_legacy_null_assignment) {}

  // Creates a new AssignabilityContext for the current inference context.
  //
  // This is intended for managing several dependent type assignability checks
  // that should only be added to the final type bindings if all checks succeed.
  //
  // Note: while allowed, updating multiple AssignabilityContexts concurrently
  // can lead to inconsistencies in the final type bindings.
  AssignabilityContext CreateAssignabilityContext()
      ABSL_ATTRIBUTE_LIFETIME_BOUND {
    return AssignabilityContext(*this);
  }
  // Resolves any remaining type parameters in the given type to a concrete
  // type or dyn.
  Type FinalizeType(const Type& type) const {
    return FullySubstitute(type, /*free_to_dyn=*/true);
  }

  // Recursively apply any substitutions to the given type.
  Type FullySubstitute(const Type& type, bool free_to_dyn = false) const;

  // Returns `type` with bound type variables fully substituted and every
  // remaining free type variable that does not occur free in any of
  // `env_types` replaced by a generic type parameter (Hindley-Milner
  // generalization).
  //
  // Each subsequent `InstantiateTypeParams` call on the result mints fresh
  // type variables for the generic parameters, so references to a variable
  // declared with the result are inferred independently (let-polymorphism).
  // This is used for lazily evaluated bindings (cel.bind, cel.@block) whose
  // initializer has an unconstrained type (e.g. `[]`).
  //
  // `env_types` are the types of the variables in scope at the binding (e.g.
  // an enclosing comprehension's iteration variable). Free type variables
  // shared with them are left as is, so constraints from references to the
  // binding still flow to the enclosing variables.
  Type Generalize(const Type& type, absl::Span<const Type> env_types = {});

  // Like `Generalize`, but names the generic type parameters `T1`, `T2`, ...
  // in order of first occurrence. Names are allocated on the arena, so the
  // result does not depend on the lifetime of this context and is suitable
  // for declaring variables in another type checker environment.
  Type GeneralizeWithCanonicalNames(const Type& type) const;

  // Replace any generic type parameters in the given type with specific type
  // variables. Internally, type variables are just a unique string parameter
  // name.
  Type InstantiateTypeParams(const Type& type);

  // Overload for function overload types that need coordination across
  // multiple function parameters.
  Type InstantiateTypeParams(const Type& type, InstanceMap& substitutions);

  // Resolves the applicable overloads for the given function call given the
  // inferred argument types.
  //
  // If found, returns the result type and the list of applicable overloads.
  absl::optional<OverloadResolution> ResolveOverload(
      const FunctionDecl& decl, absl::Span<const Type> argument_types,
      bool is_receiver);

  // Checks if `from` is assignable to `to`.
  bool IsAssignable(const Type& from, const Type& to);

  std::string DebugString() const;

 private:
  struct TypeVar {
    absl::optional<Type> type;
    absl::string_view name;
  };

  absl::string_view NewTypeVar(absl::string_view name = "") {
    next_type_parameter_id_++;
    auto inserted = type_parameter_bindings_.insert(
        {absl::StrCat("T%", next_type_parameter_id_), {absl::nullopt, name}});
    ABSL_DCHECK(inserted.second);
    return inserted.first->first;
  }

  // Returns true if the two types are "equivalent" as the result of a function.
  bool TypeEquivalent(const Type& a, const Type& b);

  // Returns true if `from` is assignable to `to` with the current type
  // substitutions and any additional prospective substitutions.
  //
  // `prospective_substitutions` is a map from type var name to the type it
  // should be bound to in the current context, augmenting any existing
  // substitutions.
  //
  // If the types are assignable, returns true and updates
  // `prospective_substitutions` with any new type parameter bindings.
  //
  // If the types are not assignable, returns false. `prospective_substitutions`
  // may have been modified (e.g. with bindings for the parameters that were
  // checked before the mismatch), so the caller is responsible for discarding
  // it.
  bool IsAssignableInternal(const Type& from, const Type& to,
                            SubstitutionMap& prospective_substitutions);

  bool IsAssignableWithConstraints(const Type& from, const Type& to,
                                   SubstitutionMap& prospective_substitutions);

  // The assignability rules for types that are already substituted, neither of
  // which is a free type param. Unlike `IsAssignableInternal`, this never
  // widens the binding of `to` itself (its parameters are still checked with
  // `IsAssignableInternal`).
  //
  // `to_is_type_param` is whether the type `to_subs` was substituted from is a
  // type param.
  //
  // As with `IsAssignableInternal`, the caller is responsible for discarding
  // `prospective_substitutions` if this returns false.
  bool IsAssignableSubstituted(const Type& from_subs, const Type& to_subs,
                               bool to_is_type_param,
                               SubstitutionMap& prospective_substitutions);

  Type Substitute(const Type& type, const SubstitutionMap& substitutions) const;

  // Fully substitutes `type`, replacing each remaining free type variable
  // with the result of `replace_free_var(var_name)`.
  Type SubstituteFreeVars(
      const Type& type,
      absl::FunctionRef<Type(absl::string_view)> replace_free_var) const;

  // Result of joining one type into another. See `JoinTypes`.
  struct JoinResult {
    // Whether `to`, widened if necessary, admits `from`.
    bool assignable = false;
    // Set if `to` has to be widened to admit `from`: the joined type that
    // replaces it. Unset if `to` admits `from` as is.
    std::optional<Type> widened;
  };

  // Joins `from` into `to`: checks that `from` is assignable to `to`, widening
  // `to` to the join (least upper bound) of the two where needed:
  //
  // - dyn joined with any other type is dyn.
  // - any joined with any type other than itself is dyn.
  // - a wrapper joined with its primitive type or null is the wrapper.
  // - a legacy nullable type (message, duration, timestamp or opaque)
  //   joined with null is the nullable type, if legacy null assignment is
  //   enabled.
  // - type(dyn) joined with any other type(...) is type(dyn). The other
  //   parameter is not inspected, so its type params are left unbound.
  // - type(A) joined with type(B) is type(J), where J is the join of A and B
  //   (e.g. type(null) and type(wrapper(int)) join to type(wrapper(int))), or
  //   type(dyn) if A and B don't join.
  //
  // This applies at any depth of matching parameterized types, independently
  // for each parameter (e.g. map(dyn, int) and map(string, dyn) join to
  // map(dyn, dyn), and list(type(int)) and list(type(uint)) join to
  // list(type(dyn))).
  //
  // The result covers the whole of both types, including their parameters. If
  // the result is assignable, the type parameter bindings it depends on are
  // added to `prospective_substitutions`. If it is not, the caller is
  // responsible for discarding `prospective_substitutions`, which may be left
  // with partial bindings.
  JoinResult JoinTypes(const Type& from, const Type& to,
                       SubstitutionMap& prospective_substitutions);

  // Binds the type params that occur in `type` (directly or transitively) to
  // dyn in `prospective_substitutions`.
  //
  // Type params that were bound before the current checks (bound in this
  // context but not in `prospective_substitutions`) are left as is: they were
  // inferred from another expression. Bindings are not followed: a type param
  // that another one is bound to keeps its own binding.
  void BindTypeParamsToDyn(const Type& type,
                           SubstitutionMap& prospective_substitutions) const;

  bool OccursWithin(absl::string_view var_name, const Type& type,
                    const SubstitutionMap& substitutions) const;

  void UpdateTypeParameterBindings(
      const SubstitutionMap& prospective_substitutions);

  // Map from type var parameter name to the type it is bound to.
  //
  // Type var parameters are formatted as "T%<id>" to avoid collisions with
  // provided type parameter names.
  //
  // node_hash_map is used to preserve pointer stability for use with
  // TypeParamType.
  //
  // Type parameter instances should be resolved to a concrete type during type
  // checking to remove the lifecycle dependency on the inference context
  // instance.
  //
  // nullopt signifies a free type variable.
  absl::node_hash_map<std::string, TypeVar> type_parameter_bindings_;
  // Names of generic type parameters introduced by `Generalize`.
  //
  // node_hash_set is used to preserve pointer stability for use with
  // TypeParamType.
  absl::node_hash_set<std::string> generic_type_param_names_;
  int64_t next_type_parameter_id_ = 0;
  google::protobuf::Arena* arena_;
  bool enable_legacy_null_assignment_;
};

}  // namespace cel::checker_internal

#endif  // THIRD_PARTY_CEL_CPP_CHECKER_INTERNAL_TYPE_INFERENCE_CONTEXT_H_
