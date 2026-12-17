#include "cel-cpp/eval/eval/shadowable_value_step.h"

#include <memory>
#include <string>
#include <utility>

#include "absl/base/nullability.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/base/type_provider.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/eval/eval/cel_expression_flat_impl.h"
#include "cel-cpp/eval/eval/evaluator_core.h"
#include "cel-cpp/eval/internal/interop.h"
#include "cel-cpp/eval/public/activation.h"
#include "cel-cpp/eval/public/cel_value.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/runtime/internal/runtime_env.h"
#include "cel-cpp/runtime/internal/runtime_env_testing.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "google/protobuf/arena.h"

namespace google::api::expr::runtime {

namespace {

using ::cel::TypeProvider;
using ::cel::interop_internal::CreateTypeValueFromView;
using ::cel::runtime_internal::NewTestingRuntimeEnv;
using ::cel::runtime_internal::RuntimeEnv;
using ::google::protobuf::Arena;
using ::testing::Eq;

absl::StatusOr<CelValue> RunShadowableExpression(
    const absl_nonnull std::shared_ptr<const RuntimeEnv>& env,
    absl::string_view identifier, cel::Value value,
    const Activation& activation, Arena* arena) {
  CEL_ASSIGN_OR_RETURN(auto step,
                       CreateShadowableValueStep(identifier, std::move(value)));
  ExecutionPath path;
  path.push_back(ExpressionStep::MakeGenericStep(std::move(step), 1));

  CelExpressionFlatImpl impl(
      env, FlatExpression(std::move(path), /*comprehension_slot_count=*/0,
                          env->type_registry.GetComposedTypeProvider(),
                          cel::RuntimeOptions{}, /*arena=*/nullptr, {}));
  return impl.Evaluate(activation, arena);
}

TEST(ShadowableValueStepTest, TestEvaluateNoShadowing) {
  absl_nonnull std::shared_ptr<const RuntimeEnv> env = NewTestingRuntimeEnv();
  std::string type_name = "google.api.expr.runtime.TestMessage";

  Activation activation;
  Arena arena;

  auto type_value = CreateTypeValueFromView(&arena, type_name);
  ASSERT_OK_AND_ASSIGN(
      auto value,
      RunShadowableExpression(env, type_name, type_value, activation, &arena));

  ASSERT_TRUE(value.IsCelType());
  EXPECT_THAT(value.CelTypeOrDie().value(), Eq(type_name));
}

TEST(ShadowableValueStepTest, TestEvaluateShadowedIdentifier) {
  absl_nonnull std::shared_ptr<const RuntimeEnv> env = NewTestingRuntimeEnv();
  std::string type_name = "int";
  auto shadow_value = CelValue::CreateInt64(1024L);

  Activation activation;
  activation.InsertValue(type_name, shadow_value);
  Arena arena;

  auto type_value = CreateTypeValueFromView(&arena, type_name);
  ASSERT_OK_AND_ASSIGN(
      auto value,
      RunShadowableExpression(env, type_name, type_value, activation, &arena));

  ASSERT_TRUE(value.IsInt64());
  EXPECT_THAT(value.Int64OrDie(), Eq(1024L));
}

}  // namespace

}  // namespace google::api::expr::runtime
