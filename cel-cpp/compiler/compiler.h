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

#ifndef THIRD_PARTY_CEL_CPP_COMPILER_COMPILER_H_
#define THIRD_PARTY_CEL_CPP_COMPILER_COMPILER_H_

#include <memory>
#include <string>
#include <utility>

#include "absl/base/nullability.h"
#include "absl/container/flat_hash_set.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/checker/checker_options.h"
#include "cel-cpp/checker/type_checker.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/source.h"
#include "cel-cpp/parser/options.h"
#include "cel-cpp/parser/parser_interface.h"
#include "cel-cpp/validator/validator.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"

namespace cel {

class Compiler;
class CompilerBuilder;

// A CompilerLibrary represents a package of CEL configuration that can be
// added to a Compiler.
//
// It may contain either or both of a Parser configuration and a
// TypeChecker configuration.
struct CompilerLibrary {
  // Optional identifier to avoid collisions re-adding the same library.
  // If id is empty, it is not considered.
  std::string id;
  // Optional callback for configuring the parser.
  ParserBuilderConfigurer configure_parser;
  // Optional callback for configuring the type checker.
  TypeCheckerBuilderConfigurer configure_checker;

  CompilerLibrary(std::string id, ParserBuilderConfigurer configure_parser,
                  TypeCheckerBuilderConfigurer configure_checker = nullptr)
      : id(std::move(id)),
        configure_parser(std::move(configure_parser)),
        configure_checker(std::move(configure_checker)) {}

  CompilerLibrary(std::string id,
                  TypeCheckerBuilderConfigurer configure_checker)
      : id(std::move(id)),
        configure_parser(std::move(nullptr)),
        configure_checker(std::move(configure_checker)) {}

  // Convenience conversion from the CheckerLibrary type.
  //
  // Note: if a related CompilerLibrary exists, prefer to use that to
  // include expected parser configuration.
  static CompilerLibrary FromCheckerLibrary(CheckerLibrary checker_library) {
    return CompilerLibrary(std::move(checker_library.id),
                           /*configure_parser=*/nullptr,
                           std::move(checker_library.configure));
  }

  // For backwards compatibility. To be removed.
  // NOLINTNEXTLINE(google-explicit-constructor)
  CompilerLibrary(CheckerLibrary checker_library)
      : id(std::move(checker_library.id)),
        configure_parser(nullptr),
        configure_checker(std::move(checker_library.configure)) {}
};

struct CompilerLibrarySubset {
  // The id of the library to subset. Only one subset can be applied per
  // library id.
  //
  // Must be non-empty.
  std::string library_id;
  ParserLibrarySubset::MacroPredicate should_include_macro;
  TypeCheckerSubset::FunctionPredicate should_include_overload;
  // TODO(uncreated-issue/71): to faithfully report the subset back, we need to track
  // the default (include or exclude) behavior for each of the predicates.
};

// General options for configuring the underlying parser and checker.
struct CompilerOptions {
  ParserOptions parser_options;
  CheckerOptions checker_options;
  // If true, parse errors will be adapted to issues where possible.
  bool adapt_parser_errors = false;
};

// Builder for CEL Compiler objects.
//
// Builders do not provide any synchronization themselves, but create
// thread-compatible Compiler instances.
class CompilerBuilder final {
 public:
  CompilerBuilder(const CompilerBuilder&) = delete;
  CompilerBuilder& operator=(const CompilerBuilder&) = delete;
  CompilerBuilder(CompilerBuilder&&) = default;
  CompilerBuilder& operator=(CompilerBuilder&&) = default;
  ~CompilerBuilder() = default;

  absl::Status AddLibrary(CompilerLibrary library);
  absl::Status AddLibrarySubset(CompilerLibrarySubset subset);

  TypeCheckerBuilder& GetCheckerBuilder() { return *type_checker_builder_; }
  ParserBuilder& GetParserBuilder() { return *parser_builder_; }
  Validator& GetValidator() { return validator_; }

  absl::StatusOr<std::unique_ptr<Compiler>> Build();

 private:
  friend class Compiler;
  friend absl::StatusOr<std::unique_ptr<CompilerBuilder>> NewCompilerBuilder(
      std::shared_ptr<const google::protobuf::DescriptorPool> descriptor_pool,
      CompilerOptions options);

  CompilerBuilder(std::unique_ptr<TypeCheckerBuilder> type_checker_builder,
                  std::unique_ptr<ParserBuilder> parser_builder,
                  Validator validator, CompilerOptions options);

  std::unique_ptr<TypeCheckerBuilder> type_checker_builder_;
  std::unique_ptr<ParserBuilder> parser_builder_;
  Validator validator_;
  CompilerOptions options_;

  absl::flat_hash_set<std::string> library_ids_;
  absl::flat_hash_set<std::string> subsets_;
};

// Compiles CEL expressions by bundling parsing, type checking, and validation.
//
// Compiler instances should be thread-compatible.
class Compiler final {
 public:
  Compiler(const Compiler&) = delete;
  Compiler& operator=(const Compiler&) = delete;
  Compiler(Compiler&&) = default;
  Compiler& operator=(Compiler&&) = default;
  ~Compiler() = default;

  absl::StatusOr<ValidationResult> Compile(
      const Source& source, google::protobuf::Arena* absl_nullable arena) const;

  absl::StatusOr<ValidationResult> Compile(const Source& source) const {
    return Compile(source, nullptr);
  }

  absl::StatusOr<ValidationResult> Compile(
      absl::string_view source, absl::string_view description,
      google::protobuf::Arena* absl_nullable arena) const;

  absl::StatusOr<ValidationResult> Compile(absl::string_view source) const {
    return Compile(source, "<input>", nullptr);
  }

  absl::StatusOr<ValidationResult> Compile(
      absl::string_view source, absl::string_view description) const {
    return Compile(source, description, nullptr);
  }

  // Accessor for the underlying type checker.
  const TypeChecker& GetTypeChecker() const { return *type_checker_; }

  // Accessor for the underlying parser.
  const Parser& GetParser() const { return *parser_; }

  // Accessor for the underlying validator.
  const Validator& GetValidator() const { return validator_; }

  // Returns a builder initialized with the configuration of this compiler.
  //
  // The returned builder is a copy of the validated environment and may
  // behave differently than the builder that created this compiler.
  //
  // The returned builder does not share state with the compiler and may be
  // modified independently.
  std::unique_ptr<CompilerBuilder> ToBuilder() const;

 private:
  friend class CompilerBuilder;

  Compiler(std::unique_ptr<TypeChecker> type_checker,
           std::unique_ptr<Parser> parser, Validator validator,
           CompilerOptions options);

  std::unique_ptr<TypeChecker> type_checker_;
  std::unique_ptr<Parser> parser_;
  Validator validator_;
  CompilerOptions options_;
};

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_COMPILER_COMPILER_H_
