# Copyright (c) Meta Platforms, Inc. and affiliates.

import os
import shutil
import struct
import subprocess
import tempfile
import unittest
import zlib
from pathlib import Path


def dwarf_sections(path: Path) -> tuple[dict[str, bytes], bool]:
    data = path.read_bytes()
    header = struct.unpack_from("<16sHHIQQQIHHHHHH", data)
    if header[0][:5] != b"\x7fELF\x02":
        raise ValueError("Expected an ELF64 fixture")
    sections = [
        struct.unpack_from("<IIQQQQIIQQ", data, header[6] + i * header[11])
        for i in range(header[12])
    ]
    names_section = sections[header[13]]
    names = data[names_section[4] : names_section[4] + names_section[5]]
    result = {}
    compressed = False
    for section in sections:
        name = names[section[0] :].split(b"\x00", 1)[0].decode()
        if not name.startswith(".debug"):
            continue
        payload = data[section[4] : section[4] + section[5]]
        if section[2] & 0x800:
            algorithm, _, size, _ = struct.unpack_from("<IIQQ", payload)
            if algorithm != 1:
                raise ValueError("Expected ELF zlib compression")
            payload = zlib.decompress(payload[24:])
            if len(payload) != size:
                raise ValueError("Incorrect decompressed section size")
            compressed = True
        result[name] = payload
    return result, compressed


def package_files(root: Path) -> dict[str, Path]:
    return {
        str(path.relative_to(root)): path
        for path in root.rglob("*")
        if not path.is_dir() or path.is_symlink()
    }


class CompressedDwpTest(unittest.TestCase):
    def setUp(self) -> None:
        self.original_elf = Path(os.environ["ORIGINAL_ELF"])
        self.compressed_elf = Path(os.environ["COMPRESSED_ELF"])
        self.original_dwp = Path(os.environ["ORIGINAL_DWP"])
        self.compressed_dwp = Path(os.environ["COMPRESSED_DWP"])
        self.original_package = Path(os.environ["ORIGINAL_PACKAGE"])
        self.compressed_package = Path(os.environ["COMPRESSED_PACKAGE"])
        self.nm = os.environ["LLVM_NM"]
        self.symbolizer = os.environ["LLVM_SYMBOLIZER"]

    def test_compression_is_lossless(self) -> None:
        self.assertEqual(
            self.original_elf.read_bytes(), self.compressed_elf.read_bytes()
        )
        original, _ = dwarf_sections(self.original_dwp)
        compressed, has_compression = dwarf_sections(self.compressed_dwp)
        self.assertTrue(original)
        self.assertTrue(has_compression)
        self.assertEqual(original, compressed)

    def test_packaged_layout_and_symbolization(self) -> None:
        original_roots = [
            self.original_package / "fboss_dwp_test.original",
            self.original_package / "fboss_dwp_test.original.debuginfo",
        ]
        compressed_roots = [
            self.compressed_package / "fboss_dwp_test.compressed",
            self.compressed_package / "fboss_dwp_test.compressed.debuginfo",
        ]
        dwp_count = 0
        for old_root, new_root in zip(original_roots, compressed_roots):
            old_files, new_files = package_files(old_root), package_files(new_root)
            self.assertEqual(set(old_files), set(new_files))
            for name, old in old_files.items():
                new = new_files[name]
                if old.is_symlink():
                    self.assertEqual(os.readlink(old), os.readlink(new))
                elif name.endswith(".dwp") and old.stat().st_size:
                    new_sections, new_compressed = dwarf_sections(new)
                    self.assertTrue(new_compressed, name)
                    self.assertEqual(dwarf_sections(old)[0], new_sections)
                    dwp_count += 1
                else:
                    self.assertEqual(old.read_bytes(), new.read_bytes())
        self.assertGreaterEqual(dwp_count, 2)
        subprocess.run([compressed_roots[0] / "binary"], check=True)

        with tempfile.TemporaryDirectory() as temp:
            isolated = Path(temp)
            shutil.copytree(compressed_roots[1], isolated / "symbols", symlinks=True)
            files = package_files(isolated / "symbols")
            self.assertFalse(any(name.endswith(".dwo") for name in files))
            main = self._symbolize(
                files["binary.debuginfo"], files["binary.dwp"], "main"
            )
            self.assertIn("fixture.cpp:", main)
            lib_debug = next(
                path
                for name, path in files.items()
                if "fixture_lib" in name and name.endswith(".debuginfo")
            )
            lib_dwp = next(
                path
                for name, path in files.items()
                if "fixture_lib" in name and name.endswith(".dwp")
            )
            library = self._symbolize(lib_debug, lib_dwp, "fboss_dwp_fixture_answer")
            self.assertIn("fixture_lib.cpp:", library)
            self.assertIn("fboss_dwp_fixture_inline", library)

    def _symbolize(self, binary: Path, dwp: Path, symbol: str) -> str:
        symbols = subprocess.run(
            [self.nm, "--defined-only", "--format=posix", "--print-size", str(binary)],
            capture_output=True,
            text=True,
            check=True,
        ).stdout
        record = next(
            line.split() for line in symbols.splitlines() if line.split()[0] == symbol
        )
        address, size = int(record[2], 16), int(record[3], 16)
        return subprocess.run(
            [
                self.symbolizer,
                "--no-debuginfod",
                f"--obj={binary}",
                f"--dwp={dwp}",
                *[f"0x{address + offset:x}" for offset in range(min(size, 128))],
            ],
            capture_output=True,
            text=True,
            check=True,
        ).stdout
