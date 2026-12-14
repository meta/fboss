// Copyright 2021-present Facebook. All Rights Reserved.
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <unistd.h>
#include <cstring>
#include "Log.h"

#include "Device.h"

namespace rackmon {

namespace {
static std::error_code sys_error(int err) {
  return std::error_code(err, std::generic_category());
}

static std::error_code sys_error() {
  return sys_error(errno);
}
} // namespace

void Device::open() {
  if (deviceFd_ >= 0) {
    throw std::runtime_error("Device already opened");
  }
  deviceFd_ = ::open(device_.c_str(), O_RDWR | O_NOCTTY);
  if (deviceFd_ < 0) {
    throw std::system_error(sys_error(), "Open of " + device_ + " failed");
  }
}

void Device::close() {
  if (deviceFd_ >= 0) {
    ::close(deviceFd_);
    deviceFd_ = -1;
  }
}

bool Device::exists() {
  return access(device_.c_str(), F_OK) == 0;
}

void Device::closeIfGone(const std::error_code& err) {
  if (err == std::errc::io_error || err == std::errc::no_such_device ||
      err == std::errc::no_such_device_or_address) {
    logError << device_ << " is gone (" << err.message() << "), closing it"
             << std::endl;
    close();
  }
}

void Device::write(const uint8_t* buf, size_t len) {
  int ret = ::write(deviceFd_, buf, len);
  if (ret != static_cast<int>(len)) {
    std::error_code err = sys_error();
    if (ret < 0) {
      closeIfGone(err);
    }
    throw std::system_error(
        err, "Writing " + std::to_string(len) + " to " + device_ + "failed!");
  }
}

void Device::ioctl(unsigned long cmd, void* data) {
  int ret = ::ioctl(deviceFd_, cmd, data);
  if (ret == -1) {
    throw std::system_error(
        sys_error(), "IOCTL " + std::to_string(cmd) + " failed!");
  }
}

int Device::waitRead(int timeoutMs) {
  fd_set fdset;
  struct timeval timeout;
  struct timeval* timeoutPtr = nullptr;
  FD_ZERO(&fdset);
  FD_SET(deviceFd_, &fdset);
  if (timeoutMs > 0) {
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;
    timeoutPtr = &timeout;
  }
  int rc = select(deviceFd_ + 1, &fdset, nullptr, nullptr, timeoutPtr);
  if (rc == -1) {
    throw std::system_error(
        sys_error(), "select returned error for " + device_);
  }
  if (rc == 0) {
    return 0;
  }
  return timeoutMs > 0 ? (timeout.tv_sec * 1000) + (timeout.tv_usec / 1000)
                       : -1;
}

size_t Device::read(uint8_t* buf, size_t exactLen, int timeoutMs) {
  size_t remBytes = exactLen;
  do {
    try {
      timeoutMs = waitRead(timeoutMs);
      if (timeoutMs == 0) {
        // If we did not receive even a single byte,
        // throw a timeout exception. Else return
        // the best effort received bytes to the upper
        // layer
        if (remBytes == exactLen) {
          throw TimeoutException();
        }
        return exactLen - remBytes;
      }
    } catch (std::system_error& e) {
      // Print error and ignore/retry
      logError << e.what() << std::endl;
    }
    int iterReadBytes = ::read(deviceFd_, buf, remBytes);
    if (iterReadBytes < 0) {
      if (errno == EAGAIN) {
        continue;
      }
      std::error_code err = sys_error();
      closeIfGone(err);
      throw std::system_error(err, "read response failure");
    }
    if (iterReadBytes == 0) {
      // The fd was readable but has no data: a hung-up tty reads as EOF.
      closeIfGone(sys_error(EIO));
      throw std::system_error(sys_error(EIO), "read hit EOF on " + device_);
    }
    if (iterReadBytes > static_cast<int>(remBytes)) {
      throw std::system_error(
          sys_error(E2BIG), "Read more than requested bytes");
    }
    remBytes -= iterReadBytes;
    buf += iterReadBytes;
  } while (remBytes > 0);
  return exactLen;
}
} // namespace rackmon
