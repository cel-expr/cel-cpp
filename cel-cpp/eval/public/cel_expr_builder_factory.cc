/*
 * Copyright 2021 Google LLC
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      https://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "cel-cpp/eval/public/cel_expr_builder_factory.h"

#include <memory>
#include <utility>

#include "absl/base/nullability.h"
#include "absl/log/absl_log.h"
#include "absl/status/status.h"
#include "cel-cpp/common/kind.h"
#include "cel-cpp/common/memory.h"
#include "cel-cpp/eval/compiler/cel_expression_builder_flat_impl.h"
#include "cel-cpp/eval/compiler/comprehension_vulnerability_check.h"
#include "cel-cpp/eval/compiler/constant_folding.h"
#include "cel-cpp/eval/compiler/flat_expr_builder.h"
#include "cel-cpp/eval/compiler/qualified_reference_resolver.h"
#include "cel-cpp/eval/compiler/regex_precompilation_optimization.h"
#include "cel-cpp/eval/public/cel_expression.h"
#include "cel-cpp/eval/public/cel_function.h"
#include "cel-cpp/eval/public/cel_options.h"
#include "cel-cpp/extensions/select_optimization.h"
#include "cel-cpp/internal/noop_delete.h"
#include "cel-cpp/runtime/internal/runtime_env.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"

namespace google::api::expr::runtime {

namespace {

using ::cel::MemoryManagerRef;
using ::cel::extensions::CreateSelectOptimizationProgramOptimizer;
using ::cel::extensions::kCelAttribute;
using ::cel::extensions::kCelHasField;
using ::cel::extensions::SelectOptimizationAstUpdater;
using ::cel::runtime_internal::CreateConstantFoldingOptimizer;
using ::cel::runtime_internal::RuntimeEnv;

}  // namespace

std::unique_ptr<CelExpressionBuilder> CreateCelExpressionBuilder(
    const google::protobuf::DescriptorPool* descriptor_pool,
    google::protobuf::MessageFactory* message_factory,
    const InterpreterOptions& options) {
  if (descriptor_pool == nullptr) {
    ABSL_LOG(ERROR) << "Cannot pass nullptr as descriptor pool to "
                       "CreateCelExpressionBuilder";
    return nullptr;
  }

  cel::RuntimeOptions runtime_options = ConvertToRuntimeOptions(options);
  absl_nullable std::shared_ptr<google::protobuf::MessageFactory> shared_message_factory;
  if (message_factory != nullptr) {
    shared_message_factory = std::shared_ptr<google::protobuf::MessageFactory>(
        message_factory,
        cel::internal::NoopDeleteFor<google::protobuf::MessageFactory>());
  }
  auto env = std::make_shared<RuntimeEnv>(
      std::shared_ptr<const google::protobuf::DescriptorPool>(
          descriptor_pool,
          cel::internal::NoopDeleteFor<const google::protobuf::DescriptorPool>()),
      shared_message_factory);
  if (auto status = env->Initialize(); !status.ok()) {
    ABSL_LOG(ERROR) << "Failed to validate standard message types: "
                    << status.ToString();  // NOLINT: OSS compatibility
    return nullptr;
  }
  auto builder = std::make_unique<CelExpressionBuilderFlatImpl>(
      std::move(env), runtime_options);

  FlatExprBuilder& flat_expr_builder = builder->flat_expr_builder();

  flat_expr_builder.AddAstTransform(NewReferenceResolverExtension(
      (options.enable_qualified_identifier_rewrites)
          ? ReferenceResolverOption::kAlways
          : ReferenceResolverOption::kCheckedOnly));

  if (options.enable_comprehension_vulnerability_check) {
    builder->flat_expr_builder().AddProgramOptimizer(
        CreateComprehensionVulnerabilityCheck());
  }

  if (options.constant_folding) {
    std::shared_ptr<google::protobuf::Arena> shared_arena;
    if (options.constant_arena != nullptr) {
      shared_arena = std::shared_ptr<google::protobuf::Arena>(
          options.constant_arena,
          cel::internal::NoopDeleteFor<google::protobuf::Arena>());
    }
    builder->flat_expr_builder().AddProgramOptimizer(
        CreateConstantFoldingOptimizer(std::move(shared_arena),
                                       std::move(shared_message_factory)));
  }

  if (options.enable_regex_precompilation) {
    flat_expr_builder.AddProgramOptimizer(
        CreateRegexPrecompilationExtension(options.regex_max_program_size));
  }

  if (options.enable_select_optimization) {
    // Add AST transform to update select branches on a stored
    // CheckedExpression. This may already be performed by a type checker.
    flat_expr_builder.AddAstTransform(
        std::make_unique<SelectOptimizationAstUpdater>());
    // Add overloads for select optimization signature.
    // These are never bound, only used to prevent the builder from failing on
    // the overloads check.
    for (const auto& desc : {
             CelFunctionDescriptor(kCelAttribute, false,
                                   {cel::Kind::kAny, cel::Kind::kList}),
             CelFunctionDescriptor(
                 kCelAttribute, false,
                 {cel::Kind::kAny, cel::Kind::kList, cel::Kind::kAny}),
             CelFunctionDescriptor(kCelHasField, false,
                                   {cel::Kind::kAny, cel::Kind::kList}),
         }) {
      if (absl::Status status =
              builder->GetRegistry()->RegisterLazyFunction(desc);
          !status.ok()) {
        ABSL_LOG(ERROR) << "Failed to register " << desc.name() << ": "
                        << status;
      }
    }
    flat_expr_builder.enable_select_optimization();
    // Add runtime implementation.
    flat_expr_builder.AddProgramOptimizer(
        CreateSelectOptimizationProgramOptimizer());
  }

  return builder;
}

}  // namespace google::api::expr::runtime
