// Copyright 2022 Google LLC
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//       https://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
#include <string>

#include "cel/expr/syntax.pb.h"
#include "absl/status/status.h"
#include "absl/strings/substitute.h"
#include "cel-cpp/eval/public/activation.h"
#include "cel-cpp/eval/public/builtin_func_registrar.h"
#include "cel-cpp/eval/public/cel_expr_builder_factory.h"
#include "cel-cpp/eval/public/cel_expression.h"
#include "cel-cpp/eval/public/cel_value.h"
#include "cel-cpp/eval/tests/request_context.pb.h"
#include "cel-cpp/eval/testutil/test_message.pb.h"
#include "cel-cpp/internal/benchmark.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/parser/parser.h"
#include "google/protobuf/arena.h"

namespace google::api::expr::runtime {
namespace {

using ::absl_testing::StatusIs;
using ::cel::expr::ParsedExpr;
using ::google::api::expr::parser::Parse;
using ::testing::HasSubstr;

// Evaluates cel expression:
// '"1" + "1" + ...'
static void BM_StrCatLocalArena(benchmark::State& state) {
  std::string expr("'1'");
  int len = state.range(0);
  auto builder = CreateCelExpressionBuilder();
  ASSERT_OK(RegisterBuiltinFunctions(builder->GetRegistry()));

  for (int i = 0; i < len; i++) {
    expr = absl::Substitute("($0 + $0)", expr);
  }

  ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr, Parse(expr));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder->CreateExpression(&parsed_expr.expr(),
                                                 &parsed_expr.source_info()));

  for (auto _ : state) {
    google::protobuf::Arena arena;
    Activation activation;
    ASSERT_OK_AND_ASSIGN(CelValue result,
                         cel_expr->Evaluate(activation, &arena));
    CelValue::StringHolder holder;
    ASSERT_TRUE(result.GetValue(&holder));
    ASSERT_EQ(holder.value().length(), 1 << len);
  }
}
BENCHMARK(BM_StrCatLocalArena)->DenseRange(0, 8, 2);

// Evaluates cel expression:
// '("1" + "1") + ...'
static void BM_StrCatSharedArena(benchmark::State& state) {
  google::protobuf::Arena arena;
  std::string expr("'1'");
  int len = state.range(0);
  auto builder = CreateCelExpressionBuilder();
  ASSERT_OK(RegisterBuiltinFunctions(builder->GetRegistry()));

  for (int i = 0; i < len; i++) {
    expr = absl::Substitute("($0 + $0)", expr);
  }

  ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr, Parse(expr));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder->CreateExpression(&parsed_expr.expr(),
                                                 &parsed_expr.source_info()));

  for (auto _ : state) {
    Activation activation;
    ASSERT_OK_AND_ASSIGN(CelValue result,
                         cel_expr->Evaluate(activation, &arena));
    CelValue::StringHolder holder;
    ASSERT_TRUE(result.GetValue(&holder));
    ASSERT_EQ(holder.value().length(), 1 << len);
  }
}

// Expression grows exponentially.
BENCHMARK(BM_StrCatSharedArena)->DenseRange(0, 8, 2);

// Series of simple expressions that are expected to require an allocation.
static void BM_AllocateString(benchmark::State& state) {
  google::protobuf::Arena arena;
  std::string expr("'1' + '1'");
  auto builder = CreateCelExpressionBuilder();
  ASSERT_OK(RegisterBuiltinFunctions(builder->GetRegistry()));

  ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr, Parse(expr));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder->CreateExpression(&parsed_expr.expr(),
                                                 &parsed_expr.source_info()));

  for (auto _ : state) {
    Activation activation;
    ASSERT_OK_AND_ASSIGN(CelValue result,
                         cel_expr->Evaluate(activation, &arena));
    CelValue::StringHolder holder;
    ASSERT_TRUE(result.GetValue(&holder));
    ASSERT_EQ(holder.value(), "11");
  }
}
BENCHMARK(BM_AllocateString);

static void BM_AllocateError(benchmark::State& state) {
  google::protobuf::Arena arena;
  std::string expr("1 / 0");
  auto builder = CreateCelExpressionBuilder();
  ASSERT_OK(RegisterBuiltinFunctions(builder->GetRegistry()));

  ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr, Parse(expr));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder->CreateExpression(&parsed_expr.expr(),
                                                 &parsed_expr.source_info()));

  for (auto _ : state) {
    Activation activation;
    ASSERT_OK_AND_ASSIGN(CelValue result,
                         cel_expr->Evaluate(activation, &arena));
    const CelError* value;
    ASSERT_TRUE(result.GetValue(&value));
    ASSERT_THAT(*value, StatusIs(absl::StatusCode::kInvalidArgument,
                                 HasSubstr("divide by zero")));
  }
}
BENCHMARK(BM_AllocateError);

static void BM_AllocateMap(benchmark::State& state) {
  google::protobuf::Arena arena;
  std::string expr("{1: 2, 3: 4}");
  auto builder = CreateCelExpressionBuilder();
  ASSERT_OK(RegisterBuiltinFunctions(builder->GetRegistry()));

  ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr, Parse(expr));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder->CreateExpression(&parsed_expr.expr(),
                                                 &parsed_expr.source_info()));

  for (auto _ : state) {
    Activation activation;
    ASSERT_OK_AND_ASSIGN(CelValue result,
                         cel_expr->Evaluate(activation, &arena));
    ASSERT_TRUE(result.IsMap());
  }
}

BENCHMARK(BM_AllocateMap);

static void BM_AllocateMessage(benchmark::State& state) {
  google::protobuf::Arena arena;
  std::string expr(
      "google.api.expr.runtime.RequestContext{"
      "ip: '192.168.0.1',"
      "path: '/root'}");
  // Make sure RequestContext is loaded in the generated descriptor pool.
  RequestContext context;
  static_cast<void>(context);
  auto builder = CreateCelExpressionBuilder();
  ASSERT_OK(RegisterBuiltinFunctions(builder->GetRegistry()));

  ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr, Parse(expr));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder->CreateExpression(&parsed_expr.expr(),
                                                 &parsed_expr.source_info()));

  for (auto _ : state) {
    Activation activation;
    ASSERT_OK_AND_ASSIGN(CelValue result,
                         cel_expr->Evaluate(activation, &arena));
    ASSERT_TRUE(result.IsMessage());
  }
}

BENCHMARK(BM_AllocateMessage);

static void BM_AllocateLargeMessage(benchmark::State& state) {
  // Make sure TestMessage is loaded in the generated descriptor pool.
  TestMessage message;
  static_cast<void>(message);

  google::protobuf::Arena arena;
  std::string expr(R"(
  google.api.expr.runtime.TestMessage{
      string_value: 'GET',
      int64_value: 1025,
      string_int32_map: {"abc": 123, "def": 456},
      message_value: google.api.expr.runtime.TestMessage{
        string_value: 'www.example.com',
        string_list: ['192.168.0.1', 'root'],
        string_int32_map: {"abc": 123, "def": 456}
      },
      string_message_map: {
        "source": google.api.expr.runtime.TestMessage{
          string_value: '192.168.0.1',
          int64_value: 1025
        },
        "resource": google.api.expr.runtime.TestMessage{
          string_int32_map: {"abc": 123, "def": 456}
        }
      }
  })");
  auto builder = CreateCelExpressionBuilder();
  ASSERT_OK(RegisterBuiltinFunctions(builder->GetRegistry()));

  ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr, Parse(expr));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder->CreateExpression(&parsed_expr.expr(),
                                                 &parsed_expr.source_info()));

  for (auto _ : state) {
    Activation activation;
    ASSERT_OK_AND_ASSIGN(CelValue result,
                         cel_expr->Evaluate(activation, &arena));
    ASSERT_TRUE(result.IsMessage());
  }
}

BENCHMARK(BM_AllocateLargeMessage);

static void BM_AllocateList(benchmark::State& state) {
  google::protobuf::Arena arena;
  std::string expr("[1, 2, 3, 4]");
  auto builder = CreateCelExpressionBuilder();
  ASSERT_OK(RegisterBuiltinFunctions(builder->GetRegistry()));

  ASSERT_OK_AND_ASSIGN(ParsedExpr parsed_expr, Parse(expr));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder->CreateExpression(&parsed_expr.expr(),
                                                 &parsed_expr.source_info()));

  for (auto _ : state) {
    Activation activation;
    ASSERT_OK_AND_ASSIGN(CelValue result,
                         cel_expr->Evaluate(activation, &arena));
    ASSERT_TRUE(result.IsList());
  }
}
BENCHMARK(BM_AllocateList);

}  // namespace
}  // namespace google::api::expr::runtime
