// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbSubscribersHistory.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <fmt/core.h>
#include <folly/String.h>
#include <thrift/lib/cpp/TApplicationException.h>
#include <thrift/lib/cpp/util/EnumUtils.h>
#include <algorithm>
#include <stdexcept>
#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbUtils.h"
#include "fboss/cli/fboss2/utils/CmdClientUtilsCommon.h"
#include "fboss/cli/fboss2/utils/Table.h"
#include "fboss/fsdb/if/gen-cpp2/FsdbService.h"

namespace facebook::fboss {

namespace {

std::string reasonStr(const fsdb::OperSubscriptionEndInfo& end) {
  auto reason = apache::thrift::util::enumNameSafe(*end.endReason());
  folly::toLowerAscii(reason);
  if (!end.errorCode().has_value()) {
    return reason;
  }
  if (end.conflictingSubscription().has_value()) {
    const auto& holder = *end.conflictingSubscription();
    return fmt::format(
        "{} ({}, held by uid {} at {})",
        reason,
        *end.errorCode(),
        fsdb_cli_format::optFieldToString<int64_t>(holder.subscriptionUid()),
        holder.peerAddress().value_or("--"));
  }
  return fmt::format("{} ({})", reason, *end.errorCode());
}

// subscribedSince is epoch seconds, endedAt epoch ms.
std::string durationStr(const fsdb::OperSubscriptionEndInfo& end) {
  if (*end.endReason() == fsdb::SubscriptionEndReason::REJECTED) {
    return "--";
  }
  auto subscribedSince = end.info()->subscribedSince().value_or(0);
  if (subscribedSince <= 0) {
    return "--";
  }
  auto durationSec = *end.endedAt() / 1000 - subscribedSince;
  return durationSec < 0 ? "--" : fmt::format("{}s", durationSec);
}

std::string lastWriteAgeStr(const fsdb::OperSubscriptionEndInfo& end) {
  auto lastWrittenAt = end.info()->lastUpdateWrittenAt().value_or(0);
  if (lastWrittenAt <= 0) {
    return "--";
  }
  auto ageMs = *end.endedAt() - lastWrittenAt;
  return ageMs < 0 ? "--" : fmt::format("{:.1f}s", ageMs / 1000.0);
}

} // namespace

std::string_view CmdShowFsdbSubscribersHistoryTraits::description() {
  return "Displays the subscriptions that recently ended on FSDB, newest first: when each ended, the subscriber ID, subscription UID, client address, type, whether it was a stats or state subscription, why it ended (with the FSDB error code if any, and for a subscribe rejected because its subscriber ID is held, the UID and client address of the holder), how long it lasted, how many updates it was served, and how long before the end the last update was written. Optional arguments keep only subscribers whose ID contains one of them. Use it to find out why and when a subscriber disconnected.";
}

CmdShowFsdbSubscribersHistory::RetType
CmdShowFsdbSubscribersHistory::sampleModel() {
  std::vector<fsdb::OperSubscriptionEndInfo> ends(3);

  auto& cancelled = ends[0];
  cancelled.info()->subscriberId() = "bgpd";
  cancelled.info()->type() = fsdb::PubSubType::PATCH;
  cancelled.info()->isStats() = false;
  cancelled.info()->subscriptionUid() = 42;
  cancelled.info()->peerAddress() = "[::1]:54321";
  cancelled.info()->subscribedSince() = 1700000000;
  cancelled.info()->numUpdatesServed() = 1200;
  cancelled.info()->lastUpdateWrittenAt() = 1700003599500;
  cancelled.endedAt() = 1700003600000;
  cancelled.endReason() = fsdb::SubscriptionEndReason::CLIENT_CANCELLED;

  auto& publishersGone = ends[1];
  publishersGone.info()->subscriberId() = "telemetry_collector";
  publishersGone.info()->type() = fsdb::PubSubType::PATCH;
  publishersGone.info()->isStats() = true;
  publishersGone.info()->subscriptionUid() = 7;
  publishersGone.info()->peerAddress() = "[2001:db8::1]:41234";
  publishersGone.info()->subscribedSince() = 1700000000;
  publishersGone.endedAt() = 1700000060000;
  publishersGone.endReason() = fsdb::SubscriptionEndReason::PUBLISHERS_GONE;
  publishersGone.errorCode() = "ALL_PUBLISHERS_GONE";

  auto& rejected = ends[2];
  rejected.info()->subscriberId() = "bgpd";
  rejected.info()->type() = fsdb::PubSubType::PATCH;
  rejected.info()->isStats() = false;
  rejected.info()->subscriptionUid() = 43;
  rejected.info()->peerAddress() = "[::1]:54400";
  rejected.info()->subscribedSince() = 1700003601;
  rejected.endedAt() = 1700003601000;
  rejected.endReason() = fsdb::SubscriptionEndReason::REJECTED;
  rejected.errorCode() = "ID_ALREADY_EXISTS";
  rejected.conflictingSubscription().ensure();
  rejected.conflictingSubscription()->subscriptionUid() = 41;
  rejected.conflictingSubscription()->peerAddress() = "[::1]:53210";

  return ends;
}

CmdShowFsdbSubscribersHistory::RetType
CmdShowFsdbSubscribersHistory::createModel(
    std::vector<fsdb::OperSubscriptionEndInfo> ends,
    const std::vector<std::string>& idFilters) {
  if (!idFilters.empty()) {
    std::erase_if(ends, [&](const fsdb::OperSubscriptionEndInfo& end) {
      const auto& id = *end.info()->subscriberId();
      return std::none_of(
          idFilters.begin(), idFilters.end(), [&](const std::string& filter) {
            return id.find(filter) != std::string::npos;
          });
    });
  }
  std::reverse(ends.begin(), ends.end());
  return ends;
}

CmdShowFsdbSubscribersHistory::RetType
CmdShowFsdbSubscribersHistory::queryClient(
    const HostInfo& hostInfo,
    const CmdShowFsdbSubscriberTraits::ObjectArgType& parentIdFilters,
    const ObjectArgType& idFilters) {
  auto client = utils::createClient<
      apache::thrift::Client<facebook::fboss::fsdb::FsdbService>>(hostInfo);

  std::vector<fsdb::OperSubscriptionEndInfo> ends;
  try {
    client->sync_getSubscriptionHistory(ends);
  } catch (const apache::thrift::TApplicationException& ex) {
    if (ex.getType() != apache::thrift::TApplicationException::UNKNOWN_METHOD) {
      throw;
    }
    throw std::runtime_error(
        "getSubscriptionHistory is not supported by the FSDB on this host");
  }

  auto filters = parentIdFilters.data();
  filters.insert(filters.end(), idFilters.begin(), idFilters.end());
  return createModel(std::move(ends), filters);
}

void CmdShowFsdbSubscribersHistory::printOutput(
    const RetType& model,
    std::ostream& out) {
  utils::Table table;
  table.setHeader(
      {"Ended At",
       "Subscriber Id",
       "UID",
       "Peer",
       "Type",
       "Stats/State",
       "Reason",
       "Duration",
       "Updates Served",
       "Last Write Age"});
  for (const auto& end : model) {
    const auto& info = *end.info();
    table.addRow(
        {fsdb_cli_format::epochMillisAsLocalTime(*end.endedAt()),
         *info.subscriberId(),
         fsdb_cli_format::optFieldToString<int64_t>(info.subscriptionUid()),
         info.peerAddress().value_or("--"),
         apache::thrift::util::enumNameSafe(*info.type()),
         std::string(*info.isStats() ? "stats" : "state"),
         reasonStr(end),
         durationStr(end),
         fsdb_cli_format::optFieldToString<int64_t>(info.numUpdatesServed()),
         lastWriteAgeStr(end)});
  }
  out << table << std::endl;
}

// Explicit template instantiation
template void CmdHandler<
    CmdShowFsdbSubscribersHistory,
    CmdShowFsdbSubscribersHistoryTraits>::run();

} // namespace facebook::fboss
