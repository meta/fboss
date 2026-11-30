import importlib
import pkgutil
from collections.abc import Callable, Iterable, Mapping
from dataclasses import dataclass, field
from types import ModuleType
from typing import Any

from fboss.lib.asic_config_v3.base_generator import BaseAsicConfigGenerator
from fboss.lib.asic_config_v3.paths import AsicConfigPaths, INTERNAL_SUBDIR

GeneratorFactory = Callable[
    [str, str, dict[str, Any], AsicConfigPaths], BaseAsicConfigGenerator
]

# Generator modules are discovered in this package and in its internal
# subpackage. A module takes part by defining ``get_registration()``.
_GENERATORS_PACKAGE = "fboss.lib.asic_config_v3.generators"
_REGISTRATION_FUNCTION = "get_registration"


@dataclass(frozen=True)
class VendorRegistration:
    """Generators contributed by one ASIC vendor module, keyed by ASIC name."""

    asic_vendor: str
    generators: Mapping[str, GeneratorFactory]


@dataclass(frozen=True)
class AsicConfigRegistry:
    """Generators of every packaged vendor module."""

    generators: Mapping[tuple[str, str], GeneratorFactory] = field(default_factory=dict)

    @classmethod
    def from_registrations(
        cls, registrations: Iterable[VendorRegistration]
    ) -> "AsicConfigRegistry":
        generators: dict[tuple[str, str], GeneratorFactory] = {}
        for registration in registrations:
            for asic, factory in registration.generators.items():
                key = (registration.asic_vendor, asic)
                if key in generators:
                    raise ValueError(
                        f"Duplicate generator registered for "
                        f"vendor={key[0]}, asic={key[1]}"
                    )
                generators[key] = factory
        return cls(generators)

    def supports(self, platform_config: dict[str, Any]) -> bool:
        key = (platform_config.get("vendor", ""), platform_config.get("asic", ""))
        return key in self.generators

    def create(
        self,
        platform_name: str,
        variant: str,
        platform_config: dict[str, Any],
        paths: AsicConfigPaths,
    ) -> BaseAsicConfigGenerator:
        vendor = platform_config["vendor"]
        asic = platform_config["asic"]
        factory = self.generators.get((vendor, asic))
        if factory is None:
            raise ValueError(
                f"No generator registered for vendor={vendor}, asic={asic}"
            )
        return factory(platform_name, variant, platform_config, paths)


def _import_optional_package(name: str) -> ModuleType | None:
    try:
        return importlib.import_module(name)
    except ModuleNotFoundError as error:
        if error.name != name:
            raise
        return None


def _generator_modules() -> list[ModuleType]:
    """Import the generator modules packaged with this build.

    The build decides which modules exist: open-source builds contain no
    internal subpackage, while internal builds include every vendor module.
    """
    modules = []
    for package_name in (
        _GENERATORS_PACKAGE,
        f"{_GENERATORS_PACKAGE}.{INTERNAL_SUBDIR}",
    ):
        package = _import_optional_package(package_name)
        if package is None or not hasattr(package, "__path__"):
            continue
        module_names = sorted(
            info.name
            for info in pkgutil.iter_modules(package.__path__)
            if not info.ispkg
        )
        modules.extend(
            importlib.import_module(f"{package_name}.{name}") for name in module_names
        )
    return modules


def load_registry() -> AsicConfigRegistry:
    """Collect the registration of every packaged generator module."""
    registrations = []
    for module in _generator_modules():
        get_registration = getattr(module, _REGISTRATION_FUNCTION, None)
        if get_registration is None:
            continue
        registration = get_registration()
        if not isinstance(registration, VendorRegistration):
            raise TypeError(
                f"{module.__name__}.{_REGISTRATION_FUNCTION}() must return a "
                "VendorRegistration"
            )
        registrations.append(registration)
    return AsicConfigRegistry.from_registrations(registrations)
