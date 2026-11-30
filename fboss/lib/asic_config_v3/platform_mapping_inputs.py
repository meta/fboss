import os

from fboss.lib.asic_config_v3.paths import INTERNAL_SUBDIR
from fboss.lib.platform_mapping_v2.read_files_utils import (
    discover_platform_mapping_inputs,
    PlatformMappingInputs,
)

_MAPPING_SUBDIR = "platform_mapping"


def load_platform_mapping_inputs(platforms_dir: str) -> PlatformMappingInputs:
    """Return open-source and internal platform mapping inputs by name.

    Internal inputs live in ``platform_mapping/facebook/``. A mapping name may
    exist on only one side.
    """
    inputs = discover_platform_mapping_inputs(platforms_dir, _MAPPING_SUBDIR)
    internal_inputs = discover_platform_mapping_inputs(
        platforms_dir, os.path.join(_MAPPING_SUBDIR, INTERNAL_SUBDIR)
    )
    duplicates = sorted(inputs.keys() & internal_inputs.keys())
    if duplicates:
        raise ValueError(
            "Platform mappings exist in both open-source and internal inputs: "
            + ", ".join(duplicates)
        )
    return {**inputs, **internal_inputs}


def is_internal_mapping(inputs: PlatformMappingInputs, name: str) -> bool:
    """Return whether the named mapping comes from an internal input."""
    mapping_input = inputs.get(name)
    if mapping_input is None:
        return False
    return os.path.basename(os.path.normpath(mapping_input.input_dir)) == (
        INTERNAL_SUBDIR
    )
