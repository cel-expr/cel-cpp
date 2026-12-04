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

#include "env/env.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/log/absl_check.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "checker/type_checker_builder.h"
#include "common/ast.h"
#include "common/constant.h"
#include "common/container.h"
#include "common/decl.h"
#include "common/descriptor_pool_type_introspector.h"
#include "common/format_type_name.h"
#include "common/signature.h"
#include "common/type.h"
#include "common/type_introspector.h"
#include "common/type_kind.h"
#include "common/type_spec_resolver.h"
#include "compiler/compiler.h"
#include "compiler/compiler_factory.h"
#include "compiler/standard_library.h"
#include "env/config.h"
#include "env/type_info.h"
#include "internal/status_macros.h"
#include "parser/macro.h"
#include "google/protobuf/arena.h"

namespace cel {
namespace {

bool ShouldIncludeMacro(const Config::StandardLibraryConfig& config,
                        absl::string_view macro) {
  if (config.disable_macros) {
    return false;
  }
  if (config.excluded_macros.contains(macro)) {
    return false;
  }
  if (!config.included_macros.empty() &&
      !config.included_macros.contains(macro)) {
    return false;
  }
  return true;
}

bool ShouldIncludeFunction(const Config::StandardLibraryConfig& config,
                           absl::string_view function,
                           const OverloadDecl& overload) {
  if (config.excluded_functions.empty() && config.included_functions.empty()) {
    return true;
  }

  if (!config.excluded_functions.empty()) {
    if (config.excluded_functions.contains(std::make_pair(
            std::string(function), std::string(overload.id()))) ||
        config.excluded_functions.contains(
            std::make_pair(std::string(function), ""))) {
      return false;
    }
    absl::StatusOr<std::string> signature =
        MakeOverloadSignature(function, overload.args(), overload.member());
    if (signature.ok() && config.excluded_functions.contains(std::make_pair(
                              std::string(function), *std::move(signature)))) {
      return false;
    }
  }

  if (!config.included_functions.empty()) {
    if (config.included_functions.contains(std::make_pair(
            std::string(function), std::string(overload.id()))) ||
        config.included_functions.contains(
            std::make_pair(std::string(function), ""))) {
      return true;
    }
    // Ok to call MakeOverloadSignature() again, because in practice either
    // included or excluded functions may be specified, but not both.
    absl::StatusOr<std::string> signature =
        MakeOverloadSignature(function, overload.args(), overload.member());
    if (signature.ok() && config.included_functions.contains(std::make_pair(
                              std::string(function), *std::move(signature)))) {
      return true;
    }
    return false;
  }

  return true;  // Never reached
}

absl::StatusOr<CompilerLibrarySubset> MakeStdlibSubset(
    const Config::StandardLibraryConfig& standard_library_config) {
  CompilerLibrarySubset subset;
  subset.library_id = "stdlib";
  // Capturing by reference is safe. The returned CompilerLibrarySubset's
  // callbacks are only used during CompilerBuilder::Build() to configure
  // contributed functions and macros. They are not retained by the constructed
  // Compiler instance. The referenced config outlives the Build() call.
  subset.should_include_macro = [&standard_library_config](const Macro& macro) {
    return ShouldIncludeMacro(standard_library_config, macro.function());
  };
  subset.should_include_overload = [&standard_library_config](
                                       absl::string_view function,
                                       const OverloadDecl& overload) {
    return ShouldIncludeFunction(standard_library_config, function, overload);
  };
  return subset;
}

// Returns whether `type` is an instance of `pattern`, i.e. whether it is equal
// to `pattern` with its type parameters substituted by arbitrary types.
bool MatchesTypePattern(const Type& pattern, const Type& type) {
  if (pattern.IsTypeParam()) {
    return true;
  }
  if (pattern.kind() != type.kind()) {
    return false;
  }
  switch (pattern.kind()) {
    case TypeKind::kList:
    case TypeKind::kMap:
    case TypeKind::kOpaque:
    case TypeKind::kType: {
      if (pattern.name() != type.name()) {
        return false;
      }
      const auto pattern_params = pattern.GetParameters();
      const auto params = type.GetParameters();
      if (pattern_params.size() != params.size()) {
        return false;
      }
      for (size_t i = 0; i < params.size(); ++i) {
        if (!MatchesTypePattern(pattern_params[i], params[i])) {
          return false;
        }
      }
      return true;
    }
    default:
      return pattern == type;
  }
}

// Validates the type parameters of the types referenced by `type_spec` against
// the registered types (e.g. protobuf or custom types).
//
// `ConvertTypeSpecToType` is intentionally lenient with type parameters because
// it is also used at evaluation time, where type parameterization is erased.
// Type declarations in the config are held to a stricter standard: a use of a
// registered opaque type must provide exactly the declared number of type
// parameters, and each parameter must match the corresponding declared
// parameter, unless the latter is a type parameter (e.g. given `foo.Baz<~K,
// string>`, `foo.Baz<int, string>` and `foo.Baz<~T, string>` are valid while
// `foo.Baz`, `foo.Baz<int>` and `foo.Baz<int, bytes>` are not).
//
// Names that do not resolve to a registered type are accepted as undeclared
// opaque types with any type parameters.
absl::Status ValidateTypeSpecParameters(
    const TypeSpec& type_spec,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors,
    google::protobuf::Arena* absl_nonnull arena) {
  if (type_spec.has_list_type()) {
    return ValidateTypeSpecParameters(type_spec.list_type().elem_type(),
                                      type_introspectors, arena);
  }
  if (type_spec.has_map_type()) {
    CEL_RETURN_IF_ERROR(ValidateTypeSpecParameters(
        type_spec.map_type().key_type(), type_introspectors, arena));
    return ValidateTypeSpecParameters(type_spec.map_type().value_type(),
                                      type_introspectors, arena);
  }
  if (type_spec.has_function()) {
    CEL_RETURN_IF_ERROR(ValidateTypeSpecParameters(
        type_spec.function().result_type(), type_introspectors, arena));
    for (const TypeSpec& arg_type : type_spec.function().arg_types()) {
      CEL_RETURN_IF_ERROR(
          ValidateTypeSpecParameters(arg_type, type_introspectors, arena));
    }
    return absl::OkStatus();
  }
  if (type_spec.has_type()) {
    return ValidateTypeSpecParameters(type_spec.type(), type_introspectors,
                                      arena);
  }
  if (!type_spec.has_abstract_type()) {
    return absl::OkStatus();
  }

  const std::string& name = type_spec.abstract_type().name();
  const std::vector<TypeSpec>& param_specs =
      type_spec.abstract_type().parameter_types();
  for (const TypeSpec& param_spec : param_specs) {
    CEL_RETURN_IF_ERROR(
        ValidateTypeSpecParameters(param_spec, type_introspectors, arena));
  }
  CEL_ASSIGN_OR_RETURN(std::optional<Type> registered_type,
                       ResolveNamedType(name, type_introspectors));
  if (!registered_type.has_value() || !registered_type->IsOpaque()) {
    // Undeclared names and non-opaque types are handled by
    // `ConvertTypeSpecToType`.
    return absl::OkStatus();
  }
  const auto declared_params = registered_type->GetParameters();
  if (declared_params.empty()) {
    if (!param_specs.empty()) {
      return absl::InvalidArgumentError(
          absl::StrCat("Type '", name, "' cannot have type parameters"));
    }
    return absl::OkStatus();
  }
  if (param_specs.size() != declared_params.size()) {
    return absl::InvalidArgumentError(
        absl::StrCat("Type '", name, "' expects ", declared_params.size(),
                     " type parameter(s), got ", param_specs.size()));
  }
  for (size_t i = 0; i < param_specs.size(); ++i) {
    if (declared_params[i].IsTypeParam()) {
      continue;
    }
    CEL_ASSIGN_OR_RETURN(
        Type param,
        ConvertTypeSpecToType(param_specs[i], type_introspectors, arena));
    if (!MatchesTypePattern(declared_params[i], param)) {
      return absl::InvalidArgumentError(
          absl::StrCat("Type '", name, "' expects type parameter ", i + 1,
                       " to be '", FormatTypeName(declared_params[i]),
                       "', got '", FormatTypeName(param), "'"));
    }
  }
  return absl::OkStatus();
}

// Resolves a type from the config against `type_introspectors`.
absl::StatusOr<Type> ResolveTypeInfo(
    const Config::TypeInfo& type_info,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors,
    google::protobuf::Arena* absl_nonnull arena) {
  CEL_ASSIGN_OR_RETURN(TypeSpec type_spec, TypeInfoToTypeSpec(type_info));
  CEL_RETURN_IF_ERROR(
      ValidateTypeSpecParameters(type_spec, type_introspectors, arena));
  return ConvertTypeSpecToType(type_spec, type_introspectors, arena);
}

// Returns `status` with its message prefixed by `context`, so that errors
// identify the config declaration they originate from.
absl::Status AddErrorContext(const absl::Status& status,
                             absl::string_view context) {
  return absl::Status(status.code(),
                      absl::StrCat(context, ": ", status.message()));
}

// Like `ResolveTypeInfo`, but prefixes errors with `context`.
absl::StatusOr<Type> ResolveTypeInfoWithContext(
    const Config::TypeInfo& type_info,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors,
    google::protobuf::Arena* absl_nonnull arena, absl::string_view context) {
  absl::StatusOr<Type> type =
      ResolveTypeInfo(type_info, type_introspectors, arena);
  if (!type.ok()) {
    return AddErrorContext(type.status(), context);
  }
  return type;
}

absl::StatusOr<FunctionDecl> FunctionConfigToFunctionDecl(
    const Config::FunctionConfig& function_config,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors,
    google::protobuf::Arena* absl_nonnull arena) {
  FunctionDecl function_decl;
  function_decl.set_name(function_config.name);
  for (const Config::FunctionOverloadConfig& overload_config :
       function_config.overload_configs) {
    OverloadDecl overload_decl;
    overload_decl.set_id(overload_config.overload_id);
    overload_decl.set_member(overload_config.is_member_function);
    const std::string overload_context =
        absl::StrCat("function '", function_config.name, "' overload '",
                     overload_config.overload_id, "'");
    for (size_t i = 0; i < overload_config.parameters.size(); ++i) {
      CEL_ASSIGN_OR_RETURN(
          Type parameter_type,
          ResolveTypeInfoWithContext(
              overload_config.parameters[i], type_introspectors, arena,
              absl::StrCat(overload_context, " parameter ", i + 1)));
      overload_decl.mutable_args().push_back(parameter_type);
    }
    CEL_ASSIGN_OR_RETURN(Type return_type,
                         ResolveTypeInfoWithContext(
                             overload_config.return_type, type_introspectors,
                             arena, absl::StrCat(overload_context, " result")));
    overload_decl.set_result(return_type);
    CEL_RETURN_IF_ERROR(function_decl.AddOverload(overload_decl));
  }
  return function_decl;
}

}  // namespace

Env::Env() {
  compiler_options_.parser_options.enable_quoted_identifiers = true;
  compiler_options_.adapt_parser_errors = true;
}

void Env::AddTypeIntrospector(
    absl_nonnull std::shared_ptr<const TypeIntrospector> type_introspector) {
  ABSL_DCHECK(type_introspector != nullptr);
  type_introspectors_.push_back(std::move(type_introspector));
}

absl::StatusOr<std::unique_ptr<CompilerBuilder>> Env::NewCompilerBuilder()
    const {
  CEL_ASSIGN_OR_RETURN(
      std::unique_ptr<CompilerBuilder> compiler_builder,
      cel::NewCompilerBuilder(descriptor_pool_, compiler_options_));
  cel::TypeCheckerBuilder& checker_builder =
      compiler_builder->GetCheckerBuilder();

  ExpressionContainer container;
  CEL_RETURN_IF_ERROR(
      container.SetContainer(config_.GetContainerConfig().name));
  for (const auto& abbr : config_.GetContainerConfig().abbreviations) {
    CEL_RETURN_IF_ERROR(container.AddAbbreviation(abbr));
  }

  if (!config_.GetContextType().empty()) {
    CEL_RETURN_IF_ERROR(
        checker_builder.AddContextDeclaration(config_.GetContextType()));
  }
  for (const auto& alias : config_.GetContainerConfig().aliases) {
    CEL_RETURN_IF_ERROR(container.AddAlias(alias.alias, alias.qualified_name));
  }
  checker_builder.SetExpressionContainer(std::move(container));

  if (!config_.GetStandardLibraryConfig().disable) {
    CEL_RETURN_IF_ERROR(
        compiler_builder->AddLibrary(StandardCompilerLibrary()));
    CEL_ASSIGN_OR_RETURN(CompilerLibrarySubset standard_library_subset,
                         MakeStdlibSubset(config_.GetStandardLibraryConfig()));
    CEL_RETURN_IF_ERROR(
        compiler_builder->AddLibrarySubset(std::move(standard_library_subset)));
  }
  for (const Config::ExtensionConfig& extension_config :
       config_.GetExtensionConfigs()) {
    CEL_ASSIGN_OR_RETURN(CompilerLibrary library,
                         extension_registry_.GetCompilerLibrary(
                             extension_config.name, extension_config.version));
    CEL_RETURN_IF_ERROR(compiler_builder->AddLibrary(std::move(library)));
  }

  google::protobuf::Arena* arena = checker_builder.arena();

  // Variable and function types are resolved against the protobuf types first
  // and then against the custom type introspectors in registration order.
  // Names that are not found are treated as opaque types.
  DescriptorPoolTypeIntrospector proto_type_introspector(
      checker_builder.descriptor_pool());
  std::vector<const TypeIntrospector* absl_nonnull> type_introspectors;
  type_introspectors.reserve(1 + type_introspectors_.size());
  type_introspectors.push_back(&proto_type_introspector);
  for (const std::shared_ptr<const TypeIntrospector>& custom_introspector :
       type_introspectors_) {
    type_introspectors.push_back(custom_introspector.get());
  }

  for (const Config::VariableConfig& variable_config :
       config_.GetVariableConfigs()) {
    VariableDecl variable_decl;
    variable_decl.set_name(variable_config.name);
    CEL_ASSIGN_OR_RETURN(
        Type type, ResolveTypeInfoWithContext(
                       variable_config.type_info, type_introspectors, arena,
                       absl::StrCat("variable '", variable_config.name, "'")));
    variable_decl.set_type(type);
    if (variable_config.value.has_value()) {
      variable_decl.set_value(variable_config.value);
    }
    CEL_RETURN_IF_ERROR(checker_builder.AddVariable(variable_decl));
  }

  for (const Config::FunctionConfig& function_config :
       config_.GetFunctionConfigs()) {
    CEL_ASSIGN_OR_RETURN(FunctionDecl function_decl,
                         FunctionConfigToFunctionDecl(
                             function_config, type_introspectors, arena));
    CEL_RETURN_IF_ERROR(checker_builder.AddFunction(function_decl));
  }

  // Register the custom type introspectors with the type checker in
  // registration order so their types are available in expressions (e.g. as
  // type literals) and remain alive for the lifetime of the built type
  // checker.
  for (const std::shared_ptr<const TypeIntrospector>& custom_introspector :
       type_introspectors_) {
    checker_builder.AddTypeProvider(custom_introspector);
  }

  return compiler_builder;
}

absl::StatusOr<std::unique_ptr<Compiler>> Env::NewCompiler() const {
  CEL_ASSIGN_OR_RETURN(std::unique_ptr<CompilerBuilder> compiler_builder,
                       NewCompilerBuilder());
  return compiler_builder->Build();
}
}  // namespace cel
