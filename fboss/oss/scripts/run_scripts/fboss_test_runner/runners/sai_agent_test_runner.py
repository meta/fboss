#!/usr/bin/env python3
# @noautodeps
# (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

from argparse import ArgumentParser

from fboss_test_runner.constants import (
    OPT_ARG_PLATFORM_MAPPING_OVERRIDE_PATH,
    SAI_AGENT_TEST_KNOWN_BAD_TESTS,
    SAI_AGENT_UNSUPPORTED_TESTS,
    SUB_ARG_AGENT_RUN_MODE,
    SUB_ARG_AGENT_RUN_MODE_MONO,
    SUB_ARG_AGENT_RUN_MODE_MULTI,
    SUB_ARG_NUM_NPUS,
)
from fboss_test_runner.runners.production_features import ProductionFeatureFilterMixin
from fboss_test_runner.runners.test_runner import TestRunner
from fboss_test_runner.runners.utils import run_script
from fboss_test_runner.services import service_utils
from fboss_test_runner.services.fboss_agent_utils import (
    agent_can_warm_boot_file_path,
    cleanup_hw_agent_service,
    FBOSS_WARMBOOT_DIR,
    HW_AGENT_SERVICE_PROD,
    HW_AGENT_TEST_SERVICE_PREFIXES,
    is_agent_running,
    setup_and_start_hw_agent_service,
    SW_AGENT_SERVICE_PROD,
)
from npu_sdk_utils import NPU_HW_AGENT_BINARY

try:
    from fboss_test_runner.services.facebook import horizon_service_utils as horizon
except ImportError:  # Horizon mode is not in the OSS runner.
    horizon = None


class SaiAgentTestRunner(ProductionFeatureFilterMixin, TestRunner):
    def __init__(self) -> None:
        super().__init__()
        self._horizon = None
        self._original_agent_services: list[str] = []
        self._test_phase_started = False

    def add_subcommand_arguments(self, sub_parser: ArgumentParser) -> None:
        super().add_subcommand_arguments(sub_parser)
        self._add_sai_arguments(sub_parser)
        self._add_production_feature_arguments(sub_parser)
        sub_parser.add_argument(
            OPT_ARG_PLATFORM_MAPPING_OVERRIDE_PATH,
            nargs="?",
            type=str,
            help="A file path to a platform mapping JSON file to be used.",
            default=None,
        )
        sub_parser.add_argument(
            SUB_ARG_AGENT_RUN_MODE,
            choices=[
                SUB_ARG_AGENT_RUN_MODE_MONO,
                SUB_ARG_AGENT_RUN_MODE_MULTI,
            ],
            nargs="?",
            default=SUB_ARG_AGENT_RUN_MODE_MULTI,
            help="Specify agent run mode. Default is multi_switch mode.",
        )
        sub_parser.add_argument(
            SUB_ARG_NUM_NPUS,
            choices=[1, 2],
            default=1,
            type=int,
            help="Specify number of npus to run in multi switch mode. Default is 1.",
        )
        if horizon is not None:
            horizon.add_arguments(sub_parser)

    def _get_config_path(self) -> str:
        # TOOO Not available in OSS
        return ""

    def _get_known_bad_tests_file(self) -> str:
        return self._resolve_tests_file(
            self.args.known_bad_tests_file,
            SAI_AGENT_TEST_KNOWN_BAD_TESTS,
            self.KNOWN_BAD_TESTS_LABEL,
        )

    def _get_unsupported_tests_file(self) -> str:
        return self._resolve_tests_file(
            self.args.unsupported_tests_file,
            SAI_AGENT_UNSUPPORTED_TESTS,
            self.UNSUPPORTED_TESTS_LABEL,
        )

    def _get_test_binary_name(self) -> str:
        args = self.args
        if args.agent_run_mode == SUB_ARG_AGENT_RUN_MODE_MONO:
            return "sai_agent_hw_test-sai_impl"

        # Default to multi_switch mode
        return "multi_switch_agent_hw_test"

    def _get_npu_sdk_metadata_binary_name(self) -> str:
        # In multi-switch mode the test binary drives the software agent and
        # does not link the NPU SDK; the separate hardware agent does. The
        # monolithic test binary links the SDK itself.
        if self.args.agent_run_mode == SUB_ARG_AGENT_RUN_MODE_MULTI:
            return NPU_HW_AGENT_BINARY
        return self._get_test_binary_name()

    def _get_sai_replayer_logging_flags(
        self, sai_replayer_log_path: str | None
    ) -> list[str]:
        args = self.args
        if sai_replayer_log_path is None:
            return []
        # Multi switch mode is using hw agent as a service, so the sai replayer logging needs to
        # be enabled in the systemd unit file instead of the test binary flags
        if args.agent_run_mode == SUB_ARG_AGENT_RUN_MODE_MULTI:
            return []
        flags = [
            "--enable-replayer",
            "--enable_get_attr_log",
            "--enable_packet_log",
            "--sai-log",
            sai_replayer_log_path,
        ]
        level = getattr(args, "sai_replayer_sdk_log_level", None)
        if level is not None:
            flags.extend(["--sai_replayer_sdk_log_level", level])
        return flags

    def _get_sai_logging_flags(self) -> list[str]:
        args = self.args
        # Multi switch mode is using hw agent as a service, so the sai replayer logging needs to
        # be enabled in the systemd unit file instead of the test binary flags
        if args.agent_run_mode == SUB_ARG_AGENT_RUN_MODE_MULTI:
            return []
        return ["--enable_sai_log", args.sai_logging]

    def _get_warmboot_check_file(self) -> str:
        args = self.args
        # If it's multi_switch mode, we need to check the warmboot file for SW switch which doesn't
        # have any switch_index
        if args.agent_run_mode == SUB_ARG_AGENT_RUN_MODE_MULTI:
            return agent_can_warm_boot_file_path(switch_index=None)
        # If it's mono mode, we need to check the warmboot file for hw switch which has switch_index
        # as 0
        return agent_can_warm_boot_file_path(switch_index=0)

    def _get_test_run_args(self, conf_file: str) -> list[str]:
        args = self.args
        args_list = [
            "--config",
            conf_file,
            "--mgmt-if",
            args.mgmt_if,
            "--undefok=num_npus_for_testing",
            "--num_npus_for_testing",
            str(args.num_npus),
        ]
        if horizon is not None and self._horizon is not None:
            args_list.extend(horizon.horizon_test_args())
        # Multi switch mode is using hw agent as a service, so the override platform mapping needs
        # to be specified in the systemd unit file instead of the test binary flags
        if (
            args.platform_mapping_override_path is not None
            and args.agent_run_mode == SUB_ARG_AGENT_RUN_MODE_MONO
        ):
            args_list.extend(
                [
                    "--platform_mapping_override_path",
                    args.platform_mapping_override_path,
                ]
            )
        return args_list

    def _setup_run(self, conf_file: str) -> None:
        switch_indexes = list(range(self.args.num_npus))
        services = [SW_AGENT_SERVICE_PROD] + [
            f"{HW_AGENT_SERVICE_PROD}{index}" for index in switch_indexes
        ]
        running = is_agent_running(switch_indexes)
        self._original_agent_services = [
            service for service, active in zip(services, running) if active
        ]
        self._test_phase_started = False
        for service in self._original_agent_services:
            if service_utils.systemctl_stop(service) != 0:
                raise RuntimeError(f"Could not stop existing agent service {service}")
        if horizon is not None:
            self._horizon = horizon.setup_from_args(self.args)

    def _restore_agent_services(self, cold_boot: bool) -> None:
        services = self._original_agent_services
        if not services:
            return
        if cold_boot:
            # Tests share warmboot storage; don't boot normal configs from test state.
            warmboot = Path(FBOSS_WARMBOOT_DIR)
            warmboot.mkdir(parents=True, exist_ok=True)
            for service in services:
                flag = (
                    "sw_cold_boot_once"
                    if service == SW_AGENT_SERVICE_PROD
                    else (
                        "hw_cold_boot_once_"
                        + service.removeprefix(HW_AGENT_SERVICE_PROD)
                    )
                )
                (warmboot / flag).touch()
        failures = {}
        for service in services:
            try:
                status = service_utils.systemctl_start(service)
                if status != 0:
                    failures[service] = f"exit status {status}"
            except OSError as error:
                failures[service] = str(error)
        self._original_agent_services = list(failures)
        if failures:
            details = "; ".join(
                f"{service} ({reason})" for service, reason in failures.items()
            )
            raise RuntimeError(f"Could not restore agent services: {details}")

    def _setup_coldboot_test(self, sai_replayer_log_path: str | None = None) -> None:
        args = self.args
        self._test_phase_started = True
        if args.setup_for_coldboot:
            run_script(args.setup_for_coldboot)
        if horizon is not None and self._horizon is not None:
            horizon.remove_unused_warmboot_state()
        if args.agent_run_mode == SUB_ARG_AGENT_RUN_MODE_MULTI:
            setup_and_start_hw_agent_service(
                switch_indexes=list(range(args.num_npus)),
                fboss_agent_config_path=args.config,
                platform_mapping_override_path=args.platform_mapping_override_path,
                sai_replayer_log_path=sai_replayer_log_path,
                sai_replayer_sdk_log_level=getattr(
                    args, "sai_replayer_sdk_log_level", None
                ),
                is_warm_boot=False,
                cleanup_service_prefixes=HW_AGENT_TEST_SERVICE_PREFIXES,
            )

    def _setup_warmboot_test(self, sai_replayer_log_path: str | None = None) -> None:
        args = self.args
        if args.setup_for_warmboot:
            run_script(args.setup_for_warmboot)
        if args.agent_run_mode == SUB_ARG_AGENT_RUN_MODE_MULTI:
            setup_and_start_hw_agent_service(
                switch_indexes=list(range(args.num_npus)),
                fboss_agent_config_path=args.config,
                platform_mapping_override_path=args.platform_mapping_override_path,
                sai_replayer_log_path=sai_replayer_log_path,
                sai_replayer_sdk_log_level=getattr(
                    args, "sai_replayer_sdk_log_level", None
                ),
                is_warm_boot=True,
                cleanup_service_prefixes=HW_AGENT_TEST_SERVICE_PREFIXES,
            )

    def _end_run(self) -> None:
        try:
            try:
                if (
                    self._test_phase_started
                    and self.args.agent_run_mode == SUB_ARG_AGENT_RUN_MODE_MULTI
                ):
                    cleanup_hw_agent_service(
                        list(range(self.args.num_npus)),
                        service_prefixes=HW_AGENT_TEST_SERVICE_PREFIXES,
                    )
            finally:
                if horizon is not None and self._horizon is not None:
                    horizon.stop_horizon_services()
        finally:
            self._horizon = None
            try:
                self._restore_agent_services(cold_boot=self._test_phase_started)
            finally:
                self._test_phase_started = False

    def _get_production_feature_test_config_options(self) -> set[str]:
        return {self.args.agent_run_mode}

    def _filter_tests(self, tests: list[str]) -> list[str]:
        return self._filter_tests_by_production_features(tests)
