// Copyright 2023 Google LLC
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

#include "cel-cpp/eval/eval/lazy_init_step.h"

#include <cstddef>
#include <vector>

#include "cel-cpp/base/type_provider.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/eval/eval/comprehension_slots.h"
#include "cel-cpp/eval/eval/evaluator_core.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/internal/testing_descriptor_pool.h"
#include "cel-cpp/internal/testing_message_factory.h"
#include "cel-cpp/runtime/activation.h"
#include "cel-cpp/runtime/internal/runtime_type_provider.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "google/protobuf/arena.h"

namespace google::api::expr::runtime {
namespace {

using ::cel::Activation;
using ::cel::IntValue;
using ::cel::RuntimeOptions;
using ::cel::TypeProvider;

class LazyInitStepTest : public testing::Test {
 private:
  // arbitrary numbers enough for basic tests.
  static constexpr size_t kValueStack = 5;
  static constexpr size_t kComprehensionSlotCount = 3;

 public:
  LazyInitStepTest()
      : type_provider_(cel::internal::GetTestingDescriptorPool()),
        evaluator_state_(kValueStack, kComprehensionSlotCount,
                         /*iterator_stack_size=*/0, type_provider_,
                         cel::internal::GetTestingDescriptorPool(),
                         cel::internal::GetTestingMessageFactory(), &arena_) {}

 protected:
  google::protobuf::Arena arena_;
  cel::runtime_internal::RuntimeTypeProvider type_provider_;
  FlatExpressionEvaluatorState evaluator_state_;
  RuntimeOptions runtime_options_;
  Activation activation_;
};

TEST_F(LazyInitStepTest, MakeLazyInitDoesInit) {
  ExecutionPath path;
  ExecutionPath subpath;

  path.push_back(ExpressionStep::MakeLazyInitStep(
      /*slot_index=*/0, /*subexpression_index=*/1));

  subpath.push_back(ExpressionStep::MakeConstant(cel::IntValue(42)));

  std::vector<ExecutionPathView> expression_table{path, subpath};

  ExecutionFrame frame(expression_table, activation_, runtime_options_,
                       evaluator_state_);
  ASSERT_OK_AND_ASSIGN(cel::Value value, frame.Evaluate());

  EXPECT_TRUE(value->Is<IntValue>() && value.GetInt().NativeValue() == 42);
}

TEST_F(LazyInitStepTest, MakeLazyInitSkipInit) {
  ExecutionPath path;
  ExecutionPath subpath;

  path.push_back(ExpressionStep::MakeLazyInitStep(
      /*slot_index=*/0, /*subexpression_index=*/2));

  subpath.push_back(ExpressionStep::MakeConstant(cel::IntValue(42)));

  std::vector<ExecutionPathView> expression_table{path, subpath};

  ExecutionFrame frame(expression_table, activation_, runtime_options_,
                       evaluator_state_);
  frame.comprehension_slots().Set(0, cel::IntValue(42));
  ASSERT_OK_AND_ASSIGN(cel::Value value, frame.Evaluate());

  EXPECT_TRUE(value->Is<IntValue>() && value.GetInt().NativeValue() == 42);
}

TEST_F(LazyInitStepTest, MakeAssignSlotAndPopBasic) {
  ExecutionPath path;

  path.push_back(ExpressionStep::MakeAssignSlotAndPopStep(0));

  ExecutionFrame frame(path, activation_, runtime_options_, evaluator_state_);
  frame.comprehension_slots().ClearSlot(0);

  frame.value_stack().Push(cel::IntValue(42));

  frame.Evaluate().IgnoreError();

  ComprehensionSlots::Slot* slot = frame.comprehension_slots().Get(0);
  ASSERT_TRUE(slot->Has());
  EXPECT_TRUE(slot->value()->Is<IntValue>() &&
              slot->value().GetInt().NativeValue() == 42);
  EXPECT_TRUE(frame.value_stack().empty());
}

TEST_F(LazyInitStepTest, MakeClearSlotBasic) {
  ExecutionPath path;

  path.push_back(ExpressionStep::MakeClearSlotStep(0));

  ExecutionFrame frame(path, activation_, runtime_options_, evaluator_state_);
  frame.comprehension_slots().Set(0, cel::IntValue(42));

  frame.Evaluate().IgnoreError();

  ComprehensionSlot* slot = frame.comprehension_slots().Get(0);
  ASSERT_FALSE(slot->Has());
}

TEST_F(LazyInitStepTest, MakeClearSlotsBasic) {
  ExecutionPath path;

  path.push_back(ExpressionStep::MakeClearSlotsStep(0, 2));

  ExecutionFrame frame(path, activation_, runtime_options_, evaluator_state_);
  frame.comprehension_slots().Set(0, cel::IntValue(42));
  frame.comprehension_slots().Set(1, cel::IntValue(42));

  frame.Evaluate().IgnoreError();

  EXPECT_FALSE(frame.comprehension_slots().Get(0)->Has());
  EXPECT_FALSE(frame.comprehension_slots().Get(1)->Has());
}

}  // namespace
}  // namespace google::api::expr::runtime
