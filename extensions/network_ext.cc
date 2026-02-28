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

#include "extensions/network_ext.h"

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
#include "checker/internal/builtins_arena.h"
#include "checker/type_checker_builder.h"
#include "common/constant.h"
#include "common/decl.h"
#include "common/expr.h"
#include "common/function_descriptor.h"
#include "common/native_type.h"
#include "common/navigable_ast.h"
#include "common/standard_definitions.h"
#include "common/type.h"
#include "common/typeinfo.h"
#include "common/value.h"
#include "compiler/compiler.h"
#include "internal/network_addr.h"
#include "internal/status_macros.h"
#include "runtime/function.h"
#include "runtime/function_adapter.h"
#include "runtime/function_registry.h"
#include "runtime/internal/errors.h"
#include "runtime/runtime_builder.h"
#include "runtime/runtime_options.h"
#include "runtime/type_registry.h"
#include "validator/validator.h"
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

// Overload IDs shared by the checker and runtime.
constexpr absl::string_view kCidrContainsCidrId = "cidr_contains_cidr";
constexpr absl::string_view kCidrContainsCidrStringId =
    "cidr_contains_cidr_string";
constexpr absl::string_view kCidrContainsIpId = "cidr_contains_ip_ip";
constexpr absl::string_view kCidrContainsIpStringId = "cidr_contains_ip_string";
constexpr absl::string_view kCidrIpId = "cidr_ip";
constexpr absl::string_view kCidrIsMaskId = "cidr_is_mask";
constexpr absl::string_view kCidrMaskedId = "cidr_masked";
constexpr absl::string_view kCidrPrefixLengthId = "cidr_prefix_length";
constexpr absl::string_view kCidrToStringId = "cidr_to_string";
constexpr absl::string_view kIpFamilyId = "ip_family";
constexpr absl::string_view kIpIsCanonicalId = "ip_is_canonical";
constexpr absl::string_view kIpIsGlobalUnicastId = "ip_is_global_unicast";
constexpr absl::string_view kIpIsLinkLocalMulticastId =
    "ip_is_link_local_multicast";
constexpr absl::string_view kIpIsLinkLocalUnicastId =
    "ip_is_link_local_unicast";
constexpr absl::string_view kIpIsLoopbackId = "ip_is_loopback";
constexpr absl::string_view kIpIsUnspecifiedId = "ip_is_unspecified";
constexpr absl::string_view kIpToStringId = "ip_to_string";
constexpr absl::string_view kIsCidrId = "is_cidr";
constexpr absl::string_view kIsIpId = "is_ip";
constexpr absl::string_view kStringToCidrId = "string_to_cidr";
constexpr absl::string_view kStringToIpId = "string_to_ip";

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
          MakeOverloadDecl(kIpToStringId, StringType(), NetIpType()),
          MakeOverloadDecl(kCidrToStringId, StringType(), NetCidrType())));
  CEL_RETURN_IF_ERROR(builder.MergeFunction(std::move(string_decl)));

  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "cidr",
      MakeOverloadDecl(kStringToCidrId, NetCidrType(), StringType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "containsCIDR",
      MakeMemberOverloadDecl(kCidrContainsCidrId, BoolType(), NetCidrType(),
                             NetCidrType()),
      MakeMemberOverloadDecl(kCidrContainsCidrStringId, BoolType(),
                             NetCidrType(), StringType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "containsIP",
      MakeMemberOverloadDecl(kCidrContainsIpId, BoolType(), NetCidrType(),
                             NetIpType()),
      MakeMemberOverloadDecl(kCidrContainsIpStringId, BoolType(), NetCidrType(),
                             StringType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "family",
      MakeMemberOverloadDecl(kIpFamilyId, IntType(), NetIpType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "ip", MakeOverloadDecl(kStringToIpId, NetIpType(), StringType()),
      MakeMemberOverloadDecl(kCidrIpId, NetIpType(), NetCidrType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "ip.isCanonical",
      MakeOverloadDecl(kIpIsCanonicalId, BoolType(), StringType())));
  CEL_RETURN_IF_ERROR(
      AddFunctionDecl(builder, "isCIDR",
                      MakeOverloadDecl(kIsCidrId, BoolType(), StringType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "isGlobalUnicast",
      MakeMemberOverloadDecl(kIpIsGlobalUnicastId, BoolType(), NetIpType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "isIP", MakeOverloadDecl(kIsIpId, BoolType(), StringType())));
  CEL_RETURN_IF_ERROR(
      AddFunctionDecl(builder, "isLinkLocalMulticast",
                      MakeMemberOverloadDecl(kIpIsLinkLocalMulticastId,
                                             BoolType(), NetIpType())));
  CEL_RETURN_IF_ERROR(
      AddFunctionDecl(builder, "isLinkLocalUnicast",
                      MakeMemberOverloadDecl(kIpIsLinkLocalUnicastId,
                                             BoolType(), NetIpType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "isLoopback",
      MakeMemberOverloadDecl(kIpIsLoopbackId, BoolType(), NetIpType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "isMask",
      MakeMemberOverloadDecl(kCidrIsMaskId, BoolType(), NetCidrType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "isUnspecified",
      MakeMemberOverloadDecl(kIpIsUnspecifiedId, BoolType(), NetIpType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "masked",
      MakeMemberOverloadDecl(kCidrMaskedId, NetCidrType(), NetCidrType())));
  CEL_RETURN_IF_ERROR(AddFunctionDecl(
      builder, "prefixLength",
      MakeMemberOverloadDecl(kCidrPrefixLengthId, IntType(), NetCidrType())));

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
                                       absl::string_view fn_name,
                                       absl::string_view overload_id, Fn fn) {
  using Adapter = UnaryFunctionAdapter<Value, const OpaqueValue&>;
  return registry.Register(
      FunctionDescriptor(fn_name, overload_id, /*receiver_style=*/true,
                         {Traits::RuntimeType()}),
      Adapter::WrapFunction(
          [fn_name = std::string(fn_name), fn = std::move(fn)](
              const OpaqueValue& val,
              const Function::InvokeContext& context) -> Value {
            const auto* rep = NetworkOpaqueValue<Traits>::Unwrap(val);
            if (rep == nullptr) {
              return NoMatchingOverload(fn_name, context.arena());
            }
            return fn(*rep, context.arena());
          }));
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

// Both string overloads share this implementation. In kind-only mode an
// unchecked call can select either descriptor for an opaque argument.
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
          "isIP", kIsIpId, &IsIpString, registry)));
  CEL_RETURN_IF_ERROR(
      (UnaryFunctionAdapter<bool, const StringValue&>::RegisterGlobalOverload(
          "isCIDR", kIsCidrId, &IsCidrString, registry)));
  CEL_RETURN_IF_ERROR(
      (UnaryFunctionAdapter<Value, const StringValue&>::RegisterGlobalOverload(
          "ip.isCanonical", kIpIsCanonicalId, &IpIsCanonicalString, registry)));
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
          "ip", kStringToIpId, &IpFromString, registry)));
  CEL_RETURN_IF_ERROR(
      (UnaryFunctionAdapter<Value, const StringValue&>::RegisterGlobalOverload(
          "cidr", kStringToCidrId, &CidrFromString, registry)));
  if (options.enable_string_conversion) {
    using StringAdapter = UnaryFunctionAdapter<Value, const OpaqueValue&>;
    CEL_RETURN_IF_ERROR(registry.Register(
        FunctionDescriptor(StandardFunctions::kString, kIpToStringId,
                           /*receiver_style=*/false, {NetIpType()}),
        StringAdapter::WrapFunction(&StringFromOpaque)));
    CEL_RETURN_IF_ERROR(registry.Register(
        FunctionDescriptor(StandardFunctions::kString, kCidrToStringId,
                           /*receiver_style=*/false, {NetCidrType()}),
        StringAdapter::WrapFunction(&StringFromOpaque)));
  }

  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<CidrOpaqueTraits>(
      registry, "ip", kCidrIpId,
      [](const internal::CidrPrefix& cidr,
         google::protobuf::Arena* absl_nonnull arena) {
        return IpOpaqueValue::Make(cidr.ip(), arena);
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<CidrOpaqueTraits>(
      registry, "masked", kCidrMaskedId,
      [](const internal::CidrPrefix& cidr,
         google::protobuf::Arena* absl_nonnull arena) {
        return CidrOpaqueValue::Make(cidr.Masked(), arena);
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<CidrOpaqueTraits>(
      registry, "isMask", kCidrIsMaskId,
      [](const internal::CidrPrefix& cidr,
         google::protobuf::Arena* absl_nonnull) {
        return BoolValue(cidr.IsMask());
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<CidrOpaqueTraits>(
      registry, "prefixLength", kCidrPrefixLengthId,
      [](const internal::CidrPrefix& cidr,
         google::protobuf::Arena* absl_nonnull) {
        return IntValue(cidr.prefix_length());
      }));

  using ContainsOpaque =
      BinaryFunctionAdapter<Value, const OpaqueValue&, const OpaqueValue&>;
  using ContainsString =
      BinaryFunctionAdapter<Value, const OpaqueValue&, const StringValue&>;
  CEL_RETURN_IF_ERROR(registry.Register(
      FunctionDescriptor("containsIP", kCidrContainsIpId,
                         /*receiver_style=*/true, {NetCidrType(), NetIpType()}),
      ContainsOpaque::WrapFunction(&CidrContainsIp)));
  CEL_RETURN_IF_ERROR(registry.Register(
      FunctionDescriptor("containsIP", kCidrContainsIpStringId,
                         /*receiver_style=*/true,
                         {NetCidrType(), StringType()}),
      ContainsString::WrapFunction(&CidrContainsIpString)));
  CEL_RETURN_IF_ERROR(
      registry.Register(FunctionDescriptor("containsCIDR", kCidrContainsCidrId,
                                           /*receiver_style=*/true,
                                           {NetCidrType(), NetCidrType()}),
                        ContainsOpaque::WrapFunction(&CidrContainsCidr)));
  CEL_RETURN_IF_ERROR(registry.Register(
      FunctionDescriptor("containsCIDR", kCidrContainsCidrStringId,
                         /*receiver_style=*/true,
                         {NetCidrType(), StringType()}),
      ContainsString::WrapFunction(&CidrContainsCidrString)));

  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "family", kIpFamilyId,
      [](const internal::IpAddr& ip, google::protobuf::Arena* absl_nonnull) {
        return IntValue(static_cast<int64_t>(ip.family()));
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "isUnspecified", kIpIsUnspecifiedId,
      [](const internal::IpAddr& ip, google::protobuf::Arena* absl_nonnull) {
        return BoolValue(ip.IsUnspecified());
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "isLoopback", kIpIsLoopbackId,
      [](const internal::IpAddr& ip, google::protobuf::Arena* absl_nonnull) {
        return BoolValue(ip.IsLoopback());
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "isGlobalUnicast", kIpIsGlobalUnicastId,
      [](const internal::IpAddr& ip, google::protobuf::Arena* absl_nonnull) {
        return BoolValue(ip.IsGlobalUnicast());
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "isLinkLocalMulticast", kIpIsLinkLocalMulticastId,
      [](const internal::IpAddr& ip, google::protobuf::Arena* absl_nonnull) {
        return BoolValue(ip.IsLinkLocalMulticast());
      }));
  CEL_RETURN_IF_ERROR(RegisterOpaqueUnaryMember<IpOpaqueTraits>(
      registry, "isLinkLocalUnicast", kIpIsLinkLocalUnicastId,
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
