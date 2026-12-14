import argparse
import os
import sys
from typing import Any

from fboss.lib.asic_config_v3.base_generator import (
    BaseAsicConfigGenerator,
    GeneratedVariant,
    resolve_variant_config,
)
from fboss.lib.asic_config_v3.paths import (
    AsicConfigPaths,
    discover_platforms,
    DiscoveredPlatform,
    INTERNAL_SUBDIR,
    resolve_input,
    ResolvedInput,
)
from fboss.lib.asic_config_v3.registry import (  # @dep=//fboss/lib/asic_config_v3:vendor_generators
    AsicConfigRegistry,
    load_registry,
)

GeneratedAsicConfigs = dict[str, dict[str, GeneratedVariant]]

# A variant whose resolved config names a file under this key is not
# generated: the file is the variant's complete, vendor-provided ASIC config.
# `fboss2 config gen agent` reads it directly and builds the AsicConfigEntry
# from it according to the variant's config_type.
RAW_ASIC_CONFIG_KEY = "raw_asic_config"


def _is_plain_file_name(name: Any) -> bool:
    return (
        isinstance(name, str)
        and name not in ("", ".", "..")
        and os.path.basename(name) == name
        and "\\" not in name
    )


def get_raw_asic_config(
    platform: DiscoveredPlatform, variant: str
) -> ResolvedInput | None:
    """Return the raw ASIC config file of a variant, or None if it is generated.

    The file is resolved in the platform's ``asic_config`` directory or its
    internal subdirectory. A variant can set the key to null to be generated
    even when the platform defaults name a raw ASIC config.
    """
    file_name = resolve_variant_config(platform.config, variant).get(
        RAW_ASIC_CONFIG_KEY
    )
    if file_name is None:
        return None

    name = f"{platform.config.get('platform_name', '')}/{variant}"
    if not _is_plain_file_name(file_name):
        raise ValueError(
            f"{name}: {RAW_ASIC_CONFIG_KEY} must be a plain file name, "
            f"not {file_name!r}"
        )
    resolved = resolve_input(platform.component_dir, file_name)
    if resolved is None or not os.path.isfile(resolved.path):
        raise FileNotFoundError(
            f"{name}: raw ASIC config '{file_name}' not found in "
            f"'{platform.component_dir}' or its '{INTERNAL_SUBDIR}' subdirectory"
        )
    return resolved


def get_generator(
    platform_name: str,
    variant: str,
    platform_config: dict[str, Any],
    paths: AsicConfigPaths,
    *,
    registry: AsicConfigRegistry | None = None,
) -> BaseAsicConfigGenerator:
    """Instantiate the generator registered for the platform's vendor and ASIC."""
    registry = registry or load_registry()
    return registry.create(platform_name, variant, platform_config, paths)


def get_output_dir(
    platform: DiscoveredPlatform, generator: BaseAsicConfigGenerator
) -> str:
    """Return where a variant's artifacts go.

    An artifact built from any internal input, including the platform's own
    ``asic_config.json``, is written to ``generated/facebook/``.
    """
    return platform.output_dir(
        platform.config_input.internal or generator.uses_internal_inputs
    )


def _generate_variant(
    platform_name: str,
    variant: str,
    platform_config: dict[str, Any],
    paths: AsicConfigPaths,
    registry: AsicConfigRegistry,
) -> tuple[BaseAsicConfigGenerator, GeneratedVariant]:
    """Generate one variant while retaining its generator metadata."""
    generator = registry.create(platform_name, variant, platform_config, paths)
    return generator, generator.generate()


def generate_asic_configs(
    paths: AsicConfigPaths, *, registry: AsicConfigRegistry | None = None
) -> GeneratedAsicConfigs:
    """Generate serialized ASIC configs without writing output files.

    Results are keyed first by platform and then by the variant names declared
    in that platform's ``asic_config.json``. Variants with a raw ASIC config
    are omitted; every other variant must have a registered generator.
    """
    registry = registry or load_registry()
    platforms = discover_platforms(paths)
    generated_configs: GeneratedAsicConfigs = {}
    for current_platform in sorted(platforms):
        platform = platforms[current_platform]
        platform_config = platform.config
        generated_configs[current_platform] = {}
        for variant in platform_config.get("variants", {}):
            if get_raw_asic_config(platform, variant) is not None:
                continue
            _, generated = _generate_variant(
                current_platform, variant, platform_config, paths, registry
            )
            generated_configs[current_platform][variant] = generated

    return generated_configs


def get_output_filename(variant: str, extension: str) -> str:
    """Return the generated filename for a named platform variant."""
    if not variant:
        raise ValueError("ASIC config variant names must not be empty")
    return f"{variant}{extension}"


def get_output_files(
    variant: str, extension: str, generated: GeneratedVariant
) -> dict[str, str]:
    """Map serialized ``AsicConfig`` sections to deterministic artifacts.

    A common-only result keeps the existing ``<variant>`` filename. Indexed
    payloads use ``<variant>_<index>``; when both section types exist, the
    common payload uses ``<variant>_common`` to make every section explicit.
    """
    get_output_filename(variant, extension)

    if not generated.npu_entries:
        if generated.common is None:
            raise ValueError(
                f"ASIC config variant '{variant}' generated no common or NPU payloads"
            )
        return {get_output_filename(variant, extension): generated.common}

    # Configo can assemble npuEntries without discovering holes or remapping
    # indices when every generated set follows this invariant.
    indices = sorted(generated.npu_entries)
    if indices != list(range(len(indices))):
        raise ValueError(
            f"ASIC config variant '{variant}' generated non-contiguous NPU "
            f"indices {indices}"
        )

    outputs = {}
    if generated.common is not None:
        outputs[f"{variant}_common{extension}"] = generated.common
    for npu_index in indices:
        outputs[f"{variant}_{npu_index}{extension}"] = generated.npu_entries[npu_index]
    return outputs


def _generate_platform(
    platform_name: str,
    platform: DiscoveredPlatform,
    paths: AsicConfigPaths,
    registry: AsicConfigRegistry,
    clean_output: bool = False,
) -> None:
    """Generate ASIC configs for every variant of a single platform.

    Output files are written to the platform's ``generated`` directory, or its
    ``generated/facebook`` directory for artifacts built from internal inputs.
    Platforms whose (vendor, asic) pair has no registered generator are skipped,
    and so are variants with a raw ASIC config.
    """
    platform_config = platform.config
    variants = [
        variant
        for variant in platform_config.get("variants", {})
        if get_raw_asic_config(platform, variant) is None
    ]
    if not variants:
        print(
            f"Skipping {platform_name} (uses a raw ASIC config)",
            file=sys.stderr,
        )
        return

    if not registry.supports(platform_config):
        vendor = platform_config.get("vendor", "")
        asic = platform_config.get("asic", "")
        print(
            f"Skipping {platform_name} (no generator for vendor={vendor}, asic={asic})",
            file=sys.stderr,
        )
        return

    if clean_output:
        for output_dir in platform.output_dirs:
            _clean_output(output_dir)

    for variant_name in variants:
        display_name = f"{platform_name}/{variant_name}"
        print(f"Generating ASIC config for {display_name}...", file=sys.stderr)

        try:
            generator, generated = _generate_variant(
                platform_name, variant_name, platform_config, paths, registry
            )
            output_dir = get_output_dir(platform, generator)
            outputs = get_output_files(
                variant_name, generator.output_extension, generated
            )
            for output_filename, contents in outputs.items():
                output_path = os.path.join(output_dir, output_filename)
                print(f"Writing to {output_path}", file=sys.stderr)
                os.makedirs(output_dir, exist_ok=True)
                with open(output_path, "w", encoding="utf-8") as f:
                    f.write(contents)

        except Exception as e:
            print(f"Error generating config for {display_name}: {e}", file=sys.stderr)
            raise


def _clean_output(output_dir: str) -> None:
    """Remove previously generated outputs from one output directory."""
    if not os.path.isdir(output_dir):
        return

    for filename in sorted(os.listdir(output_dir)):
        if not filename.endswith((".json", ".yml")):
            continue
        os.remove(os.path.join(output_dir, filename))


def _clean_all_outputs(
    paths: AsicConfigPaths,
    platforms: dict[str, DiscoveredPlatform],
    registry: AsicConfigRegistry,
) -> None:
    """Remove the generated outputs this run owns.

    These are the outputs of every platform with a registered generator, and
    outputs left behind by a deleted platform input. Outputs of a platform
    whose vendor is not in this build are kept.
    """
    for platform_vendor in sorted(os.listdir(paths.platforms_dir)):
        vendor_path = os.path.join(paths.platforms_dir, platform_vendor)
        if not os.path.isdir(vendor_path):
            continue

        for platform_name in sorted(os.listdir(vendor_path)):
            platform = platforms.get(platform_name)
            if platform is not None and not registry.supports(platform.config):
                continue
            generated_dir = os.path.join(
                vendor_path, platform_name, "asic_config", "generated"
            )
            _clean_output(generated_dir)
            _clean_output(os.path.join(generated_dir, INTERNAL_SUBDIR))


def generate_all_asic_configs(
    paths: AsicConfigPaths, *, registry: AsicConfigRegistry | None = None
) -> None:
    """Generate ASIC configs for every discovered platform and variant."""
    registry = registry or load_registry()
    platforms = discover_platforms(paths)
    _clean_all_outputs(paths, platforms, registry)

    for platform_name in sorted(platforms):
        _generate_platform(platform_name, platforms[platform_name], paths, registry)


def generate_single_platform(
    platform_name: str,
    paths: AsicConfigPaths,
    *,
    registry: AsicConfigRegistry | None = None,
) -> None:
    """Generate ASIC configs for a single platform's variants."""
    registry = registry or load_registry()
    platforms = discover_platforms(paths)

    if platform_name not in platforms:
        available = "\n".join(f"  - {p}" for p in sorted(platforms)) or "  (none)"
        raise ValueError(
            f"Unknown platform '{platform_name}'.\nAvailable platforms:\n{available}"
        )

    _generate_platform(
        platform_name, platforms[platform_name], paths, registry, clean_output=True
    )


def main(
    argv: list[str] | None = None, registry: AsicConfigRegistry | None = None
) -> None:
    parser = argparse.ArgumentParser(
        description="Generate asic_config_v3 ASIC config artifacts."
    )
    parser.add_argument(
        "--fboss-root",
        type=str,
        required=True,
        help=(
            "Path to the fboss/ source directory itself, for example "
            "/path/to/fbcode/fboss."
        ),
    )
    parser.add_argument(
        "--platform",
        type=str,
        default=None,
        help=(
            "Generate only this platform (matches a platforms/<vendor>/<name> dir). "
            "Defaults to generating all discovered platforms."
        ),
    )
    args = parser.parse_args(argv)
    paths = AsicConfigPaths.from_root(args.fboss_root)
    registry = registry or load_registry()

    if args.platform:
        generate_single_platform(args.platform, paths, registry=registry)
    else:
        generate_all_asic_configs(paths, registry=registry)


if __name__ == "__main__":
    main()
