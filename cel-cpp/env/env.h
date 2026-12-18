// Copyright 2026 Google LLC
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

#ifndef THIRD_PARTY_CEL_CPP_ENV_ENV_H_
#define THIRD_PARTY_CEL_CPP_ENV_ENV_H_

#include <sys/types.h>

#include <memory>
#include <utility>
#include <vector>

#include "absl/base/attributes.h"
#include "absl/base/nullability.h"
#include "absl/functional/any_invocable.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "cel-cpp/common/type_introspector.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/env/config.h"
#include "cel-cpp/env/internal/ext_registry.h"
#include "google/protobuf/descriptor.h"

namespace cel {

// Env class establishes the environment for compiling CEL expressions.
//
// It is used to configure compiler options, extension functions, and other
// customizable CEL features.
class Env {
 public:
  Env();

  // Registers a `CompilerLibrary` with the environment. Note that the library
  // does not automatically get added to a `Compiler`. `NewCompiler` relies
  // on `Config` to determine which libraries to load.
  void RegisterCompilerLibrary(
      absl::string_view name, absl::string_view alias, int version,
      absl::AnyInvocable<CompilerLibrary() const> library_factory) {
    extension_registry_.RegisterCompilerLibrary(name, alias, version,
                                                std::move(library_factory));
  }

  void SetDescriptorPool(
      std::shared_ptr<const google::protobuf::DescriptorPool> descriptor_pool) {
    descriptor_pool_ = std::move(descriptor_pool);
  }

  const google::protobuf::DescriptorPool* GetDescriptorPool() const {
    return descriptor_pool_.get();
  }

  // Adds a type introspector used to resolve custom types both in the config
  // (variable and function declarations) and in expressions compiled by the
  // resulting type checker (e.g. as type literals). Type names are resolved in
  // order against well-known types and the descriptor pool first, then against
  // the added type introspectors in registration order, and finally against
  // types declared in the config; protobuf types therefore cannot be shadowed
  // by custom type introspectors or the config, earlier introspectors take
  // precedence over later ones, and custom type introspectors take precedence
  // over config declarations (though config declarations that conflict with
  // earlier tiers fail validation). Remaining names that are not found fall
  // back to opaque types during config resolution; when
  // `CheckerOptions::enable_opaque_type_validation` is enabled, they are
  // rejected when building the compiler unless declared via
  // `Config::AddTypeConfig` or provided by a library.
  //
  // Type references in the config are validated against opaque types returned
  // by the registered type introspectors: registered opaque type parameters
  // must be type parameters (`TypeKind::kTypeParam`; concrete or composite
  // declared parameters are rejected), uses must provide the declared number
  // of type parameters, and repeated type parameters (e.g.
  // `foo.Pair<~T, ~T>`) must be bound consistently. Violations are reported by
  // `NewCompilerBuilder` and `NewCompiler`.
  //
  // Accepts either a `std::shared_ptr<const TypeIntrospector>` or a
  // `std::unique_ptr` to a `TypeIntrospector` (via implicit conversion to
  // `std::shared_ptr`). `type_introspector` must be non-null and thread-safe:
  // it is shared with every compiler built from this `Env` and with the type
  // checkers those compilers build, which may use it concurrently.
  //
  // Note: added type introspectors only affect compilation. Unlike types
  // declared in `Config` (which `CreateRuntimeBuilder` registers
  // automatically), custom types supplied only via `AddTypeIntrospector` are
  // not registered on `RuntimeBuilder::type_registry()` for evaluation;
  // register them on the `RuntimeBuilder` if expressions depend on runtime type
  // identity (e.g. `type(x) == custom.Type`).
  void AddTypeIntrospector(
      absl_nonnull std::shared_ptr<const TypeIntrospector> type_introspector);

  absl::Span<const std::shared_ptr<const TypeIntrospector>>
  GetTypeIntrospectors() const ABSL_ATTRIBUTE_LIFETIME_BOUND {
    return type_introspectors_;
  }

  void SetConfig(const Config& config) { config_ = config; }

  CompilerOptions& GetCompilerOptions() { return compiler_options_; }

  // Builds a `CompilerBuilder` configured from the `Config`, descriptor pool,
  // type introspectors, and compiler options on this `Env`.
  //
  // Declared types in `Config` are validated for name collisions before
  // registration. Returns an InvalidArgument error if a declared type name:
  //   - matches an existing type (built-in, well-known, protobuf, or custom
  //     `TypeIntrospector`) or enum constant;
  //   - matches a declared variable (including fields of `context_type`) or has
  //     a namespace prefix that matches one;
  //   - has a leading segment matching a container alias or abbreviation; or
  //   - is ambiguous within the configured container (or any enclosing
  //     container prefix): either `<prefix>.<name>` matches an existing or
  //     declared type, enum constant, or variable (including namespace prefixes
  //     of `<name>` under `<prefix>`, but not `<prefix>` itself or its
  //     parents), or `<name>` is under `<prefix>.` and its unqualified suffix
  //     (or a namespace prefix thereof) matches one.
  absl::StatusOr<std::unique_ptr<CompilerBuilder>> NewCompilerBuilder() const;

  // Shortcut for NewCompilerBuilder() followed by Build().
  absl::StatusOr<std::unique_ptr<Compiler>> NewCompiler() const;

 private:
  cel::env_internal::ExtensionRegistry extension_registry_;
  std::shared_ptr<const google::protobuf::DescriptorPool> descriptor_pool_;
  std::vector<std::shared_ptr<const TypeIntrospector>> type_introspectors_;
  CompilerOptions compiler_options_;
  Config config_;
};

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_ENV_ENV_H_
