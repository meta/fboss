// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gflags/gflags.h>

// Shared by the agent and fsdb. Defined once, in its own library, so that
// linking both into one binary does not register the flag twice.
DEFINE_int32(
    stat_publish_interval_ms,
    1000,
    "How frequently to publish thread-local stats back to the "
    "global store. This should generally be less than 1 second.");
