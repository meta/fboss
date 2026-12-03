#!/usr/bin/env python3
# @noautodeps
# (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

"""Shared helpers for production feature based test selection."""

import json
import subprocess
from collections.abc import Collection

OPT_ARG_PRODUCTION_FEATURES = "--production-features"
OPT_ARG_ENABLE_PRODUCTION_FEATURES = "--enable-production-features"
FEATURE_LIST_PREFIX = "Feature List: "
GTEST_RUN_PREFIX = "[ RUN      ] "


def list_test_production_features(
    test_binary: str, expected_tests: Collection[str]
) -> dict[str, set[str]]:
    """List declared features, requiring a feature entry for each expected test."""
    ret = subprocess.run(
        [test_binary, "--list_production_feature"],
        check=False,
        capture_output=True,
        text=True,
    )
    if ret.returncode != 0:
        raise RuntimeError(
            f"Failed to list production features: {test_binary} "
            f"--list_production_feature exited with {ret.returncode}\n"
            f"Stdout:\n{ret.stdout}\nStderr:\n{ret.stderr}"
        )
    test_features: dict[str, set[str]] = {}
    test = None
    for line in ret.stdout.splitlines():
        if line.startswith(GTEST_RUN_PREFIX):
            test = line[len(GTEST_RUN_PREFIX) :].strip()
        elif line.startswith(FEATURE_LIST_PREFIX) and test is not None:
            test_features[test] = {
                feature.strip()
                for feature in line[len(FEATURE_LIST_PREFIX) :].split(",")
                if feature.strip()
            }
    missing_tests = sorted(set(expected_tests) - test_features.keys())
    if missing_tests:
        raise RuntimeError(
            f"Failed to list production features: {test_binary} "
            f"did not report features for tests: {', '.join(missing_tests)}\n"
            f"Stdout:\n{ret.stdout}\nStderr:\n{ret.stderr}"
        )
    return test_features


def load_platform_production_features(path: str, platform: str) -> set[str] | None:
    """Feature names for ``platform`` from a materialized
    PlatformConfigTo*ProductionFeatures JSON, or None if it is absent."""
    with open(path) as f:
        platform_to_features = json.load(f)["platformConfigToFeatureNames"]
    if platform not in platform_to_features:
        return None
    return set(platform_to_features[platform])
