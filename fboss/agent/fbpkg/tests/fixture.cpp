// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/fbpkg/tests/fixture_lib.h"

int main() {
  return fboss_dwp_fixture_answer() == 42 ? 0 : 1;
}
