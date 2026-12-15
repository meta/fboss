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

constexpr uint8_t kIpProtoIpInIp = 4;
constexpr uint8_t kIpProtoIpv6InIp = 41;
// SAI_TUNNEL_ATTR_ENCAP_TTL_VAL / ENCAP_DSCP_VAL defaults; the fake does not
// store either attribute.
constexpr uint8_t kEncapPipeTtl = 255;
constexpr uint8_t kEncapPipeDscp = 0;

constexpr uint8_t kEcnNotEct = 0;
constexpr uint8_t kEcnEct1 = 1;
constexpr uint8_t kEcnEct0 = 2;
constexpr uint8_t kEcnCe = 3;

bool maskedMatch(
    const folly::IPAddress& ip,
    const folly::IPAddress& value,
    const folly::IPAddress& mask) {
  if (ip.isV4() != value.isV4() || mask.byteCount() != ip.byteCount()) {
    return false;
  }
  for (size_t i = 0; i < ip.byteCount(); ++i) {
    if ((ip.bytes()[i] & mask.bytes()[i]) !=
        (value.bytes()[i] & mask.bytes()[i])) {
      return false;
    }
  }
  return true;
}

// Header accessors on a raw IPv4 or IPv6 header.
uint8_t readTos(const uint8_t* ip, bool v4) {
  return v4 ? ip[1] : static_cast<uint8_t>((ip[0] << 4) | (ip[1] >> 4));
}

void writeTos(uint8_t* ip, bool v4, uint8_t tos) {
  if (v4) {
    ip[1] = tos;
  } else {
    ip[0] = (ip[0] & 0xF0) | (tos >> 4);
    ip[1] = (ip[1] & 0x0F) | static_cast<uint8_t>(tos << 4);
  }
}

void writeTtl(uint8_t* ip, bool v4, uint8_t ttl) {
  ip[v4 ? kIPv4TtlOffset : kIPv6HopLimitOffset] = ttl;
}

// Length of the IP packet per its own header, bounded by the bytes present.
size_t ipPacketLen(const uint8_t* ip, bool v4, size_t avail) {
  size_t len =
      v4 ? ((ip[2] << 8) | ip[3]) : kIPv6HeaderLen + ((ip[4] << 8) | ip[5]);
  return std::min(len, avail);
}

// Copies the L2 header (MACs and any VLAN tag) of pkt with a new ethertype.
std::unique_ptr<folly::IOBuf> withL2Header(
    const folly::IOBuf& pkt,
    size_t l2Len,
    bool v4,
    size_t payloadLen) {
  auto out = folly::IOBuf::create(l2Len + payloadLen);
  uint8_t* dst = out->writableData();
  std::memcpy(dst, pkt.data(), l2Len - 2);
  uint16_t etherType = v4 ? kEtherTypeIPv4 : kEtherTypeIPv6;
  dst[l2Len - 2] = etherType >> 8;
  dst[l2Len - 1] = etherType & 0xFF;
  out->append(l2Len + payloadLen);
  return out;
}

// RFC 6040 section 4.2; nullopt means drop.
std::optional<uint8_t> decapEcn(uint8_t outer, uint8_t inner) {
  if (outer == kEcnCe) {
    if (inner == kEcnNotEct) {
      return std::nullopt;
    }
    return kEcnCe;
  }
  if (outer == kEcnEct1 && inner == kEcnEct0) {
    return kEcnEct1;
  }
  return inner;
}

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
#if SAI_API_VERSION >= SAI_VERSION(1, 12, 0)
  for (const auto& [nhId, nh] : fs.nextHopManager.map()) {
    if (nh.type != SAI_NEXT_HOP_TYPE_TUNNEL_ENCAP) {
      continue;
    }
    auto it = db.nextHops.find(nhId);
    if (it != db.nextHops.end()) {
      it->second.tunnel = nh.tunnelId;
    }
  }
#endif
}

// --- Tunnel termination table ---

const FwdTunnelTerm* FOLLY_NULLABLE FakeSaiPipeline::matchTunnelTerm(
    const Context& ctx,
    const PacketMetadata& meta) const {
  const auto& terms = ctx.db.tunnelTerms;
  if (terms.empty() || meta.isFragment ||
      (meta.ipProto != kIpProtoIpInIp && meta.ipProto != kIpProtoIpv6InIp)) {
    return nullptr;
  }
  auto vr = ctx.vr();
  for (const auto& term : terms) {
    if (term.vr != vr || !maskedMatch(meta.dstIP, term.dstIp, term.dstMask)) {
      continue;
    }
    if (term.srcIp && !maskedMatch(meta.srcIP, *term.srcIp, term.srcMask)) {
      continue;
    }
    return &term;
  }
  return nullptr;
}

std::unique_ptr<folly::IOBuf> FakeSaiPipeline::decapIpInIp(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    const FwdTunnelTerm& term) {
  const auto& tunnel = ctx.db.ipInIpTunnels.at(term.tunnel);
  pkt->coalesce();
  const uint8_t* data = pkt->data();
  const uint8_t* outer = data + meta.l3Offset;
  size_t outerEnd =
      meta.l3Offset + ipPacketLen(outer, meta.isIPv4, meta.l3Len());
  bool innerV4 = meta.ipProto == kIpProtoIpInIp;
  size_t innerLen = outerEnd > meta.l4Offset ? outerEnd - meta.l4Offset : 0;
  if (innerLen < (innerV4 ? kIPv4MinHeaderLen : kIPv6HeaderLen) ||
      (data[meta.l4Offset] >> 4) != (innerV4 ? 4 : 6)) {
    drop(ctx, "malformed IP-in-IP packet");
    return nullptr;
  }
  uint8_t outerTos = readTos(outer, meta.isIPv4);

  size_t l2Len = meta.l3Offset;
  auto out = withL2Header(*pkt, l2Len, innerV4, innerLen);
  uint8_t* inner = out->writableData() + l2Len;
  std::memcpy(inner, data + meta.l4Offset, innerLen);

  uint8_t innerTos = readTos(inner, innerV4);
  uint8_t dscp = tunnel.decapDscpMode == SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL
      ? outerTos >> 2
      : innerTos >> 2;
  uint8_t ecn = innerTos & 0x03;
  if (tunnel.decapEcnMode == SAI_TUNNEL_DECAP_ECN_MODE_STANDARD) {
    auto result = decapEcn(outerTos & 0x03, ecn);
    if (!result) {
      drop(ctx, "IP-in-IP decap: CE outer over not-ECT inner");
      return nullptr;
    }
    ecn = *result;
  } else if (tunnel.decapEcnMode == SAI_TUNNEL_DECAP_ECN_MODE_COPY_FROM_OUTER) {
    ecn = outerTos & 0x03;
  }
  writeTos(inner, innerV4, static_cast<uint8_t>((dscp << 2) | ecn));
  if (tunnel.decapTtlMode == SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL) {
    writeTtl(inner, innerV4, meta.ttl);
  }
  if (innerV4) {
    recalcIPv4Checksum(*out, l2Len);
  }

  meta = parsePacket(*out);
  if (ctx.db.rifs.count(tunnel.overlayRif)) {
    ctx.ingressRif = tunnel.overlayRif;
  }
  return out;
}

// --- Tunnel encap next hop ---

void FakeSaiPipeline::encapIpInIp(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    const FwdNextHop& nextHop) {
  const auto& db = ctx.db;
  auto tunnelIt = db.ipInIpTunnels.find(nextHop.tunnel);
  if (tunnelIt == db.ipInIpTunnels.end() || !tunnelIt->second.encapSrcIp) {
    drop(ctx, "IP-in-IP encap tunnel not found");
    return;
  }
  if (ctx.skipTtlDecrement) {
    drop(ctx, "nested tunnel encap not modeled");
    return;
  }
  const auto& tunnel = tunnelIt->second;
  const auto& srcIp = *tunnel.encapSrcIp;
  bool outerV4 = srcIp.isV4();
  if (outerV4 != nextHop.ip.isV4()) {
    drop(ctx, "IP-in-IP encap address family mismatch");
    return;
  }

  // The inner packet is routed (TTL checked and decremented) before encap.
  if (!nextHop.disableTtlDecrement && meta.ttl <= 1) {
    applyTrap(
        ctx,
        SAI_HOSTIF_TRAP_TYPE_TTL_ERROR,
        *pkt,
        "TTL expired",
        SAI_IN_DROP_REASON_TTL);
    return;
  }
  pkt->coalesce();
  const uint8_t* data = pkt->data();
  const uint8_t* inner = data + meta.l3Offset;
  // Like hardware, encapsulate every byte after L2, not just the IP length
  size_t innerLen = meta.l3Len();
  uint8_t innerTtl = nextHop.disableTtlDecrement
      ? meta.ttl
      : static_cast<uint8_t>(meta.ttl - 1);
  uint8_t innerTos = readTos(inner, meta.isIPv4);

  uint8_t ttl = tunnel.encapTtlMode == SAI_TUNNEL_TTL_MODE_PIPE_MODEL
      ? kEncapPipeTtl
      : innerTtl;
  uint8_t dscp = tunnel.encapDscpMode == SAI_TUNNEL_DSCP_MODE_PIPE_MODEL
      ? kEncapPipeDscp
      : innerTos >> 2;
  uint8_t ecn = tunnel.encapEcnMode == SAI_TUNNEL_ENCAP_ECN_MODE_STANDARD
      ? innerTos & 0x03
      : 0;
  uint8_t tos = static_cast<uint8_t>((dscp << 2) | ecn);
  uint8_t proto = meta.isIPv4 ? kIpProtoIpInIp : kIpProtoIpv6InIp;

  size_t l2Len = meta.l3Offset;
  size_t outerHdrLen = outerV4 ? kIPv4MinHeaderLen : kIPv6HeaderLen;
  auto out = withL2Header(*pkt, l2Len, outerV4, outerHdrLen + innerLen);
  uint8_t* outer = out->writableData() + l2Len;
  std::memset(outer, 0, outerHdrLen);
  if (outerV4) {
    auto totalLen = static_cast<uint16_t>(outerHdrLen + innerLen);
    outer[0] = 0x45;
    outer[2] = totalLen >> 8;
    outer[3] = totalLen & 0xFF;
    outer[9] = proto;
    std::memcpy(outer + 12, srcIp.bytes(), 4);
    std::memcpy(outer + 16, nextHop.ip.bytes(), 4);
  } else {
    auto payloadLen = static_cast<uint16_t>(innerLen);
    outer[0] = 0x60;
    outer[4] = payloadLen >> 8;
    outer[5] = payloadLen & 0xFF;
    outer[6] = proto;
    std::memcpy(outer + 8, srcIp.bytes(), 16);
    std::memcpy(outer + 24, nextHop.ip.bytes(), 16);
  }
  writeTos(outer, outerV4, tos);
  writeTtl(outer, outerV4, ttl);
  uint8_t* innerCopy = outer + outerHdrLen;
  std::memcpy(innerCopy, inner, innerLen);
  writeTtl(innerCopy, meta.isIPv4, innerTtl);
  if (meta.isIPv4) {
    recalcIPv4Checksum(*out, l2Len + outerHdrLen);
  }
  if (outerV4) {
    recalcIPv4Checksum(*out, l2Len);
  }

  meta = parsePacket(*out);
  if (db.rifs.count(tunnel.underlayRif)) {
    ctx.ingressRif = tunnel.underlayRif;
  }
  ctx.skipTtlDecrement = true;
  routeAndForward(ctx, std::move(out), meta);
}

} // namespace facebook::fboss
