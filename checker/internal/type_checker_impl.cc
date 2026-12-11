// Copyright 2024 Google LLC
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

#include "checker/internal/type_checker_impl.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "absl/log/absl_check.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/string_view.h"
#include "absl/time/time.h"
#include "absl/types/optional.h"
#include "absl/types/span.h"
#include "checker/checker_options.h"
#include "checker/internal/namespace_generator.h"
#include "checker/internal/type_check_env.h"
#include "checker/internal/type_checker_builder_impl.h"
#include "checker/internal/type_inference_context.h"
#include "checker/type_check_issue.h"
#include "checker/type_checker_builder.h"
#include "checker/validation_result.h"
#include "common/ast.h"
#include "common/ast_rewrite.h"
#include "common/ast_traverse.h"
#include "common/ast_visitor.h"
#include "common/ast_visitor_base.h"
#include "common/constant.h"
#include "common/decl.h"
#include "common/expr.h"
#include "common/format_type_name.h"
#include "common/standard_definitions.h"
#include "common/type.h"
#include "common/type_kind.h"
#include "internal/status_macros.h"
#include "google/protobuf/arena.h"

namespace cel::checker_internal {
namespace {

bool MatchesBlock(const Expr& expr) {
  if (!expr.has_call_expr()) {
    return false;
  }
  const auto& call = expr.call_expr();
  return call.function() == "cel.@block" && call.args().size() == 2 &&
         call.args()[0].has_list_expr();
}

// Returns true if the comprehension's loop step is just a reference to the
// accumulator (e.g. the cel.bind expansion). The accumulator is then always
// the value of accu_init.
bool IsBindShapedComprehension(const ComprehensionExpr& comprehension) {
  return comprehension.loop_step().has_ident_expr() &&
         comprehension.loop_step().ident_expr().name() ==
             comprehension.accu_var();
}

// Returns the types of the local variables visible from `scope`, i.e. the
// environment for generalizing a binding declared in a child of `scope`.
//
// Declared (global) variables are not included: their types can only contain
// declared type parameters, which are instantiated with fresh type variables
// at each reference, so they never share inference type variables with a
// binding.
std::vector<Type> VisibleLocalVariableTypes(const VariableScope& scope) {
  std::vector<Type> types;
  scope.ForEachVisibleVariable(
      [&](const VariableDecl& decl) { types.push_back(decl.type()); });
  return types;
}

using AstType = cel::TypeSpec;
using Severity = TypeCheckIssue::Severity;

constexpr const char kOptionalSelect[] = "_?._";

std::string FormatCandidate(absl::Span<const std::string> qualifiers) {
  return absl::StrJoin(qualifiers, ".");
}

// Flatten the type to the AST type representation to remove any lifecycle
// dependency between the type check environment and the AST.
//
// TODO(uncreated-issue/72): It may be better to do this at the point of serialization
// in the future, but requires corresponding change for the runtime to correctly
// rehydrate the serialized Ast.
absl::StatusOr<AstType> FlattenType(const Type& type);

absl::StatusOr<AstType> FlattenAbstractType(const OpaqueType& type) {
  std::vector<AstType> parameter_types;
  parameter_types.reserve(type.GetParameters().size());
  for (const auto& param : type.GetParameters()) {
    CEL_ASSIGN_OR_RETURN(auto param_type, FlattenType(param));
    parameter_types.push_back(std::move(param_type));
  }

  return AstType(
      AbstractType(std::string(type.name()), std::move(parameter_types)));
}

absl::StatusOr<AstType> FlattenMapType(const MapType& type) {
  CEL_ASSIGN_OR_RETURN(auto key, FlattenType(type.key()));
  CEL_ASSIGN_OR_RETURN(auto value, FlattenType(type.value()));

  return AstType(MapTypeSpec(std::make_unique<AstType>(std::move(key)),
                             std::make_unique<AstType>(std::move(value))));
}

absl::StatusOr<AstType> FlattenListType(const ListType& type) {
  CEL_ASSIGN_OR_RETURN(auto elem, FlattenType(type.element()));

  return AstType(ListTypeSpec(std::make_unique<AstType>(std::move(elem))));
}

absl::StatusOr<AstType> FlattenMessageType(const StructType& type) {
  return AstType(MessageTypeSpec(std::string(type.name())));
}

absl::StatusOr<AstType> FlattenTypeType(const TypeType& type) {
  if (type.GetParameters().size() > 1) {
    return absl::InternalError(
        absl::StrCat("Unsupported type: ", type.DebugString()));
  }
  if (type.GetParameters().empty()) {
    return AstType(std::make_unique<AstType>());
  }
  CEL_ASSIGN_OR_RETURN(auto param, FlattenType(type.GetParameters()[0]));
  return AstType(std::make_unique<AstType>(std::move(param)));
}

absl::StatusOr<AstType> FlattenType(const Type& type) {
  switch (type.kind()) {
    case TypeKind::kDyn:
      return AstType(DynTypeSpec());
    case TypeKind::kError:
      return AstType(ErrorTypeSpec());
    case TypeKind::kNull:
      return AstType(NullTypeSpec());
    case TypeKind::kBool:
      return AstType(PrimitiveType::kBool);
    case TypeKind::kInt:
      return AstType(PrimitiveType::kInt64);
    case TypeKind::kEnum:
      return AstType(PrimitiveType::kInt64);
    case TypeKind::kUint:
      return AstType(PrimitiveType::kUint64);
    case TypeKind::kDouble:
      return AstType(PrimitiveType::kDouble);
    case TypeKind::kString:
      return AstType(PrimitiveType::kString);
    case TypeKind::kBytes:
      return AstType(PrimitiveType::kBytes);
    case TypeKind::kDuration:
      return AstType(WellKnownTypeSpec::kDuration);
    case TypeKind::kTimestamp:
      return AstType(WellKnownTypeSpec::kTimestamp);
    case TypeKind::kStruct:
      return FlattenMessageType(type.GetStruct());
    case TypeKind::kList:
      return FlattenListType(type.GetList());
    case TypeKind::kMap:
      return FlattenMapType(type.GetMap());
    case TypeKind::kOpaque:
      return FlattenAbstractType(type.GetOpaque());
    case TypeKind::kBoolWrapper:
      return AstType(PrimitiveTypeWrapper(PrimitiveType::kBool));
    case TypeKind::kIntWrapper:
      return AstType(PrimitiveTypeWrapper(PrimitiveType::kInt64));
    case TypeKind::kUintWrapper:
      return AstType(PrimitiveTypeWrapper(PrimitiveType::kUint64));
    case TypeKind::kDoubleWrapper:
      return AstType(PrimitiveTypeWrapper(PrimitiveType::kDouble));
    case TypeKind::kStringWrapper:
      return AstType(PrimitiveTypeWrapper(PrimitiveType::kString));
    case TypeKind::kBytesWrapper:
      return AstType(PrimitiveTypeWrapper(PrimitiveType::kBytes));
    case TypeKind::kTypeParam:
      // Convert any remaining free type params to dyn.
      return AstType(DynTypeSpec());
    case TypeKind::kType:
      return FlattenTypeType(type.GetType());
    case TypeKind::kAny:
      return AstType(WellKnownTypeSpec::kAny);
    default:
      return absl::InternalError(
          absl::StrCat("unsupported type encountered making AST serializable: ",
                       type.DebugString()));
  }
}

// Returns the issue reported when the type deduced for the expression with
// the given id exceeds `CheckerOptions::max_type_complexity`.
TypeCheckIssue MakeTypeComplexityLimitIssue(const Ast& ast, int64_t expr_id,
                                            int max_type_complexity) {
  return TypeCheckIssue::CreateError(
      ast.ComputeSourceLocation(expr_id),
      absl::StrCat("maximum type complexity exceeded: ", max_type_complexity));
}

class ResolveVisitor : public AstVisitorBase {
 public:
  struct FunctionResolution {
    const FunctionDecl* decl;
    bool namespace_rewrite;
  };

  struct AttributeResolution {
    const VariableDecl* decl;
    bool requires_disambiguation;
    bool local;
  };

  ResolveVisitor(NamespaceGenerator namespace_generator,
                 const TypeCheckEnv& env, const Ast& ast,
                 TypeInferenceContext& inference_context,
                 std::vector<TypeCheckIssue>& issues,
                 google::protobuf::Arena* absl_nonnull arena, bool use_polymorphic_bind,
                 int max_type_complexity)
      : namespace_generator_(std::move(namespace_generator)),
        env_(&env),
        inference_context_(&inference_context),
        issues_(&issues),
        ast_(&ast),
        root_scope_(),
        arena_(arena),
        use_polymorphic_bind_(use_polymorphic_bind),
        max_type_complexity_(max_type_complexity),
        current_scope_(&root_scope_) {}

  void PreVisitExpr(const Expr& expr) override {
    expr_stack_.push_back(&expr);
    if (expr_stack_.size() == 1 && MatchesBlock(expr)) {
      ABSL_DCHECK_EQ(expr.call_expr().args().size(), 2);
      ABSL_DCHECK(block_init_list_ == nullptr);
      block_init_list_ = &expr.call_expr().args()[0];
    }
  }

  void PostVisitExpr(const Expr& expr) override {
    if (expr_stack_.empty()) {
      return;
    }
    expr_stack_.pop_back();
    if (expr_stack_.size() == 2 && expr_stack_.back() == block_init_list_) {
      HandleBlockIndex(&expr);
    }
  }

  void PostVisitConst(const Expr& expr, const Constant& constant) override;

  void PreVisitComprehension(const Expr& expr,
                             const ComprehensionExpr& comprehension) override;

  void PostVisitComprehension(const Expr& expr,
                              const ComprehensionExpr& comprehension) override;

  void PostVisitMap(const Expr& expr, const MapExpr& map) override;

  void PostVisitList(const Expr& expr, const ListExpr& list) override;

  void PreVisitComprehensionSubexpression(
      const Expr& expr, const ComprehensionExpr& comprehension,
      ComprehensionArg comprehension_arg) override;

  void PostVisitComprehensionSubexpression(
      const Expr& expr, const ComprehensionExpr& comprehension,
      ComprehensionArg comprehension_arg) override;

  void PostVisitIdent(const Expr& expr, const IdentExpr& ident) override;

  void PostVisitSelect(const Expr& expr, const SelectExpr& select) override;

  void PostVisitCall(const Expr& expr, const CallExpr& call) override;

  void PostVisitStruct(const Expr& expr,
                       const StructExpr& create_struct) override;

  // Accessors for resolved values.
  const absl::flat_hash_map<const Expr*, FunctionResolution>& functions()
      const {
    return functions_;
  }

  const absl::flat_hash_map<const Expr*, AttributeResolution>& attributes()
      const {
    return attributes_;
  }

  const absl::flat_hash_map<const Expr*, std::string>& struct_types() const {
    return struct_types_;
  }

  const absl::flat_hash_map<const Expr*, Type>& types() const { return types_; }

  const absl::Status& status() const { return status_; }

  int error_count() const { return error_count_; }

  // Whether a type exceeded `CheckerOptions::max_type_complexity`. The error
  // is reported, and the caller must stop the walk: the visitor state is no
  // longer consistent.
  bool type_complexity_limit_exceeded() const {
    return type_complexity_limit_exceeded_;
  }

  void AssertExpectedType(const Expr& expr, const Type& expected_type) {
    CheckAssignable(expr.id(), GetDeducedType(&expr), expected_type);
  }

 private:
  struct ComprehensionScope {
    const Expr* comprehension_expr;
    const VariableScope* parent;
    VariableScope* accu_scope;
    VariableScope* iter_scope;
    // True if the comprehension is missing required parts (already reported
    // as an issue).
    bool malformed;
  };

  struct FunctionOverloadMatch {
    // Overall result type.
    // If resolution is incomplete, this will be DynType.
    Type result_type;
    // A new declaration with the narrowed overload candidates.
    // Owned by the Check call scoped arena.
    const FunctionDecl* decl;
  };

  void ResolveSimpleIdentifier(const Expr& expr, absl::string_view name);

  void ResolveQualifiedIdentifier(const Expr& expr,
                                  absl::Span<const std::string> qualifiers);

  // Resolves the function call shape (i.e. the number of arguments and call
  // style) for the given function call.
  const FunctionDecl* ResolveFunctionCallShape(const Expr& expr,
                                               absl::string_view function_name,
                                               int arg_count, bool is_receiver);

  // Resolves a global identifier (i.e. declared in the CEL environment).
  const VariableDecl* absl_nullable LookupGlobalIdentifier(
      absl::string_view name);

  // Resolves a local identifier (i.e. a bind or comprehension var).
  const VariableDecl* absl_nullable LookupLocalIdentifier(
      absl::string_view name);

  // Resolves the applicable function overloads for the given function call.
  //
  // If found, assigns a new function decl with the resolved overloads.
  void ResolveFunctionOverloads(const Expr& expr, const FunctionDecl& decl,
                                int arg_count, bool is_receiver,
                                bool is_namespaced);

  void ResolveSelectOperation(const Expr& expr, absl::string_view field,
                              const Expr& operand);

  void ReportIssue(TypeCheckIssue issue) {
    if (issue.severity() == Severity::kError) {
      error_count_++;
    }
    issues_->push_back(std::move(issue));
  }

  void ReportMissingReference(const Expr& expr, absl::string_view name) {
    ReportIssue(TypeCheckIssue::CreateError(
        ast_->ComputeSourceLocation(expr.id()),
        absl::StrCat("undeclared reference to '", name, "' (in container '",
                     env_->container().container(), "')")));
  }

  void ReportUndefinedField(int64_t expr_id, absl::string_view field_name,
                            absl::string_view struct_name) {
    ReportIssue(TypeCheckIssue::CreateError(
        ast_->ComputeSourceLocation(expr_id),
        absl::StrCat("undefined field '", field_name, "' not found in struct '",
                     struct_name, "'")));
  }

  // Reports that the type for the given expression exceeds
  // `CheckerOptions::max_type_complexity` and flags the check to stop.
  //
  // Only the first call reports an issue. The walk is abandoned after the
  // current step, so callers just return: they don't have to record a type
  // for the expression.
  void ReportTypeComplexityLimitExceeded(int64_t expr_id) {
    if (type_complexity_limit_exceeded_) {
      return;
    }
    type_complexity_limit_exceeded_ = true;
    ReportIssue(
        MakeTypeComplexityLimitIssue(*ast_, expr_id, max_type_complexity_));
  }

  // Returns the name of `type` with its type parameters resolved, for use in
  // an issue for the given expression.
  //
  // Returns nullopt if the resolved type exceeds the type complexity limit.
  // That is reported for the expression instead of the issue the name was
  // intended for.
  std::optional<std::string> FormatFinalizedType(int64_t expr_id,
                                                 const Type& type) {
    std::optional<Type> finalized = inference_context_->FinalizeType(type);
    if (!finalized.has_value()) {
      ReportTypeComplexityLimitExceeded(expr_id);
      return std::nullopt;
    }
    return FormatTypeName(*finalized);
  }

  void ReportTypeMismatch(int64_t expr_id, const Type& expected,
                          const Type& actual) {
    std::optional<std::string> expected_name =
        FormatFinalizedType(expr_id, expected);
    if (!expected_name.has_value()) {
      return;
    }
    std::optional<std::string> actual_name =
        FormatFinalizedType(expr_id, actual);
    if (!actual_name.has_value()) {
      return;
    }
    ReportIssue(TypeCheckIssue::CreateError(
        ast_->ComputeSourceLocation(expr_id),
        absl::StrCat("expected type '", *expected_name, "' but found '",
                     *actual_name, "'")));
  }

  // Records `type`, with the current type parameter bindings applied, as the
  // type of `expr`.
  //
  // If that exceeds the type complexity limit, reports it instead.
  void SetSubstitutedType(const Expr& expr, const Type& type) {
    std::optional<Type> substituted = inference_context_->FullySubstitute(type);
    if (!substituted.has_value()) {
      ReportTypeComplexityLimitExceeded(expr.id());
      return;
    }
    types_[&expr] = *std::move(substituted);
  }

  // Checks that `from` is assignable to `to`, binding type parameters as
  // needed. If it is not, reports a type mismatch for the given expression.
  //
  // Returns whether `from` is assignable.
  bool CheckAssignable(int64_t expr_id, const Type& from, const Type& to) {
    switch (inference_context_->IsAssignable(from, to)) {
      case Assignability::kAssignable:
        return true;
      case Assignability::kNotAssignable:
        ReportTypeMismatch(expr_id, to, from);
        return false;
      case Assignability::kLimitExceeded:
        ReportTypeComplexityLimitExceeded(expr_id);
        return false;
    }
    return false;
  }

  absl::Status CheckFieldAssignments(const Expr& expr,
                                     const StructExpr& create_struct,
                                     Type struct_type,
                                     absl::string_view resolved_name) {
    for (const auto& field : create_struct.fields()) {
      const Expr* value = &field.value();
      Type value_type = GetDeducedType(value);

      // Lookup message type by name to support WellKnownType creation.
      CEL_ASSIGN_OR_RETURN(
          std::optional<StructTypeField> field_info,
          env_->LookupStructField(resolved_name, field.name()));
      if (!field_info.has_value()) {
        ReportUndefinedField(field.id(), field.name(), resolved_name);
        continue;
      }
      Type field_type = field_info->GetType();
      if (field.optional()) {
        field_type = OptionalType(arena_, field_type);
      }
      switch (inference_context_->IsAssignable(value_type, field_type)) {
        case Assignability::kAssignable:
          break;
        case Assignability::kNotAssignable: {
          std::optional<std::string> field_type_name =
              FormatFinalizedType(field.id(), field_type);
          if (!field_type_name.has_value()) {
            return absl::OkStatus();
          }
          std::optional<std::string> value_type_name =
              FormatFinalizedType(field.id(), value_type);
          if (!value_type_name.has_value()) {
            return absl::OkStatus();
          }
          ReportIssue(TypeCheckIssue::CreateError(
              ast_->ComputeSourceLocation(field.id()),
              absl::StrCat("expected type of field '", field_info->name(),
                           "' is '", *field_type_name,
                           "' but provided type is '", *value_type_name, "'")));
          break;
        }
        case Assignability::kLimitExceeded:
          ReportTypeComplexityLimitExceeded(field.id());
          return absl::OkStatus();
      }
    }

    return absl::OkStatus();
  }

  // Returns the type deduced for the operand of a field selection, with the
  // current type parameter bindings applied.
  //
  // The type recorded for a reference to a variable may be a type parameter
  // that was bound after the variable was declared (e.g. a comprehension
  // variable over an empty list). The field is checked against the binding.
  //
  // Returns nullopt if that type exceeds the type complexity limit. That is
  // reported for the operand.
  std::optional<Type> GetSelectOperandType(const Expr& operand) {
    std::optional<Type> type = inference_context_->FullySubstitute(
        GetDeducedType(&operand), /*free_to_dyn=*/false);
    if (!type.has_value()) {
      ReportTypeComplexityLimitExceeded(operand.id());
    }
    return type;
  }

  // Returns the type of the field selected from an operand of the given type,
  // or nullopt (after reporting an issue) if the type does not support the
  // selection. Selecting from an error is dyn, without another issue.
  //
  // `operand_type` must have the current type parameter bindings applied (see
  // `GetSelectOperandType`).
  std::optional<Type> CheckFieldType(int64_t expr_id, const Type& operand_type,
                                     absl::string_view field_name);

  void HandleOptSelect(const Expr& expr);
  void HandleBlockIndex(const Expr* expr);

  // Get the assigned type of the given subexpression. Should only be called if
  // the given subexpression is expected to have already been checked.
  //
  // If unknown, returns DynType as a placeholder and reports an error.
  // Whether or not the subexpression is valid for the checker configuration,
  // the type checker should have assigned a type (possibly ErrorType). If there
  // is no assigned type, the type checker failed to handle the subexpression
  // and should not attempt to continue type checking.
  Type GetDeducedType(const Expr* expr) {
    auto iter = types_.find(expr);
    if (iter != types_.end()) {
      return iter->second;
    }
    if (type_complexity_limit_exceeded_) {
      // The check is being abandoned. No type was recorded for the expression
      // that exceeded the limit.
      return ErrorType();
    }
    status_.Update(absl::InvalidArgumentError(
        absl::StrCat("Could not deduce type for expression id: ", expr->id())));
    return DynType();
  }

  // Get the assigned type of a part of the given comprehension.
  //
  // Parts of a malformed comprehension (already reported in
  // PreVisitComprehension) may be missing; they are treated as errors.
  Type GetComprehensionPartType(const ComprehensionScope& scope,
                                const Expr& part) {
    if (scope.malformed) {
      auto iter = types_.find(&part);
      return iter != types_.end() ? iter->second : ErrorType();
    }
    return GetDeducedType(&part);
  }

  NamespaceGenerator namespace_generator_;
  const TypeCheckEnv* absl_nonnull env_;
  TypeInferenceContext* absl_nonnull inference_context_;
  std::vector<TypeCheckIssue>* absl_nonnull issues_;
  const Ast* absl_nonnull ast_;
  VariableScope root_scope_;
  google::protobuf::Arena* absl_nonnull arena_;
  // See CheckerOptions::use_polymorphic_bind.
  bool use_polymorphic_bind_;
  // See CheckerOptions::max_type_complexity.
  int max_type_complexity_;

  // state tracking for the traversal.
  const VariableScope* current_scope_;
  std::vector<const Expr*> expr_stack_;
  absl::flat_hash_map<const Expr*, std::vector<std::string>>
      maybe_namespaced_functions_;
  const Expr* block_init_list_ = nullptr;
  // Select operations that need to be resolved outside of the traversal.
  // These are handled separately to disambiguate between namespaces and field
  // accesses
  absl::flat_hash_set<const Expr*> deferred_select_operations_;
  std::vector<std::unique_ptr<VariableScope>> comprehension_vars_;
  std::vector<ComprehensionScope> comprehension_scopes_;
  absl::Status status_;
  int error_count_ = 0;
  bool type_complexity_limit_exceeded_ = false;

  // References that were resolved and may require AST rewrites.
  absl::flat_hash_map<const Expr*, FunctionResolution> functions_;
  absl::flat_hash_map<const Expr*, AttributeResolution> attributes_;
  absl::flat_hash_map<const Expr*, std::string> struct_types_;

  absl::flat_hash_map<const Expr*, Type> types_;
};

void ResolveVisitor::PostVisitIdent(const Expr& expr, const IdentExpr& ident) {
  if (expr_stack_.size() == 1) {
    ResolveSimpleIdentifier(expr, ident.name());
    return;
  }

  // Walk up the stack to find the qualifiers.
  //
  // If the identifier is the target of a receiver call, then note
  // the function so we can disambiguate namespaced functions later.
  int stack_pos = expr_stack_.size() - 1;
  std::vector<std::string> qualifiers;
  qualifiers.push_back(ident.name());
  const Expr* receiver_call = nullptr;
  const Expr* root_candidate = expr_stack_[stack_pos];

  // Try to identify the root of the select chain, possibly as the receiver of
  // a function call.
  while (stack_pos > 0) {
    --stack_pos;
    const Expr* parent = expr_stack_[stack_pos];

    if (parent->has_call_expr() &&
        (&parent->call_expr().target() == root_candidate)) {
      receiver_call = parent;
      break;
    } else if (!parent->has_select_expr()) {
      break;
    }

    qualifiers.push_back(parent->select_expr().field());
    deferred_select_operations_.insert(parent);
    root_candidate = parent;
    if (parent->select_expr().test_only()) {
      break;
    }
  }

  if (receiver_call == nullptr) {
    ResolveQualifiedIdentifier(*root_candidate, qualifiers);
  } else {
    maybe_namespaced_functions_[receiver_call] = std::move(qualifiers);
  }
}

void ResolveVisitor::PostVisitConst(const Expr& expr,
                                    const Constant& constant) {
  switch (constant.kind().index()) {
    case ConstantKindIndexOf<std::nullptr_t>():
      types_[&expr] = NullType();
      break;
    case ConstantKindIndexOf<bool>():
      types_[&expr] = BoolType();
      break;
    case ConstantKindIndexOf<int64_t>():
      types_[&expr] = IntType();
      break;
    case ConstantKindIndexOf<uint64_t>():
      types_[&expr] = UintType();
      break;
    case ConstantKindIndexOf<double>():
      types_[&expr] = DoubleType();
      break;
    case ConstantKindIndexOf<BytesConstant>():
      types_[&expr] = BytesType();
      break;
    case ConstantKindIndexOf<StringConstant>():
      types_[&expr] = StringType();
      break;
    case ConstantKindIndexOf<absl::Duration>():
      types_[&expr] = DurationType();
      break;
    case ConstantKindIndexOf<absl::Time>():
      types_[&expr] = TimestampType();
      break;
    default:
      ReportIssue(TypeCheckIssue::CreateError(
          ast_->ComputeSourceLocation(expr.id()),
          absl::StrCat("unsupported constant type: ",
                       constant.kind().index())));
      types_[&expr] = ErrorType();
      break;
  }
}

bool IsSupportedKeyType(const Type& type) {
  switch (type.kind()) {
    case TypeKind::kBool:
    case TypeKind::kInt:
    case TypeKind::kUint:
    case TypeKind::kString:
    case TypeKind::kDyn:
      return true;
    default:
      return false;
  }
}

void ResolveVisitor::PostVisitMap(const Expr& expr, const MapExpr& map) {
  // Roughly follows map type inferencing behavior in Go.
  //
  // We try to infer the type of the map if all of the keys or values are
  // homogeneously typed, otherwise assume the type parameter is dyn (defer to
  // runtime for enforcing type compatibility).
  //
  // TODO(uncreated-issue/72): Widening behavior is not well documented for map / list
  // construction in the spec and is a bit inconsistent between implementations.
  //
  // In the future, we should probably default enforce homogeneously
  // typed maps unless tagged as JSON (and the values are assignable to
  // the JSON value union type).

  Type overall_key_type =
      inference_context_->InstantiateTypeParams(TypeParamType("K"));
  Type overall_value_type =
      inference_context_->InstantiateTypeParams(TypeParamType("V"));

  auto assignability_context = inference_context_->CreateAssignabilityContext();
  for (const auto& entry : map.entries()) {
    const Expr* key = &entry.key();
    Type key_type = GetDeducedType(key);
    if (!IsSupportedKeyType(key_type)) {
      // The Go type checker implementation can allow any type as a map key, but
      // per the spec this should be limited to the types listed in
      // IsSupportedKeyType.
      //
      // To match the Go implementation, we just warn here, but in the future
      // we should consider making this an error.
      std::optional<std::string> key_type_name =
          FormatFinalizedType(key->id(), key_type);
      if (!key_type_name.has_value()) {
        return;
      }
      ReportIssue(TypeCheckIssue(
          Severity::kWarning, ast_->ComputeSourceLocation(key->id()),
          absl::StrCat("unsupported map key type: ", *key_type_name)));
    }

    switch (assignability_context.IsAssignable(key_type, overall_key_type)) {
      case Assignability::kAssignable:
        break;
      case Assignability::kNotAssignable:
        overall_key_type = DynType();
        break;
      case Assignability::kLimitExceeded:
        ReportTypeComplexityLimitExceeded(key->id());
        return;
    }
  }

  if (!overall_key_type.IsDyn()) {
    assignability_context.UpdateInferredTypeAssignments();
  }

  assignability_context.Reset();
  for (const auto& entry : map.entries()) {
    const Expr* value = &entry.value();
    Type value_type = GetDeducedType(value);
    OptionalType opt_value_type;
    if (entry.optional()) {
      if (value_type.IsOptional()) {
        opt_value_type = value_type.GetOptional();
        value_type = opt_value_type.GetParameter();
      } else {
        ReportTypeMismatch(entry.value().id(), OptionalType(arena_, value_type),
                           value_type);
        if (type_complexity_limit_exceeded_) {
          return;
        }
        continue;
      }
    }
    switch (
        assignability_context.IsAssignable(value_type, overall_value_type)) {
      case Assignability::kAssignable:
        break;
      case Assignability::kNotAssignable:
        overall_value_type = DynType();
        break;
      case Assignability::kLimitExceeded:
        ReportTypeComplexityLimitExceeded(value->id());
        return;
    }
  }

  if (!overall_value_type.IsDyn()) {
    assignability_context.UpdateInferredTypeAssignments();
  }

  SetSubstitutedType(expr,
                     MapType(arena_, overall_key_type, overall_value_type));
}

void ResolveVisitor::PostVisitList(const Expr& expr, const ListExpr& list) {
  if (&expr == block_init_list_) {
    // Don't try to coalesce list type here because it can influence the
    // resolved type of the list elements. cel.@block is always list<dyn> and
    // the elements are treated independently at runtime.
    types_[&expr] = ListType();
    return;
  }

  // Follows list type inferencing behavior in Go (see map comments above).
  Type overall_elem_type =
      inference_context_->InstantiateTypeParams(TypeParamType("E"));
  auto assignability_context = inference_context_->CreateAssignabilityContext();
  for (const auto& element : list.elements()) {
    const Expr* value = &element.expr();
    Type value_type = GetDeducedType(value);
    OptionalType opt_value_type;
    if (element.optional()) {
      if (value_type.IsOptional()) {
        opt_value_type = value_type.GetOptional();
        value_type = opt_value_type.GetParameter();
      } else {
        ReportTypeMismatch(element.expr().id(),
                           OptionalType(arena_, value_type), value_type);
        if (type_complexity_limit_exceeded_) {
          return;
        }
        continue;
      }
    }

    switch (assignability_context.IsAssignable(value_type, overall_elem_type)) {
      case Assignability::kAssignable:
        break;
      case Assignability::kNotAssignable:
        overall_elem_type = DynType();
        break;
      case Assignability::kLimitExceeded:
        ReportTypeComplexityLimitExceeded(value->id());
        return;
    }
  }

  if (!overall_elem_type.IsDyn()) {
    assignability_context.UpdateInferredTypeAssignments();
  }

  SetSubstitutedType(expr, ListType(arena_, overall_elem_type));
}

void ResolveVisitor::PostVisitStruct(const Expr& expr,
                                     const StructExpr& create_struct) {
  absl::Status status;
  std::string resolved_name;
  Type resolved_type;
  namespace_generator_.GenerateCandidates(
      create_struct.name(), [&](const absl::string_view name) {
        auto type = env_->LookupTypeName(name);
        if (!type.ok()) {
          status.Update(type.status());
          return false;
        } else if (type->has_value()) {
          resolved_name = name;
          resolved_type = **type;
          return false;
        }
        return true;
      });

  if (!status.ok()) {
    status_.Update(status);
    return;
  }

  if (resolved_name.empty()) {
    ReportMissingReference(expr, create_struct.name());
    types_[&expr] = ErrorType();
    return;
  }

  if (resolved_type.kind() != TypeKind::kStruct &&
      !IsWellKnownMessageType(resolved_name)) {
    ReportIssue(TypeCheckIssue::CreateError(
        ast_->ComputeSourceLocation(expr.id()),
        absl::StrCat("type '", resolved_name,
                     "' does not support message creation")));
    types_[&expr] = ErrorType();
    return;
  }

  types_[&expr] = resolved_type;
  struct_types_[&expr] = resolved_name;

  status_.Update(
      CheckFieldAssignments(expr, create_struct, resolved_type, resolved_name));
}

void ResolveVisitor::PostVisitCall(const Expr& expr, const CallExpr& call) {
  if (call.function() == kOptionalSelect) {
    HandleOptSelect(expr);
    return;
  }
  // Handle disambiguation of namespaced functions.
  if (auto iter = maybe_namespaced_functions_.find(&expr);
      iter != maybe_namespaced_functions_.end()) {
    std::string namespaced_name =
        absl::StrCat(FormatCandidate(iter->second), ".", call.function());
    const FunctionDecl* decl =
        ResolveFunctionCallShape(expr, namespaced_name, call.args().size(),
                                 /* is_receiver= */ false);
    if (decl != nullptr) {
      ResolveFunctionOverloads(expr, *decl, call.args().size(),
                               /* is_receiver= */ false,
                               /* is_namespaced= */ true);
      return;
    }
    // Else, resolve the target as an attribute (deferred earlier), then
    // resolve the function call normally.
    ResolveQualifiedIdentifier(call.target(), iter->second);
    if (type_complexity_limit_exceeded_) {
      return;
    }
  }

  int arg_count = call.args().size();
  if (call.has_target()) {
    ++arg_count;
  }

  const FunctionDecl* decl = ResolveFunctionCallShape(
      expr, call.function(), arg_count, call.has_target());

  if (decl == nullptr) {
    ReportMissingReference(expr, call.function());
    types_[&expr] = ErrorType();
    return;
  }

  ResolveFunctionOverloads(expr, *decl, arg_count, call.has_target(),
                           /* is_namespaced= */ false);
}

void ResolveVisitor::PreVisitComprehension(
    const Expr& expr, const ComprehensionExpr& comprehension) {
  // Hand-crafted ASTs may be missing required parts of the comprehension.
  std::vector<absl::string_view> missing_fields;
  if (comprehension.iter_var().empty()) missing_fields.push_back("iter_var");
  if (!comprehension.has_iter_range()) missing_fields.push_back("iter_range");
  if (comprehension.accu_var().empty()) missing_fields.push_back("accu_var");
  if (!comprehension.has_accu_init()) missing_fields.push_back("accu_init");
  if (!comprehension.has_loop_condition()) {
    missing_fields.push_back("loop_condition");
  }
  if (!comprehension.has_loop_step()) missing_fields.push_back("loop_step");
  if (!comprehension.has_result()) missing_fields.push_back("result");
  if (!missing_fields.empty()) {
    ReportIssue(TypeCheckIssue::CreateError(
        ast_->ComputeSourceLocation(expr.id()),
        absl::StrCat("malformed comprehension: missing ",
                     absl::StrJoin(missing_fields, ", "))));
  }

  std::unique_ptr<VariableScope> accu_scope = current_scope_->MakeNestedScope();
  auto* accu_scope_ptr = accu_scope.get();

  std::unique_ptr<VariableScope> iter_scope = accu_scope->MakeNestedScope();
  auto* iter_scope_ptr = iter_scope.get();

  // Keep the temporary decls alive as long as the visitor.
  comprehension_vars_.push_back(std::move(accu_scope));
  comprehension_vars_.push_back(std::move(iter_scope));

  comprehension_scopes_.push_back({&expr, current_scope_, accu_scope_ptr,
                                   iter_scope_ptr,
                                   /*malformed=*/!missing_fields.empty()});
}

void ResolveVisitor::PostVisitComprehension(
    const Expr& expr, const ComprehensionExpr& comprehension) {
  if (comprehension_scopes_.empty()) {
    status_.Update(absl::InternalError(
        "Comprehension scope stack is empty in comprehension"));
    return;
  }
  Type result_type = GetComprehensionPartType(comprehension_scopes_.back(),
                                              comprehension.result());
  comprehension_scopes_.pop_back();
  SetSubstitutedType(expr, result_type);
}

void ResolveVisitor::PreVisitComprehensionSubexpression(
    const Expr& expr, const ComprehensionExpr& comprehension,
    ComprehensionArg comprehension_arg) {
  if (comprehension_scopes_.empty()) {
    status_.Update(absl::InternalError(
        "Comprehension scope stack is empty in comprehension"));
    return;
  }
  auto& scope = comprehension_scopes_.back();
  if (scope.comprehension_expr != &expr) {
    status_.Update(absl::InternalError("Comprehension scope stack broken"));
    return;
  }

  switch (comprehension_arg) {
    case ComprehensionArg::LOOP_CONDITION:
      current_scope_ = scope.accu_scope;
      break;
    case ComprehensionArg::LOOP_STEP:
      current_scope_ = scope.iter_scope;
      break;
    case ComprehensionArg::RESULT:
      current_scope_ = scope.accu_scope;
      break;
    default:
      current_scope_ = scope.parent;
      break;
  }
}

void ResolveVisitor::PostVisitComprehensionSubexpression(
    const Expr& expr, const ComprehensionExpr& comprehension,
    ComprehensionArg comprehension_arg) {
  if (comprehension_scopes_.empty()) {
    status_.Update(absl::InternalError(
        "Comprehension scope stack is empty in comprehension"));
    return;
  }
  auto& scope = comprehension_scopes_.back();
  if (scope.comprehension_expr != &expr) {
    status_.Update(absl::InternalError("Comprehension scope stack broken"));
    return;
  }
  current_scope_ = scope.parent;

  // Setting the type depends on the order the visitor is called -- the visitor
  // guarantees iter range and accu init are visited before subexpressions where
  // the corresponding variables can be referenced.
  switch (comprehension_arg) {
    case ComprehensionArg::ACCU_INIT:
      scope.accu_scope->InsertVariableIfAbsent(MakeVariableDecl(
          comprehension.accu_var(),
          GetComprehensionPartType(scope, comprehension.accu_init())));
      break;
    case ComprehensionArg::LOOP_CONDITION: {
      Type condition_type =
          GetComprehensionPartType(scope, comprehension.loop_condition());
      CheckAssignable(comprehension.loop_condition().id(), condition_type,
                      BoolType());
      break;
    }
    case ComprehensionArg::LOOP_STEP: {
      const VariableDecl* accu_decl =
          scope.accu_scope->LookupLocalVariable(comprehension.accu_var());
      if (accu_decl == nullptr) {
        // Only possible for a malformed comprehension, which is reported in
        // PreVisitComprehension.
        break;
      }
      // Require the loop step to be assignable to the accumulator. This binds
      // any free type parameters of accu_init (e.g. `[]` in map/filter).
      Type accu_type = accu_decl->type();
      Type step_type =
          GetComprehensionPartType(scope, comprehension.loop_step());
      if (!CheckAssignable(comprehension.loop_step().id(), step_type,
                           accu_type)) {
        break;
      }
      // With polymorphic bind, for bind-shaped comprehensions (the loop step
      // is just the accumulator, as in the cel.bind expansion), the
      // accumulator is a lazily evaluated alias for accu_init. Generalize its
      // type so that each reference in the result is inferred independently,
      // like a cel.@block index
      // (e.g. `cel.bind(x, [], x + [1] == [1] && x + ['a'] == ['a'])`).
      // Type params shared with variables in the enclosing scope are not
      // generalized.
      if (use_polymorphic_bind_ && IsBindShapedComprehension(comprehension)) {
        std::optional<Type> generalized = inference_context_->Generalize(
            accu_type, VisibleLocalVariableTypes(*scope.parent));
        if (!generalized.has_value()) {
          ReportTypeComplexityLimitExceeded(comprehension.accu_init().id());
          break;
        }
        scope.accu_scope->UpdateLocalVariableType(comprehension.accu_var(),
                                                  *std::move(generalized));
      }
      break;
    }
    case ComprehensionArg::ITER_RANGE: {
      std::optional<Type> substituted_range_type =
          inference_context_->FullySubstitute(
              GetComprehensionPartType(scope, comprehension.iter_range()),
              /*free_to_dyn=*/false);
      if (!substituted_range_type.has_value()) {
        ReportTypeComplexityLimitExceeded(comprehension.iter_range().id());
        break;
      }
      Type range_type = *std::move(substituted_range_type);
      Type iter_type = DynType();   // iter_var for non comprehensions v2.
      Type iter_type1 = DynType();  // iter_var for comprehensions v2.
      Type iter_type2 = DynType();  // iter_var2 for comprehensions v2.
      switch (range_type.kind()) {
        case TypeKind::kList:
          iter_type1 = IntType();
          iter_type = iter_type2 = range_type.GetList().element();
          break;
        case TypeKind::kMap:
          iter_type = iter_type1 = range_type.GetMap().key();
          iter_type2 = range_type.GetMap().value();
          break;
        case TypeKind::kTypeParam:
          // Set the range type to DYN to prevent assignment to a potentially
          // incorrect type at a later point in type-checking. The IsAssignable
          // call will update the type substitutions for the type param.
          inference_context_->IsAssignable(DynType(), range_type);
          break;
        case TypeKind::kDyn:
        case TypeKind::kError:
          break;
        default: {
          std::optional<std::string> range_type_name =
              FormatFinalizedType(comprehension.iter_range().id(), range_type);
          if (!range_type_name.has_value()) {
            break;
          }
          ReportIssue(TypeCheckIssue::CreateError(
              ast_->ComputeSourceLocation(comprehension.iter_range().id()),
              absl::StrCat("expression of type '", *range_type_name,
                           "' cannot be the range of a comprehension (must be "
                           "list, map, or dynamic)")));
          break;
        }
      }
      if (comprehension.iter_var2().empty()) {
        scope.iter_scope->InsertVariableIfAbsent(
            MakeVariableDecl(comprehension.iter_var(), iter_type));
      } else {
        scope.iter_scope->InsertVariableIfAbsent(
            MakeVariableDecl(comprehension.iter_var(), iter_type1));
        scope.iter_scope->InsertVariableIfAbsent(
            MakeVariableDecl(comprehension.iter_var2(), iter_type2));
      }
      break;
    }
    default:
      break;
  }
}

void ResolveVisitor::PostVisitSelect(const Expr& expr,
                                     const SelectExpr& select) {
  if (!deferred_select_operations_.contains(&expr)) {
    ResolveSelectOperation(expr, select.field(), select.operand());
  }
}

const FunctionDecl* ResolveVisitor::ResolveFunctionCallShape(
    const Expr& expr, absl::string_view function_name, int arg_count,
    bool is_receiver) {
  const FunctionDecl* decl = nullptr;
  namespace_generator_.GenerateCandidates(
      function_name, [&, this](absl::string_view candidate) -> bool {
        decl = env_->LookupFunction(candidate);
        if (decl == nullptr) {
          return true;
        }
        bool is_logical_op = (candidate == cel::StandardFunctions::kAnd ||
                              candidate == cel::StandardFunctions::kOr) &&
                             arg_count >= 2;
        for (const auto& ovl : decl->overloads()) {
          if (ovl.member() == is_receiver &&
              (ovl.args().size() == arg_count || is_logical_op)) {
            return false;
          }
        }
        // Name match, but no matching overloads.
        decl = nullptr;
        return true;
      });
  return decl;
}

void ResolveVisitor::ResolveFunctionOverloads(const Expr& expr,
                                              const FunctionDecl& decl,
                                              int arg_count, bool is_receiver,
                                              bool is_namespaced) {
  std::vector<Type> arg_types;
  arg_types.reserve(arg_count);
  if (is_receiver) {
    arg_types.push_back(GetDeducedType(&expr.call_expr().target()));
  }
  for (int i = 0; i < expr.call_expr().args().size(); ++i) {
    arg_types.push_back(GetDeducedType(&expr.call_expr().args()[i]));
  }

  TypeInferenceContext::OverloadResolutionResult result =
      inference_context_->ResolveOverload(decl, arg_types, is_receiver);

  if (result.limit_exceeded) {
    ReportTypeComplexityLimitExceeded(expr.id());
    return;
  }

  const std::optional<TypeInferenceContext::OverloadResolution>& resolution =
      result.resolution;
  if (!resolution.has_value()) {
    ReportIssue(TypeCheckIssue::CreateError(
        ast_->ComputeSourceLocation(expr.id()),
        absl::StrCat("found no matching overload for '", decl.name(),
                     "' applied to '(",
                     absl::StrJoin(arg_types, ", ",
                                   [](std::string* out, const Type& type) {
                                     out->append(FormatTypeName(type));
                                   }),
                     ")'")));
    types_[&expr] = ErrorType();
    return;
  }

  auto* result_decl = google::protobuf::Arena::Create<FunctionDecl>(arena_);
  result_decl->set_name(decl.name());
  for (const auto& ovl : resolution->overloads) {
    absl::Status s = result_decl->AddOverload(ovl);
    if (!s.ok()) {
      // Overloads should be filtered list from the original declaration,
      // so a status means an invariant was broken.
      status_.Update(absl::InternalError(absl::StrCat(
          "failed to add overload to resolved function declaration: ", s)));
    }
  }

  functions_[&expr] = {result_decl, is_namespaced};
  types_[&expr] = resolution->result_type;
}

const VariableDecl* absl_nullable ResolveVisitor::LookupLocalIdentifier(
    absl::string_view name) {
  if (absl::StartsWith(name, ".")) {
    // Should not happen for normally parsed CEL, but prevent lookup in case
    // of hand-crafted ASTs.
    return nullptr;
  }
  return current_scope_->LookupLocalVariable(name);
}

const VariableDecl* absl_nullable ResolveVisitor::LookupGlobalIdentifier(
    absl::string_view name) {
  if (const VariableDecl* decl = env_->LookupVariable(name); decl != nullptr) {
    return decl;
  }
  absl::StatusOr<std::optional<VariableDecl>> constant =
      env_->LookupTypeConstant(arena_, name);

  if (!constant.ok()) {
    status_.Update(constant.status());
    return nullptr;
  }

  if (constant->has_value()) {
    if (constant->value().type().kind() == TypeKind::kEnum) {
      // Treat enum constant as just an int after resolving the reference.
      // This preserves existing behavior in the other type checkers.
      constant->value().set_type(IntType());
    }
    return google::protobuf::Arena::Create<VariableDecl>(
        arena_, std::move(constant).value().value());
  }

  return nullptr;
}

void ResolveVisitor::ResolveSimpleIdentifier(const Expr& expr,
                                             absl::string_view name) {
  // Local variables (comprehension, bind) are simple identifiers so we can
  // skip generating the different namespace-qualified candidates.
  if (!absl::StartsWith(name, ".")) {
    const VariableDecl* local_decl = LookupLocalIdentifier(name);
    if (local_decl != nullptr) {
      attributes_[&expr] = {local_decl, /*requires_disambiguation=*/false,
                            /*local=*/true};
      types_[&expr] =
          inference_context_->InstantiateTypeParams(local_decl->type());
      return;
    }
  }

  const VariableDecl* decl = nullptr;
  namespace_generator_.GenerateCandidates(
      name, [&decl, this](absl::string_view candidate) {
        decl = LookupGlobalIdentifier(candidate);
        // continue searching.
        return decl == nullptr;
      });

  bool requires_disambiguation = false;
  if (absl::StartsWith(name, ".")) {
    requires_disambiguation = LookupLocalIdentifier(name.substr(1)) != nullptr;
  }

  if (decl != nullptr) {
    attributes_[&expr] = {decl, requires_disambiguation, /*local=*/false};
    types_[&expr] = inference_context_->InstantiateTypeParams(decl->type());
    return;
  }

  ReportMissingReference(expr, name);
  types_[&expr] = ErrorType();
}

void ResolveVisitor::ResolveQualifiedIdentifier(
    const Expr& expr, absl::Span<const std::string> qualifiers) {
  if (qualifiers.size() == 1) {
    ResolveSimpleIdentifier(expr, qualifiers[0]);
    return;
  }

  int matched_segment_index = -1;
  const VariableDecl* decl = nullptr;
  bool requires_disambiguation = false;
  bool is_local = false;
  // Local variables (comprehension, bind) are simple identifiers so we can
  // skip generating the different namespace-qualified candidates.
  if (!absl::StartsWith(qualifiers[0], ".")) {
    const VariableDecl* local_decl = LookupLocalIdentifier(qualifiers[0]);
    if (local_decl != nullptr) {
      decl = local_decl;
      matched_segment_index = 0;
      is_local = true;
      goto resolve_select_trail;
    }
  }

  namespace_generator_.GenerateCandidates(
      qualifiers, [&decl, &matched_segment_index, this](
                      absl::string_view candidate, int segment_index) {
        decl = LookupGlobalIdentifier(candidate);
        if (decl != nullptr) {
          matched_segment_index = segment_index;
          return false;
        }
        return true;
      });

  if (decl == nullptr) {
    ReportMissingReference(expr, FormatCandidate(qualifiers));
    types_[&expr] = ErrorType();
    return;
  }

  if (absl::StartsWith(qualifiers[0], ".")) {
    const VariableDecl* local_decl =
        LookupLocalIdentifier(qualifiers[0].substr(1));
    if (local_decl != nullptr) {
      requires_disambiguation = true;
    }
  }

resolve_select_trail:

  const int num_select_opts = qualifiers.size() - matched_segment_index - 1;

  const Expr* root = &expr;
  std::vector<const Expr*> select_opts;
  select_opts.reserve(num_select_opts);
  for (int i = 0; i < num_select_opts; ++i) {
    select_opts.push_back(root);
    root = &root->select_expr().operand();
  }

  attributes_[root] = {decl, requires_disambiguation, is_local};
  types_[root] = inference_context_->InstantiateTypeParams(decl->type());

  // fix-up select operations that were deferred.
  for (auto iter = select_opts.rbegin(); iter != select_opts.rend(); ++iter) {
    ResolveSelectOperation(**iter, (*iter)->select_expr().field(),
                           (*iter)->select_expr().operand());
    if (type_complexity_limit_exceeded_) {
      // The rest of the chain has no operand type to check against.
      return;
    }
  }
}

std::optional<Type> ResolveVisitor::CheckFieldType(int64_t id,
                                                   const Type& operand_type,
                                                   absl::string_view field) {
  // An operand that is an error was already reported. The selection is treated
  // like a selection from dyn so that it isn't reported again.
  if (operand_type.kind() == TypeKind::kDyn ||
      operand_type.kind() == TypeKind::kAny ||
      operand_type.kind() == TypeKind::kError) {
    return DynType();
  }

  switch (operand_type.kind()) {
    case TypeKind::kStruct: {
      StructType struct_type = operand_type.GetStruct();
      auto field_info = env_->LookupStructField(struct_type.name(), field);
      if (!field_info.ok()) {
        status_.Update(field_info.status());
        return std::nullopt;
      }
      if (!field_info->has_value()) {
        ReportUndefinedField(id, field, struct_type.name());
        return std::nullopt;
      }
      auto type = field_info->value().GetType();
      if (type.kind() == TypeKind::kEnum) {
        // Treat enum as just an int.
        return IntType();
      }
      return type;
    }

    case TypeKind::kMap: {
      MapType map_type = operand_type.GetMap();
      return map_type.GetValue();
    }
    case TypeKind::kTypeParam: {
      // The operand is a free type variable. Bind it to dyn to prevent an
      // alternative type from being inferred.
      if (inference_context_->IsAssignable(DynType(), operand_type) ==
          Assignability::kAssignable) {
        return DynType();
      }
      break;
    }
    default:
      break;
  }

  std::optional<std::string> operand_type_name =
      FormatFinalizedType(id, operand_type);
  if (!operand_type_name.has_value()) {
    return std::nullopt;
  }
  ReportIssue(TypeCheckIssue::CreateError(
      ast_->ComputeSourceLocation(id),
      absl::StrCat("expression of type '", *operand_type_name,
                   "' cannot be the operand of a select operation")));
  return std::nullopt;
}

void ResolveVisitor::ResolveSelectOperation(const Expr& expr,
                                            absl::string_view field,
                                            const Expr& operand) {
  std::optional<Type> substituted_operand_type = GetSelectOperandType(operand);
  if (!substituted_operand_type.has_value()) {
    return;
  }
  const Type& operand_type = *substituted_operand_type;

  std::optional<Type> result_type;
  int64_t id = expr.id();
  // Support short-hand optional chaining.
  if (operand_type.IsOptional()) {
    auto optional_type = operand_type.GetOptional();
    Type held_type = optional_type.GetParameter();
    result_type = CheckFieldType(id, held_type, field);
    if (result_type.has_value()) {
      result_type = OptionalType(arena_, *result_type);
    }
  } else {
    result_type = CheckFieldType(id, operand_type, field);
  }

  if (!result_type.has_value()) {
    types_[&expr] = ErrorType();
    return;
  }

  if (expr.select_expr().test_only()) {
    types_[&expr] = BoolType();
  } else {
    types_[&expr] = *result_type;
  }
}

void ResolveVisitor::HandleOptSelect(const Expr& expr) {
  if (expr.call_expr().function() != kOptionalSelect ||
      expr.call_expr().args().size() != 2) {
    status_.Update(
        absl::InvalidArgumentError("Malformed optional select expression."));
    return;
  }

  const Expr* operand = &expr.call_expr().args().at(0);
  const Expr* field = &expr.call_expr().args().at(1);
  if (!field->has_const_expr() || !field->const_expr().has_string_value()) {
    status_.Update(
        absl::InvalidArgumentError("Malformed optional select expression."));
    return;
  }

  std::optional<Type> substituted_operand_type = GetSelectOperandType(*operand);
  if (!substituted_operand_type.has_value()) {
    return;
  }
  Type operand_type = *substituted_operand_type;
  OptionalType opt_operand_type;
  if (operand_type.IsOptional()) {
    opt_operand_type = operand_type.GetOptional();
    operand_type = opt_operand_type.GetParameter();
  }

  std::optional<Type> field_type = CheckFieldType(
      expr.id(), operand_type, field->const_expr().string_value());
  if (!field_type.has_value()) {
    types_[&expr] = ErrorType();
    return;
  }
  const FunctionDecl* select_decl = env_->LookupFunction(kOptionalSelect);
  types_[&expr] = OptionalType(arena_, field_type.value());
  // Remove the type annotation for the field now that we've validated it as
  // a valid field access instead of a string literal.
  types_.erase(field);
  if (select_decl != nullptr) {
    functions_[&expr] = FunctionResolution{select_decl,
                                           /*.namespace_rewrite=*/false};
  }
}

void ResolveVisitor::HandleBlockIndex(const Expr* expr) {
  ABSL_DCHECK(block_init_list_ != nullptr);
  ABSL_DCHECK(block_init_list_->has_list_expr());
  const auto& elements = block_init_list_->list_expr().elements();
  int index = -1;
  for (size_t i = 0; i < elements.size(); ++i) {
    if (&elements[i].expr() == expr) {
      index = i;
      break;
    }
  }
  if (index < 0) {
    status_.Update(absl::InternalError(
        "could not resolve expression as a cel.@block subexpression"));
    return;
  }
  std::string var_name = absl::StrCat("@index", index);

  // Block is typically manually assembled from logically separate
  // expressions so fix the type instead of inferring any remaining free type
  // params as for normal subexpressions. With polymorphic bind, generalize any
  // remaining free type params instead: each reference to the index is
  // inferred independently instead of constraining (or widening) the others.
  std::optional<Type> type =
      use_polymorphic_bind_
          ? inference_context_->Generalize(
                GetDeducedType(expr),
                VisibleLocalVariableTypes(*current_scope_))
          : inference_context_->FinalizeType(GetDeducedType(expr));
  if (!type.has_value()) {
    ReportTypeComplexityLimitExceeded(expr->id());
    return;
  }

  VariableDecl decl = MakeVariableDecl(var_name, *std::move(type));

  // The C++ runtime requires that the indexes are topologically ordered.
  // They just come into scope in order as we walk the AST so we don't need
  // to do any additional work to check references to other initializers in
  // an init expr.
  //
  // TODO(uncreated-issue/90): This is slightly inconsistent with the java
  // runtime implementation which just requires the references to be acyclic.
  auto* scope =
      comprehension_vars_.emplace_back(current_scope_->MakeNestedScope()).get();
  scope->InsertVariableIfAbsent(std::move(decl));
  current_scope_ = scope;
}

class ResolveRewriter : public AstRewriterBase {
 public:
  explicit ResolveRewriter(const ResolveVisitor& visitor,
                           const TypeInferenceContext& inference_context,
                           const CheckerOptions& options,
                           Ast::ReferenceMap& references, Ast::TypeMap& types,
                           ValidationResult::TypeMap& resolved_types)
      : visitor_(visitor),
        inference_context_(inference_context),
        reference_map_(references),
        type_map_(types),
        resolved_types_(resolved_types),
        options_(options) {}
  bool PostVisitRewrite(Expr& expr) override {
    if (type_complexity_limit_expr_id_.has_value()) {
      // The result is discarded.
      return false;
    }
    bool rewritten = false;
    if (auto iter = visitor_.attributes().find(&expr);
        iter != visitor_.attributes().end()) {
      const VariableDecl* decl = iter->second.decl;
      auto& ast_ref = reference_map_[expr.id()];
      std::string name = decl->name();
      if (iter->second.requires_disambiguation &&
          !absl::StartsWith(name, ".")) {
        name = absl::StrCat(".", name);
      }
      ast_ref.set_name(name);
      if (decl->has_value()) {
        ast_ref.set_value(decl->value());
      }
      expr.mutable_ident_expr().set_name(std::move(name));
      rewritten = true;
    } else if (auto iter = visitor_.functions().find(&expr);
               iter != visitor_.functions().end()) {
      const FunctionDecl* decl = iter->second.decl;
      const bool needs_rewrite = iter->second.namespace_rewrite;
      auto& ast_ref = reference_map_[expr.id()];
      if (options_.enable_function_name_in_reference) {
        ast_ref.set_name(decl->name());
      }
      for (const auto& overload : decl->overloads()) {
        ast_ref.mutable_overload_id().push_back(overload.id());
      }
      expr.mutable_call_expr().set_function(decl->name());
      if (needs_rewrite && expr.call_expr().has_target()) {
        expr.mutable_call_expr().set_target(nullptr);
      }
      rewritten = true;
    } else if (auto iter = visitor_.struct_types().find(&expr);
               iter != visitor_.struct_types().end()) {
      auto& ast_ref = reference_map_[expr.id()];
      ast_ref.set_name(iter->second);
      if (expr.has_struct_expr() && options_.update_struct_type_names) {
        expr.mutable_struct_expr().set_name(iter->second);
      }
      rewritten = true;
    }

    if (auto iter = visitor_.types().find(&expr);
        iter != visitor_.types().end()) {
      std::optional<Type> finalized_type =
          inference_context_.FinalizeType(iter->second);
      if (!finalized_type.has_value()) {
        type_complexity_limit_expr_id_ = expr.id();
        return rewritten;
      }
      auto flattened_type = FlattenType(*finalized_type);

      if (!flattened_type.ok()) {
        status_.Update(flattened_type.status());
        return rewritten;
      }
      type_map_[expr.id()] = *std::move(flattened_type);
      resolved_types_[expr.id()] = *finalized_type;
      rewritten = true;
    }

    return rewritten;
  }

  const absl::Status& status() const { return status_; }

  // The id of the first expression visited whose type, with the type
  // parameters bound over the whole expression applied, exceeds the type
  // complexity limit. If set, the rewrite is incomplete.
  std::optional<int64_t> type_complexity_limit_expr_id() const {
    return type_complexity_limit_expr_id_;
  }

 private:
  absl::Status status_;
  std::optional<int64_t> type_complexity_limit_expr_id_;
  const ResolveVisitor& visitor_;
  const TypeInferenceContext& inference_context_;
  Ast::ReferenceMap& reference_map_;
  Ast::TypeMap& type_map_;
  ValidationResult::TypeMap& resolved_types_;
  const CheckerOptions& options_;
};

}  // namespace

absl::StatusOr<ValidationResult> TypeCheckerImpl::CheckImpl(
    std::unique_ptr<Ast> ast, google::protobuf::Arena* arena) const {
  ast->mutable_reference_map().clear();
  ast->mutable_type_map().clear();

  std::optional<google::protobuf::Arena> type_arena;
  if (arena == nullptr) {
    type_arena.emplace();
    arena = &(*type_arena);
  }

  std::vector<TypeCheckIssue> issues;
  CEL_ASSIGN_OR_RETURN(auto generator,
                       NamespaceGenerator::Create(env_.container()));

  TypeInferenceContext type_inference_context(
      arena, options_.enable_legacy_null_assignment,
      options_.max_type_complexity);
  ResolveVisitor visitor(
      std::move(generator), env_, *ast, type_inference_context, issues, arena,
      options_.use_polymorphic_bind, options_.max_type_complexity);

  TraversalOptions opts;
  opts.use_comprehension_callbacks = true;
  bool error_limit_reached = false;
  auto traversal = AstTraversal::Create(ast->root_expr(), opts);

  for (int step = 0; step < options_.max_expression_node_count * 2; ++step) {
    bool has_next = traversal.Step(visitor);
    if (!visitor.status().ok()) {
      return visitor.status();
    }
    if (visitor.type_complexity_limit_exceeded()) {
      // Reported by the visitor. The rest of the expression is not checked.
      return ValidationResult(std::move(issues));
    }
    if (visitor.error_count() > options_.max_error_issues) {
      error_limit_reached = true;
      break;
    }
    if (!has_next) {
      break;
    }
  }

  if (!traversal.IsDone() && !error_limit_reached) {
    return absl::InvalidArgumentError(
        absl::StrCat("Maximum expression node count exceeded: ",
                     options_.max_expression_node_count));
  }

  if (error_limit_reached) {
    issues.push_back(TypeCheckIssue::CreateError(
        {}, absl::StrCat("maximum number of ERROR issues exceeded: ",
                         options_.max_error_issues)));
  } else if (env_.expected_type().has_value()) {
    visitor.AssertExpectedType(ast->root_expr(), *env_.expected_type());
  }

  // If any issues are errors, return without an AST.
  for (const auto& issue : issues) {
    if (issue.severity() == Severity::kError) {
      return ValidationResult(std::move(issues));
    }
  }

  // Apply updates as needed.
  // Happens in a second pass to simplify validating that pointers haven't
  // been invalidated by other updates.
  std::optional<Type> generic_result_type;
  if (options_.use_polymorphic_bind && !type_arena.has_value()) {
    if (auto it = visitor.types().find(&ast->root_expr());
        it != visitor.types().end()) {
      generic_result_type =
          type_inference_context.GeneralizeWithCanonicalNames(it->second);
    }
  }
  ValidationResult::TypeMap resolved_types;
  ResolveRewriter rewriter(visitor, type_inference_context, options_,
                           ast->mutable_reference_map(),
                           ast->mutable_type_map(), resolved_types);
  AstRewrite(ast->mutable_root_expr(), rewriter);

  CEL_RETURN_IF_ERROR(rewriter.status());

  if (std::optional<int64_t> expr_id = rewriter.type_complexity_limit_expr_id();
      expr_id.has_value()) {
    // A type recorded for a subexpression can grow after the subexpression is
    // checked, when type parameters in it are bound.
    issues.push_back(MakeTypeComplexityLimitIssue(
        *ast, *expr_id, options_.max_type_complexity));
    return ValidationResult(std::move(issues));
  }

  ast->set_is_checked(true);
  if (options_.use_json_field_names) {
    ast->mutable_source_info().mutable_extensions().push_back(
        cel::ExtensionSpec("json_name",
                           std::make_unique<cel::ExtensionSpec::Version>(1, 1),
                           {cel::ExtensionSpec::Component::kRuntime}));
  }

  auto result = ValidationResult(std::move(ast), std::move(issues));
  if (!type_arena.has_value()) {
    // cel::Type values will expire after this function returns when the local
    // arena is destructed. Only set the resolved type map if we're using the
    // caller's arena.
    result.SetResolvedTypeMap(std::move(resolved_types));
    if (generic_result_type.has_value()) {
      result.SetGenericResultType(*std::move(generic_result_type));
    }
  }

  return result;
}

std::unique_ptr<TypeCheckerBuilder> TypeCheckerImpl::ToBuilder() const {
  return std::make_unique<TypeCheckerBuilderImpl>(options_, env_);
}

}  // namespace cel::checker_internal
