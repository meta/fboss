/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#pragma once

#include <fmt/format.h>
#include <folly/IPAddress.h>
#include <folly/IPAddressException.h>
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include "common/network/if/gen-cpp2/Address_types.h"

namespace facebook::fboss {

// "IPv4" or "IPv6".
constexpr std::string_view staticRouteIpVersionName(
    network::thrift::AddressType version) {
  return version == network::thrift::AddressType::V4 ? "IPv4" : "IPv6";
}

// The static route commands come in an `ip` and an `ipv6` flavour, and each
// only takes addresses of its own family. Throws std::invalid_argument when
// `ip` is of the other family, pointing the user at `otherVersionCommand`.
// `value` is what the user typed and `fieldName` what it is ("prefix" or
// "nexthop").
inline void validateStaticRouteIpVersion(
    network::thrift::AddressType expected,
    const folly::IPAddress& ip,
    std::string_view value,
    std::string_view fieldName,
    std::string_view otherVersionCommand) {
  const bool isV4 = expected == network::thrift::AddressType::V4;
  if (isV4 ? ip.isV4() : ip.isV6()) {
    return;
  }
  const auto got = staticRouteIpVersionName(
      isV4 ? network::thrift::AddressType::V6
           : network::thrift::AddressType::V4);
  throw std::invalid_argument(
      fmt::format(
          "Expected {} {}, got {}: {}. Use '{}' for {} routes",
          staticRouteIpVersionName(expected),
          fieldName,
          got,
          value,
          otherVersionCommand,
          got));
}

// Checks `prefix` is a CIDR network of the `expected` family. Throws
// std::invalid_argument otherwise.
inline void validateStaticRoutePrefix(
    network::thrift::AddressType expected,
    const std::string& prefix,
    std::string_view otherVersionCommand) {
  try {
    const auto [ip, prefixLen] = folly::IPAddress::createNetwork(prefix);
    validateStaticRouteIpVersion(
        expected, ip, prefix, "prefix", otherVersionCommand);
  } catch (const folly::IPAddressFormatException& e) {
    throw std::invalid_argument(e.what());
  }
}

// Finds the static route in `routes` matching (vrfId, prefix), returning an
// iterator to it or routes.end() if none matches. Works for any of the static
// route lists (null0/CPU/nexthop) since they all expose routerID() and
// prefix().
template <typename RouteList>
auto findStaticRoute(
    RouteList& routes,
    int32_t vrfId,
    const std::string& prefix) {
  return std::find_if(routes.begin(), routes.end(), [&](const auto& route) {
    return *route.routerID() == vrfId && *route.prefix() == prefix;
  });
}

// Erases the static route in `routes` matching (vrfId, prefix), if present.
// Returns true if a matching route was found and erased, false otherwise.
template <typename RouteList>
bool eraseStaticRoute(
    RouteList& routes,
    int32_t vrfId,
    const std::string& prefix) {
  auto it = findStaticRoute(routes, vrfId, prefix);
  if (it == routes.end()) {
    return false;
  }
  routes.erase(it);
  return true;
}

} // namespace facebook::fboss
