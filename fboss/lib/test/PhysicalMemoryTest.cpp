/*
 *  Copyright (c) 2018-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#include <fmt/format.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <cstdio>

#include "fboss/lib/test/FakePhysicalMemory.h"

namespace {
// PhysicalMemory locks /tmp/pmem_<addr>_lock. A per-process address keeps that
// file private to this process, so test processes running at the same time
// cannot hold each other's lock.
const uint64_t kFakePhysicalAddr =
    0xfb000000 + (static_cast<uint64_t>(getpid()) << 12);
const uint32_t kFakeSize = 4096;
} // namespace

namespace facebook::fboss {
class PhysicalMemoryTest : public ::testing::Test {
 protected:
  void TearDown() override {
    std::remove(fmt::format("/tmp/pmem_{:x}_lock", kFakePhysicalAddr).c_str());
  }
};

TEST_F(PhysicalMemoryTest, lock) {
  // Check parameters
  EXPECT_THROW(
      FakePhysicalMemory(kFakePhysicalAddr - 1, kFakeSize), std::system_error);
  EXPECT_THROW(
      FakePhysicalMemory(kFakePhysicalAddr, kFakeSize - 1), std::system_error);

  {
    FakePhysicalMemory p1{kFakePhysicalAddr, kFakeSize};
    // a new object w/ the same addr will throw. That depends on flock()
    EXPECT_THROW(
        FakePhysicalMemory(kFakePhysicalAddr, kFakeSize), std::system_error);
    // if it is OK to fail lock, that's fine
    FakePhysicalMemory p2{kFakePhysicalAddr, kFakeSize, false};
  }

  {
    // The previous lock shall be removed when the object was freed
    FakePhysicalMemory p1{kFakePhysicalAddr, kFakeSize};
  }
}

TEST_F(PhysicalMemoryTest, io) {
  auto testIO = [](auto& pm, int step) {
    constexpr auto OFFSET = 100;
    pm.mmap();
    for (auto i = 0; i < 4; i++) {
      pm.write(OFFSET + i * step, OFFSET + i);
    }
    for (auto i = 0; i < 4; i++) {
      EXPECT_EQ(pm.read(OFFSET + i * step), OFFSET + i);
    }
  };

  {
    FakePhysicalMemory8 p8{kFakePhysicalAddr, kFakeSize};
    testIO(p8, sizeof(uint8_t));
  }

  {
    FakePhysicalMemory16 p16{kFakePhysicalAddr, kFakeSize};
    testIO(p16, sizeof(uint16_t));
  }

  {
    FakePhysicalMemory32 p32{kFakePhysicalAddr, kFakeSize};
    testIO(p32, sizeof(uint32_t));
  }
}

} // namespace facebook::fboss
