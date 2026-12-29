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

#include <cstdint>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "cel/expr/syntax.pb.h"
#include "google/protobuf/field_mask.pb.h"
#include "absl/status/status.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/base/ast.h"
#include "cel-cpp/common/source.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/common/value_testing.h"
#include "cel-cpp/eval/compiler/cel_expression_builder_flat_impl.h"
#include "cel-cpp/eval/compiler/comprehension_vulnerability_check.h"
#include "cel-cpp/eval/compiler/flat_expr_builder.h"
#include "cel-cpp/eval/eval/evaluator_core.h"
#include "cel-cpp/eval/public/activation.h"
#include "cel-cpp/eval/public/builtin_func_registrar.h"
#include "cel-cpp/eval/public/cel_attribute.h"
#include "cel-cpp/eval/public/cel_expression.h"
#include "cel-cpp/eval/public/cel_options.h"
#include "cel-cpp/eval/public/cel_value.h"
#include "cel-cpp/eval/public/containers/container_backed_list_impl.h"
#include "cel-cpp/eval/public/testing/matchers.h"
#include "cel-cpp/eval/testutil/test_message.pb.h"
#include "cel-cpp/extensions/bindings_ext.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/parser/parser.h"
#include "cel-cpp/parser/parser_interface.h"
#include "cel-cpp/runtime/activation.h"
#include "cel-cpp/runtime/internal/runtime_env.h"
#include "cel-cpp/runtime/internal/runtime_env_testing.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "cel-cpp/testutil/test_macros.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"
#include "google/protobuf/text_format.h"

namespace google::api::expr::runtime {

namespace {

using ::absl_testing::IsOk;
using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::cel::runtime_internal::NewTestingRuntimeEnv;
using ::cel::test::BoolValueIs;
using ::cel::test::IntValueIs;
using ::cel::test::ListValueElements;
using ::cel::test::ListValueIs;
using ::cel::expr::CheckedExpr;
using ::cel::expr::ParsedExpr;
using ::testing::ElementsAre;
using ::testing::HasSubstr;

class CelExpressionBuilderFlatImplComprehensionsTest : public testing::Test {
 public:
  CelExpressionBuilderFlatImplComprehensionsTest() = default;

  cel::RuntimeOptions GetRuntimeOptions() {
    cel::RuntimeOptions options;
    options.enable_comprehension_list_append = true;
    return options;
  }
};

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest, NestedComp) {
  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);

  ASSERT_OK_AND_ASSIGN(auto parsed_expr,
                       parser::Parse("[1, 2].filter(x, [3, 4].all(y, x < y))"));
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder.CreateExpression(&parsed_expr.expr(),
                                                &parsed_expr.source_info()));

  Activation activation;
  google::protobuf::Arena arena;
  ASSERT_OK_AND_ASSIGN(CelValue result, cel_expr->Evaluate(activation, &arena));
  ASSERT_TRUE(result.IsList());
  EXPECT_THAT(*result.ListOrDie(), testing::SizeIs(2));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest, MapComp) {
  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);

  ASSERT_OK_AND_ASSIGN(auto parsed_expr, parser::Parse("[1, 2].map(x, x * 2)"));
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder.CreateExpression(&parsed_expr.expr(),
                                                &parsed_expr.source_info()));

  Activation activation;
  google::protobuf::Arena arena;
  ASSERT_OK_AND_ASSIGN(CelValue result, cel_expr->Evaluate(activation, &arena));
  ASSERT_TRUE(result.IsList());
  EXPECT_THAT(*result.ListOrDie(), testing::SizeIs(2));
  EXPECT_THAT((*result.ListOrDie())[0],
              test::EqualsCelValue(CelValue::CreateInt64(2)));
  EXPECT_THAT((*result.ListOrDie())[1],
              test::EqualsCelValue(CelValue::CreateInt64(4)));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest, ExistsOneTrue) {
  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);

  ASSERT_OK_AND_ASSIGN(auto parsed_expr,
                       parser::Parse("[7].exists_one(a, a == 7)"));
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder.CreateExpression(&parsed_expr.expr(),
                                                &parsed_expr.source_info()));

  Activation activation;
  google::protobuf::Arena arena;
  ASSERT_OK_AND_ASSIGN(CelValue result, cel_expr->Evaluate(activation, &arena));
  EXPECT_THAT(result, test::IsCelBool(true));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest, ExistsOneFalse) {
  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);

  ASSERT_OK_AND_ASSIGN(auto parsed_expr,
                       parser::Parse("[7, 7].exists_one(a, a == 7)"));
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder.CreateExpression(&parsed_expr.expr(),
                                                &parsed_expr.source_info()));

  Activation activation;
  google::protobuf::Arena arena;
  ASSERT_OK_AND_ASSIGN(CelValue result, cel_expr->Evaluate(activation, &arena));
  EXPECT_THAT(result, test::IsCelBool(false));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest, ListCompWithUnknowns) {
  cel::RuntimeOptions options = GetRuntimeOptions();
  options.unknown_processing = UnknownProcessingOptions::kAttributeAndFunction;
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);

  ASSERT_OK_AND_ASSIGN(auto parsed_expr,
                       parser::Parse("items.exists(i, i < 0)"));
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  ASSERT_OK_AND_ASSIGN(auto cel_expr,
                       builder.CreateExpression(&parsed_expr.expr(),
                                                &parsed_expr.source_info()));

  Activation activation;
  ASSERT_THAT(
      activation.SetUnknownAttributePatterns({CelAttributePattern{
          "items",
          {CreateCelAttributeQualifierPattern(CelValue::CreateInt64(1))}}}),
      IsOk());
  ContainerBackedListImpl list_impl = ContainerBackedListImpl({
      CelValue::CreateInt64(1),
      // element items[1] is marked unknown, so the computation should produce
      // and unknown set.
      CelValue::CreateInt64(-1),
      CelValue::CreateInt64(2),
  });
  activation.InsertValue("items", CelValue::CreateList(&list_impl));

  google::protobuf::Arena arena;
  ASSERT_OK_AND_ASSIGN(CelValue result, cel_expr->Evaluate(activation, &arena));
  ASSERT_TRUE(result.IsUnknownSet()) << result.DebugString();

  const auto& attrs = result.UnknownSetOrDie()->unknown_attributes();
  EXPECT_THAT(attrs, testing::SizeIs(1));
  EXPECT_THAT(attrs.begin()->variable_name(), testing::Eq("items"));
  EXPECT_THAT(attrs.begin()->qualifier_path(), testing::SizeIs(1));
  EXPECT_THAT(attrs.begin()->qualifier_path().at(0).GetInt64Key().value(),
              testing::Eq(1));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       InvalidComprehensionWithRewrite) {
  CheckedExpr expr;
  // The rewrite step which occurs when an identifier gets a more qualified name
  // from the reference map has the potential to make invalid comprehensions
  // appear valid, by populating missing fields with default values.
  // var.<macro>(x, <missing>)
  google::protobuf::TextFormat::ParseFromString(
      R"pb(
        reference_map {
          key: 1
          value { name: "qualified.var" }
        }
        expr {
          comprehension_expr {
            iter_var: "x"
            iter_range {
              id: 1
              ident_expr { name: "var" }
            }
            accu_var: "y"
            accu_init {
              id: 1
              const_expr { bool_value: true }
            }
          }
        })pb",
      &expr);
  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  EXPECT_THAT(builder.CreateExpression(&expr).status(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       testing::AnyOf(HasSubstr("Invalid comprehension"),
                                      HasSubstr("Invalid empty expression"))));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       ComprehensionWithConcatVulernability) {
  CheckedExpr expr;
  // The comprehension loop step performs an unsafe concatenation of the
  // accumulation variable with itself or one of its children.
  google::protobuf::TextFormat::ParseFromString(
      R"pb(
        expr {
          comprehension_expr {
            iter_var: "x"
            iter_range { ident_expr { name: "var" } }
            accu_var: "y"
            accu_init { list_expr {} }
            result { ident_expr { name: "y" } }
            loop_condition { const_expr { bool_value: true } }
            loop_step {
              call_expr {
                function: "_?_:_"
                args { const_expr { bool_value: true } }
                args { ident_expr { name: "y" } }
                args {
                  call_expr {
                    function: "_+_"
                    args {
                      call_expr {
                        function: "dyn"
                        args { ident_expr { name: "y" } }
                      }
                    }
                    args {
                      call_expr {
                        function: "_[_]"
                        args { ident_expr { name: "y" } }
                        args { const_expr { int64_value: 0 } }
                      }
                    }
                  }
                }
              }
            }
          }
        })pb",
      &expr);

  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);
  builder.flat_expr_builder().AddProgramOptimizer(
      CreateComprehensionVulnerabilityCheck());
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  EXPECT_THAT(builder.CreateExpression(&expr).status(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("memory exhaustion vulnerability")));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       ComprehensionWithListVulernability) {
  CheckedExpr expr;
  // The comprehension
  google::protobuf::TextFormat::ParseFromString(
      R"pb(
        expr {
          comprehension_expr {
            iter_var: "x"
            iter_range { ident_expr { name: "var" } }
            accu_var: "y"
            accu_init { list_expr {} }
            result { ident_expr { name: "y" } }
            loop_condition { const_expr { bool_value: true } }
            loop_step {
              list_expr {
                elements { ident_expr { name: "y" } }
                elements {
                  list_expr {
                    elements {
                      select_expr {
                        operand { ident_expr { name: "y" } }
                        field: "z"
                      }
                    }
                  }
                }
              }
            }
          }
        }
      )pb",
      &expr);

  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);
  builder.flat_expr_builder().AddProgramOptimizer(
      CreateComprehensionVulnerabilityCheck());
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  EXPECT_THAT(builder.CreateExpression(&expr).status(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("memory exhaustion vulnerability")));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       ComprehensionWithStructVulernability) {
  CheckedExpr expr;
  // The comprehension loop step builds a deeply nested struct which expands
  // exponentially.
  google::protobuf::TextFormat::ParseFromString(
      R"pb(
        expr {
          comprehension_expr {
            iter_var: "x"
            iter_range { ident_expr { name: "var" } }
            accu_var: "y"
            accu_init { list_expr {} }
            result { ident_expr { name: "y" } }
            loop_condition { const_expr { bool_value: true } }
            loop_step {
              struct_expr {
                entries {
                  map_key { const_expr { string_value: "key" } }
                  value { ident_expr { name: "y" } }
                }
                entries {
                  map_key { const_expr { string_value: "present" } }
                  value {
                    select_expr {
                      test_only: true
                      operand { ident_expr { name: "y" } }
                      field: "z"
                    }
                  }
                }
                entries {
                  map_key { const_expr { string_value: "key_subset" } }
                  value {
                    select_expr {
                      operand { ident_expr { name: "y" } }
                      field: "z"
                    }
                  }
                }
              }
            }
          }
        }
      )pb",
      &expr);

  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);
  builder.flat_expr_builder().AddProgramOptimizer(
      CreateComprehensionVulnerabilityCheck());
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  EXPECT_THAT(builder.CreateExpression(&expr).status(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("memory exhaustion vulnerability")));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       ComprehensionWithNestedComprehensionResultVulernability) {
  CheckedExpr expr;
  // The nested comprehension performs an unsafe concatenation on the parent
  // accumulator variable within its 'result' expression.
  //
  // The inner-most comprehension shadows its parent, but still refers to its
  // oldest ancestor. It, however, does not do anything unsafe.
  google::protobuf::TextFormat::ParseFromString(
      R"pb(
        expr { comprehension_expr {
          iter_var: "x"
          iter_range { ident_expr { name: "var" } }
          accu_var: "y"
          accu_init { list_expr {} }
          result { ident_expr { name: "y" } }
          loop_condition { const_expr { bool_value: true } }
          loop_step {
            comprehension_expr {
              iter_var: "x"
              iter_range { ident_expr { name: "y" } }
              accu_var: "z"
              accu_init { list_expr {} }
              result {
                call_expr {
                  function: "_+_"
                  args { ident_expr { name: "y" } }
                  args { ident_expr { name: "y" } }
                }
              }
              loop_condition { const_expr { bool_value: true } }
              loop_step {
                comprehension_expr {
                  iter_var: "x"
                  iter_range { ident_expr { name: "y" } }
                  accu_var: "z"
                  accu_init { list_expr {} }
                  result {
                    call_expr {
                      function: "dyn"
                      args { ident_expr { name: "y" } }
                    }
                  }
                  loop_condition { const_expr { bool_value: true } }
                  loop_step {
                    call_expr {
                      function: "dyn"
                      args { ident_expr { name: "y" } }
                    }
                  }
                }
              }
            }
          }
        }
      )pb",
      &expr);

  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);
  builder.flat_expr_builder().AddProgramOptimizer(
      CreateComprehensionVulnerabilityCheck());
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  EXPECT_THAT(builder.CreateExpression(&expr).status(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("memory exhaustion vulnerability")));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       ComprehensionWithNestedComprehensionLoopStepVulernability) {
  CheckedExpr expr;
  // The nested comprehension performs an unsafe concatenation on the parent
  // accumulator variable within its 'loop_step'.
  google::protobuf::TextFormat::ParseFromString(
      R"pb(
        expr {
          comprehension_expr {
            iter_var: "x"
            iter_range { ident_expr { name: "var" } }
            accu_var: "y"
            accu_init { list_expr {} }
            result { ident_expr { name: "y" } }
            loop_condition { const_expr { bool_value: true } }
            loop_step {
              comprehension_expr {
                iter_var: "x"
                iter_range { ident_expr { name: "y" } }
                accu_var: "z"
                accu_init { list_expr {} }
                result { ident_expr { name: "z" } }
                loop_condition { const_expr { bool_value: true } }
                loop_step {
                  call_expr {
                    function: "_+_"
                    args { ident_expr { name: "y" } }
                    args { ident_expr { name: "y" } }
                  }
                }
              }
            }
          }
        }
      )pb",
      &expr);

  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);
  builder.flat_expr_builder().AddProgramOptimizer(
      CreateComprehensionVulnerabilityCheck());
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  EXPECT_THAT(builder.CreateExpression(&expr).status(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("memory exhaustion vulnerability")));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       ComprehensionWithNestedComprehensionLoopStepVulernabilityResult) {
  CheckedExpr expr;
  // The nested comprehension performs an unsafe concatenation on the parent
  // accumulator.
  google::protobuf::TextFormat::ParseFromString(
      R"pb(
        expr {
          comprehension_expr {
            iter_var: "outer_iter"
            iter_range { ident_expr { name: "input_list" } }
            accu_var: "outer_accu"
            accu_init { ident_expr { name: "input_list" } }
            loop_condition {
              id: 3
              const_expr { bool_value: true }
            }
            loop_step {
              comprehension_expr {
                # the iter_var shadows the outer accumulator on the loop step
                # but not the result step.
                iter_var: "outer_accu"
                iter_range { list_expr {} }
                accu_var: "inner_accu"
                accu_init { list_expr {} }
                loop_condition { const_expr { bool_value: true } }
                loop_step { list_expr {} }
                result {
                  call_expr {
                    function: "_+_"
                    args { ident_expr { name: "outer_accu" } }
                    args { ident_expr { name: "outer_accu" } }
                  }
                }
              }
            }
            result { list_expr {} }
          }
        }
      )pb",
      &expr);

  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv());
  builder.flat_expr_builder().AddProgramOptimizer(
      CreateComprehensionVulnerabilityCheck());
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  EXPECT_THAT(builder.CreateExpression(&expr).status(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("memory exhaustion vulnerability")));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       ComprehensionWithNestedComprehensionLoopStepIterRangeVulnerability) {
  CheckedExpr expr;
  // The nested comprehension unsafely modifies the parent accumulator
  // (outer_accu) being used as a iterable range
  google::protobuf::TextFormat::ParseFromString(
      R"pb(
        expr {
          comprehension_expr {
            iter_var: "x"
            iter_range { ident_expr { name: "input_list" } }
            accu_var: "outer_accu"
            accu_init { ident_expr { name: "input_list" } }
            loop_condition { const_expr { bool_value: true } }
            loop_step {
              comprehension_expr {
                iter_var: "y"
                iter_range { ident_expr { name: "outer_accu" } }
                accu_var: "inner_accu"
                accu_init { ident_expr { name: "outer_accu" } }
                loop_condition { const_expr { bool_value: true } }
                loop_step {
                  call_expr {
                    function: "_+_"
                    args { ident_expr { name: "inner_accu" } }
                    args { const_expr { string_value: "12345" } }
                  }
                }
                result { ident_expr { name: "inner_accu" } }
              }
            }
            result { ident_expr { name: "outer_accu" } }
          }
        }
      )pb",
      &expr);

  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv());
  builder.flat_expr_builder().AddProgramOptimizer(
      CreateComprehensionVulnerabilityCheck());
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));
  EXPECT_THAT(builder.CreateExpression(&expr).status(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("memory exhaustion vulnerability")));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       InvalidBindComprehension) {
  ParsedExpr expr;
  // Trivial comprehensions (such as cel.bind), are optimized by skipping the
  // planning for the loop step, however the planner will still warn if the
  // loop step references the unused var.
  ASSERT_TRUE(google::protobuf::TextFormat::ParseFromString(
      R"pb(
        expr {
          comprehension_expr {
            iter_var: "#unused"
            iter_range {
              id: 1
              list_expr {}
            }
            accu_var: "bind_var"
            accu_init {
              id: 1
              const_expr { bool_value: true }
            }
            loop_step {
              call_expr {
                function: "_&&_"
                args { ident_expr { name: "#unused" } }
                args { ident_expr { name: "bind_var" } }
              }
            }
            loop_condition { const_expr { bool_value: false } }
            result { ident_expr { name: "bind_var" } }
          }
        })pb",
      &expr));

  cel::RuntimeOptions options = GetRuntimeOptions();
  CelExpressionBuilderFlatImpl builder(NewTestingRuntimeEnv(), options);
  ASSERT_OK(RegisterBuiltinFunctions(builder.GetRegistry()));

  EXPECT_THAT(
      builder.CreateExpression(&(expr.expr()), nullptr).status(),
      StatusIs(
          absl::StatusCode::kInvalidArgument,
          HasSubstr("Unexpected iter_var access in trivial comprehension")));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       BindInsideComprehensionWithComprehensionInInitIterStackCount) {
  std::unique_ptr<cel::ParserBuilder> parser_builder = cel::NewParserBuilder();
  ASSERT_THAT(
      parser_builder->AddLibrary(cel::extensions::BindingsParserLibrary()),
      IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Parser> parser,
                       parser_builder->Build());

  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Source> source,
      parser->PrepareSource(
          "[[1, 2], [3, 4]].map(l, cel.bind(filtered, l.filter(x, x > 1), "
          "size(filtered) > 0 ? filtered[0] : 0)) == [2, 3]"));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast, parser->Parse(*source));

  cel::RuntimeOptions options = GetRuntimeOptions();
  std::shared_ptr<cel::runtime_internal::RuntimeEnv> env =
      NewTestingRuntimeEnv();
  CelExpressionBuilderFlatImpl builder(env, options);
  ASSERT_THAT(RegisterBuiltinFunctions(builder.GetRegistry()), IsOk());

  ASSERT_OK_AND_ASSIGN(
      FlatExpression flat_expr,
      builder.flat_expr_builder().CreateExpressionImpl(std::move(ast),
                                                       /*issues=*/nullptr));
  EXPECT_EQ(flat_expr.iterator_stack_size(), 2);

  cel::Activation activation;
  google::protobuf::Arena arena;
  FlatExpressionEvaluatorState state = flat_expr.MakeEvaluatorState(
      env->descriptor_pool.get(), env->MutableMessageFactory(), &arena);
  ASSERT_OK_AND_ASSIGN(
      cel::Value result,
      flat_expr.EvaluateWithCallback(activation, /*embedder_context=*/nullptr,
                                     EvaluationListener(), state));
  EXPECT_THAT(result, cel::test::BoolValueIs(true));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       BlockWithComprehensionInBindingAndBodyIterStackCount) {
  std::unique_ptr<cel::ParserBuilder> parser_builder = cel::NewParserBuilder();
  ASSERT_THAT(parser_builder->AddLibrary(cel::test::TestMacrosParserLibrary()),
              IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Parser> parser,
                       parser_builder->Build());

  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Source> source,
      parser->PrepareSource(
          "cel.block([[1, 2, 3].filter(x, x > 1), [1, 2, 3].filter(x, x < 3)], "
          "[1, 2].map(y, y in cel.index(0) || y in cel.index(1))) == [true, "
          "true]"));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast, parser->Parse(*source));

  cel::RuntimeOptions options = GetRuntimeOptions();
  std::shared_ptr<cel::runtime_internal::RuntimeEnv> env =
      NewTestingRuntimeEnv();
  CelExpressionBuilderFlatImpl builder(env, options);
  ASSERT_THAT(RegisterBuiltinFunctions(builder.GetRegistry()), IsOk());

  ASSERT_OK_AND_ASSIGN(
      FlatExpression flat_expr,
      builder.flat_expr_builder().CreateExpressionImpl(std::move(ast),
                                                       /*issues=*/nullptr));
  EXPECT_EQ(flat_expr.iterator_stack_size(), 3);

  cel::Activation activation;
  google::protobuf::Arena arena;
  FlatExpressionEvaluatorState state = flat_expr.MakeEvaluatorState(
      env->descriptor_pool.get(), env->MutableMessageFactory(), &arena);
  ASSERT_OK_AND_ASSIGN(
      cel::Value result,
      flat_expr.EvaluateWithCallback(activation, /*embedder_context=*/nullptr,
                                     EvaluationListener(), state));
  EXPECT_THAT(result, cel::test::BoolValueIs(true));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       NonNestedComprehensionsIterStackCount) {
  std::unique_ptr<cel::ParserBuilder> parser_builder = cel::NewParserBuilder();
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Parser> parser,
                       parser_builder->Build());

  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Source> source,
      parser->PrepareSource(
          "[1, 2].map(x, x + 1) + [3, 4].filter(y, y > 3) == [2, 3, 4]"));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast, parser->Parse(*source));

  cel::RuntimeOptions options = GetRuntimeOptions();
  std::shared_ptr<cel::runtime_internal::RuntimeEnv> env =
      NewTestingRuntimeEnv();
  CelExpressionBuilderFlatImpl builder(env, options);
  ASSERT_THAT(RegisterBuiltinFunctions(builder.GetRegistry()), IsOk());

  ASSERT_OK_AND_ASSIGN(
      FlatExpression flat_expr,
      builder.flat_expr_builder().CreateExpressionImpl(std::move(ast),
                                                       /*issues=*/nullptr));
  EXPECT_EQ(flat_expr.iterator_stack_size(), 1);

  cel::Activation activation;
  google::protobuf::Arena arena;
  FlatExpressionEvaluatorState state = flat_expr.MakeEvaluatorState(
      env->descriptor_pool.get(), env->MutableMessageFactory(), &arena);
  ASSERT_OK_AND_ASSIGN(
      cel::Value result,
      flat_expr.EvaluateWithCallback(activation, /*embedder_context=*/nullptr,
                                     EvaluationListener(), state));
  EXPECT_THAT(result, cel::test::BoolValueIs(true));
}

TEST_F(CelExpressionBuilderFlatImplComprehensionsTest,
       BindEmitsLeadingClearSlotStep) {
  std::unique_ptr<cel::ParserBuilder> parser_builder = cel::NewParserBuilder();
  ASSERT_THAT(
      parser_builder->AddLibrary(cel::extensions::BindingsParserLibrary()),
      IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Parser> parser,
                       parser_builder->Build());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Source> source,
                       parser->PrepareSource("cel.bind(x, [a, 2], x + x)"));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast, parser->Parse(*source));

  cel::RuntimeOptions options = GetRuntimeOptions();
  std::shared_ptr<cel::runtime_internal::RuntimeEnv> env =
      NewTestingRuntimeEnv();
  CelExpressionBuilderFlatImpl builder(env, options);
  ASSERT_THAT(RegisterBuiltinFunctions(builder.GetRegistry()), IsOk());

  ASSERT_OK_AND_ASSIGN(
      FlatExpression flat_expr,
      builder.flat_expr_builder().CreateExpressionImpl(std::move(ast),
                                                       /*issues=*/nullptr));
  ASSERT_GE(flat_expr.subexpressions().size(), 2);
  ExecutionPathView main_path = flat_expr.subexpressions()[0];
  ASSERT_GE(main_path.size(), 2);
  EXPECT_EQ(main_path.front().kind(), ExpressionStepKind::kClearSlots);
  EXPECT_FALSE(main_path.front().comes_from_ast());
  EXPECT_EQ(main_path.back().kind(), ExpressionStepKind::kClearSlots);
  EXPECT_TRUE(main_path.back().comes_from_ast());

  cel::Activation activation;
  activation.InsertOrAssignValue("a", cel::IntValue(1));
  google::protobuf::Arena arena;
  FlatExpressionEvaluatorState state = flat_expr.MakeEvaluatorState(
      env->descriptor_pool.get(), env->MutableMessageFactory(), &arena);
  std::vector<int64_t> traced_ids;
  ASSERT_OK_AND_ASSIGN(
      cel::Value result,
      flat_expr.EvaluateWithCallback(
          activation, /*embedder_context=*/nullptr,
          [&](int64_t id, const cel::Value&, const google::protobuf::DescriptorPool*,
              google::protobuf::MessageFactory*, google::protobuf::Arena*) -> absl::Status {
            traced_ids.push_back(id);
            return absl::OkStatus();
          },
          state));
  EXPECT_THAT(result, ListValueIs(ListValueElements(
                          ElementsAre(IntValueIs(1), IntValueIs(2),
                                      IntValueIs(1), IntValueIs(2)),
                          env->descriptor_pool.get(),
                          env->MutableMessageFactory(), &arena)));
  EXPECT_FALSE(traced_ids.empty());
}

struct BindShortCircuitCase {
  std::string test_name;
  std::string expr;
};

class BindAfterShortCircuitedComprehensionTest
    : public testing::TestWithParam<
          std::tuple<BindShortCircuitCase, bool, bool>> {};

TEST_P(BindAfterShortCircuitedComprehensionTest, EvaluatesBoundExpression) {
  const auto& [test_case, short_circuiting, enable_subexpression_inlining] =
      GetParam();
  std::unique_ptr<cel::ParserBuilder> parser_builder = cel::NewParserBuilder();
  ASSERT_THAT(
      parser_builder->AddLibrary(cel::extensions::BindingsParserLibrary()),
      IsOk());
  ASSERT_THAT(parser_builder->AddLibrary(cel::test::TestMacrosParserLibrary()),
              IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Parser> parser,
                       parser_builder->Build());

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Source> source,
                       parser->PrepareSource(test_case.expr));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast, parser->Parse(*source));

  cel::RuntimeOptions options;
  options.enable_comprehension_list_append = true;
  options.short_circuiting = short_circuiting;
  options.enable_subexpression_inlining = enable_subexpression_inlining;
  std::shared_ptr<cel::runtime_internal::RuntimeEnv> env =
      NewTestingRuntimeEnv();
  CelExpressionBuilderFlatImpl builder(env, options);
  ASSERT_THAT(RegisterBuiltinFunctions(builder.GetRegistry()), IsOk());

  ASSERT_OK_AND_ASSIGN(
      FlatExpression flat_expr,
      builder.flat_expr_builder().CreateExpressionImpl(std::move(ast),
                                                       /*issues=*/nullptr));

  cel::Activation activation;
  activation.InsertOrAssignValue("a", cel::IntValue(1));
  google::protobuf::Arena arena;
  FlatExpressionEvaluatorState state = flat_expr.MakeEvaluatorState(
      env->descriptor_pool.get(), env->MutableMessageFactory(), &arena);
  EXPECT_THAT(
      flat_expr.EvaluateWithCallback(activation, /*embedder_context=*/nullptr,
                                     EvaluationListener(), state),
      IsOkAndHolds(BoolValueIs(true)))
      << test_case.expr;
  EXPECT_THAT(flat_expr.EvaluateWithCallback(
                  activation, /*embedder_context=*/nullptr,
                  [](int64_t, const cel::Value&, const google::protobuf::DescriptorPool*,
                     google::protobuf::MessageFactory*, google::protobuf::Arena*) -> absl::Status {
                    return absl::OkStatus();
                  },
                  state),
              IsOkAndHolds(BoolValueIs(true)))
      << test_case.expr;
}

INSTANTIATE_TEST_SUITE_P(
    BindAfterShortCircuitedComprehensionTests,
    BindAfterShortCircuitedComprehensionTest,
    testing::Combine(
        testing::ValuesIn<BindShortCircuitCase>({
            {"ExistsEarlyExit",
             "[[9, 8], [7]].exists(r, size(r) == 2) ? cel.bind(x, [a, 2], x + "
             "x) == [1, 2, 1, 2] : false"},
            {"ExistsLastItem",
             "[[9, 8], [7]].exists(r, size(r) == 1) ? cel.bind(x, [a, 2], x + "
             "x) == [1, 2, 1, 2] : false"},
            {"AllEarlyExit",
             "![[9, 8], [7]].all(r, size(r) != 2) ? cel.bind(x, [a, 2], x + "
             "x) == [1, 2, 1, 2] : false"},
            {"NestedBindAfterExistsEarlyExit",
             "[[9, 8], [7]].exists(r, size(r) == 2) ? cel.bind(x, [a, 2], "
             "cel.bind(y, [a, 3], x + y)) == [1, 2, 1, 3] : false"},
            {"BindInsideLoopAfterShortCircuit",
             "[1, 2].map(v, [[9, 8], [7]].exists(r, size(r) == 2) ? "
             "cel.bind(x, [v, 2], x + x) : []) == [[1, 2, 1, 2], [2, 2, 2, "
             "2]]"},
            {"InlinableConstantBindAfterExistsEarlyExit",
             "[[9, 8], [7]].exists(r, size(r) == 2) ? cel.bind(x, 42, x + x) "
             "== 84 : false"},
            {"InlinableIdentBindAfterExistsEarlyExit",
             "[[9, 8], [7]].exists(r, size(r) == 2) ? cel.bind(x, a, x + x) == "
             "2 : false"},
            {"BlockAfterExistsEarlyExit",
             "[[9, 8], [7]].exists(r, size(r) == 2) ? cel.block([[a, 2]], "
             "cel.index(0) + cel.index(0)) == [1, 2, 1, 2] : false"},
            {"BlockAfterAllEarlyExit",
             "![[9, 8], [7]].all(r, size(r) != 2) ? cel.block([[a, 2]], "
             "cel.index(0) + cel.index(0)) == [1, 2, 1, 2] : false"},
        }),
        /*short_circuiting=*/testing::Bool(),
        /*enable_subexpression_inlining=*/testing::Bool()),
    [](const testing::TestParamInfo<
        BindAfterShortCircuitedComprehensionTest::ParamType>& info) {
      return absl::StrCat(
          std::get<0>(info.param).test_name,
          std::get<1>(info.param) ? "ShortCircuit" : "Exhaustive",
          std::get<2>(info.param) ? "Inlined" : "NoInline");
    });

}  // namespace

}  // namespace google::api::expr::runtime
