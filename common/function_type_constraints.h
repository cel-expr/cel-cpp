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

#ifndef THIRD_PARTY_CEL_CPP_COMMON_FUNCTION_TYPE_CONSTRAINTS_H_
#define THIRD_PARTY_CEL_CPP_COMMON_FUNCTION_TYPE_CONSTRAINTS_H_

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "absl/types/span.h"
#include "common/type.h"

namespace cel::common_internal {

// Shared storage for scoped terms. Signature intersection and value matching
// have separate solvers. Neither can change a descriptor's actual types.
class FunctionTypeGraph {
 public:
  using Id = size_t;
  size_t NewScope();

 protected:
  enum class Form {
    kHole,      // Unobserved or freely refinable.
    kNullable,  // A represented variable can use a null witness in overlap.
    kDynamic,   // A represented dyn/any binding.
    kKind,      // A legacy placeholder or an erased type value.
    kAtomic,    // Literal runtime metadata.
    kTerm,
  };
  enum class Origin { kOrdinary, kMetadata, kRepresented };
  struct Node {
    Type type;
    std::vector<Id> children;
    Id parent;
    Form form;
    Origin origin;
    bool variable = false;
  };

  Id Add(Type type, Form form, Origin origin = Origin::kOrdinary,
         std::vector<Id> children = {});
  Id Variable(const Type& type, size_t scope);
  Id Root(Id id) const;
  bool Link(Id from, Id to);
  void BindDynamic(Id term, Id dynamic);
  bool Occurs(Id variable, Id term) const;

  std::vector<absl::flat_hash_map<std::string, Id>> scopes_;
  std::vector<Node> nodes_;
};

// The only state shared by arguments of a single invocation. Variables
// belong to the signature or value which introduced them.
class FunctionTypeConstraints final : public FunctionTypeGraph {
 public:
  Id Unknown();
  Id Atomic(const Type& type);
  Id Structure(const Type& type, std::vector<Id> children);
  Id Runtime(const Type& type, size_t scope);
  Id Represented(const Type& type, size_t scope);

  bool Match(Id expected, Id actual);

  // Reconcile the two independently observed signatures. Only missing
  // evidence needs a common substitution. A dynamic payload is not a hole.
  bool Complete(Id first, Id second, bool bound = false);
  // Joins observations of a single type(...) occurrence. The returned term
  // retains references to variables bound elsewhere in the same value.
  Id ObserveType(std::optional<Id> previous, const Type& type,
                 std::optional<size_t> scope);
  Id JoinTypeValues(Id left, Id right);

  // A shallow query only has kinds. Variables mentioned in type(...) may
  // be widened by the actual type value, so their bindings are deferred.
  std::vector<Id> Shallow(absl::Span<const Type> types, bool declaration);

 private:
  enum class View { kRuntime, kRepresented, kPreflight };
  Id Build(const Type& type, size_t scope, View view);
  void DeferVariables(const Type& type, size_t scope, bool represented);
  std::optional<Id> Join(Id left, Id right, std::vector<Id>& changes);
  Id JoinBoundary(Id left, Id right, std::vector<Id>& changes);
};

// The default checker admits null for these types. A wrapper also admits
// its primitive. Literal runtime opaque metadata does not use this rule.
bool AdmitsNull(const Type& type);

}  // namespace cel::common_internal

#endif  // THIRD_PARTY_CEL_CPP_COMMON_FUNCTION_TYPE_CONSTRAINTS_H_
