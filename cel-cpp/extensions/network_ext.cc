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

#include "cel-cpp/extensions/network_ext.h"

#include <cstdint>
#include <string>
#include <utility>

#include "absl/base/attributes.h"
#include "absl/base/no_destructor.h"
#include "absl/base/nullability.h"
#include "absl/log/absl_check.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "cel-cpp/checker/internal/builtins_arena.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/common/constant.h"
#include "cel-cpp/common/decl.h"
#include "cel-cpp/common/expr.h"
#include "cel-cpp/common/native_type.h"
#include "cel-cpp/common/navigable_ast.h"
#include "cel-cpp/common/standard_definitions.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/typeinfo.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/internal/network_addr.h"
#include "cel-cpp/internal/status_macros.h"
#include "cel-cpp/runtime/function.h"
#include "cel-cpp/runtime/function_adapter.h"
#include "cel-cpp/runtime/function_registry.h"
#include "cel-cpp/runtime/internal/errors.h"
#include "cel-cpp/runtime/runtime_builder.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "cel-cpp/runtime/type_registry.h"
#include "cel-cpp/validator/validator.h"
#include "google/protobuf/arena.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/message.h"

namespace cel::extensions {
namespace {

using ::cel::checker_internal::BuiltinsArena;

constexpr absl::string_view kNetworkExtensionName = "cel.lib.ext.network";
constexpr absl::string_view kNetworkValidatorId = "cel.validator.network";
constexpr absl::string_view kNetIpTypeName = "net.IP";
constexpr absl::string_view kNetCidrTypeName = "net.CIDR";

const Type& NetIpTypeType() {
  static const absl::NoDestructor<Type> kInstance(
      TypeType(BuiltinsArena(), NetIpType()));
  return *kInstance;
}

const Type& NetCidrTypeType() {
  static const absl::NoDestructor<Type> kInstance(
      TypeType(BuiltinsArena(), NetCidrType()));
  return *kInstance;
}

template <typename... Overloads>
absl::Status AddFunctionDecl(TypeCheckerBuilder& builder,
                             absl::string_view name, Overloads&&... overloads) {
  CEL_ASSIGN_OR_RETURN(FunctionDecl decl,
                       MakeFunctionDecl(std::string(name),
                                        std::forward<Overloads>(overloads)...));
  return builder.AddFunction(std::move(decl));
}

absl::Status RegisterNetworkCheckerDecls(TypeCheckerBuilder& builder) {
  CEL_RETURN_IF_ERROR(
      builder.AddVariable(MakeVariableDecl(kNetIpTypeName, NetIpTypeType())));
  CEL_RETURN_IF_ERROR(builder.AddVariable(
      MakeVariableDecl(kNetCidrTypeName, NetCidrTypeType())));

  CEL_ASSIGN_OR_RETURN(
      FunctionDecl string_decl,
      MakeFunctionDecl(
          std::string(StandardFunctions::kString),
          MakeOverloadDecl("ip_to_string", StringType(), NetIpType()),
          MakeOverloadDecl("cidr_to_string", StringType(), NetCidrType())));
  CEL_RETURN_IF_ERROR(builder.MergeFunction(std::move(string_decl)));

  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "cidr",
      MakeOverloadDecl("string_to_cidr", NetCidrType(), StringType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "containsCIDR",
      MakeMemberOverloadDecl("cidr_contains_cidr", BoolType(), NetCidrType(),
                             NetCidrType()),
      MakeMemberOverloadDecl("cidr_contains_cidr_string", BoolType(),
                             NetCidrType(), StringType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "containsIP",
      MakeMemberOverloadDecl("cidr_contains_ip_ip", BoolType(), NetCidrType(),
                             NetIpType()),
      MakeMemberOverloadDecl("cidr_contains_ip_string", BoolType(),
                             NetCidrType(), StringType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "family",
      MakeMemberOverloadDecl("ip_family", IntType(), NetIpType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "ip",
      MakeOverloadDecl("string_to_ip", NetIpType(), StringType()),
      MakeMemberOverloadDecl("cidr_ip", NetIpType(), NetCidrType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "ip.isCanonical",
      MakeOverloadDecl("ip_is_canonical", BoolType(), StringType())));
  CEL_RETURN_IF_ERROR(
      AddFunctionDecl(builder, "isCIDR",
                      MakeOverloadDecl("is_cidr", BoolType(), StringType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "isGlobalUnicast",
      MakeMemberOverloadDecl("ip_is_global_unicast", BoolType(), NetIpType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "isIP", MakeOverloadDecl("is_ip", BoolType(), StringType())));
  CEL_RETURN_IF_ERROR(
      AddFunctionDecl(builder, "isLinkLocalMulticast",
                      MakeMemberOverloadDecl("ip_is_link_local_multicast",
                                             BoolType(), NetIpType())));
  CEL_RETURN_IF_ERROR(
      AddFunctionDecl(builder, "isLinkLocalUnicast",
                      MakeMemberOverloadDecl("ip_is_link_local_unicast",
                                             BoolType(), NetIpType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "isLoopback",
      MakeMemberOverloadDecl("ip_is_loopback", BoolType(), NetIpType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "isMask",
      MakeMemberOverloadDecl("cidr_is_mask", BoolType(), NetCidrType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "isUnspecified",
      MakeMemberOverloadDecl("ip_is_unspecified", BoolType(), NetIpType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "masked",
      MakeMemberOverloadDecl("cidr_masked", NetCidrType(), NetCidrType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "prefixLength",
      MakeMemberOverloadDecl("cidr_prefix_length", IntType(), NetCidrType())));

  return absl::OkStatus();
}

bool ValidateNetworkLiterals(ValidationContext& context) {
  bool valid = true;
  for (const NavigableAstNode& node :
       context.navigable_ast().Root().DescendantsPostorder()) {
    if (node.node_kind() != NodeKind::kCall) {
      continue;
    }
    const CallExpr& call_expr = node.expr()->call_expr();
    if (call_expr.has_target() || call_expr.args().size() != 1) {
      continue;
    }
    const Expr& arg_expr = call_expr.args()[0];
    if (!arg_expr.has_const_expr() ||
        !arg_expr.const_expr().has_string_value()) {
      continue;
    }
    absl::string_view literal = arg_expr.const_expr().string_value();
    if (call_expr.function() == "ip") {
      if (absl::Status status = internal::ParseIp(literal).status();
          !status.ok()) {
        context.ReportErrorAt(
            arg_expr.id(),
            absl::StrCat("invalid ip argument: ", status.message()));
        valid = false;
      }
    } else if (call_expr.function() == "cidr") {
      if (absl::Status status = internal::ParseCidr(literal).status();
          !status.ok()) {
        context.ReportErrorAt(
            arg_expr.id(),
            absl::StrCat("invalid cidr argument: ", status.message()));
        valid = false;
      }
    }
  }
  return valid;
}

struct IpOpaqueTraits {
  using Rep = internal::IpAddr;
  static absl::string_view TypeName() { return kNetIpTypeName; }
  static OpaqueType RuntimeType() { return NetIpType(); }
};

struct CidrOpaqueTraits {
  using Rep = internal::CidrPrefix;
  static absl::string_view TypeName() { return kNetCidrTypeName; }
  static OpaqueType RuntimeType() { return NetCidrType(); }
};

template <typename Traits>
class NetworkOpaqueValue final : public OpaqueValueInterface {
 public:
  using Rep = typename Traits::Rep;

  explicit NetworkOpaqueValue(const Rep& rep) : rep_(rep) {}

  static const Rep* absl_nullable Unwrap(const OpaqueValue& val) {
    if (val.GetTypeId() != cel::TypeId<NetworkOpaqueValue<Traits>>() ||
        val.interface() == nullptr) {
      return nullptr;
    }
    const auto* self =
        static_cast<const NetworkOpaqueValue<Traits>*>(val.interface());
    return &self->rep_;
  }

  static OpaqueValue Make(const Rep& rep, google::protobuf::Arena* absl_nonnull arena) {
    return OpaqueValue(
        google::protobuf::Arena::Create<NetworkOpaqueValue<Traits>>(arena, rep), arena);
  }

 private:
  std::string DebugString() const override { return rep_.ToCanonicalString(); }

  absl::string_view GetTypeName() const override { return Traits::TypeName(); }

  OpaqueType GetRuntimeType() const override { return Traits::RuntimeType(); }

  absl::Status Equal(
      const OpaqueValue& other,
      const google::protobuf::DescriptorPool* absl_nonnull /*descriptor_pool*/,
      google::protobuf::MessageFactory* absl_nonnull /*message_factory*/,
      google::protobuf::Arena* absl_nonnull /*arena*/,
      Value* absl_nonnull result) const override {
    const Rep* other_rep = Unwrap(other);
    *result = BoolValue(other_rep != nullptr && rep_ == *other_rep);
    return absl::OkStatus();
  }

  OpaqueValue Clone(google::protobuf::Arena* absl_nonnull arena) const override {
    return Make(rep_, arena);
  }

  NativeTypeId GetNativeTypeId() const override {
    return cel::TypeId<NetworkOpaqueValue<Traits>>();
  }

  Rep rep_;
};

using IpOpaqueValue = NetworkOpaqueValue<IpOpaqueTraits>;
using CidrOpaqueValue = NetworkOpaqueValue<CidrOpaqueTraits>;

Value NoMatchingOverload(absl::string_view fn,
                         google::protobuf::Arena* absl_nonnull arena) {
  return ErrorValue::From(runtime_internal::CreateNoMatchingOverloadError(fn),
                          arena);
}

template <typename Traits, typename Fn>
absl::Status RegisterOpaqueUnaryMember(FunctionRegistry& registry,
                                       absl::string_view fn_name, Fn fn) {
  return UnaryFunctionAdapter<Value, const OpaqueValue&>::
      RegisterMemberOverload(
          fn_name,
          [fn_name = std::string(fn_name), fn = std::move(fn)](
              const OpaqueValue& val,
              const Function::InvokeContext& context) -> Value {
            const auto* rep = NetworkOpaqueValue<Traits>::Unwrap(val);
            if (rep == nullptr) {
              return NoMatchingOverload(fn_name, context.arena());
            }
            return fn(*rep, context.arena());
          },
          registry);
}

absl::StatusOr<internal::IpAddr> ParseIpValue(const StringValue& raw) {
  std::string scratch;
  return internal::ParseIp(raw.ToStringView(&scratch));
}

absl::StatusOr<internal::CidrPrefix> ParseCidrValue(const StringValue& raw) {
  std::string scratch;
  return internal::ParseCidr(raw.ToStringView(&scratch));
}

Value IpFromString(const StringValue& raw,
                   const Function::InvokeContext& context) {
  CEL_ASSIGN_OR_RETURN(internal::IpAddr ip, ParseIpValue(raw),
                       _.With(ErrorValueReturn(context.arena())));
  return IpOpaqueValue::Make(ip, context.arena());
}

Value CidrFromString(const StringValue& raw,
                     const Function::InvokeContext& context) {
  CEL_ASSIGN_OR_RETURN(internal::CidrPrefix cidr, ParseCidrValue(raw),
                       _.With(ErrorValueReturn(context.arena())));
  return CidrOpaqueValue::Make(cidr, context.arena());
}

// TODO(b/587502954): Dispatch opaque overloads by overload ID.
Value StringFromOpaque(const OpaqueValue& val,
                       const Function::InvokeContext& context) {
  if (const internal::IpAddr* ip = IpOpaqueValue::Unwrap(val); ip != nullptr) {
    return StringValue::From(ip->ToCanonicalString(), context.arena());
  }
  if (const internal::CidrPrefix* cidr = CidrOpaqueValue::Unwrap(val);
      cidr != nullptr) {
    return StringValue::From(cidr->ToCanonicalString(), context.arena());
  }
  return NoMatchingOverload(StandardFunctions::kString, context.arena());
}

Value CidrContainsIp(const OpaqueValue& cidr_val, const OpaqueValue& ip_val,
                     const Function::InvokeContext& context) {
  const internal::CidrPrefix* cidr = CidrOpaqueValue::Unwrap(cidr_val);
  const internal::IpAddr* ip = IpOpaqueValue::Unwrap(ip_val);
  if (cidr == nullptr || ip == nullptr) {
    return NoMatchingOverload("containsIP", context.arena());
  }
  return BoolValue(cidr->ContainsIp(*ip));
}

Value CidrContainsIpString(const OpaqueValue& cidr_val,
                           const StringValue& ip_str,
                           const Function::InvokeContext& context) {
  const internal::CidrPrefix* cidr = CidrOpaqueValue::Unwrap(cidr_val);
  if (cidr == nullptr) {
    return NoMatchingOverload("containsIP", context.arena());
  }
  CEL_ASSIGN_OR_RETURN(internal::IpAddr ip, ParseIpValue(ip_str),
                       _.With(ErrorValueReturn(context.arena())));
  return BoolValue(cidr->ContainsIp(ip));
}

Value CidrContainsCidr(const OpaqueValue& parent_val,
                       const OpaqueValue& child_val,
                       const Function::InvokeContext& context) {
  const internal::CidrPrefix* parent = CidrOpaqueValue::Unwrap(parent_val);
  const internal::CidrPrefix* child = CidrOpaqueValue::Unwrap(child_val);
  if (parent == nullptr || child == nullptr) {
    return NoMatchingOverload("containsCIDR", context.arena());
  }
  return BoolValue(parent->ContainsCidr(*child));
}

Value CidrContainsCidrString(const OpaqueValue& parent_val,
                             const StringValue& child_str,
                             const Function::InvokeContext& context) {
  const internal::CidrPrefix* parent = CidrOpaqueValue::Unwrap(parent_val);
  if (parent == nullptr) {
    return NoMatchingOverload("containsCIDR", context.arena());
  }
  CEL_ASSIGN_OR_RETURN(internal::CidrPrefix child, ParseCidrValue(child_str),
                       _.With(ErrorValueReturn(context.arena())));
  return BoolValue(parent->ContainsCidr(child));
}

bool IsIpString(const StringValue& raw) { return ParseIpValue(raw).ok(); }

bool IsCidrString(const StringValue& raw) { return ParseCidrValue(raw).ok(); }

Value IpIsCanonicalString(const StringValue& raw,
                          const Function::InvokeContext& context) {
  std::string scratch;
  absl::string_view raw_view = raw.ToStringView(&scratch);
  CEL_ASSIGN_OR_RETURN(internal::IpAddr ip, internal::ParseIp(raw_view),
                       _.With(ErrorValueReturn(context.arena())));
  return BoolValue(ip.ToCanonicalString() == raw_view);
}

absl::Status RegisterStringNetworkFunctions(FunctionRegistry& registry) {
  CEL_RETURN_IF_ERROR(
      (UnaryFunctionAdapter<bool, const StringValue&>::RegisterGlobalOverload(
          "isIP", &IsIpString, registry)));
  CEL_RETURN_IF_ERROR(
      (UnaryFunctionAdapter<bool, const StringValue&>::RegisterGlobalOverload(
          "isCIDR", &IsCidrString, registry)));
  CEL_RETURN_IF_ERROR(
      (UnaryFunctionAdapter<Value, const StringValue&>::RegisterGlobalOverload(
          "ip.isCanonical", &IpIsCanonicalString, registry)));
  return absl::OkStatus();
}

}  // namespace

OpaqueType NetIpType() {
  static const absl::NoDestructor<OpaqueType> kInstance(
      BuiltinsArena(), kNetIpTypeName, absl::Span<const Type>{});
  return *kInstance;
}

OpaqueType NetCidrType() {
  static const absl::NoDestructor<OpaqueType> kInstance(
      BuiltinsArena(), kNetCidrTypeName, absl::Span<const Type>{});
  return *kInstance;
}

CheckerLibrary NetworkCheckerLibrary(int /*version*/) {
  // Versions 0 and 1 expose the same initial declaration set.
  return {.id = std::string(kNetworkExtensionName),
          .configure = RegisterNetworkCheckerDecls};
}

CompilerLibrary NetworkCompilerLibrary(int version) {
  return CompilerLibrary::FromCheckerLibrary(NetworkCheckerLibrary(version));
}

const Validation& NetworkValidator() {
  static const absl::NoDestructor<Validation> kInstance(
      &ValidateNetworkLiterals, kNetworkValidatorId);
  return *kInstance;
}

absl::Status RegisterNetworkFunctions(RuntimeBuilder& builder,
                                      const RuntimeOptions& options,
                                      int /*version*/) {
  // Versions 0 and 1 expose the same initial function set.
  if (!options.enable_qualified_type_identifiers) {
    return absl::FailedPreconditionError(
        "network_ext requires "
        "RuntimeOptions.enable_qualified_type_identifiers");
  }
  // NOLINTNEXTLINE(clang-diagnostic-deprecated-declarations)
  if (!options.enable_heterogeneous_equality) {
    return absl::FailedPreconditionError(
        "network_ext requires RuntimeOptions.enable_heterogeneous_equality");
  }

  CEL_RETURN_IF_ERROR(builder.type_registry().RegisterType(NetIpType()));
  CEL_RETURN_IF_ERROR(builder.type_registry().RegisterType(NetCidrType()));

  FunctionRegistry& registry = builder.function_registry();
  CEL_RETURN_IF_ERROR(RegisterStringNetworkFunctions(registry));

  CEL_RETURN_IF_ERROR(
      (UnaryFunctionAdapter<Value, const StringValue&>::RegisterGlobalOverload(
          "ip", &IpFromString, registry)));
  CEL_RETURN_IF_ERROR(
      (UnaryFunctionAdapter<Value, const StringValue&>::RegisterGlobalOverload(
          "cidr", &CidrFromString, registry)));
  if (options.enable_string_conversion) {
    CEL_RETURN_IF_ERROR((
        UnaryFunctionAdapter<Value, const OpaqueValue&>::RegisterGlobalOverload(
            StandardFunctions::kString, &StringFromOpaque, registry)));
  }

  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<CidrOpaqueTraits>(
      registry, "ip",
      [](const internal::CidrPrefix& cidr, google::protobuf::Arena* absl_nonnull arena) {
        return IpOpaqueValue::Make(cidr.ip(), arena);
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<CidrOpaqueTraits>(
      registry, "masked",
      [](const internal::CidrPrefix& cidr, google::protobuf::Arena* absl_nonnull arena) {
        return CidrOpaqueValue::Make(cidr.Masked(), arena);
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<CidrOpaqueTraits>(
      registry, "isMask",
      [](const internal::CidrPrefix& cidr, google::protobuf::Arena* absl_nonnull) {
        return BoolValue(cidr.IsMask());
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<CidrOpaqueTraits>(
      registry, "prefixLength",
      [](const internal::CidrPrefix& cidr, google::protobuf::Arena* absl_nonnull) {
        return IntValue(cidr.prefix_length());
      }));

  CEL_RETURN_IF_ERROR(
      (BinaryFunctionAdapter<Value, const OpaqueValue&, const OpaqueValue&>::
           RegisterMemberOverload("containsIP", &CidrContainsIp, registry)));
  CEL_RETURN_IF_ERROR(
      (BinaryFunctionAdapter<Value, const OpaqueValue&, const StringValue&>::
           RegisterMemberOverload("containsIP", &CidrContainsIpString,
                                  registry)));
  CEL_RETURN_IF_ERROR((
      BinaryFunctionAdapter<Value, const OpaqueValue&, const OpaqueValue&>::
          RegisterMemberOverload("containsCIDR", &CidrContainsCidr, registry)));
  CEL_RETURN_IF_ERROR(
      (BinaryFunctionAdapter<Value, const OpaqueValue&, const StringValue&>::
           RegisterMemberOverload("containsCIDR", &CidrContainsCidrString,
                                  registry)));

  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "family",
      [](const internal::IpAddr& ip, google::protobuf::Arena* absl_nonnull) {
        return IntValue(static_cast<int64_t>(ip.family()));
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "isUnspecified",
      [](const internal::IpAddr& ip, google::protobuf::Arena* absl_nonnull) {
        return BoolValue(ip.IsUnspecified());
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "isLoopback",
      [](const internal::IpAddr& ip, google::protobuf::Arena* absl_nonnull) {
        return BoolValue(ip.IsLoopback());
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "isGlobalUnicast",
      [](const internal::IpAddr& ip, google::protobuf::Arena* absl_nonnull) {
        return BoolValue(ip.IsGlobalUnicast());
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "isLinkLocalMulticast",
      [](const internal::IpAddr& ip, google::protobuf::Arena* absl_nonnull) {
        return BoolValue(ip.IsLinkLocalMulticast());
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "isLinkLocalUnicast",
      [](const internal::IpAddr& ip, google::protobuf::Arena* absl_nonnull) {
        return BoolValue(ip.IsLinkLocalUnicast());
      }));

  return absl::OkStatus();
}

absl::StatusOr<OpaqueValue> CreateNetIpValue(
    absl::string_view ip,
    google::protobuf::Arena* absl_nonnull arena ABSL_ATTRIBUTE_LIFETIME_BOUND) {
  ABSL_DCHECK(arena != nullptr);
  CEL_ASSIGN_OR_RETURN(internal::IpAddr parsed, internal::ParseIp(ip));
  return IpOpaqueValue::Make(parsed, arena);
}

absl::StatusOr<OpaqueValue> CreateNetCidrValue(
    absl::string_view cidr,
    google::protobuf::Arena* absl_nonnull arena ABSL_ATTRIBUTE_LIFETIME_BOUND) {
  ABSL_DCHECK(arena != nullptr);
  CEL_ASSIGN_OR_RETURN(internal::CidrPrefix parsed, internal::ParseCidr(cidr));
  return CidrOpaqueValue::Make(parsed, arena);
}

}  // namespace cel::extensions
