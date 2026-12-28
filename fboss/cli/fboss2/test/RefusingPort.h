// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#pragma once

#include <folly/SocketAddress.h>
#include <sys/socket.h>
#include <unistd.h>
#include <stdexcept>

namespace facebook::fboss {

// A TCP socket bound to `address` but never listening, so every connect() to
// it is refused at once instead of waiting out a client's connect timeout.
// Port 0 picks a free port.
class RefusingPort {
 public:
  explicit RefusingPort(
      const folly::SocketAddress& address = folly::SocketAddress("::1", 0))
      : fd_{::socket(address.getFamily(), SOCK_STREAM, 0)} {
    sockaddr_storage storage{};
    const auto len = address.getAddress(&storage);
    if (fd_ < 0 ||
        ::bind(fd_, reinterpret_cast<sockaddr*>(&storage), len) != 0) {
      ::close(fd_);
      throw std::runtime_error(
          "cannot bind a TCP socket to " + address.describe());
    }
    bound_.setFromLocalAddress(folly::NetworkSocket::fromFd(fd_));
  }
  ~RefusingPort() {
    ::close(fd_);
  }
  RefusingPort(const RefusingPort&) = delete;
  RefusingPort& operator=(const RefusingPort&) = delete;

  int port() const {
    return bound_.getPort();
  }

 private:
  int fd_;
  folly::SocketAddress bound_;
};

} // namespace facebook::fboss
