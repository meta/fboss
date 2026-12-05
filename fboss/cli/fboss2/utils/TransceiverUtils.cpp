// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/utils/TransceiverUtils.h"

#include <thrift/lib/cpp/util/EnumUtils.h>

namespace facebook::fboss::utils {

using apache::thrift::util::enumNameSafe;

std::string mediaInterfaceName(const MediaInterfaceUnion& media) {
  switch (media.getType()) {
    case MediaInterfaceUnion::Type::smfCode:
      return enumNameSafe(*media.smfCode());
    case MediaInterfaceUnion::Type::extendedSpecificationComplianceCode:
      return enumNameSafe(*media.extendedSpecificationComplianceCode());
    case MediaInterfaceUnion::Type::ethernet10GComplianceCode:
      return enumNameSafe(*media.ethernet10GComplianceCode());
    case MediaInterfaceUnion::Type::passiveCuCode:
      return enumNameSafe(*media.passiveCuCode());
    case MediaInterfaceUnion::Type::activeCuCode:
      return enumNameSafe(*media.activeCuCode());
    default:
      return "UNKNOWN";
  }
}

} // namespace facebook::fboss::utils
