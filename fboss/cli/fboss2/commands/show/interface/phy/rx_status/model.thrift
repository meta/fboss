package "facebook.com/fboss/cli"

namespace cpp2 facebook.fboss.cli

include "fboss/lib/phy/phy.thrift"

struct ShowInterfacePhyRxStatusModel {
  1: map<string, map<phy.Side, phy.RxSideStatus>> rxStatus;
}
