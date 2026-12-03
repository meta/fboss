# Copyright Meta Platforms, Inc. and affiliates.
# @noautodeps
"""Tests for QsfpTestRunner."""

import json
from unittest.mock import MagicMock, patch

import pytest
from fboss_test_runner.runners.qsfp_test_runner import QSFP_SERVICE_DIR, QsfpTestRunner
from fboss_test_runner.tier_selection import TestCapability


@pytest.fixture
def qsfp_runner():
    return QsfpTestRunner()


def _make_args(**overrides):
    args = MagicMock()
    args.qsfp_config = "/tmp/qsfp.conf"
    args.platform_mapping_override_path = None
    args.bsp_platform_mapping_override_path = None
    args.known_bad_tests_file = None
    args.without_transceivers = False
    args.enable_production_features = None
    args.production_features = None
    for k, v in overrides.items():
        setattr(args, k, v)
    return args


class TestTierCapabilities:
    @pytest.mark.parametrize(
        ("without_transceivers", "expected_capabilities"),
        [
            (False, (TestCapability.TRANSCEIVER,)),
            (True, (TestCapability.EXTERNAL_PHY,)),
        ],
    )
    def test_capabilities_follow_cli_flag(
        self,
        qsfp_runner,
        without_transceivers,
        expected_capabilities,
    ):
        with patch.object(
            qsfp_runner,
            "args",
            new=_make_args(without_transceivers=without_transceivers),
        ):
            assert (
                qsfp_runner._get_available_test_capabilities() == expected_capabilities
            )


class TestRunArgsOverrides:
    def test_no_overrides_only_qsfp_config(self, qsfp_runner):
        with patch.object(qsfp_runner, "args", new=_make_args()):
            args_list = qsfp_runner._get_test_run_args("ignored.conf")
        assert args_list == ["--qsfp-config", "/tmp/qsfp.conf"]

    def test_platform_mapping_override_appended_when_set(self, qsfp_runner):
        with patch.object(
            qsfp_runner,
            "args",
            new=_make_args(platform_mapping_override_path="/tmp/pm.json"),
        ):
            args_list = qsfp_runner._get_test_run_args("ignored.conf")
        idx = args_list.index("--platform_mapping_override_path")
        assert args_list[idx + 1] == "/tmp/pm.json"
        assert "--bsp_platform_mapping_override_path" not in args_list

    def test_both_overrides_appended_when_both_set(self, qsfp_runner):
        with patch.object(
            qsfp_runner,
            "args",
            new=_make_args(
                platform_mapping_override_path="/tmp/pm.json",
                bsp_platform_mapping_override_path="/tmp/bsp.json",
            ),
        ):
            args_list = qsfp_runner._get_test_run_args("ignored.conf")
        pm_idx = args_list.index("--platform_mapping_override_path")
        bsp_idx = args_list.index("--bsp_platform_mapping_override_path")
        assert args_list[pm_idx + 1] == "/tmp/pm.json"
        assert args_list[bsp_idx + 1] == "/tmp/bsp.json"


class TestColdbootCleansQsfpServiceDir:
    def test_invokes_rm_rf_on_qsfp_service_dir(self, qsfp_runner):
        with patch("subprocess.Popen") as mock_popen:
            qsfp_runner._setup_coldboot_test()
        mock_popen.assert_called_once()
        cmd = mock_popen.call_args.args[0]
        assert cmd == ["rm", "-rf", QSFP_SERVICE_DIR]


LIST_PRODUCTION_FEATURE_OUTPUT = """\
[ RUN      ] HwTest.NoFeatures
Feature List: 
[  SKIPPED ] HwTest.NoFeatures (0 ms)
[ RUN      ] HwPrbsTest.Prbs
Feature List: TRANSCEIVER_PRBS
[  SKIPPED ] HwPrbsTest.Prbs (0 ms)
[ RUN      ] HwXphyTest.Xphy
Feature List: EXTERNAL_PHY,TRANSCEIVER_PRBS
[  SKIPPED ] HwXphyTest.Xphy (0 ms)
"""


class TestFilterTestsProductionFeatures:
    """--enable-production-features PLATFORM: keep tests whose declared
    features are all in the platform's platformConfigToFeatureNames entry."""

    def _features_json(self, tmp_path):
        path = tmp_path / "qsfp_features.json"
        path.write_text(
            json.dumps(
                {"platformConfigToFeatureNames": {"meru800bia": ["TRANSCEIVER_PRBS"]}}
            )
        )
        return str(path)

    def test_keeps_tests_whose_features_are_supported(self, qsfp_runner, tmp_path):
        tests = ["HwTest.NoFeatures", "HwPrbsTest.Prbs", "HwXphyTest.Xphy"]
        with (
            patch.object(
                qsfp_runner,
                "args",
                new=_make_args(
                    enable_production_features="meru800bia",
                    production_features=self._features_json(tmp_path),
                ),
            ),
            patch(
                "subprocess.run",
                return_value=MagicMock(
                    returncode=0, stdout=LIST_PRODUCTION_FEATURE_OUTPUT
                ),
            ) as mock_run,
        ):
            kept = qsfp_runner._filter_tests(tests)
        assert kept == ["HwTest.NoFeatures", "HwPrbsTest.Prbs"]
        assert mock_run.call_args.args[0] == [
            "qsfp_hw_test",
            "--list_production_feature",
        ]

    def test_unknown_platform_exits(self, qsfp_runner, tmp_path):
        with (
            patch.object(
                qsfp_runner,
                "args",
                new=_make_args(
                    enable_production_features="not_a_platform",
                    production_features=self._features_json(tmp_path),
                ),
            ),
            pytest.raises(SystemExit),
        ):
            qsfp_runner._filter_tests(["HwPrbsTest.Prbs"])

    @pytest.mark.parametrize(
        ("returncode", "stdout"),
        [
            (1, ""),
            (
                -11,
                LIST_PRODUCTION_FEATURE_OUTPUT.split("[ RUN      ] HwPrbsTest.Prbs")[0],
            ),
        ],
    )
    def test_feature_discovery_failure_raises(
        self, qsfp_runner, tmp_path, returncode, stdout
    ):
        with (
            patch.object(
                qsfp_runner,
                "args",
                new=_make_args(
                    enable_production_features="meru800bia",
                    production_features=self._features_json(tmp_path),
                ),
            ),
            patch(
                "subprocess.run",
                return_value=MagicMock(
                    returncode=returncode,
                    stdout=stdout,
                    stderr="feature listing failed",
                ),
            ),
            pytest.raises(
                RuntimeError, match="Failed to list production features"
            ) as error,
        ):
            qsfp_runner._filter_tests(["HwTest.NoFeatures", "HwXphyTest.Xphy"])
        message = str(error.value)
        assert (
            f"qsfp_hw_test --list_production_feature exited with {returncode}"
            in message
        )
        assert f"Stdout:\n{stdout}" in message
        assert "Stderr:\nfeature listing failed" in message

    @pytest.mark.parametrize(
        "stdout",
        [
            "",
            "Feature List: TRANSCEIVER_PRBS\n",
            LIST_PRODUCTION_FEATURE_OUTPUT.split("[ RUN      ] HwPrbsTest.Prbs")[0],
        ],
        ids=["empty", "malformed", "partial"],
    )
    def test_missing_feature_entries_raise(self, qsfp_runner, tmp_path, stdout):
        with (
            patch.object(
                qsfp_runner,
                "args",
                new=_make_args(
                    enable_production_features="meru800bia",
                    production_features=self._features_json(tmp_path),
                ),
            ),
            patch(
                "subprocess.run",
                return_value=MagicMock(returncode=0, stdout=stdout, stderr=""),
            ),
            pytest.raises(RuntimeError, match="did not report features for") as error,
        ):
            qsfp_runner._filter_tests(
                ["HwTest.NoFeatures", "HwPrbsTest.Prbs", "HwXphyTest.Xphy"]
            )
        message = str(error.value)
        assert "HwPrbsTest.Prbs" in message
        assert "HwXphyTest.Xphy" in message
        assert f"Stdout:\n{stdout}" in message

    def test_no_filter_when_flag_unset(self, qsfp_runner):
        tests = ["HwPrbsTest.Prbs", "HwXphyTest.Xphy"]
        with (
            patch.object(qsfp_runner, "args", new=_make_args()),
            patch("subprocess.run") as mock_run,
        ):
            assert qsfp_runner._filter_tests(tests) == tests
        mock_run.assert_not_called()
