// Copyright 2024 Google LLC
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

#include "cel-cpp/checker/internal/type_checker_builder_impl.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/base/no_destructor.h"
#include "absl/base/nullability.h"
#include "absl/cleanup/cleanup.h"
#include "absl/container/btree_set.h"
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "absl/log/absl_check.h"
#include "absl/log/absl_log.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/optional.h"
#include "cel-cpp/checker/internal/proto_type_mask.h"
#include "cel-cpp/checker/internal/type_check_env.h"
#include "cel-cpp/checker/internal/type_checker_impl.h"
#include "cel-cpp/checker/type_checker.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/checker/type_validation.h"
#include "cel-cpp/common/container.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/type_introspector.h"
#include "cel-cpp/common/type_kind.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/parser/macro.h"
#include "google/protobuf/descriptor.h"

namespace cel::checker_internal {
namespace {

const absl::flat_hash_map<std::string, std::vector<Macro>>& GetStdMacros() {
  static const absl::NoDestructor<
      absl::flat_hash_map<std::string, std::vector<Macro>>>
      kStdMacros({
          {"has", {HasMacro()}},
          {"all", {AllMacro()}},
          {"exists", {ExistsMacro()}},
          {"exists_one", {ExistsOneMacro()}},
          {"filter", {FilterMacro()}},
          {"map", {Map2Macro(), Map3Macro()}},
          {"optMap", {OptMapMacro()}},
          {"optFlatMap", {OptFlatMapMacro()}},
      });
  return *kStdMacros;
}

absl::Status CheckStdMacroOverlap(const FunctionDecl& decl) {
  const auto& std_macros = GetStdMacros();
  auto it = std_macros.find(decl.name());
  if (it == std_macros.end()) {
    return absl::OkStatus();
  }
  const auto& macros = it->second;
  for (const auto& macro : macros) {
    bool macro_member = macro.is_receiver_style();
    size_t macro_arg_count = macro.argument_count() + (macro_member ? 1 : 0);
    for (const auto& ovl : decl.overloads()) {
      if (ovl.member() == macro_member &&
          ovl.args().size() == macro_arg_count) {
        return absl::InvalidArgumentError(absl::StrCat(
            "overload for name '", macro.function(), "' with ", macro_arg_count,
            " argument(s) overlaps with predefined macro"));
      }
    }
  }
  return absl::OkStatus();
}

const absl::btree_set<absl::string_view>* FindVisibleContextFields(
    const absl::flat_hash_map<absl::string_view,
                              absl::btree_set<absl::string_view>>&
        context_type_fields,
    absl::string_view type_name) {
  auto it = context_type_fields.find(type_name);
  return it != context_type_fields.end() ? &it->second : nullptr;
}

absl::Status InsertContextDeclarationVariable(
    absl::string_view var_name, Type type, absl::string_view context_type_name,
    TypeCheckEnv& env) {
  if (!env.InsertVariableIfAbsent(MakeVariableDecl(var_name, type))) {
    return absl::AlreadyExistsError(
        absl::StrCat("variable '", var_name,
                     "' declared multiple times (from context declaration: '",
                     context_type_name, "')"));
  }
  return absl::OkStatus();
}

absl::Status AddWellKnownContextDeclarationVariables(
    const google::protobuf::Descriptor* absl_nonnull descriptor,
    const absl::flat_hash_map<absl::string_view,
                              absl::btree_set<absl::string_view>>&
        context_type_fields,
    TypeCheckEnv& env, bool use_json_name) {
  const absl::btree_set<absl::string_view>* visible_fields =
      FindVisibleContextFields(context_type_fields, descriptor->full_name());
  for (int i = 0; i < descriptor->field_count(); ++i) {
    const google::protobuf::FieldDescriptor* field = descriptor->field(i);
    // Skip fields that are hidden because of a proto type mask.
    if (visible_fields != nullptr && !visible_fields->contains(field->name())) {
      continue;
    }
    Type type = MessageTypeField(field).GetType();
    absl::string_view name = field->name();
    if (use_json_name) {
      name = field->json_name();
    }
    CEL_RETURN_IF_ERROR(InsertContextDeclarationVariable(
        name, type, descriptor->full_name(), env));
  }
  return absl::OkStatus();
}

absl::Status AddContextDeclarationVariables(
    const google::protobuf::Descriptor* absl_nonnull descriptor,
    const absl::flat_hash_map<absl::string_view,
                              absl::btree_set<absl::string_view>>&
        context_type_fields,
    TypeCheckEnv& env) {
  const bool use_json_name = env.proto_type_introspector().use_json_name();
  if (IsWellKnownMessageType(descriptor)) {
    return AddWellKnownContextDeclarationVariables(
        descriptor, context_type_fields, env, use_json_name);
  }
  CEL_ASSIGN_OR_RETURN(auto fields,
                       env.proto_type_introspector().ListFieldsForStructType(
                           descriptor->full_name()));
  if (!fields.has_value()) {
    return absl::InternalError(absl::StrCat("context declaration '",
                                            descriptor->full_name(),
                                            "' not found, but was expected"));
  }
  const absl::btree_set<absl::string_view>* visible_fields =
      FindVisibleContextFields(context_type_fields, descriptor->full_name());
  for (const auto& field_entry : *fields) {
    Type type = field_entry.field.GetType();
    absl::string_view name = field_entry.name;
    // Skip fields that are hidden because of a proto type mask.
    if (visible_fields != nullptr && !visible_fields->contains(name)) {
      continue;
    }
    CEL_RETURN_IF_ERROR(InsertContextDeclarationVariable(
        name, type, descriptor->full_name(), env));
  }

  return absl::OkStatus();
}

absl::StatusOr<FunctionDecl> MergeFunctionDecls(
    const FunctionDecl& existing_decl, const FunctionDecl& new_decl) {
  if (existing_decl.name() != new_decl.name()) {
    return absl::InternalError(
        "Attempted to merge function decls with different names");
  }

  FunctionDecl merged_decl = existing_decl;
  for (const OverloadDecl& ovl : new_decl.overloads()) {
    const OverloadDecl* existing_ovl = merged_decl.FindOverloadById(ovl.id());
    if (existing_ovl != nullptr && *existing_ovl == ovl) {
      continue;
    }
    CEL_RETURN_IF_ERROR(merged_decl.AddOverload(ovl));
  }

  return merged_decl;
}

std::optional<FunctionDecl> FilterDecl(FunctionDecl decl,
                                       const TypeCheckerSubset& subset) {
  FunctionDecl filtered;
  std::string name = decl.release_name();
  std::vector<OverloadDecl> overloads = decl.release_overloads();
  for (auto& ovl : overloads) {
    if (subset.should_include_overload(name, ovl)) {
      absl::Status s = filtered.AddOverload(std::move(ovl));
      if (!s.ok()) {
        // Should not be possible to construct the original decl in a way that
        // would cause this to fail.
        ABSL_LOG(DFATAL) << "failed to add overload to filtered decl: " << s;
      }
    }
  }
  if (filtered.overloads().empty()) {
    return std::nullopt;
  }
  filtered.set_name(std::move(name));
  return filtered;
}

absl::Status ValidateFunctionDecl(const FunctionDecl& decl,
                                  bool check_type_param_name, int depth_limit) {
  CEL_RETURN_IF_ERROR(CheckStdMacroOverlap(decl));
  for (const auto& ovl : decl.overloads()) {
    CEL_RETURN_IF_ERROR(ValidateTypeForDeclaration(
        ovl.result(), check_type_param_name, depth_limit));
    for (const auto& arg : ovl.args()) {
      CEL_RETURN_IF_ERROR(
          ValidateTypeForDeclaration(arg, check_type_param_name, depth_limit));
    }
  }
  return absl::OkStatus();
}

absl::Status ValidateVariableDecl(const VariableDecl& decl,
                                  bool check_type_param_name, int depth_limit) {
  return ValidateTypeForDeclaration(decl.type(), check_type_param_name,
                                    depth_limit);
}

// Extracts the declared `OpaqueType` from a `type(T)` variable declaration if
// `var_decl` declares the opaque type named `type_name`.
std::optional<OpaqueType> GetDeclaredOpaqueTypeFromVariable(
    const VariableDecl& var_decl, absl::string_view type_name) {
  if (var_decl.name() != type_name || !var_decl.type().IsType()) {
    return std::nullopt;
  }
  TypeType type_type = var_decl.type().GetType();
  const TypeParameters params = type_type.GetParameters();
  if (params.size() != 1 || !params[0].IsOpaque()) {
    return std::nullopt;
  }
  OpaqueType opaque = params[0].GetOpaque();
  if (!static_cast<bool>(opaque) || opaque.name() != type_name) {
    return std::nullopt;
  }
  return opaque;
}

using OpaqueTypeCache = absl::flat_hash_map<std::string, OpaqueType>;

// Resolves the declared `OpaqueType` named `name` from `env` (via a type
// provider or a `type(T)` variable), memoizing valid results in `cache`.
absl::StatusOr<OpaqueType> ResolveDeclaredOpaqueType(absl::string_view name,
                                                     const TypeCheckEnv& env,
                                                     OpaqueTypeCache& cache) {
  if (auto it = cache.find(name); it != cache.end()) {
    return it->second;
  }
  CEL_ASSIGN_OR_RETURN(std::optional<Type> declared_type,
                       env.LookupTypeName(name));
  if (declared_type.has_value()) {
    if (!declared_type->IsOpaque()) {
      return absl::InvalidArgumentError(
          absl::StrCat("type '", name, "' is not an opaque type"));
    }
    OpaqueType opaque = declared_type->GetOpaque();
    if (!static_cast<bool>(opaque)) {
      return absl::InvalidArgumentError(
          absl::StrCat("type '", name, "' resolved to an empty opaque type"));
    }
    cache.emplace(name, opaque);
    return opaque;
  }
  if (const VariableDecl* var_decl = env.LookupVariable(name);
      var_decl != nullptr) {
    if (std::optional<OpaqueType> opaque =
            GetDeclaredOpaqueTypeFromVariable(*var_decl, name);
        opaque.has_value()) {
      cache.emplace(name, *opaque);
      return *opaque;
    }
  }
  return absl::InvalidArgumentError(
      absl::StrCat("undefined type name: '", name, "'"));
}

// Returns an error if `t` references an opaque type that is not declared in
// `env` (either via a type provider or a `type(T)` variable) or whose type
// parameters do not match the declaration. Nesting depth was already validated.
absl::Status ValidateOpaqueTypesDeclared(const Type& t, const TypeCheckEnv& env,
                                         OpaqueTypeCache& cache) {
  switch (t.kind()) {
    case TypeKind::kList:
      return ValidateOpaqueTypesDeclared(t.GetList().GetElement(), env, cache);
    case TypeKind::kMap:
      CEL_RETURN_IF_ERROR(
          ValidateOpaqueTypesDeclared(t.GetMap().GetKey(), env, cache));
      return ValidateOpaqueTypesDeclared(t.GetMap().GetValue(), env, cache);
    case TypeKind::kOpaque: {
      OpaqueType opaque_type = t.GetOpaque();
      if (!static_cast<bool>(opaque_type)) {
        return absl::InvalidArgumentError(
            "an empty opaque type cannot be used in a type declaration");
      }
      const TypeParameters use_params = opaque_type.GetParameters();
      if (opaque_type.name() == OptionalType::kName) {
        if (!opaque_type.IsOptional()) {
          return absl::InvalidArgumentError(absl::StrCat(
              "type '", OptionalType::kName, "' expects 1 type parameter, got ",
              use_params.size()));
        }
        for (const Type& param : use_params) {
          CEL_RETURN_IF_ERROR(ValidateOpaqueTypesDeclared(param, env, cache));
        }
        return absl::OkStatus();
      }
      CEL_ASSIGN_OR_RETURN(
          OpaqueType declared_opaque,
          ResolveDeclaredOpaqueType(opaque_type.name(), env, cache));
      for (const Type& param : use_params) {
        CEL_RETURN_IF_ERROR(ValidateOpaqueTypesDeclared(param, env, cache));
      }
      return ValidateOpaqueTypeParameters(
          opaque_type.name(), declared_opaque.GetParameters(), use_params);
    }
    case TypeKind::kType: {
      TypeType type_type = t.GetType();
      const TypeParameters params = type_type.GetParameters();
      for (const Type& param : params) {
        CEL_RETURN_IF_ERROR(ValidateOpaqueTypesDeclared(param, env, cache));
      }
      return absl::OkStatus();
    }
    case TypeKind::kFunction:
      return absl::InvalidArgumentError(
          "a function type cannot be used in a type declaration");
    default:
      return absl::OkStatus();
  }
}

absl::Status ValidateVariableOpaqueTypes(const VariableDecl& decl,
                                         const TypeCheckEnv& env,
                                         OpaqueTypeCache& cache) {
  absl::Status status = ValidateOpaqueTypesDeclared(decl.type(), env, cache);
  if (!status.ok()) {
    return absl::Status(status.code(),
                        absl::StrCat("variable '", decl.name(),
                                     "' has invalid type: ", status.message()));
  }
  return absl::OkStatus();
}

absl::Status ValidateOverloadOpaqueTypes(const OverloadDecl& ovl,
                                         const TypeCheckEnv& env,
                                         OpaqueTypeCache& cache) {
  CEL_RETURN_IF_ERROR(ValidateOpaqueTypesDeclared(ovl.result(), env, cache));
  for (const Type& arg : ovl.args()) {
    CEL_RETURN_IF_ERROR(ValidateOpaqueTypesDeclared(arg, env, cache));
  }
  return absl::OkStatus();
}

absl::Status ValidateFunctionOpaqueTypes(const FunctionDecl& decl,
                                         const TypeCheckEnv& env,
                                         OpaqueTypeCache& cache) {
  for (const OverloadDecl& ovl : decl.overloads()) {
    if (absl::Status status = ValidateOverloadOpaqueTypes(ovl, env, cache);
        !status.ok()) {
      return absl::Status(
          status.code(),
          absl::StrCat("function '", decl.name(), "' overload '", ovl.id(),
                       "' has invalid type: ", status.message()));
    }
  }
  return absl::OkStatus();
}

absl::Status ValidateExpectedTypeOpaqueTypes(const Type& expected_type,
                                             const TypeCheckEnv& env,
                                             int depth_limit,
                                             bool validate_structure,
                                             OpaqueTypeCache& cache) {
  absl::Status status;
  if (validate_structure) {
    status = ValidateTypeForDeclaration(
        expected_type, /*check_type_param_name=*/false, depth_limit);
  }
  if (status.ok()) {
    status = ValidateOpaqueTypesDeclared(expected_type, env, cache);
  }
  if (!status.ok()) {
    return absl::Status(
        status.code(),
        absl::StrCat("expected type is invalid: ", status.message()));
  }
  return absl::OkStatus();
}

// Validates that all opaque types referenced by variable, function, and
// expected-type declarations in `env` are declared, in deterministic order.
absl::Status ValidateAllOpaqueTypesDeclared(
    const TypeCheckEnv& env, int depth_limit,
    bool validate_expected_type_structure) {
  OpaqueTypeCache cache;

  std::vector<const VariableDecl*> vars;
  vars.reserve(env.variables().size());
  for (const auto& entry : env.variables()) {
    vars.push_back(&entry.second);
  }
  absl::c_sort(vars, [](const VariableDecl* lhs, const VariableDecl* rhs) {
    return lhs->name() < rhs->name();
  });
  for (const VariableDecl* decl : vars) {
    CEL_RETURN_IF_ERROR(ValidateVariableOpaqueTypes(*decl, env, cache));
  }

  std::vector<const FunctionDecl*> fns;
  fns.reserve(env.functions().size());
  for (const auto& entry : env.functions()) {
    fns.push_back(&entry.second);
  }
  absl::c_sort(fns, [](const FunctionDecl* lhs, const FunctionDecl* rhs) {
    return lhs->name() < rhs->name();
  });
  for (const FunctionDecl* decl : fns) {
    CEL_RETURN_IF_ERROR(ValidateFunctionOpaqueTypes(*decl, env, cache));
  }

  if (env.expected_type().has_value()) {
    CEL_RETURN_IF_ERROR(ValidateExpectedTypeOpaqueTypes(
        *env.expected_type(), env, depth_limit,
        validate_expected_type_structure, cache));
  }
  return absl::OkStatus();
}

// Incrementally validates only newly added or modified declarations in `env`
// when all previously existing declarations in `env` were already validated and
// no new type providers or replaced type-identifier variables could have
// invalidated existing declarations.
absl::Status ValidateAddedOpaqueTypesDeclared(
    const TypeCheckEnv& env, const Type* expected_type, int depth_limit,
    std::vector<std::string> added_variables,
    std::vector<std::string> added_functions) {
  OpaqueTypeCache cache;

  absl::c_sort(added_variables);
  added_variables.erase(
      std::unique(added_variables.begin(), added_variables.end()),
      added_variables.end());
  for (absl::string_view name : added_variables) {
    if (const VariableDecl* decl = env.LookupVariable(name); decl != nullptr) {
      CEL_RETURN_IF_ERROR(ValidateVariableOpaqueTypes(*decl, env, cache));
    }
  }

  absl::c_sort(added_functions);
  added_functions.erase(
      std::unique(added_functions.begin(), added_functions.end()),
      added_functions.end());
  for (absl::string_view name : added_functions) {
    if (const FunctionDecl* decl = env.LookupFunction(name); decl != nullptr) {
      CEL_RETURN_IF_ERROR(ValidateFunctionOpaqueTypes(*decl, env, cache));
    }
  }

  if (expected_type != nullptr) {
    CEL_RETURN_IF_ERROR(ValidateExpectedTypeOpaqueTypes(
        *expected_type, env, depth_limit, /*validate_structure=*/true, cache));
  }
  return absl::OkStatus();
}

}  // namespace

absl::Status TypeCheckerBuilderImpl::BuildLibraryConfig(
    const CheckerLibrary& library,
    TypeCheckerBuilderImpl::ConfigRecord* absl_nonnull config) {
  target_config_ = config;
  absl::Cleanup reset([this] { target_config_ = &default_config_; });

  return library.configure(*this);
}

absl::Status TypeCheckerBuilderImpl::ApplyConfig(
    TypeCheckerBuilderImpl::ConfigRecord config,
    const TypeCheckerSubset* subset, TypeCheckEnv& env,
    TypeCheckerBuilderImpl::AddedDeclarations& added) {
  using FunctionDeclRecord = TypeCheckerBuilderImpl::FunctionDeclRecord;

  if (!config.type_providers.empty()) {
    added.added_type_provider = true;
  }
  for (auto& type_provider : config.type_providers) {
    env.AddTypeProvider(std::move(type_provider));
  }

  for (FunctionDeclRecord& fn : config.functions) {
    FunctionDecl decl = std::move(fn.decl);
    if (subset != nullptr) {
      std::optional<FunctionDecl> filtered =
          FilterDecl(std::move(decl), *subset);
      if (!filtered.has_value()) {
        continue;
      }
      decl = std::move(*filtered);
    }

    std::string fn_name = decl.name();
    switch (fn.add_semantic) {
      case AddSemantic::kInsertIfAbsent: {
        if (!env.InsertFunctionIfAbsent(std::move(decl))) {
          return absl::AlreadyExistsError(
              absl::StrCat("function '", fn_name, "' declared multiple times"));
        }
        added.functions.push_back(std::move(fn_name));
        break;
      }
      case AddSemantic::kTryMerge: {
        const FunctionDecl* existing_decl = env.LookupFunction(fn_name);
        FunctionDecl to_add = std::move(decl);
        if (existing_decl != nullptr) {
          CEL_ASSIGN_OR_RETURN(
              to_add, MergeFunctionDecls(*existing_decl, std::move(to_add)));
        }
        env.InsertOrReplaceFunction(std::move(to_add));
        added.functions.push_back(std::move(fn_name));
        break;
      }
      default:
        return absl::InternalError(absl::StrCat(
            "unsupported function add semantic: ", fn.add_semantic));
    }
  }

  for (const google::protobuf::Descriptor* context_type : config.context_types) {
    CEL_RETURN_IF_ERROR(AddContextDeclarationVariables(
        context_type, config.context_type_fields, env));
  }

  for (VariableDeclRecord& var : config.variables) {
    switch (var.add_semantic) {
      case AddSemantic::kInsertIfAbsent: {
        std::string var_name = var.decl.name();
        if (!env.InsertVariableIfAbsent(var.decl)) {
          return absl::AlreadyExistsError(absl::StrCat(
              "variable '", var_name, "' declared multiple times"));
        }
        added.variables.push_back(std::move(var_name));
        break;
      }
      case AddSemantic::kInsertOrReplace: {
        std::string var_name = var.decl.name();
        if (const VariableDecl* existing = env.LookupVariable(var_name);
            existing != nullptr &&
            GetDeclaredOpaqueTypeFromVariable(*existing, var_name)
                .has_value()) {
          added.replaced_opaque_type_var = true;
        }
        env.InsertOrReplaceVariable(var.decl);
        added.variables.push_back(std::move(var_name));
        break;
      }
      default:
        return absl::InternalError(absl::StrCat(
            "unsupported variable add semantic: ", var.add_semantic));
    }
  }

  CEL_RETURN_IF_ERROR(env.CreateProtoTypeMaskRegistry(config.proto_type_masks));

  if (config.expected_type.has_value()) {
    env.set_expected_type(*config.expected_type);
    added.set_expected_type = true;
  }

  return absl::OkStatus();
}

absl::StatusOr<std::unique_ptr<TypeChecker>> TypeCheckerBuilderImpl::Build() {
  TypeCheckEnv env(template_env_);
  CEL_RETURN_IF_ERROR(ConfigureTypeCheckEnv(env));
  return std::make_unique<checker_internal::TypeCheckerImpl>(std::move(env),
                                                             options_);
}

absl::Status TypeCheckerBuilderImpl::ConfigureTypeCheckEnv(TypeCheckEnv& env) {
  if (expression_container_.has_value()) {
    env.set_container(*expression_container_);
  }

  std::vector<ConfigRecord> configs;
  configs.reserve(libraries_.size());
  for (const auto& library : libraries_) {
    configs.emplace_back();
    ConfigRecord* config = &configs.back();
    config->id = library.id;
    CEL_RETURN_IF_ERROR(BuildLibraryConfig(library, config));
  }

  env.proto_type_introspector().set_use_json_name(
      options_.use_json_field_names);

  AddedDeclarations added;
  for (ConfigRecord& config : configs) {
    TypeCheckerSubset* subset = nullptr;
    if (!config.id.empty()) {
      auto it = subsets_.find(config.id);
      if (it != subsets_.end()) {
        subset = &it->second;
      }
    }
    CEL_RETURN_IF_ERROR(ApplyConfig(std::move(config), subset, env, added));
  }

  CEL_RETURN_IF_ERROR(
      ApplyConfig(default_config_, /*subset=*/nullptr, env, added));

  // Validate opaque types after all libraries and `default_config_` have been
  // applied rather than before inserting each declaration in `ApplyConfig`:
  // - `libraries_` always apply before `default_config_`, so direct
  //   `AddTypeProvider` / `type(T)` variable calls (including those made by
  //   `cel::Env` for custom introspectors and YAML-declared types) are not yet
  //   present while library configs are being applied.
  // - Within a single config, functions are applied before variables, whereas
  //   extensions (e.g. `NetworkCheckerLibrary`) declare opaque types as
  //   `type(T)` variables alongside functions that reference them; callers and
  //   YAML environment configs also need not topologically order libraries or
  //   `type(T)` variable declarations.
  // - Late mutations can invalidate earlier declarations:
  //   `AddOrReplaceVariable` can overwrite a `type(T)` variable, a later
  //   `AddTypeProvider` takes precedence over an earlier `type(T)` variable,
  //   and `ToBuilder()` can enable `enable_opaque_type_validation` on an
  //   environment built without it.
  if (options_.enable_opaque_type_validation) {
    const bool can_validate_incrementally = env.opaque_types_validated() &&
                                            !added.added_type_provider &&
                                            !added.replaced_opaque_type_var;
    if (can_validate_incrementally) {
      const Type* expected_type =
          added.set_expected_type && env.expected_type().has_value()
              ? &*env.expected_type()
              : nullptr;
      CEL_RETURN_IF_ERROR(ValidateAddedOpaqueTypesDeclared(
          env, expected_type, options_.max_type_decl_nesting,
          std::move(added.variables), std::move(added.functions)));
    } else {
      const bool validate_expected_type_structure =
          added.set_expected_type || !env.opaque_types_validated();
      CEL_RETURN_IF_ERROR(
          ValidateAllOpaqueTypesDeclared(env, options_.max_type_decl_nesting,
                                         validate_expected_type_structure));
    }
    env.set_opaque_types_validated(true);
  } else {
    env.set_opaque_types_validated(false);
  }
  if (type_arena_ != nullptr) {
    env.set_arena(type_arena_);
  }
  return absl::OkStatus();
}

absl::Status TypeCheckerBuilderImpl::AddLibrary(CheckerLibrary library) {
  if (!library.id.empty() && !library_ids_.insert(library.id).second) {
    return absl::AlreadyExistsError(
        absl::StrCat("library '", library.id, "' already exists"));
  }
  if (!library.configure) {
    return absl::OkStatus();
  }

  libraries_.push_back(std::move(library));
  return absl::OkStatus();
}

absl::Status TypeCheckerBuilderImpl::AddLibrarySubset(
    TypeCheckerSubset subset) {
  if (subset.library_id.empty()) {
    return absl::InvalidArgumentError(
        "library_id must not be empty for subset");
  }
  std::string id = subset.library_id;
  if (!subsets_.insert({id, std::move(subset)}).second) {
    return absl::AlreadyExistsError(
        absl::StrCat("library subset for '", id, "' already exists"));
  }
  return absl::OkStatus();
}

absl::Status TypeCheckerBuilderImpl::AddVariable(const VariableDecl& decl) {
  CEL_RETURN_IF_ERROR(
      ValidateVariableDecl(decl, options_.enable_type_parameter_name_validation,
                           options_.max_type_decl_nesting));
  target_config_->variables.push_back({decl, AddSemantic::kInsertIfAbsent});
  return absl::OkStatus();
}

absl::Status TypeCheckerBuilderImpl::AddOrReplaceVariable(
    const VariableDecl& decl) {
  CEL_RETURN_IF_ERROR(
      ValidateVariableDecl(decl, options_.enable_type_parameter_name_validation,
                           options_.max_type_decl_nesting));
  target_config_->variables.push_back({decl, AddSemantic::kInsertOrReplace});
  return absl::OkStatus();
}

absl::Status TypeCheckerBuilderImpl::AddContextDeclaration(
    absl::string_view type) {
  const google::protobuf::Descriptor* desc =
      template_env_.descriptor_pool()->FindMessageTypeByName(type);
  if (desc == nullptr) {
    return absl::NotFoundError(
        absl::StrCat("context declaration '", type, "' not found"));
  }

  if (IsWellKnownMessageType(desc) &&
      !options_.allow_well_known_type_context_declarations) {
    return absl::InvalidArgumentError(
        absl::StrCat("context declaration '", type, "' is not a struct"));
  }

  for (const auto* context_type : target_config_->context_types) {
    if (context_type->full_name() == desc->full_name()) {
      return absl::AlreadyExistsError(
          absl::StrCat("context declaration '", type, "' already exists"));
    }
  }

  target_config_->context_types.push_back(desc);
  return absl::OkStatus();
}

absl::Status TypeCheckerBuilderImpl::AddContextDeclarationWithProtoTypeMask(
    absl::string_view type, std::vector<std::string> field_paths) {
  if (field_paths.empty()) {
    return absl::InvalidArgumentError("field paths cannot be the empty set");
  }

  ProtoTypeMask proto_type_mask(std::string(type), field_paths);
  target_config_->proto_type_masks.push_back(proto_type_mask);

  CEL_RETURN_IF_ERROR(AddContextDeclaration(type));
  CEL_ASSIGN_OR_RETURN(
      absl::btree_set<absl::string_view> field_names,
      proto_type_mask.GetFieldNames(template_env_.descriptor_pool()));
  target_config_->context_type_fields.insert({type, std::move(field_names)});
  return absl::OkStatus();
}

absl::Status TypeCheckerBuilderImpl::AddFunction(const FunctionDecl& decl) {
  CEL_RETURN_IF_ERROR(
      ValidateFunctionDecl(decl, options_.enable_type_parameter_name_validation,
                           options_.max_type_decl_nesting));
  target_config_->functions.push_back({decl, AddSemantic::kInsertIfAbsent});
  return absl::OkStatus();
}

absl::Status TypeCheckerBuilderImpl::MergeFunction(const FunctionDecl& decl) {
  CEL_RETURN_IF_ERROR(
      ValidateFunctionDecl(decl, options_.enable_type_parameter_name_validation,
                           options_.max_type_decl_nesting));
  target_config_->functions.push_back({decl, AddSemantic::kTryMerge});
  return absl::OkStatus();
}

void TypeCheckerBuilderImpl::AddTypeProvider(
    absl_nonnull std::shared_ptr<const TypeIntrospector> provider) {
  ABSL_DCHECK(provider != nullptr);
  target_config_->type_providers.push_back(std::move(provider));
}

void TypeCheckerBuilderImpl::set_container(absl::string_view container) {
  if (!expression_container_.has_value()) {
    expression_container_.emplace();
  }
  expression_container_->SetContainer(container).IgnoreError();
}

void TypeCheckerBuilderImpl::SetExpressionContainer(
    ExpressionContainer container) {
  expression_container_ = std::move(container);
}

void TypeCheckerBuilderImpl::SetExpectedType(const Type& type) {
  target_config_->expected_type = type;
}

}  // namespace cel::checker_internal
