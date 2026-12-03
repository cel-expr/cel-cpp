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

// Portable IPv4/IPv6 address and CIDR prefix representation, strict parsing,
// and RFC 5952 canonical formatting matching Go's `net/netip` and CEL's
// `cel.lib.ext.network` extension semantics.

#ifndef THIRD_PARTY_CEL_CPP_INTERNAL_NETWORK_ADDR_H_
#define THIRD_PARTY_CEL_CPP_INTERNAL_NETWORK_ADDR_H_

#include <cstdint>
#include <string>

#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"

namespace cel::internal {

// Address family for `IpAddr`.
enum class IpFamily : uint8_t {
  kIpv4 = 4,
  kIpv6 = 6,
};

// Value representation of an IPv4 or IPv6 address. Bits are stored as
// host-order unsigned integers with the first octet/hextet in the
// most-significant bits (e.g., `192.168.0.1` is `0xc0a80001`), rather than raw
// `in_addr` network-order bytes.
class IpAddr {
 public:
  // Constructs an IPv4 address from a host-order 32-bit integer with the first
  // octet in the most-significant byte (e.g., `192.168.0.1` is `0xc0a80001`),
  // rather than raw `in_addr` network-order bytes.
  static constexpr IpAddr Ipv4(uint32_t addr) {
    return IpAddr(IpFamily::kIpv4, 0, addr);
  }

  // Constructs an IPv6 address from host-order 64-bit upper (`hi`) and lower
  // (`lo`) integers with the first hextet in the most-significant 16 bits of
  // `hi`, rather than raw network-order bytes.
  static constexpr IpAddr Ipv6(uint64_t hi, uint64_t lo) {
    return IpAddr(IpFamily::kIpv6, hi, lo);
  }

  constexpr IpAddr() = default;
  constexpr IpAddr(const IpAddr&) = default;
  constexpr IpAddr(IpAddr&&) = default;
  constexpr IpAddr& operator=(const IpAddr&) = default;
  constexpr IpAddr& operator=(IpAddr&&) = default;

  constexpr IpFamily family() const { return family_; }

  constexpr bool Is4In6() const {
    return family_ == IpFamily::kIpv6 && hi_ == 0 && (lo_ >> 32) == 0xFFFF;
  }

  bool IsUnspecified() const;
  bool IsLoopback() const;
  bool IsLinkLocalUnicast() const;
  bool IsLinkLocalMulticast() const;
  bool IsMulticast() const;
  bool IsGlobalUnicast() const;

  IpAddr Mask(int prefix_length) const;
  bool MatchesPrefix(const IpAddr& other, int prefix_length) const;

  // Formats IPv4 dotted-decimal or RFC 5952 canonical IPv6 text.
  std::string ToCanonicalString() const;

  friend constexpr bool operator==(const IpAddr& lhs, const IpAddr& rhs) {
    return lhs.family_ == rhs.family_ && lhs.hi_ == rhs.hi_ &&
           lhs.lo_ == rhs.lo_;
  }

  friend constexpr bool operator!=(const IpAddr& lhs, const IpAddr& rhs) {
    return !(lhs == rhs);
  }

 private:
  constexpr IpAddr(IpFamily family, uint64_t hi, uint64_t lo)
      : family_(family), hi_(hi), lo_(lo) {}

  IpFamily family_ = IpFamily::kIpv4;
  uint64_t hi_ = 0;
  uint64_t lo_ = 0;
};

// Value representation of a CIDR prefix (`ip/prefix_length`), preserving any
// unmasked host bits in `ip` to match Go `netip.Prefix`.
class CidrPrefix {
 public:
  constexpr CidrPrefix() = default;

  // Requires 0 <= prefix_length <= 32 (for IPv4) or 128 (for IPv6).
  CidrPrefix(const IpAddr& ip, int prefix_length);

  constexpr CidrPrefix(const CidrPrefix&) = default;
  constexpr CidrPrefix(CidrPrefix&&) = default;
  constexpr CidrPrefix& operator=(const CidrPrefix&) = default;
  constexpr CidrPrefix& operator=(CidrPrefix&&) = default;

  constexpr const IpAddr& ip() const { return ip_; }
  constexpr int prefix_length() const { return prefix_length_; }

  CidrPrefix Masked() const {
    return CidrPrefix(ip_.Mask(prefix_length_), prefix_length_);
  }

  bool IsMask() const { return ip_ == ip_.Mask(prefix_length_); }

  bool ContainsIp(const IpAddr& other) const {
    return ip_.MatchesPrefix(other, prefix_length_);
  }

  bool ContainsCidr(const CidrPrefix& child) const {
    return ip_.family() == child.ip_.family() &&
           prefix_length_ <= child.prefix_length_ && ContainsIp(child.ip_);
  }

  std::string ToCanonicalString() const;

  friend constexpr bool operator==(const CidrPrefix& lhs,
                                   const CidrPrefix& rhs) {
    return lhs.prefix_length_ == rhs.prefix_length_ && lhs.ip_ == rhs.ip_;
  }

  friend constexpr bool operator!=(const CidrPrefix& lhs,
                                   const CidrPrefix& rhs) {
    return !(lhs == rhs);
  }

 private:
  IpAddr ip_;
  int prefix_length_ = 0;
};

// Strictly parses an IPv4 or IPv6 address, rejecting leading zeros, zone
// identifiers, and IPv4-mapped IPv6 addresses (`::ffff:0:0/96`).
absl::StatusOr<IpAddr> ParseIp(absl::string_view raw);

// Strictly parses a CIDR prefix (`addr/prefix_length`), rejecting leading
// zeros, zone identifiers, and IPv4-mapped IPv6 addresses (`::ffff:0:0/96`).
absl::StatusOr<CidrPrefix> ParseCidr(absl::string_view raw);

}  // namespace cel::internal

#endif  // THIRD_PARTY_CEL_CPP_INTERNAL_NETWORK_ADDR_H_
