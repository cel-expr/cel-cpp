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

#ifndef THIRD_PARTY_CEL_CPP_CHECKER_INTERNAL_TYPE_VALIDATION_H_
#define THIRD_PARTY_CEL_CPP_CHECKER_INTERNAL_TYPE_VALIDATION_H_

#include "absl/status/status.h"
#include "common/type.h"

namespace cel::checker_internal {

// Validates a type used in a declaration (e.g. of a variable, a function
// overload or a custom type).
//
// Returns an error if `type` is nested deeper than `depth_limit`, if
// `check_type_param_name` is true and a type parameter name is not a valid
// identifier, if `type` contains an empty message, struct, enum, or opaque
// type, or if `type` contains a function type.
//
// The validation walks `type` as a tree, so callers must bound the expanded
// size of types that share nested type handles.
absl::Status ValidateTypeForDeclaration(const Type& type,
                                        bool check_type_param_name,
                                        int depth_limit);

}  // namespace cel::checker_internal

#endif  // THIRD_PARTY_CEL_CPP_CHECKER_INTERNAL_TYPE_VALIDATION_H_
