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

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "absl/base/attributes.h"
#include "absl/container/flat_hash_map.h"
#include "absl/container/node_hash_map.h"
#include "absl/container/node_hash_set.h"
#include "absl/functional/function_ref.h"
#include "absl/log/absl_check.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/optional.h"
#include "absl/types/span.h"
#include "cel-cpp/checker/checker_options.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/type.h"
#include "google/protobuf/arena.h"

namespace cel::checker_internal {

// The outcome of an assignability check.
enum class Assignability {
  kAssignable,
  kNotAssignable,
  // The check was abandoned because the types involved exceed the type
  // complexity limit. Nothing was determined about the types.
  kLimitExceeded,
};

// Class manages context for type inferences in the type checker.
class TypeInferenceContext {
 public:
  // Convenience alias for an instance map for type parameters mapped to type
  // vars in a given context.
  //
  // This should be treated as opaque, the client should not manually modify.
  using InstanceMap = absl::flat_hash_map<std::string, absl::string_view>;

  struct OverloadResolution {
    Type result_type;
    // Pointers into the `FunctionDecl` passed to `ResolveOverload`.
    std::vector<const OverloadDecl*> overloads;
  };

  // The result of `ResolveOverload`.
  struct OverloadResolutionResult {
    // True if resolution was abandoned because the types involved exceed the
    // type complexity limit. `resolution` is unset.
    bool limit_exceeded = false;
    // The result type and the applicable overloads. Unset if no overload is
    // applicable.
    std::optional<OverloadResolution> resolution;
  };

 private:
  // Alias for a map from type var name to the type it is bound to.
  //
  // Used for prospective substitutions during type inference to make progress
  // without affecting final assigned types.
  using SubstitutionMap = absl::flat_hash_map<absl::string_view, Type>;

  // The speculative type var bindings made during assignability checks, and
  // the limits on a single check.
  //
  // Bindings can be marked with a checkpoint and later restored to it, so
  // that a part of a check that does not work out leaves no bindings behind.
  class SubstitutionTracker {
   public:
    // `max_steps` and `max_depth` limit each check: the number of steps it
    // may take (see `ScopedStep`), and how deeply those steps may nest.
    SubstitutionTracker(int64_t max_steps, int64_t max_depth)
        : max_steps_(max_steps),
          max_depth_(max_depth),
          remaining_steps_(max_steps) {}

    SubstitutionTracker(const SubstitutionTracker&) = delete;
    SubstitutionTracker& operator=(const SubstitutionTracker&) = delete;

    // Returns the speculative binding of the type var, if it has one.
    std::optional<Type> Get(absl::string_view name) const;

    // Binds a type var that has no speculative binding.
    //
    // `name` must outlive the tracker.
    void Insert(absl::string_view name, const Type& type);

    // Binds a type var, replacing its speculative binding if it has one.
    //
    // `name` must outlive the tracker.
    void Set(absl::string_view name, const Type& type);

    // Marks the current bindings and returns a mark to pass to `Rollback()`.
    // Each call is ended by one `Rollback(mark)`, which restores the bindings
    // to the mark, or one `Commit()`, which keeps the changes made since.
    // Checkpoints nest and must be ended in LIFO order.
    size_t Checkpoint();
    void Rollback(size_t mark);
    void Commit();

    const SubstitutionMap& bindings() const { return bindings_; }

    // Removes all bindings. There must be no open checkpoint.
    void Clear();

    // Starts counting the steps of a new check.
    void BeginCheck() {
      ABSL_DCHECK_EQ(depth_, 0);
      remaining_steps_ = max_steps_;
      limit_exceeded_ = false;
    }

    // Whether the current check exceeded a limit. If so, the check was
    // abandoned: what the functions involved returned is not meaningful, and
    // the result of the check is `Assignability::kLimitExceeded`.
    bool limit_exceeded() const { return limit_exceeded_; }

    // Abandons the current check: a type involved exceeds the type complexity
    // limit.
    void SetLimitExceeded() { limit_exceeded_ = true; }

    // Counts one step of the current check. For as long as the object lives,
    // the steps that follow are nested one level deeper.
    class ScopedStep {
     public:
      explicit ScopedStep(SubstitutionTracker& tracker)
          : tracker_(tracker), ok_(tracker.EnterStep()) {}

      ScopedStep(const ScopedStep&) = delete;
      ScopedStep& operator=(const ScopedStep&) = delete;

      ~ScopedStep() { tracker_.LeaveStep(); }

      // False if the check has exceeded a limit and has to be abandoned.
      bool ok() const { return ok_; }

     private:
      SubstitutionTracker& tracker_;
      bool ok_;
    };

   private:
    // A change to `bindings_` that an open checkpoint may have to undo.
    struct Change {
      absl::string_view name;
      // The binding that was replaced, if any.
      std::optional<Type> previous;
    };

    bool EnterStep() {
      ++depth_;
      if (limit_exceeded_) {
        return false;
      }
      if (remaining_steps_ <= 0 || depth_ > max_depth_) {
        limit_exceeded_ = true;
        return false;
      }
      --remaining_steps_;
      return true;
    }

    void LeaveStep() { --depth_; }

    SubstitutionMap bindings_;
    // The changes made since the outermost open checkpoint, in order.
    std::vector<Change> undo_log_;
    // The number of open checkpoints.
    size_t checkpoint_depth_ = 0;
    int64_t max_steps_;
    int64_t max_depth_;
    int64_t remaining_steps_;
    int64_t depth_ = 0;
    bool limit_exceeded_ = false;
  };

  // Opens a checkpoint on a tracker and rolls it back when destroyed, unless
  // it was committed before.
  class ScopedCheckpoint {
   public:
    explicit ScopedCheckpoint(SubstitutionTracker& tracker)
        : tracker_(tracker), mark_(tracker_.Checkpoint()) {}

    ScopedCheckpoint(const ScopedCheckpoint&) = delete;
    ScopedCheckpoint& operator=(const ScopedCheckpoint&) = delete;

    ~ScopedCheckpoint() {
      if (open_) {
        tracker_.Rollback(mark_);
      }
    }

    void Commit() {
      ABSL_DCHECK(open_);
      tracker_.Commit();
      open_ = false;
    }

   private:
    SubstitutionTracker& tracker_;
    size_t mark_;
    bool open_ = true;
  };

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
    // Unless this returns `kAssignable`, the context is left as it was before
    // the call: substitutions from the parts of the types that were checked
    // before the check stopped are discarded.
    Assignability IsAssignable(const Type& from, const Type& to);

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
        : inference_context_(inference_context),
          tracker_(inference_context.MaxAssignabilitySteps(),
                   inference_context.MaxAssignabilityDepth()) {}

    AssignabilityContext(const AssignabilityContext&) = delete;
    AssignabilityContext& operator=(const AssignabilityContext&) = delete;
    AssignabilityContext(AssignabilityContext&&) = delete;
    AssignabilityContext& operator=(AssignabilityContext&&) = delete;

    friend class TypeInferenceContext;

    TypeInferenceContext& inference_context_;
    SubstitutionTracker tracker_;
  };

  // `max_type_complexity` is the limit on type complexity. See
  // `CheckerOptions::max_type_complexity`.
  explicit TypeInferenceContext(
      google::protobuf::Arena* arena, bool enable_legacy_null_assignment = true,
      int max_type_complexity = CheckerOptions().max_type_complexity)
      : arena_(arena),
        enable_legacy_null_assignment_(enable_legacy_null_assignment),
        max_type_complexity_(max_type_complexity) {}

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
  //
  // Returns nullopt if the result exceeds the type complexity limit.
  std::optional<Type> FinalizeType(const Type& type) const {
    return FullySubstitute(type, /*free_to_dyn=*/true);
  }

  // Recursively apply any substitutions to the given type.
  //
  // Returns nullopt if the result exceeds the type complexity limit.
  std::optional<Type> FullySubstitute(const Type& type,
                                      bool free_to_dyn = false) const;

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
  //
  // Returns nullopt if `type` or any of `env_types`, fully substituted, exceeds
  // the type complexity limit.
  std::optional<Type> Generalize(const Type& type,
                                 absl::Span<const Type> env_types = {});

  // Like `Generalize`, but names the generic type parameters `T1`, `T2`, ...
  // in order of first occurrence. Names are allocated on the arena, so the
  // result does not depend on the lifetime of this context and is suitable
  // for declaring variables in another type checker environment.
  //
  // Returns nullopt if the result exceeds the type complexity limit.
  std::optional<Type> GeneralizeWithCanonicalNames(const Type& type) const;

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
  OverloadResolutionResult ResolveOverload(
      const FunctionDecl& decl ABSL_ATTRIBUTE_LIFETIME_BOUND,
      absl::Span<const Type> argument_types, bool is_receiver);

  // Checks if `from` is assignable to `to`.
  Assignability IsAssignable(const Type& from, const Type& to);

  std::string DebugString() const;

 private:
  struct TypeVar {
    absl::optional<Type> type;
    absl::string_view name;
  };

  // The number of steps an assignability check is allowed per unit of type
  // complexity. A check visits each node of the types involved a small number
  // of times.
  static constexpr int64_t kAssignabilityStepsPerComplexityUnit = 8;

  // How deeply the steps of an assignability check may nest: a number of
  // levels per unit of type complexity, plus a fixed allowance. A type is
  // nested at most as deeply as it has nodes, and a check nests at most two
  // steps for each level of nesting of the types involved, plus a few at the
  // innermost level.
  static constexpr int64_t kAssignabilityDepthPerComplexityUnit = 2;
  static constexpr int64_t kAssignabilityDepthAllowance = 8;

  int64_t MaxAssignabilitySteps() const {
    return kAssignabilityStepsPerComplexityUnit * max_type_complexity_;
  }

  int64_t MaxAssignabilityDepth() const {
    return kAssignabilityDepthPerComplexityUnit * max_type_complexity_ +
           kAssignabilityDepthAllowance;
  }

  // Returns the outcome of an assignability check that used `tracker` and
  // returned `assignable`.
  static Assignability ToAssignability(bool assignable,
                                       const SubstitutionTracker& tracker) {
    if (tracker.limit_exceeded()) {
      return Assignability::kLimitExceeded;
    }
    return assignable ? Assignability::kAssignable
                      : Assignability::kNotAssignable;
  }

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
  // `tracker` holds the prospective substitutions: the types that type vars
  // should be bound to in the current context, augmenting any existing
  // substitutions.
  //
  // If the types are assignable, returns true and adds any new type parameter
  // bindings to `tracker`.
  //
  // If the types are not assignable, returns false. `tracker` may have been
  // modified (e.g. with bindings for the parameters that were checked before
  // the mismatch), so the caller is responsible for rolling it back to a
  // checkpoint or discarding it.
  //
  // The result is not meaningful if the check exceeds a limit (see
  // `SubstitutionTracker::limit_exceeded()`). This applies to all the
  // functions below that take a tracker.
  bool IsAssignableInternal(const Type& from, const Type& to,
                            SubstitutionTracker& tracker);

  bool IsAssignableWithConstraints(const Type& from, const Type& to,
                                   SubstitutionTracker& tracker);

  // The assignability rules for types that are already substituted, neither of
  // which is a free type param. Unlike `IsAssignableInternal`, this never
  // widens the binding of `to` itself (its parameters are still checked with
  // `IsAssignableInternal`).
  //
  // `to_is_type_param` is whether the type `to_subs` was substituted from is a
  // type param.
  //
  // As with `IsAssignableInternal`, the caller is responsible for rolling
  // back or discarding `tracker` if this returns false.
  bool IsAssignableSubstituted(const Type& from_subs, const Type& to_subs,
                               bool to_is_type_param,
                               SubstitutionTracker& tracker);

  Type Substitute(const Type& type, const SubstitutionMap& substitutions) const;

  // Fully substitutes `type`, replacing each remaining free type variable
  // with the result of `replace_free_var(var_name)` if it returns a type
  // (leaving the variable unchanged if it returns nullopt).
  //
  // Returns nullopt if the result exceeds the type complexity limit.
  std::optional<Type> SubstituteFreeVars(
      const Type& type,
      absl::FunctionRef<std::optional<Type>(absl::string_view)>
          replace_free_var) const;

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
  // added to `tracker`. If it is not, the caller is responsible for rolling
  // back or discarding `tracker`, which may be left with partial bindings.
  JoinResult JoinTypes(const Type& from, const Type& to,
                       SubstitutionTracker& tracker);

  // Binds the type params that occur in `type` (directly or transitively) to
  // dyn in `tracker`.
  //
  // Type params that were bound before the current checks (bound in this
  // context but not in `tracker`) are left as is: they were inferred from
  // another expression. Bindings are not followed: a type param that another
  // one is bound to keeps its own binding.
  //
  // If `type` exceeds the type complexity limit, the check is abandoned (see
  // `SubstitutionTracker::limit_exceeded()`).
  void BindTypeParamsToDyn(const Type& type,
                           SubstitutionTracker& tracker) const;

  // Returns true if the type var `var_name` occurs in `type` with the
  // substitutions in `tracker` applied.
  bool OccursWithin(absl::string_view var_name, const Type& type,
                    SubstitutionTracker& tracker) const;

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
  int max_type_complexity_;
};

}  // namespace cel::checker_internal

#endif  // THIRD_PARTY_CEL_CPP_CHECKER_INTERNAL_TYPE_INFERENCE_CONTEXT_H_
