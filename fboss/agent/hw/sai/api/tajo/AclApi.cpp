// Copyright 2004-present Facebook. All Rights Reserved.

#include "fboss/agent/hw/sai/api/AclApi.h"

extern "C" {
#include <sai.h>

#if defined(TAJO_SDK_GTE_26_5)
#include <saiextensions.h>
#endif
}

namespace facebook::fboss {

std::optional<sai_attr_id_t>
SaiAclEntryTraits::Attributes::AttributeActionL3SwitchCancel::operator()() {
  return std::nullopt;
}

std::optional<sai_attr_id_t>
SaiAclEntryTraits::Attributes::AttributeFieldRouteDestination::operator()() {
#if defined(TAJO_SDK_GTE_26_5) && !defined(TAJO_SDK_P200)
  // Matches the route destination OID, which for a PBR entry is the
  // next-hop-group the entry matches on.
  return SAI_ACL_ENTRY_ATTR_FIELD_ROUTE_DST;
#else
  return std::nullopt;
#endif
}

std::optional<sai_attr_id_t>
SaiAclTableTraits::Attributes::AttributeFieldRouteDestination::operator()() {
#if defined(TAJO_SDK_GTE_26_5) && !defined(TAJO_SDK_P200)
  return SAI_ACL_TABLE_ATTR_FIELD_ROUTE_DST;
#else
  return std::nullopt;
#endif
}

#if SAI_API_VERSION >= SAI_VERSION(1, 10, 2)
std::optional<sai_attr_id_t>
SaiAclCounterTraits::Attributes::AttributeLabelExtendedWrapper::operator()() {
#if defined(TAJO_SDK_GTE_26_5) && SAI_API_VERSION >= SAI_VERSION(1, 19, 0)
  // G300/Yuba and P200 carry ACL counter labels over 31 characters in the
  // SAI 1.19 wide label attribute rather than the Leaba extended label.
  return SAI_ACL_COUNTER_ATTR_LABEL_WIDE;
#elif defined(TAJO_SDK_GTE_26_5) && !defined(TAJO_SDK_P200)
  return SAI_ACL_COUNTER_ATTR_EXT_LABEL_EXTENDED;
#else
  return std::nullopt;
#endif
}
#endif

std::optional<sai_attr_id_t> SaiAclEntryTraits::Attributes::
    AttributeFieldLoadBalanceHashValue::operator()() {
  return std::nullopt;
}

std::optional<sai_attr_id_t> SaiAclTableTraits::Attributes::
    AttributeFieldLoadBalanceHashValue::operator()() {
  return std::nullopt;
}

} // namespace facebook::fboss
