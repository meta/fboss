// Copyright 2004-present Facebook. All Rights Reserved.

#include "fboss/agent/hw/sai/api/AclApi.h"

#include <experimental/saiaclextensions.h>

namespace facebook::fboss {

std::optional<sai_attr_id_t>
SaiAclEntryTraits::Attributes::AttributeActionL3SwitchCancel::operator()() {
#if defined(BRCM_SAI_SDK_GTE_13_0) && defined(BRCM_SAI_SDK_XGS)
  return SAI_ACL_ENTRY_ATTR_ACTION_L3_SWITCH_CANCEL;
#else
  return std::nullopt;
#endif
}

std::optional<sai_attr_id_t>
SaiAclEntryTraits::Attributes::AttributeFieldRouteDestination::operator()() {
#if defined(BRCM_SAI_SDK_XGS_GTE_16_0) && \
    SAI_API_VERSION >= SAI_VERSION(1, 19, 0)
  return SAI_ACL_ENTRY_ATTR_FIELD_ROUTE_DST;
#else
  return std::nullopt;
#endif
}

std::optional<sai_attr_id_t>
SaiAclTableTraits::Attributes::AttributeFieldRouteDestination::operator()() {
#if defined(BRCM_SAI_SDK_XGS_GTE_16_0) && \
    SAI_API_VERSION >= SAI_VERSION(1, 19, 0)
  return SAI_ACL_TABLE_ATTR_FIELD_ROUTE_DST;
#else
  return std::nullopt;
#endif
}

#if SAI_API_VERSION >= SAI_VERSION(1, 10, 2)
std::optional<sai_attr_id_t>
SaiAclCounterTraits::Attributes::AttributeLabelExtendedWrapper::operator()() {
#if defined(BRCM_SAI_SDK_XGS_GTE_16_0)
  return SAI_ACL_COUNTER_ATTR_LABEL_WIDE;
#else
  return std::nullopt;
#endif
}
#endif

std::optional<sai_attr_id_t> SaiAclEntryTraits::Attributes::
    AttributeFieldLoadBalanceHashValue::operator()() {
#if defined(BRCM_SAI_SDK_XGS_GTE_16_2)
  return SAI_ACL_ENTRY_ATTR_FIELD_EXT_LOADBALANCE_HASH_VALUE;
#else
  return std::nullopt;
#endif
}

std::optional<sai_attr_id_t> SaiAclTableTraits::Attributes::
    AttributeFieldLoadBalanceHashValue::operator()() {
#if defined(BRCM_SAI_SDK_XGS_GTE_16_2)
  return SAI_ACL_TABLE_ATTR_FIELD_EXT_LOADBALANCE_HASH_VALUE;
#else
  return std::nullopt;
#endif
}

} // namespace facebook::fboss
