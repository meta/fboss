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

#include <fboss/agent/if/gen-cpp2/ctrl_types.h>
#include <string_view>
#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/dsf/CmdShowDsf.h"
#include "fboss/cli/fboss2/commands/show/dsf/subscription/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"

namespace facebook::fboss {

struct CmdShowDsfSubscriptionTraits : public ReadCommandTraits {
  using Tags = CliTags<CliTag::Forwarding>;
  using ParentCmd = CmdShowDsf;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = std::monostate;
  using RetType = cli::ShowDsfSubscriptionModel;
  static constexpr bool ALLOW_FILTERING = true;
  static constexpr bool ALLOW_AGGREGATION = true;

  static std::string_view description();
};

class CmdShowDsfSubscription
    : public CmdHandler<CmdShowDsfSubscription, CmdShowDsfSubscriptionTraits> {
 public:
  using RetType = CmdShowDsfSubscriptionTraits::RetType;

  RetType queryClient(const HostInfo& hostInfo);

  RetType createModel(
      const std::vector<facebook::fboss::FsdbSubscriptionThrift>& subscriptions,
      const std::vector<facebook::fboss::DsfSessionThrift>& sessions);

  void printOutput(const RetType& model, std::ostream& out = std::cout);

  static RetType sampleModel();
};
} // namespace facebook::fboss
