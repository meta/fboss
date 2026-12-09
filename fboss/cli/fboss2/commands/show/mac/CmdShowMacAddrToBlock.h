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
#include <fboss/cli/fboss2/utils/CmdUtils.h>
#include "fboss/agent/if/gen-cpp2/common_types.h"
#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/mac/gen-cpp2/model_types.h"

namespace facebook::fboss {

struct CmdShowMacAddrToBlockTraits : public ReadCommandTraits,
                                     public CliDocsExempt {
  using Tags = CliTags<CliTag::Forwarding>;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = utils::NoneArgType;
  using RetType = cli::ShowMacAddrToBlockModel;
};

class CmdShowMacAddrToBlock
    : public CmdHandler<CmdShowMacAddrToBlock, CmdShowMacAddrToBlockTraits> {
 public:
  RetType queryClient(const HostInfo& hostInfo);

  void printOutput(const RetType& model, std::ostream& out = std::cout);

  RetType createModel(std::vector<cfg::MacAndVlan>& macAndVlanEntries);
};

} // namespace facebook::fboss
