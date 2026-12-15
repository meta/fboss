// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipelineContext.h"

#include <folly/io/Cursor.h>

#include <algorithm>

// Port mirroring (SPAN, ERSPAN, sFlow encapsulation), ACL mirror actions and
// samplepacket sampling, limited to what FBOSS programs:
// - LOCAL sessions: the copy leaves the monitor port unchanged.
// - ENHANCED_REMOTE sessions with SAI_ERSPAN_ENCAPSULATION_TYPE_MIRROR_L3_GRE_
//   TUNNEL: Ethernet | IP | GRE (no ERSPAN header) | mirrored frame.
// - SFLOW sessions: Ethernet | IP | UDP | mirrored frame (no vendor shim, as
//   FakeAsic::getSflowShimHeaderSize() is 0).
// Samplers are deterministic: a 1:N sampler takes every Nth packet it sees.

namespace facebook::fboss {

using namespace fake_pkt;

namespace {

constexpr uint8_t kIpProtoGre = 47;
constexpr size_t kGreHeaderLen = 4;
constexpr size_t kUdpHeaderLen = 8;
constexpr size_t kUdpChecksumOffset = 6;

bool sampleHit(uint64_t& seen, uint32_t rate) {
  return rate != 0 && ++seen % rate == 0;
}

uint32_t sumWords(const uint8_t* data, size_t len, uint32_t sum = 0) {
  for (size_t i = 0; i + 1 < len; i += 2) {
    sum += (data[i] << 8) | data[i + 1];
  }
  if (len & 1) {
    sum += data[len - 1] << 8;
  }
  return sum;
}

uint16_t udpChecksum(
    const folly::IPAddress& src,
    const folly::IPAddress& dst,
    const uint8_t* udp,
    size_t udpLen) {
  uint32_t sum = sumWords(src.bytes(), src.byteCount());
  sum = sumWords(dst.bytes(), dst.byteCount(), sum);
  sum += kIpProtoUdp;
  sum += udpLen & 0xFFFF;
  sum += udpLen >> 16;
  sum = sumWords(udp, udpLen, sum);
  while (sum >> 16) {
    sum = (sum & 0xFFFF) + (sum >> 16);
  }
  auto checksum = static_cast<uint16_t>(~sum);
  return checksum == 0 ? 0xFFFF : checksum;
}

std::unique_ptr<folly::IOBuf> buildMirrorCopy(
    const FwdMirrorSession& session,
    const folly::IOBuf& pkt) {
  size_t innerLen = pkt.computeChainDataLength();
  if (session.truncateSize != 0) {
    innerLen = std::min<size_t>(innerLen, session.truncateSize);
  }
  bool encap = session.type != SAI_MIRROR_SESSION_TYPE_LOCAL;
  bool gre = session.type == SAI_MIRROR_SESSION_TYPE_ENHANCED_REMOTE;
  bool v6 = session.srcIp.isV6();
  size_t ipLen = v6 ? kIPv6HeaderLen : kIPv4MinHeaderLen;
  size_t l4Len = gre ? kGreHeaderLen : kUdpHeaderLen;
  size_t headerLen = encap ? kEthHeaderLen + ipLen + l4Len : 0;

  auto out = folly::IOBuf::create(headerLen + innerLen);
  out->append(headerLen + innerLen);
  folly::io::Cursor(&pkt).pull(out->writableData() + headerLen, innerLen);
  if (!encap) {
    return out;
  }

  folly::io::RWPrivateCursor cursor(out.get());
  cursor.push(session.dstMac.bytes(), folly::MacAddress::SIZE);
  cursor.push(session.srcMac.bytes(), folly::MacAddress::SIZE);
  cursor.writeBE<uint16_t>(v6 ? kEtherTypeIPv6 : kEtherTypeIPv4);
  uint8_t proto = gre ? kIpProtoGre : kIpProtoUdp;
  if (v6) {
    cursor.writeBE<uint32_t>((6u << 28) | (uint32_t{session.tos} << 20));
    cursor.writeBE<uint16_t>(l4Len + innerLen);
    cursor.write<uint8_t>(proto);
    cursor.write<uint8_t>(session.ttl);
  } else {
    cursor.write<uint8_t>(0x45);
    cursor.write<uint8_t>(session.tos);
    cursor.writeBE<uint16_t>(ipLen + l4Len + innerLen);
    cursor.writeBE<uint16_t>(0); // identification
    cursor.writeBE<uint16_t>(0); // flags, fragment offset
    cursor.write<uint8_t>(session.ttl);
    cursor.write<uint8_t>(proto);
    cursor.writeBE<uint16_t>(0); // checksum
  }
  cursor.push(session.srcIp.bytes(), session.srcIp.byteCount());
  cursor.push(session.dstIp.bytes(), session.dstIp.byteCount());
  if (gre) {
    cursor.writeBE<uint16_t>(0); // no checksum, key or sequence number
    cursor.writeBE<uint16_t>(session.greProtocolType);
  } else {
    size_t udpLen = kUdpHeaderLen + innerLen;
    cursor.writeBE<uint16_t>(session.udpSrcPort);
    cursor.writeBE<uint16_t>(session.udpDstPort);
    cursor.writeBE<uint16_t>(udpLen);
    cursor.writeBE<uint16_t>(0);
    uint8_t* udp = out->writableData() + kEthHeaderLen + ipLen;
    uint16_t checksum = udpChecksum(session.srcIp, session.dstIp, udp, udpLen);
    udp[kUdpChecksumOffset] = checksum >> 8;
    udp[kUdpChecksumOffset + 1] = checksum & 0xFF;
  }
  if (!v6) {
    recalcIPv4Checksum(*out, kEthHeaderLen);
  }
  return out;
}

FwdPortMirror compileBinding(
    const FakeSai& fs,
    const std::vector<sai_object_id_t>& mirrors,
    sai_object_id_t samplePacket,
    const std::vector<sai_object_id_t>& sampleMirrors) {
  FwdPortMirror binding;
  binding.mirrorSessions = mirrors;
  if (samplePacket == SAI_NULL_OBJECT_ID) {
    return binding;
  }
  auto it = fs.samplePacketManager.map().find(samplePacket);
  if (it != fs.samplePacketManager.map().end()) {
    binding.sample = FwdSamplePacket{
        static_cast<sai_int32_t>(it->second.type), it->second.sampleRate};
    binding.sampleMirrorSessions = sampleMirrors;
  }
  return binding;
}

} // namespace

void compileMirrors(ForwardingDb& db, const FakeSai& fs) {
  for (const auto& [mirrorId, mirror] : fs.mirrorManager.map()) {
    if (mirror.type != SAI_MIRROR_SESSION_TYPE_LOCAL &&
        mirror.type != SAI_MIRROR_SESSION_TYPE_ENHANCED_REMOTE &&
        mirror.type != SAI_MIRROR_SESSION_TYPE_SFLOW) {
      continue;
    }
    FwdMirrorSession session;
    session.type = mirror.type;
    auto sysPortIt = db.systemPortToPort.find(mirror.monitorPort);
    session.monitorPort = sysPortIt == db.systemPortToPort.end()
        ? mirror.monitorPort
        : sysPortIt->second;
    // FakeMirror leaves the fields of the other session types uninitialized,
    // so only read the ones this type sets.
    if (mirror.type != SAI_MIRROR_SESSION_TYPE_LOCAL) {
      if (mirror.srcIp.isV6() != mirror.dstIp.isV6()) {
        continue;
      }
      session.truncateSize = mirror.truncateSize;
      session.sampleRate = mirror.sampleRate;
      session.srcMac = mirror.srcMac;
      session.dstMac = mirror.dstMac;
      session.srcIp = mirror.srcIp;
      session.dstIp = mirror.dstIp;
      session.tos = mirror.tos;
      session.ttl = mirror.ttl;
      if (mirror.type == SAI_MIRROR_SESSION_TYPE_ENHANCED_REMOTE) {
        session.greProtocolType = mirror.greProtocolType;
      } else {
        session.udpSrcPort = mirror.udpSrcPort;
        session.udpDstPort = mirror.udpDstPort;
      }
    }
    db.mirrorSessions.emplace(mirrorId, std::move(session));
  }
  for (const auto& [portId, port] : fs.portManager.map()) {
    auto& fwd = db.ports[portId];
    fwd.ingressMirror = compileBinding(
        fs,
        port.ingressMirrorList,
        port.ingressSamplePacket,
        port.ingressSampleMirrorList);
    fwd.egressMirror = compileBinding(
        fs,
        port.egressMirrorList,
        port.egressSamplePacket,
        port.egressSampleMirrorList);
  }
}

void FakeSaiPipeline::ingressMirrorAndSample(
    Context& ctx,
    const folly::IOBuf& pkt,
    const FwdPort& port) {
  mirrorAndSample(
      ctx, pkt, ctx.ingressPort, port.ingressMirror, ingressSampleCounts_);
}

void FakeSaiPipeline::egressMirrorAndSample(
    Context& ctx,
    const folly::IOBuf& pkt,
    sai_object_id_t portId,
    const FwdPort& port,
    const std::vector<sai_object_id_t>& egressAclMirrors) {
  for (auto session : ctx.aclEgressMirrors) {
    emitMirrorCopy(ctx, session, pkt, false);
  }
  for (auto session : egressAclMirrors) {
    emitMirrorCopy(ctx, session, pkt, false);
  }
  mirrorAndSample(ctx, pkt, portId, port.egressMirror, egressSampleCounts_);
}

void FakeSaiPipeline::mirrorAndSample(
    Context& ctx,
    const folly::IOBuf& pkt,
    sai_object_id_t portId,
    const FwdPortMirror& binding,
    folly::F14FastMap<sai_object_id_t, uint64_t>& sampleCounts) {
  for (auto session : binding.mirrorSessions) {
    emitMirrorCopy(ctx, session, pkt, false);
  }
  if (!binding.sample ||
      !sampleHit(sampleCounts[portId], binding.sample->sampleRate)) {
    return;
  }
  if (binding.sample->type == SAI_SAMPLEPACKET_TYPE_SLOW_PATH) {
    puntSample(ctx, pkt);
    return;
  }
  for (auto session : binding.sampleMirrorSessions) {
    emitMirrorCopy(ctx, session, pkt, true);
  }
}

void FakeSaiPipeline::emitMirrorCopy(
    Context& ctx,
    sai_object_id_t sessionId,
    const folly::IOBuf& pkt,
    bool sampled) {
  auto it = ctx.db.mirrorSessions.find(sessionId);
  if (it == ctx.db.mirrorSessions.end()) {
    drop(ctx, "mirror session not found", false);
    return;
  }
  const auto& session = it->second;
  if (!sampled && session.sampleRate > 1 &&
      !sampleHit(sessionSampleCounts_[sessionId], session.sampleRate)) {
    return;
  }
  auto copy = buildMirrorCopy(session, pkt);
  auto meta = parsePacket(*copy);
  ctx.mirrorCopy = true;
  portEgress(ctx, std::move(copy), meta, session.monitorPort, false);
  ctx.mirrorCopy = false;
}

void FakeSaiPipeline::puntSample(Context& ctx, const folly::IOBuf& pkt) {
  auto it = ctx.db.traps.find(SAI_HOSTIF_TRAP_TYPE_SAMPLEPACKET);
  if (it == ctx.db.traps.end() || it->second.action == SAI_PACKET_ACTION_DROP ||
      it->second.action == SAI_PACKET_ACTION_DENY) {
    return;
  }
  // A sample is its own CPU copy, so it bypasses punt()'s one-punt limit
  ctx.result.punts.push_back(
      {it->second.oid,
       ctx.ingressPort == SAI_NULL_OBJECT_ID ? ctx.db.cpuPort : ctx.ingressPort,
       ctx.ingressLag,
       pkt.clone(),
       countCpuQueue(ctx, it->second.oid, pkt, std::nullopt)});
}

} // namespace facebook::fboss
