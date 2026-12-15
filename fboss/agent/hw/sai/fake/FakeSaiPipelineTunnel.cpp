// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#include "fboss/agent/hw/sai/api/AddressUtil.h"
#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipelineContext.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <tuple>

namespace facebook::fboss {

using namespace fake_pkt;

namespace {

folly::IPAddress hostMask(const folly::IPAddress& ip) {
  return ip.isV4()
      ? folly::IPAddress("255.255.255.255")
      : folly::IPAddress("ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff");
}

folly::IPAddress maskFor(
    const folly::IPAddress& ip,
    const std::optional<sai_ip_address_t>& mask) {
  if (!mask) {
    return hostMask(ip);
  }
  auto m = fromSaiIpAddress(*mask);
  return m.isV4() == ip.isV4() ? m : hostMask(ip);
}

int maskBits(const folly::IPAddress& mask) {
  int bits = 0;
  for (size_t i = 0; i < mask.byteCount(); ++i) {
    bits += __builtin_popcount(mask.bytes()[i]);
  }
  return bits;
}

int termTypeRank(sai_int32_t type) {
  switch (type) {
    case SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_P2P:
      return 0;
    case SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_MP2P:
      return 1;
    case SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_P2MP:
      return 2;
    default:
      return 3;
  }
}

} // namespace

void compileIpInIpTunnels(ForwardingDb& db, const FakeSai& fs) {
  for (const auto& [tunnelId, tunnel] : fs.tunnelManager.map()) {
    if (tunnel.type != SAI_TUNNEL_TYPE_IPINIP) {
      continue;
    }
    auto& fwd = db.ipInIpTunnels[tunnelId];
    fwd.underlayRif = tunnel.underlay;
    fwd.overlayRif = tunnel.overlay;
    fwd.decapTtlMode =
        tunnel.ttlMode.value_or(SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL);
    fwd.decapDscpMode =
        tunnel.dscpMode.value_or(SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL);
    fwd.decapEcnMode =
        tunnel.ecnMode.value_or(SAI_TUNNEL_DECAP_ECN_MODE_STANDARD);
    if (tunnel.encapSrcIp) {
      fwd.encapSrcIp = fromSaiIpAddress(*tunnel.encapSrcIp);
    }
    fwd.encapTtlMode =
        tunnel.encapTtlMode.value_or(SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL);
    fwd.encapDscpMode =
        tunnel.encapDscpMode.value_or(SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL);
    fwd.encapEcnMode =
        tunnel.encapEcnMode.value_or(SAI_TUNNEL_ENCAP_ECN_MODE_STANDARD);
  }
  for (const auto& [termId, term] : fs.tunnelTermManager.map()) {
    if (term.tunnelType != SAI_TUNNEL_TYPE_IPINIP ||
        !db.ipInIpTunnels.count(term.tunnelId)) {
      continue;
    }
    FwdTunnelTerm fwd;
    fwd.oid = termId;
    fwd.type = term.type;
    fwd.vr = term.vrId;
    fwd.dstIp = fromSaiIpAddress(term.dstIp);
    bool maskedDst = term.type == SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_MP2P ||
        term.type == SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_MP2MP;
    fwd.dstMask = maskFor(fwd.dstIp, maskedDst ? term.dstIpMask : std::nullopt);
    bool exactSrc = term.type == SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_P2P ||
        term.type == SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_MP2P;
    if (term.srcIp) {
      fwd.srcIp = fromSaiIpAddress(*term.srcIp);
      fwd.srcMask =
          maskFor(*fwd.srcIp, exactSrc ? std::nullopt : term.srcIpMask);
    } else if (exactSrc) {
      continue;
    }
    fwd.tunnel = term.tunnelId;
    db.tunnelTerms.push_back(std::move(fwd));
  }
  std::sort(
      db.tunnelTerms.begin(),
      db.tunnelTerms.end(),
      [](const FwdTunnelTerm& a, const FwdTunnelTerm& b) {
        auto key = [](const FwdTunnelTerm& t) {
          return std::make_tuple(
              termTypeRank(t.type),
              -maskBits(t.dstMask),
              t.srcIp ? -maskBits(t.srcMask) : 0,
              t.oid);
        };
        return key(a) < key(b);
      });
}

} // namespace facebook::fboss
