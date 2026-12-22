// Copyright 2025 Google LLC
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
#include "cel-cpp/eval/eval/equality_steps.h"

#include <utility>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/types/span.h"
#include "cel-cpp/base/builtins.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/common/value_kind.h"
#include "cel-cpp/eval/eval/attribute_trail.h"
#include "cel-cpp/eval/eval/evaluator_core.h"
#include "cel-cpp/internal/number.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/runtime/internal/errors.h"
#include "cel-cpp/runtime/standard/equality_functions.h"

namespace google::api::expr::runtime {

namespace {

using ::cel::BoolValue;
using ::cel::IntValue;
using ::cel::MapValue;
using ::cel::UintValue;
using ::cel::Value;

using ::cel::ValueKind;
using ::cel::internal::Number;
using ::cel::runtime_internal::ValueEqualImpl;

absl::StatusOr<Value> EvaluateEquality(
    ExecutionFrameBase& frame, const Value& lhs, const AttributeTrail& lhs_attr,
    const Value& rhs, const AttributeTrail& rhs_attr, bool negation) {
  if (lhs.IsError()) {
    return lhs;
  }

  if (rhs.IsError()) {
    return rhs;
  }

  if (frame.unknown_processing_enabled()) {
    UnknownAccumulator accumulator(frame.unknown_tree());
    accumulator.MaybeAdd(lhs, lhs_attr);
    accumulator.MaybeAdd(rhs, rhs_attr);
    if (auto accumulated = std::move(accumulator).Accumulate();
        accumulated.has_value()) {
      return *accumulated;
    }
  }

  CEL_ASSIGN_OR_RETURN(auto is_equal,
                       ValueEqualImpl(lhs, rhs, frame.descriptor_pool(),
                                      frame.message_factory(), frame.arena()));
  if (!is_equal.has_value()) {
    return cel::ErrorValue::From(
        cel::runtime_internal::CreateNoMatchingOverloadError(
            negation ? cel::builtin::kInequal : cel::builtin::kEqual),
        frame.arena());
  }
  return negation ? BoolValue(!*is_equal) : BoolValue(*is_equal);
}

absl::StatusOr<Value> EvaluateInMap(ExecutionFrameBase& frame,
                                    const Value& item,
                                    const MapValue& container) {
  switch (item.kind()) {
    case ValueKind::kBool:
    case ValueKind::kString:
    case ValueKind::kInt:
    case ValueKind::kUint:
    case ValueKind::kDouble:
      break;
    default:
      return cel::ErrorValue::From(
          cel::runtime_internal::CreateNoMatchingOverloadError(
              cel::builtin::kIn),
          frame.arena());
  }
  Value result;
  CEL_RETURN_IF_ERROR(container.Has(item, frame.descriptor_pool(),
                                    frame.message_factory(), frame.arena(),
                                    &result));

  if (result.IsTrue()) {
    return result;
  }

  if (item.IsDouble() || item.IsUint()) {
    Number number = item.IsDouble()
                        ? Number::FromDouble(item.GetDouble().NativeValue())
                        : Number::FromUint64(item.GetUint().NativeValue());
    if (number.LosslessConvertibleToInt()) {
      CEL_RETURN_IF_ERROR(
          container.Has(IntValue(number.AsInt()), frame.descriptor_pool(),
                        frame.message_factory(), frame.arena(), &result));
      if (result.IsTrue()) {
        return result;
      }
    }
  }

  if (item.IsDouble() || item.IsInt()) {
    Number number = item.IsDouble()
                        ? Number::FromDouble(item.GetDouble().NativeValue())
                        : Number::FromInt64(item.GetInt().NativeValue());
    if (number.LosslessConvertibleToUint()) {
      CEL_RETURN_IF_ERROR(
          container.Has(UintValue(number.AsUint()), frame.descriptor_pool(),
                        frame.message_factory(), frame.arena(), &result));
      if (result.IsTrue()) {
        return result;
      }
    }
  }

  return BoolValue(false);
}

absl::StatusOr<Value> EvaluateIn(ExecutionFrameBase& frame, const Value& item,
                                 const AttributeTrail& item_attr,
                                 const Value& container,
                                 const AttributeTrail& container_attr) {
  if (item.IsError()) {
    return item;
  }
  if (container.IsError()) {
    return container;
  }

  if (frame.unknown_processing_enabled()) {
    UnknownAccumulator accumulator(frame.unknown_tree());
    accumulator.MaybeAdd(item, item_attr);
    accumulator.MaybeAdd(container, container_attr);
    if (auto accumulated = std::move(accumulator).Accumulate();
        accumulated.has_value()) {
      return *accumulated;
    }
  }
  if (container.IsList()) {
    return container.GetList().Contains(item, frame.descriptor_pool(),
                                        frame.message_factory(), frame.arena());
  }
  if (container.IsMap()) {
    return EvaluateInMap(frame, item, container.GetMap());
  }
  return cel::ErrorValue::From(
      cel::runtime_internal::CreateNoMatchingOverloadError(cel::builtin::kIn),
      frame.arena());
}

}  // namespace

void EvaluateFastEqualStep(bool negation, ExecutionFrame& frame) {
  if (!frame.value_stack().HasEnough(2)) {
    frame.Abort(
        absl::Status(absl::StatusCode::kInternal, "Value stack underflow"));
    return;
  }
  absl::Span<const Value> args = frame.value_stack().GetSpan(2);
  absl::Span<const AttributeTrail> attrs =
      frame.value_stack().GetAttributeSpan(2);

  absl::StatusOr<Value> result =
      EvaluateEquality(frame, args[0], attrs[0], args[1], attrs[1], negation);
  if (!result.ok()) {
    frame.Abort(std::move(result).status());
    return;
  }
  frame.value_stack().PopAndPush(2, *std::move(result));
}

void EvaluateFastInStep(ExecutionFrame& frame) {
  if (!frame.value_stack().HasEnough(2)) {
    frame.Abort(
        absl::Status(absl::StatusCode::kInternal, "Value stack underflow"));
    return;
  }
  absl::Span<const Value> args = frame.value_stack().GetSpan(2);
  absl::Span<const AttributeTrail> attrs =
      frame.value_stack().GetAttributeSpan(2);

  absl::StatusOr<Value> result =
      EvaluateIn(frame, args[0], attrs[0], args[1], attrs[1]);
  if (!result.ok()) {
    frame.Abort(std::move(result).status());
    return;
  }
  frame.value_stack().PopAndPush(2, *std::move(result));
}

}  // namespace google::api::expr::runtime
