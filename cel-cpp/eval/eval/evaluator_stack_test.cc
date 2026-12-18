#include "cel-cpp/eval/eval/evaluator_stack.h"

#include "cel-cpp/base/attribute.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/eval/eval/attribute_trail.h"
#include "cel-cpp/internal/testing.h"

namespace google::api::expr::runtime {

namespace {

// Test Value Stack Push/Pop operation
TEST(EvaluatorStackTest, StackPushPop) {
  cel::Attribute attribute("name", {});
  EvaluatorStack stack(10);
  stack.Push(cel::IntValue(1));
  stack.Push(cel::IntValue(2), AttributeTrail());
  stack.Push(cel::IntValue(3), AttributeTrail());

  ASSERT_EQ(stack.Peek().GetInt().NativeValue(), 3);

  stack.Pop(1);

  ASSERT_EQ(stack.Peek().GetInt().NativeValue(), 2);

  stack.Pop(1);

  ASSERT_EQ(stack.Peek().GetInt().NativeValue(), 1);
}

// Test that inner stacks within value stack retain the equality of their sizes.
TEST(EvaluatorStackTest, StackBalanced) {
  EvaluatorStack stack(10);
  ASSERT_EQ(stack.size(), stack.attribute_size());

  stack.Push(cel::IntValue(1));
  ASSERT_EQ(stack.size(), stack.attribute_size());
  stack.Push(cel::IntValue(2), AttributeTrail());
  stack.Push(cel::IntValue(3), AttributeTrail());
  ASSERT_EQ(stack.size(), stack.attribute_size());

  stack.PopAndPush(cel::IntValue(4), AttributeTrail());
  ASSERT_EQ(stack.size(), stack.attribute_size());
  stack.PopAndPush(cel::IntValue(5));
  ASSERT_EQ(stack.size(), stack.attribute_size());

  stack.Pop(3);
  ASSERT_EQ(stack.size(), stack.attribute_size());
}

TEST(EvaluatorStackTest, Clear) {
  EvaluatorStack stack(10);
  ASSERT_EQ(stack.size(), stack.attribute_size());

  stack.Push(cel::IntValue(1));
  stack.Push(cel::IntValue(2), AttributeTrail());
  stack.Push(cel::IntValue(3), AttributeTrail());
  ASSERT_EQ(stack.size(), 3);

  stack.Clear();
  ASSERT_EQ(stack.size(), 0);
  ASSERT_TRUE(stack.empty());
}

}  // namespace

}  // namespace google::api::expr::runtime
