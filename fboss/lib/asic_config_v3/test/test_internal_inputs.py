import json
import os
import tempfile
import unittest
from typing import Any

from fboss.lib.asic_config_v3.base_generator import (
    BaseAsicConfigGenerator,
    GeneratedVariant,
)
from fboss.lib.asic_config_v3.gen import (
    generate_all_asic_configs,
    generate_single_platform,
)
from fboss.lib.asic_config_v3.paths import (
    AsicConfigPaths,
    discover_platforms,
    resolve_input,
    ResolvedInput,
)
from fboss.lib.asic_config_v3.platform_mapping_inputs import (
    is_internal_mapping,
    load_platform_mapping_inputs,
)
from fboss.lib.asic_config_v3.registry import (
    AsicConfigRegistry,
    load_registry,
    VendorRegistration,
)


class FixedOutputGenerator(BaseAsicConfigGenerator):
    """Writes the variant name, optionally marking an internal template as used."""

    def __init__(
        self,
        platform_name: str,
        variant: str,
        platform_config: dict[str, Any],
        paths: AsicConfigPaths,
    ) -> None:
        super().__init__(platform_name, variant, platform_config, paths)
        self.uses_internal_inputs = bool(
            self.variant_config.get("uses_internal_template")
        )

    def _apply_settings(self, target: str, settings: dict[str, Any]) -> None:
        pass

    def _validate_apply_target(self, name: str, target: str) -> None:
        pass

    def _validate_apply_value(
        self, name: str, target: str, key: str, value: Any
    ) -> None:
        pass

    def generate(self) -> GeneratedVariant:
        return GeneratedVariant(common=json.dumps({"variant": self.variant}))

    @property
    def output_extension(self) -> str:
        return ".json"


def _registry() -> AsicConfigRegistry:
    return AsicConfigRegistry.from_registrations(
        [VendorRegistration("test_vendor", {"test_asic": FixedOutputGenerator})]
    )


class InternalInputsTest(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.paths = AsicConfigPaths.from_root(self._tmp.name)
        os.makedirs(self.paths.platforms_dir)

    def _write(self, relative_path: str, contents: str = "{}") -> str:
        path = os.path.join(self.paths.configs_dir, relative_path)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(contents)
        return path

    def _write_platform(
        self,
        name: str,
        internal: bool,
        vendor: str = "test_vendor",
        variants: dict[str, Any] | None = None,
    ) -> None:
        subdir = "asic_config/facebook" if internal else "asic_config"
        config = {
            "platform_name": name,
            "vendor": vendor,
            "asic": "test_asic",
            "variants": variants or {"default": {}},
        }
        self._write(
            f"platforms/system/{name}/{subdir}/asic_config.json", json.dumps(config)
        )

    def _generated(self, name: str, internal: bool) -> list[str]:
        output_dir = os.path.join(
            self.paths.platforms_dir, "system", name, "asic_config", "generated"
        )
        if internal:
            output_dir = os.path.join(output_dir, "facebook")
        if not os.path.isdir(output_dir):
            return []
        return sorted(
            filename
            for filename in os.listdir(output_dir)
            if os.path.isfile(os.path.join(output_dir, filename))
        )

    def test_resolve_input_checks_both_locations(self) -> None:
        directory = os.path.join(self.paths.configs_dir, "component")
        self.assertIsNone(resolve_input(directory, "input.json"))

        public_path = self._write("component/input.json")
        self.assertEqual(
            resolve_input(directory, "input.json"),
            ResolvedInput(public_path, internal=False),
        )

        self._write("component/facebook/input.json")
        with self.assertRaisesRegex(ValueError, "exists in both"):
            resolve_input(directory, "input.json")

        os.remove(public_path)
        self.assertEqual(
            resolve_input(directory, "input.json"),
            ResolvedInput(
                os.path.join(directory, "facebook", "input.json"), internal=True
            ),
        )

    def test_asic_family_resolves_internal_tree(self) -> None:
        self._write("asic_vendors/test_vendor/facebook/family/family.json")
        family = self.paths.resolve_asic_family("test_vendor", "family")
        self.assertTrue(family.internal)
        self.assertEqual(
            family.path,
            os.path.join(self.paths.asic_vendors_dir, "test_vendor/facebook/family"),
        )
        with self.assertRaisesRegex(FileNotFoundError, "ASIC family 'missing'"):
            self.paths.resolve_asic_family("test_vendor", "missing")

    def test_discovery_reports_internal_inputs_and_output_dirs(self) -> None:
        self._write_platform("public_platform", internal=False)
        self._write_platform("internal_platform", internal=True)

        platforms = discover_platforms(self.paths)

        self.assertFalse(platforms["public_platform"].config_input.internal)
        internal = platforms["internal_platform"]
        self.assertTrue(internal.config_input.internal)
        component_dir = os.path.join(
            self.paths.platforms_dir, "system", "internal_platform", "asic_config"
        )
        self.assertEqual(internal.component_dir, component_dir)
        self.assertEqual(
            internal.output_dirs,
            (
                os.path.join(component_dir, "generated"),
                os.path.join(component_dir, "generated", "facebook"),
            ),
        )

    def test_platform_input_on_both_sides_is_rejected(self) -> None:
        self._write_platform("platform", internal=False)
        self._write_platform("platform", internal=True)
        with self.assertRaisesRegex(ValueError, "exists in both"):
            discover_platforms(self.paths)

    def test_artifacts_from_internal_inputs_are_internal(self) -> None:
        self._write_platform("public_platform", internal=False)
        self._write_platform("internal_platform", internal=True)
        self._write_platform(
            "internal_template",
            internal=False,
            variants={"default": {}, "rbb": {"uses_internal_template": True}},
        )

        generate_all_asic_configs(self.paths, registry=_registry())

        self.assertEqual(self._generated("public_platform", False), ["default.json"])
        self.assertEqual(self._generated("public_platform", True), [])
        self.assertEqual(self._generated("internal_platform", False), [])
        self.assertEqual(self._generated("internal_platform", True), ["default.json"])
        self.assertEqual(self._generated("internal_template", False), ["default.json"])
        self.assertEqual(self._generated("internal_template", True), ["rbb.json"])

    def test_cleanup_keeps_outputs_of_vendors_missing_from_build(self) -> None:
        self._write_platform("other_vendor", internal=True, vendor="other")
        kept = "platforms/system/other_vendor/asic_config/generated/facebook/a.json"
        self._write(kept)
        abandoned = "platforms/system/deleted/asic_config/generated/facebook/a.json"
        self._write(abandoned)

        generate_all_asic_configs(self.paths, registry=_registry())

        self.assertTrue(os.path.exists(os.path.join(self.paths.configs_dir, kept)))
        self.assertFalse(
            os.path.exists(os.path.join(self.paths.configs_dir, abandoned))
        )

    def test_single_platform_removes_outputs_from_previous_location(self) -> None:
        self._write_platform("platform", internal=True)
        self._write("platforms/system/platform/asic_config/generated/default.json")

        generate_single_platform("platform", self.paths, registry=_registry())

        self.assertEqual(self._generated("platform", False), [])
        self.assertEqual(self._generated("platform", True), ["default.json"])

    def test_duplicate_generator_registrations_are_rejected(self) -> None:
        registration = VendorRegistration(
            "test_vendor", {"test_asic": FixedOutputGenerator}
        )
        with self.assertRaisesRegex(ValueError, "Duplicate generator"):
            AsicConfigRegistry.from_registrations([registration, registration])

    def test_packaged_generators_register_automatically(self) -> None:
        registry = load_registry()
        for asic in ("tomahawk5", "tomahawk6", "jericho3"):
            with self.subTest(asic=asic):
                self.assertTrue(registry.supports({"vendor": "broadcom", "asic": asic}))

    def test_platform_mappings_merge_internal_inputs(self) -> None:
        self._write("platforms/system/public/platform_mapping/static.csv", "")
        self._write(
            "platforms/system/internal/platform_mapping/facebook/static.csv", ""
        )

        inputs = load_platform_mapping_inputs(self.paths.platforms_dir)

        self.assertEqual(set(inputs), {"public", "internal"})
        self.assertFalse(is_internal_mapping(inputs, "public"))
        self.assertTrue(is_internal_mapping(inputs, "internal"))
        self.assertFalse(is_internal_mapping(inputs, "missing"))

        self._write("platforms/system/public/platform_mapping/facebook/static.csv", "")
        with self.assertRaisesRegex(ValueError, "both open-source and internal"):
            load_platform_mapping_inputs(self.paths.platforms_dir)
