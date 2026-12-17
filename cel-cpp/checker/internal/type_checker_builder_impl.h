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

#ifndef THIRD_PARTY_CEL_CPP_CHECKER_INTERNAL_TYPE_CHECKER_BUILDER_IMPL_H_
#define THIRD_PARTY_CEL_CPP_CHECKER_INTERNAL_TYPE_CHECKER_BUILDER_IMPL_H_

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/container/btree_set.h"
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/optional.h"
#include "cel-cpp/checker/checker_options.h"
#include "cel-cpp/checker/internal/proto_type_mask.h"
#include "cel-cpp/checker/internal/type_check_env.h"
#include "cel-cpp/checker/type_checker.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/common/container.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/type_introspector.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"

namespace cel::checker_internal {

// Builder for TypeChecker instances.
class TypeCheckerBuilderImpl : public TypeCheckerBuilder {
 public:
  TypeCheckerBuilderImpl(
      absl_nonnull std::shared_ptr<const google::protobuf::DescriptorPool>
          descriptor_pool,
      const CheckerOptions& options)
      : options_(options),
        target_config_(&default_config_),
        template_env_(std::move(descriptor_pool)) {}

  // Constructor for building an extended TypeChecker.
  explicit TypeCheckerBuilderImpl(const CheckerOptions& options,
                                  const TypeCheckEnv& template_env)
      : options_(options),
        target_config_(&default_config_),
        template_env_(template_env) {
    if (auto arena = template_env_.arena(); arena != nullptr) {
      type_arena_ = std::move(arena);
    }
  }

  // Move only.
  TypeCheckerBuilderImpl(const TypeCheckerBuilderImpl&) = delete;
  TypeCheckerBuilderImpl(TypeCheckerBuilderImpl&&) = default;
  TypeCheckerBuilderImpl& operator=(const TypeCheckerBuilderImpl&) = delete;
  TypeCheckerBuilderImpl& operator=(TypeCheckerBuilderImpl&&) = default;

  absl::StatusOr<std::unique_ptr<TypeChecker>> Build() override;

  absl::Status AddLibrary(CheckerLibrary library) override;
  absl::Status AddLibrarySubset(TypeCheckerSubset subset) override;

  absl::Status AddVariable(const VariableDecl& decl) override;
  absl::Status AddOrReplaceVariable(const VariableDecl& decl) override;
  absl::Status AddContextDeclaration(absl::string_view type) override;
  absl::Status AddContextDeclarationWithProtoTypeMask(
      absl::string_view type, std::vector<std::string> field_paths) override;

  absl::Status AddFunction(const FunctionDecl& decl) override;
  absl::Status MergeFunction(const FunctionDecl& decl) override;

  void SetExpectedType(const Type& type) override;

  void AddTypeProvider(
      absl_nonnull std::shared_ptr<const TypeIntrospector> provider) override;

  void set_container(absl::string_view container) override;

  void SetExpressionContainer(
      ExpressionContainer expression_container) override;

  const ExpressionContainer& expression_container() const override {
    return expression_container_.has_value() ? *expression_container_
                                             : template_env_.container();
  }

  const CheckerOptions& options() const override { return options_; }
  CheckerOptions& mutable_options() override { return options_; }

  google::protobuf::Arena* absl_nonnull arena() override {
    if (type_arena_ == nullptr) {
      type_arena_ = std::make_shared<google::protobuf::Arena>();
    }
    return type_arena_.get();
  }

  const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool() const override {
    return template_env_.descriptor_pool();
  }

 private:
  // Sematic for adding a possibly duplicated declaration.
  enum class AddSemantic {
    kInsertIfAbsent,
    kInsertOrReplace,
    // Attempts to merge with any existing overloads for the same function.
    // Identical overloads are skipped idempotently; conflicting IDs or
    // signatures fail.
    kTryMerge,
  };

  struct VariableDeclRecord {
    VariableDecl decl;
    AddSemantic add_semantic;
  };

  struct FunctionDeclRecord {
    FunctionDecl decl;
    AddSemantic add_semantic;
  };

  struct AddedDeclarations {
    std::vector<std::string> variables;
    std::vector<std::string> functions;
    bool added_type_provider = false;
    bool replaced_opaque_type_var = false;
    bool set_expected_type = false;
  };

  // A record of configuration calls.
  // Used to replay the configuration in calls to Build().
  struct ConfigRecord {
    std::string id = "";
    std::vector<VariableDeclRecord> variables;
    std::vector<FunctionDeclRecord> functions;
    std::vector<std::shared_ptr<const TypeIntrospector>> type_providers;
    std::vector<const google::protobuf::Descriptor*> context_types;
    // Maps context type names to fields names to add as variables.
    // Only includes context types that are defined with proto type masks.
    absl::flat_hash_map<absl::string_view, absl::btree_set<absl::string_view>>
        context_type_fields;
    std::vector<ProtoTypeMask> proto_type_masks;
    absl::optional<Type> expected_type;
  };

  absl::Status BuildLibraryConfig(const CheckerLibrary& library,
                                  ConfigRecord* absl_nonnull config);

  absl::Status ApplyConfig(ConfigRecord config, const TypeCheckerSubset* subset,
                           TypeCheckEnv& env, AddedDeclarations& added);

  absl::Status ConfigureTypeCheckEnv(TypeCheckEnv& env);

  CheckerOptions options_;
  // Default target for configuration changes. Used for direct calls to
  // AddVariable, AddFunction, etc.
  ConfigRecord default_config_;
  // Active target for configuration changes.
  // This is used to track which library the change is made on behalf of.
  ConfigRecord* absl_nonnull target_config_;
  TypeCheckEnv template_env_;
  std::shared_ptr<google::protobuf::Arena> type_arena_;
  std::vector<CheckerLibrary> libraries_;
  absl::flat_hash_map<std::string, TypeCheckerSubset> subsets_;
  absl::flat_hash_set<std::string> library_ids_;
  absl::optional<ExpressionContainer> expression_container_;
};

}  // namespace cel::checker_internal

#endif  // THIRD_PARTY_CEL_CPP_CHECKER_INTERNAL_TYPE_CHECKER_BUILDER_IMPL_H_
