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

#include <string_view>
#include "fboss/cli/fboss2/commands/show/hwobject/CmdShowHwObject.h"

namespace facebook::fboss {

struct CmdShowHwObjectUncachedTraits : public ReadCommandTraits {
  using Tags = CliTags<CliTag::System>;
  using ParentCmd = CmdShowHwObject;
  using RetType = std::string;

  static std::string_view description();
};

class CmdShowHwObjectUncached
    : public CmdHandler<CmdShowHwObjectUncached, CmdShowHwObjectUncachedTraits>,
      public CmdShowHwObjectTraits {
 public:
  using ObjectArgType = CmdShowHwObjectTraits::ObjectArgType;
  using RetType = CmdShowHwObjectUncachedTraits::RetType;

  RetType queryClient(
      const HostInfo& hostInfo,
      const ObjectArgType& queriedHwObjectTypes);

  void printOutput(const RetType& hwObjectInfo, std::ostream& out = std::cout);

  static RetType sampleModel();
};

} // namespace facebook::fboss
