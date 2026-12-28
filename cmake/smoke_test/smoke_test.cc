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

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/minimal_descriptor_pool.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/compiler/compiler_factory.h"
#include "cel-cpp/compiler/standard_library.h"
#include "cel-cpp/runtime/activation.h"
#include "cel-cpp/runtime/runtime.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "cel-cpp/runtime/standard_runtime_builder_factory.h"
#include "google/protobuf/arena.h"

namespace {

absl::Status RunSmokeTest() {
  const auto* descriptor_pool = cel::GetMinimalDescriptorPool();

  // 1. Configure compiler with standard library + typed variables.
  auto compiler_builder_or = cel::NewCompilerBuilder(descriptor_pool);
  if (!compiler_builder_or.ok()) return compiler_builder_or.status();
  auto& compiler_builder = *compiler_builder_or;

  if (auto s = compiler_builder->AddLibrary(cel::StandardCompilerLibrary());
      !s.ok()) {
    return s;
  }
  auto& checker_builder = compiler_builder->GetCheckerBuilder();
  if (auto s = checker_builder.AddVariable(
          cel::MakeVariableDecl("x", cel::IntType()));
      !s.ok()) {
    return s;
  }
  if (auto s = checker_builder.AddVariable(
          cel::MakeVariableDecl("y", cel::IntType()));
      !s.ok()) {
    return s;
  }
  if (auto s = checker_builder.AddVariable(
          cel::MakeVariableDecl("name", cel::StringType()));
      !s.ok()) {
    return s;
  }

  auto compiler_or = compiler_builder->Build();
  if (!compiler_or.ok()) return compiler_or.status();

  // 2. Parse & type-check an expression exercising arithmetic + RE2 matches().
  auto validation_or =
      (*compiler_or)->Compile("x + y == 42 && name.matches('^cel-.*')");
  if (!validation_or.ok()) return validation_or.status();
  if (!validation_or->IsValid()) {
    return absl::InvalidArgumentError(validation_or->FormatError());
  }

  auto ast_or = validation_or->ReleaseAst();
  if (!ast_or.ok()) return ast_or.status();

  // 3. Build standard runtime & plan the compiled AST.
  cel::RuntimeOptions runtime_options;
  auto runtime_builder_or =
      cel::CreateStandardRuntimeBuilder(descriptor_pool, runtime_options);
  if (!runtime_builder_or.ok()) return runtime_builder_or.status();

  auto runtime_or = std::move(*runtime_builder_or).Build();
  if (!runtime_or.ok()) return runtime_or.status();

  auto program_or = (*runtime_or)->CreateProgram(std::move(*ast_or));
  if (!program_or.ok()) return program_or.status();

  // 4. Evaluate with an activation and verify result == true.
  google::protobuf::Arena arena;
  cel::Activation activation;
  activation.InsertOrAssignValue("x", cel::IntValue(19));
  activation.InsertOrAssignValue("y", cel::IntValue(23));
  activation.InsertOrAssignValue(
      "name", cel::StringValue::From("cel-cmake-smoke", &arena));

  auto result_or = (*program_or)->Evaluate(&arena, activation);
  if (!result_or.ok()) return result_or.status();

  if (!result_or->IsBool() || !result_or->GetBool().NativeValue()) {
    return absl::InternalError("Expected boolean true result from CEL smoke test");
  }
  return absl::OkStatus();
}

}  // namespace

int main() {
  absl::Status status = RunSmokeTest();
  if (!status.ok()) {
    std::cerr << "cel_cpp smoke test failed: " << status << std::endl;
    return EXIT_FAILURE;
  }
  std::cout << "cel_cpp smoke test passed!" << std::endl;
  return EXIT_SUCCESS;
}
