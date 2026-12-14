/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 * All rights reserved.
 *
 * This source code is licensed under the BSD-style license found in the
 * LICENSE file in the root directory of this source tree. An additional grant
 * of patent rights can be found in the PATENTS file in the same directory.
 */

#include "fboss/lib/config_loader/ConfigControlFlag.h"

DEFINE_bool(
    fboss_enable_config_control,
    false,
    "Enable ConfigControl and its config loading path at startup");
