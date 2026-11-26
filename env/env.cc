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
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "checker/checker_options.h"
#include "checker/internal/type_validation.h"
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

// Adapts a shared `TypeIntrospector` for `TypeCheckerBuilder::AddTypeProvider`.
class SharedTypeIntrospector : public TypeIntrospector {
 public:
  explicit SharedTypeIntrospector(
      std::shared_ptr<const TypeIntrospector> delegate)
      : delegate_(std::move(delegate)) {}

 private:
  absl::StatusOr<std::optional<Type>> FindTypeImpl(
      absl::string_view name) const override {
    return delegate_->FindType(name);
  }

  absl::StatusOr<std::optional<EnumConstant>> FindEnumConstantImpl(
      absl::string_view type, absl::string_view value) const override {
    return delegate_->FindEnumConstant(type, value);
  }

  absl::StatusOr<std::optional<StructTypeField>> FindStructTypeFieldByNameImpl(
      absl::string_view type, absl::string_view name) const override {
    return delegate_->FindStructTypeFieldByName(type, name);
  }

  absl::StatusOr<std::optional<std::vector<StructTypeFieldListing>>>
  ListFieldsForStructTypeImpl(absl::string_view type) const override {
    return delegate_->ListFieldsForStructType(type);
  }

  std::shared_ptr<const TypeIntrospector> delegate_;
};

// The maximum number of nodes in the expanded tree of a type resolved from the
// config, e.g. `map<string, list<int>>` has 4 nodes.
//
// Declared types may reference other declared types, and the resulting
// `cel::Type` values share the handles of the referenced types. Without a
// limit, a small config could describe types whose expanded trees grow
// exponentially with the number of declarations (e.g. `foo.T1<foo.T0, foo.T0>`,
// `foo.T2<foo.T1, foo.T1>`, ...), while type validation and the type checker
// walk types as trees. The limit is far above what practical declarations
// need.
constexpr int kMaxTypeNodeCount = 1000;

// Serves the types declared in the environment config.
class DeclaredTypeIntrospector : public TypeIntrospector {
 public:
  // Adds `type`, which must be backed by memory that outlives this object.
  // `node_count` is the number of nodes in the expanded tree of `type`.
  void AddType(const Type& type, int node_count) {
    types_.insert_or_assign(std::string(type.name()),
                            DeclaredType{type, node_count});
  }

  // Returns the number of nodes in the expanded tree of the declared type
  // `name`, if any.
  std::optional<int> FindNodeCount(absl::string_view name) const {
    if (auto it = types_.find(name); it != types_.end()) {
      return it->second.node_count;
    }
    return std::nullopt;
  }

  bool empty() const { return types_.empty(); }

 private:
  struct DeclaredType {
    Type type;
    int node_count;
  };

  absl::StatusOr<std::optional<Type>> FindTypeImpl(
      absl::string_view name) const override {
    if (auto it = types_.find(name); it != types_.end()) {
      return it->second.type;
    }
    return std::nullopt;
  }

  absl::flat_hash_map<std::string, DeclaredType> types_;
};

// Resolves type names with `primary` first and then with `secondary`.
//
// Only type name lookups (`FindType`) are chained: enum constant and struct
// field lookups use the `TypeIntrospector` defaults. This is sufficient for
// resolving the types referenced by the config with `ConvertTypeSpecToType`,
// which is the only intended use.
class ChainedTypeIntrospector : public TypeIntrospector {
 public:
  ChainedTypeIntrospector(
      const TypeIntrospector& primary ABSL_ATTRIBUTE_LIFETIME_BOUND,
      const TypeIntrospector& secondary ABSL_ATTRIBUTE_LIFETIME_BOUND)
      : primary_(primary), secondary_(secondary) {}

 private:
  absl::StatusOr<std::optional<Type>> FindTypeImpl(
      absl::string_view name) const override {
    CEL_ASSIGN_OR_RETURN(std::optional<Type> type, primary_.FindType(name));
    if (type.has_value()) {
      return type;
    }
    return secondary_.FindType(name);
  }

  const TypeIntrospector& primary_;
  const TypeIntrospector& secondary_;
};

// Returns the number of nodes in the expanded tree of the type described by
// `type_info`, saturating at `kMaxTypeNodeCount + 1`. A reference to a declared
// type without type parameters counts as the expanded size of the declared
// type, which is memoized in `declared_types`, so this never walks shared type
// handles. Uses an explicit heap stack to avoid overflowing small fiber stacks
// on deeply nested types.
int CountTypeNodes(const Config::TypeInfo& type_info,
                   const DeclaredTypeIntrospector& declared_types) {
  int count = 0;
  std::vector<const Config::TypeInfo*> stack = {&type_info};
  while (!stack.empty()) {
    const Config::TypeInfo* current = stack.back();
    stack.pop_back();
    int self_cost = 1;
    if (!current->is_type_param && current->params.empty()) {
      if (std::optional<int> declared_count =
              declared_types.FindNodeCount(current->name);
          declared_count.has_value()) {
        self_cost = *declared_count;
      }
    }
    count += self_cost;
    if (count > kMaxTypeNodeCount) {
      return kMaxTypeNodeCount + 1;
    }
    for (const Config::TypeInfo& param : current->params) {
      stack.push_back(&param);
    }
  }
  return count;
}

// Returns an error if the expanded tree of the type described by `type_info`
// exceeds `kMaxTypeNodeCount` nodes. `context` describes where the type is
// used.
absl::Status CheckTypeNodeCount(const Config::TypeInfo& type_info,
                                const DeclaredTypeIntrospector& declared_types,
                                absl::string_view context,
                                absl::string_view name) {
  if (CountTypeNodes(type_info, declared_types) > kMaxTypeNodeCount) {
    return absl::InvalidArgumentError(
        absl::StrCat(context, " '", name, "' exceeds the maximum of ",
                     kMaxTypeNodeCount, " nodes in its expanded type"));
  }
  return absl::OkStatus();
}

// Returns whether `type` is an instance of `pattern`, i.e. whether it is equal
// to `pattern` with its type parameters consistently substituted according to
// `bindings`.
bool MatchesTypePattern(
    const Type& pattern, const Type& type,
    absl::flat_hash_map<absl::string_view, Type>& bindings) {
  if (pattern.IsTypeParam()) {
    absl::string_view param_name = pattern.name();
    auto [it, inserted] = bindings.emplace(param_name, type);
    return inserted || it->second == type;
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
        if (!MatchesTypePattern(pattern_params[i], params[i], bindings)) {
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
// the registered types (e.g. protobuf, custom or declared types).
//
// `ConvertTypeSpecToType` is intentionally lenient with type parameters because
// it is also used at evaluation time, where type parameterization is erased.
// Type declarations in the config are held to a stricter standard: a use of a
// registered opaque type must provide exactly the declared number of type
// parameters, and each parameter must match the corresponding declared
// parameter, with repeated type parameters unified consistently (e.g. given
// `foo.Baz<~K, string>`, `foo.Baz<int, string>` and `foo.Baz<~T, string>` are
// valid while `foo.Baz`, `foo.Baz<int>` and `foo.Baz<int, bytes>` are not;
// given `foo.Pair<~T, ~T>`, `foo.Pair<int, int>` is valid while
// `foo.Pair<int, string>` is not).
//
// Names that do not resolve to a registered type are accepted as undeclared
// opaque types with any type parameters.
absl::Status ValidateTypeSpecParameters(
    const TypeSpec& type_spec, const TypeIntrospector& type_introspector) {
  if (type_spec.has_list_type()) {
    return ValidateTypeSpecParameters(type_spec.list_type().elem_type(),
                                      type_introspector);
  }
  if (type_spec.has_map_type()) {
    CEL_RETURN_IF_ERROR(ValidateTypeSpecParameters(
        type_spec.map_type().key_type(), type_introspector));
    return ValidateTypeSpecParameters(type_spec.map_type().value_type(),
                                      type_introspector);
  }
  if (type_spec.has_function()) {
    CEL_RETURN_IF_ERROR(ValidateTypeSpecParameters(
        type_spec.function().result_type(), type_introspector));
    for (const TypeSpec& arg_type : type_spec.function().arg_types()) {
      CEL_RETURN_IF_ERROR(
          ValidateTypeSpecParameters(arg_type, type_introspector));
    }
    return absl::OkStatus();
  }
  if (type_spec.has_type()) {
    return ValidateTypeSpecParameters(type_spec.type(), type_introspector);
  }
  if (!type_spec.has_abstract_type()) {
    return absl::OkStatus();
  }

  const std::string& name = type_spec.abstract_type().name();
  const std::vector<TypeSpec>& param_specs =
      type_spec.abstract_type().parameter_types();
  for (const TypeSpec& param_spec : param_specs) {
    CEL_RETURN_IF_ERROR(
        ValidateTypeSpecParameters(param_spec, type_introspector));
  }
  CEL_ASSIGN_OR_RETURN(std::optional<Type> registered_type,
                       ResolveNamedType(name, type_introspector));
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
  // Use a temporary arena so discarded pattern-check conversions do not
  // accumulate on the long-lived checker arena.
  google::protobuf::Arena temp_arena;
  absl::flat_hash_map<absl::string_view, Type> type_param_bindings;
  for (size_t i = 0; i < param_specs.size(); ++i) {
    CEL_ASSIGN_OR_RETURN(
        Type param,
        ConvertTypeSpecToType(param_specs[i], type_introspector, &temp_arena));
    if (!MatchesTypePattern(declared_params[i], param, type_param_bindings)) {
      Type expected_type = declared_params[i];
      if (expected_type.IsTypeParam()) {
        if (auto it = type_param_bindings.find(expected_type.name());
            it != type_param_bindings.end()) {
          expected_type = it->second;
        }
      }
      return absl::InvalidArgumentError(
          absl::StrCat("Type '", name, "' expects type parameter ", i + 1,
                       " to be '", FormatTypeName(expected_type), "', got '",
                       FormatTypeName(param), "'"));
    }
  }
  return absl::OkStatus();
}

// Resolves a type from the config against `type_introspector`. Callers must
// check the expanded size of the type with `CheckTypeNodeCount` first.
absl::StatusOr<Type> ResolveTypeInfo(const Config::TypeInfo& type_info,
                                     const TypeIntrospector& type_introspector,
                                     google::protobuf::Arena* absl_nonnull arena) {
  CEL_ASSIGN_OR_RETURN(TypeSpec type_spec, TypeInfoToTypeSpec(type_info));
  CEL_RETURN_IF_ERROR(ValidateTypeSpecParameters(type_spec, type_introspector));
  return ConvertTypeSpecToType(type_spec, type_introspector, arena);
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
    const TypeIntrospector& type_introspector,
    google::protobuf::Arena* absl_nonnull arena, absl::string_view context) {
  absl::StatusOr<Type> type =
      ResolveTypeInfo(type_info, type_introspector, arena);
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

// Returns the last dot-separated segment of `qualified_name`.
absl::string_view LastSegment(absl::string_view qualified_name) {
  size_t pos = qualified_name.rfind('.');
  return pos == absl::string_view::npos ? qualified_name
                                        : qualified_name.substr(pos + 1);
}

// Returns an error if the name of a type declared in `config` conflicts with
// an existing type in `type_introspector` (e.g. a protobuf or custom type),
// with a variable declared in `config` (including fields of `context_type` or
// a variable shadowing a namespace prefix of the declared type), with a
// container abbreviation or alias, or if the name is ambiguous because
// qualifying it with the config container (or one of its parents) yields the
// name of another type or variable.
absl::Status CheckDeclaredTypeNameConflicts(
    const Config& config, const TypeIntrospector& type_introspector,
    const google::protobuf::DescriptorPool* descriptor_pool) {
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
        variable_names.insert(context_desc->field(i)->name());
      }
    }
  }
  const Config::ContainerConfig& container_config = config.GetContainerConfig();
  absl::string_view container = container_config.name;
  absl::flat_hash_map<absl::string_view, absl::string_view>
      container_abbreviations;
  for (const std::string& abbr : container_config.abbreviations) {
    container_abbreviations.emplace(LastSegment(abbr), abbr);
  }
  for (const Config::ContainerConfig::Alias& alias : container_config.aliases) {
    container_abbreviations.emplace(alias.alias, alias.qualified_name);
  }

  for (const Config::TypeConfig& type_config : config.GetTypeConfigs()) {
    absl::string_view name = type_config.type_info.name;
    CEL_ASSIGN_OR_RETURN(std::optional<Type> existing_type,
                         type_introspector.FindType(name));
    if (existing_type.has_value()) {
      return absl::InvalidArgumentError(absl::StrCat(
          "Declared type '", name, "' conflicts with an existing type"));
    }
    if (variable_names.contains(name)) {
      return absl::InvalidArgumentError(absl::StrCat(
          "Declared type '", name, "' conflicts with variable '", name, "'"));
    }
    for (absl::string_view var_prefix = ParentContainer(name);
         !var_prefix.empty(); var_prefix = ParentContainer(var_prefix)) {
      if (variable_names.contains(var_prefix)) {
        return absl::InvalidArgumentError(
            absl::StrCat("Declared type '", name, "' conflicts with variable '",
                         var_prefix, "'"));
      }
    }
    absl::string_view first_segment = name.substr(0, name.find('.'));
    if (auto it = container_abbreviations.find(first_segment);
        it != container_abbreviations.end() && it->second != name) {
      return absl::InvalidArgumentError(
          absl::StrCat("Declared type '", name,
                       "' is ambiguous with container abbreviation or alias "
                       "for '",
                       it->second, "'"));
    }
    for (absl::string_view prefix = container; !prefix.empty();
         prefix = ParentContainer(prefix)) {
      std::string qualified_name = absl::StrCat(prefix, ".", name);
      CEL_ASSIGN_OR_RETURN(existing_type,
                           type_introspector.FindType(qualified_name));
      if (existing_type.has_value() ||
          declared_type_names.contains(qualified_name)) {
        return absl::InvalidArgumentError(
            absl::StrCat("Declared type '", name, "' is ambiguous with type '",
                         qualified_name, "' in container '", container, "'"));
      }
      if (variable_names.contains(qualified_name)) {
        return absl::InvalidArgumentError(absl::StrCat(
            "Declared type '", name, "' is ambiguous with variable '",
            qualified_name, "' in container '", container, "'"));
      }
      if (name.size() > prefix.size() + 1 &&
          name.substr(0, prefix.size()) == prefix &&
          name[prefix.size()] == '.') {
        absl::string_view unqualified = name.substr(prefix.size() + 1);
        if (variable_names.contains(unqualified)) {
          return absl::InvalidArgumentError(absl::StrCat(
              "Declared type '", name, "' is ambiguous with variable '",
              unqualified, "' in container '", container, "'"));
        }
      }
    }
  }
  return absl::OkStatus();
}

// Resolves the types declared in a config in dependency order, detects
// circular references and adds the resolved types to `declared_types`.
//
// Type parameters of declared types are resolved against `base_introspector`
// and the declared types resolved so far. Type parameterization only applies
// to type checking: at evaluation time type parameters are erased, so type
// literals such as `foo.Baz` in expressions refer to the erased type and remain
// valid, while type declarations in the config must provide valid type
// parameters (see `ValidateTypeSpecParameters`).
class DeclaredTypeResolver {
 public:
  DeclaredTypeResolver(
      const Config& config ABSL_ATTRIBUTE_LIFETIME_BOUND,
      const TypeIntrospector& base_introspector ABSL_ATTRIBUTE_LIFETIME_BOUND,
      const CheckerOptions& checker_options ABSL_ATTRIBUTE_LIFETIME_BOUND,
      google::protobuf::Arena* absl_nonnull arena,
      DeclaredTypeIntrospector& declared_types ABSL_ATTRIBUTE_LIFETIME_BOUND)
      : config_(config),
        checker_options_(checker_options),
        arena_(arena),
        declared_types_(declared_types),
        chained_introspector_(base_introspector, declared_types) {
    for (const Config::TypeConfig& type_config : config.GetTypeConfigs()) {
      configs_by_name_.emplace(type_config.type_info.name, &type_config);
    }
  }

  absl::Status ResolveAll() const {
    absl::flat_hash_map<absl::string_view, VisitState> visit_state;
    visit_state.reserve(configs_by_name_.size());
    for (const Config::TypeConfig& type_config : config_.GetTypeConfigs()) {
      CEL_RETURN_IF_ERROR(Resolve(type_config, visit_state));
    }
    return absl::OkStatus();
  }

 private:
  enum class VisitState { kVisiting, kVisited };

  // Collects all declared types referenced anywhere in `params` in
  // left-to-right pre-order using an explicit heap stack.
  void CollectReferencedDeclaredTypes(
      const std::vector<Config::TypeInfo>& params,
      std::vector<const Config::TypeConfig*>& deps) const {
    std::vector<const Config::TypeInfo*> stack;
    stack.reserve(params.size());
    for (auto it = params.rbegin(); it != params.rend(); ++it) {
      stack.push_back(&*it);
    }
    while (!stack.empty()) {
      const Config::TypeInfo* info = stack.back();
      stack.pop_back();
      if (info->is_type_param) {
        continue;
      }
      if (auto it = configs_by_name_.find(info->name);
          it != configs_by_name_.end()) {
        deps.push_back(it->second);
      }
      for (auto it = info->params.rbegin(); it != info->params.rend(); ++it) {
        stack.push_back(&*it);
      }
    }
  }

  absl::Status Resolve(
      const Config::TypeConfig& root_config,
      absl::flat_hash_map<absl::string_view, VisitState>& visit_state) const {
    struct Frame {
      const Config::TypeConfig* config;
      bool expanded;
    };
    std::vector<Frame> stack = {{&root_config, /*expanded=*/false}};
    while (!stack.empty()) {
      Frame frame = stack.back();
      stack.pop_back();
      const Config::TypeConfig& type_config = *frame.config;
      absl::string_view name = type_config.type_info.name;

      if (!frame.expanded) {
        auto [it, inserted] =
            visit_state.try_emplace(name, VisitState::kVisiting);
        if (!inserted) {
          if (it->second == VisitState::kVisited) {
            continue;
          }
          return absl::InvalidArgumentError(absl::StrCat(
              "Circular type dependency involving declared type '", name, "'"));
        }
        stack.push_back({&type_config, /*expanded=*/true});
        std::vector<const Config::TypeConfig*> deps;
        CollectReferencedDeclaredTypes(type_config.type_info.params, deps);
        for (auto it = deps.rbegin(); it != deps.rend(); ++it) {
          stack.push_back({*it, /*expanded=*/false});
        }
        continue;
      }

      // Check the expanded size before resolving the type parameters, which may
      // walk the types they reference.
      int node_count = CountTypeNodes(type_config.type_info, declared_types_);
      if (node_count > kMaxTypeNodeCount) {
        return absl::InvalidArgumentError(
            absl::StrCat("Declared type '", name, "' exceeds the maximum of ",
                         kMaxTypeNodeCount, " nodes in its expanded type"));
      }

      const std::string context = absl::StrCat("declared type '", name, "'");
      std::vector<Type> params;
      params.reserve(type_config.type_info.params.size());
      for (const Config::TypeInfo& param : type_config.type_info.params) {
        CEL_ASSIGN_OR_RETURN(Type param_type, ResolveTypeInfoWithContext(
                                                  param, chained_introspector_,
                                                  arena_, context));
        params.push_back(std::move(param_type));
      }
      auto* allocated_name = google::protobuf::Arena::Create<std::string>(arena_, name);
      Type declared_type = OpaqueType(arena_, *allocated_name, params);
      if (absl::Status status = checker_internal::ValidateTypeForDeclaration(
              declared_type,
              checker_options_.enable_type_parameter_name_validation,
              checker_options_.max_type_decl_nesting);
          !status.ok()) {
        return AddErrorContext(status, context);
      }
      declared_types_.AddType(declared_type, node_count);
      visit_state[name] = VisitState::kVisited;
    }
    return absl::OkStatus();
  }

  const Config& config_;
  const CheckerOptions& checker_options_;
  google::protobuf::Arena* absl_nonnull arena_;
  DeclaredTypeIntrospector& declared_types_;
  ChainedTypeIntrospector chained_introspector_;
  absl::flat_hash_map<absl::string_view, const Config::TypeConfig*>
      configs_by_name_;
};

// Creates a `cel::Type` for each type declared in `config`, allocated on
// `arena`.
absl::StatusOr<std::unique_ptr<DeclaredTypeIntrospector>> ResolveDeclaredTypes(
    const Config& config, const TypeIntrospector& base_introspector,
    const CheckerOptions& checker_options, google::protobuf::Arena* absl_nonnull arena) {
  auto declared_types = std::make_unique<DeclaredTypeIntrospector>();
  {
    DeclaredTypeResolver resolver(config, base_introspector, checker_options,
                                  arena, *declared_types);
    CEL_RETURN_IF_ERROR(resolver.ResolveAll());
  }
  return declared_types;
}

absl::StatusOr<FunctionDecl> FunctionConfigToFunctionDecl(
    const Config::FunctionConfig& function_config,
    const TypeIntrospector& type_introspector,
    const DeclaredTypeIntrospector& declared_types,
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
      CEL_RETURN_IF_ERROR(CheckTypeNodeCount(
          overload_config.parameters[i], declared_types,
          "Parameter type of overload", overload_config.overload_id));
      CEL_ASSIGN_OR_RETURN(
          Type parameter_type,
          ResolveTypeInfoWithContext(
              overload_config.parameters[i], type_introspector, arena,
              absl::StrCat(overload_context, " parameter ", i + 1)));
      overload_decl.mutable_args().push_back(parameter_type);
    }
    CEL_RETURN_IF_ERROR(CheckTypeNodeCount(
        overload_config.return_type, declared_types, "Return type of overload",
        overload_config.overload_id));
    CEL_ASSIGN_OR_RETURN(Type return_type,
                         ResolveTypeInfoWithContext(
                             overload_config.return_type, type_introspector,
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

  // Variable and function types are resolved against the protobuf types first,
  // then against the custom type introspector (if set) and finally against the
  // types declared in the config. Names that are not found are treated as
  // opaque types.
  DescriptorPoolTypeIntrospector proto_type_introspector(
      checker_builder.descriptor_pool());
  std::optional<ChainedTypeIntrospector> proto_and_custom_type_introspector;
  const TypeIntrospector* type_introspector = &proto_type_introspector;
  if (type_introspector_ != nullptr) {
    type_introspector = &proto_and_custom_type_introspector.emplace(
        proto_type_introspector, *type_introspector_);
  }
  CEL_RETURN_IF_ERROR(CheckDeclaredTypeNameConflicts(
      config_, *type_introspector, checker_builder.descriptor_pool()));
  CEL_ASSIGN_OR_RETURN(
      std::unique_ptr<DeclaredTypeIntrospector> declared_type_introspector,
      ResolveDeclaredTypes(config_, *type_introspector,
                           checker_builder.options(), arena));
  ChainedTypeIntrospector chained_type_introspector(
      *type_introspector, *declared_type_introspector);

  for (const Config::VariableConfig& variable_config :
       config_.GetVariableConfigs()) {
    VariableDecl variable_decl;
    variable_decl.set_name(variable_config.name);
    CEL_RETURN_IF_ERROR(CheckTypeNodeCount(
        variable_config.type_info, *declared_type_introspector,
        "Type of variable", variable_config.name));
    CEL_ASSIGN_OR_RETURN(
        Type type,
        ResolveTypeInfoWithContext(
            variable_config.type_info, chained_type_introspector, arena,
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
        FunctionConfigToFunctionDecl(function_config, chained_type_introspector,
                                     *declared_type_introspector, arena));
    CEL_RETURN_IF_ERROR(checker_builder.AddFunction(function_decl));
  }

  // Register the custom type introspector (if set) and declared types with the
  // type checker so they are available in expressions (e.g. as type literals)
  // and remain alive for the lifetime of the built type checker. Declared types
  // are allocated on the checker builder's arena, which is transferred to the
  // type checker on Build().
  if (type_introspector_ != nullptr) {
    checker_builder.AddTypeProvider(
        std::make_unique<SharedTypeIntrospector>(type_introspector_));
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
