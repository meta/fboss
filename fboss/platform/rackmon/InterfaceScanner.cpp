// Copyright (c) Meta Platforms, Inc. and affiliates.
#include "InterfaceScanner.h"
#include <iomanip>
#include "Log.h"

namespace rackmon {

bool InterfaceScanner::canProbe(DeviceLocation key, const RegisterMap& rmap) {
  std::vector<uint16_t> v(1);
  for (auto& probeRegister : rmap.probe.probeRegisters) {
    ReadHoldingRegistersReq req(
        key.addr, probeRegister.registerAddress, v.size());
    ReadHoldingRegistersResp resp(key.addr, v);
    try {
      key.interface.command(
          req, resp, rmap.baudrate, kProbeTimeout, rmap.parity);
      // Check if values are specified, if so, use them. Else, just
      // being able to read is considered a successful probe.
      if (probeRegister.values) {
        if (probeRegister.values->end() ==
            std::find(
                probeRegister.values->begin(),
                probeRegister.values->end(),
                v[0])) {
          return false;
        }
      }
      return true;
    } catch (std::exception&) {
      // Exceptions are expected for unfound addresses.
    }
  }
  return false;
}

bool InterfaceScanner::probe(const DeviceLocation& key) {
  if (!key.interface.isPresent()) {
    return false;
  }
  for (auto it = registerMapDB_.find(key.addr); it != registerMapDB_.end();
       ++it) {
    const auto& rmap = *it;
    if (canProbe(key, rmap)) {
      deviceInventory_.addDevice(key, rmap);
      logInfo << std::setw(2) << std::setfill('0') << "Found " << key << " on "
              << key.interface.name() << std::endl;
      return true;
    }
  }
  return false;
}

void InterfaceScanner::fullScan() {
  logInfo << "Starting scan of all devices on " << interface_.get()->name()
          << std::endl;
  bool atLeastOne = false;
  // Retry the scan loop to ensure we discover any flaky
  // devices which might have missed the first loop.
  for (int i = 0; i < kScanNumRetry; i++) {
    DeviceLocationIterator locationIterator(registerMapDB_, interface_);
    while (locationIterator != locationIterator.end()) {
      DeviceLocation key = *locationIterator;
      ++locationIterator;
      if (deviceInventory_.isDeviceKnown(key)) {
        continue;
      }
      if (reqForceScan_.load() == false) {
        logWarn << "Full scan aborted" << std::endl;
        return;
      }
      if (probe(key)) {
        atLeastOne = true;
      }
    }
  }
  logInfo << "Finished scan of all devices on " << interface_.get()->name()
          << std::endl;
  // When scan is complete, request for a monitor.
  if (atLeastOne) {
    registerMonitor_.tick(true);
  }
  reqForceScan_ = false;
}

void InterfaceScanner::scan() {
  // Circular iterator.
  if (reqForceScan_.load()) {
    fullScan();
    return;
  }

  // Probe for the address only if we already dont know it.
  if (!deviceInventory_.isDeviceKnown(**nextDeviceToProbe_)) {
    if (probe(**nextDeviceToProbe_)) {
      registerMonitor_.tick(true);
    }
  }

  // Try and recover dormant devices
  deviceInventory_.recoverDormant();
  ++(*nextDeviceToProbe_);
  if (*nextDeviceToProbe_ == nextDeviceToProbe_->end()) {
    nextDeviceToProbe_ =
        std::make_unique<DeviceLocationIterator>(registerMapDB_, interface_);
  }
}

} // namespace rackmon
