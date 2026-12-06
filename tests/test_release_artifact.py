from __future__ import annotations

from pathlib import Path
import hashlib
import json
import re
import unittest
import zipfile


WORKSPACE = Path(__file__).resolve().parents[1]
PLUGIN_RELATIVE = Path("SKSE/Plugins/CosAdaptivePantyhose.dll")
BUILD_PRESET = "msvc-flatrim-release"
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
        build_dll = WORKSPACE / "build" / BUILD_PRESET / PLUGIN_RELATIVE.name
        dist_dll = WORKSPACE / "dist" / "Adjustable Pantyhose" / PLUGIN_RELATIVE
        assert_version_marker(self, build_dll, version)
        assert_version_marker(self, dist_dll, version)

    def test_candidate_zip_contains_only_core_documentation(self) -> None:
        version = project_version()
        zip_path = WORKSPACE / "dist" / f"Adjustable Pantyhose-v{version}.zip"
        self.assertTrue(zip_path.is_file(), f"Release ZIP is missing: {zip_path}")
        with zipfile.ZipFile(zip_path) as archive:
            required = {
                "SKSE/Plugins/CosAdaptivePantyhose.dll",
                "SKSE/Plugins/CosAdaptivePantyhose.pdb",
                "SKSE/Plugins/CosAdaptivePantyhose/asset-morph-index.json",
                "SKSE/Plugins/CosAdaptivePantyhose/profile-verification.json",
                "SKSE/Plugins/CosAdaptivePantyhose/localization/zh-CN.json",
                "SKSE/Plugins/CosAdaptivePantyhose/localization/en.json",
                "Documentation/HFA/state.schema.json",
                "Documentation/HFA/profile-verification.schema.json",
                "Documentation/HFA/asset-morph-index.json",
                "Documentation/HFA/profile-verification.json",
                "Documentation/HFA/cosplay-garter-bunny-support-20261205.json",
                "Documentation/HFA/rayzar-endpoint-evaluation.json",
                "Documentation/HFA/RUNTIME-COMPATIBILITY.md",
                "Documentation/HFA/LOCALIZATION.md",
                "Documentation/HFA/stage-a-static-gate.json",
                "Documentation/HFA/UNINSTALL-SAFETY.md",
                "Documentation/HFA/USER-MANUAL.md",
                "Tools/HFAProfileTool/README.md",
                "README.md",
                "THIRD-PARTY-NOTICES.md",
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
                "meta.ini",
            }
            names = set(archive.namelist())
            self.assertTrue(required.issubset(names), sorted(required - names))
            markdown = {name for name in names if name.lower().endswith(".md")}
            self.assertEqual(
                markdown,
                {
                    "Documentation/HFA/LOCALIZATION.md",
                    "Documentation/HFA/RUNTIME-COMPATIBILITY.md",
                    "Documentation/HFA/UNINSTALL-SAFETY.md",
                    "Documentation/HFA/USER-MANUAL.md",
                    "README.md",
                    "THIRD-PARTY-NOTICES.md",
                    "Tools/HFAProfileTool/README.md",
                    "LICENSES/CommonLibSSE-NG/README.md",
                    "LICENSES/CommonLibSSE-NG/EXCEPTIONS.md",
                },
            )
            release_readme = archive.read("README.md").decode("utf-8")
            self.assertIn(
                "https://github.com/ljy2141459782-coder/cos-adaptive-pantyhose",
                release_readme,
            )
            self.assertIn("GPL-3.0-or-later", release_readme)
            self.assertNotIn("The plugin source is provided under the MIT License", release_readme)
            license_text = archive.read("LICENSE.txt").decode("utf-8")
            self.assertIn("GNU GENERAL PUBLIC LICENSE", license_text)
            self.assertIn("Version 3, 29 June 2007", license_text)
            self.assertNotIn("MIT License", license_text)
            third_party = archive.read("THIRD-PARTY-NOTICES.md").decode("utf-8")
            self.assertIn("c5424463bba9af0d75cde8640ba7ddd4cacb9e39", third_party)
            self.assertIn("GPL-3.0-or-later", third_party)
            meta = archive.read("meta.ini").decode("utf-8")
            self.assertIn(f"version={version}", meta)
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


if __name__ == "__main__":
    unittest.main()
