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

#include "cel-cpp/runtime/standard/arithmetic_functions.h"

#include <cstdint>
#include <limits>

#include "absl/status/status.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/base/builtins.h"
#include "cel-cpp/base/function_adapter.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/internal/overflow.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/runtime/function.h"
#include "cel-cpp/runtime/function_registry.h"
#include "cel-cpp/runtime/runtime_options.h"

namespace cel {
namespace {

// Template functions providing arithmetic operations
template <class Type>
Value Add(Type v0, Type v1, const Function::InvokeContext& context);

template <>
Value Add<int64_t>(int64_t v0, int64_t v1,
                   const Function::InvokeContext& context) {
  auto sum = cel::internal::CheckedAdd(v0, v1);
  if (!sum.ok()) {
    return ErrorValue::From(sum.status(), context.arena());
  }
  return IntValue(*sum);
}

template <>
Value Add<uint64_t>(uint64_t v0, uint64_t v1,
                    const Function::InvokeContext& context) {
  auto sum = cel::internal::CheckedAdd(v0, v1);
  if (!sum.ok()) {
    return ErrorValue::From(sum.status(), context.arena());
  }
  return UintValue(*sum);
}

template <>
Value Add<double>(double v0, double v1, const Function::InvokeContext&) {
  return DoubleValue(v0 + v1);
}

template <class Type>
Value Sub(Type v0, Type v1, const Function::InvokeContext& context);

template <>
Value Sub<int64_t>(int64_t v0, int64_t v1,
                   const Function::InvokeContext& context) {
  auto diff = cel::internal::CheckedSub(v0, v1);
  if (!diff.ok()) {
    return ErrorValue::From(diff.status(), context.arena());
  }
  return IntValue(*diff);
}

template <>
Value Sub<uint64_t>(uint64_t v0, uint64_t v1,
                    const Function::InvokeContext& context) {
  auto diff = cel::internal::CheckedSub(v0, v1);
  if (!diff.ok()) {
    return ErrorValue::From(diff.status(), context.arena());
  }
  return UintValue(*diff);
}

template <>
Value Sub<double>(double v0, double v1, const Function::InvokeContext&) {
  return DoubleValue(v0 - v1);
}

template <class Type>
Value Mul(Type v0, Type v1, const Function::InvokeContext& context);

template <>
Value Mul<int64_t>(int64_t v0, int64_t v1,
                   const Function::InvokeContext& context) {
  auto prod = cel::internal::CheckedMul(v0, v1);
  if (!prod.ok()) {
    return ErrorValue::From(prod.status(), context.arena());
  }
  return IntValue(*prod);
}

template <>
Value Mul<uint64_t>(uint64_t v0, uint64_t v1,
                    const Function::InvokeContext& context) {
  auto prod = cel::internal::CheckedMul(v0, v1);
  if (!prod.ok()) {
    return ErrorValue::From(prod.status(), context.arena());
  }
  return UintValue(*prod);
}

template <>
Value Mul<double>(double v0, double v1, const Function::InvokeContext&) {
  return DoubleValue(v0 * v1);
}

template <class Type>
Value Div(Type v0, Type v1, const Function::InvokeContext& context);

// Division operations for integer types should check for
// division by 0
template <>
Value Div<int64_t>(int64_t v0, int64_t v1,
                   const Function::InvokeContext& context) {
  auto quot = cel::internal::CheckedDiv(v0, v1);
  if (!quot.ok()) {
    return ErrorValue::From(quot.status(), context.arena());
  }
  return IntValue(*quot);
}

// Division operations for integer types should check for
// division by 0
template <>
Value Div<uint64_t>(uint64_t v0, uint64_t v1,
                    const Function::InvokeContext& context) {
  auto quot = cel::internal::CheckedDiv(v0, v1);
  if (!quot.ok()) {
    return ErrorValue::From(quot.status(), context.arena());
  }
  return UintValue(*quot);
}

template <>
Value Div<double>(double v0, double v1, const Function::InvokeContext&) {
  static_assert(std::numeric_limits<double>::is_iec559,
                "Division by zero for doubles must be supported");

  // For double, division will result in +/- inf
  return DoubleValue(v0 / v1);
}

// Modulo operation
template <class Type>
Value Modulo(Type v0, Type v1, const Function::InvokeContext& context);

// Modulo operations for integer types should check for
// division by 0
template <>
Value Modulo<int64_t>(int64_t v0, int64_t v1,
                      const Function::InvokeContext& context) {
  auto mod = cel::internal::CheckedMod(v0, v1);
  if (!mod.ok()) {
    return ErrorValue::From(mod.status(), context.arena());
  }
  return IntValue(*mod);
}

template <>
Value Modulo<uint64_t>(uint64_t v0, uint64_t v1,
                       const Function::InvokeContext& context) {
  auto mod = cel::internal::CheckedMod(v0, v1);
  if (!mod.ok()) {
    return ErrorValue::From(mod.status(), context.arena());
  }
  return UintValue(*mod);
}

// Helper method
// Registers all arithmetic functions for template parameter type.
template <class Type>
absl::Status RegisterArithmeticFunctionsForType(FunctionRegistry& registry) {
  using FunctionAdapter = cel::BinaryFunctionAdapter<Value, Type, Type>;
  CEL_RETURN_IF_ERROR(registry.Register(
      FunctionAdapter::CreateDescriptor(cel::builtin::kAdd, false),
      FunctionAdapter::WrapFunction(&Add<Type>)));

  CEL_RETURN_IF_ERROR(registry.Register(
      FunctionAdapter::CreateDescriptor(cel::builtin::kSubtract, false),
      FunctionAdapter::WrapFunction(&Sub<Type>)));

  CEL_RETURN_IF_ERROR(registry.Register(
      FunctionAdapter::CreateDescriptor(cel::builtin::kMultiply, false),
      FunctionAdapter::WrapFunction(&Mul<Type>)));

  return registry.Register(
      FunctionAdapter::CreateDescriptor(cel::builtin::kDivide, false),
      FunctionAdapter::WrapFunction(&Div<Type>));
}

}  // namespace

absl::Status RegisterArithmeticFunctions(FunctionRegistry& registry,
                                         const RuntimeOptions& options) {
  CEL_RETURN_IF_ERROR(RegisterArithmeticFunctionsForType<int64_t>(registry));
  CEL_RETURN_IF_ERROR(RegisterArithmeticFunctionsForType<uint64_t>(registry));
  CEL_RETURN_IF_ERROR(RegisterArithmeticFunctionsForType<double>(registry));

  // Modulo
  CEL_RETURN_IF_ERROR(registry.Register(
      BinaryFunctionAdapter<Value, int64_t, int64_t>::CreateDescriptor(
          cel::builtin::kModulo, false),
      BinaryFunctionAdapter<Value, int64_t, int64_t>::WrapFunction(
          &Modulo<int64_t>)));

  CEL_RETURN_IF_ERROR(registry.Register(
      BinaryFunctionAdapter<Value, uint64_t, uint64_t>::CreateDescriptor(
          cel::builtin::kModulo, false),
      BinaryFunctionAdapter<Value, uint64_t, uint64_t>::WrapFunction(
          &Modulo<uint64_t>)));

  // Negation group
  CEL_RETURN_IF_ERROR(registry.Register(
      UnaryFunctionAdapter<Value, int64_t>::CreateDescriptor(cel::builtin::kNeg,
                                                             false),
      UnaryFunctionAdapter<Value, int64_t>::WrapFunction(
          [](int64_t value, const Function::InvokeContext& context) -> Value {
            auto inv = cel::internal::CheckedNegation(value);
            if (!inv.ok()) {
              return ErrorValue::From(inv.status(), context.arena());
            }
            return IntValue(*inv);
          })));

  return registry.Register(
      UnaryFunctionAdapter<double, double>::CreateDescriptor(cel::builtin::kNeg,
                                                             false),
      UnaryFunctionAdapter<double, double>::WrapFunction(
          [](double value) -> double { return -value; }));
}

}  // namespace cel
