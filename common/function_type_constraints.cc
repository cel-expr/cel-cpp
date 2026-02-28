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

#include "common/function_type_constraints.h"

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/types/span.h"
#include "common/function_descriptor.h"
#include "common/type.h"

namespace cel::common_internal {
namespace {
using Id = FunctionTypeGraph::Id;
}  // namespace

bool AdmitsNull(const Type& type) {
  return type.IsWrapper() || type.IsStruct() || type.IsDuration() ||
         type.IsTimestamp() || type.IsOpaque();
}

bool CanWidenRepresentedType(const Type& from, const Type& to) {
  if (from.IsNull()) return AdmitsNull(to);
  return to.IsWrapper() && to.Unwrap().kind() == from.kind();
}

size_t FunctionTypeGraph::NewScope() {
  scopes_.emplace_back();
  return scopes_.size() - 1;
}

Id FunctionTypeGraph::Add(Type type, Form form, Origin origin,
                          std::vector<Id> children) {
  const Id id = nodes_.size();
  nodes_.push_back({type, std::move(children), id, form, origin});
  return id;
}

Id FunctionTypeGraph::Variable(const Type& type, size_t scope) {
  auto& vars = scopes_[scope];
  auto [it, inserted] =
      vars.try_emplace(std::string(type.GetTypeParam().name()), nodes_.size());
  if (inserted) {
    const Id id = Add(type, Form::kHole);
    nodes_[id].variable = true;
  }
  return it->second;
}

Id FunctionTypeGraph::Root(Id id) const {
  // Avoid path compression during speculative joins. Their only mutations
  // are variable links, which can be rolled back at a type(...) boundary.
  while (id != nodes_[id].parent) id = nodes_[id].parent;
  return id;
}

bool FunctionTypeGraph::Occurs(Id variable, Id term) const {
  std::vector<Id> pending{term};
  std::vector<bool> seen(nodes_.size(), false);
  while (!pending.empty()) {
    Id id = Root(pending.back());
    pending.pop_back();
    if (id == variable) return true;
    if (seen[id]) continue;
    seen[id] = true;
    pending.insert(pending.end(), nodes_[id].children.begin(),
                   nodes_[id].children.end());
  }
  return false;
}

bool FunctionTypeGraph::Link(Id from, Id to) {
  from = Root(from);
  to = Root(to);
  if (from == to) return true;
  if (!nodes_[to].children.empty() && Occurs(from, to)) return false;
  auto& dst = nodes_[to];
  const auto& src = nodes_[from];
  dst.variable |= src.variable;
  if (src.origin == Origin::kRepresented || dst.origin == Origin::kOrdinary) {
    dst.origin = src.origin;
  }
  nodes_[from].parent = to;
  return true;
}

void FunctionTypeGraph::BindDynamic(Id term, Id dynamic) {
  term = Root(term);
  if (term == dynamic) return;
  for (Id child : nodes_[term].children) BindDynamic(child, dynamic);
  nodes_[term].parent = dynamic;
}

Id FunctionTypeConstraints::Unknown() { return Add(DynType(), Form::kHole); }
Id FunctionTypeConstraints::Atomic(const Type& type) {
  return Add(type, Form::kAtomic);
}
Id FunctionTypeConstraints::Structure(const Type& type,
                                      std::vector<Id> children) {
  return Add(type, Form::kTerm, Origin::kOrdinary, std::move(children));
}

Id FunctionTypeConstraints::Runtime(const Type& type, size_t scope) {
  return Build(type, scope, View::kRuntime);
}

Id FunctionTypeConstraints::Represented(const Type& type, size_t scope) {
  return Build(type, scope, View::kRepresented);
}

Id FunctionTypeConstraints::Build(const Type& type, size_t scope, View view) {
  const bool represented = view == View::kRepresented;
  const Origin origin = represented ? Origin::kRepresented : Origin::kOrdinary;
  if (type.IsTypeParam()) {
    Id id = Variable(type, scope);
    if (represented) nodes_[Root(id)].origin = origin;
    return id;
  }
  if (type.IsDyn() || type.IsAny()) {
    return represented ? Add(DynType(), Form::kDynamic, origin) : Unknown();
  }
  if (view != View::kRuntime && type.IsError()) return Unknown();
  if (type.IsType()) {
    if (!represented) return Add(type, Form::kKind);
    Id payload = Represented(RepresentedType(type), scope);
    return Add(type, Form::kTerm, origin, {payload});
  }
  if (represented && type.IsEnum()) return Add(IntType(), Form::kTerm, origin);
  if ((!represented && (type.IsEnum() || type.IsFunction())) ||
      (type.IsFunction() && !type.GetFunction()) ||
      (type.IsStruct() && !type.GetStruct()) ||
      (type.IsOpaque() && !type.GetOpaque()))
    return Add(type, Form::kKind, origin);
  if (!represented && type.IsOpaque() && !type.IsOptional())
    return Atomic(type);
  std::vector<Id> children;
  if (type.IsList() || type.IsMap() || type.IsOpaque() || type.IsFunction()) {
    for (const Type& child : type.GetParameters())
      children.push_back(Build(child, scope, view));
  }
  return Add(type, Form::kTerm, origin, std::move(children));
}

void FunctionTypeConstraints::DeferVariables(const Type& type, size_t scope,
                                             bool represented) {
  if (represented && type.IsTypeParam()) {
    const auto& vars = scopes_[scope];
    auto it = vars.find(type.GetTypeParam().name());
    if (it != vars.end()) nodes_[it->second].form = Form::kDynamic;
    return;
  }
  if (type.IsList() || type.IsMap() || type.IsType() ||
      (type.IsOpaque() && type.GetOpaque()) ||
      (type.IsFunction() && type.GetFunction())) {
    for (const Type& child : type.GetParameters())
      DeferVariables(child, scope, represented || type.IsType());
  }
}

std::vector<Id> FunctionTypeConstraints::Shallow(absl::Span<const Type> types,
                                                 bool declaration) {
  const size_t scope = NewScope();
  std::vector<Id> result;
  result.reserve(types.size());
  for (const Type& type : types) {
    result.push_back(Build(type, scope, View::kPreflight));
  }
  if (declaration) {
    for (const Type& type : types) DeferVariables(type, scope, false);
  }
  return result;
}

// Match a declaration against evidence, preserving the direction of wrapper
// conversion. When a parameter has already been bound, both observations
// participate in the join, including children of a container bound as a whole.
bool FunctionTypeConstraints::Match(Id expected, Id actual) {
  const Id l = Root(expected), r = Root(actual);
  if (l == r) return true;
  const auto& left = nodes_[l];
  const auto& right = nodes_[r];
  if (left.form == Form::kDynamic || right.form == Form::kDynamic) {
    if (left.form == Form::kDynamic)
      BindDynamic(r, l);
    else
      BindDynamic(l, r);
    return true;
  }
  if (left.form == Form::kHole) return Link(l, r);
  if (right.form == Form::kHole) return Link(r, l);

  const bool represented = left.origin == Origin::kRepresented ||
                           right.origin == Origin::kRepresented;
  const bool variable = left.variable || right.variable;
  const Type& a = left.type;
  const Type& b = right.type;
  if (a.kind() != b.kind()) {
    // Runtime metadata of a custom opaque is literal. A shallow opaque
    // placeholder may still be a real optional.
    const bool literal = (a.IsOpaque() && left.form == Form::kAtomic) ||
                         (b.IsOpaque() && right.form == Form::kAtomic);
    if (!represented && (!variable || literal)) return false;
    if (CanWidenRepresentedType(b, a)) return Link(r, l);
    if ((variable || !b.IsWrapper() || !a.IsNull()) &&
        CanWidenRepresentedType(a, b))
      return Link(l, r);
    return false;
  }
  if (left.form == Form::kKind) return Link(l, r);
  if (right.form == Form::kKind) return Link(r, l);
  if (a.IsOpaque() &&
      (left.form == Form::kAtomic) != (right.form == Form::kAtomic)) {
    const Id known = left.form == Form::kAtomic ? l : r;
    const Id pattern = known == l ? r : l;
    // Only a represented constraint may inspect metadata. A nominal
    // optional_type cannot supply an actual Optional payload.
    if (nodes_[pattern].origin != Origin::kRepresented ||
        nodes_[pattern].type.IsOptional())
      return false;
    const Type metadata = nodes_[known].type;
    const Id expanded = Represented(metadata, NewScope());
    // A previous binding retains its widening semantics when expanded.
    nodes_[expanded].variable = nodes_[known].variable;
    return Match(pattern, expanded) && Link(known, expanded);
  }
  if (left.form == Form::kAtomic || right.form == Form::kAtomic) {
    return FunctionTypesEqualAtRuntime(a, b) && Link(l, r);
  }
  if (a.IsType() && nodes_[expected].type.IsTypeParam()) {
    // Joining two type values for an already-bound A is different from
    // matching a literal type(...) declaration. The join may refine open
    // children or lose just the payload when those children conflict.
    const Id child =
        JoinTypeValues(left.children.front(), right.children.front());
    if (Occurs(l, child)) return false;
    return Link(l, Add(TypeType(), Form::kTerm, Origin::kRepresented, {child}));
  }
  if (a.IsType() && !FunctionTypeContains(a, TypeKind::kTypeParam) &&
      !FunctionTypeContains(b, TypeKind::kTypeParam))
    return Link(l, r);
  if ((a.IsStruct() || a.IsOpaque()) && a.name() != b.name()) return false;
  const auto count = left.children.size();
  if (count != right.children.size()) return false;
  for (size_t k = 0; k < count; ++k) {
    // Recursion can add nodes for an opaque observation.
    const Id x = nodes_[l].children[k], y = nodes_[r].children[k];
    if (variable) {
      nodes_[Root(x)].variable = nodes_[Root(y)].variable = true;
    }
    if (!Match(x, y)) return false;
  }
  return Link(l, r);
}

bool FunctionTypeConstraints::Complete(Id first, Id second, bool bound) {
  const Id l = Root(first), r = Root(second);
  if (l == r) return true;
  const auto& a = nodes_[l];
  const auto& b = nodes_[r];
  // One signature may observe list(dyn) where the peer has a fixed
  // element. The latter still constrains its other occurrences.
  if (a.form == Form::kDynamic || b.form == Form::kDynamic) return true;
  if (a.form == Form::kHole) return Link(l, r);
  if (b.form == Form::kHole) return Link(r, l);

  bound |= a.variable || b.variable;
  if (a.type.kind() != b.type.kind()) {
    const bool represented =
        a.origin == Origin::kRepresented || b.origin == Origin::kRepresented;
    if (!represented &&
        (!bound || (a.type.IsOpaque() && a.form == Form::kAtomic) ||
         (b.type.IsOpaque() && b.form == Form::kAtomic)))
      return false;
    // Keep the wider binding for later occurrences of the same hole.
    // Null can widen to duration or timestamp, but never to both.
    if (CanWidenRepresentedType(a.type, b.type)) return Link(l, r);
    if (CanWidenRepresentedType(b.type, a.type)) return Link(r, l);
    return false;
  }
  if (a.form == Form::kKind || b.form == Form::kKind || a.type.IsType())
    return true;
  if (a.form == Form::kAtomic || b.form == Form::kAtomic) {
    if (a.type.IsOpaque() && a.form != b.form) {
      const Id known = a.form == Form::kAtomic ? l : r;
      const Id pattern = known == l ? r : l;
      if (nodes_[pattern].origin != Origin::kRepresented ||
          nodes_[pattern].type.IsOptional())
        return false;
      const Type metadata = nodes_[known].type;
      return Complete(pattern, Represented(metadata, NewScope()), bound);
    }
    return FunctionTypesEqualAtRuntime(a.type, b.type);
  }
  if ((a.type.IsStruct() || a.type.IsOpaque()) &&
      a.type.name() != b.type.name())
    return false;
  const size_t count = a.children.size();
  if (count != b.children.size()) return false;
  // Do not link the two parents. They can have different degrees of
  // precision, or one can be a subtree of the other after a partial join.
  for (size_t i = 0; i < count; ++i) {
    if (!Complete(nodes_[l].children[i], nodes_[r].children[i], bound))
      return false;
  }
  return true;
}

// Joins construct new parents only for changed subtrees. Keep free variables
// as references, so a later child can refine an earlier result in the same
// map or another type(...) in the same opaque value.
std::optional<Id> FunctionTypeConstraints::Join(Id left, Id right,
                                                std::vector<Id>& changes) {
  const Id l = Root(left), r = Root(right);
  if (l == r) return l;
  const auto& x = nodes_[l];
  const auto& y = nodes_[r];
  if (x.form == Form::kHole || y.form == Form::kHole) {
    const Id var = x.form == Form::kHole ? l : r;
    const Id value = var == l ? r : l;
    if (!nodes_[value].children.empty() && Occurs(var, value))
      return std::nullopt;
    changes.push_back(var);
    nodes_[var].parent = value;
    return value;
  }
  if (x.form == Form::kDynamic) return l;
  if (y.form == Form::kDynamic) return r;
  const Type a = x.type, b = y.type;
  if (CanWidenRepresentedType(a, b)) return r;
  if (CanWidenRepresentedType(b, a)) return l;
  if (a.kind() != b.kind()) return std::nullopt;
  if (x.form == Form::kKind) return r;
  if (y.form == Form::kKind) return l;
  if (a.IsType()) {
    Id child = JoinBoundary(x.children.front(), y.children.front(), changes);
    if (child == nodes_[l].children.front()) return l;
    return Add(a, Form::kTerm, Origin::kRepresented, {child});
  }
  if ((a.IsStruct() || a.IsOpaque()) && a.name() != b.name())
    return std::nullopt;
  const size_t count = x.children.size();
  if (count != y.children.size()) return std::nullopt;
  if (!count) return l;
  std::vector<Id> children;
  children.reserve(count);
  for (size_t k = 0; k < count; ++k) {
    auto child = Join(nodes_[l].children[k], nodes_[r].children[k], changes);
    if (!child) return std::nullopt;
    children.push_back(*child);
  }
  if (children == nodes_[l].children) return l;
  return Add(a, Form::kTerm, Origin::kRepresented, std::move(children));
}

Id FunctionTypeConstraints::JoinBoundary(Id left, Id right,
                                         std::vector<Id>& changes) {
  if (nodes_[Root(left)].form == Form::kDynamic) return left;
  if (nodes_[Root(right)].form == Form::kDynamic) return right;
  const size_t mark = changes.size();
  if (auto result = Join(left, right, changes)) return *result;
  // Incompatible children decay to dyn at the nearest type(...) boundary.
  // Undo only the tentative substitutions made below that boundary.
  while (changes.size() > mark) {
    Id var = changes.back();
    changes.pop_back();
    nodes_[var].parent = var;
  }
  return Add(DynType(), Form::kDynamic, Origin::kRepresented);
}

Id FunctionTypeConstraints::ObserveType(std::optional<Id> previous,
                                        const Type& type,
                                        std::optional<size_t> scope) {
  if (previous && nodes_[Root(*previous)].form == Form::kDynamic)
    return *previous;
  const size_t mark = nodes_.size();
  // Closed inputs have no variable references and need no separate scope.
  const Id term = Represented(type, scope.value_or(0));
  if (!previous) return term;
  std::vector<Id> changes;
  const Id joined = JoinBoundary(*previous, term, changes);
  // A homogeneous collection can contain arbitrarily many elements.
  // Reclaim the scratch terms when the result kept no link to them.
  if (!scope && changes.empty() && joined < mark) nodes_.resize(mark);
  return joined;
}

Id FunctionTypeConstraints::JoinTypeValues(Id left, Id right) {
  std::vector<Id> changes;
  return JoinBoundary(left, right, changes);
}

namespace {
bool MatchSignatures(FunctionTypeConstraints& state,
                     const std::vector<Id>& left,
                     const std::vector<Id>& right) {
  for (size_t i = 0; i < left.size(); ++i) {
    if (!state.Match(left[i], right[i])) return false;
  }
  return true;
}
}  // namespace

bool FunctionTypesMatchPreflight(absl::Span<const Type> implementation,
                                 absl::Span<const Type> query) {
  if (implementation.size() != query.size()) return false;
  FunctionTypeConstraints state;
  const auto declared = state.Shallow(implementation, true);
  const auto shallow = state.Shallow(query, false);
  return MatchSignatures(state, declared, shallow);
}

bool FunctionTypesMatchPreflight(absl::Span<const Type> registration,
                                 absl::Span<const Type> implementation,
                                 absl::Span<const Type> query) {
  if (registration.size() != query.size() ||
      implementation.size() != query.size())
    return false;
  FunctionTypeConstraints state;
  const auto registered = state.Shallow(registration, true);
  const auto implemented = state.Shallow(implementation, true);
  for (size_t i = 0; i < query.size(); ++i) {
    if (!state.Complete(registered[i], implemented[i])) return false;
  }
  // A shallow list/map query has no element evidence. Sharing that
  // query between the two signatures would invent an equation between
  // their already-validated (possibly widened) children.
  return FunctionTypesMatchPreflight(registration, query) &&
         FunctionTypesMatchPreflight(implementation, query);
}

}  // namespace cel::common_internal
