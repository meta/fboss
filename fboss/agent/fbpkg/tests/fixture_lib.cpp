// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/fbpkg/tests/fixture_lib.h"

namespace {
__attribute__((always_inline)) inline int fboss_dwp_fixture_inline(int value) {
  return value + 41;
}
} // namespace

extern "C" __attribute__((noinline)) int fboss_dwp_fixture_answer() {
  volatile int value = 1;
  return fboss_dwp_fixture_inline(value);
}
