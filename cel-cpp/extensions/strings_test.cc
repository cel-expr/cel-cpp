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

#include "cel-cpp/extensions/strings.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "cel/expr/syntax.pb.h"
#include "google/protobuf/wrappers.pb.h"
#include "absl/algorithm/container.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "cel/expr/conformance/proto3/test_all_types.pb.h"
#include "cel-cpp/checker/standard_library.h"
#include "cel-cpp/checker/type_check_issue.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/compiler/compiler_factory.h"
#include "cel-cpp/compiler/standard_library.h"
#include "cel-cpp/extensions/protobuf/runtime_adapter.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/internal/testing_descriptor_pool.h"
#include "cel-cpp/internal/testing_message_factory.h"
#include "cel-cpp/parser/options.h"
#include "cel-cpp/parser/parser.h"
#include "cel-cpp/runtime/activation.h"
#include "cel-cpp/runtime/runtime.h"
#include "cel-cpp/runtime/runtime_builder.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "cel-cpp/runtime/standard_runtime_builder_factory.h"
#include "cel-cpp/testutil/baseline_tests.h"
#include "google/protobuf/arena.h"

namespace cel::extensions {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::cel::expr::ParsedExpr;
using ::google::api::expr::parser::Parse;
using ::google::api::expr::parser::ParserOptions;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Values;
using ::testing::ValuesIn;

TEST(StringsCheckerLibrary, SmokeTest) {
  ASSERT_OK_AND_ASSIGN(
      auto builder, NewCompilerBuilder(internal::GetTestingDescriptorPool()));
  ASSERT_THAT(builder->AddLibrary(StringsCheckerLibrary()), IsOk());
  ASSERT_THAT(builder->AddLibrary(StandardCheckerLibrary()), IsOk());
  ASSERT_THAT(builder->GetCheckerBuilder().AddVariable(
                  MakeVariableDecl("foo", StringType())),
              IsOk());

  ASSERT_OK_AND_ASSIGN(auto compiler, std::move(*builder).Build());

  ASSERT_OK_AND_ASSIGN(
      ValidationResult result,
      compiler->Compile("foo.replace('he', 'we', 1) == 'wello hello'"));
  ASSERT_TRUE(result.IsValid());

  EXPECT_EQ(test::FormatBaselineAst(*result.GetAst()),
            R"(_==_(
  foo~string^foo.replace(
    "he"~string,
    "we"~string,
    1~int
  )~string^string_replace_string_string_int,
  "wello hello"~string
)~bool^equals)");
}

TEST(StringsExtTest, MaxPrecisionOption) {
  StringsExtensionOptions extension_options;
  extension_options.max_precision = 99;

  ASSERT_OK_AND_ASSIGN(
      auto compiler_builder,
      NewCompilerBuilder(internal::GetTestingDescriptorPool()));

  ASSERT_THAT(compiler_builder->AddLibrary(StandardCompilerLibrary()), IsOk());
  ASSERT_THAT(compiler_builder->AddLibrary(StringsCompilerLibrary()), IsOk());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler,
                       compiler_builder->Build());

  ASSERT_OK_AND_ASSIGN(
      ValidationResult result,
      compiler->Compile("'abc %.100f'.format([2.0])", "<input>"));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<Ast> ast, result.ReleaseAst());

  RuntimeOptions opts;
  ASSERT_OK_AND_ASSIGN(
      auto runtime_builder,
      CreateStandardRuntimeBuilder(internal::GetTestingDescriptorPool(), opts));

  ASSERT_THAT(RegisterStringsFunctions(runtime_builder.function_registry(),
                                       opts, extension_options),
              IsOk());

  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(runtime_builder).Build());
  ASSERT_OK_AND_ASSIGN(auto program, runtime->CreateProgram(std::move(ast)));

  google::protobuf::Arena arena;
  cel::Activation activation;
  ASSERT_OK_AND_ASSIGN(auto value, program->Evaluate(&arena, activation));

  ASSERT_TRUE(value.Is<ErrorValue>());
  EXPECT_THAT(value.GetError().ToStatus(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("precision specifier exceeds maximum of 99")));
}

using StringsExtFunctionsTest = testing::TestWithParam<std::string>;

TEST_P(StringsExtFunctionsTest, ParserAndCheckerTests) {
  const std::string& expr = GetParam();

  ASSERT_OK_AND_ASSIGN(
      auto compiler_builder,
      NewCompilerBuilder(internal::GetTestingDescriptorPool()));

  ASSERT_THAT(compiler_builder->AddLibrary(StandardCompilerLibrary()), IsOk());
  ASSERT_THAT(compiler_builder->AddLibrary(StringsCompilerLibrary()), IsOk());

  ASSERT_OK_AND_ASSIGN(auto compiler, std::move(*compiler_builder).Build());

  auto result = compiler->Compile(expr, "<input>");

  ASSERT_THAT(result, IsOk());
  ASSERT_TRUE(result->IsValid());

  RuntimeOptions opts;
  ASSERT_OK_AND_ASSIGN(
      auto runtime_builder,
      CreateStandardRuntimeBuilder(internal::GetTestingDescriptorPool(), opts));

  ASSERT_THAT(
      RegisterStringsFunctions(runtime_builder.function_registry(), opts),
      IsOk());

  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(runtime_builder).Build());

  ASSERT_OK_AND_ASSIGN(auto program,
                       runtime->CreateProgram(*result->ReleaseAst()));

  google::protobuf::Arena arena;
  cel::Activation activation;
  ASSERT_OK_AND_ASSIGN(auto value, program->Evaluate(&arena, activation));

  ASSERT_TRUE(value.Is<BoolValue>());
  EXPECT_TRUE(value.GetBool().NativeValue());
}

INSTANTIATE_TEST_SUITE_P(
    StringsExtMacrosParamsTest, StringsExtFunctionsTest,
    testing::Values(
        // Tests for split()
        "'hello world!'.split('') == ['h', 'e', 'l', 'l', 'o', ' ', "
        "'w', 'o', 'r', 'l', 'd', '!']",
        // Tests for replace()
        "'hello hello'.replace('he', 'we') == 'wello wello'",
        "'hello hello'.replace('he', 'we', -1) == 'wello wello'",
        "'hello hello'.replace('he', 'we', 1) == 'wello hello'",
        "'hello hello'.replace('he', 'we', 0) == 'hello hello'",
        // Tests for lowerAscii()
        "'UPPER lower'.lowerAscii() == 'upper lower'",
        // Tests for upperAscii()
        "'UPPER lower'.upperAscii() == 'UPPER LOWER'",
        // Tests for format()
        "'abc %.3f'.format([2.0]) == 'abc 2.000'",

        // Tests for charAt()
        "'tacocat'.charAt(3) == 'o'", "'tacocat'.charAt(7) == ''",
        "'©αT'.charAt(0) == '©' && '©αT'.charAt(1) == 'α' && '©αT'.charAt(2) "
        "== 'T'",

        // Tests for indexOf()
        "'tacocat'.indexOf('') == 0", "'tacocat'.indexOf('ac') == 1",
        "'tacocat'.indexOf('none') == -1", "'tacocat'.indexOf('', 3) == 3",
        "'tacocat'.indexOf('a', 3) == 5", "'tacocat'.indexOf('at', 3) == 5",
        "'ta©o©αT'.indexOf('©') == 2", "'ta©o©αT'.indexOf('©', 3) == 4",
        "'ta©o©αT'.indexOf('©αT', 3) == 4", "'ta©o©αT'.indexOf('©α', 5) == -1",
        "'ijk'.indexOf('k') == 2", "'hello wello'.indexOf('hello wello') == 0",
        "'hello wello'.indexOf('ello', 6) == 7",
        "'hello wello'.indexOf('elbo room!!') == -1",
        "'hello wello'.indexOf('elbo room!!!') == -1",
        "''.lastIndexOf('@@') == -1", "'tacocat'.lastIndexOf('') == 7",
        "'tacocat'.lastIndexOf('at') == 5",
        "'tacocat'.lastIndexOf('none') == -1",
        "'tacocat'.lastIndexOf('', 3) == 3",
        "'tacocat'.lastIndexOf('a', 3) == 1", "'ta©o©αT'.lastIndexOf('©') == 4",
        "'ta©o©αT'.lastIndexOf('©', 3) == 2",
        "'ta©o©αT'.lastIndexOf('©α', 4) == 4",
        "'hello wello'.lastIndexOf('ello', 6) == 1",
        "'hello wello'.lastIndexOf('low') == -1",
        "'hello wello'.lastIndexOf('elbo room!!') == -1",
        "'hello wello'.lastIndexOf('elbo room!!!') == -1",
        "'hello wello'.lastIndexOf('hello wello') == 0",
        "'bananananana'.lastIndexOf('nana', 7) == 6",

        // Tests for substring()
        "'tacocat'.substring(4) == 'cat'", "'tacocat'.substring(7) == ''",
        "'tacocat'.substring(0, 4) == 'taco'",
        "'tacocat'.substring(4, 4) == ''", "'tacocat'.substring(4, 7) == 'cat'",
        "'tacocat'.substring(0, 7) == 'tacocat'",
        "'ta©o©αT'.substring(2, 6) == '©o©α'",
        "'ta©o©αT'.substring(4, 7) == '©αT'", "'ta©o©αT'.substring(7, 7) == ''",

        // Tests for reverse()
        "''.reverse() == ''", "'hello'.reverse() == 'olleh'",
        "'©αT'.reverse() == 'Tα©'", "'gums'.reverse() == 'smug'",
        "'palindromes'.reverse() == 'semordnilap'",
        "'John Smith'.reverse() == 'htimS nhoJ'",
        "'u180etext'.reverse() == 'txete081u'",
        "'2600+U'.reverse() == 'U+0062'",
        "'\u180e\u200b\u200c\u200d\u2060\ufeff'.reverse() == "
        "'\ufeff\u2060\u200d\u200c\u200b\u180e'",

        // Tests for strings.quote()
        R"(strings.quote("first\nsecond") == "\"first\\nsecond\"")",
        R"(strings.quote("bell\a") == "\"bell\\a\"")",
        R"(strings.quote("\bbackspace") == "\"\\bbackspace\"")",
        R"(strings.quote("\fform feed") == "\"\\fform feed\"")",
        R"(strings.quote("carriage \r return") == "\"carriage \\r return\"")",
        R"(strings.quote("vertical \v tab") == "\"vertical \\v tab\"")",
        R"(strings.quote("verbatim") == "\"verbatim\"")",
        R"(strings.quote("ends with \\") == "\"ends with \\\\\"")",
        R"(strings.quote("\\ starts with") == "\"\\\\ starts with\"")",

        // Tests for trim()
        R"(' \f\n\r\t\vtext  '.trim() == 'text')",
        R"('\u0085\u00a0\u1680text'.trim() == 'text')",
        R"('text\u2000\u2001\u2002\u2003\u2004\u2004\u2006\u2007\u2008\u2009'.trim() == 'text')",
        R"('\u200atext\u2028\u2029\u202F\u205F\u3000'.trim() == 'text')",
        R"('  hello world  '.trim() == 'hello world')"));

// Basic test for the included declarations.
// Additional coverage for behavior in the spec tests.
class StringsCheckerLibraryTest : public ::testing::TestWithParam<std::string> {
};

TEST_P(StringsCheckerLibraryTest, TypeChecks) {
  const std::string& expr = GetParam();
  ASSERT_OK_AND_ASSIGN(
      auto builder, NewCompilerBuilder(internal::GetTestingDescriptorPool()));
  ASSERT_THAT(builder->AddLibrary(StringsCompilerLibrary()), IsOk());
  ASSERT_THAT(builder->AddLibrary(StandardCompilerLibrary()), IsOk());

  ASSERT_OK_AND_ASSIGN(auto compiler, std::move(*builder).Build());

  ASSERT_OK_AND_ASSIGN(ValidationResult result, compiler->Compile(expr));
  EXPECT_TRUE(result.IsValid()) << "Failed to compile: " << expr;
}

INSTANTIATE_TEST_SUITE_P(
    Expressions, StringsCheckerLibraryTest,
    Values("['a', 'b', 'c'].join() == 'abc'",
           "['a', 'b', 'c'].join('|') == 'a|b|c'",
           "'a|b|c'.split('|') == ['a', 'b', 'c']",
           "'a|b|c'.split('|', 1) == ['a', 'b|c']",
           "'a|b|c'.split('|') == ['a', 'b', 'c']",
           "'AbC'.lowerAscii() == 'abc'",
           "'tacocat'.replace('cat', 'dog') == 'tacodog'",
           "'tacocat'.replace('aco', 'an', 2) == 'tacocat'",
           "'tacocat'.charAt(2) == 'c'", "'tacocat'.indexOf('c') == 2",
           "'tacocat'.indexOf('c', 3) == 4", "'tacocat'.lastIndexOf('c') == 4",
           "'tacocat'.lastIndexOf('c', 5) == -1",
           "'tacocat'.substring(1) == 'acocat'",
           "'tacocat'.substring(1, 3) == 'aco'", "'aBc'.upperAscii() == 'ABC'",
           "'abc %d'.format([2]) == 'abc 2'",
           "strings.quote('abc') == \"'abc 2'\"", "'abc'.reverse() == 'cba'",
           "'ta©o©αT'.substring(7, 7) == ''"));

class StringsOverloadNotFoundTest
    : public ::testing::TestWithParam<std::string> {};

TEST_P(StringsOverloadNotFoundTest, PlannerTests) {
  const std::string& expr_string = GetParam();
  const auto options = RuntimeOptions{};
  ASSERT_OK_AND_ASSIGN(auto builder,
                       CreateStandardRuntimeBuilder(
                           internal::GetTestingDescriptorPool(), options));
  EXPECT_THAT(RegisterStringsFunctions(builder.function_registry(), options),
              IsOk());

  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(builder).Build());

  ASSERT_OK_AND_ASSIGN(ParsedExpr expr,
                       Parse(expr_string, "<input>", ParserOptions{}));

  EXPECT_THAT(
      ProtobufRuntimeAdapter::CreateProgram(*runtime, expr),
      absl_testing::StatusIs(absl::StatusCode::kInvalidArgument,
                             testing::HasSubstr("No overloads provided")));
}

INSTANTIATE_TEST_SUITE_P(
    OverloadNotFound, StringsOverloadNotFoundTest,
    Values(
        // string_ext.type_errors/indexof_ternary_invalid_arguments
        "'42'.indexOf('4', 0, 1) == 0",
        // string_ext.type_errors/replace_quaternary_invalid_argument
        "'42'.replace('2', '1', 1, false) == '41'",
        // string_ext.type_errors/split_ternary_invalid_argument
        "'42'.split('2', 1, 1) == ['4']",
        // string_ext.type_errors/substring_ternary_invalid_argument
        "'hello'.substring(1, 2, 3) == ''"));

class StringsRuntimeErrorTest : public ::testing::TestWithParam<std::string> {};

TEST_P(StringsRuntimeErrorTest, EvaluationErrors) {
  const std::string& expr = GetParam();

  ASSERT_OK_AND_ASSIGN(
      auto compiler_builder,
      NewCompilerBuilder(internal::GetTestingDescriptorPool()));

  ASSERT_THAT(compiler_builder->AddLibrary(StandardCompilerLibrary()), IsOk());
  ASSERT_THAT(compiler_builder->AddLibrary(StringsCompilerLibrary()), IsOk());

  ASSERT_OK_AND_ASSIGN(auto compiler, std::move(*compiler_builder).Build());

  auto result = compiler->Compile(expr, "<input>");

  ASSERT_THAT(result, IsOk());
  ASSERT_TRUE(result->IsValid());

  RuntimeOptions opts;
  ASSERT_OK_AND_ASSIGN(
      auto runtime_builder,
      CreateStandardRuntimeBuilder(internal::GetTestingDescriptorPool(), opts));

  ASSERT_THAT(
      RegisterStringsFunctions(runtime_builder.function_registry(), opts),
      IsOk());

  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(runtime_builder).Build());

  ASSERT_OK_AND_ASSIGN(auto program,
                       runtime->CreateProgram(*result->ReleaseAst()));

  google::protobuf::Arena arena;
  cel::Activation activation;
  ASSERT_OK_AND_ASSIGN(auto value, program->Evaluate(&arena, activation));

  ASSERT_TRUE(value.Is<ErrorValue>());
  EXPECT_THAT(value.As<ErrorValue>()->NativeValue().code(),
              absl::StatusCode::kInvalidArgument);
}

INSTANTIATE_TEST_SUITE_P(EvaluationErrors, StringsRuntimeErrorTest,
                         Values("'a'.substring(-1)", "'a'.substring(2)",
                                "'a'.substring(0, -1)", "'a'.substring(0, 2)",
                                "'a'.substring(1, 0)"));

struct StringsExtensionVersionTestCase {
  std::string expr;
  std::vector<int> expected_supported_versions;
};

class StringsExtensionVersionTest
    : public ::testing::TestWithParam<StringsExtensionVersionTestCase> {};

TEST_P(StringsExtensionVersionTest, StringsExtensionVersions) {
  const StringsExtensionVersionTestCase& test_case = GetParam();
  for (int version = 0;
       version <= cel::extensions::kStringsExtensionLatestVersion; ++version) {
    CompilerLibrary compiler_library = StringsCompilerLibrary(version);

    ASSERT_OK_AND_ASSIGN(
        std::unique_ptr<CompilerBuilder> builder,
        cel::NewCompilerBuilder(internal::GetTestingDescriptorPool(),
                                CompilerOptions()));
    ASSERT_THAT(builder->AddLibrary(StandardCompilerLibrary()), IsOk());
    ASSERT_THAT(builder->AddLibrary(std::move(compiler_library)), IsOk());

    ASSERT_OK_AND_ASSIGN(std::unique_ptr<Compiler> compiler, builder->Build());
    ASSERT_OK_AND_ASSIGN(ValidationResult result,
                         compiler->Compile(test_case.expr));
    if (absl::c_contains(test_case.expected_supported_versions, version)) {
      EXPECT_THAT(result.GetIssues(), IsEmpty())
          << "Expected no issues for expr: " << test_case.expr
          << " at version: " << version << " but got: " << result.FormatError();
    } else {
      EXPECT_THAT(result.GetIssues(),
                  Contains(Property(&TypeCheckIssue::message,
                                    HasSubstr("undeclared reference"))));
    }
  }
};

std::vector<StringsExtensionVersionTestCase>
CreateStringsExtensionVersionParams() {
  return {
      StringsExtensionVersionTestCase{
          .expr = "'foo'.charAt(0)",
          .expected_supported_versions = {0, 1, 2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "'foo'.indexOf('f')",
          .expected_supported_versions = {0, 1, 2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "'foo'.lastIndexOf('f')",
          .expected_supported_versions = {0, 1, 2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "'foo'.lowerAscii()",
          .expected_supported_versions = {0, 1, 2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "'foo'.replace('f', 'b')",
          .expected_supported_versions = {0, 1, 2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "'foo'.split('o')",
          .expected_supported_versions = {0, 1, 2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "'foo'.substring(0, 1)",
          .expected_supported_versions = {0, 1, 2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "'foo'.trim()",
          .expected_supported_versions = {0, 1, 2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "'foo'.upperAscii()",
          .expected_supported_versions = {0, 1, 2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "'%d'.format([1])",
          .expected_supported_versions = {1, 2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "strings.quote('foo')",
          .expected_supported_versions = {1, 2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "['a', 'b', 'c'].join(',')",
          .expected_supported_versions = {2, 3, 4},
      },
      StringsExtensionVersionTestCase{
          .expr = "'foo'.reverse()",
          .expected_supported_versions = {3, 4},
      },
  };
}

INSTANTIATE_TEST_SUITE_P(StringsExtensionVersionTest,
                         StringsExtensionVersionTest,
                         ValuesIn(CreateStringsExtensionVersionParams()));

TEST(StringsExtTest, JoinRepeatedAnyUnpackError) {
  ASSERT_OK_AND_ASSIGN(
      auto compiler_builder,
      NewCompilerBuilder(internal::GetTestingDescriptorPool()));
  ASSERT_THAT(compiler_builder->AddLibrary(StandardCompilerLibrary()), IsOk());
  ASSERT_THAT(compiler_builder->AddLibrary(StringsCompilerLibrary()), IsOk());
  ASSERT_THAT(
      compiler_builder->GetCheckerBuilder().AddVariable(MakeVariableDecl(
          "msg",
          MessageType(
              cel::expr::conformance::proto3::TestAllTypes::descriptor()))),
      IsOk());
  ASSERT_OK_AND_ASSIGN(auto compiler, std::move(*compiler_builder).Build());

  RuntimeOptions opts;
  ASSERT_OK_AND_ASSIGN(
      auto runtime_builder,
      CreateStandardRuntimeBuilder(internal::GetTestingDescriptorPool(), opts));
  ASSERT_THAT(
      RegisterStringsFunctions(runtime_builder.function_registry(), opts),
      IsOk());
  ASSERT_OK_AND_ASSIGN(auto runtime, std::move(runtime_builder).Build());

  for (const absl::string_view expr :
       {"msg.repeated_any.join()", "msg.repeated_any.join(',')"}) {
    ASSERT_OK_AND_ASSIGN(ValidationResult result, compiler->Compile(expr));
    ASSERT_TRUE(result.IsValid());
    ASSERT_OK_AND_ASSIGN(auto ast, result.ReleaseAst());
    ASSERT_OK_AND_ASSIGN(auto program, runtime->CreateProgram(std::move(ast)));

    // First element fails to unpack.
    {
      cel::expr::conformance::proto3::TestAllTypes msg;
      msg.add_repeated_any()->set_type_url(
          "type.googleapis.com/example.UnknownType");
      google::protobuf::Arena arena;
      cel::Activation activation;
      Value msg_val =
          Value::WrapMessage(&msg, internal::GetTestingDescriptorPool(),
                             internal::GetTestingMessageFactory(), &arena);
      activation.InsertOrAssignValue("msg", std::move(msg_val));

      ASSERT_OK_AND_ASSIGN(auto value, program->Evaluate(&arena, activation));
      ASSERT_TRUE(value.Is<ErrorValue>());
      if (value.Is<ErrorValue>()) {
        EXPECT_THAT(value.GetError().ToStatus(),
                    StatusIs(absl::StatusCode::kInvalidArgument,
                             HasSubstr("unable to find descriptor")));
      }
    }

    // Second element fails to unpack after a valid packed string.
    {
      cel::expr::conformance::proto3::TestAllTypes msg;
      google::protobuf::StringValue packed_string;
      packed_string.set_value("hello");
      ASSERT_TRUE(msg.add_repeated_any()->PackFrom(packed_string));
      msg.add_repeated_any()->set_type_url(
          "type.googleapis.com/example.UnknownType");
      google::protobuf::Arena arena;
      cel::Activation activation;
      Value msg_val =
          Value::WrapMessage(&msg, internal::GetTestingDescriptorPool(),
                             internal::GetTestingMessageFactory(), &arena);
      activation.InsertOrAssignValue("msg", std::move(msg_val));

      ASSERT_OK_AND_ASSIGN(auto value, program->Evaluate(&arena, activation));
      ASSERT_TRUE(value.Is<ErrorValue>());
      if (value.Is<ErrorValue>()) {
        EXPECT_THAT(value.GetError().ToStatus(),
                    StatusIs(absl::StatusCode::kInvalidArgument,
                             HasSubstr("unable to find descriptor")));
      }
    }
  }
}

}  // namespace
}  // namespace cel::extensions
