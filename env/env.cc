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

#include "absl/base/attributes.h"
#include "absl/base/nullability.h"
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "absl/log/absl_check.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "checker/checker_options.h"
#include "checker/type_checker_builder.h"
#include "checker/type_validation.h"
#include "common/ast.h"
#include "common/constant.h"
#include "common/container.h"
#include "common/decl.h"
#include "common/descriptor_pool_type_introspector.h"
#include "common/format_type_name.h"
#include "common/signature.h"
#include "common/type.h"
#include "common/type_introspector.h"
#include "common/type_spec_resolver.h"
#include "common/types/optional_type.h"
#include "compiler/compiler.h"
#include "compiler/compiler_factory.h"
#include "compiler/standard_library.h"
#include "env/config.h"
#include "env/type_info.h"
#include "internal/status_macros.h"
#include "parser/macro.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"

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

// The maximum number of nodes in a type resolved from the config, e.g.
// `map<string, list<int>>` has 4 nodes. The limit is far above what practical
// declarations need.
constexpr int kMaxTypeNodeCount = 1000;

// Serves the types declared in the environment config.
class DeclaredTypeIntrospector : public TypeIntrospector {
 public:
  // Adds `type`, which must be backed by memory that outlives this object.
  void AddType(const Type& type) {
    types_.insert_or_assign(std::string(type.name()), type);
  }

  bool empty() const { return types_.empty(); }

 private:
  absl::StatusOr<std::optional<Type>> FindTypeImpl(
      absl::string_view name) const override {
    if (auto it = types_.find(name); it != types_.end()) {
      return it->second;
    }
    return std::nullopt;
  }

  absl::flat_hash_map<std::string, Type> types_;
};
// Returns an error if the type described by `type_info` exceeds
// `kMaxTypeNodeCount` nodes or `depth_limit` nesting levels. Uses an explicit
// heap stack to avoid overflowing small fiber stacks on deeply nested types.
absl::Status CheckTypeNodeCountAndDepth(const Config::TypeInfo& type_info,
                                        int depth_limit) {
  if (depth_limit < 1) {
    return absl::InvalidArgumentError(
        absl::StrCat("type nesting limit of ", depth_limit, " exceeded"));
  }
  int count = 1;
  std::vector<std::pair<const Config::TypeInfo*, int>> stack = {
      {&type_info, 1}};
  while (!stack.empty()) {
    auto [current, depth] = stack.back();
    stack.pop_back();
    int implicit_children = 0;
    if (!current->is_type_param) {
      if (current->params.empty() &&
          (current->name == "list" || current->name == "type" ||
           current->name == "google.protobuf.ListValue")) {
        implicit_children = 1;
      } else if (current->params.empty() &&
                 (current->name == "map" ||
                  current->name == "google.protobuf.Struct")) {
        implicit_children = 2;
      } else if (current->params.size() == 1 && current->name == "map") {
        implicit_children = 1;
      }
    }
    if (current->params.empty() && implicit_children == 0) {
      continue;
    }
    if (depth >= depth_limit) {
      return absl::InvalidArgumentError(
          absl::StrCat("type nesting limit of ", depth_limit, " exceeded"));
    }
    const size_t added_nodes =
        current->params.size() + static_cast<size_t>(implicit_children);
    if (added_nodes > static_cast<size_t>(kMaxTypeNodeCount - count)) {
      return absl::InvalidArgumentError(absl::StrCat(
          "type exceeds the maximum of ", kMaxTypeNodeCount, " nodes"));
    }
    count += static_cast<int>(added_nodes);
    for (const Config::TypeInfo& param : current->params) {
      stack.push_back({&param, depth + 1});
    }
  }
  return absl::OkStatus();
}

// Validates the declared and use-site type parameters of a registered opaque
// type, including consistent binding of repeated type parameters. Isolated in
// a non-inlined helper so hash containers and `google::protobuf::Arena` are not
// allocated inside recursive `ValidateTypeSpecParameters` frames.
ABSL_ATTRIBUTE_NOINLINE absl::Status ValidateRegisteredOpaqueTypeParams(
    absl::string_view name, const TypeParameters& declared_params,
    const std::vector<TypeSpec>& param_specs,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors) {
  if (declared_params.empty()) {
    if (!param_specs.empty()) {
      return absl::InvalidArgumentError(
          absl::StrCat("Type '", name, "' cannot have type parameters"));
    }
    return absl::OkStatus();
  }
  for (size_t i = 0; i < declared_params.size(); ++i) {
    if (!declared_params[i].IsTypeParam()) {
      return absl::InvalidArgumentError(absl::StrCat(
          "Type '", name, "' declared type parameter ", i + 1, " ('",
          FormatTypeName(declared_params[i]), "') must be a type parameter"));
    }
  }
  if (param_specs.size() != declared_params.size()) {
    return absl::InvalidArgumentError(
        absl::StrCat("Type '", name, "' expects ", declared_params.size(),
                     " type parameter(s), got ", param_specs.size()));
  }
  if (declared_params.size() <= 1) {
    return absl::OkStatus();
  }
  if (declared_params.size() == 2 &&
      declared_params[0].name() != declared_params[1].name()) {
    return absl::OkStatus();
  }
  // Map each declared type parameter name to its first occurrence index;
  // lazily resolve and cache its `Type` only if the parameter repeats.
  absl::flat_hash_map<absl::string_view, size_t> first_occurrence;
  std::optional<google::protobuf::Arena> temp_arena;
  absl::flat_hash_map<absl::string_view, Type> bound_types;
  for (size_t i = 0; i < declared_params.size(); ++i) {
    absl::string_view param_name = declared_params[i].name();
    auto [it, inserted] = first_occurrence.emplace(param_name, i);
    if (inserted) {
      continue;
    }
    if (!temp_arena.has_value()) {
      temp_arena.emplace();
    }
    auto [bound_it, bound_inserted] = bound_types.try_emplace(param_name);
    if (bound_inserted) {
      CEL_ASSIGN_OR_RETURN(
          bound_it->second,
          ConvertTypeSpecToType(param_specs[it->second], type_introspectors,
                                &*temp_arena));
    }
    CEL_ASSIGN_OR_RETURN(
        Type param, ConvertTypeSpecToType(param_specs[i], type_introspectors,
                                          &*temp_arena));
    if (bound_it->second != param) {
      return absl::InvalidArgumentError(
          absl::StrCat("Type '", name, "' expects type parameter ", i + 1,
                       " to be '", FormatTypeName(bound_it->second), "', got '",
                       FormatTypeName(param), "'"));
    }
  }
  return absl::OkStatus();
}

// Validates the type parameters of the types referenced by `type_spec` against
// the registered types (e.g. protobuf, custom or declared types).
//
// `ConvertTypeSpecToType` is intentionally lenient with type parameters because
// it is also used at evaluation time, where type parameterization is erased.
// Type declarations in the config are held to a stricter standard: all declared
// parameters of a registered opaque type must be type parameters
// (`TypeKind::kTypeParam`), a use of such a type must provide exactly the
// declared number of type parameters, and repeated type parameters must be
// bound consistently (e.g. given `foo.Pair<~T, ~T>`, `foo.Pair<int, int>` is
// valid while `foo.Pair<int, bytes>` is not).
//
// Names that do not resolve to a registered type are accepted as undeclared
// opaque types with any type parameters.
absl::Status ValidateTypeSpecParameters(
    const TypeSpec& type_spec,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors) {
  if (type_spec.has_list_type()) {
    return ValidateTypeSpecParameters(type_spec.list_type().elem_type(),
                                      type_introspectors);
  }
  if (type_spec.has_map_type()) {
    CEL_RETURN_IF_ERROR(ValidateTypeSpecParameters(
        type_spec.map_type().key_type(), type_introspectors));
    return ValidateTypeSpecParameters(type_spec.map_type().value_type(),
                                      type_introspectors);
  }
  if (type_spec.has_function()) {
    CEL_RETURN_IF_ERROR(ValidateTypeSpecParameters(
        type_spec.function().result_type(), type_introspectors));
    for (const TypeSpec& arg_type : type_spec.function().arg_types()) {
      CEL_RETURN_IF_ERROR(
          ValidateTypeSpecParameters(arg_type, type_introspectors));
    }
    return absl::OkStatus();
  }
  if (type_spec.has_type()) {
    return ValidateTypeSpecParameters(type_spec.type(), type_introspectors);
  }
  if (!type_spec.has_abstract_type()) {
    return absl::OkStatus();
  }

  const std::string& name = type_spec.abstract_type().name();
  const std::vector<TypeSpec>& param_specs =
      type_spec.abstract_type().parameter_types();
  for (const TypeSpec& param_spec : param_specs) {
    CEL_RETURN_IF_ERROR(
        ValidateTypeSpecParameters(param_spec, type_introspectors));
  }
  CEL_ASSIGN_OR_RETURN(std::optional<Type> registered_type,
                       ResolveNamedType(name, type_introspectors));
  if (!registered_type.has_value() || !registered_type->IsOpaque()) {
    // Undeclared names and non-opaque types are handled by
    // `ConvertTypeSpecToType`.
    return absl::OkStatus();
  }
  return ValidateRegisteredOpaqueTypeParams(
      name, registered_type->GetParameters(), param_specs, type_introspectors);
}

// Resolves a type from the config against `type_introspectors`, rejecting
// types that exceed `kMaxTypeNodeCount` nodes or `max_type_decl_nesting`
// nesting levels before recursive resolution.
absl::StatusOr<Type> ResolveTypeInfo(
    const Config::TypeInfo& type_info,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors,
    int max_type_decl_nesting, google::protobuf::Arena* absl_nonnull arena) {
  CEL_RETURN_IF_ERROR(
      CheckTypeNodeCountAndDepth(type_info, max_type_decl_nesting));
  CEL_ASSIGN_OR_RETURN(TypeSpec type_spec, TypeInfoToTypeSpec(type_info));
  CEL_RETURN_IF_ERROR(
      ValidateTypeSpecParameters(type_spec, type_introspectors));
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
    int max_type_decl_nesting, google::protobuf::Arena* absl_nonnull arena,
    absl::string_view context) {
  absl::StatusOr<Type> type = ResolveTypeInfo(type_info, type_introspectors,
                                              max_type_decl_nesting, arena);
  if (!type.ok()) {
    return AddErrorContext(type.status(), context);
  }
  return type;
}

// Returns the container that encloses `container`, e.g. `foo` for `foo.bar`,
// or an empty string for a top-level container.
absl::string_view ParentContainer(absl::string_view container) {
  size_t pos = container.rfind('.');
  return pos == absl::string_view::npos ? absl::string_view()
                                        : container.substr(0, pos);
}

// Returns true if `full_name` resolves to a well-known, protobuf, or custom
// enum constant.
absl::StatusOr<bool> HasEnumConstant(
    absl::string_view full_name,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors) {
  absl::string_view enum_name = ParentContainer(full_name);
  if (enum_name.empty()) {
    return false;
  }
  absl::string_view value_name = full_name.substr(enum_name.size() + 1);
  if (FindWellKnownTypeEnumConstant(enum_name, value_name).has_value()) {
    return true;
  }
  for (const TypeIntrospector* absl_nonnull introspector : type_introspectors) {
    ABSL_DCHECK(introspector != nullptr);
    CEL_ASSIGN_OR_RETURN(std::optional<TypeIntrospector::EnumConstant> constant,
                         introspector->FindEnumConstant(enum_name, value_name));
    if (constant.has_value()) {
      return true;
    }
  }
  return false;
}

// Returns an error if `candidate` or any of its namespace prefixes longer than
// `min_prefix_length` matches a variable in `variable_names`. When `container`
// is non-empty, reports an ambiguity error within that container; otherwise
// reports a direct conflict.
absl::Status CheckVariableNameConflict(
    absl::string_view candidate,
    const absl::flat_hash_set<absl::string_view>& variable_names,
    absl::string_view declared_type_name, absl::string_view container,
    size_t min_prefix_length = 0) {
  for (absl::string_view var_name = candidate;
       var_name.size() > min_prefix_length;
       var_name = ParentContainer(var_name)) {
    if (variable_names.contains(var_name)) {
      if (container.empty()) {
        return absl::InvalidArgumentError(
            absl::StrCat("Declared type '", declared_type_name,
                         "' conflicts with variable '", var_name, "'"));
      }
      return absl::InvalidArgumentError(
          absl::StrCat("Declared type '", declared_type_name,
                       "' is ambiguous with variable '", var_name,
                       "' in container '", container, "'"));
    }
  }
  return absl::OkStatus();
}

// Returns an error if `candidate` (either the container-qualified form or the
// unqualified form inside `container`) is ambiguous with an existing type,
// enum constant, declared type, or variable (including namespace prefixes
// longer than `min_var_prefix_length`).
absl::Status CheckContainerCandidateConflict(
    absl::string_view candidate, absl::string_view declared_type_name,
    absl::string_view container,
    const absl::flat_hash_set<absl::string_view>& declared_type_names,
    const absl::flat_hash_set<absl::string_view>& variable_names,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors,
    size_t min_var_prefix_length = 0) {
  CEL_ASSIGN_OR_RETURN(std::optional<Type> existing_type,
                       ResolveNamedType(candidate, type_introspectors));
  if (existing_type.has_value() || candidate == OptionalType::kName ||
      declared_type_names.contains(candidate)) {
    return absl::InvalidArgumentError(absl::StrCat(
        "Declared type '", declared_type_name, "' is ambiguous with type '",
        candidate, "' in container '", container, "'"));
  }
  CEL_ASSIGN_OR_RETURN(bool is_enum_constant,
                       HasEnumConstant(candidate, type_introspectors));
  if (is_enum_constant) {
    return absl::InvalidArgumentError(
        absl::StrCat("Declared type '", declared_type_name,
                     "' is ambiguous with enum constant '", candidate,
                     "' in container '", container, "'"));
  }
  return CheckVariableNameConflict(candidate, variable_names,
                                   declared_type_name, container,
                                   min_var_prefix_length);
}

// Returns an error if the name of a type declared in `config` conflicts with
// an existing type or enum constant in `type_introspectors` (including
// well-known types/constants, protobufs, or custom types/constants), with a
// variable declared in `config` (including fields of `context_type` or a
// variable shadowing a namespace prefix), with a container abbreviation or
// alias, or if the name is ambiguous within the configured container (or one of
// its parents).
absl::Status CheckDeclaredTypeNameConflicts(
    const Config& config, const ExpressionContainer& expression_container,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors,
    const google::protobuf::DescriptorPool* descriptor_pool, bool use_json_field_names) {
  if (config.GetTypeConfigs().empty()) {
    return absl::OkStatus();
  }
  // Built-in and well-known type names are rejected by
  // `Config::AddTypeConfig`.
  absl::flat_hash_set<absl::string_view> declared_type_names;
  for (const Config::TypeConfig& type_config : config.GetTypeConfigs()) {
    declared_type_names.insert(type_config.type_info.name);
  }
  absl::flat_hash_set<absl::string_view> variable_names;
  for (const Config::VariableConfig& variable_config :
       config.GetVariableConfigs()) {
    variable_names.insert(variable_config.name);
  }
  if (!config.GetContextType().empty() && descriptor_pool != nullptr) {
    if (const google::protobuf::Descriptor* context_desc =
            descriptor_pool->FindMessageTypeByName(config.GetContextType());
        context_desc != nullptr) {
      for (int i = 0; i < context_desc->field_count(); ++i) {
        const google::protobuf::FieldDescriptor* field = context_desc->field(i);
        absl::string_view field_name =
            use_json_field_names && !field->json_name().empty()
                ? absl::string_view(field->json_name())
                : absl::string_view(field->name());
        variable_names.insert(field_name);
      }
    }
  }
  absl::string_view container = expression_container.container();

  for (const Config::TypeConfig& type_config : config.GetTypeConfigs()) {
    absl::string_view name = type_config.type_info.name;
    CEL_ASSIGN_OR_RETURN(std::optional<Type> existing_type,
                         ResolveNamedType(name, type_introspectors));
    if (existing_type.has_value()) {
      return absl::InvalidArgumentError(absl::StrCat(
          "Declared type '", name, "' conflicts with an existing type"));
    }
    CEL_ASSIGN_OR_RETURN(bool is_enum_constant,
                         HasEnumConstant(name, type_introspectors));
    if (is_enum_constant) {
      return absl::InvalidArgumentError(
          absl::StrCat("Declared type '", name,
                       "' conflicts with an existing enum constant"));
    }
    CEL_RETURN_IF_ERROR(CheckVariableNameConflict(
        name, variable_names, name, /*container=*/absl::string_view()));
    absl::string_view first_segment = name.substr(0, name.find('.'));
    if (absl::string_view resolved_alias =
            expression_container.FindAlias(first_segment);
        !resolved_alias.empty() && resolved_alias != first_segment) {
      return absl::InvalidArgumentError(
          absl::StrCat("Declared type '", name,
                       "' is ambiguous with container abbreviation or alias "
                       "for '",
                       resolved_alias, "'"));
    }
    for (absl::string_view prefix = container; !prefix.empty();
         prefix = ParentContainer(prefix)) {
      std::string qualified_name = absl::StrCat(prefix, ".", name);
      // Only check variable prefixes that extend beyond `prefix`: a variable
      // matching `prefix` or one of its parents (e.g. variable `a` when
      // container is `a.b` and declared type is `c.D`) cannot be matched when
      // resolving `c.D` in container `a.b`.
      CEL_RETURN_IF_ERROR(CheckContainerCandidateConflict(
          qualified_name, name, container, declared_type_names, variable_names,
          type_introspectors, /*min_var_prefix_length=*/prefix.size()));
      if (name.size() > prefix.size() + 1 &&
          name.substr(0, prefix.size()) == prefix &&
          name[prefix.size()] == '.') {
        absl::string_view unqualified = name.substr(prefix.size() + 1);
        CEL_RETURN_IF_ERROR(CheckContainerCandidateConflict(
            unqualified, name, container, declared_type_names, variable_names,
            type_introspectors));
      }
    }
  }
  return absl::OkStatus();
}

// Creates a `cel::Type` for each type declared in `config`, allocated on
// `arena`.
//
// Type parameterization only applies to type checking: at evaluation time type
// parameters are erased, so type literals such as `foo.Baz` in expressions
// refer to the erased type and remain valid, while type declarations in the
// config must provide valid type parameters (see `ValidateTypeSpecParameters`).
absl::StatusOr<std::unique_ptr<DeclaredTypeIntrospector>> ResolveDeclaredTypes(
    const Config& config,
    absl::Span<const TypeIntrospector* absl_nonnull const> base_introspectors,
    const CheckerOptions& checker_options, google::protobuf::Arena* absl_nonnull arena) {
  auto declared_types = std::make_unique<DeclaredTypeIntrospector>();
  for (const Config::TypeConfig& type_config : config.GetTypeConfigs()) {
    const std::string& name = type_config.type_info.name;
    const std::string context = absl::StrCat("declared type '", name, "'");
    if (absl::Status status = CheckTypeNodeCountAndDepth(
            type_config.type_info, checker_options.max_type_decl_nesting);
        !status.ok()) {
      return AddErrorContext(status, context);
    }
    // `Config::AddTypeConfig` ensures that all type parameters of declared
    // types are type parameters (e.g. `~T`), so they do not reference other
    // types.
    std::vector<Type> params;
    params.reserve(type_config.type_info.params.size());
    for (const Config::TypeInfo& param : type_config.type_info.params) {
      CEL_ASSIGN_OR_RETURN(
          Type param_type,
          ResolveTypeInfoWithContext(param, base_introspectors,
                                     checker_options.max_type_decl_nesting,
                                     arena, context));
      params.push_back(std::move(param_type));
    }
    auto* allocated_name = google::protobuf::Arena::Create<std::string>(arena, name);
    Type declared_type = OpaqueType(arena, *allocated_name, params);
    if (absl::Status status = ValidateTypeForDeclaration(
            declared_type,
            checker_options.enable_type_parameter_name_validation,
            checker_options.max_type_decl_nesting);
        !status.ok()) {
      return AddErrorContext(status, context);
    }
    declared_types->AddType(declared_type);
  }
  return declared_types;
}

absl::StatusOr<FunctionDecl> FunctionConfigToFunctionDecl(
    const Config::FunctionConfig& function_config,
    absl::Span<const TypeIntrospector* absl_nonnull const> type_introspectors,
    int max_type_decl_nesting, google::protobuf::Arena* absl_nonnull arena) {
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
              overload_config.parameters[i], type_introspectors,
              max_type_decl_nesting, arena,
              absl::StrCat(overload_context, " parameter ", i + 1)));
      overload_decl.mutable_args().push_back(parameter_type);
    }
    CEL_ASSIGN_OR_RETURN(Type return_type,
                         ResolveTypeInfoWithContext(
                             overload_config.return_type, type_introspectors,
                             max_type_decl_nesting, arena,
                             absl::StrCat(overload_context, " result")));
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

  // Variable and function types are resolved against the protobuf types first,
  // then against the custom type introspectors in registration order, and
  // finally against the types declared in the config. Names that are not found
  // are treated as opaque types.
  DescriptorPoolTypeIntrospector proto_type_introspector(
      checker_builder.descriptor_pool());
  std::vector<const TypeIntrospector* absl_nonnull> type_introspectors;
  type_introspectors.reserve(2 + type_introspectors_.size());
  type_introspectors.push_back(&proto_type_introspector);
  for (const std::shared_ptr<const TypeIntrospector>& custom_introspector :
       type_introspectors_) {
    type_introspectors.push_back(custom_introspector.get());
  }
  CEL_RETURN_IF_ERROR(CheckDeclaredTypeNameConflicts(
      config_, container, type_introspectors, checker_builder.descriptor_pool(),
      checker_builder.options().use_json_field_names));
  checker_builder.SetExpressionContainer(std::move(container));
  CEL_ASSIGN_OR_RETURN(
      std::unique_ptr<DeclaredTypeIntrospector> declared_type_introspector,
      ResolveDeclaredTypes(config_, type_introspectors,
                           checker_builder.options(), arena));
  if (!declared_type_introspector->empty()) {
    type_introspectors.push_back(declared_type_introspector.get());
  }

  for (const Config::VariableConfig& variable_config :
       config_.GetVariableConfigs()) {
    VariableDecl variable_decl;
    variable_decl.set_name(variable_config.name);
    CEL_ASSIGN_OR_RETURN(
        Type type, ResolveTypeInfoWithContext(
                       variable_config.type_info, type_introspectors,
                       checker_builder.options().max_type_decl_nesting, arena,
                       absl::StrCat("variable '", variable_config.name, "'")));
    variable_decl.set_type(type);
    if (variable_config.value.has_value()) {
      variable_decl.set_value(variable_config.value);
    }
    CEL_RETURN_IF_ERROR(checker_builder.AddVariable(variable_decl));
  }

  for (const Config::FunctionConfig& function_config :
       config_.GetFunctionConfigs()) {
    CEL_ASSIGN_OR_RETURN(
        FunctionDecl function_decl,
        FunctionConfigToFunctionDecl(
            function_config, type_introspectors,
            checker_builder.options().max_type_decl_nesting, arena));
    CEL_RETURN_IF_ERROR(checker_builder.AddFunction(function_decl));
  }

  // Register the custom type introspectors (in registration order) and
  // declared types with the type checker so their types are available in
  // expressions (e.g. as type literals) and remain alive for the lifetime of
  // the built type checker. Declared types are allocated on the checker
  // builder's arena, which is transferred to the type checker on Build().
  for (const std::shared_ptr<const TypeIntrospector>& custom_introspector :
       type_introspectors_) {
    checker_builder.AddTypeProvider(custom_introspector);
  }
  if (!declared_type_introspector->empty()) {
    checker_builder.AddTypeProvider(std::move(declared_type_introspector));
  }

  return compiler_builder;
}

absl::StatusOr<std::unique_ptr<Compiler>> Env::NewCompiler() const {
  CEL_ASSIGN_OR_RETURN(std::unique_ptr<CompilerBuilder> compiler_builder,
                       NewCompilerBuilder());
  return compiler_builder->Build();
}
}  // namespace cel
