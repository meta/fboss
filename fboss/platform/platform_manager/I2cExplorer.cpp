// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/platform/platform_manager/I2cExplorer.h"

#include <folly/CpuId.h>
#include <folly/FileUtil.h>
#include <folly/String.h>
#include <folly/logging/xlog.h>
#include <algorithm>
#include <filesystem>
#include <stdexcept>

#include "fboss/lib/i2c/I2cDevIo.h"
#include "fboss/platform/platform_manager/Utils.h"

namespace fs = std::filesystem;

namespace {

const re2::RE2 kI2cMuxChannelRegex{"channel-\\d+"};
const re2::RE2 kCpuBusPattern{"CPU_BUS@(\\d+)"};
const re2::RE2 kAmdI2cPlatformDevRegex{"AMDI0010:\\d+"};
constexpr auto kI2cDevCreationWaitSecs = std::chrono::seconds(5);
constexpr auto kCpuI2cBusNumsWaitSecs = 1;

// AMD FireRange DesignWare I2C: ACPI firmware_node/path → CPU_BUS index.
const std::map<std::string, int> kAmdAcpiPathToBusIndex = {
    {R"(\_SB_.I2CA)", 1},
    {R"(\_SB_.I2CB)", 0},
    {R"(\_SB_.I2CC)", 2},
    {R"(\_SB_.I2CD)", 3},
};

// On AMD, CPU_BUS@4 is PIIX4 SMBus port 0.
const re2::RE2 kAmdPiix4AdapterRegex{"SMBus PIIX4 adapter port 0 at .*"};
constexpr auto kAmdPiix4CpuBusName = "CPU_BUS@4";

std::string getI2cAdapterName(const fs::path& busPath) {
  auto nameFile = busPath / "name";
  if (!fs::exists(nameFile)) {
    throw std::runtime_error(
        fmt::format("{} does not exist", nameFile.string()));
  }
  std::string i2cAdapterName{};
  if (!folly::readFile(nameFile.string().c_str(), i2cAdapterName)) {
    throw std::runtime_error(
        fmt::format("Could not read {}", nameFile.string()));
  }
  return folly::trimWhitespace(i2cAdapterName).str();
}

} // namespace

namespace facebook::fboss::platform::platform_manager {

uint16_t I2cExplorer::extractBusNumFromPath(const fs::path& busPath) {
  if (!re2::RE2::FullMatch(busPath.filename().string(), kI2cBusNameRegex)) {
    throw std::runtime_error(
        fmt::format("Invalid path to i2c bus: {}", busPath.string()));
  }
  return folly::to<uint16_t>(
      busPath.string().substr(busPath.string().find_last_of('-') + 1));
}

std::map<std::string, uint16_t> I2cExplorer::getBusNums(
    const std::vector<std::string>& i2cAdaptersFromCpu) {
  // Dispatch to virtual-name resolver when CPU_BUS@ pattern is detected
  if (!i2cAdaptersFromCpu.empty() &&
      re2::RE2::PartialMatch(i2cAdaptersFromCpu[0], kCpuBusPattern)) {
    folly::CpuId cpuId;
    if (cpuId.vendor_amd()) {
      return resolveAmdCpuBusNums(i2cAdaptersFromCpu);
    }
    if (cpuId.vendor_intel()) {
      return resolveIntelCpuBusNums(i2cAdaptersFromCpu);
    }
    throw std::runtime_error(
        "Unsupported CPU vendor detected in CPU_BUS resolution.");
  }

  // Legacy exact-match path
  std::map<std::string, uint16_t> busNums;
  const auto deviceRoot = fs::path("/sys/bus/i2c/devices");
  const int maxRetries = 10;
  for (int attempt = 1; attempt <= maxRetries; attempt++) {
    XLOG(INFO) << "Probing CPU I2C BusNums -- Attempt #" << attempt;
    for (const auto& dirEntry : fs::directory_iterator(deviceRoot)) {
      if (re2::RE2::FullMatch(
              dirEntry.path().filename().string(), kI2cBusNameRegex)) {
        auto i2cAdapterName = getI2cAdapterName(dirEntry.path());
        if (std::find(
                i2cAdaptersFromCpu.begin(),
                i2cAdaptersFromCpu.end(),
                i2cAdapterName) != i2cAdaptersFromCpu.end()) {
          busNums[i2cAdapterName] = extractBusNumFromPath(dirEntry.path());
        }
      }
    }
    if (busNums.size() == i2cAdaptersFromCpu.size()) {
      XLOG(INFO) << "Probed all CPU I2C BusNums";
      return busNums;
    }
    sleep(kCpuI2cBusNumsWaitSecs);
  }
  throw std::runtime_error(
      fmt::format(
          "Failed to get all CPU I2C BusNums over {}s",
          kCpuI2cBusNumsWaitSecs * maxRetries));
}

std::map<std::string, uint16_t> I2cExplorer::resolveAmdCpuBusNums(
    const std::vector<std::string>& i2cAdaptersFromCpu) {
  // AMD FireRange DesignWare I2C buses share identical adapter names, so
  // we identify them by their ACPI firmware_node/path under
  // /sys/devices/platform/AMDI0010:*.
  //   \_SB_.I2CA → CPU_BUS@1
  //   \_SB_.I2CB → CPU_BUS@0
  // PIIX4 SMBus port 0 is identified by adapter name under
  // /sys/bus/i2c/devices.
  const auto platformRoot = fs::path("/sys/devices/platform");
  const auto i2cDeviceRoot = fs::path("/sys/bus/i2c/devices");
  constexpr int maxRetries = 10;
  const bool wantsPiix4 = std::find(
                              i2cAdaptersFromCpu.begin(),
                              i2cAdaptersFromCpu.end(),
                              kAmdPiix4CpuBusName) != i2cAdaptersFromCpu.end();

  std::map<std::string, uint16_t> busNums;

  for (int attempt = 1; attempt <= maxRetries; attempt++) {
    XLOG(INFO) << "Resolving AMD CPU_BUS names -- Attempt #" << attempt;
    busNums.clear();

    for (const auto& dirEntry : fs::directory_iterator(platformRoot)) {
      if (!re2::RE2::FullMatch(
              dirEntry.path().filename().string(), kAmdI2cPlatformDevRegex)) {
        continue;
      }
      auto fwPathFile = dirEntry.path() / "firmware_node" / "path";
      if (!fs::exists(fwPathFile)) {
        continue;
      }
      std::string acpiPath;
      if (!folly::readFile(fwPathFile.string().c_str(), acpiPath)) {
        continue;
      }
      acpiPath = folly::trimWhitespace(acpiPath).str();

      auto it = kAmdAcpiPathToBusIndex.find(acpiPath);
      if (it == kAmdAcpiPathToBusIndex.end()) {
        continue;
      }
      auto virtualName = fmt::format("CPU_BUS@{}", it->second);
      if (std::find(
              i2cAdaptersFromCpu.begin(),
              i2cAdaptersFromCpu.end(),
              virtualName) == i2cAdaptersFromCpu.end()) {
        continue;
      }

      // Find the i2c adapter child (i2c-N) under this platform device.
      for (const auto& child : fs::directory_iterator(dirEntry.path())) {
        if (re2::RE2::FullMatch(
                child.path().filename().string(), kI2cBusNameRegex)) {
          auto busNum = extractBusNumFromPath(child.path());
          XLOG(INFO) << fmt::format(
              "Resolved {} -> i2c-{} (ACPI: {})",
              virtualName,
              busNum,
              acpiPath);
          busNums[virtualName] = busNum;
          break;
        }
      }
    }

    if (wantsPiix4) {
      for (const auto& dirEntry : fs::directory_iterator(i2cDeviceRoot)) {
        if (!re2::RE2::FullMatch(
                dirEntry.path().filename().string(), kI2cBusNameRegex) ||
            !re2::RE2::FullMatch(
                getI2cAdapterName(dirEntry.path()), kAmdPiix4AdapterRegex)) {
          continue;
        }
        auto busNum = extractBusNumFromPath(dirEntry.path());
        XLOG(INFO) << fmt::format(
            "Resolved {} -> i2c-{}", kAmdPiix4CpuBusName, busNum);
        busNums[kAmdPiix4CpuBusName] = busNum;
      }
    }

    if (busNums.size() == i2cAdaptersFromCpu.size()) {
      return busNums;
    }
    sleep(kCpuI2cBusNumsWaitSecs);
  }
  throw std::runtime_error(
      fmt::format(
          "Failed to resolve AMD CPU_BUS names over {}s. "
          "Resolved {}/{} entries",
          kCpuI2cBusNumsWaitSecs * maxRetries,
          busNums.size(),
          i2cAdaptersFromCpu.size()));
}

std::map<std::string, uint16_t> I2cExplorer::resolveIntelCpuBusNums(
    const std::vector<std::string>& i2cAdaptersFromCpu) {
  // One SMBus I801 adapter per unit — only CPU_BUS@0 is valid.
  if (i2cAdaptersFromCpu.size() != 1 || i2cAdaptersFromCpu[0] != "CPU_BUS@0") {
    throw std::runtime_error(
        fmt::format(
            "Invalid i2cAdaptersFromCpu configuration for Intel CPU. "
            "Expected a single 'CPU_BUS@0' entry, got: {}",
            folly::join(", ", i2cAdaptersFromCpu)));
  }

  const auto& name = i2cAdaptersFromCpu[0];

  const auto deviceRoot = fs::path("/sys/bus/i2c/devices");
  constexpr int maxRetries = 10;

  for (int attempt = 1; attempt <= maxRetries; attempt++) {
    XLOG(INFO) << "Resolving virtual CPU_BUS names -- Attempt #" << attempt;
    for (const auto& dirEntry : fs::directory_iterator(deviceRoot)) {
      if (!re2::RE2::FullMatch(
              dirEntry.path().filename().string(), kI2cBusNameRegex)) {
        continue;
      }
      auto adapterName = getI2cAdapterName(dirEntry.path());
      if (adapterName.starts_with("SMBus I801 adapter at")) {
        auto busNum = extractBusNumFromPath(dirEntry.path());
        XLOG(INFO) << fmt::format(
            "Resolved {} -> i2c-{} ({})", name, busNum, adapterName);
        return {{name, busNum}};
      }
    }
    sleep(kCpuI2cBusNumsWaitSecs);
  }
  throw std::runtime_error(
      fmt::format(
          "Failed to resolve CPU_BUS names over {}s. "
          "No adapter matching 'SMBus I801 adapter at' found",
          kCpuI2cBusNumsWaitSecs * maxRetries));
}

bool I2cExplorer::isI2cDevicePresent(uint16_t busNum, const I2cAddr& addr)
    const {
  auto path = fs::path(getDeviceI2cPath(busNum, addr)) / "driver";
  return fs::exists(path) && fs::directory_entry(path).is_symlink();
}

std::optional<std::string> I2cExplorer::getI2cDeviceName(
    uint16_t busNum,
    const I2cAddr& addr) {
  std::string deviceName{};
  auto deviceNameFile = fs::path(getDeviceI2cPath(busNum, addr)) / "name";
  if (!fs::exists(deviceNameFile)) {
    XLOG(ERR) << fmt::format("{} does not exist", deviceNameFile.string());
    return std::nullopt;
  }
  if (!folly::readFile(deviceNameFile.string().c_str(), deviceName)) {
    XLOG(ERR) << fmt::format("Could not read {}", deviceNameFile.string());
    return std::nullopt;
  }
  return folly::trimWhitespace(deviceName).str();
}

void I2cExplorer::setupI2cDevice(
    uint16_t busNum,
    const I2cAddr& addr,
    const std::vector<I2cRegData>& initRegSettings) {
  if (initRegSettings.size() == 0) {
    return;
  }

  auto path = getI2cBusCharDevPath(busNum);
  std::unique_ptr<I2cDevIo> i2cIoHandle = std::make_unique<I2cDevIo>(path);

  for (const auto& regInfo : initRegSettings) {
    int size = regInfo.ioBuf()->size();
    if (size == 0) {
      continue;
    }

    XLOG(INFO) << fmt::format(
        "Setting up i2c device {}-{}. Writing {} bytes at register {}",
        busNum,
        addr.hex4Str(),
        size,
        *regInfo.regOffset());
    const uint8_t* buf = (const uint8_t*)regInfo.ioBuf()->data();
    i2cIoHandle->write(
        addr.raw(), folly::copy(regInfo.regOffset().value()), buf, size);
  }
}

void I2cExplorer::createI2cDevice(
    const std::string& pmUnitScopedName,
    const std::string& deviceName,
    uint16_t busNum,
    const I2cAddr& addr) {
  XLOG(INFO) << fmt::format(
      "Creating i2c device {} ({}) at i2c-{}",
      pmUnitScopedName,
      deviceName,
      busNum);
  if (isI2cDevicePresent(busNum, addr)) {
    auto existingDeviceName = getI2cDeviceName(busNum, addr);
    if (existingDeviceName && existingDeviceName.value() == deviceName) {
      XLOG(INFO) << fmt::format(
          "Device {} ({}) already exists at bus: {}, addr: {}. "
          "Skipping creation.",
          pmUnitScopedName,
          deviceName,
          busNum,
          addr.hex2Str());
      return;
    }
    throw std::runtime_error(
        fmt::format(
            "Creation of i2c device {} ({}) at bus: {}, addr: {} failed. "
            "Another device ({}) is already present",
            pmUnitScopedName,
            deviceName,
            busNum,
            addr.hex2Str(),
            existingDeviceName.value_or("READ_ERROR")));
  }
  // https://www.kernel.org/doc/Documentation/i2c/instantiating-devices
  auto content = fmt::format("{} {}", deviceName, addr.hex2Str());
  auto filepath = fmt::format("/sys/bus/i2c/devices/i2c-{}/new_device", busNum);
  bool written = platformFsUtils_->writeStringToSysfs(content, filepath);
  if (!written) {
    throw std::runtime_error(
        fmt::format(
            "Failed to create i2c device for {} ({}) at bus: {}, addr: {} ; errno: {}",
            pmUnitScopedName,
            deviceName,
            busNum,
            addr.hex2Str(),
            errno));
  }
  if (!Utils().checkDeviceReadiness(
          [&]() -> bool { return isI2cDevicePresent(busNum, addr); },
          fmt::format(
              "I2cDevice at busNum: {} and addr: {} is not yet initialized. Waiting for at most {}s",
              busNum,
              addr.hex4Str(),
              kI2cDevCreationWaitSecs.count()),
          kI2cDevCreationWaitSecs)) {
    throw std::runtime_error(
        fmt::format(
            "Failed to initialize i2c device for {} ({}) at bus: {}, addr: {}",
            pmUnitScopedName,
            deviceName,
            busNum,
            addr.hex2Str()));
  }
  XLOG(INFO) << fmt::format(
      "Created i2c device {} ({}) at {}",
      pmUnitScopedName,
      deviceName,
      getDeviceI2cPath(busNum, addr));
}

std::map<uint16_t, uint16_t> I2cExplorer::getMuxChannelI2CBuses(
    uint16_t busNum,
    const I2cAddr& addr) {
  auto devicePath = fs::path(getDeviceI2cPath(busNum, addr));
  if (!fs::is_directory(devicePath)) {
    throw std::runtime_error(
        fmt::format("{} is not a directory.", devicePath.string()));
  }

  // This is an implementation of
  // find [devicePath] -type l -name channel* -exec readlink -f {} \; |
  // xargs --max-args 1 basename"
  std::map<uint16_t, uint16_t> channelBusNums;
  for (const auto& dirEntry : fs::directory_iterator(devicePath)) {
    if (re2::RE2::FullMatch(
            dirEntry.path().filename().string(), kI2cMuxChannelRegex)) {
      if (!dirEntry.is_symlink()) {
        throw std::runtime_error(
            fmt::format("{} is not a symlink.", dirEntry.path().string()));
      }
      auto channelNum =
          folly::to<uint16_t>(dirEntry.path().filename().string().substr(
              dirEntry.path().filename().string().find_last_of('-') + 1));
      auto channelBusNum =
          extractBusNumFromPath(fs::read_symlink(dirEntry).filename());
      channelBusNums[channelNum] = channelBusNum;
    }
  }
  return channelBusNums;
}

std::string I2cExplorer::getDeviceI2cPath(
    uint16_t busNum,
    const I2cAddr& addr) {
  return fmt::format("/sys/bus/i2c/devices/{}-{}", busNum, addr.hex4Str());
}

std::string I2cExplorer::getI2cBusCharDevPath(uint16_t busNum) {
  return fmt::format("/dev/i2c-{}", busNum);
}
} // namespace facebook::fboss::platform::platform_manager
