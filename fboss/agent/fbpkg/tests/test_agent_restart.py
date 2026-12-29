# Copyright (c) Meta Platforms, Inc. and affiliates.

import unittest
from configparser import ConfigParser
from importlib.resources import files


class AgentRestartTest(unittest.TestCase):
    def test_fast_first_restart_and_bounded_crash_loop(self) -> None:
        for path in (
            "wedge_agent.service",
            "multi_switch_agent_scripts/fboss_sw_agent.service",
            "multi_switch_agent_scripts/fboss_hw_agent@.service",
        ):
            with self.subTest(unit=path):
                # Environment may repeat, and systemd specifiers use literal '%'.
                unit = ConfigParser(strict=False, interpolation=None)
                unit.optionxform = lambda optionstr: optionstr
                unit.read_string(files(__package__).joinpath(path).read_text())
                self.assertEqual(unit["Unit"]["StartLimitIntervalSec"], "0")
                service = unit["Service"]
                self.assertEqual(service["Restart"], "always")
                self.assertEqual(service.get("RestartSec"), "100ms")
                self.assertIn("RestartSteps", service)
                self.assertIn("RestartMaxDelaySec", service)
                steps = int(service["RestartSteps"])
                cap = int(service["RestartMaxDelaySec"].removesuffix("s"))
                self.assertGreater(steps, 0)

                # systemd's service_restart_usec_next uses the prior restart count.
                initial = int(service["RestartSec"].removesuffix("ms")) / 1000
                waits = [
                    initial * (cap / initial) ** (n / steps) if n < steps else cap
                    for n in range(22)
                ]
                self.assertEqual(waits[0], 0.1)
                self.assertLess(sum(waits[:5]), 1)
                self.assertLess(sum(waits[:10]), 5)
                self.assertEqual(waits, sorted(waits))
                self.assertLess(waits[19], 30)
                self.assertEqual(waits[20:], [30, 30])
