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
#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"

namespace facebook::fboss {

struct CmdShowHwObjectTraits : public ReadCommandTraits {
  using Tags = CliTags<CliTag::System>;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_HW_OBJECT_LIST;
  using ObjectArgType = utils::HwObjectList;
  using RetType = std::string;

  static std::string_view description();
};

// Common query logic shared by cached and uncached hw-object commands.
// The only difference is the cached parameter passed to listHwObjects.
std::string queryHwObjects(
    const HostInfo& hostInfo,
    const CmdShowHwObjectTraits::ObjectArgType& queriedHwObjectTypes,
    bool cached);

class CmdShowHwObject
    : public CmdHandler<CmdShowHwObject, CmdShowHwObjectTraits> {
 public:
  using ObjectArgType = CmdShowHwObjectTraits::ObjectArgType;
  using RetType = CmdShowHwObjectTraits::RetType;

  RetType queryClient(
      const HostInfo& hostInfo,
      const ObjectArgType& queriedHwObjectTypes);

  void printOutput(const RetType& hwObjectInfo, std::ostream& out = std::cout);

  static RetType sampleModel();
};

} // namespace facebook::fboss
