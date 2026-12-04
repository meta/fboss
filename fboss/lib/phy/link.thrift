#
# Copyright 2004-present Facebook. All Rights Reserved.
#
include "thrift/annotation/thrift.thrift"
include "thrift/annotation/hack.thrift"

@hack.NamePrefix{prefix = "fboss_link_"}
@hack.LegacyOmitPrefixInNameString
@thrift.AllowLegacyMissingUris
package;

namespace py neteng.fboss.link
namespace py3 neteng.fboss.link
namespace py.asyncio neteng.fboss.asyncio.link
namespace cpp2 facebook.fboss.link
namespace go neteng.fboss.link

struct LinkPerfMonitorParamEachSideVal {
  1: double min;
  2: double max;
  3: double avg;
  4: double cur;
}

// The system side faces the switch ASIC and the line side faces the fiber.
// Tx is what the device sends out of that side, Rx what it receives on it.
// A transceiver's systemRx pairs with the ASIC's Tx, and its systemTx with
// the ASIC's Rx.
struct PrecodingState {
  1: bool systemTx = false;
  2: bool systemRx = false;
  3: bool lineTx = false;
  4: bool lineRx = false;
}

// Precoding of one port on each device in its path
struct PrecodingSetting {
  1: optional PrecodingState tcvrPrecoding;
  // Not implemented yet: ignored in the config and never published
  2: optional PrecodingState xphyPrecoding;
}

// Precoding by port name.
// Config: a port that isn't listed is off.
// Operational state: a port is listed once its precoding has been read and
// its lanes agree; sides the module can't override (see
// transceiver.DiagsCapability.precodingSupport) are false.
struct PrecodingPorts {
  1: optional map<string, PrecodingSetting> portPrecodingMap;
}
