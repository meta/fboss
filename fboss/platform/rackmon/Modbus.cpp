// Copyright 2021-present Facebook. All Rights Reserved.
#include "Modbus.h"
#include <fstream>
#include <thread>
#include "Log.h"

using nlohmann::json;

namespace rackmon {

void Modbus::command(
    Msg& req,
    Msg& resp,
    uint32_t baudrate,
    ModbusTime timeout,
    Parity parity) {
  std::unique_lock lck(deviceMutex_);
  if (!isPresent()) {
    throw std::runtime_error("Uninitialized");
  }
  RACKMON_PROFILE_SCOPE(
      modbusCommand, "modbus::" + std::to_string(int(req.addr)));
  if (timeout == ModbusTime::zero()) {
    timeout = defaultTimeout_;
  }
  if (baudrate == 0) {
    baudrate = defaultBaudrate_;
  }
  req.encode();
  device_->setBaudrate(baudrate);
  device_->setParity(parity);
  if (debug_) {
    logInfo << devicePath_ << " TX: " << req << std::endl;
  }
  device_->write(req.raw.data(), req.len);
  if (resp.len > resp.raw.size()) {
    throw std::overflow_error(
        "Response length " + std::to_string(resp.len) +
        " exceeds max Modbus PDU size " + std::to_string(resp.raw.size()));
  }
  resp.len = device_->read(resp.raw.data(), resp.len, timeout.count());
  if (debug_) {
    logInfo << devicePath_ << " RX: " << resp << std::endl;
  }
  resp.decode();
  if (minDelay_ != ModbusTime::zero()) {
    // If the bus needs to be idle after each transaction for
    // a given period of time, sleep here.
    // sleep override
    std::this_thread::sleep_for(minDelay_);
  }
}

std::unique_ptr<UARTDevice> Modbus::makeDevice(
    const std::string& deviceType,
    const std::string& devicePath,
    uint32_t baudrate) {
  std::unique_ptr<UARTDevice> ret;
  if (deviceType == "default") {
    ret = std::make_unique<UARTDevice>(devicePath, baudrate);
  } else if (deviceType == "AspeedRS485") {
    ret = std::make_unique<AspeedRS485Device>(devicePath, baudrate);
  } else if (deviceType == "LocalEcho") {
    ret = std::make_unique<LocalEchoUARTDevice>(devicePath, baudrate);
  } else {
    throw std::runtime_error("Unknown device type: " + deviceType);
  }
  return ret;
}

bool Modbus::openDevice() {
  try {
    device_->open();
    return true;
  } catch (std::exception&) {
    // UARTDevice::open() can fail after it opened the fd. Close it so the
    // device does not look present without its attributes set.
    device_->close();
    return false;
  }
}

void Modbus::closeDevice() {
  device_->close();
}

void Modbus::healthCheck() {
  if (!isPresent()) {
    std::unique_lock lck(deviceMutex_);
    if (openDevice()) {
      logInfo << devicePath_ << " recovered successfully" << std::endl;
    }
  } else if (!device_->exists()) {
    std::unique_lock lck(deviceMutex_);
    logError << devicePath_ << " no longer exists starting recovery"
             << std::endl;
    closeDevice();
  }
}

void Modbus::initialize(const json& j) {
  std::unique_lock lck(deviceMutex_);
  j.at("device_path").get_to(devicePath_);
  j.at("baudrate").get_to(defaultBaudrate_);
  std::string deviceType = j.value("device_type", "default");
  debug_ = j.value("debug", false);

  defaultTimeout_ = ModbusTime(j.value("default_timeout", 300));
  minDelay_ = ModbusTime(j.value("min_delay", 0));
  healthCheckInterval_ = std::chrono::seconds(
      j.value("health_check_interval", healthCheckInterval_.count()));
  ignoredAddrs_ = j.value("ignored_addrs", std::set<uint8_t>{});
  device_ = makeDevice(deviceType, devicePath_, defaultBaudrate_);
  if (j.contains("port")) {
    port_ = j["port"].get<uint8_t>();
  }
  if (!openDevice()) {
    logError << devicePath_ << " open failed. starting recovery" << std::endl;
  }
  healthCheckThread_ = std::make_unique<PollThread<Modbus>>(
      &Modbus::healthCheck, this, healthCheckInterval_);
  healthCheckThread_->start();
}

} // namespace rackmon
