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

#include "cel-cpp/env/env_runtime.h"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/functional/any_invocable.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/common/native_type.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/type_introspector.h"
#include "cel-cpp/env/config.h"
#include "cel-cpp/internal/casts.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/runtime/internal/runtime_env.h"
#include "cel-cpp/runtime/internal/runtime_friend_access.h"
#include "cel-cpp/runtime/internal/runtime_impl.h"
#include "cel-cpp/runtime/reference_resolver.h"
#include "cel-cpp/runtime/runtime.h"
#include "cel-cpp/runtime/runtime_builder.h"
#include "cel-cpp/runtime/runtime_builder_factory.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "cel-cpp/runtime/standard_functions.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"

namespace cel {

namespace {

using internal::down_cast;
using runtime_internal::RuntimeFriendAccess;
using runtime_internal::RuntimeImpl;

// Returns true if `full_name` resolves to a well-known or protobuf enum
// constant.
bool HasEnumConstant(absl::string_view full_name,
                     const google::protobuf::DescriptorPool* descriptor_pool) {
  size_t pos = full_name.rfind('.');
  if (pos == absl::string_view::npos) {
    return false;
  }
  absl::string_view enum_name = full_name.substr(0, pos);
  absl::string_view value_name = full_name.substr(pos + 1);
  if (FindWellKnownTypeEnumConstant(enum_name, value_name).has_value()) {
    return true;
  }
  if (descriptor_pool == nullptr) {
    return false;
  }
  const google::protobuf::EnumDescriptor* enum_descriptor =
      descriptor_pool->FindEnumTypeByName(enum_name);
  return enum_descriptor != nullptr &&
         enum_descriptor->FindValueByName(value_name) != nullptr;
}

// Registers the types declared in `config` with the runtime type registry so
// that they can be referenced by name in expressions, e.g. `type(x) ==
// foo.Bar`.
//
// Type parameters are not tracked during evaluation, so declared types are
// registered as type-erased opaque types: an abstract type `foo.Baz<K, V>` is
// registered as `foo.Baz`.
absl::Status RegisterDeclaredTypes(const Config& config,
                                   RuntimeBuilder& runtime_builder) {
  if (config.GetTypeConfigs().empty()) {
    return absl::OkStatus();
  }
  Runtime& runtime = RuntimeFriendAccess::GetMutableRuntime(runtime_builder);
  if (RuntimeFriendAccess::RuntimeTypeId(runtime) !=
      NativeTypeId::For<RuntimeImpl>()) {
    return absl::UnimplementedError(
        "declared types are only supported on the default cel::Runtime "
        "implementation");
  }
  const google::protobuf::DescriptorPool* descriptor_pool = runtime.GetDescriptorPool();
  // `TypeRegistry` references, but does not own, the names and data of the
  // registered types, so they are allocated on an arena owned by the runtime
  // environment, which outlives its type registry.
  auto arena = std::make_shared<google::protobuf::Arena>();
  down_cast<RuntimeImpl*>(&runtime)->environment().KeepAlive(arena);
  for (const Config::TypeConfig& type_config : config.GetTypeConfigs()) {
    absl::string_view type_name = type_config.type_info.name;
    if (descriptor_pool != nullptr &&
        (descriptor_pool->FindMessageTypeByName(type_name) != nullptr ||
         descriptor_pool->FindEnumTypeByName(type_name) != nullptr)) {
      return absl::InvalidArgumentError(absl::StrCat(
          "Declared type '", type_name, "' conflicts with an existing type"));
    }
    if (HasEnumConstant(type_name, descriptor_pool)) {
      return absl::InvalidArgumentError(
          absl::StrCat("Declared type '", type_name,
                       "' conflicts with an existing enum constant"));
    }
    const std::string* name =
        google::protobuf::Arena::Create<std::string>(arena.get(), type_name);
    CEL_RETURN_IF_ERROR(runtime_builder.type_registry().RegisterType(
        OpaqueType(arena.get(), *name, /*parameters=*/{})));
  }
  return absl::OkStatus();
}

}  // namespace

void EnvRuntime::RegisterExtensionFunctions(
    absl::string_view name, absl::string_view alias, int version,
    absl::AnyInvocable<absl::Status(RuntimeBuilder&, const RuntimeOptions&)
                           const>
        function_registration_callback) {
  extension_registry_.AddFunctionRegistration(
      name, alias, version, std::move(function_registration_callback));
}

absl::StatusOr<RuntimeBuilder> EnvRuntime::CreateRuntimeBuilder() const {
  return CreateRuntimeBuilder(runtime_options_);
}

absl::StatusOr<RuntimeBuilder> EnvRuntime::CreateRuntimeBuilder(
    const RuntimeOptions& options) const {
  RuntimeOptions runtime_options = options;
  // Declared types are referenced by their qualified names (e.g. `foo.Bar`),
  // which are only resolved to types if qualified type identifiers are enabled.
  if (!config_.GetTypeConfigs().empty()) {
    runtime_options.enable_qualified_type_identifiers = true;
  }
  const std::vector<Config::ExtensionConfig>& extension_configs =
      config_.GetExtensionConfigs();
  const Config::ExtensionConfig* optional_extension_config = nullptr;
  for (const Config::ExtensionConfig& extension_config : extension_configs) {
    if (extension_config.name == "optional") {
      optional_extension_config = &extension_config;
      runtime_options.enable_qualified_type_identifiers = true;
    } else if (extension_config.name == "network" ||
               extension_config.name == "cel.lib.ext.network") {
      runtime_options.enable_qualified_type_identifiers = true;
    }
  }

  CEL_ASSIGN_OR_RETURN(
      RuntimeBuilder runtime_builder,
      cel::CreateRuntimeBuilder(descriptor_pool_, runtime_options));
  CEL_RETURN_IF_ERROR(EnableReferenceResolver(
      runtime_builder, ReferenceResolverEnabled::kCheckedExpressionOnly));
  CEL_RETURN_IF_ERROR(RegisterDeclaredTypes(config_, runtime_builder));

  if (!config_.GetStandardLibraryConfig().disable) {
    CEL_RETURN_IF_ERROR(RegisterStandardFunctions(
        runtime_builder.function_registry(), runtime_options));
  }

  // Register optional extension functions first, because other extensions
  // depend on it (e.g. regex).
  if (optional_extension_config != nullptr) {
    CEL_RETURN_IF_ERROR(extension_registry_.RegisterExtensionFunctions(
        runtime_builder, runtime_options, optional_extension_config->name,
        optional_extension_config->version));
  }

  for (const Config::ExtensionConfig& extension_config : extension_configs) {
    if (&extension_config == optional_extension_config) {
      continue;
    }
    CEL_RETURN_IF_ERROR(extension_registry_.RegisterExtensionFunctions(
        runtime_builder, runtime_options, extension_config.name,
        extension_config.version));
  }
  return runtime_builder;
}

absl::StatusOr<std::unique_ptr<Runtime>> EnvRuntime::NewRuntime() const {
  return NewRuntime(runtime_options_);
}

absl::StatusOr<std::unique_ptr<Runtime>> EnvRuntime::NewRuntime(
    const RuntimeOptions& options) const {
  CEL_ASSIGN_OR_RETURN(RuntimeBuilder runtime_builder,
                       CreateRuntimeBuilder(options));
  return std::move(runtime_builder).Build();
}

}  // namespace cel
