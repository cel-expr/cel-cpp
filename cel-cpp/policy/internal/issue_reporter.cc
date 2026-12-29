// Copyright 2026 Google LLC
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      https://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "cel-cpp/policy/internal/issue_reporter.h"

#include "absl/strings/string_view.h"
#include "cel-cpp/common/source.h"
#include "cel-cpp/policy/cel_policy.h"

namespace cel::policy_internal {

void IssueReporter::ReportIssue(CelPolicyElementId element, Severity severity,
                                absl::string_view message) {
  issues_.push_back({element, severity, message});
}

void IssueReporter::ReportOffsetIssue(CelPolicyElementId element,
                                      cel::SourcePosition relative_position,
                                      Severity severity,
                                      absl::string_view message) {
  issues_.push_back({element, relative_position, severity, message});
}

void IssueReporter::ReportError(CelPolicyElementId element,
                                absl::string_view message) {
  ReportIssue(element, Severity::kError, message);
}

void IssueReporter::ReportError(CelPolicyElementId element, SourcePosition pos,
                                absl::string_view message) {
  ReportOffsetIssue(element, pos, Severity::kError, message);
}

}  // namespace cel::policy_internal
