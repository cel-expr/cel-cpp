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

#include "cel-cpp/optimizer/optimizer_issue.h"

#include <string>

#include "absl/base/nullability.h"
#include "cel-cpp/checker/type_check_issue.h"
#include "cel-cpp/common/source.h"

namespace cel {
namespace {

TypeCheckIssue::Severity ToTypeCheckSeverity(
    OptimizationIssue::Severity severity) {
  switch (severity) {
    case OptimizationIssue::Severity::kInformation:
      return TypeCheckIssue::Severity::kInformation;
    case OptimizationIssue::Severity::kWarning:
      return TypeCheckIssue::Severity::kWarning;
    case OptimizationIssue::Severity::kError:
      return TypeCheckIssue::Severity::kError;
    case OptimizationIssue::Severity::kDeprecated:
      return TypeCheckIssue::Severity::kDeprecated;
  }
  return TypeCheckIssue::Severity::kError;
}

}  // namespace

std::string OptimizationIssue::ToDisplayString(
    const Source* absl_nullable source) const {
  return TypeCheckIssue(ToTypeCheckSeverity(severity_), location_, message_)
      .ToDisplayString(source);
}

}  // namespace cel
