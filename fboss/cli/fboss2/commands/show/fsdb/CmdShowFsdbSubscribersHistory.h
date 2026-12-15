// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#pragma once

#include <string_view>
#include <vector>

#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbSubscribers.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"
#include "fboss/fsdb/if/gen-cpp2/fsdb_types.h"

namespace facebook::fboss {

struct CmdShowFsdbSubscribersHistoryTraits : public ReadCommandTraits {
  using ParentCmd = CmdShowFsdbSubscribers;
  using Tags = CliTags<CliTag::System>;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_FSDB_CLIENT_ID;
  using ObjectArgType = utils::FsdbClientId;
  // Newest first
  using RetType = std::vector<fsdb::OperSubscriptionEndInfo>;
  // Command description for CLI reference wiki
  static std::string_view description();
};

class CmdShowFsdbSubscribersHistory : public CmdHandler<
                                          CmdShowFsdbSubscribersHistory,
                                          CmdShowFsdbSubscribersHistoryTraits> {
 public:
  using ObjectArgType = CmdShowFsdbSubscribersHistoryTraits::ObjectArgType;
  using RetType = CmdShowFsdbSubscribersHistoryTraits::RetType;

  // Ids given before and after "history" are both subscriber id substrings.
  RetType queryClient(
      const HostInfo& hostInfo,
      const CmdShowFsdbSubscriberTraits::ObjectArgType& parentIdFilters,
      const ObjectArgType& idFilters);
  // Reverses the server's oldest-first list and keeps entries whose
  // subscriber id contains any filter (all entries if no filters).
  static RetType createModel(
      std::vector<fsdb::OperSubscriptionEndInfo> ends,
      const std::vector<std::string>& idFilters);
  void printOutput(const RetType& model, std::ostream& out = std::cout);
  // Sample model for CLI reference wiki
  static RetType sampleModel();
};

} // namespace facebook::fboss
