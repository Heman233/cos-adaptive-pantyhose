from __future__ import annotations

from pathlib import Path
import hashlib
import json
import os
import re
import unittest
import zipfile


WORKSPACE = Path(__file__).resolve().parents[1]
PLUGIN_RELATIVE = Path("SKSE/Plugins/CosAdaptivePantyhose.dll")
DEFAULT_BUILD_PRESET = "msvc-flatrim-release"
RUNTIME_MARKER = "CosAdaptivePantyhose runtime family: SE+AE"


def project_version() -> str:
    cmake = (WORKSPACE / "CMakeLists.txt").read_text(encoding="utf-8")
    match = re.search(
        r"project\s*\(\s*CosAdaptivePantyhose\s+VERSION\s+(\d+\.\d+\.\d+)",
        cmake,
    )
    if not match:
        raise AssertionError("Could not read project version from CMakeLists.txt")
    return match.group(1)


def project_build_dir() -> Path:
    override = os.environ.get("COS_ADAPTIVE_BUILD_DIR")
    if override:
        return Path(override).resolve()
    return WORKSPACE / "build" / DEFAULT_BUILD_PRESET


def packaged_release_version() -> str:
    meta_path = WORKSPACE / "dist" / "Adjustable Pantyhose" / "meta.ini"
    if not meta_path.is_file():
        return project_version()
    match = re.search(
        r"(?m)^version=(.+)$",
        meta_path.read_text(encoding="utf-8"),
    )
    if not match:
        raise AssertionError("Could not read version from packaged meta.ini")
    return match.group(1).strip()


def assert_version_marker(test: unittest.TestCase, dll: Path, version: str) -> None:
    test.assertTrue(dll.is_file(), f"Release artifact is missing: {dll}")
    data = dll.read_bytes()
    marker = f"CosAdaptivePantyhose version marker: {version}"
    decoded = {
        "ascii": data.decode("ascii", errors="ignore"),
        "utf-16-le": data.decode("utf-16-le", errors="ignore"),
    }
    test.assertTrue(
        any(marker in text for text in decoded.values()),
        f"Version marker missing from final DLL: {dll}",
    )
    test.assertNotIn(
        "2.0.0",
        decoded["ascii"],
        f"Stale 2.0.0 string remains in final DLL: {dll}",
    )
    test.assertIn(
        RUNTIME_MARKER,
        decoded["ascii"],
        f"SE+AE runtime marker missing from final DLL: {dll}",
    )


class ReleaseArtifactTests(unittest.TestCase):
    def test_built_and_packaged_dlls_contain_the_cmake_version_marker(self) -> None:
        version = project_version()
        build_dll = project_build_dir() / PLUGIN_RELATIVE.name
        dist_dll = WORKSPACE / "dist" / "Adjustable Pantyhose" / PLUGIN_RELATIVE
        assert_version_marker(self, build_dll, version)
        assert_version_marker(self, dist_dll, version)

    def test_nexus_zip_is_runtime_only_and_license_complete(self) -> None:
        version = project_version()
        release_version = packaged_release_version()
        self.assertTrue(
            release_version == version or
            release_version.startswith(f"{version}-"),
            "Packaged release channel must keep the CMake binary version as its base",
        )
        zip_path = (
            WORKSPACE
            / "dist"
            / f"Adjustable Pantyhose-v{release_version}.zip"
        )
        self.assertTrue(zip_path.is_file(), f"Release ZIP is missing: {zip_path}")
        with zipfile.ZipFile(zip_path) as archive:
            expected_files = {
                "LICENSE",
                "LICENSE.txt",
                "LICENSES/CommonLibSSE-NG/COPYING.txt",
                "LICENSES/CommonLibSSE-NG/EXCEPTIONS.md",
                "LICENSES/CommonLibSSE-NG/LICENSE-MIT.txt",
                "LICENSES/CommonLibSSE-NG/README.md",
                "LICENSES/SKSEMenuFramework/LICENSE.txt",
                "LICENSES/vcpkg/directxmath.txt",
                "LICENSES/vcpkg/directxtk.txt",
                "LICENSES/vcpkg/fmt.txt",
                "LICENSES/vcpkg/nlohmann-json.txt",
                "LICENSES/vcpkg/rapidcsv.txt",
                "LICENSES/vcpkg/simpleini.txt",
                "LICENSES/vcpkg/spdlog.txt",
                "LICENSES/vcpkg/toml11.txt",
                "LICENSES/vcpkg/xbyak.txt",
                "SKSE/Plugins/CosAdaptivePantyhose.dll",
                "SKSE/Plugins/CosAdaptivePantyhose/asset-morph-index.json",
                "SKSE/Plugins/CosAdaptivePantyhose/baseline.json",
                "SKSE/Plugins/CosAdaptivePantyhose/foot-reference-cache.json",
                "SKSE/Plugins/CosAdaptivePantyhose/localization/en.json",
                "SKSE/Plugins/CosAdaptivePantyhose/localization/zh-CN.json",
                "SKSE/Plugins/CosAdaptivePantyhose/overrides.json",
                "SKSE/Plugins/CosAdaptivePantyhose/profile-verification.json",
                "SKSE/Plugins/CosAdaptivePantyhose/profiles/cos-caenarvon.json",
                "SKSE/Plugins/CosAdaptivePantyhose/profiles/cos-caenarvon-paired.json",
                "SKSE/Plugins/CosAdaptivePantyhose/settings.ini",
                "THIRD-PARTY-NOTICES.md",
                "meta.ini",
            }
            names = set(archive.namelist())
            self.assertEqual(names, expected_files)
            markdown = {name for name in names if name.lower().endswith(".md")}
            self.assertEqual(
                markdown,
                {
                    "THIRD-PARTY-NOTICES.md",
                    "LICENSES/CommonLibSSE-NG/README.md",
                    "LICENSES/CommonLibSSE-NG/EXCEPTIONS.md",
                },
            )
            license_text = archive.read("LICENSE.txt").decode("utf-8")
            self.assertIn("GNU GENERAL PUBLIC LICENSE", license_text)
            self.assertIn("Version 3, 29 June 2007", license_text)
            self.assertNotIn("MIT License", license_text)
            self.assertEqual(archive.read("LICENSE"), archive.read("LICENSE.txt"))
            commonlib_copying = archive.read(
                "LICENSES/CommonLibSSE-NG/COPYING.txt"
            ).decode("utf-8")
            self.assertIn("GNU GENERAL PUBLIC LICENSE", commonlib_copying)
            self.assertIn("Version 3, 29 June 2007", commonlib_copying)
            dll_text = archive.read("SKSE/Plugins/CosAdaptivePantyhose.dll").decode(
                "ascii",
                errors="ignore",
            )
            self.assertNotIn("MSVCP140D.dll", dll_text)
            self.assertNotIn("VCRUNTIME140D.dll", dll_text)
            third_party = archive.read("THIRD-PARTY-NOTICES.md").decode("utf-8")
            self.assertIn("c5424463bba9af0d75cde8640ba7ddd4cacb9e39", third_party)
            self.assertIn("CommonLibSSE-NG", third_party)
            self.assertIn("7.5.4", third_party)
            self.assertIn("GPL-3.0-or-later", third_party)
            self.assertIn(
                "https://github.com/Heman233/cos-adaptive-pantyhose",
                third_party,
            )
            self.assertIn(
                "LICENSES/SKSEMenuFramework/LICENSE.txt",
                third_party,
            )
            commonlib_expected_hashes = {
                "LICENSES/CommonLibSSE-NG/COPYING.txt":
                    "72D2F09334F8B87DDED94A833BA7DA05E5280E77A037CA23B251F96EAE4CF719",
                "LICENSES/CommonLibSSE-NG/EXCEPTIONS.md":
                    "D3A3EC90E21AE118D3653D0834A2F6D1E6D32B773CC185023824992AD4BDCFCE",
                "LICENSES/CommonLibSSE-NG/LICENSE-MIT.txt":
                    "253D41F9A66509071E71DEEAFAAD01D9CD5E1D0E235F38D988F33D4F54CB0FE2",
                "LICENSES/CommonLibSSE-NG/README.md":
                    "7C96926DD8593F2F857DFEE0A803A3FA27BBB8D7060396929DB0F0D9AF856E4E",
            }
            for relative, expected_hash in commonlib_expected_hashes.items():
                with self.subTest(commonlib_license=relative):
                    self.assertEqual(
                        hashlib.sha256(archive.read(relative)).hexdigest().upper(),
                        expected_hash,
                    )
            for license_file in (
                path
                for path in expected_files
                if path.startswith("LICENSES/")
            ):
                with self.subTest(license_file=license_file):
                    source = WORKSPACE / license_file
                    self.assertTrue(source.is_file(), f"Missing source license: {source}")
                    self.assertEqual(
                        hashlib.sha256(archive.read(license_file)).digest(),
                        hashlib.sha256(source.read_bytes()).digest(),
                    )
            meta = archive.read("meta.ini").decode("utf-8")
            meta_lines = [line.strip() for line in meta.splitlines()]
            game_name_lines = [
                line for line in meta_lines if line.startswith("gameName=")
            ]
            self.assertEqual(game_name_lines, ["gameName=SkyrimSE"])
            self.assertIn(f"version={release_version}", meta)
            index = json.loads(
                archive.read(
                    "SKSE/Plugins/CosAdaptivePantyhose/asset-morph-index.json"
                ).decode("utf-8")
            )
            self.assertEqual(index["counts"]["uniqueAssets"], 34)
            self.assertEqual(index["counts"]["parsedAssets"], 34)
            self.assertEqual(index["counts"]["assetsWithNoHeel"], 2)
            self.assertEqual(index["counts"]["assetsWithHeel"], 26)
            verification = json.loads(
                archive.read(
                    "SKSE/Plugins/CosAdaptivePantyhose/profile-verification.json"
                ).decode("utf-8")
            )
            self.assertEqual(verification["kind"], "profileVerificationIndex")
            builtin = next(
                item for item in verification["profiles"] if item["id"] == "cos-caenarvon"
            )
            self.assertEqual(builtin["status"], "verified")

        expected_sha256 = zip_path.with_name(zip_path.name + ".sha256").read_text(
            encoding="utf-8"
        ).split()[0]
        actual_sha256 = hashlib.sha256(zip_path.read_bytes()).hexdigest().upper()
        self.assertEqual(actual_sha256, expected_sha256.upper())

        manifest_path = zip_path.with_name(zip_path.name + ".manifest.sha256")
        self.assertTrue(manifest_path.is_file(), "Per-file SHA256 manifest is missing")
        manifest_entries = {}
        for line in manifest_path.read_text(encoding="utf-8").splitlines():
            digest, relative = line.split(" *", 1)
            manifest_entries[relative] = digest.upper()
        self.assertEqual(set(manifest_entries), expected_files)
        for relative in expected_files:
            self.assertEqual(
                manifest_entries[relative],
                hashlib.sha256((WORKSPACE / "dist" / "Adjustable Pantyhose" / relative).read_bytes()).hexdigest().upper(),
            )


if __name__ == "__main__":
    unittest.main()
