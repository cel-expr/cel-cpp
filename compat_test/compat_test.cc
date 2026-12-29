// Copyright 2026 Google LLC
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

#include <memory>
#include <utility>

#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "gmock/gmock.h"
#include "google/protobuf/arena.h"
#include "gtest/gtest.h"

#ifdef CEL_CPP_COMPAT_USE_NEW_INCLUDES
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/minimal_descriptor_pool.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/compiler/compiler_factory.h"
#include "cel-cpp/compiler/standard_library.h"
#include "cel-cpp/runtime/activation.h"
#include "cel-cpp/runtime/runtime.h"
#include "cel-cpp/runtime/runtime_builder.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "cel-cpp/runtime/standard_runtime_builder_factory.h"
#include "cel-cpp/validator/ast_depth_validator.h"
#else
#include "checker/validation_result.h"
#include "common/ast.h"
#include "common/decl.h"
#include "common/minimal_descriptor_pool.h"
#include "common/type.h"
#include "common/value.h"
#include "compiler/compiler.h"
#include "compiler/compiler_factory.h"
#include "compiler/standard_library.h"
#include "runtime/activation.h"
#include "runtime/runtime.h"
#include "runtime/runtime_builder.h"
#include "runtime/runtime_options.h"
#include "runtime/standard_runtime_builder_factory.h"
#include "validator/ast_depth_validator.h"
#endif

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::testing::IsTrue;

TEST(OssLayoutCompatTest, CompileValidateAndEvaluate) {
  absl::StatusOr<std::unique_ptr<CompilerBuilder>> builder =
      NewCompilerBuilder(GetMinimalDescriptorPool());
  ASSERT_THAT(builder, IsOk());
  ASSERT_THAT((*builder)->AddLibrary(StandardCompilerLibrary()), IsOk());
  ASSERT_THAT((*builder)->GetCheckerBuilder().AddVariable(
                  MakeVariableDecl("x", IntType())),
              IsOk());
  (*builder)->GetValidator().AddValidation(AstDepthValidator(4));

  absl::StatusOr<std::unique_ptr<Compiler>> compiler =
      (*std::move(builder))->Build();
  ASSERT_THAT(compiler, IsOk());

  // Valid expression passes type checking and depth validation.
  absl::StatusOr<ValidationResult> valid_result =
      (*compiler)->Compile("x + 1 == 42");
  ASSERT_THAT(valid_result, IsOk());
  ASSERT_TRUE(valid_result->IsValid()) << valid_result->FormatError();

  // Deeply nested expression fails AstDepthValidator(4).
  absl::StatusOr<ValidationResult> deep_result =
      (*compiler)->Compile("1 + (2 + (3 + (4 + 5)))");
  ASSERT_THAT(deep_result, IsOk());
  EXPECT_FALSE(deep_result->IsValid());

  RuntimeOptions options;
  absl::StatusOr<RuntimeBuilder> runtime_builder =
      CreateStandardRuntimeBuilder(GetMinimalDescriptorPool(), options);
  ASSERT_THAT(runtime_builder, IsOk());
  absl::StatusOr<std::unique_ptr<Runtime>> runtime =
      std::move(*runtime_builder).Build();
  ASSERT_THAT(runtime, IsOk());

  absl::StatusOr<std::unique_ptr<Ast>> ast = valid_result->ReleaseAst();
  ASSERT_THAT(ast, IsOk());
  absl::StatusOr<std::unique_ptr<Program>> program =
      (*runtime)->CreateProgram(std::move(*ast));
  ASSERT_THAT(program, IsOk());

  google::protobuf::Arena arena;
  Activation activation;
  activation.InsertOrAssignValue("x", IntValue(41));
  absl::StatusOr<Value> result = (*program)->Evaluate(&arena, activation);
  ASSERT_THAT(result, IsOk());
  ASSERT_TRUE(result->IsBool());
  EXPECT_THAT(result->GetBool().NativeValue(), IsTrue());
}

}  // namespace
}  // namespace cel
