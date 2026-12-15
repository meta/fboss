# Copyright Meta Platforms, Inc. and affiliates.
# @noautodeps
"""Tests for SaiTestRunner."""

import json
from unittest.mock import MagicMock, patch

import pytest
from fboss_test_runner.errors import TestRunnerUsageError
from fboss_test_runner.runners.sai_test_runner import (
    SAI_HW_KNOWN_BAD_TESTS,
    SAI_UNSUPPORTED_TESTS,
    SaiTestRunner,
)
from fboss_test_runner.tier_selection import TestMetadataRule, TestProfile, TestTier


@pytest.fixture
def sai_runner():
    return SaiTestRunner()


def _make_args(**overrides):
    args = MagicMock()
    args.mgmt_if = "eth0"
    args.platform_mapping_override_path = None
    args.known_bad_tests_file = None
    args.unsupported_tests_file = None
    args.profile = None
    for k, v in overrides.items():
        setattr(args, k, v)
    return args


def _rule(pattern: str, tier: TestTier, profile: TestProfile) -> TestMetadataRule:
    return TestMetadataRule(
        test_name_pattern=pattern,
        tier=tier,
        profiles=(profile,),
    )


class TestSaiReplayerLoggingFlags:
    def test_path_set_emits_five_flags_in_order(self, sai_runner):
        flags = sai_runner._get_sai_replayer_logging_flags("/tmp/replay.log")
        assert flags == [
            "--enable-replayer",
            "--enable_get_attr_log",
            "--enable_packet_log",
            "--sai-log",
            "/tmp/replay.log",
        ]

    def test_path_none_returns_empty(self, sai_runner):
        assert sai_runner._get_sai_replayer_logging_flags(None) == []


class TestRunArgsPlatformMappingOverride:
    def test_omits_override_when_unset(self, sai_runner):
        with patch.object(sai_runner, "args", new=_make_args()):
            args_list = sai_runner._get_test_run_args("conf.yaml")
        assert args_list == ["--config", "conf.yaml", "--mgmt-if", "eth0"]

    def test_appends_override_when_set(self, sai_runner):
        with patch.object(
            sai_runner,
            "args",
            new=_make_args(platform_mapping_override_path="/tmp/pm.json"),
        ):
            args_list = sai_runner._get_test_run_args("conf.yaml")
        idx = args_list.index("--platform_mapping_override_path")
        assert args_list[idx + 1] == "/tmp/pm.json"


class TestDefaultTestsFiles:
    # Only assert the default files wire through; the override / fallback /
    # missing-file resolution logic is covered by TestResolveTestsFile in
    # test_test_runner. Mock os.path.exists so the default resolves.
    _EXISTS = "fboss_test_runner.runners.test_runner.os.path.exists"

    def test_known_bad_default_file(self, sai_runner):
        with (
            patch.object(sai_runner, "args", new=_make_args()),
            patch(self._EXISTS, return_value=True),
        ):
            assert sai_runner._get_known_bad_tests_file() == SAI_HW_KNOWN_BAD_TESTS

    def test_unsupported_default_file(self, sai_runner):
        with (
            patch.object(sai_runner, "args", new=_make_args()),
            patch(self._EXISTS, return_value=True),
        ):
            assert sai_runner._get_unsupported_tests_file() == SAI_UNSUPPORTED_TESTS


class TestTierFiltering:
    @staticmethod
    def _write_metadata(tmp_path, rules):
        path = tmp_path / "sai_test_metadata.json"
        path.write_text(
            json.dumps(
                {
                    "rules": [
                        {
                            "testNamePattern": rule.test_name_pattern,
                            "tier": rule.tier.value,
                            "requiredCapabilities": [
                                capability.value
                                for capability in rule.required_capabilities
                            ],
                            "profiles": [profile.value for profile in rule.profiles],
                        }
                        for rule in rules
                    ]
                }
            )
        )
        return str(path)

    def test_expands_tier_patterns_with_gtest_and_intersects_candidates(
        self, sai_runner, tmp_path
    ):
        metadata = self._write_metadata(
            tmp_path,
            [
                _rule("*Route*", TestTier.T0, TestProfile.TRADITIONAL),
                _rule("*Vlan*", TestTier.T0, TestProfile.TRADITIONAL),
                _rule("*Acl*", TestTier.T1, TestProfile.TRADITIONAL),
            ],
        )
        candidates = ["Other.Test", "HwVlanTest.Add", "HwRouteTest.Add"]
        with (
            patch.object(sai_runner, "args", new=_make_args()),
            patch.object(sai_runner, "_get_tier_metadata_file", return_value=metadata),
            patch.object(
                sai_runner,
                "_list_tests_to_run",
                return_value=["HwRouteTest.Add", "HwVlanTest.Add"],
            ) as expand_patterns,
        ):
            selected = sai_runner._filter_tests_for_tier(candidates, TestTier.T0)

        expand_patterns.assert_called_once_with("*Route*:*Vlan*")
        assert selected == ["HwVlanTest.Add", "HwRouteTest.Add"]

    def test_maps_scale_up_profile(self, sai_runner, tmp_path):
        metadata = self._write_metadata(
            tmp_path,
            [
                _rule("Traditional.*", TestTier.T0, TestProfile.TRADITIONAL),
                _rule("ScaleUp.*", TestTier.T0, TestProfile.SCALE_UP),
            ],
        )
        with (
            patch.object(sai_runner, "args", new=_make_args(profile="s")),
            patch.object(sai_runner, "_get_tier_metadata_file", return_value=metadata),
            patch.object(
                sai_runner, "_list_tests_to_run", return_value=["ScaleUp.Test"]
            ) as expand_patterns,
        ):
            selected = sai_runner._filter_tests_for_tier(
                ["Traditional.Test", "ScaleUp.Test"], TestTier.T0
            )

        expand_patterns.assert_called_once_with("ScaleUp.*")
        assert selected == ["ScaleUp.Test"]

    def test_rejects_unknown_profile(self, sai_runner, tmp_path):
        metadata = self._write_metadata(tmp_path, [])
        with (
            patch.object(sai_runner, "args", new=_make_args(profile="unknown")),
            patch.object(sai_runner, "_get_tier_metadata_file", return_value=metadata),
            pytest.raises(TestRunnerUsageError, match="profile values 't' and 's'"),
        ):
            sai_runner._filter_tests_for_tier([], TestTier.T0)

    def test_reports_missing_metadata_file(self, sai_runner, tmp_path):
        missing = str(tmp_path / "missing.json")
        with (
            patch.object(sai_runner, "args", new=_make_args()),
            patch.object(sai_runner, "_get_tier_metadata_file", return_value=missing),
            pytest.raises(TestRunnerUsageError, match="Unable to load test metadata"),
        ):
            sai_runner._filter_tests_for_tier([], TestTier.T0)
