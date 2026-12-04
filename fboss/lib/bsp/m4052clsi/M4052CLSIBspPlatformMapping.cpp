// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/lib/bsp/m4052clsi/M4052CLSIBspPlatformMapping.h"

#include <thrift/lib/cpp2/protocol/Serializer.h>

namespace facebook::fboss {

M4052CLSIBspPlatformMapping::M4052CLSIBspPlatformMapping()
    : BspPlatformMapping("m4052clsi") {}

M4052CLSIBspPlatformMapping::M4052CLSIBspPlatformMapping(
    const std::string& platformMappingStr)
    : BspPlatformMapping(
          apache::thrift::SimpleJSONSerializer::deserialize<
              BspPlatformMappingThrift>(platformMappingStr)) {}

} // namespace facebook::fboss
