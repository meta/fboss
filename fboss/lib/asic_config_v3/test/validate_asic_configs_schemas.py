#!/usr/bin/env python3
# pyre-strict

"""
Validate ASIC config JSON files against their JSON schemas.

Usage:
    python3 -m fboss.lib.asic_config_v3.test.validate_asic_configs_schemas \
        --fboss-root /path/to/fboss
"""

import argparse
import glob
import json
import os
import sys
import unittest
from typing import Any, NamedTuple

import jsonschema
from fboss.lib.asic_config_v3.paths import (
    AsicConfigPaths,
    discover_platforms,
    INTERNAL_SUBDIR,
)

try:
    from referencing import Registry, Resource
except ImportError:  # jsonschema releases before the referencing package
    Registry = Resource = None


# Each ASIC vendor declares the schemas for its inputs in a manifest beside the
# schemas, in the schemas directory or its internal subdirectory. Manifests are
# data, so validation never imports the generators.
_MANIFEST_SUFFIX = ".schema_targets.json"
DEFAULT_PLATFORM_SCHEMA = "platform_config.schema.json"


class SchemaTarget(NamedTuple):
    """Config files validated against one schema.

    ``schema`` is relative to the schemas directory and ``patterns`` are globs
    relative to the configs directory.
    """

    description: str
    schema: str
    patterns: tuple[str, ...]


class SchemaManifests(NamedTuple):
    schema_targets: list[SchemaTarget]
    # Schema validating the asic_config.json of platforms using (vendor, asic).
    platform_schemas: dict[tuple[str, str], str]


class ValidationTarget(NamedTuple):
    description: str
    schema: str
    files: list[str]


class ValidationResults(NamedTuple):
    passed: int
    failures: list[str]


# Inputs shared by every ASIC vendor.
_COMMON_SCHEMA_TARGETS: tuple[SchemaTarget, ...] = (
    SchemaTarget(
        "Vendor common configs",
        "vendor_common.schema.json",
        ("asic_vendors/*/*/*_common.json",),
    ),
    SchemaTarget(
        "OCP SAI common config",
        "vendor_common.schema.json",
        ("asic_vendors/common/ocp_sai_common.json",),
    ),
)


def _manifest_paths(paths: AsicConfigPaths) -> list[str]:
    return sorted(
        path
        for directory in (
            paths.schemas_dir,
            os.path.join(paths.schemas_dir, INTERNAL_SUBDIR),
        )
        for path in glob.glob(os.path.join(directory, f"*{_MANIFEST_SUFFIX}"))
    )


def load_schema_manifests(paths: AsicConfigPaths) -> SchemaManifests:
    """Read every vendor's schema manifest."""
    schema_targets: list[SchemaTarget] = []
    platform_schemas: dict[tuple[str, str], str] = {}
    for manifest_path in _manifest_paths(paths):
        with open(manifest_path) as f:
            manifest: dict[str, Any] = json.load(f)
        name = os.path.relpath(manifest_path, paths.schemas_dir)
        vendor = manifest.get("asic_vendor")
        if not isinstance(vendor, str) or not vendor:
            raise ValueError(f"{name}: 'asic_vendor' must be a non-empty string")
        for asic, schema in manifest.get("platform_schemas", {}).items():
            key = (vendor, asic)
            if key in platform_schemas:
                raise ValueError(
                    f"{name}: platform schema for vendor={vendor}, asic={asic} "
                    "is declared more than once"
                )
            platform_schemas[key] = schema
        for target in manifest.get("schema_targets", []):
            schema_targets.append(
                SchemaTarget(
                    target["description"], target["schema"], tuple(target["patterns"])
                )
            )
    return SchemaManifests(schema_targets, platform_schemas)


def _expand(paths: AsicConfigPaths, target: SchemaTarget) -> ValidationTarget:
    files = sorted(
        {
            path
            for pattern in target.patterns
            for path in glob.glob(
                os.path.join(paths.configs_dir, pattern), recursive=True
            )
        }
    )
    return ValidationTarget(target.description, target.schema, files)


def _platform_targets(
    paths: AsicConfigPaths, manifests: SchemaManifests
) -> list[ValidationTarget]:
    """Group open-source and internal platform inputs by their vendor's schema."""
    files_by_schema: dict[str, list[str]] = {}
    for platform in discover_platforms(paths).values():
        key = (platform.config.get("vendor", ""), platform.config.get("asic", ""))
        schema = manifests.platform_schemas.get(key, DEFAULT_PLATFORM_SCHEMA)
        files_by_schema.setdefault(schema, []).append(platform.config_input.path)
    return [
        ValidationTarget("Platform configs", schema, sorted(files))
        for schema, files in sorted(files_by_schema.items())
    ]


def get_validation_targets(paths: AsicConfigPaths) -> list[ValidationTarget]:
    manifests = load_schema_manifests(paths)
    return [
        *(
            _expand(paths, target)
            for target in (*_COMMON_SCHEMA_TARGETS, *manifests.schema_targets)
        ),
        *_platform_targets(paths, manifests),
    ]


def load_schemas(paths: AsicConfigPaths) -> dict[str, dict[str, Any]]:
    """Load every schema, keyed by its path relative to the schemas directory."""
    schemas: dict[str, dict[str, Any]] = {}
    pattern = os.path.join(paths.schemas_dir, "**", "*.schema.json")
    for path in sorted(glob.glob(pattern, recursive=True)):
        with open(path) as f:
            schemas[os.path.relpath(path, paths.schemas_dir)] = json.load(f)
    return schemas


def make_validator(schema: dict[str, Any], schemas: dict[str, dict[str, Any]]) -> Any:
    """Build a validator that resolves references between the schema files."""
    validator_cls = jsonschema.validators.validator_for(schema)
    validator_cls.check_schema(schema)
    if Registry is None or Resource is None:
        resolver = jsonschema.RefResolver.from_schema(
            schema, store={s["$id"]: s for s in schemas.values() if "$id" in s}
        )
        return validator_cls(schema, resolver=resolver)
    registry = Registry().with_resources(
        (s["$id"], Resource.from_contents(s)) for s in schemas.values() if "$id" in s
    )
    return validator_cls(schema, registry=registry)


def validate(validator: Any, config_path: str) -> None:
    with open(config_path) as f:
        config: dict[str, Any] = json.load(f)
    validator.validate(config)


def validate_asic_config_schemas(paths: AsicConfigPaths) -> ValidationResults:
    passed = 0
    failures = []
    schemas = load_schemas(paths)

    for target in get_validation_targets(paths):
        validator = make_validator(schemas[target.schema], schemas)

        files = target.files
        print(f"{target.description} ({target.schema}):")

        if not files:
            print("  No files found.")
            continue

        for path in files:
            name = os.path.relpath(path, paths.configs_dir)
            try:
                validate(validator, path)
                print(f"  {name}: PASSED")
                passed += 1
            except jsonschema.ValidationError as error:
                print(f"  {name}: FAILED - {error.message}")
                failures.append(f"{name}: {error.message}")

        print()

    print(f"{passed} passed, {len(failures)} failed")
    return ValidationResults(passed, failures)


class TestValidateAsicConfigV3Schemas(unittest.TestCase):
    _FBOSS_ROOT = "fboss"

    def test_asic_config_schemas(self) -> None:
        results = validate_asic_config_schemas(
            AsicConfigPaths.from_root(self._FBOSS_ROOT)
        )
        if results.failures:
            self.fail(
                "ASIC config v3 schema validation failed:\n"
                + "\n".join(results.failures)
            )


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--fboss-root",
        type=str,
        required=True,
        help=(
            "Path to the fboss/ source directory itself, for example "
            "/path/to/fbcode/fboss."
        ),
    )
    args = parser.parse_args()
    TestValidateAsicConfigV3Schemas._FBOSS_ROOT = os.path.abspath(args.fboss_root)
    suite = unittest.TestSuite(
        [TestValidateAsicConfigV3Schemas("test_asic_config_schemas")]
    )
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    sys.exit(0 if result.wasSuccessful() else 1)


if __name__ == "__main__":
    main()
