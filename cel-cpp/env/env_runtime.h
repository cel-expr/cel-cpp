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

#ifndef THIRD_PARTY_CEL_CPP_ENV_ENV_RUNTIME_H_
#define THIRD_PARTY_CEL_CPP_ENV_ENV_RUNTIME_H_

#include <memory>
#include <utility>

#include "absl/functional/any_invocable.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/env/config.h"
#include "cel-cpp/env/internal/runtime_ext_registry.h"
#include "cel-cpp/runtime/runtime.h"
#include "cel-cpp/runtime/runtime_builder.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "google/protobuf/descriptor.h"

namespace cel {

// EnvRuntime class establishes the environment for creating CEL runtimes.
//
// It is used to configure runtime options, extension functions, and other
// customizable CEL runtime features.
//
// EnvRuntime is separate from Env to avoid a dependency on the compiler for
// binaries that only use the runtime.
//
// Even though EnvRuntime is separate from Env, the Config and DescriptorPool
// passed to EnvRuntime are expected to be the same as those passed to Env for
// compilation.  This ensures consistency between compilation and runtime.
class EnvRuntime {
 public:
  // Registers a function registration callback for an extension. The callback
  // is invoked when a runtime is created, if the corresponding functions are
  // enabled in the runtime config.
  void RegisterExtensionFunctions(
      absl::string_view name, absl::string_view alias, int version,
      absl::AnyInvocable<absl::Status(RuntimeBuilder&, const RuntimeOptions&)
                             const>
          function_registration_callback);

  void SetDescriptorPool(
      std::shared_ptr<const google::protobuf::DescriptorPool> descriptor_pool) {
    descriptor_pool_ = std::move(descriptor_pool);
  }

  void SetConfig(const Config& config) { config_ = config; }

  RuntimeOptions& mutable_runtime_options() { return runtime_options_; }

  // Creates a runtime builder configured according to the config.
  //
  // Types declared in the config (`Config::GetTypeConfigs()`) are registered
  // with the runtime type registry so that they can be referenced by name in
  // expressions, e.g. `type(x) == foo.Bar`, and qualified type identifiers are
  // enabled. Type parameters are not tracked during evaluation, so declared
  // types are registered as type-erased opaque types without type parameters:
  // an abstract type `foo.Baz<K, V>` is registered as `foo.Baz`. Accordingly,
  // `cel::OpaqueValue`s of declared types should report the erased type (e.g.
  // `foo.Baz`) as their runtime type for such comparisons to hold.
  //
  // Unlike `Env`, `EnvRuntime` does not support custom type introspectors,
  // because the runtime type registry only accepts concrete types. Custom
  // types (e.g. those provided to `Env::AddTypeIntrospector`) must be
  // registered with the `type_registry()` of the returned builder, and
  // referencing them by qualified name requires
  // `RuntimeOptions::enable_qualified_type_identifiers`.
  absl::StatusOr<RuntimeBuilder> CreateRuntimeBuilder() const;
  absl::StatusOr<RuntimeBuilder> CreateRuntimeBuilder(
      const RuntimeOptions& options) const;

  // Shortcut for CreateRuntimeBuilder() followed by Build().
  absl::StatusOr<std::unique_ptr<Runtime>> NewRuntime() const;
  absl::StatusOr<std::unique_ptr<Runtime>> NewRuntime(
      const RuntimeOptions& options) const;

 private:
  cel::env_internal::RuntimeExtensionRegistry& GetRuntimeExtensionRegistry() {
    return extension_registry_;
  }

  friend void RegisterStandardExtensions(EnvRuntime& env_runtime);

  cel::env_internal::RuntimeExtensionRegistry extension_registry_;
  std::shared_ptr<const google::protobuf::DescriptorPool> descriptor_pool_;
  Config config_;
  RuntimeOptions runtime_options_;
};

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_ENV_ENV_RUNTIME_H_
