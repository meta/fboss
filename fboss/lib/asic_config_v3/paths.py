# pyre-strict

import json
import os
from dataclasses import dataclass
from typing import Any, NamedTuple

# Meta-internal inputs and artifacts live in this subdirectory, which is not
# exported to the open-source repository. See fboss/configs/README.md.
INTERNAL_SUBDIR = "facebook"

_GENERATED_SUBDIR = "generated"
_PLATFORM_CONFIG_FILENAME = "asic_config.json"


@dataclass(frozen=True)
class AsicConfigPaths:
    fboss_root: str

    @classmethod
    def from_root(cls, fboss_root: str) -> "AsicConfigPaths":
        return cls(os.path.abspath(fboss_root))

    @property
    def module_dir(self) -> str:
        return os.path.join(self.fboss_root, "lib", "asic_config_v3")

    @property
    def schemas_dir(self) -> str:
        return os.path.join(self.module_dir, "schemas")

    @property
    def configs_dir(self) -> str:
        return os.path.join(self.fboss_root, "configs")

    @property
    def asic_vendors_dir(self) -> str:
        return os.path.join(self.configs_dir, "asic_vendors")

    @property
    def platforms_dir(self) -> str:
        return os.path.join(self.configs_dir, "platforms")

    def resolve_asic_family(self, asic_vendor: str, family: str) -> "ResolvedInput":
        """Resolve an ASIC family tree, which is open source or internal as a whole."""
        vendor_dir = os.path.join(self.asic_vendors_dir, asic_vendor)
        resolved = resolve_input(vendor_dir, family)
        if resolved is None:
            raise FileNotFoundError(
                f"ASIC family '{family}' not found in '{vendor_dir}' or "
                f"'{os.path.join(vendor_dir, INTERNAL_SUBDIR)}'"
            )
        return resolved


@dataclass(frozen=True)
class ResolvedInput:
    """An input path and whether it came from an internal subdirectory."""

    path: str
    internal: bool


def resolve_input(directory: str, name: str) -> ResolvedInput | None:
    """Resolve a file or nested tree from its open-source or internal location.

    ``name`` is looked up as ``<directory>/facebook/<name>`` and
    ``<directory>/<name>``. A name may exist on only one side.
    """
    internal_path = os.path.join(directory, INTERNAL_SUBDIR, name)
    public_path = os.path.join(directory, name)
    internal_exists = os.path.exists(internal_path)
    public_exists = os.path.exists(public_path)
    if internal_exists and public_exists:
        raise ValueError(
            f"'{name}' exists in both '{directory}' and "
            f"'{os.path.join(directory, INTERNAL_SUBDIR)}'"
        )
    if internal_exists:
        return ResolvedInput(internal_path, internal=True)
    if public_exists:
        return ResolvedInput(public_path, internal=False)
    return None


class DiscoveredPlatform(NamedTuple):
    """A platform's parsed ``asic_config.json`` and where it was found."""

    config: dict[str, Any]
    config_input: ResolvedInput

    @property
    def component_dir(self) -> str:
        """The platform's ``asic_config`` directory."""
        input_dir = os.path.dirname(self.config_input.path)
        if self.config_input.internal:
            return os.path.dirname(input_dir)
        return input_dir

    def output_dir(self, internal: bool) -> str:
        """Return the generated directory for open-source or internal artifacts."""
        output_dir = os.path.join(self.component_dir, _GENERATED_SUBDIR)
        if internal:
            return os.path.join(output_dir, INTERNAL_SUBDIR)
        return output_dir

    @property
    def output_dirs(self) -> tuple[str, str]:
        """Both locations an artifact of this platform may be written to."""
        return (self.output_dir(internal=False), self.output_dir(internal=True))


def discover_platforms(paths: AsicConfigPaths) -> dict[str, DiscoveredPlatform]:
    """Return each ASIC config v3 platform, keyed by platform name.

    A platform input is ``asic_config/asic_config.json`` or
    ``asic_config/facebook/asic_config.json``, but not both.
    """
    platforms: dict[str, DiscoveredPlatform] = {}
    platform_vendors: dict[str, str] = {}

    if not os.path.isdir(paths.platforms_dir):
        raise FileNotFoundError(
            f"Platform config directory '{paths.platforms_dir}' does not exist"
        )

    for platform_vendor in sorted(os.listdir(paths.platforms_dir)):
        vendor_path = os.path.join(paths.platforms_dir, platform_vendor)
        if not os.path.isdir(vendor_path):
            continue

        for platform_name in sorted(os.listdir(vendor_path)):
            component_dir = os.path.join(vendor_path, platform_name, "asic_config")
            if not os.path.isdir(component_dir):
                continue

            config_input = resolve_input(component_dir, _PLATFORM_CONFIG_FILENAME)
            if config_input is None:
                continue

            if platform_name in platforms:
                raise ValueError(
                    f"Duplicate platform '{platform_name}' found under system vendors "
                    f"'{platform_vendors[platform_name]}' and '{platform_vendor}'"
                )

            with open(config_input.path) as f:
                platform_config: dict[str, Any] = json.load(f)
            platforms[platform_name] = DiscoveredPlatform(platform_config, config_input)
            platform_vendors[platform_name] = platform_vendor

    return platforms
