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

#include "runtime/internal/function_matching.h"

#include <cstddef>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

#include "common/function_type_constraints.h"
#include "internal/status_macros.h"

namespace cel::runtime_internal {
namespace {

using common_internal::CanWidenRepresentedType;
using common_internal::FunctionTypeConstraints;
using common_internal::FunctionTypeContains;
using common_internal::FunctionTypesEqualAtRuntime;
using common_internal::FunctionTypesMatchPreflight;
using common_internal::RepresentedType;

// Missing evidence is an empty container child. Dyn instead summarizes
// conflicting observations within a single syntactic parameter occurrence.
struct Evidence {
  enum class State { kHole, kDyn, kAtomic, kList, kMap, kOptional, kType };
  State state = State::kHole;
  std::optional<Type> type;
  std::vector<Evidence> parameters;
  std::optional<size_t> payload;  // Joined term, only for kType.
};

bool IsContainer(const Type& type) {
  return type.IsList() || type.IsMap() ||
         (type.IsOpaque() && type.GetOpaque() && type.IsOptional());
}

struct VariableOccurrence {
  size_t variable;
  Evidence evidence;
};

struct TypeOccurrence {
  Type expected;
  size_t scope;
  std::optional<size_t> observed;
  bool open;
};

struct Pattern {
  Type type;
  size_t term;
  std::optional<size_t> occurrence;
  std::vector<Pattern> parameters;
};

class ArgumentMatcher {
 public:
  explicit ArgumentMatcher(const Function::InvokeContext& context)
      : context_(context) {}

  // Aggregate one complete argument at a time. A mismatch here must not
  // force a later list or map just to finish collecting observations.
  absl::StatusOr<bool> Match(const FunctionDescriptor& implementation,
                             absl::Span<const Value> arguments,
                             const FunctionDescriptor* registration = nullptr) {
    const size_t impl = constraints_.NewScope();
    const size_t reg = registration ? constraints_.NewScope() : 0;
    std::vector<std::pair<size_t, size_t>> joint;
    for (size_t k = 0; k < arguments.size(); ++k) {
      if (registration) {
        const Pattern registered = BuildPattern(registration->types()[k], reg);
        CEL_ASSIGN_OR_RETURN(bool ok, Collect(registered, arguments[k]));
        if (!ok) return false;
        joint.emplace_back(registered.term, 0);
      }
      const Pattern implemented = BuildPattern(implementation.types()[k], impl);
      CEL_ASSIGN_OR_RETURN(bool ok, Collect(implemented, arguments[k]));
      if (!ok) return false;
      if (registration) joint.back().second = implemented.term;
    }
    // Empty values leave holes. Ensure both signatures admit one consistent
    // assignment, after any type-value widening in their own scopes.
    for (const auto& [left, right] : joint) {
      if (!constraints_.Complete(left, right)) return false;
    }
    return true;
  }

 private:
  absl::StatusOr<bool> Collect(const Pattern& pattern, const Value& argument) {
    CEL_ASSIGN_OR_RETURN(bool matches, CollectValue(pattern, argument));
    if (!matches || !Solve()) return false;
    occurrences_.clear();
    return true;
  }

  bool Solve() {
    // Occurrences stay distinct even when their variables were unified.
    // Joining must finish before any occurrence constrains a shared variable.
    for (const auto& occurrence : occurrences_) {
      if (const auto* var = std::get_if<VariableOccurrence>(&occurrence)) {
        if (!constraints_.Match(var->variable, BuildEvidence(var->evidence)))
          return false;
      } else {
        const auto& t = std::get<TypeOccurrence>(occurrence);
        // A concrete declaration accepts any concrete type value.
        if (t.observed && t.open &&
            !constraints_.Match(constraints_.Represented(t.expected, t.scope),
                                *t.observed)) {
          return false;
        }
      }
    }
    return true;
  }

  // Ordinary opaque parameters are literal metadata. Only type(...) nodes
  // within that metadata contribute observations to the descriptor's scope.
  void BuildTypeConstraints(Pattern& pattern, size_t scope) {
    if (pattern.type.IsType()) {
      pattern.occurrence = occurrences_.size();
      occurrences_.push_back(TypeOccurrence{
          RepresentedType(pattern.type), scope, std::nullopt,
          FunctionTypeContains(pattern.type, TypeKind::kTypeParam)});
      return;
    }
    if (!FunctionTypeContains(pattern.type, TypeKind::kType)) return;
    for (const Type& parameter : pattern.type.GetParameters()) {
      Pattern child{parameter, 0, std::nullopt, {}};
      BuildTypeConstraints(child, scope);
      pattern.parameters.push_back(std::move(child));
    }
  }

  Pattern BuildPattern(const Type& type, size_t scope) {
    Pattern pattern{type, 0, std::nullopt, {}};
    if (IsContainer(type)) {
      std::vector<size_t> children;
      for (const Type& parameter : type.GetParameters()) {
        pattern.parameters.push_back(BuildPattern(parameter, scope));
        children.push_back(pattern.parameters.back().term);
      }
      pattern.term = constraints_.Structure(type, std::move(children));
    } else {
      pattern.term = constraints_.Runtime(type, scope);
      if (type.IsTypeParam()) {
        pattern.occurrence = occurrences_.size();
        occurrences_.push_back(VariableOccurrence{pattern.term, {}});
      } else if (type.IsType() || type.IsOpaque()) {
        BuildTypeConstraints(pattern, scope);
      }
    }
    return pattern;
  }

  size_t Payload(const Evidence& value,
                 std::optional<size_t> previous = std::nullopt) {
    if (value.payload) {
      return previous ? constraints_.JoinTypeValues(*previous, *value.payload)
                      : *value.payload;
    }
    std::optional<size_t> scope;
    if (FunctionTypeContains(*value.type, TypeKind::kTypeParam))
      scope = constraints_.NewScope();
    return constraints_.ObserveType(previous, *value.type, scope);
  }

  void Join(const Evidence& source, Evidence& target) {
    using State = Evidence::State;
    if (source.state == State::kHole || target.state == State::kDyn) {
      return;
    }
    if (target.state == State::kHole) {
      target = source;
      return;
    }
    if (source.state == State::kType && target.state == State::kType) {
      target.payload = Payload(source, Payload(target));
      return;
    }
    if (source.state == target.state && source.state != State::kDyn &&
        source.state != State::kAtomic) {
      for (size_t i = 0; i < target.parameters.size(); ++i) {
        Join(source.parameters[i], target.parameters[i]);
      }
      return;
    }
    // A nullable element and null retain the nullable type. Never
    // reinterpret the parameters of a custom opaque as payload evidence.
    if (source.state == State::kAtomic && target.state == State::kAtomic &&
        FunctionTypesEqualAtRuntime(*source.type, *target.type))
      return;
    if (source.state != State::kType && target.state != State::kType &&
        source.type && target.type) {
      const auto literal = [](const Evidence& e) {
        return e.state == State::kAtomic && e.type->IsOpaque();
      };
      if (!literal(source) && !literal(target)) {
        if (CanWidenRepresentedType(*source.type, *target.type)) return;
        if (CanWidenRepresentedType(*target.type, *source.type)) {
          target = source;
          return;
        }
      }
    }
    target.state = State::kDyn;
    target.type = DynType();
    target.parameters.clear();
  }

  absl::Status Observe(const Value& value, Evidence& evidence) {
    evidence.type = value.GetRuntimeType();
    if (value.IsType()) {
      // GetRuntimeType() erases the payload. A subsequent type(...) argument
      // may still constrain an earlier occurrence of this variable.
      evidence.state = Evidence::State::kType;
      evidence.type = value.GetType().type();
      return absl::OkStatus();
    }
    if (evidence.type->IsDyn()) {
      evidence.state = Evidence::State::kDyn;
      evidence.parameters.clear();
      return absl::OkStatus();
    }
    evidence.state = Evidence::State::kAtomic;
    if (value.IsList() || value.IsMap()) {
      const bool map = value.IsMap();
      evidence.state = map ? Evidence::State::kMap : Evidence::State::kList;
      evidence.parameters.resize(map ? 2 : 1);
      CEL_ASSIGN_OR_RETURN(auto iterator, map ? value.GetMap().NewIterator()
                                              : value.GetList().NewIterator());
      for (;;) {
        Value key, element;
        CEL_ASSIGN_OR_RETURN(bool next,
                             iterator->Next2(context_.descriptor_pool(),
                                             context_.message_factory(),
                                             context_.arena(), &key, &element));
        if (!next) break;
        if (map) {
          Evidence child;
          CEL_RETURN_IF_ERROR(Observe(key, child));
          Join(child, evidence.parameters[0]);
        }
        Evidence child;
        CEL_RETURN_IF_ERROR(Observe(element, child));
        Join(child, evidence.parameters.back());
      }
    } else if (value.IsOptional()) {
      evidence.state = Evidence::State::kOptional;
      evidence.parameters.resize(1);
      if (value.GetOptional().HasValue()) {
        CEL_RETURN_IF_ERROR(
            Observe(value.GetOptional().Value(), evidence.parameters[0]));
      }
    }
    return absl::OkStatus();
  }

  size_t BuildEvidence(const Evidence& evidence) {
    if (evidence.state == Evidence::State::kHole ||
        evidence.state == Evidence::State::kDyn) {
      return constraints_.Unknown();
    }
    if (evidence.state == Evidence::State::kType) {
      return constraints_.Structure(TypeType(), {Payload(evidence)});
    }
    if (evidence.state == Evidence::State::kAtomic) {
      return constraints_.Atomic(*evidence.type);
    }
    std::vector<size_t> children;
    for (const auto& parameter : evidence.parameters) {
      children.push_back(BuildEvidence(parameter));
    }
    return constraints_.Structure(*evidence.type, std::move(children));
  }

  void CollectTypeValue(const Pattern& pattern, const Type& represented,
                        std::optional<size_t>& argument_scope) {
    auto& t = std::get<TypeOccurrence>(occurrences_[*pattern.occurrence]);
    if (FunctionTypeContains(represented, TypeKind::kTypeParam)) {
      if (!argument_scope) argument_scope = constraints_.NewScope();
      t.open = true;
    }
    t.observed =
        constraints_.ObserveType(t.observed, represented, argument_scope);
  }

  // Called after comparing the enclosing opaque metadata. Don't interpret
  // sibling parameters as bindings, even if they have the same spelling.
  bool CollectMetadata(const Pattern& pattern, const Type& actual,
                       std::optional<size_t>& argument_scope) {
    if (pattern.type.IsType()) {
      CollectTypeValue(pattern, RepresentedType(actual), argument_scope);
      return true;
    }
    if (pattern.parameters.empty()) return true;
    const auto params = actual.GetParameters();
    if (params.size() != pattern.parameters.size()) return false;
    for (size_t i = 0; i < params.size(); ++i) {
      if (!CollectMetadata(pattern.parameters[i], params[i], argument_scope)) {
        return false;
      }
    }
    return true;
  }

  absl::StatusOr<bool> CollectValue(const Pattern& pattern,
                                    const Value& value) {
    const Type& expected = pattern.type;
    if (expected.IsAny() || expected.IsDyn()) return true;
    if (expected.IsTypeParam()) {
      Evidence evidence;
      CEL_RETURN_IF_ERROR(Observe(value, evidence));
      Join(evidence,
           std::get<VariableOccurrence>(occurrences_[*pattern.occurrence])
               .evidence);
      return true;
    }
    const Type actual = value.GetRuntimeType();
    if (expected.kind() != actual.kind()) return false;
    // A single opaque value may mention the same variable under multiple
    // type(...) nodes. Unrelated values get independent scopes.
    std::optional<size_t> argument_scope;
    if (expected.IsType()) {
      // GetRuntimeType() returns bare type. Read the actual TypeValue.
      CollectTypeValue(pattern, value.GetType().type(), argument_scope);
      return true;
    }
    if (expected.IsStruct()) {
      return !expected.GetStruct() ||
             expected.GetStruct().name() == actual.GetStruct().name();
    }
    if (expected.IsOpaque() && !expected.GetOpaque()) return true;
    if (expected.IsOptional()) {
      if (!value.IsOptional()) return false;
      if (!value.GetOptional().HasValue() || pattern.parameters.empty()) {
        return true;
      }
      return CollectValue(pattern.parameters[0], value.GetOptional().Value());
    }
    if (expected.IsList() || expected.IsMap()) {
      // list<dyn>/map<dyn,dyn> impose no constraints on contents.
      bool unconstrained = true;
      for (const auto& parameter : pattern.parameters) {
        unconstrained &= parameter.type.IsAny() || parameter.type.IsDyn();
      }
      if (unconstrained) return true;
      const bool map = expected.IsMap();
      CEL_ASSIGN_OR_RETURN(auto iterator, map ? value.GetMap().NewIterator()
                                              : value.GetList().NewIterator());
      for (;;) {
        Value key, element;
        CEL_ASSIGN_OR_RETURN(bool next,
                             iterator->Next2(context_.descriptor_pool(),
                                             context_.message_factory(),
                                             context_.arena(), &key, &element));
        if (!next) return true;
        if (map) {
          CEL_ASSIGN_OR_RETURN(bool matches,
                               CollectValue(pattern.parameters[0], key));
          if (!matches) return false;
        }
        CEL_ASSIGN_OR_RETURN(bool matches,
                             CollectValue(pattern.parameters.back(), element));
        if (!matches) return false;
      }
    }
    return FunctionTypesEqualAtRuntime(expected, actual) &&
           CollectMetadata(pattern, actual, argument_scope);
  }

  const Function::InvokeContext& context_;
  FunctionTypeConstraints constraints_;
  std::vector<std::variant<VariableOccurrence, TypeOccurrence>> occurrences_;
};

bool AllowsArguments(const FunctionDescriptor& implementation,
                     absl::Span<const Value> arguments) {
  if (implementation.types().size() != arguments.size()) return false;
  if (implementation.is_strict()) {
    for (const auto& value : arguments) {
      if (value.IsError() || value.IsUnknown()) return false;
    }
  }
  return true;
}

bool KindsMatch(const FunctionDescriptor& descriptor,
                absl::Span<const Value> arguments) {
  if (descriptor.kinds().size() != arguments.size()) return false;
  for (size_t i = 0; i < arguments.size(); ++i) {
    if (!common_internal::FunctionKindMatches(
            descriptor.kinds()[i], ValueKindToKind(arguments[i].kind()))) {
      return false;
    }
  }
  return true;
}

std::vector<Type> ShallowQuery(absl::Span<const Value> arguments) {
  std::vector<Type> query;
  query.reserve(arguments.size());
  for (const auto& argument : arguments) {
    query.emplace_back(ValueKindToKind(argument.kind()));
  }
  return query;
}

absl::StatusOr<bool> MatchArguments(const FunctionDescriptor& implementation,
                                    absl::Span<const Value> arguments,
                                    const Function::InvokeContext& context,
                                    bool type_level, bool preflight) {
  if (!AllowsArguments(implementation, arguments) ||
      !KindsMatch(implementation, arguments))
    return false;
  if (!type_level) return true;
  if (preflight && !FunctionTypesMatchPreflight(implementation.types(),
                                                ShallowQuery(arguments))) {
    return false;
  }
  return ArgumentMatcher(context).Match(implementation, arguments);
}

absl::StatusOr<bool> MatchArguments(const FunctionDescriptor& registration,
                                    const FunctionDescriptor& implementation,
                                    absl::Span<const Value> arguments,
                                    const Function::InvokeContext& context,
                                    bool type_level, bool preflight) {
  if (registration.name() != implementation.name() ||
      registration.receiver_style() != implementation.receiver_style() ||
      registration.types().size() != arguments.size() ||
      !AllowsArguments(implementation, arguments) ||
      !KindsMatch(registration, arguments) ||
      !KindsMatch(implementation, arguments))
    return false;
  if (!type_level) {
    return true;
  }
  if (preflight &&
      !FunctionTypesMatchPreflight(registration.types(), implementation.types(),
                                   ShallowQuery(arguments))) {
    return false;
  }
  return ArgumentMatcher(context).Match(implementation, arguments,
                                        &registration);
}

}  // namespace

absl::StatusOr<bool> MatchFunctionArguments(
    const FunctionDescriptor& implementation, absl::Span<const Value> arguments,
    const Function::InvokeContext& context, bool type_level) {
  return MatchArguments(implementation, arguments, context, type_level, true);
}

absl::StatusOr<bool> MatchFunctionArguments(
    const FunctionDescriptor& registration,
    const FunctionDescriptor& implementation, absl::Span<const Value> arguments,
    const Function::InvokeContext& context, bool type_level) {
  return MatchArguments(registration, implementation, arguments, context,
                        type_level, true);
}

absl::StatusOr<bool> MatchFunctionArgumentsContentForTesting(
    const FunctionDescriptor& implementation, absl::Span<const Value> arguments,
    const Function::InvokeContext& context) {
  return MatchArguments(implementation, arguments, context, true, false);
}

absl::StatusOr<bool> MatchFunctionArgumentsContentForTesting(
    const FunctionDescriptor& registration,
    const FunctionDescriptor& implementation, absl::Span<const Value> arguments,
    const Function::InvokeContext& context) {
  return MatchArguments(registration, implementation, arguments, context, true,
                        false);
}

}  // namespace cel::runtime_internal
