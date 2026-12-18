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

#include "cel-cpp/compiler/compiler.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/memory/memory.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/checker/type_check_issue.h"
#include "cel-cpp/checker/type_checker.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/source.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/parser/parser_interface.h"
#include "cel-cpp/validator/validator.h"
#include "google/protobuf/arena.h"

namespace cel {

Compiler::Compiler(std::unique_ptr<TypeChecker> type_checker,
                   std::unique_ptr<Parser> parser,
                   // Copy the validator in case builder is reused.
                   Validator validator, CompilerOptions options)
    : type_checker_(std::move(type_checker)),
      parser_(std::move(parser)),
      validator_(std::move(validator)),
      options_(options) {}

absl::StatusOr<ValidationResult> Compiler::Compile(
    const Source& source, google::protobuf::Arena* absl_nullable arena) const {
  std::vector<ParseIssue> parse_issues;
  absl::StatusOr<std::unique_ptr<Ast>> ast =
      parser_->Parse(source, &parse_issues);
  if (!ast.ok()) {
    if (!options_.adapt_parser_errors ||
        ast.status().code() != absl::StatusCode::kInvalidArgument ||
        parse_issues.empty()) {
      return ast.status();
    }
    std::vector<TypeCheckIssue> check_issues;
    check_issues.reserve(parse_issues.size());
    for (const ParseIssue& issue : parse_issues) {
      check_issues.push_back(TypeCheckIssue::CreateError(
          issue.location(), std::string(issue.message())));
    }
    return ValidationResult(std::move(check_issues));
  }
  CEL_ASSIGN_OR_RETURN(ValidationResult result,
                       type_checker_->Check(*std::move(ast), arena));

  if (!validator_.validations().empty()) {
    validator_.UpdateValidationResult(result);
  }
  return result;
}

CompilerBuilder::CompilerBuilder(
    std::unique_ptr<TypeCheckerBuilder> type_checker_builder,
    std::unique_ptr<ParserBuilder> parser_builder, Validator validator,
    CompilerOptions options)
    : type_checker_builder_(std::move(type_checker_builder)),
      parser_builder_(std::move(parser_builder)),
      validator_(std::move(validator)),
      options_(options) {}

absl::Status CompilerBuilder::AddLibrary(CompilerLibrary library) {
  if (!library.id.empty()) {
    auto [it, inserted] = library_ids_.insert(library.id);

    if (!inserted) {
      return absl::AlreadyExistsError(
          absl::StrCat("library already exists: ", library.id));
    }
  }

  if (library.configure_checker) {
    CEL_RETURN_IF_ERROR(type_checker_builder_->AddLibrary({
        .id = library.id,
        .configure = std::move(library.configure_checker),
    }));
  }
  if (library.configure_parser) {
    CEL_RETURN_IF_ERROR(parser_builder_->AddLibrary({
        .id = library.id,
        .configure = std::move(library.configure_parser),
    }));
  }
  return absl::OkStatus();
}

absl::Status CompilerBuilder::AddLibrarySubset(CompilerLibrarySubset subset) {
  if (subset.library_id.empty()) {
    return absl::InvalidArgumentError("library id must not be empty");
  }
  std::string library_id = subset.library_id;

  auto [it, inserted] = subsets_.insert(library_id);
  if (!inserted) {
    return absl::AlreadyExistsError(
        absl::StrCat("library subset already exists for: ", library_id));
  }

  if (subset.should_include_macro) {
    CEL_RETURN_IF_ERROR(parser_builder_->AddLibrarySubset({
        library_id,
        std::move(subset.should_include_macro),
    }));
  }
  if (subset.should_include_overload) {
    CEL_RETURN_IF_ERROR(type_checker_builder_->AddLibrarySubset(
        {library_id, std::move(subset.should_include_overload)}));
  }
  return absl::OkStatus();
}

absl::StatusOr<std::unique_ptr<Compiler>> CompilerBuilder::Build() {
  CEL_ASSIGN_OR_RETURN(std::unique_ptr<Parser> parser,
                       parser_builder_->Build());
  CEL_ASSIGN_OR_RETURN(std::unique_ptr<TypeChecker> type_checker,
                       type_checker_builder_->Build());
  return absl::WrapUnique(new Compiler(
      std::move(type_checker), std::move(parser), validator_, options_));
}

std::unique_ptr<CompilerBuilder> Compiler::ToBuilder() const {
  return absl::WrapUnique(new CompilerBuilder(
      type_checker_->ToBuilder(), parser_->ToBuilder(), validator_, options_));
}

absl::StatusOr<ValidationResult> Compiler::Compile(
    absl::string_view source, absl::string_view description,
    google::protobuf::Arena* absl_nullable arena) const {
  absl::StatusOr<std::unique_ptr<Source>> source_obj =
      GetParser().PrepareSource(source, description);
  if (!source_obj.ok()) {
    return source_obj.status();
  }
  absl::StatusOr<ValidationResult> result = Compile(**source_obj, arena);
  if (result.ok()) {
    result->SetSource(std::move(*source_obj));
  }
  return result;
}

}  // namespace cel
