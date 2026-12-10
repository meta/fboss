import json
import os
import tempfile
import unittest
from typing import Any

from fboss.lib.asic_config_v3.paths import AsicConfigPaths
from fboss.lib.asic_config_v3.registry import (  # @dep=//fboss/lib/asic_config_v3:vendor_generators
    load_registry,
)
from fboss.lib.asic_config_v3.test.validate_asic_configs_schemas import (
    DEFAULT_PLATFORM_SCHEMA,
    get_validation_targets,
    load_schema_manifests,
    load_schemas,
    SchemaTarget,
)


class SchemaManifestsTest(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.paths = AsicConfigPaths.from_root(self._tmp.name)
        os.makedirs(self.paths.platforms_dir)

    def _write_json(self, path: str, contents: dict[str, Any]) -> str:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            json.dump(contents, f)
        return path

    def _write_manifest(
        self, name: str, contents: dict[str, Any], internal: bool = False
    ) -> None:
        directory = self.paths.schemas_dir
        if internal:
            directory = os.path.join(directory, "facebook")
        self._write_json(os.path.join(directory, name), contents)

    def test_manifests_are_read_from_both_locations(self) -> None:
        self._write_manifest(
            "public.schema_targets.json",
            {
                "asic_vendor": "public_vendor",
                "schema_targets": [
                    {
                        "description": "Public ASICs",
                        "schema": "public.schema.json",
                        "patterns": ["asic_vendors/public_vendor/*/asics/*.json"],
                    }
                ],
            },
        )
        self._write_manifest(
            "internal.schema_targets.json",
            {
                "asic_vendor": "internal_vendor",
                "platform_schemas": {"asic": "facebook/platform.schema.json"},
            },
            internal=True,
        )

        manifests = load_schema_manifests(self.paths)

        self.assertEqual(
            manifests.schema_targets,
            [
                SchemaTarget(
                    "Public ASICs",
                    "public.schema.json",
                    ("asic_vendors/public_vendor/*/asics/*.json",),
                )
            ],
        )
        self.assertEqual(
            manifests.platform_schemas,
            {("internal_vendor", "asic"): "facebook/platform.schema.json"},
        )

    def test_duplicate_platform_schema_is_rejected(self) -> None:
        manifest = {"asic_vendor": "vendor", "platform_schemas": {"asic": "a.json"}}
        self._write_manifest("first.schema_targets.json", manifest)
        self._write_manifest("second.schema_targets.json", manifest, internal=True)
        with self.assertRaisesRegex(ValueError, "declared more than once"):
            load_schema_manifests(self.paths)

    def test_platform_inputs_use_their_vendor_schema(self) -> None:
        self._write_manifest(
            "vendor.schema_targets.json",
            {
                "asic_vendor": "vendor",
                "platform_schemas": {"asic": "facebook/platform.schema.json"},
            },
            internal=True,
        )
        platform_dir = os.path.join(self.paths.platforms_dir, "system")
        internal_input = self._write_json(
            os.path.join(
                platform_dir, "internal/asic_config/facebook/asic_config.json"
            ),
            {"vendor": "vendor", "asic": "asic"},
        )
        other_input = self._write_json(
            os.path.join(platform_dir, "other/asic_config/asic_config.json"),
            {"vendor": "other", "asic": "asic"},
        )

        platform_targets = {
            target.schema: target.files
            for target in get_validation_targets(self.paths)
            if target.description == "Platform configs"
        }

        self.assertEqual(
            platform_targets,
            {
                "facebook/platform.schema.json": [internal_input],
                DEFAULT_PLATFORM_SCHEMA: [other_input],
            },
        )

    def test_every_registered_generator_has_platform_schema(self) -> None:
        paths = AsicConfigPaths.from_root("fboss")
        manifests = load_schema_manifests(paths)
        # ASICs whose platforms use a raw ASIC config, such as NVIDIA Spectrum,
        # have a platform schema but no generator.
        self.assertLessEqual(
            set(load_registry().generators), set(manifests.platform_schemas)
        )

        schemas = load_schemas(paths)
        referenced = {
            *manifests.platform_schemas.values(),
            *(target.schema for target in manifests.schema_targets),
        }
        self.assertEqual(referenced - schemas.keys(), set())
