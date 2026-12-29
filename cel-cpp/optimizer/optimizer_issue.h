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

#ifndef THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_ISSUE_H_
#define THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_ISSUE_H_

#include <optional>
#include <string>
#include <utility>

#include "absl/base/nullability.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/source.h"

namespace cel {

// Represents a single diagnostic or validation issue identified during
// optimization. Structurally aligned with `cel::TypeCheckIssue`, with an
// optional raw `SourcePosition` byte offset for composed ASTs whose
// `SourceInfo::line_offsets()` is empty.
class OptimizationIssue final {
 public:
  enum class Severity { kError, kWarning, kInformation, kDeprecated };

  OptimizationIssue(Severity severity, SourceLocation location,
                    std::string message, ExprId expr_id = 0,
                    std::optional<SourcePosition> position = std::nullopt)
      : severity_(severity),
        location_(location),
        message_(std::move(message)),
        expr_id_(expr_id),
        position_(position) {}

  static OptimizationIssue CreateError(
      SourceLocation location, std::string message, ExprId expr_id = 0,
      std::optional<SourcePosition> position = std::nullopt) {
    return OptimizationIssue(Severity::kError, location, std::move(message),
                             expr_id, position);
  }

  static OptimizationIssue CreateWarning(
      SourceLocation location, std::string message, ExprId expr_id = 0,
      std::optional<SourcePosition> position = std::nullopt) {
    return OptimizationIssue(Severity::kWarning, location, std::move(message),
                             expr_id, position);
  }

  static OptimizationIssue CreateInformation(
      SourceLocation location, std::string message, ExprId expr_id = 0,
      std::optional<SourcePosition> position = std::nullopt) {
    return OptimizationIssue(Severity::kInformation, location,
                             std::move(message), expr_id, position);
  }

  Severity severity() const { return severity_; }
  SourceLocation location() const { return location_; }
  absl::string_view message() const { return message_; }
  ExprId expr_id() const { return expr_id_; }
  std::optional<SourcePosition> position() const { return position_; }

  std::string ToDisplayString(const Source* absl_nullable source) const;
  std::string ToDisplayString(const Source& source) const {
    return ToDisplayString(&source);
  }

 private:
  Severity severity_;
  SourceLocation location_;
  std::string message_;
  ExprId expr_id_ = 0;
  std::optional<SourcePosition> position_;
};

}  // namespace cel

#endif  // THIRD_PARTY_CEL_CPP_OPTIMIZER_OPTIMIZER_ISSUE_H_
