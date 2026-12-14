// Copyright (c) Meta Platforms, Inc. and affiliates.
#include <linux/serial.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <array>
#include <cstring>
#include <iostream>
#include <unordered_map>
#include "Log.h"

#include "UARTDevice.h"

using namespace std::literals;

namespace rackmon {

namespace {
const std::unordered_map<int, speed_t> kSpeedMap = {
    {0, B0},
    {50, B50},
    {110, B110},
    {134, B134},
    {150, B150},
    {200, B200},
    {300, B300},
    {600, B600},
    {1200, B1200},
    {1800, B1800},
    {2400, B2400},
    {4800, B4800},
    {9600, B9600},
    {19200, B19200},
    {38400, B38400},
    {57600, B57600},
    {115200, B115200}};
}

void UARTDevice::open() {
  Device::open();
  setAttribute(true, baudrate_, parity_);
  struct serial_rs485 rs485Conf{};
  /*
   * NOTE: "SER_RS485_RTS_AFTER_SEND" and "SER_RS485_RX_DURING_TX" flags
   * are not handled in kernel 4.1, but they are required in the latest
   * kernel.
   */
  rs485Conf.flags = SER_RS485_ENABLED;
  rs485Conf.flags |= (SER_RS485_RTS_AFTER_SEND | SER_RS485_RX_DURING_TX);

  try {
    ioctl(TIOCSRS485, &rs485Conf);
  } catch (std::exception& ex) {
    logWarn << "Optional Enable RS485 RTS_AFTER_SEND and RX_DURING_TX failed: "
            << ex.what() << std::endl;
  }
}

void UARTDevice::setAttribute(bool readEnable, int baudrate, Parity parity) {
  struct termios tio{};
  cfsetspeed(&tio, kSpeedMap.at(baudrate));
  switch (parity) {
    case Parity::EVEN:
      tio.c_cflag |= PARENB;
      tio.c_cflag &= ~PARODD;
      tio.c_iflag |= INPCK;
      break;
    case Parity::ODD:
      tio.c_cflag |= PARENB;
      tio.c_cflag |= PARODD;
      tio.c_iflag |= INPCK;
      break;
    case Parity::NONE:
      tio.c_cflag &= ~PARENB;
      tio.c_iflag &= ~INPCK;
      break;
    default:
      logInfo << "Invalid parity value" << std::endl;
      break;
  }
  tio.c_cflag |= CLOCAL;
  tio.c_cflag |= CS8;
  if (readEnable) {
    tio.c_cflag |= CREAD;
  }
  tio.c_cc[VMIN] = 1;
  tio.c_cc[VTIME] = 0;

  // Use TCSAFLUSH to force all data to be flushed.
  // We should only be doing this in between reads and writes anyways.
  if (tcsetattr(deviceFd_, TCSAFLUSH, &tio)) {
    throw std::runtime_error("Setting attribute failed");
  }
}

void AspeedRS485Device::waitWrite() {
  int loops;
  const int maxLoops = 10000;
  for (loops = 0; loops < maxLoops; loops++) {
    int lsr;
    ioctl(TIOCSERGETLSR, &lsr);
    if (lsr & TIOCSER_TEMT) {
      break;
    }
  }
  if (loops == maxLoops) {
    logError << "Waited loops: " << loops << '\n';
  }
}

void UARTDevice::write(const uint8_t* buf, size_t len) {
  ::tcflush(deviceFd_, TCIOFLUSH);
  Device::write(buf, len);
}

void AspeedRS485Device::write(const uint8_t* buf, size_t len) {
  // Write with read disabled. Hence we need to do this
  // as fast as possible. So, muck around with the priorities
  // to make sure we get there.
  struct sched_param sp;
  sp.sched_priority = 50;
  pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
  readDisable();
  UARTDevice::write(buf, len);
  waitWrite();
  readEnable();
  pthread_setschedparam(pthread_self(), SCHED_OTHER, &sp);
}

void LocalEchoUARTDevice::write(const uint8_t* buf, size_t len) {
  const int txTimeoutMs = 100;
  UARTDevice::write(buf, len);
  std::array<uint8_t, 256> txCheckBuf;
  size_t readBytes = read(txCheckBuf.data(), len, txTimeoutMs);
  if (readBytes != len) {
    logError << "Expected to read back " << len
             << " bytes but read: " << readBytes << std::endl;
    throw std::runtime_error("Wrote lesser bytes than requested");
  }
  if (memcmp(buf, txCheckBuf.data(), len) != 0) {
    logError << "TX and Echoed buffers do not match" << std::endl;
    throw std::runtime_error("Mismatch in written buffer");
  }
}

} // namespace rackmon
