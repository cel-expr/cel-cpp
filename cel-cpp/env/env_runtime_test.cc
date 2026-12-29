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

#include "cel-cpp/env/env_runtime.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/native_type.h"
#include "cel-cpp/common/source.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/type_introspector.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/env/config.h"
#include "cel-cpp/env/env.h"
#include "cel-cpp/env/env_std_extensions.h"
#include "cel-cpp/env/env_yaml.h"
#include "cel-cpp/env/runtime_std_extensions.h"
#include "cel-cpp/extensions/math_ext.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/internal/testing_descriptor_pool.h"
#include "cel-cpp/runtime/activation.h"
#include "cel-cpp/runtime/runtime.h"
#include "cel-cpp/runtime/runtime_builder.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"

namespace cel {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::testing::Bool;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Values;
using ::testing::ValuesIn;

struct TestCase {
  std::string config_yaml;
  std::string expr;
  bool expected_to_fail = false;
};

class EnvRuntimeTest : public testing::TestWithParam<TestCase> {};

TEST_P(EnvRuntimeTest, EndToEnd) {
  const TestCase& param = GetParam();
  auto descriptor_pool = cel::internal::GetSharedTestingDescriptorPool();
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(param.config_yaml));

  Env env;
  env.SetDescriptorPool(descriptor_pool);
  RegisterStandardExtensions(env);
  env.SetConfig(config);

  EnvRuntime env_runtime;
  env_runtime.SetDescriptorPool(descriptor_pool);
  RegisterStandardExtensions(env_runtime);
  env_runtime.SetConfig(config);

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  std::unique_ptr<Ast> ast;
  if (!param.expected_to_fail) {
    ASSERT_OK_AND_ASSIGN(ValidationResult result,
                         compiler->Compile(param.expr));
    EXPECT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
    ASSERT_OK_AND_ASSIGN(ast, result.ReleaseAst());
  } else {
    // Bypass type checking to allow compilation to succeed since we expect the
    // runtime to fail.
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Source> source,
                         NewSource(param.expr, ""));
    ASSERT_OK_AND_ASSIGN(ast, compiler->GetParser().Parse(*source));
  }
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Runtime> runtime,
                       env_runtime.NewRuntime());

  absl::StatusOr<std::unique_ptr<Program>> program_or =
      runtime->CreateProgram(std::move(ast));
  if (param.expected_to_fail) {
    EXPECT_THAT(program_or, StatusIs(absl::StatusCode::kInvalidArgument))
        << " expr: " << param.expr;
    return;
  }

  ASSERT_THAT(program_or, IsOk()) << " expr: " << param.expr;

  std::unique_ptr<Program> program = *std::move(program_or);
  ASSERT_NE(program, nullptr);

  google::protobuf::Arena arena;
  Activation activation;
  ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
  EXPECT_TRUE(value.GetBool()) << " expr: " << param.expr;
}

std::vector<TestCase> GetEnvRuntimeTestCases() {
  return {
      TestCase{
          .config_yaml = R"yaml(
                extensions:
                - name: "encoders"
              )yaml",
          .expr = "base64.encode(b'hello') == 'aGVsbG8='",
      },
      TestCase{
          .config_yaml = R"yaml(
                extensions:
                - name: "encoders"
                - name: "optional"
              )yaml",
          .expr = "base64.encode(b'hello') == 'aGVsbG8=' && "
                  "optional.of(1).hasValue()",
      },
      TestCase{
          .config_yaml = R"yaml(
                extensions:
                - name: "encoders"
              )yaml",
          .expr = "base64.encode(b'hello') == 'aGVsbG8=' && "
                  "optional.of(1).hasValue()",
          .expected_to_fail = true,
      },
      TestCase{
          .config_yaml = R"yaml(
                stdlib:
                  disabled: true
              )yaml",
          .expr = "1 + 2 == 3",
          .expected_to_fail = true,
      },
      TestCase{
          .config_yaml = R"yaml(
                stdlib:
                  disabled: true
                extensions:
                - name: "encoders"
              )yaml",
          .expr = "base64.encode(b'hello') == 'aGVsbG8=' && "
                  "1 + 2 == 3",
          .expected_to_fail = true,
      },
      TestCase{
          .config_yaml = R"yaml(
                variables:
                - name: "x"
                  type: "int"
                  value: 42
              )yaml",
          .expr = "x == 42",
      },
      TestCase{
          .config_yaml = R"yaml(
                extensions:
                - name: "network"
              )yaml",
          .expr = "type(ip('192.168.0.1')) == net.IP && "
                  "cidr('10.0.0.0/8').containsIP('10.0.0.1')",
      },
      TestCase{
          .config_yaml = R"yaml(
                extensions:
                - name: "cel.lib.ext.network"
                  version: 1
              )yaml",
          .expr = "cidr('192.168.0.1/24').masked() == cidr('192.168.0.0/24')",
      },
  };
}

INSTANTIATE_TEST_SUITE_P(EnvRuntimeTest, EnvRuntimeTest,
                         ValuesIn(GetEnvRuntimeTestCases()));

TEST(EnvRuntimeTest, RegisterExtensionFunctions) {
  auto descriptor_pool = cel::internal::GetSharedTestingDescriptorPool();
  Config config;
  ASSERT_THAT(config.AddExtensionConfig("math", 2), IsOk());

  Env env;
  env.SetDescriptorPool(descriptor_pool);
  RegisterStandardExtensions(env);
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       compiler->Compile("math.sqrt(4) == 2.0"));
  EXPECT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, result.ReleaseAst());

  EnvRuntime env_runtime;
  env_runtime.SetDescriptorPool(descriptor_pool);
  env_runtime.RegisterExtensionFunctions(
      "cel.lib.math", "math", 2,
      [](cel::RuntimeBuilder& runtime_builder,
         const cel::RuntimeOptions& opts) -> absl::Status {
        return cel::extensions::RegisterMathExtensionFunctions(
            runtime_builder.function_registry(), opts, 2);
      });
  env_runtime.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Runtime> runtime,
                       env_runtime.NewRuntime());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       runtime->CreateProgram(std::move(ast)));
  ASSERT_NE(program, nullptr);

  google::protobuf::Arena arena;
  Activation activation;
  ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
  EXPECT_TRUE(value.GetBool());
}

// An opaque value whose runtime type is the type-erased (unparameterized)
// opaque type named `type_name`.
class TestOpaqueValue final : public OpaqueValueInterface {
 public:
  TestOpaqueValue(google::protobuf::Arena* absl_nonnull arena,
                  absl::string_view type_name)
      : type_name_(type_name), runtime_type_(arena, type_name_, {}) {}

 private:
  std::string DebugString() const override { return type_name_; }

  absl::string_view GetTypeName() const override { return type_name_; }

  OpaqueType GetRuntimeType() const override { return runtime_type_; }

  absl::Status Equal(const OpaqueValue& other,
                     const google::protobuf::DescriptorPool* absl_nonnull descriptor_pool,
                     google::protobuf::MessageFactory* absl_nonnull message_factory,
                     google::protobuf::Arena* absl_nonnull arena,
                     Value* absl_nonnull result) const override {
    *result = BoolValue(false);
    return absl::OkStatus();
  }

  OpaqueValue Clone(google::protobuf::Arena* absl_nonnull arena) const override {
    return OpaqueValue(this, arena);
  }

  NativeTypeId GetNativeTypeId() const override {
    return NativeTypeId::For<TestOpaqueValue>();
  }

  const std::string type_name_;
  const OpaqueType runtime_type_;
};

Config MakeDeclaredTypesConfig() {
  Config config;
  EXPECT_THAT(config.AddTypeConfig({.kind = Config::TypeConfig::Kind::kOpaque,
                                    .type_info = {.name = "foo.Bar"}}),
              IsOk());
  EXPECT_THAT(
      config.AddTypeConfig(
          {.kind = Config::TypeConfig::Kind::kOpaque,
           .type_info = {.name = "foo.Baz",
                         .params = {{.name = "K", .is_type_param = true},
                                    {.name = "V", .is_type_param = true}}}}),
      IsOk());
  EXPECT_THAT(config.AddVariableConfig(
                  {.name = "bar", .type_info = {.name = "foo.Bar"}}),
              IsOk());
  EXPECT_THAT(
      config.AddVariableConfig(
          {.name = "baz",
           .type_info = {.name = "foo.Baz",
                         .params = {{.name = "int"}, {.name = "string"}}}}),
      IsOk());
  return config;
}

class DeclaredTypesTest : public testing::TestWithParam<std::string> {};

TEST_P(DeclaredTypesTest, EndToEnd) {
  const std::string& expr = GetParam();
  auto descriptor_pool = cel::internal::GetSharedTestingDescriptorPool();
  Config config = MakeDeclaredTypesConfig();

  Env env;
  env.SetDescriptorPool(descriptor_pool);
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  ASSERT_OK_AND_ASSIGN(ValidationResult result, compiler->Compile(expr));
  ASSERT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, result.ReleaseAst());

  EnvRuntime env_runtime;
  env_runtime.SetDescriptorPool(descriptor_pool);
  env_runtime.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Runtime> runtime,
                       env_runtime.NewRuntime());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       runtime->CreateProgram(std::move(ast)));

  google::protobuf::Arena arena;
  TestOpaqueValue bar(&arena, "foo.Bar");
  TestOpaqueValue baz(&arena, "foo.Baz");
  Activation activation;
  activation.InsertOrAssignValue("bar", OpaqueValue(&bar, &arena));
  activation.InsertOrAssignValue("baz", OpaqueValue(&baz, &arena));
  ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
  ASSERT_TRUE(value.IsBool()) << " expr: " << expr << " value: " << value;
  EXPECT_TRUE(value.GetBool()) << " expr: " << expr;
}

INSTANTIATE_TEST_SUITE_P(DeclaredTypesTest, DeclaredTypesTest,
                         Values("type(bar) == foo.Bar", "type(baz) == foo.Baz",
                                "type(bar) != foo.Baz", "type(baz) != foo.Bar",
                                "foo.Bar == foo.Bar", "foo.Bar != foo.Baz",
                                "type(foo.Bar) == type",
                                "type(foo.Baz) == type"));

TEST(DeclaredTypesTest, RuntimeOutlivesEnvRuntime) {
  auto descriptor_pool = cel::internal::GetSharedTestingDescriptorPool();
  std::unique_ptr<Runtime> runtime;
  std::unique_ptr<Runtime> other_runtime;
  {
    EnvRuntime env_runtime;
    env_runtime.SetDescriptorPool(descriptor_pool);
    env_runtime.SetConfig(MakeDeclaredTypesConfig());
    // Each runtime owns its own copy of the declared types.
    ASSERT_OK_AND_ASSIGN(runtime, env_runtime.NewRuntime());
    ASSERT_OK_AND_ASSIGN(other_runtime, env_runtime.NewRuntime());
  }
  other_runtime.reset();

  Env env;
  env.SetDescriptorPool(descriptor_pool);
  env.SetConfig(MakeDeclaredTypesConfig());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       compiler->Compile("foo.Bar == foo.Bar && "
                                         "foo.Bar != foo.Baz"));
  ASSERT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, result.ReleaseAst());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       runtime->CreateProgram(std::move(ast)));

  google::protobuf::Arena arena;
  Activation activation;
  ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
  ASSERT_TRUE(value.IsBool()) << value;
  EXPECT_TRUE(value.GetBool());
}

// Dotted variable names must keep resolving to variables regardless of
// whether declared types enable qualified type identifiers.
class DottedVariableTest : public testing::TestWithParam<bool> {};

TEST_P(DottedVariableTest, ResolvesVariable) {
  const bool with_declared_types = GetParam();
  auto descriptor_pool = cel::internal::GetSharedTestingDescriptorPool();
  Config config;
  if (with_declared_types) {
    ASSERT_THAT(config.AddTypeConfig({.kind = Config::TypeConfig::Kind::kOpaque,
                                      .type_info = {.name = "foo.Bar"}}),
                IsOk());
  }
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "foo.qux", .type_info = {.name = "int"}}),
              IsOk());

  Env env;
  env.SetDescriptorPool(descriptor_pool);
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       compiler->Compile("foo.qux == 1"));
  ASSERT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, result.ReleaseAst());

  EnvRuntime env_runtime;
  env_runtime.SetDescriptorPool(descriptor_pool);
  env_runtime.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Runtime> runtime,
                       env_runtime.NewRuntime());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       runtime->CreateProgram(std::move(ast)));

  google::protobuf::Arena arena;
  Activation activation;
  activation.InsertOrAssignValue("foo.qux", IntValue(1));
  ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
  ASSERT_TRUE(value.IsBool()) << value;
  EXPECT_TRUE(value.GetBool());
}

INSTANTIATE_TEST_SUITE_P(DottedVariableTest, DottedVariableTest, Bool());

// Serves the opaque type `my.Custom`.
class CustomTypeIntrospector : public TypeIntrospector {
 public:
  explicit CustomTypeIntrospector(OpaqueType type) : type_(type) {}

 private:
  absl::StatusOr<std::optional<Type>> FindTypeImpl(
      absl::string_view name) const override {
    if (name == type_.name()) {
      return Type(type_);
    }
    return std::nullopt;
  }

  OpaqueType type_;
};

TEST(EnvRuntimeTest, CustomTypeRegisteredWithRuntimeBuilder) {
  auto descriptor_pool = cel::internal::GetSharedTestingDescriptorPool();
  // Outlives the runtime, which references the custom type.
  google::protobuf::Arena type_arena;
  const OpaqueType custom_type(&type_arena, "my.Custom", {});
  Config config;
  ASSERT_THAT(config.AddVariableConfig(
                  {.name = "c", .type_info = {.name = "my.Custom"}}),
              IsOk());

  Env env;
  env.SetDescriptorPool(descriptor_pool);
  env.AddTypeIntrospector(
      std::make_shared<CustomTypeIntrospector>(custom_type));
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       compiler->Compile("type(c) == my.Custom"));
  ASSERT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, result.ReleaseAst());

  EnvRuntime env_runtime;
  env_runtime.SetDescriptorPool(descriptor_pool);
  env_runtime.SetConfig(config);
  env_runtime.mutable_runtime_options().enable_qualified_type_identifiers =
      true;
  ASSERT_OK_AND_ASSIGN(RuntimeBuilder runtime_builder,
                       env_runtime.CreateRuntimeBuilder());
  ASSERT_THAT(runtime_builder.type_registry().RegisterType(custom_type),
              IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Runtime> runtime,
                       std::move(runtime_builder).Build());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       runtime->CreateProgram(std::move(ast)));

  google::protobuf::Arena arena;
  TestOpaqueValue c(&arena, "my.Custom");
  Activation activation;
  activation.InsertOrAssignValue("c", OpaqueValue(&c, &arena));
  ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
  ASSERT_TRUE(value.IsBool()) << value;
  EXPECT_TRUE(value.GetBool());
}

TEST(EnvRuntimeTest, DeclaredTypeWithReservedWordSegmentEvaluates) {
  auto descriptor_pool = cel::internal::GetSharedTestingDescriptorPool();
  Config config;
  ASSERT_THAT(
      config.AddTypeConfig({.kind = Config::TypeConfig::Kind::kOpaque,
                            .type_info = {.name = "com.example.package.Foo"}}),
      IsOk());
  ASSERT_THAT(
      config.AddVariableConfig(
          {.name = "x", .type_info = {.name = "com.example.package.Foo"}}),
      IsOk());

  Env env;
  env.SetDescriptorPool(descriptor_pool);
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());
  ASSERT_OK_AND_ASSIGN(
      ValidationResult result,
      compiler->Compile("type(x) == com.example.`package`.Foo"));
  ASSERT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, result.ReleaseAst());

  EnvRuntime env_runtime;
  env_runtime.SetDescriptorPool(descriptor_pool);
  env_runtime.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Runtime> runtime,
                       env_runtime.NewRuntime());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       runtime->CreateProgram(std::move(ast)));

  google::protobuf::Arena arena;
  TestOpaqueValue x(&arena, "com.example.package.Foo");
  Activation activation;
  activation.InsertOrAssignValue("x", OpaqueValue(&x, &arena));
  ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
  ASSERT_TRUE(value.IsBool()) << value;
  EXPECT_TRUE(value.GetBool());
}

TEST(EnvRuntimeTest, DeclaredTypeConflictingWithProtoMessageErrors) {
  auto descriptor_pool = cel::internal::GetSharedTestingDescriptorPool();
  Config config;
  ASSERT_THAT(
      config.AddTypeConfig(
          {.kind = Config::TypeConfig::Kind::kOpaque,
           .type_info = {.name = "cel.expr.conformance.proto3.TestAllTypes"}}),
      IsOk());

  EnvRuntime env_runtime;
  env_runtime.SetDescriptorPool(descriptor_pool);
  env_runtime.SetConfig(config);
  EXPECT_THAT(
      env_runtime.NewRuntime(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Declared type "
                         "'cel.expr.conformance.proto3.TestAllTypes' conflicts "
                         "with an existing type")));
}

TEST(EnvRuntimeTest, DeclaredTypeConflictingWithProtoEnumErrors) {
  auto descriptor_pool = cel::internal::GetSharedTestingDescriptorPool();
  Config config;
  ASSERT_THAT(
      config.AddTypeConfig(
          {.kind = Config::TypeConfig::Kind::kOpaque,
           .type_info = {.name = "cel.expr.conformance.proto3.TestAllTypes."
                                 "NestedEnum"}}),
      IsOk());

  EnvRuntime env_runtime;
  env_runtime.SetDescriptorPool(descriptor_pool);
  env_runtime.SetConfig(config);
  EXPECT_THAT(
      env_runtime.NewRuntime(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Declared type "
                         "'cel.expr.conformance.proto3.TestAllTypes.NestedEnum'"
                         " conflicts with an existing type")));
}

TEST(EnvRuntimeTest, DeclaredTypeConflictingWithProtoEnumValueErrors) {
  auto descriptor_pool = cel::internal::GetSharedTestingDescriptorPool();
  Config config;
  ASSERT_THAT(
      config.AddTypeConfig(
          {.kind = Config::TypeConfig::Kind::kOpaque,
           .type_info = {.name = "cel.expr.conformance.proto3.TestAllTypes."
                                 "NestedEnum.BAR"}}),
      IsOk());

  EnvRuntime env_runtime;
  env_runtime.SetDescriptorPool(descriptor_pool);
  env_runtime.SetConfig(config);
  EXPECT_THAT(
      env_runtime.NewRuntime(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Declared type "
                         "'cel.expr.conformance.proto3.TestAllTypes.NestedEnum."
                         "BAR' conflicts with an existing enum constant")));
}

TEST(EnvRuntimeTest, DeclaredTypeConflictingWithWellKnownEnumValueErrors) {
  Config config;
  ASSERT_THAT(
      config.AddTypeConfig(
          {.kind = Config::TypeConfig::Kind::kOpaque,
           .type_info = {.name = "google.protobuf.NullValue.NULL_VALUE"}}),
      IsOk());

  EnvRuntime env_runtime;
  env_runtime.SetDescriptorPool(
      cel::internal::GetSharedTestingDescriptorPool());
  env_runtime.SetConfig(config);
  EXPECT_THAT(
      env_runtime.NewRuntime(),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Declared type 'google.protobuf.NullValue.NULL_VALUE' "
                         "conflicts with an existing enum constant")));
}

TEST(EnvRuntimeTest, DeclaredTypeLoadedFromYamlWithContainerEvaluates) {
  ASSERT_OK_AND_ASSIGN(Config config, EnvConfigFromYaml(R"yaml(
    container: foo
    types:
      - name: foo.Bar
        kind: opaque
    variables:
      - name: bar
        type_name: foo.Bar
  )yaml"));

  auto descriptor_pool = cel::internal::GetSharedTestingDescriptorPool();
  Env env;
  env.SetDescriptorPool(descriptor_pool);
  env.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, env.NewCompiler());

  EnvRuntime env_runtime;
  env_runtime.SetDescriptorPool(descriptor_pool);
  env_runtime.SetConfig(config);
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Runtime> runtime,
                       env_runtime.NewRuntime());

  for (absl::string_view expr : {"type(bar) == Bar", "type(bar) == foo.Bar"}) {
    ASSERT_OK_AND_ASSIGN(ValidationResult result, compiler->Compile(expr));
    ASSERT_THAT(result.GetIssues(), IsEmpty()) << result.FormatError();
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, result.ReleaseAst());
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                         runtime->CreateProgram(std::move(ast)));

    google::protobuf::Arena arena;
    TestOpaqueValue bar(&arena, "foo.Bar");
    Activation activation;
    activation.InsertOrAssignValue("bar", OpaqueValue(&bar, &arena));
    ASSERT_OK_AND_ASSIGN(Value value, program->Evaluate(&arena, activation));
    ASSERT_TRUE(value.IsBool()) << value;
    EXPECT_TRUE(value.GetBool()) << expr;
  }
}

}  // namespace
}  // namespace cel
