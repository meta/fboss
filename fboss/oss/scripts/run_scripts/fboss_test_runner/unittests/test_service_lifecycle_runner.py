#!/usr/bin/env python3
# @noautodeps
# (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

from __future__ import annotations

from argparse import Namespace
from unittest.mock import call, MagicMock, patch

import pytest
from fboss_test_runner.result_types import GtestResult, GtestStatus, RunOutcome
from fboss_test_runner.runners import sai_agent_test_runner as agents
from fboss_test_runner.runners.service_lifecycle_runner import (
    _AGENT_CONFIG_PATH,
    ServiceLifecycleRunner,
)

_SW_AGENT = "fboss_sw_agent"
_HW_AGENT = "fboss_hw_agent@0"


def _start_args(**overrides) -> Namespace:
    values = {
        "agent_config": "/tmp/input-agent.conf",
        "qsfp_config": "/tmp/qsfp.conf",
        "fsdb_config": None,
        "platform_mapping_override_path": None,
        "bsp_platform_mapping_override_path": None,
        "num_npus": 2,
        "services": None,
    }
    values.update(overrides)
    return Namespace(**values)


class TestStartServices:
    def test_fsdb_does_not_require_agent_or_qsfp_config(self):
        runner = ServiceLifecycleRunner()
        args = _start_args(
            agent_config=None,
            qsfp_config=None,
            services=["fsdb"],
        )

        with (
            patch.object(runner, "_prepare_agent_config") as prepare_config,
            patch.object(runner, "_validate_binaries"),
            patch(
                "fboss_test_runner.runners.service_lifecycle_runner.shutil.copyfile"
            ) as copyfile,
            patch(
                "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_fsdb_service"
            ) as setup_fsdb,
            patch(
                "fboss_test_runner.runners.service_lifecycle_runner.service_utils.systemctl_is_active",
                return_value=True,
            ),
        ):
            assert runner.start(args) == 0

        prepare_config.assert_not_called()
        copyfile.assert_not_called()
        setup_fsdb.assert_called_once()

    def test_managed_agent_requires_config(self):
        with pytest.raises(ValueError, match="--agent-config is required"):
            ServiceLifecycleRunner().start(
                _start_args(
                    agent_config=None,
                    qsfp_config=None,
                    services=["agent"],
                )
            )

    def test_managed_qsfp_requires_config(self):
        with pytest.raises(ValueError, match="--qsfp-config is required"):
            ServiceLifecycleRunner().start(
                _start_args(
                    agent_config=None,
                    qsfp_config=None,
                    services=["qsfp"],
                )
            )

    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.wait_agent_responsive",
        return_value=True,
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.service_utils.systemctl_is_active",
        return_value=True,
    )
    @patch("fboss_test_runner.runners.service_lifecycle_runner.cold_boot_agents")
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_sw_agent_service"
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_hw_agent_service"
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_qsfp_service"
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_fsdb_service"
    )
    @patch.object(ServiceLifecycleRunner, "_prepare_agent_config")
    @patch("fboss_test_runner.runners.service_lifecycle_runner.shutil.copyfile")
    def test_starts_every_service_and_leaves_it_running(
        self,
        copyfile,
        prepare_config,
        setup_fsdb,
        setup_qsfp,
        setup_hw,
        setup_sw,
        cold_boot,
        is_active,
        wait_responsive,
    ):
        prepare_config.return_value = "/tmp/prepared-agent.conf"
        startup = MagicMock()
        startup.attach_mock(setup_fsdb, "fsdb")
        startup.attach_mock(setup_qsfp, "qsfp")
        startup.attach_mock(setup_hw, "hw")
        startup.attach_mock(setup_sw, "sw")
        startup.attach_mock(cold_boot, "cold_boot")

        with patch.object(
            ServiceLifecycleRunner, "_validate_binaries"
        ) as validate_binaries:
            assert ServiceLifecycleRunner().start(_start_args()) == 0

        validate_binaries.assert_called_once_with({"agent", "fsdb", "qsfp"})
        assert [invocation[0] for invocation in startup.mock_calls] == [
            "fsdb",
            "qsfp",
            "hw",
            "sw",
            "cold_boot",
        ]
        copyfile.assert_called_once_with("/tmp/prepared-agent.conf", _AGENT_CONFIG_PATH)
        setup_fsdb.assert_called_once_with(
            fsdb_service_config_path=None, is_warm_boot=False
        )
        setup_qsfp.assert_called_once()
        setup_hw.assert_called_once_with(
            switch_indexes=[0, 1],
            fboss_agent_config_path=_AGENT_CONFIG_PATH,
            platform_mapping_override_path=None,
            is_fsdb_disabled=False,
            is_warm_boot=False,
            hw_agent_service_name="fboss_hw_agent@",
            hw_agent_for_testing=False,
        )
        setup_sw.assert_called_once_with(
            fboss_agent_config_path=_AGENT_CONFIG_PATH,
            is_warm_boot=False,
            sw_agent_service_name="fboss_sw_agent",
        )
        cold_boot.assert_called_once_with(
            [0, 1],
            hw_agent_service_name="fboss_hw_agent@",
            sw_agent_service_name="fboss_sw_agent",
        )
        assert is_active.call_args_list == [
            call("fsdb_service_oss"),
            call("qsfp_service_oss"),
            call("fboss_sw_agent"),
            call("fboss_hw_agent@0"),
            call("fboss_hw_agent@1"),
        ]
        wait_responsive.assert_called_once()

    @patch.object(ServiceLifecycleRunner, "_stop_all")
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.wait_agent_responsive",
        return_value=False,
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.service_utils.systemctl_is_active",
        return_value=True,
    )
    @patch("fboss_test_runner.runners.service_lifecycle_runner.cold_boot_agents")
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_sw_agent_service"
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_hw_agent_service"
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_qsfp_service"
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_fsdb_service"
    )
    @patch.object(ServiceLifecycleRunner, "_prepare_agent_config")
    @patch("fboss_test_runner.runners.service_lifecycle_runner.shutil.copyfile")
    def test_readiness_failure_rolls_back(
        self,
        _copyfile,
        prepare_config,
        _setup_fsdb,
        _setup_qsfp,
        _setup_hw,
        _setup_sw,
        _cold_boot,
        _is_active,
        _wait_responsive,
        stop_all,
    ):
        prepare_config.return_value = "/tmp/prepared-agent.conf"

        with (
            patch.object(ServiceLifecycleRunner, "_validate_binaries"),
            pytest.raises(RuntimeError, match="did not become responsive"),
        ):
            ServiceLifecycleRunner().start(_start_args())

        stop_all.assert_called_once_with(
            [0, 1], services={"agent", "qsfp", "fsdb"}, raise_on_error=False
        )

    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.wait_agent_responsive",
        return_value=True,
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.service_utils.systemctl_is_active",
        return_value=True,
    )
    @patch("fboss_test_runner.runners.service_lifecycle_runner.cold_boot_agents")
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_sw_agent_service"
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_hw_agent_service"
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_qsfp_service"
    )
    @patch(
        "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_fsdb_service"
    )
    @patch("fboss_test_runner.runners.service_lifecycle_runner.cleanup_fsdb_service")
    @patch.object(ServiceLifecycleRunner, "_prepare_agent_config")
    @patch("fboss_test_runner.runners.service_lifecycle_runner.shutil.copyfile")
    def test_starts_only_selected_agent(
        self,
        _copyfile,
        prepare_config,
        cleanup_fsdb,
        setup_fsdb,
        setup_qsfp,
        setup_hw,
        setup_sw,
        cold_boot,
        is_active,
        wait_responsive,
    ):
        prepare_config.return_value = "/tmp/prepared-agent.conf"

        with patch.object(ServiceLifecycleRunner, "_validate_binaries"):
            assert (
                ServiceLifecycleRunner().start(
                    _start_args(qsfp_config=None, services=["agent"])
                )
                == 0
            )

        cleanup_fsdb.assert_not_called()
        setup_fsdb.assert_not_called()
        setup_qsfp.assert_not_called()
        setup_hw.assert_called_once()
        assert setup_hw.call_args.kwargs["is_fsdb_disabled"] is True
        setup_sw.assert_called_once()
        cold_boot.assert_called_once()
        assert is_active.call_args_list == [
            call("fboss_sw_agent"),
            call("fboss_hw_agent@0"),
            call("fboss_hw_agent@1"),
        ]
        wait_responsive.assert_called_once()

    def test_missing_selected_binary_fails_before_start(self):
        with (
            patch(
                "fboss_test_runner.runners.service_lifecycle_runner.service_utils.resolve_binary",
                side_effect=Exception("missing FSDB binary"),
            ),
            patch(
                "fboss_test_runner.runners.service_lifecycle_runner.setup_and_start_fsdb_service"
            ) as setup_fsdb,
            pytest.raises(Exception, match="missing FSDB binary"),
        ):
            ServiceLifecycleRunner().start(
                _start_args(
                    agent_config=None,
                    qsfp_config=None,
                    services=["fsdb"],
                )
            )

        setup_fsdb.assert_not_called()


class TestStopServices:
    def test_stops_every_service_in_reverse_startup_order(self, monkeypatch):
        calls = []
        cleanup_hw = MagicMock(side_effect=lambda *_args, **_kwargs: calls.append("hw"))
        module = "fboss_test_runner.runners.service_lifecycle_runner"
        monkeypatch.setattr(
            f"{module}.cleanup_sw_agent_service", lambda *_: calls.append("sw")
        )
        monkeypatch.setattr(f"{module}.cleanup_hw_agent_service", cleanup_hw)
        monkeypatch.setattr(
            f"{module}.cleanup_qsfp_service", lambda: calls.append("qsfp")
        )
        monkeypatch.setattr(
            f"{module}.cleanup_fsdb_service", lambda: calls.append("fsdb")
        )

        assert ServiceLifecycleRunner().stop(Namespace(num_npus=2, services=None)) == 0
        assert calls == ["sw", "hw", "qsfp", "fsdb"]
        cleanup_hw.assert_called_once_with(
            [0, 1], hw_agent_service_name="fboss_hw_agent@"
        )

    def test_stop_only_selected_services(self, monkeypatch):
        calls = []
        module = "fboss_test_runner.runners.service_lifecycle_runner"
        monkeypatch.setattr(
            f"{module}.cleanup_sw_agent_service", lambda *_: calls.append("sw")
        )
        monkeypatch.setattr(
            f"{module}.cleanup_hw_agent_service", lambda *_: calls.append("hw")
        )
        monkeypatch.setattr(
            f"{module}.cleanup_qsfp_service", lambda: calls.append("qsfp")
        )
        monkeypatch.setattr(
            f"{module}.cleanup_fsdb_service", lambda: calls.append("fsdb")
        )
        assert (
            ServiceLifecycleRunner().stop(Namespace(num_npus=2, services=["qsfp"])) == 0
        )
        assert calls == ["qsfp"]


class _AgentServiceState:
    def __init__(self):
        self.events = []
        self.active = {_SW_AGENT, _HW_AGENT}

    def is_running(self, indexes):
        return [_SW_AGENT in self.active] + [
            f"fboss_hw_agent@{index}" in self.active for index in indexes
        ]

    def stop(self, service):
        self.events.append(("stop", service))
        self.active.discard(service)
        if service == _SW_AGENT:
            self.active.difference_update(
                name for name in list(self.active) if name.startswith("fboss_hw_agent@")
            )
        return 0

    def start(self, service):
        self.events.append(("start", service))
        self.active.add(service)
        return 0

    def start_test_hw(self, **kwargs):
        self.events.append(
            ("start", "test-hw-warm" if kwargs["is_warm_boot"] else "test-hw")
        )

    def cleanup_test_hw(self, *_, **__):
        self.events.append(("cleanup", "test-hw"))

    def execute(self, _config, prefix, test, *_):
        assert not self.active
        self.events.append(("test", prefix))
        return RunOutcome("passed", [GtestResult(prefix + test, GtestStatus.OK, 1)])


@pytest.fixture
def sai_agent_lifecycle(monkeypatch, tmp_path):
    config = tmp_path / "agent.conf"
    config.write_text("{}")
    args = Namespace(
        command="sai_agent",
        config=str(config),
        agent_run_mode="multi_switch",
        num_npus=1,
        coldboot_only=True,
        setup_for_coldboot=None,
        setup_for_warmboot=None,
        platform_mapping_override_path=None,
        simulator=None,
        sai_replayer_logging=None,
        sai_replayer_sdk_log_level=None,
        results_json=None,
        num_warmboot_iterations=1,
    )
    runner = agents.SaiAgentTestRunner()
    runner.args = args
    services = _AgentServiceState()
    warmboot = tmp_path / "warmboot"
    monkeypatch.setattr(agents, "FBOSS_WARMBOOT_DIR", str(warmboot))
    # Discovery/config preparation need device binaries and SDK metadata.
    monkeypatch.setattr(runner, "_prepare_tests", lambda _: ["Example.Pass"])
    monkeypatch.setattr(runner, "_prepare_config_for_run", lambda: str(config))
    monkeypatch.setattr(runner, "_print_output_summary", lambda *_: None)
    monkeypatch.setattr(agents, "is_agent_running", services.is_running)
    monkeypatch.setattr(agents.service_utils, "systemctl_stop", services.stop)
    monkeypatch.setattr(agents.service_utils, "systemctl_start", services.start)
    monkeypatch.setattr(
        agents, "setup_and_start_hw_agent_service", services.start_test_hw
    )
    monkeypatch.setattr(agents, "cleanup_hw_agent_service", services.cleanup_test_hw)
    monkeypatch.setattr(runner, "_run_test_guarded", services.execute)
    return runner, args, services.events, services.active, warmboot


class TestSaiAgentLifecycle:
    @pytest.mark.parametrize("coldboot_only", [True, False])
    def test_cold_phase_clears_state_saved_by_handoff(
        self, monkeypatch, tmp_path, sai_agent_lifecycle, coldboot_only
    ):
        runner, args, events, active, _ = sai_agent_lifecycle
        args.coldboot_only = coldboot_only
        args.fboss_logging = "WARN"
        args.test_run_timeout = 300
        marker = tmp_path / "can_warm_boot"
        stop = agents.service_utils.systemctl_stop

        def stop_existing(service):
            status = stop(service)
            if service == _SW_AGENT:
                marker.write_text("previous config")
            return status

        marker_states = []

        def execute(*_, **__):
            assert not active
            marker_states.append(marker.exists())
            if len(marker_states) == 1:
                assert not marker.exists()
                if not coldboot_only:
                    marker.write_text("prepared config")
                    return b"[ RUN ] Example.Pass\n"
            else:
                assert marker.read_text() == "prepared config"
            return b"[ OK ] Example.Pass (1 ms)\n"

        monkeypatch.setattr(agents.service_utils, "systemctl_stop", stop_existing)
        monkeypatch.setattr(runner, "_get_warmboot_check_file", lambda: str(marker))
        monkeypatch.setattr(runner, "_run_test_guarded", runner._run_test)
        monkeypatch.setattr(runner, "_get_test_run_cmd", lambda *_: ["test-binary"])
        monkeypatch.setattr(agents.subprocess, "check_output", execute)

        assert runner.run_test(args) == 0

        assert marker_states == ([False] if coldboot_only else [False, True])
        assert events[-2:] == [("start", _SW_AGENT), ("start", _HW_AGENT)]
        assert active == {_SW_AGENT, _HW_AGENT}

    @pytest.mark.parametrize("num_npus", [1, 2])
    def test_active_agents_are_handed_off_and_restored(
        self, sai_agent_lifecycle, num_npus
    ):
        runner, args, events, active, warmboot = sai_agent_lifecycle
        args.num_npus = num_npus
        hardware = [f"fboss_hw_agent@{index}" for index in range(num_npus)]
        active.update(hardware)

        assert runner.run_test(args) == 0

        assert events == [("stop", service) for service in [_SW_AGENT, *hardware]] + [
            ("start", "test-hw"),
            ("test", "cold_boot."),
            ("cleanup", "test-hw"),
        ] + [("start", service) for service in [_SW_AGENT, *hardware]]
        assert active == {_SW_AGENT, *hardware}
        assert (warmboot / "sw_cold_boot_once").is_file()
        assert all(
            (warmboot / f"hw_cold_boot_once_{index}").is_file()
            for index in range(num_npus)
        )

    @pytest.mark.parametrize("initially_active", [(), (_SW_AGENT,), (_HW_AGENT,)])
    def test_restores_only_initially_active_services(
        self, sai_agent_lifecycle, initially_active
    ):
        runner, args, events, active, _ = sai_agent_lifecycle
        active.clear()
        active.update(initially_active)

        assert runner.run_test(args) == 0

        assert active == set(initially_active)
        assert [
            service
            for action, service in events
            if action == "start" and service in {_SW_AGENT, _HW_AGENT}
        ] == list(initially_active)

    def test_mono_uses_the_test_binary_without_an_external_hw_service(
        self, sai_agent_lifecycle
    ):
        runner, args, events, active, _ = sai_agent_lifecycle
        args.agent_run_mode = "mono"

        assert runner.run_test(args) == 0

        assert ("start", "test-hw") not in events
        assert ("cleanup", "test-hw") not in events
        assert active == {_SW_AGENT, _HW_AGENT}

    @pytest.mark.parametrize("failure_stage", ["hw_setup", "suite_cleanup"])
    def test_failure_still_cleans_up_and_restores(
        self, monkeypatch, sai_agent_lifecycle, failure_stage
    ):
        runner, args, events, active, _ = sai_agent_lifecycle
        owner, method = (
            (agents, "setup_and_start_hw_agent_service")
            if failure_stage == "hw_setup"
            else (runner, "_on_suite_end")
        )

        def fail(*_, **__):
            raise RuntimeError("test lifecycle failed")

        monkeypatch.setattr(owner, method, fail)
        with pytest.raises(RuntimeError, match="test lifecycle failed"):
            runner.run_test(args)

        assert ("cleanup", "test-hw") in events
        assert events[-2:] == [("start", _SW_AGENT), ("start", _HW_AGENT)]
        assert active == {_SW_AGENT, _HW_AGENT}

    def test_run_setup_failure_restores_without_starting_test_hw(
        self, monkeypatch, sai_agent_lifecycle
    ):
        runner, args, events, active, warmboot = sai_agent_lifecycle
        setup_run = runner._setup_run

        def fail(config):
            setup_run(config)
            raise RuntimeError("Run setup failed")

        monkeypatch.setattr(runner, "_setup_run", fail)
        with pytest.raises(RuntimeError, match="Run setup failed"):
            runner.run_test(args)

        assert ("start", "test-hw") not in events
        assert ("cleanup", "test-hw") not in events
        assert active == {_SW_AGENT, _HW_AGENT}
        assert not warmboot.exists()

    def test_empty_selection_does_not_change_services(
        self, monkeypatch, sai_agent_lifecycle
    ):
        runner, args, events, active, _ = sai_agent_lifecycle
        monkeypatch.setattr(runner, "_prepare_tests", lambda _: [])

        runner.run_test(args)

        assert events == []
        assert active == {_SW_AGENT, _HW_AGENT}

    def test_partial_handoff_failure_restores_original_services(
        self, monkeypatch, sai_agent_lifecycle
    ):
        runner, args, events, active, _ = sai_agent_lifecycle
        stop = agents.service_utils.systemctl_stop
        monkeypatch.setattr(
            agents.service_utils,
            "systemctl_stop",
            lambda name: 1 if name == _HW_AGENT else stop(name),
        )

        with pytest.raises(RuntimeError, match="Could not stop existing agent service"):
            runner.run_test(args)

        assert ("start", "test-hw") not in events
        assert active == {_SW_AGENT, _HW_AGENT}

    @pytest.mark.parametrize(
        "failed_services,raise_start_error",
        [((_HW_AGENT,), False), ((_SW_AGENT, _HW_AGENT), False), ((_HW_AGENT,), True)],
    )
    def test_restore_attempts_all_services_and_retries_only_failures(
        self, monkeypatch, sai_agent_lifecycle, failed_services, raise_start_error
    ):
        runner, args, events, active, _ = sai_agent_lifecycle
        args.num_npus = 2
        hardware_one = "fboss_hw_agent@1"
        active.add(hardware_one)
        original_services = {_SW_AGENT, _HW_AGENT, hardware_one}
        start = agents.service_utils.systemctl_start

        def restore(service):
            if service in failed_services:
                events.append(("start", service))
                if raise_start_error:
                    raise OSError("service start unavailable")
                return 1
            return start(service)

        monkeypatch.setattr(agents.service_utils, "systemctl_start", restore)
        with pytest.raises(
            RuntimeError, match="Could not restore agent services"
        ) as error:
            runner.run_test(args)

        assert events[-3:] == [
            ("start", _SW_AGENT),
            ("start", _HW_AGENT),
            ("start", hardware_one),
        ]
        assert active == original_services - set(failed_services)
        for service in failed_services:
            assert service in str(error.value)

        monkeypatch.setattr(agents.service_utils, "systemctl_start", start)
        previous_attempts = len(events)
        runner._restore_agent_services(cold_boot=True)

        assert events[previous_attempts:] == [
            ("start", service) for service in failed_services
        ]
        assert active == original_services

    def test_warm_boot_keeps_existing_services_stopped_until_end(
        self, monkeypatch, tmp_path, sai_agent_lifecycle
    ):
        runner, args, events, active, _ = sai_agent_lifecycle
        args.coldboot_only = False
        marker = tmp_path / "can_warm_boot"
        marker.touch()
        monkeypatch.setattr(runner, "_get_warmboot_check_file", lambda: str(marker))

        assert runner.run_test(args) == 0

        assert events.count(("stop", _SW_AGENT)) == 1
        assert ("start", "test-hw-warm") in events
        assert events[-2:] == [("start", _SW_AGENT), ("start", _HW_AGENT)]
        assert active == {_SW_AGENT, _HW_AGENT}
