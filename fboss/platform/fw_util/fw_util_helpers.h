#pragma once

#include <string>
#include <vector>

namespace facebook::fboss::platform::fw_util {

void checkCmdStatus(const std::vector<std::string>& cmd, int exitStatus);
std::string getUpgradeToolBinaryPath(const std::string& toolName);
void verifySha1sum(
    const std::string& fpd,
    const std::string& configSha1sum,
    const std::string& binaryFile);
std::string toLower(std::string);
std::string getGpioChip(const std::string&);
int parseLibgpiodMajorVersion(const std::string& versionOutput);
int getLibgpiodMajorVersion(const std::string& toolPath);
std::vector<std::string> buildGpiosetCmd(
    int libgpiodMajorVersion,
    const std::string& gpioChip,
    const std::string& pin,
    const std::string& value);
std::vector<std::string> buildGpiogetCmd(
    int libgpiodMajorVersion,
    const std::string& gpioChip,
    const std::string& pin);

} // namespace facebook::fboss::platform::fw_util
