// Copyright 2025 Google LLC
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

#ifndef THIRD_PARTY_CEL_CPP_EXTENSIONS_COMPREHENSIONS_V2_H_
#define THIRD_PARTY_CEL_CPP_EXTENSIONS_COMPREHENSIONS_V2_H_

#include "absl/status/status.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/extensions/comprehensions_v2_functions.h"  // IWYU pragma: export
#include "cel-cpp/parser/macro_registry.h"
#include "cel-cpp/parser/options.h"

namespace cel::extensions {

// Registers the macros defined by the comprehension v2 extension.
absl::Status RegisterComprehensionsV2Macros(MacroRegistry& registry,
                                            const ParserOptions& options);

// Declarations for the comprehensions v2 extension library.
CompilerLibrary ComprehensionsV2CompilerLibrary();

// Declarations for the comprehensions v2 extension library.
CheckerLibrary ComprehensionsV2CheckerLibrary();

}  // namespace cel::extensions

#endif  // THIRD_PARTY_CEL_CPP_EXTENSIONS_COMPREHENSIONS_V2_H_
