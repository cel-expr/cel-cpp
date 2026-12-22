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

// Type declarations, opaque types, compile-time literal validator, runtime
// bindings, and opaque value registrations (`net.IP`, `net.CIDR`) for the CEL
// network extension library (`cel.lib.ext.network`), matching `cel-go`'s
// `ext.Network()` semantics.
//
// IP addresses and CIDR prefixes are parsed strictly: leading zeros, IPv6 zone
// identifiers, and IPv4-mapped IPv6 addresses (`::ffff:0:0/96`) are rejected.
//
// # Types
//
//   net.IP
//   net.CIDR
//
// # Global Functions
//
//   ip(string) -> net.IP
//   isIP(string) -> bool
//   ip.isCanonical(string) -> bool
//   cidr(string) -> net.CIDR
//   isCIDR(string) -> bool
//   string(net.IP) -> string
//   string(net.CIDR) -> string
//
// # net.IP Member Functions
//
//   <net.IP>.family() -> int
//   <net.IP>.isUnspecified() -> bool
//   <net.IP>.isLoopback() -> bool
//   <net.IP>.isGlobalUnicast() -> bool
//   <net.IP>.isLinkLocalMulticast() -> bool
//   <net.IP>.isLinkLocalUnicast() -> bool
//
// # net.CIDR Member Functions
//
//   <net.CIDR>.ip() -> net.IP
//   <net.CIDR>.masked() -> net.CIDR
//   <net.CIDR>.isMask() -> bool
//   <net.CIDR>.prefixLength() -> int
//   <net.CIDR>.containsIP(net.IP) -> bool
//   <net.CIDR>.containsIP(string) -> bool
//   <net.CIDR>.containsCIDR(net.CIDR) -> bool
//   <net.CIDR>.containsCIDR(string) -> bool

#ifndef THIRD_PARTY_CEL_CPP_EXTENSIONS_NETWORK_EXT_H_
#define THIRD_PARTY_CEL_CPP_EXTENSIONS_NETWORK_EXT_H_

#include "absl/base/attributes.h"
#include "absl/base/nullability.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "cel-cpp/checker/type_checker_builder.h"
#include "cel-cpp/common/type.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/runtime/runtime_builder.h"
#include "cel-cpp/runtime/runtime_options.h"
#include "cel-cpp/validator/validator.h"
#include "google/protobuf/arena.h"

namespace cel::extensions {

inline constexpr int kNetworkExtensionLatestVersion = 1;

// Returns the CEL opaque type for `net.IP`.
OpaqueType NetIpType();

// Returns the CEL opaque type for `net.CIDR`.
OpaqueType NetCidrType();

// Type check declarations for the network extension library.
CheckerLibrary NetworkCheckerLibrary(
    int version = kNetworkExtensionLatestVersion);

// Compiler declarations for the network extension library.
CompilerLibrary NetworkCompilerLibrary(
    int version = kNetworkExtensionLatestVersion);

// Returns a `Validation` (`"cel.validator.network"`) that validates string
// literal arguments passed to global `ip(...)` and `cidr(...)` calls.
//
// Unlike `cel-go`'s `ext.Network()`, `cel::CompilerLibrary` and YAML `Env`
// configurations do not auto-wire AST validators, so callers must register
// this explicitly via
// `CompilerBuilder::GetValidator().AddValidation(NetworkValidator())`.
const Validation& NetworkValidator();

// Registers the network extension functions and types (`net.IP`, `net.CIDR`)
// with `builder`.
//
// Requires `options.enable_qualified_type_identifiers` and
// `options.enable_heterogeneous_equality` to be enabled. Parse-only
// (unchecked) evaluation of `ip.isCanonical(...)` and `net.IP` / `net.CIDR`
// type identifiers also requires
// `EnableReferenceResolver(builder, ReferenceResolverEnabled::kAlways)`.
absl::Status RegisterNetworkFunctions(
    RuntimeBuilder& builder, const RuntimeOptions& options,
    int version = kNetworkExtensionLatestVersion);

// Parses `ip` and creates an arena-allocated `net.IP` opaque value suitable
// for binding into `cel::Activation`. `arena` must be non-null and must
// outlive the returned `OpaqueValue` and any copies of it.
//
// The underlying C++ IP representation is intentionally hidden from clients
// behind `cel::OpaqueValue` to avoid exposing a dependency on an internal
// representation for now (until a standard Abseil IP representation is
// available).
// TODO(b/587502954): Provide an accessor that writes out a `net.IP`
// `cel::Value` to a string or byte representation.
absl::StatusOr<OpaqueValue> CreateNetIpValue(absl::string_view ip,
                                             google::protobuf::Arena* absl_nonnull arena
                                                 ABSL_ATTRIBUTE_LIFETIME_BOUND);

// Parses `cidr` and creates an arena-allocated `net.CIDR` opaque value
// suitable for binding into `cel::Activation`. `arena` must be non-null and
// must outlive the returned `OpaqueValue` and any copies of it.
//
// The underlying C++ CIDR representation is intentionally hidden from clients
// behind `cel::OpaqueValue` to avoid exposing a dependency on an internal
// representation for now (until a standard Abseil IP representation is
// available).
// TODO(b/587502954): Provide an accessor that writes out a `net.CIDR`
// `cel::Value` to a string or byte representation.
absl::StatusOr<OpaqueValue> CreateNetCidrValue(
    absl::string_view cidr,
    google::protobuf::Arena* absl_nonnull arena ABSL_ATTRIBUTE_LIFETIME_BOUND);

}  // namespace cel::extensions

#endif  // THIRD_PARTY_CEL_CPP_EXTENSIONS_NETWORK_EXT_H_
