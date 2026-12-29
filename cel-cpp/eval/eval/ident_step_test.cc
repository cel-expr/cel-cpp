#include "cel-cpp/eval/eval/ident_step.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "cel-cpp/base/type_provider.h"
#include "cel-cpp/common/memory.h"
#include "cel-cpp/eval/eval/cel_expression_flat_impl.h"
#include "cel-cpp/eval/eval/evaluator_core.h"
#include "cel-cpp/eval/public/activation.h"
#include "cel-cpp/eval/public/base_activation.h"
#include "cel-cpp/eval/public/cel_attribute.h"
#include "cel-cpp/eval/public/cel_function.h"
#include "cel-cpp/eval/public/cel_value.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/runtime/internal/runtime_env.h"
#include "cel-cpp/runtime/internal/runtime_env_testing.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "google/protobuf/arena.h"

namespace google::api::expr::runtime {

namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::cel::MemoryManagerRef;
using ::cel::RuntimeOptions;
using ::cel::TypeProvider;
using ::cel::runtime_internal::NewTestingRuntimeEnv;
using ::google::protobuf::Arena;
using ::testing::Eq;
using ::testing::HasSubstr;

TEST(IdentStepTest, TestIdentStep) {
  ExecutionPath path;
  path.push_back(ExpressionStep::MakeIdentifierStep(0));

  auto env = NewTestingRuntimeEnv();
  CelExpressionFlatImpl impl(
      env, FlatExpression(std::move(path), /*comprehension_slot_count=*/1,
                          env->type_registry.GetComposedTypeProvider(),
                          cel::RuntimeOptions{}, /*arena=*/nullptr,
                          IdentifierTable{{"name0", 0}}));

  Activation activation;
  Arena arena;
  std::string value("test");

  activation.InsertValue("name0", CelValue::CreateString(&value));
  absl::StatusOr<CelValue> status0 = impl.Evaluate(activation, &arena);
  ASSERT_THAT(status0, IsOk());

  CelValue result = status0.value();

  ASSERT_TRUE(result.IsString());
  EXPECT_THAT(result.StringOrDie().value(), Eq("test"));
}

TEST(IdentStepTest, TestIdentStepWithSlotCachesLookup) {
  ExecutionPath path;
  // Evaluate "name0" twice and check equality (or return the second after
  // popping the first viaComprehensionFinish / ReadSlot). Here we read the
  // identifier step twice and then read slot 1 directly.
  path.push_back(ExpressionStep::MakeIdentifierStep(
      /*ident_index=*/0, /*slot_index=*/1, /*id=*/-1));
  path.push_back(ExpressionStep::MakeAssignSlotAndPopStep(0));
  path.push_back(ExpressionStep::MakeIdentifierStep(
      /*ident_index=*/0, /*slot_index=*/1, /*id=*/-1));

  auto env = NewTestingRuntimeEnv();
  CelExpressionFlatImpl impl(
      env, FlatExpression(std::move(path), /*comprehension_slot_count=*/2,
                          env->type_registry.GetComposedTypeProvider(),
                          cel::RuntimeOptions{}, /*arena=*/nullptr,
                          IdentifierTable{{"name0", /*slot_index=*/1}}));

  class CountingActivation : public BaseActivation {
   public:
    CountingActivation(int* counter, const std::string* val)
        : counter_(counter), val_(val) {}
    std::vector<const CelFunction*> FindFunctionOverloads(
        absl::string_view) const override {
      return {};
    }
    std::optional<CelValue> FindValue(absl::string_view name,
                                      Arena*) const override {
      if (name == "name0") {
        (*counter_)++;
        return CelValue::CreateString(val_);
      }
      return std::nullopt;
    }

   private:
    int* counter_;
    const std::string* val_;
  };

  Arena arena;
  int lookup_calls = 0;
  std::string value("cached_value");
  CountingActivation activation(&lookup_calls, &value);

  absl::StatusOr<CelValue> status0 = impl.Evaluate(activation, &arena);
  ASSERT_THAT(status0, IsOk());
  ASSERT_TRUE(status0->IsString());
  EXPECT_THAT(status0->StringOrDie().value(), Eq("cached_value"));
  EXPECT_EQ(lookup_calls, 1);
}

TEST(IdentStepTest, TestIdentStepNameNotFound) {
  ExecutionPath path;
  path.push_back(ExpressionStep::MakeIdentifierStep(0));

  auto env = NewTestingRuntimeEnv();
  CelExpressionFlatImpl impl(
      env, FlatExpression(std::move(path), /*comprehension_slot_count=*/1,
                          env->type_registry.GetComposedTypeProvider(),
                          cel::RuntimeOptions{}, /*arena=*/nullptr,
                          IdentifierTable{{"name0", 0}}));

  Activation activation;
  Arena arena;

  absl::StatusOr<CelValue> status0 = impl.Evaluate(activation, &arena);
  ASSERT_THAT(status0, IsOk());

  CelValue result = status0.value();
  ASSERT_TRUE(result.IsError());
}

TEST(IdentStepTest, TestIdentStepIndexOutOfRange) {
  ExecutionPath path;
  path.push_back(ExpressionStep::MakeIdentifierStep(0));

  std::shared_ptr<cel::runtime_internal::RuntimeEnv> env =
      NewTestingRuntimeEnv();
  CelExpressionFlatImpl impl(
      env, FlatExpression(std::move(path), /*comprehension_slots_size=*/1,
                          env->type_registry.GetComposedTypeProvider(),
                          cel::RuntimeOptions{}, /*arena=*/nullptr,
                          IdentifierTable{}));

  Activation activation;
  Arena arena;

  EXPECT_THAT(impl.Evaluate(activation, &arena),
              StatusIs(absl::StatusCode::kInternal,
                       HasSubstr("identifier index out of range")));
}

TEST(IdentStepTest, DisableMissingAttributeErrorsOK) {
  ExecutionPath path;
  path.push_back(ExpressionStep::MakeIdentifierStep(0));
  cel::RuntimeOptions options;
  options.unknown_processing = cel::UnknownProcessingOptions::kDisabled;
  auto env = NewTestingRuntimeEnv();
  CelExpressionFlatImpl impl(
      env, FlatExpression(std::move(path),
                          /*comprehension_slot_count=*/1,
                          env->type_registry.GetComposedTypeProvider(), options,
                          /*arena=*/nullptr, IdentifierTable{{"name0", 0}}));

  Activation activation;
  Arena arena;
  std::string value("test");

  activation.InsertValue("name0", CelValue::CreateString(&value));
  absl::StatusOr<CelValue> status0 = impl.Evaluate(activation, &arena);
  ASSERT_THAT(status0, IsOk());

  CelValue result = status0.value();

  ASSERT_TRUE(result.IsString());
  EXPECT_THAT(result.StringOrDie().value(), Eq("test"));

  const CelAttributePattern pattern("name0", {});
  ASSERT_THAT(activation.SetMissingAttributePatterns({pattern}), IsOk());

  status0 = impl.Evaluate(activation, &arena);
  ASSERT_THAT(status0, IsOk());

  EXPECT_THAT(status0->StringOrDie().value(), Eq("test"));
}

TEST(IdentStepTest, TestIdentStepMissingAttributeErrors) {
  ExecutionPath path;
  path.push_back(ExpressionStep::MakeIdentifierStep(0));

  cel::RuntimeOptions options;
  options.unknown_processing = cel::UnknownProcessingOptions::kDisabled;
  options.enable_missing_attribute_errors = true;

  auto env = NewTestingRuntimeEnv();
  CelExpressionFlatImpl impl(
      env, FlatExpression(std::move(path),
                          /*comprehension_slot_count=*/1,
                          env->type_registry.GetComposedTypeProvider(), options,
                          /*arena=*/nullptr, IdentifierTable{{"name0", 0}}));

  Activation activation;
  Arena arena;
  std::string value("test");

  activation.InsertValue("name0", CelValue::CreateString(&value));
  absl::StatusOr<CelValue> status0 = impl.Evaluate(activation, &arena);
  ASSERT_THAT(status0, IsOk());

  CelValue result = status0.value();

  ASSERT_TRUE(result.IsString());
  EXPECT_THAT(result.StringOrDie().value(), Eq("test"));

  CelAttributePattern pattern("name0", {});
  ASSERT_THAT(activation.SetMissingAttributePatterns({pattern}), IsOk());

  status0 = impl.Evaluate(activation, &arena);
  ASSERT_THAT(status0, IsOk());

  EXPECT_EQ(status0->ErrorOrDie()->code(), absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(status0->ErrorOrDie()->message(), "MissingAttributeError: name0");
}

TEST(IdentStepTest, TestIdentStepUnknownAttribute) {
  ExecutionPath path;
  path.push_back(ExpressionStep::MakeIdentifierStep(0));

  // Expression with unknowns enabled.
  cel::RuntimeOptions options;
  options.unknown_processing = cel::UnknownProcessingOptions::kAttributeOnly;
  auto env = NewTestingRuntimeEnv();
  CelExpressionFlatImpl impl(
      env, FlatExpression(std::move(path),
                          /*comprehension_slot_count=*/1,
                          env->type_registry.GetComposedTypeProvider(), options,
                          /*arena=*/nullptr, IdentifierTable{{"name0", 0}}));

  Activation activation;
  Arena arena;
  std::string value("test");

  activation.InsertValue("name0", CelValue::CreateString(&value));
  std::vector<CelAttributePattern> unknown_patterns;
  unknown_patterns.push_back(CelAttributePattern("name_bad", {}));

  ASSERT_THAT(activation.SetUnknownAttributePatterns(unknown_patterns), IsOk());
  absl::StatusOr<CelValue> status0 = impl.Evaluate(activation, &arena);
  ASSERT_THAT(status0, IsOk());

  CelValue result = status0.value();

  ASSERT_TRUE(result.IsString());
  EXPECT_THAT(result.StringOrDie().value(), Eq("test"));

  unknown_patterns.push_back(CelAttributePattern("name0", {}));

  ASSERT_THAT(activation.SetUnknownAttributePatterns(unknown_patterns), IsOk());
  status0 = impl.Evaluate(activation, &arena);
  ASSERT_THAT(status0, IsOk());

  result = status0.value();

  ASSERT_TRUE(result.IsUnknownSet());
}

}  // namespace

}  // namespace google::api::expr::runtime
