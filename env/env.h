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
#include "common/type_introspector.h"
#include "compiler/compiler.h"
#include "env/config.h"
#include "env/internal/ext_registry.h"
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
  // resulting type checker (e.g. as type literals). Type names are resolved
  // against the well-known types and the descriptor pool first, and then
  // against the added type introspectors in registration order; protobuf types
  // therefore cannot be shadowed by custom type introspectors, and earlier
  // introspectors take precedence over later ones. Names that are not found are
  // treated as opaque types.
  //
  // Type references in the config are validated against opaque types returned
  // by the registered type introspectors: a use of such a type must provide
  // exactly the declared number of type parameters, and each parameter must
  // match the declared one unless the latter is a type parameter (e.g. given
  // `foo.Baz<~K, string>`, `foo.Baz<int, string>` is valid while `foo.Baz`,
  // `foo.Baz<int>` and `foo.Baz<int, bytes>` are not). Violations are reported
  // by `NewCompilerBuilder` and `NewCompiler`.
  //
  // Accepts either a `std::shared_ptr<const TypeIntrospector>` or a
  // `std::unique_ptr` to a `TypeIntrospector` (via implicit conversion to
  // `std::shared_ptr`). `type_introspector` must be non-null and thread-safe:
  // it is shared with every compiler built from this `Env` and with the type
  // checkers those compilers build, which may use it concurrently.
  //
  // Note: added type introspectors only affect compilation. `EnvRuntime` does
  // not yet register custom types for evaluation, so expressions that depend on
  // runtime type identity (e.g. `type(x) == custom.Type`) are not yet
  // supported at evaluation time; runtime support is planned as a follow-up.
  void AddTypeIntrospector(
      absl_nonnull std::shared_ptr<const TypeIntrospector> type_introspector);

  absl::Span<const std::shared_ptr<const TypeIntrospector>>
  GetTypeIntrospectors() const ABSL_ATTRIBUTE_LIFETIME_BOUND {
    return type_introspectors_;
  }

  void SetConfig(const Config& config) { config_ = config; }

  CompilerOptions& GetCompilerOptions() { return compiler_options_; }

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
