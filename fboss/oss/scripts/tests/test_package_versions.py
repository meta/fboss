# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

import argparse
import base64
import hashlib
import importlib.resources
import json
import os
import subprocess
import tarfile
import tempfile
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest import mock

from fboss.oss.scripts import component_version, package, package_fboss


class PackageVersionsTest(unittest.TestCase):
    def test_runtime_libraries_are_discovered_from_one_declaration(self) -> None:
        plugins = (
            self.root
            / "installed"
            / self._hashed_project("newlib", "test")
            / "lib64/plugins"
        )
        (plugins / "extensions").mkdir(parents=True)
        (plugins / "extensions/metadata.so.1").write_bytes(b"extension")
        (plugins / "extensions/metadata.so").symlink_to("metadata.so.1")
        other = self.root / "installed/otherlib/lib/plugins"
        other.mkdir(parents=True)
        (other / "driver.so").write_bytes(b"driver")
        registry = {
            "newlib": {"plugins": {"NEW_PLUGIN_DIR": "extensions"}},
            "otherlib": {"plugins": {}},
        }

        destination = self._package_runtime_libraries(registry=registry)

        copied = destination / "lib/newlib/plugins/extensions/metadata.so"
        self.assertEqual(copied.read_bytes(), b"extension")
        self.assertFalse(copied.is_symlink())
        self.assertEqual(
            (destination / "lib/otherlib/plugins/driver.so").read_bytes(), b"driver"
        )
        self.assertEqual(
            (destination / "share/extra_library_environment").read_text(),
            "NEW_PLUGIN_DIR=newlib/plugins/extensions\n",
        )

    def test_libyang_discovery_supports_lib_and_lib64(self) -> None:
        for lib in ("lib", "lib64"):
            with self.subTest(lib=lib):
                root = self.root / lib
                plugins = (
                    root
                    / "installed"
                    / self._hashed_project("libyang", "test")
                    / lib
                    / "libyang1"
                )
                (plugins / "extensions").mkdir(parents=True)
                (plugins / "user_types").mkdir()
                (plugins / "extensions/metadata.so").write_bytes(b"extension")

                destination = self._package_runtime_libraries(root=root)

                self.assertEqual(
                    (
                        destination / "lib/libyang/libyang1/extensions/metadata.so"
                    ).read_bytes(),
                    b"extension",
                )
                self.assertEqual(
                    (destination / "share/extra_library_environment")
                    .read_text()
                    .splitlines(),
                    [
                        "LIBYANG_EXTENSIONS_PLUGINS_DIR=libyang/libyang1/extensions",
                        "LIBYANG_USER_TYPES_PLUGINS_DIR=libyang/libyang1/user_types",
                    ],
                )

    def test_runtime_library_paths_work_after_relocation(self) -> None:
        directory = "plugin's $bundle"
        plugins = self.root / "installed/newlib/lib" / directory
        (plugins / "extensions").mkdir(parents=True)
        (plugins / "extensions/metadata.so").write_bytes(b"extension")
        registry = {"newlib": {directory: {"NEW_PLUGIN_DIR": "extensions"}}}
        destination = self._package_runtime_libraries(registry=registry)
        relocated = self.root / "relocated package"
        destination.rename(relocated)

        output = subprocess.check_output(
            [
                "bash",
                "-c",
                'source "$1"; first=$LD_LIBRARY_PATH; source "$1"; test "$first" = "$LD_LIBRARY_PATH" || exit 1; printf "%s\n%s" "$LD_LIBRARY_PATH" "$NEW_PLUGIN_DIR"',
                "_",
                str(relocated / "bin/setup_fboss_env"),
            ],
            env={"PATH": os.environ["PATH"], "LD_LIBRARY_PATH": "/existing"},
            text=True,
        ).splitlines()

        expected = relocated / "lib/newlib" / directory / "extensions"
        self.assertIn(str(expected), output[0].split(":"))
        self.assertIn("/existing", output[0].split(":"))
        self.assertEqual(output[1], str(expected))
        self.assertNotIn(str(destination), output[0])

    def test_unbuilt_runtime_dependencies_are_skipped(self) -> None:
        destination = self._package_runtime_libraries()
        self.assertFalse((destination / "share/extra_library_paths").exists())
        self.assertFalse((destination / "share/extra_library_environment").exists())

    def test_installed_dependency_requires_declared_runtime_directory(self) -> None:
        (
            self.root / "installed" / self._hashed_project("libyang", "test") / "lib"
        ).mkdir(parents=True)

        with self.assertRaisesRegex(
            RuntimeError, "Missing runtime library directory 'libyang1'.*'libyang'"
        ):
            self._package_runtime_libraries()

    def test_different_dependency_with_same_prefix_is_skipped(self) -> None:
        for name in (
            "libyang2",
            "libyang-cpp",
            self._hashed_project("libyang-cpp", "test"),
        ):
            (self.root / "installed" / name / "lib").mkdir(parents=True)

        destination = self._package_runtime_libraries()

        self.assertFalse((destination / "share/extra_library_paths").exists())

    def test_runtime_library_environment_preserves_caller_override(self) -> None:
        plugins = self.root / "installed/newlib/lib/plugins"
        plugins.mkdir(parents=True)
        destination = self._package_runtime_libraries(
            registry={"newlib": {"plugins": {"NEW_PLUGIN_DIR": "."}}}
        )

        value = subprocess.check_output(
            [
                "bash",
                "-c",
                'source "$1"; printf "%s" "$NEW_PLUGIN_DIR"',
                "_",
                str(destination / "bin/setup_fboss_env"),
            ],
            env={"PATH": os.environ["PATH"], "NEW_PLUGIN_DIR": "/custom/plugins"},
            text=True,
        )

        self.assertEqual(value, "/custom/plugins")

    def test_runtime_library_environment_rejects_missing_directory(self) -> None:
        (self.root / "installed/newlib/lib/plugins").mkdir(parents=True)
        with self.assertRaisesRegex(
            ValueError, "Runtime library directory does not exist"
        ):
            self._package_runtime_libraries(
                registry={"newlib": {"plugins": {"NEW_PLUGIN_DIR": "missing"}}}
            )

    def test_runtime_library_discovery_uses_newest_installation(self) -> None:
        for name, timestamp in (("old", 100), ("new", 200)):
            plugins = (
                self.root
                / "installed"
                / self._hashed_project("newlib", name)
                / "lib/plugins"
            )
            plugins.mkdir(parents=True)
            (plugins / "plugin.so").write_bytes(name.encode())
            os.utime(plugins, (timestamp, timestamp))

        destination = self._package_runtime_libraries(
            registry={"newlib": {"plugins": {}}}
        )

        self.assertEqual(
            (destination / "lib/newlib/plugins/plugin.so").read_bytes(), b"new"
        )

    def _hashed_project(self, project: str, salt: str) -> str:
        digest = hashlib.sha256(salt.encode()).digest()
        return project + "-" + base64.urlsafe_b64encode(digest).decode().rstrip("=")

    def _package_runtime_libraries(
        self, root: Path | None = None, registry: dict | None = None
    ) -> Path:
        root = self.root if root is None else root
        registry = (
            package_fboss.PackageFboss.RUNTIME_LIBRARIES
            if registry is None
            else registry
        )
        destination = root / "package"
        for directory in ("bin", "lib", "share"):
            (destination / directory).mkdir(parents=True)
        (destination / "bin/setup_fboss_env").write_bytes(
            importlib.resources.files("fboss.oss.scripts.tests")
            .joinpath("setup_fboss_env")
            .read_bytes()
        )
        packager = package_fboss.PackageFboss.__new__(package_fboss.PackageFboss)
        packager.tmp_dir_name = str(destination)
        packager.scratch_path = str(root)
        with (
            mock.patch.object(packager, "_copy_binaries"),
            mock.patch.object(
                package_fboss.PackageFboss, "RUNTIME_LIBRARIES", registry
            ),
        ):
            packager.run(argparse.Namespace(compress=False))
        return destination

    def test_ci_packager_copies_staged_sdk_resources(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            resources = root / "sdk/res"
            resources.mkdir(parents=True)
            (resources / "firmware.bin").write_bytes(b"firmware")
            staged = root / "installed/sai_impl_staging-test"
            staged.mkdir(parents=True)
            (staged / "res").symlink_to(resources, target_is_directory=True)
            packager = package_fboss.PackageFboss.__new__(package_fboss.PackageFboss)
            packager.scratch_path = str(root)
            destination = root / "package"

            packager._copy_npu_sdk_resources(str(destination))

            copied = destination / "share/npu_sdk/res"
            self.assertFalse(copied.is_symlink())
            self.assertEqual((copied / "firmware.bin").read_bytes(), b"firmware")

    def test_ci_packager_accepts_sdk_without_resources(self) -> None:
        packager = package_fboss.PackageFboss.__new__(package_fboss.PackageFboss)
        with tempfile.TemporaryDirectory() as temp_dir:
            packager.scratch_path = temp_dir
            destination = Path(temp_dir) / "package"
            packager._copy_npu_sdk_resources(str(destination))
            self.assertFalse((destination / "share/npu_sdk").exists())

    def test_ci_packager_without_scratch_path_skips_sdk_lookup(self) -> None:
        packager = package_fboss.PackageFboss.__new__(package_fboss.PackageFboss)
        packager.scratch_path = None
        destination = self.root / "package"
        with mock.patch.object(
            package_fboss.subprocess,
            "check_output",
            side_effect=AssertionError("SDK staging is not a getdeps project"),
        ) as query:
            packager._copy_npu_sdk_resources(str(destination))

        query.assert_not_called()
        self.assertFalse((destination / "share/npu_sdk").exists())

    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.build = self.root / "build"
        self.build.mkdir()
        self.binary = self.build / "fsdb"
        self.binary.write_bytes(b"service payload")
        self.record = {
            "schema": 1,
            "build_target": "fsdb",
            "source_revision": "a" * 40,
            "sha256": hashlib.sha256(b"service payload").hexdigest(),
        }
        component_version.write_if_changed(
            self.build / component_version.RECORD_DIRECTORY / "fsdb.json",
            json.dumps(self.record),
        )

    def test_named_archive_contains_payload_and_declaration(self) -> None:
        archive_path = self.root / "forwarding-stack.tar"
        package.write_tar(str(archive_path), {self.binary: "bin/fsdb"})
        with tarfile.open(archive_path) as archive:
            member = archive.extractfile(component_version.DECLARATION_PATH)
            self.assertIsNotNone(member)
            assert member is not None
            declaration = json.load(member)
            self.assertEqual(declaration["binaries"], {"fsdb": self.record})
            self.assertEqual(
                archive.getmember("bin/fsdb").size, len(b"service payload")
            )

    def test_ci_packager_replaces_binary_and_its_build_record(self) -> None:
        destination = self._package_replacement(with_metadata=True)
        declaration = json.loads(
            (destination / component_version.DECLARATION_PATH).read_text()
        )
        self.assertEqual(
            declaration["binaries"],
            {
                "fsdb": {
                    **self.record,
                    "source_revision": "b" * 40,
                    "sha256": hashlib.sha256(b"new service payload").hexdigest(),
                }
            },
        )

    def test_ci_packager_omits_metadata_for_legacy_replacement(self) -> None:
        destination = self._package_replacement(with_metadata=False)
        self.assertFalse((destination / component_version.DECLARATION_PATH).exists())

    def _package_replacement(self, with_metadata: bool) -> Path:
        second_build = self.root / "second_build"
        second_build.mkdir()
        (second_build / "fsdb").write_bytes(b"new service payload")
        second_record = {
            **self.record,
            "source_revision": "b" * 40,
            "sha256": hashlib.sha256(b"new service payload").hexdigest(),
        }
        if with_metadata:
            component_version.write_if_changed(
                second_build / component_version.RECORD_DIRECTORY / "fsdb.json",
                json.dumps(second_record),
            )
        packager = package_fboss.PackageFboss.__new__(package_fboss.PackageFboss)
        destination = self.root / "package"
        (destination / "bin").mkdir(parents=True)
        (destination / "lib").mkdir()
        skipped = [
            "_update_ld_library_path",
            "_copy_npu_sdk_metadata",
            "_copy_run_scripts",
            "_copy_run_configs",
            "_copy_npu_sdk_resources",
            "_copy_configs",
            "_copy_known_bad_tests",
            "_copy_unsupported_tests",
            "_copy_production_features",
            "_copy_completion_scripts",
        ]
        with (
            mock.patch.object(
                packager,
                "_get_dir_for",
                return_value=[str(self.build), str(second_build)],
            ),
            mock.patch.object(packager, "_get_dependency_paths", return_value=set()),
            mock.patch.object(packager, "_sdk_sibling_libs", return_value=set()),
            mock.patch.object(
                packager, "get_fboss_subdirectory", return_value=str(self.root)
            ),
            mock.patch.object(package_fboss, "copy_platform_descriptors"),
            mock.patch.object(package_fboss, "copy_forwarding_stack_configs"),
        ):
            with ExitStack() as stack:
                for method in skipped:
                    stack.enter_context(mock.patch.object(packager, method))
                packager._copy_binaries(str(destination))
        self.assertEqual(
            (destination / "bin" / "fsdb").read_bytes(), b"new service payload"
        )
        self.assertFalse((destination / "bin" / "fsdb.json").exists())
        return destination


if __name__ == "__main__":
    unittest.main()
