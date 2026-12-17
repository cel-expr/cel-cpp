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

#include "cel-cpp/compiler/compiler_factory.h"

#include <memory>
#include <utility>

#include "absl/memory/memory.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/checker/type_checker_builder_factory.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/parser/parser.h"
#include "cel-cpp/parser/parser_interface.h"
#include "cel-cpp/validator/validator.h"
#include "google/protobuf/descriptor.h"

namespace cel {

absl::StatusOr<std::unique_ptr<CompilerBuilder>> NewCompilerBuilder(
    std::shared_ptr<const google::protobuf::DescriptorPool> descriptor_pool,
    CompilerOptions options) {
  if (descriptor_pool == nullptr) {
    return absl::InvalidArgumentError("descriptor_pool must not be null");
  }
  CEL_ASSIGN_OR_RETURN(std::unique_ptr<TypeCheckerBuilder> type_checker_builder,
                       CreateTypeCheckerBuilder(std::move(descriptor_pool),
                                                options.checker_options));
  std::unique_ptr<ParserBuilder> parser_builder =
      NewParserBuilder(options.parser_options);

  return absl::WrapUnique(new CompilerBuilder(std::move(type_checker_builder),
                                              std::move(parser_builder),
                                              Validator(), options));
}

}  // namespace cel
