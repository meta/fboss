import io
import json
import os
import tempfile
import unittest
from typing import Any
from unittest.mock import patch

from fboss.lib.asic_config_v3.gen import (
    generate_asic_configs,
    generate_single_platform,
    get_raw_asic_config,
)
from fboss.lib.asic_config_v3.paths import (
    AsicConfigPaths,
    discover_platforms,
    DiscoveredPlatform,
    ResolvedInput,
)
from fboss.lib.asic_config_v3.registry import AsicConfigRegistry


class RawAsicConfigTest(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.paths = AsicConfigPaths.from_root(self._tmp.name)
        self.component_dir = os.path.join(
            self.paths.platforms_dir, "vendor", "platform", "asic_config"
        )
        os.makedirs(self.component_dir)
        # No generator is registered for any vendor.
        self.registry = AsicConfigRegistry({})

    def _write(self, relative_path: str, contents: str) -> str:
        path = os.path.join(self.component_dir, relative_path)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(contents)
        return path

    def _write_platform(
        self, defaults: dict[str, Any], variants: dict[str, Any] | None = None
    ) -> DiscoveredPlatform:
        config = {
            "platform_name": "platform",
            "vendor": "nvidia",
            "asic": "spectrum4",
            "defaults": defaults,
            "variants": variants or {"default": {}},
        }
        self._write("asic_config.json", json.dumps(config))
        return discover_platforms(self.paths)["platform"]

    def _raw_defaults(self, config_type: str, file_name: str) -> dict[str, Any]:
        return {
            "asic_config_params": {"config_type": config_type},
            "raw_asic_config": file_name,
        }

    def test_variants_resolve_and_override_the_raw_file(self) -> None:
        default_path = self._write("platform.xml", "<root/>\n")
        role_path = self._write("facebook/role.xml", "<role/>\n")
        platform = self._write_platform(
            self._raw_defaults("KEY_VALUE_CONFIG", "platform.xml"),
            {
                "default": {},
                "role": {"raw_asic_config": "role.xml"},
                "generated": {
                    "raw_asic_config": None,
                    "asic_config_params": {"config_type": "YAML_CONFIG"},
                },
            },
        )

        self.assertEqual(
            get_raw_asic_config(platform, "default"),
            ResolvedInput(default_path, internal=False),
        )
        self.assertEqual(
            get_raw_asic_config(platform, "role"),
            ResolvedInput(role_path, internal=True),
        )
        self.assertIsNone(get_raw_asic_config(platform, "generated"))

    def test_invalid_raw_file_is_rejected(self) -> None:
        self._write("platform.xml", "<root/>\n")
        platform = self._write_platform(
            self._raw_defaults("KEY_VALUE_CONFIG", "platform.xml"),
            {
                "path": {"raw_asic_config": "../platform.xml"},
                "missing": {"raw_asic_config": "missing.xml"},
            },
        )

        with self.assertRaisesRegex(ValueError, "must be a plain file name"):
            get_raw_asic_config(platform, "path")
        with self.assertRaisesRegex(FileNotFoundError, "'missing.xml' not found"):
            get_raw_asic_config(platform, "missing")

    def test_raw_variants_are_not_generated(self) -> None:
        self._write("platform.xml", "<root/>\n")
        platform = self._write_platform(
            self._raw_defaults("KEY_VALUE_CONFIG", "platform.xml")
        )

        self.assertEqual(
            generate_asic_configs(self.paths, registry=self.registry),
            {"platform": {}},
        )
        stderr = io.StringIO()
        with patch("sys.stderr", stderr):
            generate_single_platform("platform", self.paths, registry=self.registry)

        self.assertIn("uses a raw ASIC config", stderr.getvalue())
        self.assertFalse(os.path.exists(platform.output_dir(internal=False)))
