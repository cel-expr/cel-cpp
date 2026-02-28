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

#include "extensions/network_ext.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "cel/expr/syntax.pb.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/cord_test_helpers.h"
#include "absl/strings/string_view.h"
#include "checker/standard_library.h"
#include "checker/validation_result.h"
#include "common/ast.h"
#include "common/decl.h"
#include "common/source.h"
#include "common/type.h"
#include "common/value.h"
#include "common/value_testing.h"
#include "compiler/compiler.h"
#include "compiler/compiler_factory.h"
#include "compiler/optional.h"
#include "extensions/protobuf/runtime_adapter.h"
#include "internal/status_macros.h"
#include "internal/testing.h"
#include "internal/testing_descriptor_pool.h"
#include "internal/testing_message_factory.h"
#include "parser/parser.h"
#include "runtime/activation.h"
#include "runtime/constant_folding.h"
#include "runtime/function_registry.h"
#include "runtime/optional_types.h"
#include "runtime/reference_resolver.h"
#include "runtime/runtime.h"
#include "runtime/runtime_builder.h"
#include "runtime/runtime_options.h"
#include "runtime/standard_runtime_builder_factory.h"
#include "validator/validator.h"
#include "google/protobuf/arena.h"

namespace cel::extensions {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::cel::test::BoolValueIs;
using ::cel::test::ErrorValueIs;
using ::cel::test::IntValueIs;
using ::cel::test::StringValueIs;
using ::cel::test::ValueMatcher;
using ::google::api::expr::parser::Parse;
using ::testing::AllOf;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Not;
using ::testing::TestWithParam;
using ::testing::ValuesIn;

absl::StatusOr<std::unique_ptr<Compiler>> CreateTestCompiler(
    int version = kNetworkExtensionLatestVersion,
    bool enable_optional = false) {
  CEL_ASSIGN_OR_RETURN(
      std::unique_ptr<CompilerBuilder> builder,
      NewCompilerBuilder(internal::GetTestingDescriptorPool()));
  CEL_RETURN_IF_ERROR(builder->AddLibrary(StandardCheckerLibrary()));
  if (enable_optional) {
    CEL_RETURN_IF_ERROR(builder->AddLibrary(OptionalCompilerLibrary()));
  }
  CEL_RETURN_IF_ERROR(builder->AddLibrary(NetworkCompilerLibrary(version)));
  return std::move(*builder).Build();
}

absl::StatusOr<std::unique_ptr<const Runtime>> CreateTestRuntime(
    int version = kNetworkExtensionLatestVersion,
    bool enable_constant_folding = false) {
  RuntimeOptions options;
  options.enable_qualified_type_identifiers = true;
  CEL_ASSIGN_OR_RETURN(RuntimeBuilder builder,
                       CreateStandardRuntimeBuilder(
                           internal::GetTestingDescriptorPool(), options));
  if (enable_constant_folding) {
    CEL_RETURN_IF_ERROR(EnableConstantFolding(builder));
  }
  CEL_RETURN_IF_ERROR(
      EnableReferenceResolver(builder, ReferenceResolverEnabled::kAlways));
  CEL_RETURN_IF_ERROR(EnableOptionalTypes(builder));
  CEL_RETURN_IF_ERROR(RegisterNetworkFunctions(builder, options, version));
  return std::move(builder).Build();
}

TEST(NetworkExtTest, TypeNamesAndIds) {
  EXPECT_EQ(kNetworkExtensionLatestVersion, 1);
  EXPECT_EQ(NetIpType().name(), "net.IP");
  EXPECT_EQ(NetCidrType().name(), "net.CIDR");
  EXPECT_EQ(NetworkCheckerLibrary().id, "cel.lib.ext.network");
  EXPECT_EQ(NetworkCheckerLibrary(0).id, "cel.lib.ext.network");
  EXPECT_EQ(NetworkCompilerLibrary().id, "cel.lib.ext.network");
  EXPECT_EQ(NetworkCompilerLibrary(0).id, "cel.lib.ext.network");
  EXPECT_EQ(NetworkValidator().id(), "cel.validator.network");
}

struct NetworkCheckerCase {
  std::string expr;
  std::string error_substr;
};

class NetworkExtCheckerTest : public TestWithParam<NetworkCheckerCase> {};

TEST_P(NetworkExtCheckerTest, CompileVersionsZeroAndLatest) {
  for (int version : {0, kNetworkExtensionLatestVersion}) {
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                         CreateTestCompiler(version));
    ASSERT_OK_AND_ASSIGN(ValidationResult result,
                         compiler->Compile(GetParam().expr));
    absl::string_view error_substr = GetParam().error_substr;
    EXPECT_EQ(result.IsValid(), error_substr.empty())
        << "version: " << version << " expr: " << GetParam().expr
        << " issues: " << result.FormatError();
    if (!error_substr.empty()) {
      EXPECT_THAT(result.FormatError(), HasSubstr(error_substr));
    }
  }
}

INSTANTIATE_TEST_SUITE_P(
    NetworkExtCheckerTest, NetworkExtCheckerTest,
    ValuesIn(std::vector<NetworkCheckerCase>{
        // All 17 functions / 21 overloads + net.IP / net.CIDR type variables.
        {"type(ip('192.168.0.1')) == net.IP"},
        {"type(cidr('192.168.0.0/24')) == net.CIDR"},
        {"isIP('192.168.0.1')"},
        {"isCIDR('192.168.0.0/24')"},
        {"ip.isCanonical('2001:db8::1')"},
        {"string(ip('192.168.0.1')) == '192.168.0.1'"},
        {"string(cidr('192.168.0.0/24')) == '192.168.0.0/24'"},
        {"string(42) == '42'"},
        {"ip('192.168.0.1').family() == 4"},
        {"ip('0.0.0.0').isUnspecified()"},
        {"ip('127.0.0.1').isLoopback()"},
        {"ip('8.8.8.8').isGlobalUnicast()"},
        {"ip('224.0.0.1').isLinkLocalMulticast()"},
        {"ip('169.254.1.1').isLinkLocalUnicast()"},
        {"cidr('192.168.0.1/24').ip() == ip('192.168.0.1')"},
        {"cidr('192.168.0.1/24').masked() == cidr('192.168.0.0/24')"},
        {"cidr('192.168.0.0/24').isMask()"},
        {"cidr('192.168.0.0/24').prefixLength() == 24"},
        {"cidr('192.168.0.0/24').containsIP(ip('192.168.0.1'))"},
        {"cidr('192.168.0.0/24').containsIP('192.168.0.1')"},
        {"cidr('192.168.0.0/24').containsCIDR(cidr('192.168.0.0/25'))"},
        {"cidr('192.168.0.0/24').containsCIDR('192.168.0.0/25')"},

        // Static type-mismatch errors.
        {"isIP(cidr('192.168.0.0/24'))",
         "found no matching overload for 'isIP' applied to '(net.CIDR)'"},
        {"ip('192.168.0.1') == cidr('192.168.0.1/32')",
         "found no matching overload for '_==_' applied to '(net.IP, "
         "net.CIDR)'"},
        {"ip('192.168.0.1').prefixLength()",
         "found no matching overload for 'prefixLength' applied to '(net.IP)'"},
        {"cidr('192.168.0.0/24').family()",
         "found no matching overload for 'family' applied to '(net.CIDR)'"},
        {"string(ip('192.168.0.1')) == 1",
         "found no matching overload for '_==_' applied to '(string, int)'"},
    }));

class NetworkExtValidatorTest : public TestWithParam<NetworkCheckerCase> {};

TEST_P(NetworkExtValidatorTest, ValidatesLiterals) {
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<CompilerBuilder> builder,
      NewCompilerBuilder(internal::GetTestingDescriptorPool()));
  ASSERT_THAT(builder->AddLibrary(StandardCheckerLibrary()), IsOk());
  ASSERT_THAT(builder->AddLibrary(NetworkCompilerLibrary()), IsOk());
  ASSERT_THAT(builder->GetCheckerBuilder().AddVariable(
                  MakeVariableDecl("addr", StringType())),
              IsOk());
  builder->GetValidator().AddValidation(NetworkValidator());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       std::move(*builder).Build());

  ASSERT_OK_AND_ASSIGN(ValidationResult result,
                       compiler->Compile(GetParam().expr));
  EXPECT_EQ(result.IsValid(), GetParam().error_substr.empty())
      << "Expression: " << GetParam().expr
      << " issues: " << result.FormatError();
  if (!GetParam().error_substr.empty()) {
    EXPECT_THAT(result.FormatError(), HasSubstr(GetParam().error_substr));
  }
}

INSTANTIATE_TEST_SUITE_P(
    NetworkExtValidatorTest, NetworkExtValidatorTest,
    ValuesIn(std::vector<NetworkCheckerCase>{
        {"ip('192.168.0.1')"},
        {"ip(addr)"},
        {"cidr('192.168.0.1/24').ip()"},
        {"cidr('2001:db8::/32')"},
        {"ip('192.168.0.1.0')", "invalid ip argument"},
        {"ip('fe80::1%en0')", "invalid ip argument"},
        {"ip('::ffff:192.168.0.1')", "invalid ip argument"},
        {"cidr('192.168.0.0/')", "invalid cidr argument"},
        {"cidr('10.0.0.0/08')", "invalid cidr argument"},
        {"cidr('::ffff:192.168.0.1/24')", "invalid cidr argument"},
    }));

TEST(NetworkExtValidatorRawAstTest, IgnoresNonStringAndMemberCalls) {
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<CompilerBuilder> builder,
      NewCompilerBuilder(internal::GetTestingDescriptorPool()));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       std::move(*builder).Build());
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<Source> source,
      NewSource("ip(123) == x.ip('invalid') && cidr('a', 'b')"));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast,
                       compiler->GetParser().Parse(*source));

  Validator validator;
  validator.AddValidation(NetworkValidator());
  Validator::ValidationOutput output = validator.Validate(*ast);
  EXPECT_TRUE(output.valid);
  EXPECT_THAT(output.issues, IsEmpty());
}

TEST(NetworkExtTest, RuntimeBindingsMatchCheckedCalls) {
  // Check the ID, call style and every argument, including opaque receivers.
  // The two string conversions have the same arity and runtime kind.
  for (int version : {0, kNetworkExtensionLatestVersion}) {
    SCOPED_TRACE(version);
    ASSERT_OK_AND_ASSIGN(auto compiler, CreateTestCompiler(version));
    RuntimeOptions options;
    options.enable_qualified_type_identifiers = true;
    options.enable_type_level_overload = true;
    ASSERT_OK_AND_ASSIGN(auto builder,
                         CreateStandardRuntimeBuilder(
                             internal::GetTestingDescriptorPool(), options));
    ASSERT_OK(RegisterNetworkFunctions(builder, options, version));
    for (absl::string_view expr : {
             "ip('10.0.0.1')",
             "cidr('10.0.0.0/8')",
             "string(ip('10.0.0.1'))",
             "string(cidr('10.0.0.0/8'))",
             "isIP('10.0.0.1')",
             "isCIDR('10.0.0.0/8')",
             "ip.isCanonical('10.0.0.1')",
             "ip('10.0.0.1').family()",
             "ip('10.0.0.1').isUnspecified()",
             "ip('10.0.0.1').isLoopback()",
             "ip('10.0.0.1').isGlobalUnicast()",
             "ip('10.0.0.1').isLinkLocalMulticast()",
             "ip('10.0.0.1').isLinkLocalUnicast()",
             "cidr('10.0.0.0/8').ip()",
             "cidr('10.0.0.0/8').masked()",
             "cidr('10.0.0.0/8').isMask()",
             "cidr('10.0.0.0/8').prefixLength()",
             "cidr('10.0.0.0/8').containsIP(ip('10.0.0.1'))",
             "cidr('10.0.0.0/8').containsIP('10.0.0.1')",
             "cidr('10.0.0.0/8').containsCIDR(cidr('10.0.0.0/16'))",
             "cidr('10.0.0.0/8').containsCIDR('10.0.0.0/16')",
         }) {
      SCOPED_TRACE(expr);
      google::protobuf::Arena arena;
      ASSERT_OK_AND_ASSIGN(auto checked,
                           compiler->Compile(expr, "<input>", &arena));
      ASSERT_TRUE(checked.IsValid()) << checked.FormatError();
      const auto& root = checked.GetAst()->root_expr();
      const auto* ref = checked.GetAst()->GetReference(root.id());
      ASSERT_NE(ref, nullptr);
      ASSERT_EQ(ref->overload_id().size(), 1);
      const auto& call = root.call_expr();
      const auto& id = ref->overload_id().front();
      auto binding = builder.function_registry().FindStaticOverloadById(
          call.function(), id);
      ASSERT_TRUE(binding.has_value()) << id;
      EXPECT_EQ(binding->descriptor.overload_id(), id);
      EXPECT_EQ(binding->descriptor.receiver_style(), call.has_target());
      const auto& types = checked.GetResolvedTypeMap();
      std::vector<Type> args;
      if (call.has_target()) args.push_back(types.at(call.target().id()));
      for (const auto& arg : call.args()) args.push_back(types.at(arg.id()));
      EXPECT_EQ(binding->descriptor.types(), args);
    }

    ASSERT_OK_AND_ASSIGN(auto runtime, std::move(builder).Build());
    for (const char* expression : {
             "string(ip('10.0.0.1')) == '10.0.0.1'",
             "string(cidr('10.0.0.0/8')) == '10.0.0.0/8'",
         }) {
      SCOPED_TRACE(expression);
      google::protobuf::Arena arena;
      Activation activation;
      ASSERT_OK_AND_ASSIGN(auto parsed, Parse(expression));
      ASSERT_OK_AND_ASSIGN(auto program, ProtobufRuntimeAdapter::CreateProgram(
                                             *runtime, parsed));
      EXPECT_THAT(program->Evaluate(&arena, activation),
                  IsOkAndHolds(BoolValueIs(true)));
    }
  }
}

TEST(NetworkExtTest, VersionedRegistration) {
  for (int version : {0, kNetworkExtensionLatestVersion}) {
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                         CreateTestCompiler(version));
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<const Runtime> runtime,
                         CreateTestRuntime(version));
    ASSERT_OK_AND_ASSIGN(
        ValidationResult validation_result,
        compiler->Compile("cidr('10.0.0.0/8').containsIP(ip('10.1.2.3'))"));
    ASSERT_TRUE(validation_result.IsValid()) << validation_result.FormatError();
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast,
                         validation_result.ReleaseAst());
    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                         runtime->CreateProgram(std::move(ast)));
    google::protobuf::Arena arena;
    Activation activation;
    EXPECT_THAT(program->Evaluate(&arena, activation),
                IsOkAndHolds(BoolValueIs(true)));
  }
}

TEST(NetworkExtTest, BuildFailsWithoutQualifiedTypeIdentifiers) {
  RuntimeOptions options;
  options.enable_qualified_type_identifiers = false;

  ASSERT_OK_AND_ASSIGN(RuntimeBuilder builder,
                       CreateStandardRuntimeBuilder(
                           internal::GetTestingDescriptorPool(), options));
  EXPECT_THAT(RegisterNetworkFunctions(builder, options),
              StatusIs(absl::StatusCode::kFailedPrecondition,
                       HasSubstr("enable_qualified_type_identifiers")));
}

TEST(NetworkExtTest, BuildFailsWithoutHeterogeneousEquality) {
  RuntimeOptions options;
  options.enable_qualified_type_identifiers = true;
  // NOLINTNEXTLINE(clang-diagnostic-deprecated-declarations)
  options.enable_heterogeneous_equality = false;

  ASSERT_OK_AND_ASSIGN(RuntimeBuilder builder,
                       CreateStandardRuntimeBuilder(
                           internal::GetTestingDescriptorPool(), options));
  EXPECT_THAT(RegisterNetworkFunctions(builder, options),
              StatusIs(absl::StatusCode::kFailedPrecondition,
                       HasSubstr("enable_heterogeneous_equality")));
}

TEST(NetworkExtTest, StringConversionDisabled) {
  RuntimeOptions options;
  options.enable_qualified_type_identifiers = true;
  options.enable_string_conversion = false;

  ASSERT_OK_AND_ASSIGN(RuntimeBuilder builder,
                       CreateStandardRuntimeBuilder(
                           internal::GetTestingDescriptorPool(), options));
  ASSERT_THAT(RegisterNetworkFunctions(builder, options), IsOk());
  for (absl::string_view id : {"ip_to_string", "cidr_to_string"}) {
    EXPECT_FALSE(
        builder.function_registry().FindStaticOverloadById("string", id));
  }
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<const Runtime> runtime,
                       std::move(builder).Build());

  ASSERT_OK_AND_ASSIGN(cel::expr::ParsedExpr parsed,
                       Parse("string(ip('192.168.0.1'))"));
  EXPECT_THAT(ProtobufRuntimeAdapter::CreateProgram(*runtime, parsed),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST(NetworkExtTest, OpaqueValueInterfaceCloningAndConstantFolding) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       CreateTestCompiler());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<const Runtime> runtime,
                       CreateTestRuntime(kNetworkExtensionLatestVersion,
                                         /*enable_constant_folding=*/true));

  auto compile_program = [&](absl::string_view expr_str)
      -> absl::StatusOr<std::unique_ptr<Program>> {
    CEL_ASSIGN_OR_RETURN(ValidationResult validation_result,
                         compiler->Compile(expr_str));
    if (!validation_result.IsValid()) {
      return absl::InvalidArgumentError(validation_result.FormatError());
    }
    CEL_ASSIGN_OR_RETURN(std::unique_ptr<Ast> ast,
                         validation_result.ReleaseAst());
    return runtime->CreateProgram(std::move(ast));
  };

  google::protobuf::Arena arena1;
  google::protobuf::Arena arena2;
  Activation activation;

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> ip_program,
                       compile_program("ip('2001:0DB8::1')"));
  ASSERT_OK_AND_ASSIGN(Value ip_val, ip_program->Evaluate(&arena1, activation));
  ASSERT_TRUE(ip_val.IsOpaque());
  EXPECT_EQ(ip_val.DebugString(), "2001:db8::1");
  EXPECT_EQ(ip_val.GetTypeName(), "net.IP");
  EXPECT_EQ(ip_val.GetOpaque().GetRuntimeType(), NetIpType());

  OpaqueValue cloned_ip = ip_val.GetOpaque().Clone(&arena2);
  EXPECT_EQ(cloned_ip.DebugString(), "2001:db8::1");
  EXPECT_EQ(cloned_ip.GetTypeName(), "net.IP");
  EXPECT_EQ(cloned_ip.GetRuntimeType(), NetIpType());

  EXPECT_THAT(ip_val.Equal(cloned_ip, internal::GetTestingDescriptorPool(),
                           internal::GetTestingMessageFactory(), &arena2),
              IsOkAndHolds(BoolValueIs(true)));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> cidr_program,
                       compile_program("cidr('192.168.1.5/24')"));
  ASSERT_OK_AND_ASSIGN(Value cidr_val,
                       cidr_program->Evaluate(&arena1, activation));
  ASSERT_TRUE(cidr_val.IsOpaque());
  EXPECT_EQ(cidr_val.DebugString(), "192.168.1.5/24");
  EXPECT_EQ(cidr_val.GetTypeName(), "net.CIDR");
  EXPECT_EQ(cidr_val.GetOpaque().GetRuntimeType(), NetCidrType());

  OpaqueValue cloned_cidr = cidr_val.GetOpaque().Clone(&arena2);
  EXPECT_EQ(cloned_cidr.DebugString(), "192.168.1.5/24");
  EXPECT_EQ(cloned_cidr.GetTypeName(), "net.CIDR");
  EXPECT_EQ(cloned_cidr.GetRuntimeType(), NetCidrType());

  EXPECT_THAT(cidr_val.Equal(cloned_cidr, internal::GetTestingDescriptorPool(),
                             internal::GetTestingMessageFactory(), &arena2),
              IsOkAndHolds(BoolValueIs(true)));

  EXPECT_THAT(ip_val.Equal(cloned_cidr, internal::GetTestingDescriptorPool(),
                           internal::GetTestingMessageFactory(), &arena2),
              IsOkAndHolds(BoolValueIs(false)));
}

TEST(NetworkExtTest, FragmentedCordStringValues) {
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<CompilerBuilder> builder,
      NewCompilerBuilder(internal::GetTestingDescriptorPool()));
  ASSERT_THAT(builder->AddLibrary(StandardCheckerLibrary()), IsOk());
  ASSERT_THAT(builder->AddLibrary(NetworkCompilerLibrary()), IsOk());
  ASSERT_THAT(builder->GetCheckerBuilder().AddVariable(
                  MakeVariableDecl("ip_var", StringType())),
              IsOk());
  ASSERT_THAT(builder->GetCheckerBuilder().AddVariable(
                  MakeVariableDecl("cidr_var", StringType())),
              IsOk());
  ASSERT_THAT(builder->GetCheckerBuilder().AddVariable(
                  MakeVariableDecl("sub_cidr_var", StringType())),
              IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       std::move(*builder).Build());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<const Runtime> runtime,
                       CreateTestRuntime());

  const std::string expr =
      "isIP(ip_var) && isCIDR(cidr_var) && ip.isCanonical(ip_var) && "
      "cidr(cidr_var).containsIP(ip(ip_var)) && "
      "cidr(cidr_var).containsIP(ip_var) && "
      "cidr(cidr_var).containsCIDR(sub_cidr_var)";

  ASSERT_OK_AND_ASSIGN(ValidationResult validation_result,
                       compiler->Compile(expr));
  ASSERT_TRUE(validation_result.IsValid()) << validation_result.FormatError();
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast,
                       validation_result.ReleaseAst());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       runtime->CreateProgram(std::move(ast)));

  google::protobuf::Arena arena;
  Activation activation;
  activation.InsertOrAssignValue(
      "ip_var",
      StringValue::From(absl::MakeFragmentedCord({"2001:", "db8", "::", "1"}),
                        &arena));
  activation.InsertOrAssignValue(
      "cidr_var",
      StringValue::From(absl::MakeFragmentedCord({"2001:db", "8::/", "32"}),
                        &arena));
  activation.InsertOrAssignValue(
      "sub_cidr_var",
      StringValue::From(absl::MakeFragmentedCord({"2001:", "db8::", "/64"}),
                        &arena));

  EXPECT_THAT(program->Evaluate(&arena, activation),
              IsOkAndHolds(BoolValueIs(true)));
}

TEST(NetworkExtTest, HostBoundNetIpAndNetCidrValues) {
  google::protobuf::Arena arena;
  EXPECT_THAT(CreateNetIpValue("invalid", &arena),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(CreateNetCidrValue("invalid/24", &arena),
              StatusIs(absl::StatusCode::kInvalidArgument));

  ASSERT_OK_AND_ASSIGN(OpaqueValue client_ip,
                       CreateNetIpValue("192.168.1.42", &arena));
  ASSERT_OK_AND_ASSIGN(OpaqueValue subnet,
                       CreateNetCidrValue("192.168.1.0/24", &arena));

  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<CompilerBuilder> builder,
      NewCompilerBuilder(internal::GetTestingDescriptorPool()));
  ASSERT_THAT(builder->AddLibrary(StandardCheckerLibrary()), IsOk());
  ASSERT_THAT(builder->AddLibrary(NetworkCompilerLibrary()), IsOk());
  ASSERT_THAT(builder->GetCheckerBuilder().AddVariable(
                  MakeVariableDecl("client_ip", NetIpType())),
              IsOk());
  ASSERT_THAT(builder->GetCheckerBuilder().AddVariable(
                  MakeVariableDecl("subnet", NetCidrType())),
              IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       std::move(*builder).Build());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<const Runtime> runtime,
                       CreateTestRuntime());

  ASSERT_OK_AND_ASSIGN(
      ValidationResult validation_result,
      compiler->Compile(
          "subnet.containsIP(client_ip) && subnet.ip() != client_ip && "
          "string(client_ip) == '192.168.1.42' && "
          "string(subnet) == '192.168.1.0/24'"));
  ASSERT_TRUE(validation_result.IsValid()) << validation_result.FormatError();
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast,
                       validation_result.ReleaseAst());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       runtime->CreateProgram(std::move(ast)));

  Activation activation;
  activation.InsertOrAssignValue("client_ip", client_ip);
  activation.InsertOrAssignValue("subnet", subnet);
  EXPECT_THAT(program->Evaluate(&arena, activation),
              IsOkAndHolds(BoolValueIs(true)));
}

TEST(NetworkExtTest, CidrInvalidIpErrorIsNotDoubleWrapped) {
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<const Runtime> runtime,
                       CreateTestRuntime());
  ASSERT_OK_AND_ASSIGN(cel::expr::ParsedExpr parsed,
                       Parse("cidr('invalid/24')"));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Program> program,
                       ProtobufRuntimeAdapter::CreateProgram(*runtime, parsed));
  google::protobuf::Arena arena;
  Activation activation;
  EXPECT_THAT(
      program->Evaluate(&arena, activation),
      IsOkAndHolds(ErrorValueIs(StatusIs(
          absl::StatusCode::kInvalidArgument,
          AllOf(HasSubstr("CIDR 'invalid/24' parse error during conversion "
                          "from string: unable to parse IP"),
                Not(HasSubstr("CIDR 'invalid' parse error")))))));
}

struct NetworkEvalCase {
  std::string expr;
  ValueMatcher expected;
  bool test_checked = true;
};

class NetworkExtEvalTest : public TestWithParam<NetworkEvalCase> {
 public:
  void SetUp() override {
    ASSERT_OK_AND_ASSIGN(compiler_,
                         CreateTestCompiler(kNetworkExtensionLatestVersion,
                                            /*enable_optional=*/true));
    ASSERT_OK_AND_ASSIGN(runtime_, CreateTestRuntime());
  }

  absl::StatusOr<Value> EvalChecked(absl::string_view expr_str) {
    CEL_ASSIGN_OR_RETURN(ValidationResult validation_result,
                         compiler_->Compile(expr_str));
    if (!validation_result.IsValid()) {
      return absl::InvalidArgumentError(validation_result.FormatError());
    }
    CEL_ASSIGN_OR_RETURN(std::unique_ptr<cel::Ast> ast,
                         validation_result.ReleaseAst());
    CEL_ASSIGN_OR_RETURN(std::unique_ptr<cel::Program> program,
                         runtime_->CreateProgram(std::move(ast)));
    Activation activation;
    return program->Evaluate(&arena_, activation);
  }

  absl::StatusOr<Value> EvalParseOnly(absl::string_view expr_str) {
    CEL_ASSIGN_OR_RETURN(cel::expr::ParsedExpr parsed_expr,
                         Parse(expr_str));
    CEL_ASSIGN_OR_RETURN(
        std::unique_ptr<cel::Program> program,
        ProtobufRuntimeAdapter::CreateProgram(*runtime_, parsed_expr));
    Activation activation;
    return program->Evaluate(&arena_, activation);
  }

 protected:
  google::protobuf::Arena arena_;
  std::unique_ptr<Compiler> compiler_;
  std::unique_ptr<const Runtime> runtime_;
};

TEST_P(NetworkExtEvalTest, CheckedAndParseOnly) {
  const NetworkEvalCase& test_case = GetParam();
  if (test_case.test_checked) {
    EXPECT_THAT(EvalChecked(test_case.expr), IsOkAndHolds(test_case.expected))
        << "checked: " << test_case.expr;
  }
  EXPECT_THAT(EvalParseOnly(test_case.expr), IsOkAndHolds(test_case.expected))
      << "parse-only: " << test_case.expr;
}

ValueMatcher InvalidArgError(absl::string_view substr) {
  return ErrorValueIs(
      StatusIs(absl::StatusCode::kInvalidArgument, HasSubstr(substr)));
}

ValueMatcher NoMatchingOverloadError() {
  return ErrorValueIs(
      StatusIs(absl::StatusCode::kUnknown, HasSubstr("No matching overloads")));
}

std::vector<NetworkEvalCase> NetworkEvalCases() {
  return {
      // IPv4 parsing, string formatting, type, and predicates.
      {"string(ip('192.168.0.1'))", StringValueIs("192.168.0.1")},
      {"string(ip('0.0.0.0'))", StringValueIs("0.0.0.0")},
      {"type(ip('192.168.0.1')) == net.IP", BoolValueIs(true)},
      {"ip('192.168.0.1').family()", IntValueIs(4)},
      {"ip('0.0.0.0').isUnspecified()", BoolValueIs(true)},
      {"ip('127.0.0.1').isUnspecified()", BoolValueIs(false)},
      {"ip('127.0.0.1').isLoopback()", BoolValueIs(true)},
      {"ip('1.2.3.4').isLoopback()", BoolValueIs(false)},
      {"ip('169.254.169.254').isLinkLocalUnicast()", BoolValueIs(true)},
      {"ip('192.168.0.1').isLinkLocalUnicast()", BoolValueIs(false)},
      {"ip('224.0.0.1').isLinkLocalMulticast()", BoolValueIs(true)},
      {"ip('224.0.1.1').isLinkLocalMulticast()", BoolValueIs(false)},
      {"ip('8.8.8.8').isGlobalUnicast()", BoolValueIs(true)},
      {"ip('255.255.255.255').isGlobalUnicast()", BoolValueIs(false)},

      // IPv6 parsing, RFC 5952 formatting, and predicates.
      {"string(ip('2001:0DB8:0000:0000:0008:0800:200C:417A'))",
       StringValueIs("2001:db8::8:800:200c:417a")},
      {"ip('2001:db8::68').family()", IntValueIs(6)},
      {"ip('::').isUnspecified()", BoolValueIs(true)},
      {"ip('::1').isLoopback()", BoolValueIs(true)},
      {"ip('fe80::1').isLinkLocalUnicast()", BoolValueIs(true)},
      {"ip('ff02::1').isLinkLocalMulticast()", BoolValueIs(true)},
      {"ip('2001:db8::abcd').isGlobalUnicast()", BoolValueIs(true)},

      // isIP / isCIDR / ip.isCanonical.
      {"isIP('192.168.0.1')", BoolValueIs(true)},
      {"isIP('01.2.3.4')", BoolValueIs(false)},
      {"isIP('::ffff:192.168.0.1')", BoolValueIs(false)},
      {"isCIDR('2001:db8::/32')", BoolValueIs(true)},
      {"isCIDR('192.168.0.0/08')", BoolValueIs(false)},
      {"ip.isCanonical('2001:db8::68')", BoolValueIs(true)},
      {"ip.isCanonical('2001:DB8::68')", BoolValueIs(false)},

      // CIDR operations.
      {"type(cidr('192.168.0.0/24')) == net.CIDR", BoolValueIs(true)},
      {"string(cidr('192.168.0.1/24'))", StringValueIs("192.168.0.1/24")},
      {"cidr('192.168.0.1/24').ip() == ip('192.168.0.1')", BoolValueIs(true)},
      {"cidr('192.168.0.1/24').masked() == cidr('192.168.0.0/24')",
       BoolValueIs(true)},
      {"cidr('192.168.0.1/24').isMask()", BoolValueIs(false)},
      {"cidr('192.168.0.0/24').isMask()", BoolValueIs(true)},
      {"cidr('2001:db8::1:2/112').masked() == cidr('2001:db8::1:0/112')",
       BoolValueIs(true)},
      {"cidr('192.168.0.0/24').prefixLength()", IntValueIs(24)},
      {"cidr('192.168.0.1/24').containsIP(ip('192.168.0.0'))",
       BoolValueIs(true)},
      {"cidr('192.168.0.0/24').containsIP('192.168.1.0')", BoolValueIs(false)},
      {"cidr('192.168.1.5/24').containsCIDR(cidr('192.168.1.130/25'))",
       BoolValueIs(true)},
      {"cidr('192.168.0.0/24').containsCIDR('192.168.0.0/23')",
       BoolValueIs(false)},

      // Equality, inequality, & heterogeneous equality.
      {"ip('2001:db8::1') == ip('2001:DB8::1')", BoolValueIs(true)},
      {"ip('2001:db8::1') != ip('2001:db8::2')", BoolValueIs(true)},
      {"cidr('192.168.0.1/24') == cidr('192.168.0.0/24')", BoolValueIs(false)},
      {"dyn(ip('192.168.0.1')) == cidr('192.168.0.1/32')", BoolValueIs(false)},
      {"dyn(ip('192.168.0.1')) == optional.of(1)", BoolValueIs(false)},
      {"ip('192.168.0.1') == cidr('192.168.0.1/32')", BoolValueIs(false),
       /*test_checked=*/false},
      {"cidr('192.168.0.0/24') == optional.none()", BoolValueIs(false),
       /*test_checked=*/false},

      // Runtime parse error propagation across all string-parsing functions.
      {"ip('invalid')", InvalidArgError("parse error")},
      {"cidr('invalid/24')", InvalidArgError("parse error")},
      {"ip.isCanonical('127.0.0.1.0')", InvalidArgError("parse error")},
      {"cidr('192.168.0.0/24').containsIP('not-an-ip')",
       InvalidArgError("parse error")},
      {"cidr('192.168.0.0/24').containsCIDR('not-a-cidr')",
       InvalidArgError("parse error")},

      // Parse-only runtime overload safety for wrong opaque types.
      {"ip('192.168.0.1').prefixLength()", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"ip('192.168.0.1').masked()", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"ip('192.168.0.1').isMask()", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"ip('192.168.0.1').ip()", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"cidr('192.168.0.0/24').family()", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"cidr('0.0.0.0/0').isUnspecified()", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"cidr('192.168.0.0/24').isLoopback()", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"cidr('192.168.0.0/24').isGlobalUnicast()", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"cidr('224.0.0.0/24').isLinkLocalMulticast()", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"cidr('169.254.0.0/16').isLinkLocalUnicast()", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"cidr('192.168.0.0/24').containsIP(cidr('192.168.0.1/32'))",
       NoMatchingOverloadError(), /*test_checked=*/false},
      {"ip('192.168.0.1').containsIP(ip('192.168.0.1'))",
       NoMatchingOverloadError(), /*test_checked=*/false},
      {"ip('192.168.0.1').containsIP('192.168.0.1')", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"cidr('192.168.0.0/24').containsCIDR(ip('192.168.0.1'))",
       NoMatchingOverloadError(), /*test_checked=*/false},
      {"ip('192.168.0.1').containsCIDR(cidr('192.168.0.0/24'))",
       NoMatchingOverloadError(), /*test_checked=*/false},
      {"ip('192.168.0.1').containsCIDR('192.168.0.0/24')",
       NoMatchingOverloadError(), /*test_checked=*/false},
      {"string(optional.none())", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"optional.none().family()", NoMatchingOverloadError(),
       /*test_checked=*/false},
      {"optional.none().containsIP('192.168.0.1')", NoMatchingOverloadError(),
       /*test_checked=*/false},
  };
}

INSTANTIATE_TEST_SUITE_P(NetworkExtEvalTest, NetworkExtEvalTest,
                         ValuesIn(NetworkEvalCases()));

}  // namespace
}  // namespace cel::extensions
