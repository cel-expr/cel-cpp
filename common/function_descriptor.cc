// Copyright 2023 Google LLC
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

#include "common/function_descriptor.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "absl/functional/overload.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "common/ast.h"
#include "common/function_type_constraints.h"
#include "common/kind.h"
#include "common/type.h"

namespace cel {

namespace common_internal {
namespace {

enum class TypeComparison { kDescriptor, kRuntime };

int CompareFunctionTypesImpl(const Type& lhs, const Type& rhs,
                             TypeComparison comparison) {
  if (lhs.kind() != rhs.kind()) {
    return lhs.kind() < rhs.kind() ? -1 : 1;
  }
  // Compare the enclosing metadata independently of any constraints on T.
  if (comparison == TypeComparison::kRuntime && lhs.IsType()) {
    return 0;
  }
  // Empty legacy types must be handled before inspecting names or parameters.
  bool lhs_present = true;
  bool rhs_present = true;
  if (lhs.IsStruct()) {
    lhs_present = static_cast<bool>(lhs.GetStruct());
    rhs_present = static_cast<bool>(rhs.GetStruct());
  } else if (lhs.IsOpaque()) {
    lhs_present = static_cast<bool>(lhs.GetOpaque());
    rhs_present = static_cast<bool>(rhs.GetOpaque());
  } else if (lhs.IsFunction()) {
    lhs_present = static_cast<bool>(lhs.GetFunction());
    rhs_present = static_cast<bool>(rhs.GetFunction());
  } else if (lhs.IsEnum()) {
    lhs_present = static_cast<bool>(lhs.GetEnum());
    rhs_present = static_cast<bool>(rhs.GetEnum());
  }
  if (lhs_present != rhs_present) {
    return lhs_present ? 1 : -1;
  }
  if (!lhs_present) {
    return 0;
  }
  if (lhs.IsStruct() || lhs.IsOpaque() || lhs.IsEnum() || lhs.IsTypeParam()) {
    if (int result = lhs.name().compare(rhs.name()); result != 0) {
      return result;
    }
  }
  if (lhs.IsList() || lhs.IsMap() || lhs.IsOpaque() || lhs.IsFunction() ||
      lhs.IsType()) {
    const auto lhs_parameters = lhs.GetParameters();
    const auto rhs_parameters = rhs.GetParameters();
    for (size_t i = 0;
         i < std::min(lhs_parameters.size(), rhs_parameters.size()); ++i) {
      if (int result = CompareFunctionTypesImpl(lhs_parameters[i],
                                                rhs_parameters[i], comparison);
          result != 0) {
        return result;
      }
    }
    if (lhs_parameters.size() != rhs_parameters.size()) {
      return lhs_parameters.size() < rhs_parameters.size() ? -1 : 1;
    }
  }
  return 0;
}

// Structural registration historically binds parameters even inside opaque
// metadata. A runtime value instead carries literal metadata. Additional
// collisions of repeated value parameters must respect both contracts.
struct SignatureProfile {
  bool literal_parameter = false;
  bool wrapper = false;

  void Inspect(absl::Span<const Type> signature) {
    for (const auto& t : signature) InspectChildren(t, false);
  }

  // Repeated value parameters have one binding across list elements,
  // map values and Optional payloads, regardless of their enclosing types.
  // Keep whole arguments and map keys distinct for structural compatibility.
  static bool HasRepetition(absl::Span<const Type> signature) {
    Occurrences seen;
    for (size_t i = 0; i < signature.size(); ++i) {
      if (seen.Visit(signature[i], i, seen.arguments)) return true;
    }
    return false;
  }

 private:
  struct Occurrences {
    using FirstArgument = absl::flat_hash_map<absl::string_view, size_t>;
    FirstArgument arguments, values, keys;

    bool Visit(const Type& t, size_t index, FirstArgument& role) {
      if (t.IsTypeParam()) {
        return role.try_emplace(t.GetTypeParam().name(), index).first->second !=
               index;
      }
      // Only real value containers introduce occurrences. Ordinary opaque
      // metadata and the payload of a type value have separate rules.
      if (t.IsList()) return Visit(t.GetList().GetElement(), index, values);
      if (t.IsMap()) {
        return Visit(t.GetMap().GetKey(), index, keys) ||
               Visit(t.GetMap().GetValue(), index, values);
      }
      return t.IsOpaque() && t.GetOpaque() && t.IsOptional() &&
             Visit(t.GetOptional().GetParameter(), index, values);
    }
  };

  void InspectChildren(const Type& t, bool metadata) {
    // The type described by a TypeValue is never an ordinary payload.
    if (t.IsType()) return;
    if (t.IsTypeParam() && metadata) literal_parameter = true;
    if (t.IsWrapper() && !metadata) wrapper = true;
    if (t.IsOpaque() && t.GetOpaque()) {
      metadata |= !t.IsOptional();
    } else if (!t.IsMap() && !t.IsList() &&
               !(t.IsFunction() && t.GetFunction())) {
      return;
    }
    for (const auto& child : t.GetParameters())
      InspectChildren(child, metadata);
  }
};

class SignatureIntersection final : private FunctionTypeGraph {
 public:
  static bool LegacyMatch(absl::Span<const Type> lhs,
                          absl::Span<const Type> rhs,
                          bool require_scoped_bindings) {
    SignatureIntersection lookup(Mode::kLookup);
    lookup.legacy_aliases_ = !require_scoped_bindings;
    return lookup.Solve(lhs, rhs, {});
  }

  static bool Overlap(absl::Span<const Type> lhs, absl::Span<const Type> rhs,
                      absl::Span<const Type> additional = {}) {
    SignatureProfile profile;
    for (const auto signature : {lhs, rhs, additional})
      profile.Inspect(signature);
    if (!profile.literal_parameter)
      return SignatureIntersection(Mode::kRegistration)
          .Solve(lhs, rhs, additional);
    // Keep historical structural collisions. A literal spelling must
    // never supply nullable evidence to a different argument.
    if (SignatureIntersection(Mode::kStructural).Solve(lhs, rhs, additional))
      return true;
    // Repeated value parameters can still agree at a populated value when
    // structural unification captured a name from metadata. An unboxed
    // primitive cannot satisfy a fixed wrapper kind at runtime.
    return !profile.wrapper &&
           (SignatureProfile::HasRepetition(lhs) ||
            SignatureProfile::HasRepetition(rhs) ||
            SignatureProfile::HasRepetition(additional)) &&
           SignatureIntersection(Mode::kLiteral).Solve(lhs, rhs, additional);
  }

 private:
  enum class Mode { kLookup, kRegistration, kStructural, kLiteral };
  explicit SignatureIntersection(Mode mode) : mode_(mode) {}

  bool Solve(absl::Span<const Type> lhs, absl::Span<const Type> rhs,
             absl::Span<const Type> additional) {
    generic_ =
        HasVariables(lhs) || HasVariables(rhs) || HasVariables(additional);
    const size_t l = NewScope(), r = NewScope(), third = NewScope();
    // Earlier contradictions cannot be repaired by a later type(A).
    for (size_t i = 0; i < lhs.size(); ++i) {
      const Id left = Build(lhs[i], l);
      const Id right = Build(rhs[i], r);
      if (!Intersect(left, right)) return false;
      if (!additional.empty() && !Intersect(left, Build(additional[i], third)))
        return false;
    }
    return true;
  }

  static bool HasVariables(absl::Span<const Type> types) {
    return std::any_of(types.begin(), types.end(), [](const Type& type) {
      return FunctionTypeContains(type, TypeKind::kTypeParam);
    });
  }

  // An unobserved component in a signature is free to refine. A real
  // type(dyn) supplied in a collection is instead a possible binding.
  Id Build(const Type& type, size_t scope, Origin origin = Origin::kOrdinary,
           bool collection = false) {
    const bool represented = origin == Origin::kRepresented;
    if (mode_ == Mode::kLiteral && origin == Origin::kMetadata &&
        !FunctionTypeContains(type, TypeKind::kType)) {
      return Add(type, Form::kAtomic, origin);
    }
    if (type.IsTypeParam()) {
      const Id id = Variable(type, scope);
      if (origin != Origin::kOrdinary) nodes_[Root(id)].origin = origin;
      return id;
    }
    if (type.IsDyn() || type.IsAny() || type.IsError()) {
      return Add(type,
                 represented && !type.IsError() ? Form::kDynamic : Form::kHole,
                 origin);
    }
    if (type.IsType()) {
      // Erasure is local to each concrete type(...) declaration. The
      // enclosing type can still have free parameters in other positions.
      if (!FunctionTypeContains(type, TypeKind::kTypeParam))
        return Add(type, Form::kKind, origin);
      Id payload = Build(RepresentedType(type), scope, Origin::kRepresented);
      if (collection) {
        // [type(1), type('s')] has element type type(dyn). This witness
        // exists even for a nonempty collection of concrete values.
        payload = Release(payload,
                          Add(DynType(), Form::kDynamic, Origin::kRepresented));
      }
      return Add(type, Form::kTerm, origin, {payload});
    }
    if (represented && type.IsEnum())
      return Add(IntType(), Form::kTerm, origin);
    if ((!represented && (type.IsFunction() || type.IsEnum())) ||
        (type.IsFunction() && !type.GetFunction()) ||
        (type.IsStruct() && !type.GetStruct()) ||
        (type.IsOpaque() && !type.GetOpaque()))
      return Add(type, Form::kKind, origin);
    std::vector<Id> children;
    if (type.IsList() || type.IsMap() || type.IsOpaque() || type.IsFunction()) {
      const bool metadata =
          type.IsOpaque() && !type.IsOptional() && !represented;
      const bool repeated = collection || (origin == Origin::kOrdinary &&
                                           (type.IsList() || type.IsMap()));
      for (const Type& child : type.GetParameters()) {
        children.push_back(Build(
            child, scope, metadata ? Origin::kMetadata : origin, repeated));
      }
    }
    return Add(type, Form::kTerm, origin, std::move(children));
  }

  // A standalone kind-only provider historically erased the entire
  // binding, including aliases from the implementation. Otherwise release
  // only this occurrence's own variables and keep the peer equations.
  Id Release(Id id, Id dynamic) {
    if (legacy_aliases_) {
      BindDynamic(id, dynamic);
      return id;
    }
    if (nodes_[id].type.IsTypeParam()) {
      for (auto& scope : scopes_) {
        auto pos = scope.find(nodes_[id].type.GetTypeParam().name());
        if (pos != scope.end() && pos->second == id) {
          pos->second = dynamic;
          break;
        }
      }
    } else {
      for (Id child : nodes_[id].children) Release(child, dynamic);
    }
    return dynamic;
  }

  bool IntersectTypes(Id l, Id r) {
    const bool left = nodes_[l].form != Form::kKind;
    const bool right = nodes_[r].form != Form::kKind;
    // A free represented parameter can be instantiated to dyn when
    // neither signature requires a particular payload shape.
    const bool free_left =
        left && nodes_[nodes_[l].children[0]].type.IsTypeParam();
    const bool free_right =
        right && nodes_[nodes_[r].children[0]].type.IsTypeParam();
    if ((free_left || !left) && (free_right || !right) && (left || right)) {
      const Id dyn = Add(DynType(), Form::kDynamic, Origin::kRepresented);
      if (left) Release(nodes_[l].children[0], dyn);
      if (right) Release(nodes_[r].children[0], dyn);
      return true;
    }
    // Only the payloads constrain each other. Linking the enclosing
    // nodes can introduce an artificial cycle when A itself denotes a type.
    return !left || !right ||
           Intersect(nodes_[l].children[0], nodes_[r].children[0]);
  }

  bool Capture(Id hole, Id other) {
    // A in f(A,A) can join two distinct type values to type(dyn).
    // Capturing an entire type value must not equate its payload with
    // the payload of another occurrence of A.
    if (nodes_[other].type.IsType()) {
      return Link(hole, Add(TypeType(), Form::kKind, nodes_[other].origin));
    }
    // A value parameter captures the enclosing opaque metadata. Payloads
    // of type values inside it have their own scope and are erased here.
    if (mode_ != Mode::kLookup && nodes_[other].type.IsOpaque() &&
        nodes_[other].type.GetOpaque() && !nodes_[other].type.IsOptional() &&
        nodes_[other].origin == Origin::kOrdinary &&
        FunctionTypeContains(nodes_[other].type, TypeKind::kType)) {
      return Link(hole, Add(nodes_[other].type, Form::kAtomic));
    }
    if (nodes_[hole].origin == Origin::kRepresented &&
        nodes_[other].origin == Origin::kRepresented) {
      // Matching a free parameter against a nullable declaration does
      // not force that declaration's non-null shape. Keep the null
      // alternative without binding its children.
      const Type t = nodes_[other].type;
      if (t.IsNull() || AdmitsNull(t)) {
        return Link(hole, Add(t.IsWrapper() ? t : Type(NullType()),
                              Form::kNullable, Origin::kRepresented));
      }
    }
    if (Link(hole, other)) return true;
    if (mode_ == Mode::kLookup) return false;
    // A repeated variable may take null at an Optional occurrence. A
    // represented container can likewise choose a nullable element without
    // assigning its payload. A rigid list cycle still has no finite solution.
    if (nodes_[other].type.IsOptional() && nodes_[hole].variable)
      return Link(hole, Add(NullType(), Form::kTerm));
    if (nodes_[other].origin == Origin::kRepresented &&
        CutNullableCycle(hole, other))
      return Link(hole, other);
    return false;
  }

  bool CutNullableCycle(Id hole, Id term) {
    for (size_t i = 0; i < nodes_[term].children.size(); ++i) {
      const Id child = Root(nodes_[term].children[i]);
      if (!Occurs(hole, child)) continue;
      if (nodes_[child].origin == Origin::kRepresented &&
          AdmitsNull(nodes_[child].type)) {
        const Id replacement =
            Add(NullType(), Form::kTerm, Origin::kRepresented);
        nodes_[term].children[i] = replacement;
      } else if (child == hole || !CutNullableCycle(hole, child)) {
        return false;
      }
    }
    return true;
  }

  bool RefineNullable(Id choice, Id other) {
    const Type& bound = nodes_[choice].type;
    const Type& required = nodes_[other].type;
    if (nodes_[other].form == Form::kNullable || required.IsNull()) return true;
    if (AdmitsNull(required)) {
      if (Link(choice, other)) return true;
      // The nullable branch does not assert a recursive payload.
      return mode_ != Mode::kLookup && required.IsOptional() &&
             nodes_[choice].variable;
    }
    if (bound.IsWrapper() && CanWidenRepresentedType(required, bound)) {
      nodes_[choice].form = Form::kTerm;
      return Link(other, choice);
    }
    return false;
  }

  bool Intersect(Id lhs, Id rhs) {
    const Id l = Root(lhs), r = Root(rhs);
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
    if (left.form == Form::kHole) return Capture(l, r);
    if (right.form == Form::kHole) return Capture(r, l);
    if (left.form == Form::kNullable) return RefineNullable(l, r);
    if (right.form == Form::kNullable) return RefineNullable(r, l);
    const Type& a = left.type;
    const Type& b = right.type;
    if (left.form == Form::kAtomic || right.form == Form::kAtomic) {
      if (a.kind() == b.kind()) return FunctionTypesEqualAtRuntime(a, b);
      if (left.origin == Origin::kMetadata || right.origin == Origin::kMetadata)
        return false;
    }
    const bool represented = left.origin == Origin::kRepresented ||
                             right.origin == Origin::kRepresented;
    const bool metadata =
        left.origin == Origin::kMetadata || right.origin == Origin::kMetadata;
    const bool variable = left.variable || right.variable;
    // Two represented declarations can admit null without admitting one
    // another (e.g. type(Tag<A>) and type(Other<B>)). A null payload
    // makes no bindings in either declaration's children.
    if (left.origin == Origin::kRepresented &&
        right.origin == Origin::kRepresented && AdmitsNull(a) && AdmitsNull(b))
      return true;
    if (a.kind() != b.kind()) {
      if (metadata ||
          (mode_ == Mode::kStructural && (!represented || variable)))
        return false;
      // The common represented input can use a primitive's wrapper and
      // a null payload for the other nullable occurrence.
      if (mode_ != Mode::kLookup && left.origin == Origin::kRepresented &&
          right.origin == Origin::kRepresented && variable &&
          (AdmitsNull(a) || AdmitsNull(b))) {
        const Id primitive = AdmitsNull(a) ? r : l;
        const Type wrapper = nodes_[primitive].type.Wrap();
        if (wrapper.IsWrapper()) {
          nodes_[primitive].type = wrapper;
          return true;
        }
      }
      if (represented && variable && (a.IsNull() || b.IsNull())) {
        // A wrapper can supply both its primitive and null.
        const Id other = a.IsNull() ? r : l;
        const Type wrapped = nodes_[other].type.Wrap();
        if (wrapped.IsWrapper()) {
          nodes_[other].type = wrapped;
          return Link(other == l ? r : l, other);
        }
      }
      if (represented || (generic_ && (a.IsWrapper() || b.IsWrapper())) ||
          (variable && (!a.IsOpaque() || (a.GetOpaque() && a.IsOptional())) &&
           (!b.IsOpaque() || (b.GetOpaque() && b.IsOptional())))) {
        if (CanWidenRepresentedType(b, a)) return Link(r, l);
        if (CanWidenRepresentedType(a, b)) return Link(l, r);
      }
      return false;
    }
    if (a.IsType()) return IntersectTypes(l, r);
    if (left.form == Form::kKind) return Link(l, r);
    if (right.form == Form::kKind) return Link(r, l);
    if ((a.IsStruct() || a.IsOpaque()) && a.name() != b.name()) return false;
    const size_t count = left.children.size();
    if (count != right.children.size()) return false;
    for (size_t k = 0; k < count; ++k) {
      Id x = Root(nodes_[l].children[k]), y = Root(nodes_[r].children[k]);
      if (variable) {
        for (Id child : {x, y}) {
          auto& term = nodes_[child];
          term.variable = true;
          if (represented) {
            term.origin = Origin::kRepresented;
            if (term.type.IsEnum()) term.type = IntType();
          }
        }
      }
      if (!Intersect(x, y)) return false;
    }
    return Link(l, r);
  }

  const Mode mode_;
  bool legacy_aliases_ = false;
  bool generic_ = false;
};

}  // namespace

int CompareFunctionTypes(const Type& lhs, const Type& rhs) {
  return CompareFunctionTypesImpl(lhs, rhs, TypeComparison::kDescriptor);
}

bool FunctionTypesEqualAtRuntime(const Type& lhs, const Type& rhs) {
  return CompareFunctionTypesImpl(lhs, rhs, TypeComparison::kRuntime) == 0;
}

bool FunctionTypeContains(const Type& type, TypeKind kind) {
  if (type.kind() == kind) return true;
  if (type.IsList() || type.IsMap() || type.IsType() ||
      (type.IsOpaque() && type.GetOpaque()) ||
      (type.IsFunction() && type.GetFunction())) {
    for (const Type& parameter : type.GetParameters()) {
      if (FunctionTypeContains(parameter, kind)) return true;
    }
  }
  return false;
}

Type RepresentedType(const Type& type) {
  return type.GetParameters().empty() ? Type(DynType())
                                      : type.GetType().GetType();
}

bool FunctionTypesMatchLegacy(absl::Span<const Type> lhs,
                              absl::Span<const Type> rhs,
                              bool require_scoped_bindings) {
  return lhs.size() == rhs.size() &&
         SignatureIntersection::LegacyMatch(lhs, rhs, require_scoped_bindings);
}

bool FunctionTypesOverlap(absl::Span<const Type> lhs,
                          absl::Span<const Type> rhs) {
  if (lhs.size() != rhs.size()) return false;
  return SignatureIntersection::Overlap(lhs, rhs);
}

bool FunctionTypesOverlap(absl::Span<const Type> lhs,
                          absl::Span<const Type> rhs,
                          absl::Span<const Type> constraint) {
  if (lhs.size() != rhs.size() || lhs.size() != constraint.size()) return false;
  // A variable in the third signature must not make two incompatible
  // concrete signatures overlap (e.g. null, A, struct). The joint pass
  // still checks that one substitution satisfies all three.
  return SignatureIntersection::Overlap(lhs, rhs) &&
         SignatureIntersection::Overlap(lhs, constraint) &&
         SignatureIntersection::Overlap(rhs, constraint) &&
         SignatureIntersection::Overlap(lhs, rhs, constraint);
}

}  // namespace common_internal

namespace {

// Converts a span of Kinds to a vector of Types.
// Uses the implicit Type(Kind) constructor for conversion.
std::vector<Type> KindsToTypes(absl::Span<const Kind> kinds) {
  // Uses implicit Type(Kind) constructor for conversion.
  std::vector<Type> types(kinds.begin(), kinds.end());
  return types;
}

}  // namespace

const std::vector<Kind>& FunctionDescriptor::kinds() const { return kinds_; }

bool FunctionDescriptor::ShapeMatches(bool receiver_style,
                                      absl::Span<const Kind> types) const {
  // Convert Kinds to Types and delegate to the Type-based version.
  return ShapeMatches(receiver_style, KindsToTypes(types));
}

bool FunctionDescriptor::ShapeMatches(bool receiver_style,
                                      absl::Span<const Type> types) const {
  if (this->receiver_style() != receiver_style) {
    return false;
  }

  if (this->types().size() != types.size()) {
    return false;
  }

  return common_internal::FunctionTypesOverlap(this->types(), types);
}

bool FunctionDescriptor::operator==(const FunctionDescriptor& other) const {
  if (name() != other.name() || receiver_style() != other.receiver_style() ||
      types().size() != other.types().size()) {
    return false;
  }
  const auto& lhs_types = types();
  const auto& rhs_types = other.types();
  return std::equal(lhs_types.begin(), lhs_types.end(), rhs_types.begin(),
                    [](const Type& lhs, const Type& rhs) {
                      return common_internal::CompareFunctionTypes(lhs, rhs) ==
                             0;
                    });
}

bool FunctionDescriptor::operator<(const FunctionDescriptor& other) const {
  if (name() < other.name()) {
    return true;
  }
  if (name() != other.name()) {
    return false;
  }
  if (receiver_style() < other.receiver_style()) {
    return true;
  }
  if (receiver_style() != other.receiver_style()) {
    return false;
  }
  return std::lexicographical_compare(
      types().begin(), types().end(), other.types().begin(),
      other.types().end(), [](const Type& lhs, const Type& rhs) {
        return common_internal::CompareFunctionTypes(lhs, rhs) < 0;
      });
}

namespace {

[[nodiscard]]
Kind TypeSpecToKind(const TypeSpec& spec) {
  return std::visit(
      absl::Overload(
          [](UnsetTypeSpec) -> Kind { return Kind::kError; },
          [](const DynTypeSpec& spec) -> Kind { return Kind::kDyn; },
          [](const NullTypeSpec& spec) -> Kind { return Kind::kNull; },
          [](const PrimitiveType& spec) -> Kind {
            switch (spec) {
              case PrimitiveType::kPrimitiveTypeUnspecified:
                return Kind::kError;
              case PrimitiveType::kBool:
                return Kind::kBool;
              case PrimitiveType::kInt64:
                return Kind::kInt;
              case PrimitiveType::kUint64:
                return Kind::kUint;
              case PrimitiveType::kDouble:
                return Kind::kDouble;
              case PrimitiveType::kString:
                return Kind::kString;
              case PrimitiveType::kBytes:
                return Kind::kBytes;
            }
          },
          [](const PrimitiveTypeWrapper& spec) -> Kind {
            switch (spec.type()) {
              case PrimitiveType::kPrimitiveTypeUnspecified:
                return Kind::kError;
              case PrimitiveType::kBool:
                return Kind::kBoolWrapper;
              case PrimitiveType::kInt64:
                return Kind::kIntWrapper;
              case PrimitiveType::kUint64:
                return Kind::kUintWrapper;
              case PrimitiveType::kDouble:
                return Kind::kDoubleWrapper;
              case PrimitiveType::kString:
                return Kind::kStringWrapper;
              case PrimitiveType::kBytes:
                return Kind::kBytesWrapper;
            }
          },
          [](const WellKnownTypeSpec& spec) -> Kind {
            switch (spec) {
              case cel::WellKnownTypeSpec::kWellKnownTypeUnspecified:
                return Kind::kError;
              case cel::WellKnownTypeSpec::kDuration:
                return Kind::kDuration;
              case cel::WellKnownTypeSpec::kTimestamp:
                return Kind::kTimestamp;
              case cel::WellKnownTypeSpec::kAny:
                return Kind::kAny;
            }
          },
          [](const ListTypeSpec& spec) -> Kind { return Kind::kList; },
          [](const MapTypeSpec& spec) -> Kind { return Kind::kMap; },
          [](const FunctionTypeSpec& spec) -> Kind { return Kind::kFunction; },
          [](const MessageTypeSpec& spec) -> Kind { return Kind::kStruct; },
          [](const ParamTypeSpec& spec) -> Kind { return Kind::kTypeParam; },
          [](const std::unique_ptr<TypeSpec>& spec) -> Kind {
            return Kind::kType;
          },
          [](const ErrorTypeSpec& spec) -> Kind { return Kind::kError; },
          [](const AbstractType& spec) -> Kind { return Kind::kOpaque; }),
      spec.type_kind());
}

}  // namespace

std::vector<Kind> FunctionDescriptor::FunctionTypeSpecToArgumentKinds(
    const FunctionTypeSpec& spec) {
  std::vector<Kind> kinds;
  kinds.reserve(spec.arg_types().size());
  for (const auto& arg : spec.arg_types()) {
    kinds.push_back(TypeSpecToKind(arg));
  }
  return kinds;
}

}  // namespace cel
