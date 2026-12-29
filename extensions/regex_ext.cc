// Copyright 2025 Google LLC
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

#include "extensions/regex_ext.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "absl/base/no_destructor.h"
#include "absl/base/nullability.h"
#include "absl/functional/bind_front.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_format.h"
#include "absl/strings/string_view.h"
#include "checker/internal/builtins_arena.h"
#include "checker/type_checker_builder.h"
#include "common/decl.h"
#include "common/type.h"
#include "common/value.h"
#include "compiler/compiler.h"
#include "eval/public/cel_function_registry.h"
#include "eval/public/cel_options.h"
#include "internal/casts.h"
#include "internal/re2_options.h"
#include "internal/status_macros.h"
#include "internal/utf8.h"
#include "runtime/function_adapter.h"
#include "runtime/function_registry.h"
#include "runtime/internal/runtime_friend_access.h"
#include "runtime/internal/runtime_impl.h"
#include "runtime/runtime_builder.h"
#include "validator/regex_validator.h"
#include "validator/validator.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"
#include "re2/re2.h"

namespace cel::extensions {
namespace {

using ::cel::checker_internal::BuiltinsArena;

Value Extract(int regex_max_program_size, const StringValue& target,
              const StringValue& regex,
              const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
              google::protobuf::MessageFactory* absl_nonnull message_factory,
              google::protobuf::Arena* absl_nonnull arena) {
  std::string target_scratch;
  std::string regex_scratch;
  absl::string_view target_view = target.ToStringView(&target_scratch);
  absl::string_view regex_view = regex.ToStringView(&regex_scratch);
  RE2 re2(regex_view, cel::internal::MakeRE2Options());
  CEL_RETURN_IF_ERROR(cel::internal::CheckRE2(re2, regex_max_program_size))
      .With(ErrorValueReturn(arena));
  const int group_count = re2.NumberOfCapturingGroups();
  if (group_count > 1) {
    return ErrorValue::From(
        absl::InvalidArgumentError(absl::StrFormat(
            "regular expression has more than one capturing group: %s",
            regex_view)),
        arena);
  }

  // Space for the full match (\0) and the first capture group (\1).
  absl::string_view submatches[2];
  if (re2.Match(target_view, 0, target_view.length(), RE2::UNANCHORED,
                submatches, 2)) {
    // Return the capture group if it exists else return the full match.
    const absl::string_view result_view =
        (group_count == 1) ? submatches[1] : submatches[0];
    return OptionalValue::Of(StringValue::From(result_view, arena), arena);
  }

  return OptionalValue::None();
}

Value ExtractAll(int regex_max_program_size, const StringValue& target,
                 const StringValue& regex,
                 const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
                 google::protobuf::MessageFactory* absl_nonnull message_factory,
                 google::protobuf::Arena* absl_nonnull arena) {
  std::string target_scratch;
  std::string regex_scratch;
  absl::string_view target_view = target.ToStringView(&target_scratch);
  absl::string_view regex_view = regex.ToStringView(&regex_scratch);
  RE2 re2(regex_view, cel::internal::MakeRE2Options());
  CEL_RETURN_IF_ERROR(cel::internal::CheckRE2(re2, regex_max_program_size))
      .With(ErrorValueReturn(arena));
  const int group_count = re2.NumberOfCapturingGroups();
  if (group_count > 1) {
    return ErrorValue::From(
        absl::InvalidArgumentError(absl::StrFormat(
            "regular expression has more than one capturing group: %s",
            regex_view)),
        arena);
  }

  auto builder = NewListValueBuilder(arena);
  size_t pos = 0;

  // Space for the full match (\0) and the first capture group (\1).
  absl::string_view submatches[2];
  const int group_to_extract = (group_count == 1) ? 1 : 0;

  while (pos <= target_view.length() &&
         re2.Match(target_view, pos, target_view.length(), RE2::UNANCHORED,
                   submatches, group_count + 1)) {
    const absl::string_view& full_match = submatches[0];
    const absl::string_view& desired_capture = submatches[group_to_extract];
    const size_t match_end =
        static_cast<size_t>(full_match.data() - target_view.data()) +
        full_match.length();

    // Avoid infinite loops on zero-length matches.
    if (full_match.empty()) {
      if (match_end >= target_view.length()) {
        break;
      }
      pos = match_end + cel::internal::Utf8Decode(target_view.substr(match_end),
                                                  /*code_point=*/nullptr);
      continue;
    }

    if (group_count == 1 && desired_capture.empty()) {
      pos = match_end;
      continue;
    }

    absl::Status status =
        builder->Add(StringValue::From(desired_capture, arena));
    if (!status.ok()) {
      return ErrorValue::From(status, arena);
    }
    pos = match_end;
  }

  return std::move(*builder).Build();
}

Value ReplaceAll(int regex_max_program_size, const StringValue& target,
                 const StringValue& regex, const StringValue& replacement,
                 const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
                 google::protobuf::MessageFactory* absl_nonnull message_factory,
                 google::protobuf::Arena* absl_nonnull arena) {
  std::string target_scratch;
  std::string regex_scratch;
  std::string replacement_scratch;
  absl::string_view target_view = target.ToStringView(&target_scratch);
  absl::string_view regex_view = regex.ToStringView(&regex_scratch);
  absl::string_view replacement_view =
      replacement.ToStringView(&replacement_scratch);
  RE2 re2(regex_view, cel::internal::MakeRE2Options());
  CEL_RETURN_IF_ERROR(cel::internal::CheckRE2(re2, regex_max_program_size))
      .With(ErrorValueReturn(arena));
  std::string error_string;
  if (!re2.CheckRewriteString(replacement_view, &error_string)) {
    return ErrorValue::From(
        absl::InvalidArgumentError(
            absl::StrFormat("invalid replacement string: %s", error_string)),
        arena);
  }

  std::string output(target_view);
  RE2::GlobalReplace(&output, re2, replacement_view);

  return StringValue::From(std::move(output), arena);
}

Value ReplaceN(int regex_max_program_size, const StringValue& target,
               const StringValue& regex, const StringValue& replacement,
               int64_t count,
               const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
               google::protobuf::MessageFactory* absl_nonnull message_factory,
               google::protobuf::Arena* absl_nonnull arena) {
  if (count == 0) {
    return target;
  }
  if (count < 0) {
    return ReplaceAll(regex_max_program_size, target, regex, replacement,
                      descriptor_pool, message_factory, arena);
  }

  std::string target_scratch;
  std::string regex_scratch;
  std::string replacement_scratch;
  absl::string_view target_view = target.ToStringView(&target_scratch);
  absl::string_view regex_view = regex.ToStringView(&regex_scratch);
  absl::string_view replacement_view =
      replacement.ToStringView(&replacement_scratch);
  RE2 re2(regex_view, cel::internal::MakeRE2Options());
  CEL_RETURN_IF_ERROR(cel::internal::CheckRE2(re2, regex_max_program_size))
      .With(ErrorValueReturn(arena));
  std::string error_string;
  if (!re2.CheckRewriteString(replacement_view, &error_string)) {
    return ErrorValue::From(
        absl::InvalidArgumentError(
            absl::StrFormat("invalid replacement string: %s", error_string)),
        arena);
  }

  std::string output;
  size_t pos = 0;
  std::optional<size_t> last_end;
  int64_t replaced_count = 0;
  // RE2's Rewrite only supports substitutions for groups \0 through \9.
  absl::string_view match[10];
  const int nmatch = std::min(9, re2.NumberOfCapturingGroups()) + 1;

  while (replaced_count < count && pos <= target_view.length() &&
         re2.Match(target_view, pos, target_view.length(), RE2::UNANCHORED,
                   match, nmatch)) {
    const absl::string_view full_match = match[0];
    const size_t match_start =
        static_cast<size_t>(full_match.data() - target_view.data());
    const size_t match_end = match_start + full_match.length();

    if (pos < match_start) {
      output.append(target_view, pos, match_start - pos);
    }

    if (last_end.has_value() && match_start == *last_end &&
        full_match.empty()) {
      // Disallow an empty match immediately following the previous match:
      // advance past one UTF-8 code point without rewriting or counting it
      // (matching RE2::GlobalReplace behavior).
      if (pos >= target_view.length()) {
        break;
      }
      const size_t code_units = cel::internal::Utf8Decode(
          target_view.substr(pos), /*code_point=*/nullptr);
      output.append(target_view, pos, code_units);
      pos += code_units;
      continue;
    }

    if (!re2.Rewrite(&output, replacement_view, match, nmatch)) {
      // This should ideally not happen given CheckRewriteString passed
      return ErrorValue::From(
          absl::InternalError("rewrite failed unexpectedly"), arena);
    }

    pos = match_end;
    last_end = match_end;
    ++replaced_count;
  }

  if (pos < target_view.length()) {
    output.append(target_view, pos);
  }

  return StringValue::From(std::move(output), arena);
}

absl::Status RegisterRegexExtensionFunctions(FunctionRegistry& registry,
                                             bool disable_extract,
                                             int regex_max_program_size) {
  // Overload IDs from decls
  static constexpr absl::string_view kRegexExtractStringString = "regex_extract_string_string";
  static constexpr absl::string_view kRegexExtractAllStringString = "regex_extractAll_string_string";
  static constexpr absl::string_view kRegexReplaceStringStringString = "regex_replace_string_string_string";
  static constexpr absl::string_view kRegexReplaceStringStringStringInt = "regex_replace_string_string_string_int";

  if (!disable_extract) {
    CEL_RETURN_IF_ERROR((
        BinaryFunctionAdapter<absl::StatusOr<Value>, StringValue, StringValue>::
            RegisterGlobalOverload(
                "regex.extract",
                kRegexExtractStringString,
                absl::bind_front(&Extract, regex_max_program_size), registry)));
  }
  CEL_RETURN_IF_ERROR(
      (BinaryFunctionAdapter<absl::StatusOr<Value>, StringValue, StringValue>::
           RegisterGlobalOverload(
               "regex.extractAll",
               kRegexExtractAllStringString,
               absl::bind_front(&ExtractAll, regex_max_program_size),
               registry)));
  CEL_RETURN_IF_ERROR(
      (TernaryFunctionAdapter<
          absl::StatusOr<Value>, StringValue, StringValue,
          StringValue>::RegisterGlobalOverload("regex.replace",
                                               kRegexReplaceStringStringString,
                                               absl::bind_front(
                                                   &ReplaceAll,
                                                   regex_max_program_size),
                                               registry)));
  CEL_RETURN_IF_ERROR(
      (QuaternaryFunctionAdapter<absl::StatusOr<Value>, StringValue,
                                 StringValue, StringValue, int64_t>::
           RegisterGlobalOverload(
               "regex.replace",
               kRegexReplaceStringStringStringInt,
               absl::bind_front(&ReplaceN, regex_max_program_size), registry)));
  return absl::OkStatus();
}

const Type& OptionalStringType() {
  static absl::NoDestructor<Type> kInstance(
      OptionalType(BuiltinsArena(), StringType()));
  return *kInstance;
}

const Type& ListStringType() {
  static absl::NoDestructor<Type> kInstance(
      ListType(BuiltinsArena(), StringType()));
  return *kInstance;
}

absl::Status RegisterRegexCheckerDecls(TypeCheckerBuilder& builder) {
  CEL_ASSIGN_OR_RETURN(
      FunctionDecl extract_decl,
      MakeFunctionDecl(
          "regex.extract",
          MakeOverloadDecl("regex_extract_string_string", OptionalStringType(),
                           StringType(), StringType())));

  CEL_ASSIGN_OR_RETURN(
      FunctionDecl extract_all_decl,
      MakeFunctionDecl(
          "regex.extractAll",
          MakeOverloadDecl("regex_extractAll_string_string", ListStringType(),
                           StringType(), StringType())));

  CEL_ASSIGN_OR_RETURN(
      FunctionDecl replace_decl,
      MakeFunctionDecl(
          "regex.replace",
          MakeOverloadDecl("regex_replace_string_string_string", StringType(),
                           StringType(), StringType(), StringType()),
          MakeOverloadDecl("regex_replace_string_string_string_int",
                           StringType(), StringType(), StringType(),
                           StringType(), IntType())));

  CEL_RETURN_IF_ERROR(builder.AddFunction(extract_decl));
  CEL_RETURN_IF_ERROR(builder.AddFunction(extract_all_decl));
  CEL_RETURN_IF_ERROR(builder.AddFunction(replace_decl));
  return absl::OkStatus();
}

}  // namespace

absl::Status RegisterRegexExtensionFunctions(RuntimeBuilder& builder) {
  auto& runtime = cel::internal::down_cast<runtime_internal::RuntimeImpl&>(
      runtime_internal::RuntimeFriendAccess::GetMutableRuntime(builder));
  if (!runtime.expr_builder().optional_types_enabled()) {
    return absl::InvalidArgumentError(
        "regex extensions requires the optional types to be enabled");
  }
  if (runtime.expr_builder().options().enable_regex) {
    CEL_RETURN_IF_ERROR(RegisterRegexExtensionFunctions(
        builder.function_registry(),
        /*disable_extract=*/false,
        runtime.expr_builder().options().regex_max_program_size));
  }
  return absl::OkStatus();
}

absl::Status RegisterRegexExtensionFunctions(
    google::api::expr::runtime::CelFunctionRegistry* registry,
    const google::api::expr::runtime::InterpreterOptions& options) {
  if (options.enable_regex) {
    return RegisterRegexExtensionFunctions(registry->InternalGetRegistry(),
                                           /*disable_extract=*/true,
                                           options.regex_max_program_size);
  }
  return absl::OkStatus();
}

CheckerLibrary RegexExtCheckerLibrary() {
  return {.id = "cel.lib.ext.regex", .configure = RegisterRegexCheckerDecls};
}

CompilerLibrary RegexExtCompilerLibrary() {
  return CompilerLibrary::FromCheckerLibrary(RegexExtCheckerLibrary());
}

Validation RegexExtValidator() {
  return RegexPatternValidator(
      /*id=*/"",
      {{"regex.extract", 1}, {"regex.extractAll", 1}, {"regex.replace", 1}});
}

}  // namespace cel::extensions
