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

#include "cel-cpp/extensions/select_optimization.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "cel/expr/checked.pb.h"
#include "cel/expr/syntax.pb.h"
#include "google/protobuf/empty.pb.h"
#include "absl/base/nullability.h"
#include "absl/container/flat_hash_map.h"
#include "absl/log/absl_check.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/time/time.h"
#include "absl/types/span.h"
#include "cel/expr/conformance/proto2/test_all_types.pb.h"
#include "cel-cpp/base/ast.h"
#include "cel-cpp/base/attribute.h"
#include "cel-cpp/base/builtins.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/ast.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/decl_proto.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/kind.h"
#include "cel-cpp/common/native_type.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/typeinfo.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/common/values/custom_struct_value.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/compiler/compiler_factory.h"
#include "cel-cpp/compiler/optional.h"
#include "cel-cpp/compiler/standard_library.h"
#include "cel-cpp/eval/compiler/flat_expr_builder.h"
#include "cel-cpp/eval/compiler/flat_expr_builder_extensions.h"
#include "cel-cpp/eval/compiler/resolver.h"
#include "cel-cpp/eval/eval/evaluator_core.h"
#include "cel-cpp/eval/internal/interop.h"
#include "cel-cpp/eval/public/cel_type_registry.h"
#include "cel-cpp/eval/public/cel_value.h"
#include "cel-cpp/eval/public/structs/cel_proto_wrapper.h"
#include "cel-cpp/extensions/protobuf/ast_converters.h"
#include "cel-cpp/internal/number.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/internal/testing.h"
#include "cel-cpp/parser/parser.h"
#include "cel-cpp/runtime/activation.h"
#include "cel-cpp/runtime/function_adapter.h"
#include "cel-cpp/runtime/function_registry.h"
#include "cel-cpp/runtime/internal/issue_collector.h"
#include "cel-cpp/runtime/internal/runtime_env.h"
#include "cel-cpp/runtime/internal/runtime_env_testing.h"
#include "cel-cpp/runtime/runtime.h"
#include "cel-cpp/runtime/runtime_builder.h"
#include "cel-cpp/runtime/runtime_issue.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "cel-cpp/runtime/standard_runtime_builder_factory.h"
#include "cel-cpp/runtime/type_registry.h"
#include "cel-cpp/testutil/test_external_extensions_descriptor_set.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/dynamic_message.h"
#include "google/protobuf/extension_set.h"
#include "google/protobuf/message.h"
#include "google/protobuf/text_format.h"

namespace cel::extensions {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::cel::expr::conformance::proto2::NestedTestAllTypes;
using ::cel::runtime_internal::NewTestingRuntimeEnv;
using ::cel::runtime_internal::RuntimeEnv;
using ::cel::expr::ParsedExpr;
using ::google::api::expr::parser::Parse;
using ::google::api::expr::runtime::CelProtoWrapper;
using ::google::api::expr::runtime::CelValue;
using ::google::api::expr::runtime::FlatExprBuilder;
using ::google::api::expr::runtime::FlatExpression;
using ::testing::AllOf;
using ::testing::ElementsAre;
using ::testing::Eq;
using ::testing::HasSubstr;
using ::testing::SizeIs;
using ::testing::Truly;

namespace conformancepb = ::cel::expr::conformance;

using MessageWrapper = CelValue::MessageWrapper;

absl::Status ApplyDecl(absl::string_view decl, TypeCheckerBuilder& builder) {
  cel::expr::Decl decl_proto;

  if (!google::protobuf::TextFormat::ParseFromString(decl, &decl_proto)) {
    return absl::InvalidArgumentError("failed to parse decl");
  }
  if (decl_proto.has_ident()) {
    CEL_ASSIGN_OR_RETURN(
        cel::VariableDecl d,
        cel::VariableDeclFromProto(decl_proto.name(), decl_proto.ident(),
                                   builder.descriptor_pool(), builder.arena()));
    CEL_RETURN_IF_ERROR(builder.AddVariable(std::move(d)));
  } else if (decl_proto.has_function()) {
    CEL_ASSIGN_OR_RETURN(
        cel::FunctionDecl d,
        cel::FunctionDeclFromProto(decl_proto.name(), decl_proto.function(),
                                   builder.descriptor_pool(), builder.arena()));
    CEL_RETURN_IF_ERROR(builder.AddFunction(std::move(d)));
  } else {
    return absl::InvalidArgumentError("decl has no ident or function");
  }
  return absl::OkStatus();
}

absl::StatusOr<std::unique_ptr<cel::Compiler>> NewTestCompiler() {
  CompilerOptions options;
  options.parser_options.enable_quoted_identifiers = true;
  CEL_ASSIGN_OR_RETURN(std::unique_ptr<cel::CompilerBuilder> builder,
                       cel::NewCompilerBuilder(
                           google::protobuf::DescriptorPool::generated_pool(), options));

  CEL_RETURN_IF_ERROR(builder->AddLibrary(cel::StandardCompilerLibrary()));
  CEL_RETURN_IF_ERROR(builder->AddLibrary(cel::OptionalCompilerLibrary()));
  auto& checker_builder = builder->GetCheckerBuilder();
  google::protobuf::LinkMessageReflection<conformancepb::proto2::TestAllTypes>();

  checker_builder.set_container("cel.expr.conformance");

  CEL_RETURN_IF_ERROR(ApplyDecl(
      R"pb(
        name: "nested_test_all_types"
        ident {
          type {
            message_type: "cel.expr.conformance.proto2.NestedTestAllTypes"
          }
        }
      )pb",
      checker_builder));
  CEL_RETURN_IF_ERROR(ApplyDecl(
      R"pb(
        name: "test_all_types"
        ident {
          type { message_type: "cel.expr.conformance.proto2.TestAllTypes" }
        }
      )pb",
      checker_builder));
  CEL_RETURN_IF_ERROR(ApplyDecl(
      R"pb(
        name: "a"
        ident {
          type {
            message_type: "cel.expr.conformance.proto2.NestedTestAllTypes"
          }
        }
      )pb",
      checker_builder));

  CEL_RETURN_IF_ERROR(ApplyDecl(
      R"pb(
        name: "b"
        ident {
          type {
            message_type: "cel.expr.conformance.proto2.NestedTestAllTypes"
          }
        }
      )pb",
      checker_builder));

  CEL_RETURN_IF_ERROR(ApplyDecl(
      R"pb(
        name: "custom_predicate"
        function {
          overloads {
            doc: "An example predicate function for checking attribute tracking for "
                 "the result of the optimized select chain."
            overload_id: "custom_predicate_TestAllTypesNestedType"
            params {
              message_type: "cel.expr.conformance.proto2.TestAllTypes.NestedMessage"
            }
            result_type { primitive: BOOL }
          }
        }
      )pb",
      checker_builder));

  return builder->Build();
}

const cel::Compiler& TestCaseCompiler() {
  static const Compiler* compiler = []() {
    auto compiler = NewTestCompiler();
    ABSL_CHECK_OK(compiler);
    return compiler->release();
  }();
  return *compiler;
}

absl::StatusOr<std::unique_ptr<cel::Ast>> CompileForTestCase(
    absl::string_view expr) {
  CEL_ASSIGN_OR_RETURN(cel::ValidationResult r,
                       TestCaseCompiler().Compile(expr));
  if (!r.IsValid()) {
    return absl::InvalidArgumentError(r.FormatError());
  }
  return r.ReleaseAst();
}

class TestPartialQualifyStruct : public CustomStructValueInterface {
 public:
  explicit TestPartialQualifyStruct(Value leaf_value)
      : leaf_value_(std::move(leaf_value)) {}

  std::string DebugString() const override {
    return "TestPartialQualifyStruct";
  }

  absl::Status SerializeTo(
      const google::protobuf::DescriptorPool* descriptor_pool,
      google::protobuf::MessageFactory* message_factory,
      google::protobuf::io::ZeroCopyOutputStream* output) const override {
    return absl::UnimplementedError("SerializeTo");
  }

  absl::Status ConvertToJsonObject(
      const google::protobuf::DescriptorPool* descriptor_pool,
      google::protobuf::MessageFactory* message_factory,
      google::protobuf::Message* json) const override {
    return absl::UnimplementedError("ConvertToJsonObject");
  }

  absl::string_view GetTypeName() const override {
    return "cel.expr.conformance.proto2.NestedTestAllTypes";
  }

  bool IsZeroValue() const override { return false; }

  absl::Status GetFieldByName(absl::string_view name,
                              ProtoWrapperTypeOptions unboxing_options,
                              const google::protobuf::DescriptorPool* descriptor_pool,
                              google::protobuf::MessageFactory* message_factory,
                              google::protobuf::Arena* arena,
                              Value* result) const override {
    if (name == "child" || name == "payload" || name == "standalone_message") {
      *result = CustomStructValue(this, arena);
      return absl::OkStatus();
    }
    if (name == "bb") {
      *result = leaf_value_;
      return absl::OkStatus();
    }
    return common_internal::MakeNoSuchFieldError(name);
  }

  absl::Status GetFieldByNumber(int64_t number,
                                ProtoWrapperTypeOptions unboxing_options,
                                const google::protobuf::DescriptorPool* descriptor_pool,
                                google::protobuf::MessageFactory* message_factory,
                                google::protobuf::Arena* arena,
                                Value* result) const override {
    return absl::UnimplementedError("GetFieldByNumber");
  }

  absl::StatusOr<bool> HasFieldByName(absl::string_view name) const override {
    if (name == "child" || name == "payload" || name == "standalone_message" ||
        name == "bb") {
      return true;
    }
    return false;
  }

  absl::StatusOr<bool> HasFieldByNumber(int64_t number) const override {
    return absl::UnimplementedError("HasFieldByNumber");
  }

  absl::Status ForEachField(ForEachFieldCallback callback,
                            const google::protobuf::DescriptorPool* descriptor_pool,
                            google::protobuf::MessageFactory* message_factory,
                            google::protobuf::Arena* arena) const override {
    return absl::OkStatus();
  }

  absl::Status Qualify(absl::Span<const SelectQualifier> qualifiers,
                       bool presence_test,
                       const google::protobuf::DescriptorPool* descriptor_pool,
                       google::protobuf::MessageFactory* message_factory,
                       google::protobuf::Arena* arena, Value* result,
                       int* count) const override {
    if (qualifiers.size() >= 3) {
      *count = 3;
      *result = CustomStructValue(this, arena);
      return absl::OkStatus();
    }
    return absl::UnimplementedError("Qualify unsupported");
  }

  CustomStructValue Clone(google::protobuf::Arena* arena) const override {
    return CustomStructValue(this, arena);
  }

  NativeTypeId GetNativeTypeId() const override {
    return cel::TypeId<TestPartialQualifyStruct>();
  }

 private:
  Value leaf_value_;
};

absl::Status TestBindLegacyValue(absl::string_view variable,
                                 CelValue legacy_value, google::protobuf::Arena* arena,
                                 Activation& act) {
  CEL_ASSIGN_OR_RETURN(Value value,
                       interop_internal::FromLegacyValue(arena, legacy_value));

  act.InsertOrAssignValue(variable, std::move(value));
  return absl::OkStatus();
}

absl::Status TestBindLegacyMessage(absl::string_view variable,
                                   const google::protobuf::Message& message,
                                   google::protobuf::Arena* arena, cel::Activation& act) {
  CelValue legacy_value = CelProtoWrapper::CreateMessage(&message, arena);

  return TestBindLegacyValue(variable, legacy_value, arena, act);
}

class SelectOptimizationTest : public testing::Test {
 public:
  SelectOptimizationTest()
      : env_(NewTestingRuntimeEnv()),
        legacy_registry_(env_->legacy_type_registry),
        type_registry_(env_->type_registry),
        function_registry_(env_->function_registry),
        resolver_("", function_registry_, type_registry_,
                  type_registry_.GetComposedTypeProvider()),
        issue_collector_(RuntimeIssue::Severity::kError),
        context_(env_, resolver_, runtime_options_,
                 type_registry_.GetComposedTypeProvider(), issue_collector_,
                 program_builder_, shared_arena_) {
    runtime_options_.fail_on_warnings = false;
  }

  void SetUp() override {
    google::protobuf::LinkMessageReflection<NestedTestAllTypes>();
    ASSERT_THAT(
        function_registry_.Register(
            UnaryFunctionAdapter<bool, const StructValue&>::CreateDescriptor(
                "custom_predicate", false),
            UnaryFunctionAdapter<bool, const StructValue&>::WrapFunction(
                [](const StructValue&) { return true; })),
        IsOk());
  }

 protected:
  absl_nonnull std::shared_ptr<RuntimeEnv> env_;
  google::api::expr::runtime::CelTypeRegistry& legacy_registry_;
  TypeRegistry& type_registry_;
  FunctionRegistry& function_registry_;
  google::protobuf::Arena arena_;
  RuntimeOptions runtime_options_;
  google::api::expr::runtime::Resolver resolver_;
  cel::runtime_internal::IssueCollector issue_collector_;
  google::api::expr::runtime::ProgramBuilder program_builder_;
  std::shared_ptr<google::protobuf::Arena> shared_arena_;
  google::api::expr::runtime::PlannerContext context_;
};

MATCHER_P2(SelectFieldEntry, id, name, "") {
  const cel::Expr& entry = arg.expr();

  if (entry.list_expr().elements().size() != 2) {
    *result_listener << "want 2-tuple entry, got "
                     << entry.list_expr().elements().size();
    return false;
  }

  int64_t got_id =
      entry.list_expr().elements()[0].expr().const_expr().int64_value();
  absl::string_view got_name =
      entry.list_expr().elements()[1].expr().const_expr().string_value();

  *result_listener << "want " << id << ": '" << name << "'" << " got " << got_id
                   << ": '" << got_name << "'";

  return entry.list_expr().elements()[0].expr().const_expr().int64_value() ==
             id &&
         entry.list_expr().elements()[1].expr().const_expr().string_value() ==
             name;
}

std::string ToString(const AttributeQualifier& qualifier) {
  switch (qualifier.kind()) {
    case Kind::kInt:
      return absl::StrCat(*qualifier.GetInt64Key());
    case Kind::kString:
      return absl::StrCat("'", *qualifier.GetStringKey(), "'");
    case Kind::kUint:
      return absl::StrCat(*qualifier.GetUint64Key());
    case Kind::kBool:
      return absl::StrCat(*qualifier.GetBoolKey());
    default:
      return "<unspecified>";
  }
}

MATCHER_P(SelectQualifier, qualifier,
          absl::StrCat("SelectQualifier: ", ToString(qualifier))) {
  const cel::Expr& entry = arg.expr();

  if (!entry.has_const_expr()) {
    *result_listener << "wanted const_expr";
    return false;
  }

  cel::AttributeQualifier got_qualifier;
  if (entry.const_expr().has_int64_value()) {
    got_qualifier = AttributeQualifier::OfInt(entry.const_expr().int64_value());
  } else if (entry.const_expr().has_string_value()) {
    got_qualifier =
        AttributeQualifier::OfString(entry.const_expr().string_value());
  } else if (entry.const_expr().has_bool_value()) {
    got_qualifier = AttributeQualifier::OfBool(entry.const_expr().bool_value());
  } else if (entry.const_expr().has_uint64_value()) {
    got_qualifier =
        AttributeQualifier::OfUint(entry.const_expr().uint64_value());
  }

  *result_listener << "want " << ToString(qualifier) << " got "
                   << ToString(got_qualifier);

  return qualifier == got_qualifier;
}

TEST_F(SelectOptimizationTest, AstTransformSelect) {
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase(
          "nested_test_all_types.child.payload.standalone_message.bb"));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());

  const auto& attr_call = ast->root_expr().call_expr();
  EXPECT_EQ(attr_call.function(), "cel.@attribute");

  ASSERT_THAT(attr_call.args(), SizeIs(2));

  EXPECT_EQ(attr_call.args()[0].ident_expr().name(), "nested_test_all_types");

  EXPECT_THAT(
      attr_call.args()[1].list_expr().elements(),
      ElementsAre(SelectFieldEntry(1, "child"), SelectFieldEntry(2, "payload"),
                  SelectFieldEntry(23, "standalone_message"),
                  SelectFieldEntry(1, "bb")));
}

TEST_F(SelectOptimizationTest, AstTransformSelectPresence) {
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase(
          "has(nested_test_all_types.child.payload.standalone_message.bb)"));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());

  const auto& attr_call = ast->root_expr().call_expr();
  EXPECT_EQ(attr_call.function(), "cel.@hasField");

  ASSERT_THAT(attr_call.args(), SizeIs(2));

  EXPECT_EQ(attr_call.args()[0].ident_expr().name(), "nested_test_all_types");

  EXPECT_THAT(
      attr_call.args()[1].list_expr().elements(),
      ElementsAre(SelectFieldEntry(1, "child"), SelectFieldEntry(2, "payload"),
                  SelectFieldEntry(23, "standalone_message"),
                  SelectFieldEntry(1, "bb")));
}

TEST_F(SelectOptimizationTest, AstTransformComplexSelect) {
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase(
          "((false)? a.child.child : b.child).child.payload.single_int64"));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());

  const auto& attr_call = ast->root_expr().call_expr();
  EXPECT_EQ(attr_call.function(), "cel.@attribute");

  ASSERT_THAT(attr_call.args(), SizeIs(2));

  EXPECT_THAT(
      attr_call.args()[1].list_expr().elements(),
      ElementsAre(SelectFieldEntry(1, "child"), SelectFieldEntry(2, "payload"),
                  SelectFieldEntry(2, "single_int64")));

  const auto& operand = attr_call.args()[0];

  EXPECT_EQ(operand.call_expr().function(), cel::builtin::kTernary);
  ASSERT_THAT(operand.call_expr().args(), SizeIs(3));

  const auto& true_branch = operand.call_expr().args()[1];

  EXPECT_EQ(true_branch.call_expr().function(), "cel.@attribute");
  ASSERT_THAT(true_branch.call_expr().args(), SizeIs(2));

  EXPECT_THAT(
      true_branch.call_expr().args()[1].list_expr().elements(),
      ElementsAre(SelectFieldEntry(1, "child"), SelectFieldEntry(1, "child")));
}

TEST_F(SelectOptimizationTest, AstTransformMinFieldDepth) {
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase(
          "((false)? a.child.child : b.child).child.payload.single_int64"));

  SelectOptimizationOptions options;
  options.min_field_depth_for_optimization = 2;
  SelectOptimizationAstUpdater updater(options);
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());

  const CallExpr& attr_call = ast->root_expr().call_expr();
  EXPECT_EQ(attr_call.function(), "cel.@attribute");

  ASSERT_THAT(attr_call.args(), SizeIs(2));

  EXPECT_THAT(
      attr_call.args()[1].list_expr().elements(),
      ElementsAre(SelectFieldEntry(1, "child"), SelectFieldEntry(2, "payload"),
                  SelectFieldEntry(2, "single_int64")));

  const Expr& operand = attr_call.args()[0];

  EXPECT_EQ(operand.call_expr().function(), cel::builtin::kTernary);
  ASSERT_THAT(operand.call_expr().args(), SizeIs(3));

  const Expr& true_branch = operand.call_expr().args()[1];

  EXPECT_EQ(true_branch.call_expr().function(), "cel.@attribute");
  ASSERT_THAT(true_branch.call_expr().args(), SizeIs(2));

  EXPECT_THAT(
      true_branch.call_expr().args()[1].list_expr().elements(),
      ElementsAre(SelectFieldEntry(1, "child"), SelectFieldEntry(1, "child")));

  const Expr& false_branch = operand.call_expr().args()[2];
  EXPECT_TRUE(false_branch.has_select_expr());
  EXPECT_EQ(false_branch.select_expr().field(), "child");
  EXPECT_EQ(false_branch.select_expr().operand().ident_expr().name(), "b");
}

TEST_F(SelectOptimizationTest, AstTransformMapIndexTraversal) {
  // nested_test_all_types.payload.map_string_message['$not_a_field'].bb
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       CompileForTestCase("nested_test_all_types.payload.map_"
                                          "string_message['$not_a_field'].bb"));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());

  const auto& attr_call = ast->root_expr().call_expr();
  EXPECT_EQ(attr_call.function(), "cel.@attribute");

  ASSERT_THAT(attr_call.args(), SizeIs(2));

  EXPECT_THAT(
      attr_call.args()[1].list_expr().elements(),
      ElementsAre(SelectFieldEntry(2, "payload"),
                  SelectFieldEntry(227, "map_string_message"),
                  SelectQualifier(AttributeQualifier::OfString("$not_a_field")),
                  SelectFieldEntry(1, "bb")));

  const auto& operand = attr_call.args()[0];

  EXPECT_EQ(operand.ident_expr().name(), "nested_test_all_types");
}

TEST_F(SelectOptimizationTest, AstTransformMapIndexUnsupportedConstant) {
  // nested_test_all_types.payload.map_string_message['$not_a_field'].bb
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       CompileForTestCase("nested_test_all_types.payload.map_"
                                          "string_message['$not_a_field'].bb"));

  // Type-checker shouldn't allow a bytes key, so simulating here for
  // coverage.
  ast->mutable_root_expr()
      .mutable_select_expr()
      .mutable_operand()
      .mutable_call_expr()
      .mutable_args()[1]
      .mutable_const_expr()
      .set_bytes_value("$not_a_field");

  // We don't fail here, but we also don't optimize past the map lookup with
  // an unsupported constant key.
  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());
  EXPECT_EQ(ast->root_expr().call_expr().function(), "cel.@attribute");
  ASSERT_THAT(ast->root_expr().call_expr().args(), SizeIs(2));
  EXPECT_EQ(ast->root_expr().call_expr().args()[0].call_expr().function(),
            "_[_]");
  // cel.@attribute(
  //   cel.@attribute(
  //       nested_test_all_types,
  //       [payload, map_string_message])[b'$not_a_field'],
  //  [bb])
  EXPECT_THAT(ast->root_expr().call_expr().args()[1].list_expr().elements(),
              SizeIs(1));
}

TEST_F(SelectOptimizationTest, AstTransformMapIndexHeterogeneousDoubleKey) {
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase("nested_test_all_types.payload.single_any[1.0].bb"));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());
  EXPECT_EQ(ast->root_expr().select_expr().field(), "bb");
  // TODO(uncreated-issue/51): Right now we don't optimize past a dyn/any field
  // and discard the select optimization if the root isn't a message, so we will
  // consider the double as a candidate then discard it.
  EXPECT_THAT(ast->root_expr().select_expr().operand().call_expr().function(),
              "cel.@attribute");
  ASSERT_THAT(ast->root_expr().select_expr().operand().call_expr().args(),
              SizeIs(2));
  EXPECT_THAT(ast->root_expr()
                  .select_expr()
                  .operand()
                  .call_expr()
                  .args()[1]
                  .list_expr()
                  .elements(),
              SizeIs(3));
}

TEST_F(SelectOptimizationTest, AstTransformMapIndexHeterogeneousDoubleKeyUint) {
  constexpr uint64_t kBigUint =
      static_cast<uint64_t>(internal::kMaxDoubleRepresentableAsUint);
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase(absl::StrCat(
          "nested_test_all_types.payload.single_any[", kBigUint, ".0].bb")));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());
  EXPECT_EQ(ast->root_expr().select_expr().field(), "bb");
  // TODO(uncreated-issue/51): Right now we don't optimize past a dyn/any field
  // and discard additional select steps.
  EXPECT_THAT(ast->root_expr().select_expr().operand().call_expr().function(),
              "cel.@attribute");
  ASSERT_THAT(ast->root_expr().select_expr().operand().call_expr().args(),
              SizeIs(2));
  EXPECT_THAT(ast->root_expr()
                  .select_expr()
                  .operand()
                  .call_expr()
                  .args()[1]
                  .list_expr()
                  .elements(),
              SizeIs(3));
}

TEST_F(SelectOptimizationTest, AstTransformFilterToMessageRoot) {
  // {'field_like_key':
  // nested_test_all_types}.field_like_key.payload.single_int64
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase(
          "{'field_like_key': "
          "nested_test_all_types}.field_like_key.payload.single_int64"));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());

  const auto& attr_call = ast->root_expr().call_expr();
  EXPECT_EQ(attr_call.function(), "cel.@attribute");

  ASSERT_THAT(attr_call.args(), SizeIs(2));

  EXPECT_THAT(attr_call.args()[1].list_expr().elements(),
              ElementsAre(SelectFieldEntry(2, "payload"),
                          SelectFieldEntry(2, "single_int64")));

  const auto& operand = attr_call.args()[0];

  EXPECT_EQ(operand.select_expr().field(), "field_like_key");
}

TEST_F(SelectOptimizationTest, AstTransformMapDotTraversal) {
  // nested_test_all_types.payload.map_string_message.field_like_key.bb
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       CompileForTestCase("nested_test_all_types.payload.map_"
                                          "string_message.field_like_key.bb"));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());

  const auto& attr_call = ast->root_expr().call_expr();
  EXPECT_EQ(attr_call.function(), "cel.@attribute");

  ASSERT_THAT(attr_call.args(), SizeIs(2));

  EXPECT_THAT(attr_call.args()[1].list_expr().elements(),
              ElementsAre(SelectFieldEntry(2, "payload"),
                          SelectFieldEntry(227, "map_string_message"),
                          SelectQualifier(
                              AttributeQualifier::OfString("field_like_key")),
                          SelectFieldEntry(1, "bb")));

  const auto& operand = attr_call.args()[0];

  EXPECT_EQ(operand.ident_expr().name(), "nested_test_all_types");
}

TEST_F(SelectOptimizationTest, AstTransformAnyDotTraversal) {
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase(
          "nested_test_all_types.payload.single_any.single_int64"));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());

  // When fully supported, we'd expect this to collapse to one attribute call.
  const auto& attr_call = ast->root_expr().select_expr().operand().call_expr();
  EXPECT_EQ(attr_call.function(), "cel.@attribute");

  ASSERT_THAT(attr_call.args(), SizeIs(2));

  EXPECT_THAT(attr_call.args()[1].list_expr().elements(),
              ElementsAre(SelectFieldEntry(2, "payload"),
                          SelectFieldEntry(100, "single_any")));

  const auto& operand = attr_call.args()[0];

  EXPECT_EQ(operand.ident_expr().name(), "nested_test_all_types");
}

TEST_F(SelectOptimizationTest, AstTransformStructDotTraversal) {
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase(
          "nested_test_all_types.payload.single_struct.key.subkey"));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());

  // `.key` on `single_struct` (MapType) is included in the attribute call,
  // while `.subkey` on `dyn` (`google.protobuf.Value`) remains an outer select.
  EXPECT_EQ(ast->root_expr().select_expr().field(), "subkey");
  const CallExpr& attr_call =
      ast->root_expr().select_expr().operand().call_expr();
  EXPECT_EQ(attr_call.function(), "cel.@attribute");

  ASSERT_THAT(attr_call.args(), SizeIs(2));

  EXPECT_THAT(
      attr_call.args()[1].list_expr().elements(),
      ElementsAre(SelectFieldEntry(2, "payload"),
                  SelectFieldEntry(103, "single_struct"),
                  SelectQualifier(AttributeQualifier::OfString("key"))));

  const Expr& operand = attr_call.args()[0];
  EXPECT_EQ(operand.ident_expr().name(), "nested_test_all_types");
}

TEST_F(SelectOptimizationTest, AstTransformValueDotTraversal) {
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase("nested_test_all_types.payload.single_value.key"));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());

  // `.key` on `single_value` (`dyn`) is not merged into the attribute call.
  EXPECT_EQ(ast->root_expr().select_expr().field(), "key");
  const CallExpr& attr_call =
      ast->root_expr().select_expr().operand().call_expr();
  EXPECT_EQ(attr_call.function(), "cel.@attribute");

  ASSERT_THAT(attr_call.args(), SizeIs(2));

  EXPECT_THAT(attr_call.args()[1].list_expr().elements(),
              ElementsAre(SelectFieldEntry(2, "payload"),
                          SelectFieldEntry(104, "single_value")));

  const Expr& operand = attr_call.args()[0];
  EXPECT_EQ(operand.ident_expr().name(), "nested_test_all_types");
}

TEST_F(SelectOptimizationTest, AstTransformRepeated) {
  // nested_test_all_types.payload.repeated_nested_message[1].bb
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase(
          "nested_test_all_types.payload.repeated_nested_message[1].bb"));

  SelectOptimizationAstUpdater updater;
  EXPECT_THAT(updater.UpdateAst(context_, *ast), IsOk());

  // When fully supported, we'd expect this to collapse to one attribute call.
  const auto& attr_call = ast->root_expr().call_expr();
  EXPECT_EQ(attr_call.function(), "cel.@attribute");

  ASSERT_THAT(attr_call.args(), SizeIs(2));

  EXPECT_THAT(attr_call.args()[1].list_expr().elements(),
              ElementsAre(SelectFieldEntry(2, "payload"),
                          SelectFieldEntry(51, "repeated_nested_message"),
                          SelectQualifier(AttributeQualifier::OfInt(1)),
                          SelectFieldEntry(1, "bb")));

  const auto& operand = attr_call.args()[0];

  EXPECT_EQ(operand.ident_expr().name(), "nested_test_all_types");
}

TEST_F(SelectOptimizationTest, AstTransformParseOnlyNotUpdated) {
  google::protobuf::LinkMessageReflection<NestedTestAllTypes>();

  FlatExprBuilder builder(env_, runtime_options_);

  builder.AddAstTransform(std::make_unique<SelectOptimizationAstUpdater>());

  // nested_test_all_types.payload.repeated_nested_message[1].bb
  ASSERT_OK_AND_ASSIGN(
      ParsedExpr expr,
      Parse("nested_test_all_types.payload.repeated_nested_message[1].bb"));
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       CreateAstFromParsedExpr(expr));
  ASSERT_OK_AND_ASSIGN(FlatExpression plan,
                       builder.CreateExpressionImpl(std::move(ast), nullptr));

  NestedTestAllTypes var;

  var.mutable_payload()->add_repeated_nested_message();
  var.mutable_payload()->add_repeated_nested_message()->set_bb(42);

  cel::Activation act;
  ASSERT_THAT(TestBindLegacyMessage("nested_test_all_types", var, &arena_, act),
              IsOk());

  auto state = plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                                       env_->MutableMessageFactory(), &arena_);
  ASSERT_OK_AND_ASSIGN(
      Value result,
      plan.EvaluateWithCallback(
          act, /*embedder_context=*/nullptr,
          google::api::expr::runtime::EvaluationListener(), state));

  ASSERT_TRUE(result->Is<IntValue>()) << result->DebugString();

  EXPECT_EQ(result.GetInt().NativeValue(), 42);
}

TEST_F(SelectOptimizationTest, ProgramOptimizerUnoptimizedAst) {
  google::protobuf::LinkMessageReflection<NestedTestAllTypes>();

  FlatExprBuilder builder(env_, runtime_options_);
  SelectOptimizationOptions select_options;
  select_options.enable_field_descriptor_caching = true;

  builder.AddProgramOptimizer(
      CreateSelectOptimizationProgramOptimizer(select_options));

  // nested_test_all_types.child.payload.standalone_message.bb
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase(
          "nested_test_all_types.child.payload.standalone_message.bb"));

  ASSERT_OK_AND_ASSIGN(FlatExpression plan,
                       builder.CreateExpressionImpl(std::move(ast), nullptr));

  NestedTestAllTypes var;

  var.mutable_child()->mutable_payload()->mutable_standalone_message()->set_bb(
      42);

  cel::Activation act;
  ASSERT_THAT(TestBindLegacyMessage("nested_test_all_types", var, &arena_, act),
              IsOk());

  auto state = plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                                       env_->MutableMessageFactory(), &arena_);
  ASSERT_OK_AND_ASSIGN(
      Value result,
      plan.EvaluateWithCallback(
          act, /*embedder_context=*/nullptr,
          google::api::expr::runtime::EvaluationListener(), state));

  ASSERT_TRUE(result->Is<IntValue>()) << result->DebugString();

  EXPECT_EQ(result.GetInt().NativeValue(), 42);
}

TEST_F(SelectOptimizationTest, FieldDescriptorCachingDisabled) {
  google::protobuf::LinkMessageReflection<NestedTestAllTypes>();

  FlatExprBuilder builder(env_, runtime_options_);
  SelectOptimizationOptions select_options;
  select_options.enable_field_descriptor_caching = false;

  builder.AddAstTransform(
      std::make_unique<SelectOptimizationAstUpdater>(select_options));
  builder.AddProgramOptimizer(
      CreateSelectOptimizationProgramOptimizer(select_options));

  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase(
          "nested_test_all_types.child.payload.standalone_message.bb"));

  ASSERT_OK_AND_ASSIGN(FlatExpression plan,
                       builder.CreateExpressionImpl(std::move(ast), nullptr));

  NestedTestAllTypes* var = google::protobuf::Arena::Create<NestedTestAllTypes>(&arena_);
  var->mutable_child()->mutable_payload()->mutable_standalone_message()->set_bb(
      42);

  cel::Activation act;
  act.InsertOrAssignValue("nested_test_all_types",
                          cel::ParsedMessageValue(var, &arena_));

  auto state = plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                                       env_->MutableMessageFactory(), &arena_);
  ASSERT_OK_AND_ASSIGN(
      Value result,
      plan.EvaluateWithCallback(
          act, /*embedder_context=*/nullptr,
          google::api::expr::runtime::EvaluationListener(), state));

  ASSERT_TRUE(result->Is<IntValue>()) << result->DebugString();
  EXPECT_EQ(result.GetInt().NativeValue(), 42);
}

TEST_F(SelectOptimizationTest, MissingAttributeIndependentOfUnknown) {
  google::protobuf::LinkMessageReflection<NestedTestAllTypes>();

  RuntimeOptions options = runtime_options_;
  options.unknown_processing = UnknownProcessingOptions::kDisabled;
  options.enable_missing_attribute_errors = true;

  FlatExprBuilder builder(env_, options);
  SelectOptimizationOptions select_options;
  select_options.enable_field_descriptor_caching = true;

  builder.AddAstTransform(
      std::make_unique<SelectOptimizationAstUpdater>(select_options));
  builder.AddProgramOptimizer(
      CreateSelectOptimizationProgramOptimizer(select_options));

  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase("custom_predicate(nested_test_all_types.child.payload."
                         "standalone_message)"));

  ASSERT_OK_AND_ASSIGN(FlatExpression plan,
                       builder.CreateExpressionImpl(std::move(ast), nullptr));

  cel::Activation act;
  // activation only uses a ptr to the underlying message, persist them.
  NestedTestAllTypes var;

  ASSERT_THAT(act.SetMissingPatterns({AttributePattern(
                  "nested_test_all_types",
                  {
                      AttributeQualifierPattern::OfString("child"),
                      AttributeQualifierPattern::OfString("payload"),
                  })}),
              IsOk());

  ASSERT_TRUE(google::protobuf::TextFormat::ParseFromString(
      R"pb(
        child { payload { standalone_message { bb: 20 } } }
      )pb",
      &var));
  ASSERT_THAT(TestBindLegacyMessage("nested_test_all_types", var, &arena_, act),
              IsOk());

  auto state = plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                                       env_->MutableMessageFactory(), &arena_);
  ASSERT_OK_AND_ASSIGN(
      Value result,
      plan.EvaluateWithCallback(
          act, /*embedder_context=*/nullptr,
          google::api::expr::runtime::EvaluationListener(), state));

  ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
  EXPECT_THAT(result.GetError().NativeValue(),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("nested_test_all_types.child.payload")));
}

TEST_F(SelectOptimizationTest, NullUnboxingOptionHonored) {
  google::protobuf::LinkMessageReflection<NestedTestAllTypes>();

  RuntimeOptions options = runtime_options_;
  options.enable_empty_wrapper_null_unboxing = true;

  FlatExprBuilder builder(env_, options);
  SelectOptimizationOptions select_options;
  select_options.enable_field_descriptor_caching = true;

  builder.AddAstTransform(
      std::make_unique<SelectOptimizationAstUpdater>(select_options));
  builder.AddProgramOptimizer(
      CreateSelectOptimizationProgramOptimizer(select_options));

  // nested_test_all_types.payload.single_int64_wrapper
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase("nested_test_all_types.payload.single_int64_wrapper"));

  ASSERT_OK_AND_ASSIGN(FlatExpression plan,
                       builder.CreateExpressionImpl(std::move(ast), nullptr));

  cel::Activation act;
  NestedTestAllTypes generated_var;

  ASSERT_TRUE(google::protobuf::TextFormat::ParseFromString(
      R"pb(
        payload {}
      )pb",
      &generated_var));
  google::protobuf::Message* var =
      runtime_internal::MakeTestingEnvDynamicProto(generated_var, &arena_);
  ASSERT_THAT(
      TestBindLegacyMessage("nested_test_all_types", *var, &arena_, act),
      IsOk());

  auto state = plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                                       env_->MutableMessageFactory(), &arena_);
  ASSERT_OK_AND_ASSIGN(
      Value result,
      plan.EvaluateWithCallback(
          act, /*embedder_context=*/nullptr,
          google::api::expr::runtime::EvaluationListener(), state));

  ASSERT_TRUE(result->Is<NullValue>()) << result->DebugString();
}

TEST_F(SelectOptimizationTest, NullUnboxingOptionHonoredModernParsedMessage) {
  google::protobuf::LinkMessageReflection<NestedTestAllTypes>();

  RuntimeOptions options = runtime_options_;
  options.enable_empty_wrapper_null_unboxing = true;

  FlatExprBuilder builder(env_, options);
  SelectOptimizationOptions select_options;
  select_options.enable_field_descriptor_caching = true;

  builder.AddAstTransform(
      std::make_unique<SelectOptimizationAstUpdater>(select_options));
  builder.AddProgramOptimizer(
      CreateSelectOptimizationProgramOptimizer(select_options));

  // nested_test_all_types.payload.single_int64_wrapper
  ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<cel::Ast> ast,
      CompileForTestCase("nested_test_all_types.payload.single_int64_wrapper"));

  ASSERT_OK_AND_ASSIGN(FlatExpression plan,
                       builder.CreateExpressionImpl(std::move(ast), nullptr));

  cel::Activation act;
  NestedTestAllTypes generated_var;
  ASSERT_TRUE(google::protobuf::TextFormat::ParseFromString(
      R"pb(
        payload {}
      )pb",
      &generated_var));
  google::protobuf::Message* var =
      runtime_internal::MakeTestingEnvDynamicProto(generated_var, &arena_);
  act.InsertOrAssignValue("nested_test_all_types",
                          cel::ParsedMessageValue(var, &arena_));

  auto state = plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                                       env_->MutableMessageFactory(), &arena_);
  ASSERT_OK_AND_ASSIGN(
      Value result,
      plan.EvaluateWithCallback(
          act, /*embedder_context=*/nullptr,
          google::api::expr::runtime::EvaluationListener(), state));

  ASSERT_TRUE(result->Is<NullValue>()) << result->DebugString();
}

using ActivationSetupFn =
    std::function<absl::Status(google::protobuf::Arena*, Activation&)>;

struct ProgramOptimizerTestCase {
  std::string case_name;
  std::string expr;
  // identifier -> NestedTestAllTypes textproto
  absl::flat_hash_map<std::string, std::string> vars;
  ActivationSetupFn setup_activation;
  std::function<void(const absl::StatusOr<Value>&)> expectations;
};

class SelectOptimizationProgramOptimizerTest
    : public SelectOptimizationTest,
      public testing::WithParamInterface<
          std::tuple<ProgramOptimizerTestCase, bool>> {
 protected:
  const ProgramOptimizerTestCase& test_case() const {
    return std::get<0>(GetParam());
  }

  bool enable_field_descriptor_caching() const {
    return std::get<1>(GetParam());
  }
};

TEST_P(SelectOptimizationProgramOptimizerTest, Default) {
  google::protobuf::LinkMessageReflection<NestedTestAllTypes>();

  RuntimeOptions options = runtime_options_;
  options.unknown_processing = UnknownProcessingOptions::kAttributeAndFunction;
  options.enable_missing_attribute_errors = true;

  FlatExprBuilder builder(env_, options);
  SelectOptimizationOptions select_options;
  select_options.enable_field_descriptor_caching =
      enable_field_descriptor_caching();

  builder.AddAstTransform(
      std::make_unique<SelectOptimizationAstUpdater>(select_options));
  builder.AddProgramOptimizer(
      CreateSelectOptimizationProgramOptimizer(select_options));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       CompileForTestCase(test_case().expr));

  ASSERT_OK_AND_ASSIGN(FlatExpression plan,
                       builder.CreateExpressionImpl(std::move(ast), nullptr));

  cel::Activation act;
  for (const auto& entry : test_case().vars) {
    NestedTestAllTypes generated_var;
    ASSERT_TRUE(
        google::protobuf::TextFormat::ParseFromString(entry.second, &generated_var));
    google::protobuf::Message* var =
        runtime_internal::MakeTestingEnvDynamicProto(generated_var, &arena_);
    ASSERT_THAT(TestBindLegacyMessage(entry.first, *var, &arena_, act), IsOk());
  }

  if (test_case().setup_activation != nullptr) {
    ASSERT_THAT(test_case().setup_activation(&arena_, act), IsOk());
  }

  google::api::expr::runtime::FlatExpressionEvaluatorState state =
      plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                              env_->MutableMessageFactory(), &arena_);
  absl::StatusOr<Value> result = plan.EvaluateWithCallback(
      act, /*embedder_context=*/nullptr,
      google::api::expr::runtime::EvaluationListener(), state);

  ASSERT_NO_FATAL_FAILURE(test_case().expectations(result));
}

TEST_P(SelectOptimizationProgramOptimizerTest, ModernParsedMessage) {
  google::protobuf::LinkMessageReflection<NestedTestAllTypes>();

  RuntimeOptions options = runtime_options_;
  options.unknown_processing = UnknownProcessingOptions::kAttributeAndFunction;
  options.enable_missing_attribute_errors = true;

  FlatExprBuilder builder(env_, options);
  SelectOptimizationOptions select_options;
  select_options.enable_field_descriptor_caching =
      enable_field_descriptor_caching();

  builder.AddAstTransform(
      std::make_unique<SelectOptimizationAstUpdater>(select_options));
  builder.AddProgramOptimizer(
      CreateSelectOptimizationProgramOptimizer(select_options));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       CompileForTestCase(test_case().expr));

  ASSERT_OK_AND_ASSIGN(FlatExpression plan,
                       builder.CreateExpressionImpl(std::move(ast), nullptr));

  cel::Activation act;
  for (const auto& entry : test_case().vars) {
    NestedTestAllTypes generated_var;
    ASSERT_TRUE(
        google::protobuf::TextFormat::ParseFromString(entry.second, &generated_var));
    google::protobuf::Message* var =
        runtime_internal::MakeTestingEnvDynamicProto(generated_var, &arena_);
    act.InsertOrAssignValue(entry.first, cel::ParsedMessageValue(var, &arena_));
  }

  if (test_case().setup_activation != nullptr) {
    ASSERT_THAT(test_case().setup_activation(&arena_, act), IsOk());
  }

  google::api::expr::runtime::FlatExpressionEvaluatorState state =
      plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                              env_->MutableMessageFactory(), &arena_);
  absl::StatusOr<Value> result = plan.EvaluateWithCallback(
      act, /*embedder_context=*/nullptr,
      google::api::expr::runtime::EvaluationListener(), state);

  ASSERT_NO_FATAL_FAILURE(test_case().expectations(result));
}

TEST_P(SelectOptimizationProgramOptimizerTest, UnsafeParsedMessage) {
  google::protobuf::LinkMessageReflection<NestedTestAllTypes>();

  RuntimeOptions options = runtime_options_;
  options.unknown_processing = UnknownProcessingOptions::kAttributeAndFunction;
  options.enable_missing_attribute_errors = true;

  FlatExprBuilder builder(env_, options);
  SelectOptimizationOptions select_options;
  select_options.enable_field_descriptor_caching =
      enable_field_descriptor_caching();

  builder.AddAstTransform(
      std::make_unique<SelectOptimizationAstUpdater>(select_options));
  builder.AddProgramOptimizer(
      CreateSelectOptimizationProgramOptimizer(select_options));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       CompileForTestCase(test_case().expr));

  ASSERT_OK_AND_ASSIGN(FlatExpression plan,
                       builder.CreateExpressionImpl(std::move(ast), nullptr));

  cel::Activation act;
  for (const auto& entry : test_case().vars) {
    NestedTestAllTypes generated_var;
    ASSERT_TRUE(
        google::protobuf::TextFormat::ParseFromString(entry.second, &generated_var));
    google::protobuf::Message* var =
        runtime_internal::MakeTestingEnvDynamicProto(generated_var, &arena_);
    act.InsertOrAssignValue(entry.first, cel::UnsafeParsedMessageValue(var));
  }

  if (test_case().setup_activation != nullptr) {
    ASSERT_THAT(test_case().setup_activation(&arena_, act), IsOk());
  }

  google::api::expr::runtime::FlatExpressionEvaluatorState state =
      plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                              env_->MutableMessageFactory(), &arena_);
  absl::StatusOr<Value> result = plan.EvaluateWithCallback(
      act, /*embedder_context=*/nullptr,
      google::api::expr::runtime::EvaluationListener(), state);

  ASSERT_NO_FATAL_FAILURE(test_case().expectations(result));
}

TEST_P(SelectOptimizationProgramOptimizerTest, DifferentDescriptorPool) {
  google::protobuf::LinkMessageReflection<NestedTestAllTypes>();

  RuntimeOptions options = runtime_options_;
  options.unknown_processing = UnknownProcessingOptions::kAttributeAndFunction;
  options.enable_missing_attribute_errors = true;

  FlatExprBuilder builder(env_, options);
  SelectOptimizationOptions select_options;
  select_options.enable_field_descriptor_caching =
      enable_field_descriptor_caching();

  builder.AddAstTransform(
      std::make_unique<SelectOptimizationAstUpdater>(select_options));
  builder.AddProgramOptimizer(
      CreateSelectOptimizationProgramOptimizer(select_options));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       CompileForTestCase(test_case().expr));

  ASSERT_OK_AND_ASSIGN(FlatExpression plan,
                       builder.CreateExpressionImpl(std::move(ast), nullptr));

  cel::Activation act;
  for (const auto& entry : test_case().vars) {
    NestedTestAllTypes* var =
        google::protobuf::Arena::Create<NestedTestAllTypes>(&arena_);
    ASSERT_TRUE(google::protobuf::TextFormat::ParseFromString(entry.second, var));
    act.InsertOrAssignValue(entry.first, cel::ParsedMessageValue(var, &arena_));
  }

  if (test_case().setup_activation != nullptr) {
    ASSERT_THAT(test_case().setup_activation(&arena_, act), IsOk());
  }

  google::api::expr::runtime::FlatExpressionEvaluatorState state =
      plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                              env_->MutableMessageFactory(), &arena_);
  absl::StatusOr<Value> result = plan.EvaluateWithCallback(
      act, /*embedder_context=*/nullptr,
      google::api::expr::runtime::EvaluationListener(), state);

  ASSERT_NO_FATAL_FAILURE(test_case().expectations(result));
}

TEST_P(SelectOptimizationProgramOptimizerTest, ForceFallbackImpl) {
  google::protobuf::LinkMessageReflection<NestedTestAllTypes>();

  RuntimeOptions options = runtime_options_;
  options.unknown_processing = UnknownProcessingOptions::kAttributeAndFunction;
  options.enable_missing_attribute_errors = true;

  FlatExprBuilder builder(env_, options);
  SelectOptimizationOptions select_options;
  select_options.force_fallback_implementation = true;
  select_options.enable_field_descriptor_caching =
      enable_field_descriptor_caching();

  builder.AddAstTransform(
      std::make_unique<SelectOptimizationAstUpdater>(select_options));
  builder.AddProgramOptimizer(
      CreateSelectOptimizationProgramOptimizer(select_options));

  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast,
                       CompileForTestCase(test_case().expr));

  ASSERT_OK_AND_ASSIGN(FlatExpression plan,
                       builder.CreateExpressionImpl(std::move(ast), nullptr));

  cel::Activation act;
  // activation only uses a ptr to the underlying message, persist them.
  std::vector<std::unique_ptr<NestedTestAllTypes>> vars;
  for (const auto& entry : test_case().vars) {
    vars.push_back(std::make_unique<NestedTestAllTypes>());
    ASSERT_TRUE(
        google::protobuf::TextFormat::ParseFromString(entry.second, vars.back().get()));
    ASSERT_THAT(TestBindLegacyMessage(entry.first, *vars.back(), &arena_, act),
                IsOk());
  }

  if (test_case().setup_activation != nullptr) {
    ASSERT_THAT(test_case().setup_activation(&arena_, act), IsOk());
  }

  google::api::expr::runtime::FlatExpressionEvaluatorState state =
      plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                              env_->MutableMessageFactory(), &arena_);
  absl::StatusOr<Value> result = plan.EvaluateWithCallback(
      act, /*embedder_context=*/nullptr,
      google::api::expr::runtime::EvaluationListener(), state);

  ASSERT_NO_FATAL_FAILURE(test_case().expectations(result));
}

INSTANTIATE_TEST_SUITE_P(
    TestCases, SelectOptimizationProgramOptimizerTest,
    testing::Combine(
        testing::ValuesIn<ProgramOptimizerTestCase>(
            {
                {
                    "chained_select_success",
                    "nested_test_all_types.child.payload.standalone_message.bb",
                    {{"nested_test_all_types",
                      R"pb(
                        child { payload { standalone_message { bb: 42 } } }
                      )pb"}},
                    ActivationSetupFn(),
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 42);
                    },
                },
                {
                    "chained_select_defaults_success",
                    "nested_test_all_types.child.payload.standalone_message.bb",
                    {{"nested_test_all_types", R"pb()pb"}},
                    ActivationSetupFn(),

                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 0);
                    },
                },
                {
                    "chained_select_partial_success",
                    "nested_test_all_types.child.payload.standalone_message.bb",
                    {},
                    [](google::protobuf::Arena* arena, Activation& act) {
                      auto* custom_struct =
                          google::protobuf::Arena::Create<TestPartialQualifyStruct>(
                              arena, IntValue(42));
                      act.InsertOrAssignValue(
                          "nested_test_all_types",
                          CustomStructValue(custom_struct, arena));
                      return absl::OkStatus();
                    },
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 42);
                    },
                },
                {
                    "chained_select_presence_partial_present",
                    "has(nested_test_all_types.child.payload.standalone_"
                    "message."
                    "bb)",
                    {},
                    [](google::protobuf::Arena* arena, Activation& act) {
                      auto* custom_struct =
                          google::protobuf::Arena::Create<TestPartialQualifyStruct>(
                              arena, IntValue(42));
                      act.InsertOrAssignValue(
                          "nested_test_all_types",
                          CustomStructValue(custom_struct, arena));
                      return absl::OkStatus();
                    },
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "chained_select_not_bound",
                    "nested_test_all_types.child.payload.standalone_message.bb",
                    {},  // not set
                    ActivationSetupFn(),

                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetError().NativeValue(),
                                  StatusIs(absl::StatusCode::kUnknown,
                                           HasSubstr("nested_test_all_types")));
                    },
                },
                {
                    // Some clients will use maps to represent a protobuf
                    // message at runtime. This is not yet supported.
                    "chained_select_map_as_root_unsupported",
                    "nested_test_all_types.child.payload.standalone_message.bb",
                    {},  // not set
                    [](google::protobuf::Arena* arena, Activation& act) -> absl::Status {
                      auto builder = cel::NewMapValueBuilder(arena);
                      CEL_RETURN_IF_ERROR(
                          builder->Put(cel::StringValue::WrapUnsafe("child"),
                                       cel::NullValue()));

                      auto value = std::move(*builder).Build();

                      act.InsertOrAssignValue("nested_test_all_types",
                                              std::move(value));

                      return absl::OkStatus();
                    },

                    [](const absl::StatusOr<Value>& got) {
                      EXPECT_THAT(got.status(),
                                  StatusIs(absl::StatusCode::kInvalidArgument));
                    },
                },
                {
                    // Some clients will use maps to represent a protobuf at
                    // runtime, this is not yet supported.
                    "chained_select_noncontainer_as_root_unsupported",
                    "nested_test_all_types.child.payload.standalone_message.bb",
                    {},  // not set
                    [](google::protobuf::Arena* arena, Activation& act) {
                      act.InsertOrAssignValue(
                          "nested_test_all_types",
                          cel::DurationValue(absl::Seconds(1)));
                      return absl::OkStatus();
                    },

                    [](const absl::StatusOr<Value>& got) {
                      EXPECT_THAT(got.status(),
                                  StatusIs(absl::StatusCode::kInvalidArgument));
                    },
                },
                {
                    "complex_select_success",
                    "((false)? a.child.child : "
                    "b.child).child.payload.single_int64",
                    {{"a", ""},
                     {"b",
                      R"pb(
                        child { child { payload { single_int64: -42 } } }
                      )pb"}},
                    ActivationSetupFn(),

                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), -42);
                    },
                },
                {
                    "chained_select_presence_present",
                    "has(nested_test_all_types.child.payload.standalone_"
                    "message."
                    "bb)",
                    {{"nested_test_all_types",
                      R"pb(
                        child { payload { standalone_message { bb: 2 } } }
                      )pb"}},
                    ActivationSetupFn(),
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "chained_select_presence_not_present",
                    "has(nested_test_all_types.child.payload.standalone_"
                    "message."
                    "bb)",
                    {{"nested_test_all_types",
                      R"pb(
                        child { payload { standalone_message {} } }
                      )pb"}},
                    ActivationSetupFn(),
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_map_supported",
                    "nested_test_all_types.payload.map_string_message['$not_a_"
                    "field']."
                    "bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_string_message {
                            key: "$not_a_field",
                            value { bb: 5 }
                          }
                        }
                      )pb"}},
                    ActivationSetupFn(),

                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 5);
                    },
                },
                {
                    "select_with_map_no_such_key",
                    "nested_test_all_types.payload.map_string_message['$not_a_"
                    "field']."
                    "bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_string_message {
                            key: "a_different_field",
                            value { bb: 5 }
                          }
                        }
                      )pb"}},
                    ActivationSetupFn(),
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetError().NativeValue(),
                                  StatusIs(absl::StatusCode::kNotFound,
                                           AllOf(HasSubstr("Key not found"),
                                                 HasSubstr("$not_a_field"))));
                    },
                },
                {
                    "select_with_repeated_supported",
                    "nested_test_all_types.payload.repeated_nested_message[1]."
                    "bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          repeated_nested_message {}
                          repeated_nested_message { bb: 7 }
                        }
                      )pb"}},
                    ActivationSetupFn(),
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 7);
                    },
                },
                {
                    "select_with_repeated_index_out_of_bounds",
                    "nested_test_all_types.payload.repeated_nested_message[1]."
                    "bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { repeated_nested_message {} }
                      )pb"}},
                    ActivationSetupFn(),
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetError().NativeValue(),
                                  StatusIs(absl::StatusCode::kInvalidArgument,
                                           HasSubstr("index out of bounds")));
                    },
                },
                {
                    // -2^32, which would read element 0 if truncated to an int.
                    "select_with_repeated_index_beyond_int32",
                    "nested_test_all_types.payload.repeated_nested_message"
                    "[-4294967296].bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { repeated_nested_message {} }
                      )pb"}},
                    ActivationSetupFn(),
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetError().NativeValue(),
                                  StatusIs(absl::StatusCode::kInvalidArgument));
                    },
                },
                {
                    "unknown_field",
                    "((false)? a.child.child : "
                    "b.child).child.payload.single_int64",
                    {{"a", ""},
                     {"b",
                      R"pb(
                        child { child { payload { single_int64: -42 } } }
                      )pb"}},
                    [](google::protobuf::Arena*, Activation& act) {
                      return act.SetUnknownPatterns({AttributePattern(
                          "b",
                          {AttributeQualifierPattern::OfString("child"),
                           AttributeQualifierPattern::OfString("child")})});
                    },

                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<UnknownValue>())
                          << result->DebugString();
                      EXPECT_THAT(
                          result.GetUnknown().ToAttributeSet(),
                          ElementsAre(Eq(Attribute(
                              "b", {
                                       AttributeQualifier::OfString("child"),
                                       AttributeQualifier::OfString("child"),
                                   }))));
                    },
                },
                {
                    "unknown_field_partial",
                    "((false)? a.child.child : "
                    "b.child).child.payload.single_int64",
                    {{"a", ""},
                     {"b",
                      R"pb(
                        child { child { payload { single_int64: -42 } } }
                      )pb"}},
                    [](google::protobuf::Arena*, Activation& act) {
                      return act.SetUnknownPatterns({AttributePattern(
                          "b",
                          {AttributeQualifierPattern::OfString("child"),
                           AttributeQualifierPattern::OfString("child"),
                           AttributeQualifierPattern::OfString("child")})});
                    },

                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), -42);
                    },
                },
                {
                    "unknown_ident",
                    "((false)? a.child.child : "
                    "b.child).child.payload.single_int64",
                    {{"a", ""},
                     {"b",
                      R"pb(
                        child { child { payload { single_int64: -42 } } }
                      )pb"}},
                    [](google::protobuf::Arena*, Activation& act) {
                      return act.SetUnknownPatterns({
                          AttributePattern("b", {}),
                      });
                    },

                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<UnknownValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetUnknown().ToAttributeSet(),
                                  ElementsAre(Truly([](const Attribute& attr) {
                                    return attr.variable_name() == "b";
                                  })));
                    },
                },
                {
                    "unknown_pruned",
                    "((false)? a.child.child : "
                    "b.child).child.payload.single_int64",
                    {{"a", ""},
                     {"b",
                      R"pb(
                        child { child { payload { single_int64: -42 } } }
                      )pb"}},
                    [](google::protobuf::Arena*, Activation& act) {
                      return act.SetUnknownPatterns({
                          AttributePattern("a", {}),
                      });
                    },
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), -42);
                    },
                },
                {
                    "missing_field",
                    "custom_predicate(nested_test_all_types.child.payload."
                    "standalone_"
                    "message)",
                    {{"nested_test_all_types",
                      R"pb(
                        child { payload { standalone_message { bb: 20 } } }
                      )pb"}},
                    [](google::protobuf::Arena*, Activation& act) {
                      return act.SetMissingPatterns({AttributePattern(
                          "nested_test_all_types",
                          {
                              AttributeQualifierPattern::OfString("child"),
                          })});
                    },

                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetError().NativeValue().message(),
                                  HasSubstr("nested_test_all_types.child"));
                    },
                },
                {
                    "missing_field_partial",
                    "custom_predicate(nested_test_all_types.child.payload."
                    "standalone_"
                    "message)",
                    {{"nested_test_all_types",
                      R"pb(
                        child { payload { standalone_message { bb: 20 } } }
                      )pb"}},
                    [](google::protobuf::Arena*, Activation& act) {
                      return act.SetMissingPatterns({AttributePattern(
                          "b",
                          {AttributeQualifierPattern::OfString("child"),
                           AttributeQualifierPattern::OfString("child")})});
                    },

                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_wrapper_int_leaf",
                    "nested_test_all_types.payload.single_int64_wrapper",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { single_int64_wrapper { value: 10 } }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 10);
                    },
                },
                {
                    "select_repeated_leaf",
                    "nested_test_all_types.payload.repeated_int64",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { repeated_int64: 10 }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ListValue>())
                          << result->DebugString();
                    },
                },
                {
                    "select_map_leaf",
                    "nested_test_all_types.payload.map_string_int64",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { map_string_int64 { key: "key", value: 12 } }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<MapValue>())
                          << result->DebugString();
                    },
                },
                {
                    "select_with_map_dot",
                    "nested_test_all_types.payload.map_string_message.field_"
                    "like_"
                    "key."
                    "bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_string_message {
                            key: "field_like_key",
                            value { bb: 42 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 42);
                    },
                },
                {
                    "select_with_map_bool",
                    "nested_test_all_types.payload.map_bool_message[false].bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_bool_message {
                            key: false,
                            value { bb: 42 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 42);
                    },
                },
                {
                    "select_with_map_int",
                    "nested_test_all_types.payload.map_int64_message[-1].bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_int64_message {
                            key: -1,
                            value { bb: 42 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 42);
                    },
                },
                {
                    "select_with_map_uint",
                    "nested_test_all_types.payload.map_uint64_message[1u].bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_uint64_message {
                            key: 1,
                            value { bb: 42 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 42);
                    },
                },
                {
                    "select_with_repeated",
                    "nested_test_all_types.payload.repeated_nested_message[1]."
                    "bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          repeated_nested_message {}
                          repeated_nested_message { bb: 42 }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 42);
                    },
                },
                {
                    "select_with_any",
                    "nested_test_all_types.payload.single_any.single_int64",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          single_any {
                            [type.googleapis.com/cel.expr.conformance.proto2
                                 .TestAllTypes] { single_int64: 42 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 42);
                    },
                },
                {
                    "has_repeated_leaf_true",
                    "has(nested_test_all_types.payload.repeated_int64)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { repeated_int64: 42 }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_repeated_leaf_false",
                    "has(nested_test_all_types.payload.repeated_int64)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {}
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_map_leaf_true",
                    "has(nested_test_all_types.payload.map_string_int64)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { map_string_int64 { key: "string" value: 12 } }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_map_leaf_false",
                    "has(nested_test_all_types.payload.map_string_int64)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {}
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_map_field_like_key",
                    "has(nested_test_all_types.payload.map_string_int64.field_"
                    "like_"
                    "key)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_string_int64 { key: "field_like_key" value: 12 }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_map_field_like_key_false",
                    "has(nested_test_all_types.payload.map_string_int64.field_"
                    "like_"
                    "key)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_string_int64 { key: "wrong_key" value: 12 }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_simple_true",
                    "has(nested_test_all_types.child)",
                    {{"nested_test_all_types",
                      R"pb(
                        child {}
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_simple_false",
                    "has(nested_test_all_types.child)",
                    {{"nested_test_all_types", R"pb()pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_through_map_true",
                    "has(nested_test_all_types.payload.map_string_message['key'"
                    "]."
                    "bb)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_string_message {
                            key: "key"
                            value { bb: 5 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_through_map_false",
                    "has(nested_test_all_types.payload.map_string_message['key'"
                    "]."
                    "bb)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_string_message {
                            key: "key"
                            value {}
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_through_map_no_such_key",
                    "has(nested_test_all_types.payload.map_string_message['"
                    "missing_"
                    "key'].bb)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_string_message {
                            key: "other_key"
                            value { bb: 5 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetError().NativeValue(),
                                  StatusIs(absl::StatusCode::kNotFound,
                                           AllOf(HasSubstr("Key not found"),
                                                 HasSubstr("missing_key"))));
                    },
                },
                {
                    "has_through_map_int32_overflow",
                    "has(nested_test_all_types.payload.map_int32_message["
                    "2147483648].bb)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_int32_message {
                            key: 1
                            value { bb: 42 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(
                          result.GetError().NativeValue(),
                          testing::AnyOf(
                              StatusIs(absl::StatusCode::kOutOfRange,
                                       HasSubstr("integer overflow")),
                              StatusIs(absl::StatusCode::kInvalidArgument,
                                       HasSubstr("Invalid map key type"))));
                    },
                },
                {
                    "has_through_repeated_true",
                    "has(nested_test_all_types.payload.repeated_nested_message["
                    "1]."
                    "bb)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          repeated_nested_message {}
                          repeated_nested_message { bb: 7 }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_through_repeated_false",
                    "has(nested_test_all_types.payload.repeated_nested_message["
                    "1]."
                    "bb)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          repeated_nested_message {}
                          repeated_nested_message {}
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_through_repeated_index_out_of_bounds",
                    "has(nested_test_all_types.payload.repeated_nested_message["
                    "1]."
                    "bb)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { repeated_nested_message { bb: 7 } }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetError().NativeValue(),
                                  StatusIs(absl::StatusCode::kInvalidArgument,
                                           HasSubstr("index out of bounds")));
                    },
                },
                {
                    "has_through_repeated_negative_index",
                    "has(nested_test_all_types.payload.repeated_nested_message["
                    "-1]."
                    "bb)",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { repeated_nested_message { bb: 7 } }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetError().NativeValue(),
                                  StatusIs(absl::StatusCode::kInvalidArgument));
                    },
                },
                {
                    "select_wrong_runtime_type",
                    "test_all_types.single_int64",
                    {{}},
                    [](google::protobuf::Arena* arena, Activation& activation) {
                      activation.InsertOrAssignValue("test_all_types",
                                                     cel::IntValue(42));
                      return absl::OkStatus();
                    },
                    [](const absl::StatusOr<Value>& got) {
                      EXPECT_THAT(got,
                                  StatusIs(absl::StatusCode::kInvalidArgument,
                                           HasSubstr("Expected struct type")));
                    },
                },
                {
                    "select_with_struct",
                    "nested_test_all_types.payload.single_struct['key']['"
                    "subkey']",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             single_struct {
                               fields {
                                 key: "key"
                                 value {
                                   struct_value {
                                     fields {
                                       key: "subkey"
                                       value { bool_value: true }
                                     }
                                   }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_list_value",
                    "nested_test_all_types.payload.list_value[0]['subkey']",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             list_value {
                               values {
                                 struct_value {
                                   fields {
                                     key: "subkey"
                                     value { bool_value: true }
                                   }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_value",
                    "nested_test_all_types.payload.single_value['key']['subkey'"
                    "]",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             single_value {
                               struct_value {
                                 fields {
                                   key: "key"
                                   value {
                                     struct_value {
                                       fields {
                                         key: "subkey"
                                         value { bool_value: true }
                                       }
                                     }
                                   }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_map_int32",
                    "nested_test_all_types.payload.map_int32_message[-1].bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_int32_message {
                            key: -1,
                            value { bb: 42 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 42);
                    },
                },
                {
                    "select_with_map_int32_overflow",
                    "nested_test_all_types.payload.map_int32_message["
                    "2147483648]."
                    "bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_int32_message {
                            key: 1,
                            value { bb: 42 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(
                          result.GetError().NativeValue(),
                          testing::AnyOf(
                              StatusIs(absl::StatusCode::kOutOfRange,
                                       HasSubstr("integer overflow")),
                              StatusIs(absl::StatusCode::kInvalidArgument,
                                       HasSubstr("Invalid map key type"))));
                    },
                },
                {
                    "select_with_map_int32_underflow",
                    "nested_test_all_types.payload.map_int32_message[-"
                    "2147483649]."
                    "bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_int32_message {
                            key: -1,
                            value { bb: 42 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(
                          result.GetError().NativeValue(),
                          testing::AnyOf(
                              StatusIs(absl::StatusCode::kOutOfRange,
                                       HasSubstr("integer overflow")),
                              StatusIs(absl::StatusCode::kInvalidArgument,
                                       HasSubstr("Invalid map key type"))));
                    },
                },
                {
                    "select_with_map_uint32",
                    "nested_test_all_types.payload.map_uint32_message[1u].bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_uint32_message {
                            key: 1,
                            value { bb: 42 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 42);
                    },
                },
                {
                    "select_with_map_uint32_overflow",
                    "nested_test_all_types.payload.map_uint32_message["
                    "4294967296u]."
                    "bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_uint32_message {
                            key: 1,
                            value { bb: 42 }
                          }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(
                          result.GetError().NativeValue(),
                          testing::AnyOf(
                              StatusIs(absl::StatusCode::kOutOfRange,
                                       HasSubstr("unsigned integer over")),
                              StatusIs(absl::StatusCode::kInvalidArgument,
                                       HasSubstr("Invalid map key type"))));
                    },
                },
                {
                    "select_map_element_leaf",
                    "nested_test_all_types.payload.map_string_int64['key']",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { map_string_int64 { key: "key", value: 12 } }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 12);
                    },
                },
                {
                    "select_map_dot_leaf",
                    "nested_test_all_types.payload.map_string_int64.field_like_"
                    "key",
                    {{"nested_test_all_types",
                      R"pb(
                        payload {
                          map_string_int64 { key: "field_like_key", value: 12 }
                        }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 12);
                    },
                },
                {
                    "select_repeated_element_leaf",
                    "nested_test_all_types.payload.repeated_int64[1]",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { repeated_int64: 10 repeated_int64: 42 }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<IntValue>())
                          << result->DebugString();
                      EXPECT_EQ(result.GetInt().NativeValue(), 42);
                    },
                },
                {
                    "select_with_repeated_negative_index",
                    "nested_test_all_types.payload.repeated_nested_message[-1]."
                    "bb",
                    {{"nested_test_all_types",
                      R"pb(
                        payload { repeated_nested_message { bb: 42 } }
                      )pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetError().NativeValue(),
                                  StatusIs(absl::StatusCode::kInvalidArgument));
                    },
                },
                {
                    "select_with_map_struct",
                    "nested_test_all_types.payload.map_string_struct['key']['"
                    "subkey']",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             map_string_struct {
                               key: "key"
                               value {
                                 fields {
                                   key: "subkey"
                                   value { bool_value: true }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_map_list_value",
                    "nested_test_all_types.payload.map_string_list_value['key']"
                    "[0]["
                    "'subkey']",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             map_string_list_value {
                               key: "key"
                               value {
                                 values {
                                   struct_value {
                                     fields {
                                       key: "subkey"
                                       value { bool_value: true }
                                     }
                                   }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_map_value",
                    "nested_test_all_types.payload.map_string_value['key']['"
                    "subkey'"
                    "]",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             map_string_value {
                               key: "key"
                               value {
                                 struct_value {
                                   fields {
                                     key: "subkey"
                                     value { bool_value: true }
                                   }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_repeated_struct",
                    "nested_test_all_types.payload.repeated_struct[0]['subkey'"
                    "]",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             repeated_struct {
                               fields {
                                 key: "subkey"
                                 value { bool_value: true }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_repeated_list_value",
                    "nested_test_all_types.payload.repeated_list_value[0][0]['"
                    "subkey']",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             repeated_list_value {
                               values {
                                 struct_value {
                                   fields {
                                     key: "subkey"
                                     value { bool_value: true }
                                   }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_repeated_value",
                    "nested_test_all_types.payload.repeated_value[0]['subkey']",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             repeated_value {
                               struct_value {
                                 fields {
                                   key: "subkey"
                                   value { bool_value: true }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_bad_any_fallback",
                    "nested_test_all_types.payload.single_any['subkey']",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             single_any {
                               type_url: "type.googleapis.com/UnknownType"
                               value: "invalid"
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ErrorValue>())
                          << result->DebugString();
                    },
                },
                {
                    "select_struct_leaf",
                    "nested_test_all_types.payload.single_struct",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             single_struct {
                               fields {
                                 key: "key"
                                 value { bool_value: true }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<MapValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetMap().Size(),
                                  absl_testing::IsOkAndHolds(1));
                    },
                },
                {
                    "select_struct_leaf_unset",
                    "nested_test_all_types.payload.single_struct",
                    {{"nested_test_all_types", R"pb(payload {})pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<MapValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetMap().Size(),
                                  absl_testing::IsOkAndHolds(0));
                    },
                },
                {
                    "select_value_leaf",
                    "nested_test_all_types.payload.single_value",
                    {{"nested_test_all_types",
                      R"pb(payload { single_value { bool_value: true } })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_value_leaf_unset",
                    "nested_test_all_types.payload.single_value",
                    {{"nested_test_all_types", R"pb(payload {})pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      EXPECT_TRUE(result->Is<NullValue>())
                          << result->DebugString();
                    },
                },
                {
                    "select_list_value_leaf",
                    "nested_test_all_types.payload.list_value",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             list_value { values { bool_value: true } }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ListValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetList().Size(),
                                  absl_testing::IsOkAndHolds(1));
                    },
                },
                {
                    "select_list_value_leaf_unset",
                    "nested_test_all_types.payload.list_value",
                    {{"nested_test_all_types", R"pb(payload {})pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ListValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetList().Size(),
                                  absl_testing::IsOkAndHolds(0));
                    },
                },
                {
                    "has_struct_leaf_true",
                    "has(nested_test_all_types.payload.single_struct)",
                    {{"nested_test_all_types",
                      R"pb(payload { single_struct {} })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_struct_leaf_false",
                    "has(nested_test_all_types.payload.single_struct)",
                    {{"nested_test_all_types", R"pb(payload {})pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_value_leaf_true",
                    "has(nested_test_all_types.payload.single_value)",
                    {{"nested_test_all_types", R"pb(payload {
                                                      single_value {
                                                        null_value: NULL_VALUE
                                                      }
                                                    })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_value_leaf_false",
                    "has(nested_test_all_types.payload.single_value)",
                    {{"nested_test_all_types", R"pb(payload {})pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_list_value_leaf_true",
                    "has(nested_test_all_types.payload.list_value)",
                    {{"nested_test_all_types",
                      R"pb(payload { list_value {} })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_list_value_leaf_false",
                    "has(nested_test_all_types.payload.list_value)",
                    {{"nested_test_all_types", R"pb(payload {})pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_map_struct_leaf",
                    "nested_test_all_types.payload.map_string_struct['key']",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             map_string_struct {
                               key: "key"
                               value {
                                 fields {
                                   key: "subkey"
                                   value { bool_value: true }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<MapValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetMap().Size(),
                                  absl_testing::IsOkAndHolds(1));
                    },
                },
                {
                    "select_map_list_value_leaf",
                    "nested_test_all_types.payload.map_string_list_value['key'"
                    "]",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             map_string_list_value {
                               key: "key"
                               value { values { bool_value: true } }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ListValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetList().Size(),
                                  absl_testing::IsOkAndHolds(1));
                    },
                },
                {
                    "select_map_value_leaf",
                    "nested_test_all_types.payload.map_string_value['key']",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             map_string_value {
                               key: "key"
                               value { bool_value: true }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_repeated_struct_leaf",
                    "nested_test_all_types.payload.repeated_struct[0]",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             repeated_struct {
                               fields {
                                 key: "subkey"
                                 value { bool_value: true }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<MapValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetMap().Size(),
                                  absl_testing::IsOkAndHolds(1));
                    },
                },
                {
                    "select_repeated_list_value_leaf",
                    "nested_test_all_types.payload.repeated_list_value[0]",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             repeated_list_value { values { bool_value: true } }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<ListValue>())
                          << result->DebugString();
                      EXPECT_THAT(result.GetList().Size(),
                                  absl_testing::IsOkAndHolds(1));
                    },
                },
                {
                    "select_repeated_value_leaf",
                    "nested_test_all_types.payload.repeated_value[0]",
                    {{"nested_test_all_types", R"pb(payload {
                                                      repeated_value {
                                                        bool_value: true
                                                      }
                                                    })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_struct_dot",
                    "nested_test_all_types.payload.single_struct.key.subkey",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             single_struct {
                               fields {
                                 key: "key"
                                 value {
                                   struct_value {
                                     fields {
                                       key: "subkey"
                                       value { bool_value: true }
                                     }
                                   }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_with_struct_dot_true",
                    "has(nested_test_all_types.payload.single_struct.key)",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             single_struct {
                               fields {
                                 key: "key"
                                 value { bool_value: false }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_with_struct_dot_false",
                    "has(nested_test_all_types.payload.single_struct.key)",
                    {{"nested_test_all_types",
                      R"pb(payload { single_struct {} })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_with_struct_nested_dot_true",
                    "has(nested_test_all_types.payload.single_struct.key."
                    "subkey)",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             single_struct {
                               fields {
                                 key: "key"
                                 value {
                                   struct_value {
                                     fields {
                                       key: "subkey"
                                       value { bool_value: false }
                                     }
                                   }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_with_struct_nested_dot_false",
                    "has(nested_test_all_types.payload.single_struct.key."
                    "subkey)",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             single_struct {
                               fields {
                                 key: "key"
                                 value { struct_value {} }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_value_dot",
                    "nested_test_all_types.payload.single_value.key.subkey",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             single_value {
                               struct_value {
                                 fields {
                                   key: "key"
                                   value {
                                     struct_value {
                                       fields {
                                         key: "subkey"
                                         value { bool_value: true }
                                       }
                                     }
                                   }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_with_value_dot_true",
                    "has(nested_test_all_types.payload.single_value.key)",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             single_value {
                               struct_value {
                                 fields {
                                   key: "key"
                                   value { bool_value: false }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
                {
                    "has_with_value_dot_false",
                    "has(nested_test_all_types.payload.single_value.key)",
                    {{"nested_test_all_types",
                      R"pb(payload { single_value { struct_value {} } })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_FALSE(result.GetBool().NativeValue());
                    },
                },
                {
                    "select_with_list_value_dot",
                    "nested_test_all_types.payload.list_value[0].subkey",
                    {{"nested_test_all_types",
                      R"pb(payload {
                             list_value {
                               values {
                                 struct_value {
                                   fields {
                                     key: "subkey"
                                     value { bool_value: true }
                                   }
                                 }
                               }
                             }
                           })pb"}},
                    nullptr,
                    [](const absl::StatusOr<Value>& got) {
                      ASSERT_OK_AND_ASSIGN(Value result, got);
                      ASSERT_TRUE(result->Is<BoolValue>())
                          << result->DebugString();
                      EXPECT_TRUE(result.GetBool().NativeValue());
                    },
                },
            }),
        testing::Bool()),
    [](const testing::TestParamInfo<
        SelectOptimizationProgramOptimizerTest::ParamType>& info) {
      return absl::StrCat(std::get<0>(info.param).case_name, "_",
                          std::get<1>(info.param) ? "cached" : "uncached");
    });

// Tests covering unexpected / malformed ASTs.
//
// These cases shouldn't be possible under normal usage, but are possible if
// there's a bug in the optimizer implementation or if a hand-rolled AST is
// used.
class SelectOptimizationUnexpectedAstTest : public SelectOptimizationTest {
 public:
  SelectOptimizationUnexpectedAstTest()
      : SelectOptimizationTest(), next_id_(1) {}

  Expr NextExpr() {
    Expr result;
    result.set_id(next_id_++);
    return result;
  }

  cel::ListExprElement NextListExprElement() {
    cel::ListExprElement element;
    element.set_expr(NextExpr());
    return element;
  }

  Expr NextInt(int64_t value) {
    Expr result = NextExpr();
    result.mutable_const_expr().set_int_value(value);
    return result;
  }

  Expr NextString(absl::string_view value) {
    Expr result = NextExpr();
    result.mutable_const_expr().set_string_value(value);
    return result;
  }

  template <typename... Exprs>
  Expr NextList(Exprs... elements) {
    Expr result = NextExpr();
    (result.mutable_list_expr().add_elements().set_expr(std::move(elements)),
     ...);
    return result;
  }

  Expr NextUint(uint64_t value) {
    Expr result = NextExpr();
    result.mutable_const_expr().set_uint64_value(value);
    return result;
  }

  Expr NextBool(bool value) {
    Expr result = NextExpr();
    result.mutable_const_expr().set_bool_value(value);
    return result;
  }

  // Plans `fn(ident, args...)` with only the select program optimizer.
  template <typename... Exprs>
  absl::Status PlanSelectCall(absl::string_view fn, Exprs... args) {
    auto ast = std::make_unique<Ast>(NextExpr(), SourceInfo());
    auto& call = ast->mutable_root_expr().mutable_call_expr();
    call.set_function(fn);
    call.add_args().mutable_ident_expr().set_name("ident");
    (call.mutable_args().push_back(std::move(args)), ...);
    FlatExprBuilder builder(env_, runtime_options_);
    builder.AddProgramOptimizer(CreateSelectOptimizationProgramOptimizer());
    return builder.CreateExpressionImpl(std::move(ast), nullptr).status();
  }

  // Helper for testing malformed / type mismatched optimized select chains.
  absl::StatusOr<Value> EvalTypedSelectCall(absl::string_view fn,
                                            Expr select_list,
                                            const NestedTestAllTypes& msg) {
    auto ast = std::make_unique<Ast>(NextExpr(), SourceInfo());
    CallExpr& call = ast->mutable_root_expr().mutable_call_expr();
    call.set_function(fn);
    Expr ident = NextExpr();
    int64_t ident_id = ident.id();
    ident.mutable_ident_expr().set_name("ident");
    call.mutable_args().push_back(std::move(ident));
    call.mutable_args().push_back(std::move(select_list));
    ast->mutable_type_map()[ident_id] = TypeSpec(
        MessageTypeSpec("cel.expr.conformance.proto2.NestedTestAllTypes"));

    SelectOptimizationOptions select_options;
    select_options.enable_field_descriptor_caching = true;
    FlatExprBuilder builder(env_, runtime_options_);
    builder.AddProgramOptimizer(
        CreateSelectOptimizationProgramOptimizer(select_options));
    CEL_ASSIGN_OR_RETURN(FlatExpression plan,
                         builder.CreateExpressionImpl(std::move(ast), nullptr));

    cel::Activation act;
    google::protobuf::Message* var =
        runtime_internal::MakeTestingEnvDynamicProto(msg, &arena_);
    act.InsertOrAssignValue("ident", cel::ParsedMessageValue(var, &arena_));
    google::api::expr::runtime::FlatExpressionEvaluatorState state =
        plan.MakeEvaluatorState(env_->descriptor_pool.get(),
                                env_->MutableMessageFactory(), &arena_);
    return plan.EvaluateWithCallback(
        act, /*embedder_context=*/nullptr,
        google::api::expr::runtime::EvaluationListener(), state);
  }

 protected:
  int64_t next_id_;
};

TEST_F(SelectOptimizationUnexpectedAstTest, WrongArgumentCount) {
  std::unique_ptr<Ast> ast = std::make_unique<Ast>(NextExpr(), SourceInfo());

  ast->mutable_root_expr().mutable_call_expr().set_function(kCelAttribute);
  ast->mutable_root_expr()
      .mutable_call_expr()
      .mutable_args()
      .emplace_back(NextExpr())
      .mutable_ident_expr()
      .set_name("ident");

  FlatExprBuilder builder(env_, runtime_options_);

  builder.AddProgramOptimizer(CreateSelectOptimizationProgramOptimizer());

  EXPECT_THAT(builder.CreateExpressionImpl(std::move(ast), nullptr),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST_F(SelectOptimizationUnexpectedAstTest, EmptySelectPath) {
  std::unique_ptr<Ast> ast = std::make_unique<Ast>(NextExpr(), SourceInfo());

  ast->mutable_root_expr().mutable_call_expr().set_function(kCelAttribute);
  ast->mutable_root_expr()
      .mutable_call_expr()
      .mutable_args()
      .emplace_back(NextExpr())
      .mutable_ident_expr()
      .set_name("ident");
  ast->mutable_root_expr()
      .mutable_call_expr()
      .mutable_args()
      .emplace_back(NextExpr())
      .mutable_list_expr();

  FlatExprBuilder builder(env_, runtime_options_);

  builder.AddProgramOptimizer(CreateSelectOptimizationProgramOptimizer());

  EXPECT_THAT(builder.CreateExpressionImpl(std::move(ast), nullptr),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST_F(SelectOptimizationUnexpectedAstTest, MalformedSelectPathNotPair) {
  std::unique_ptr<Ast> ast = std::make_unique<Ast>(NextExpr(), SourceInfo());

  ast->mutable_root_expr().mutable_call_expr().set_function(kCelAttribute);
  ast->mutable_root_expr()
      .mutable_call_expr()
      .mutable_args()
      .emplace_back(NextExpr())
      .mutable_ident_expr()
      .set_name("ident");
  auto& select_step_list = ast->mutable_root_expr()
                               .mutable_call_expr()
                               .mutable_args()
                               .emplace_back(NextExpr())
                               .mutable_list_expr();

  auto& select_step_element = select_step_list.mutable_elements()
                                  .emplace_back(NextListExprElement())
                                  .mutable_expr()
                                  .mutable_list_expr();

  select_step_element.mutable_elements()
      .emplace_back(NextListExprElement())
      .mutable_expr()
      .mutable_const_expr()
      .set_string_value("field");

  FlatExprBuilder builder(env_, runtime_options_);

  builder.AddProgramOptimizer(CreateSelectOptimizationProgramOptimizer());

  EXPECT_THAT(builder.CreateExpressionImpl(std::move(ast), nullptr),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST_F(SelectOptimizationUnexpectedAstTest, MalformedSelectPathWrongPairTypes) {
  std::unique_ptr<Ast> ast = std::make_unique<Ast>(NextExpr(), SourceInfo());

  ast->mutable_root_expr().mutable_call_expr().set_function(kCelAttribute);
  ast->mutable_root_expr()
      .mutable_call_expr()
      .mutable_args()
      .emplace_back(NextExpr())
      .mutable_ident_expr()
      .set_name("ident");
  auto& select_step_list = ast->mutable_root_expr()
                               .mutable_call_expr()
                               .mutable_args()
                               .emplace_back(NextExpr())
                               .mutable_list_expr();

  auto& select_step_element = select_step_list.mutable_elements()
                                  .emplace_back(NextListExprElement())
                                  .mutable_expr()
                                  .mutable_list_expr();

  select_step_element.mutable_elements()
      .emplace_back(NextListExprElement())
      .mutable_expr()
      .mutable_const_expr()
      .set_string_value("field");

  select_step_element.mutable_elements()
      .emplace_back(NextListExprElement())
      .mutable_expr()
      .mutable_const_expr()
      .set_int64_value(1);

  FlatExprBuilder builder(env_, runtime_options_);

  builder.AddProgramOptimizer(CreateSelectOptimizationProgramOptimizer());

  EXPECT_THAT(builder.CreateExpressionImpl(std::move(ast), nullptr),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST_F(SelectOptimizationUnexpectedAstTest,
       MalformedSelectPathUnsupportedConstant) {
  std::unique_ptr<Ast> ast = std::make_unique<Ast>(NextExpr(), SourceInfo());

  ast->mutable_root_expr().mutable_call_expr().set_function(kCelAttribute);
  ast->mutable_root_expr()
      .mutable_call_expr()
      .mutable_args()
      .emplace_back(NextExpr())
      .mutable_ident_expr()
      .set_name("ident");
  auto& select_step_list = ast->mutable_root_expr()
                               .mutable_call_expr()
                               .mutable_args()
                               .emplace_back(NextExpr())
                               .mutable_list_expr();

  auto& select_step_element = select_step_list.mutable_elements()
                                  .emplace_back(NextListExprElement())
                                  .mutable_expr();

  select_step_element.mutable_const_expr().set_bytes_value("bytes_key");

  FlatExprBuilder builder(env_, runtime_options_);

  builder.AddProgramOptimizer(CreateSelectOptimizationProgramOptimizer());

  EXPECT_THAT(builder.CreateExpressionImpl(std::move(ast), nullptr),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST_F(SelectOptimizationUnexpectedAstTest, TypedTupleAttributeAccepted) {
  using FieldDescriptor = google::protobuf::FieldDescriptor;
  // [field_num, field_name, type_code] hops, a map leaf
  // [field_num, field_name, -1, [key_type, value_type]], and a 3rd argument
  // that only binds the result type.
  EXPECT_THAT(
      PlanSelectCall(
          kCelAttribute,
          NextList(NextList(NextInt(1), NextString("field"),
                            NextInt(FieldDescriptor::TYPE_MESSAGE)),
                   NextList(NextInt(2), NextString("map_field"), NextInt(-1),
                            NextList(NextInt(FieldDescriptor::TYPE_STRING),
                                     NextInt(FieldDescriptor::TYPE_INT32)))),
          NextInt(0)),
      IsOk());
}

TEST_F(SelectOptimizationUnexpectedAstTest, TooManyArguments) {
  EXPECT_THAT(
      PlanSelectCall(kCelHasField,
                     NextList(NextList(NextInt(1), NextString("field"))),
                     NextInt(0)),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Invalid cel.attribute call")));
  EXPECT_THAT(
      PlanSelectCall(kCelAttribute,
                     NextList(NextList(NextInt(1), NextString("field"))),
                     NextInt(0), NextInt(0)),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Invalid cel.attribute call")));
}

TEST_F(SelectOptimizationUnexpectedAstTest,
       MalformedSelectPathTooManyElements) {
  EXPECT_THAT(
      PlanSelectCall(kCelAttribute,
                     NextList(NextList(NextInt(1), NextString("field"),
                                       NextInt(5), NextInt(0), NextInt(0)))),
      StatusIs(absl::StatusCode::kInvalidArgument,
               HasSubstr("Invalid cel.attribute select list")));
}

TEST_F(SelectOptimizationUnexpectedAstTest, CachedFieldDescriptorMapKeyErrors) {
  NestedTestAllTypes msg;

  // map<bool, bool> (field 63) with int key
  {
    ASSERT_OK_AND_ASSIGN(
        Value result,
        EvalTypedSelectCall(
            kCelAttribute,
            NextList(NextList(NextInt(2), NextString("payload")),
                     NextList(NextInt(63), NextString("map_bool_bool")),
                     NextInt(1)),
            msg));
    ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
    EXPECT_THAT(result.GetError().NativeValue(),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("Invalid map key type")));
  }

  // map<int32, int32> (field 77) with string key
  {
    ASSERT_OK_AND_ASSIGN(
        Value result,
        EvalTypedSelectCall(
            kCelAttribute,
            NextList(NextList(NextInt(2), NextString("payload")),
                     NextList(NextInt(77), NextString("map_int32_int32")),
                     NextString("bad_key")),
            msg));
    ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
    EXPECT_THAT(result.GetError().NativeValue(),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("Invalid map key type")));
  }

  // map<int64, int64> (field 89) with bool key
  {
    ASSERT_OK_AND_ASSIGN(
        Value result,
        EvalTypedSelectCall(
            kCelAttribute,
            NextList(NextList(NextInt(2), NextString("payload")),
                     NextList(NextInt(89), NextString("map_int64_int64")),
                     NextBool(true)),
            msg));
    ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
    EXPECT_THAT(result.GetError().NativeValue(),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("Invalid map key type")));
  }

  // map<uint32, uint32> (field 201) with int key
  {
    ASSERT_OK_AND_ASSIGN(
        Value result,
        EvalTypedSelectCall(
            kCelAttribute,
            NextList(NextList(NextInt(2), NextString("payload")),
                     NextList(NextInt(201), NextString("map_uint32_uint32")),
                     NextInt(1)),
            msg));
    ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
    EXPECT_THAT(result.GetError().NativeValue(),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("Invalid map key type")));
  }

  // map<uint64, uint64> (field 213) with int key
  {
    ASSERT_OK_AND_ASSIGN(
        Value result,
        EvalTypedSelectCall(
            kCelAttribute,
            NextList(NextList(NextInt(2), NextString("payload")),
                     NextList(NextInt(213), NextString("map_uint64_uint64")),
                     NextInt(1)),
            msg));
    ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
    EXPECT_THAT(result.GetError().NativeValue(),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("Invalid map key type")));
  }

  // map<string, string> (field 61) with int key
  {
    ASSERT_OK_AND_ASSIGN(
        Value result,
        EvalTypedSelectCall(
            kCelAttribute,
            NextList(NextList(NextInt(2), NextString("payload")),
                     NextList(NextInt(61), NextString("map_string_string")),
                     NextInt(1)),
            msg));
    ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
    EXPECT_THAT(result.GetError().NativeValue(),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("Invalid map key type")));
  }
}

TEST_F(SelectOptimizationUnexpectedAstTest,
       CachedFieldDescriptorMapPresenceErrors) {
  NestedTestAllTypes msg;

  // has(ident.payload.map_int64_int64[1]) -> non-string qualifier for has()
  {
    ASSERT_OK_AND_ASSIGN(
        Value result,
        EvalTypedSelectCall(
            kCelHasField,
            NextList(NextList(NextInt(2), NextString("payload")),
                     NextList(NextInt(89), NextString("map_int64_int64")),
                     NextInt(1)),
            msg));
    ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
    EXPECT_THAT(result.GetError().NativeValue(),
                StatusIs(absl::StatusCode::kUnknown,
                         HasSubstr("No matching overloads found : has")));
  }

  // has(ident.payload.map_int64_int64.key) -> string qualifier on int64 map
  {
    ASSERT_OK_AND_ASSIGN(
        Value result,
        EvalTypedSelectCall(
            kCelHasField,
            NextList(NextList(NextInt(2), NextString("payload")),
                     NextList(NextInt(89), NextString("map_int64_int64")),
                     NextString("key")),
            msg));
    ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
    EXPECT_THAT(result.GetError().NativeValue(),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("Invalid map key type")));
  }
}

TEST_F(SelectOptimizationUnexpectedAstTest, CachedFieldDescriptorListErrors) {
  NestedTestAllTypes msg;

  // has(ident.payload.repeated_int32[0]) -> presence test on list element
  {
    ASSERT_OK_AND_ASSIGN(
        Value result,
        EvalTypedSelectCall(
            kCelHasField,
            NextList(NextList(NextInt(2), NextString("payload")),
                     NextList(NextInt(31), NextString("repeated_int32")),
                     NextInt(0)),
            msg));
    ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
    EXPECT_THAT(result.GetError().NativeValue(),
                StatusIs(absl::StatusCode::kUnknown,
                         HasSubstr("No matching overloads found : has")));
  }

  // ident.payload.repeated_int32['bad_index'] -> non-int64 list index
  {
    ASSERT_OK_AND_ASSIGN(
        Value result,
        EvalTypedSelectCall(
            kCelAttribute,
            NextList(NextList(NextInt(2), NextString("payload")),
                     NextList(NextInt(31), NextString("repeated_int32")),
                     NextString("bad_index")),
            msg));
    ASSERT_TRUE(result->Is<ErrorValue>()) << result->DebugString();
    EXPECT_THAT(result.GetError().NativeValue(),
                StatusIs(absl::StatusCode::kUnknown,
                         HasSubstr("No matching overloads found : _[_]")));
  }
}

// Tests for overlay pool with cross-pool extensions.
// We specifically recommend against doing this, but some clients do it.
// Behavior is not totally consistent with normal select implementation so
// this test is just confirming we don't crash or return garbage.
TEST_F(SelectOptimizationTest,
       CachedFieldDescriptorCrossPoolExtensionFallback) {
  auto overlay_pool = std::make_shared<google::protobuf::DescriptorPool>(
      google::protobuf::DescriptorPool::generated_pool());
  ASSERT_NE(
      overlay_pool->BuildFile(test::GetTestExternalExtensionsFileDescriptor()),
      nullptr);

  CompilerOptions compiler_options;
  compiler_options.parser_options.enable_quoted_identifiers = true;
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::CompilerBuilder> compiler_builder,
                       cel::NewCompilerBuilder(overlay_pool, compiler_options));
  ASSERT_THAT(compiler_builder->AddLibrary(cel::StandardCompilerLibrary()),
              IsOk());
  const google::protobuf::Descriptor* desc = overlay_pool->FindMessageTypeByName(
      "cel.expr.conformance.proto2.NestedTestAllTypes");
  ASSERT_NE(desc, nullptr);
  ASSERT_THAT(compiler_builder->GetCheckerBuilder().AddVariable(
                  MakeVariableDecl("ident", MessageType(desc))),
              IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Compiler> compiler,
                       compiler_builder->Build());
  ASSERT_OK_AND_ASSIGN(
      cel::ValidationResult validation,
      compiler->Compile(
          "ident.payload.`cel.cpp.testutil.test_external_extensions_message`."
          "int64_field"));
  ASSERT_TRUE(validation.IsValid()) << validation.FormatError();
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Ast> ast, validation.ReleaseAst());

  ASSERT_OK_AND_ASSIGN(
      cel::RuntimeBuilder runtime_builder,
      cel::CreateStandardRuntimeBuilder(overlay_pool, runtime_options_));
  SelectOptimizationOptions select_options;
  select_options.enable_field_descriptor_caching = true;
  ASSERT_THAT(EnableSelectOptimization(runtime_builder, select_options),
              IsOk());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<const cel::Runtime> runtime,
                       std::move(runtime_builder).Build());
  ASSERT_OK_AND_ASSIGN(std::unique_ptr<cel::Program> program,
                       runtime->CreateProgram(std::move(ast)));

  const google::protobuf::FieldDescriptor* payload_field =
      desc->FindFieldByName("payload");
  ASSERT_NE(payload_field, nullptr);
  const google::protobuf::FieldDescriptor* ext_field = overlay_pool->FindExtensionByName(
      "cel.cpp.testutil.test_external_extensions_message");
  ASSERT_NE(ext_field, nullptr);
  const google::protobuf::FieldDescriptor* int64_field =
      ext_field->message_type()->FindFieldByName("int64_field");
  ASSERT_NE(int64_field, nullptr);

  google::protobuf::DynamicMessageFactory overlay_factory(overlay_pool.get());
  google::protobuf::Message* msg = overlay_factory.GetPrototype(desc)->New(&arena_);
  google::protobuf::Message* payload = msg->GetReflection()->MutableMessage(
      msg, payload_field, &overlay_factory);
  google::protobuf::Message* ext_msg = payload->GetReflection()->MutableMessage(
      payload, ext_field, &overlay_factory);
  ext_msg->GetReflection()->SetInt64(ext_msg, int64_field, 99);

  // This works for the SelectOptimization, but not normal field access. Here,
  // we are able to resolve the extension using the message reflection extension
  // table (by number) without having to look up against the descriptor pool
  // directly.
  cel::Activation act;
  act.InsertOrAssignValue("ident", cel::ParsedMessageValue(msg, &arena_));
  cel::EvaluateOptions eval_options;
  eval_options.message_factory = &overlay_factory;
  ASSERT_OK_AND_ASSIGN(Value result,
                       program->Evaluate(&arena_, act, eval_options));
  ASSERT_TRUE(result->Is<IntValue>()) << result->DebugString();
  EXPECT_EQ(result.GetInt().NativeValue(), 99);

  // Also test when the extension message is unset, where Reflection::GetMessage
  // has to construct the default message instance.
  google::protobuf::Message* unset_msg = overlay_factory.GetPrototype(desc)->New(&arena_);
  act.InsertOrAssignValue("ident", cel::ParsedMessageValue(unset_msg, &arena_));
  ASSERT_OK_AND_ASSIGN(Value unset_result,
                       program->Evaluate(&arena_, act, eval_options));
  ASSERT_TRUE(unset_result->Is<IntValue>()) << unset_result->DebugString();
  EXPECT_EQ(unset_result.GetInt().NativeValue(), 0);

  // Also test when `payload` comes from a different MessageFactory (the
  // generated factory) while `runtime` uses its default DynamicMessageFactory.
  NestedTestAllTypes* empty_generated =
      NestedTestAllTypes::default_instance().New(&arena_);
  act.InsertOrAssignValue("ident",
                          cel::ParsedMessageValue(empty_generated, &arena_));
  ASSERT_OK_AND_ASSIGN(Value underlay_result, program->Evaluate(&arena_, act));
  EXPECT_TRUE(underlay_result->Is<ErrorValue>())
      << underlay_result->DebugString();
}

}  // namespace
}  // namespace cel::extensions
