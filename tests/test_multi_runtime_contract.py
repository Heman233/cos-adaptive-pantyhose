from __future__ import annotations

import json
from pathlib import Path
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


class MultiRuntimeContractTests(unittest.TestCase):
    def test_flatrim_preset_enables_se_and_ae_without_vr(self) -> None:
        presets = json.loads(
            (WORKSPACE / "CMakePresets.json").read_text(encoding="utf-8")
        )
        configure = {
            item["name"]: item for item in presets["configurePresets"]
        }
        flatrim = configure["msvc-flatrim-release"]
        cache = flatrim["cacheVariables"]
        self.assertEqual(cache["ENABLE_SKYRIM_SE"], "ON")
        self.assertEqual(cache["ENABLE_SKYRIM_AE"], "ON")
        self.assertEqual(cache["ENABLE_SKYRIM_VR"], "OFF")
        build_presets = {
            item["name"]: item for item in presets.get("buildPresets", [])
        }
        self.assertEqual(
            build_presets["msvc-flatrim-release"]["configurePreset"],
            "msvc-flatrim-release",
        )

    def test_runtime_gate_accepts_se_and_known_ae_range(self) -> None:
        source = (WORKSPACE / "src" / "main.cpp").read_text(encoding="utf-8")
        self.assertIn("SKSE::RUNTIME_SSE_1_5_97", source)
        self.assertIn("SKSE::RUNTIME_SSE_1_6_317", source)
        self.assertIn("SKSE::RUNTIME_SSE_1_6_1179", source)
        self.assertIn("supportedSE || supportedAE", source)
        self.assertIn("kPluginRuntimeMarker", source)
        self.assertNotIn(
            "a_skse->RuntimeVersion() != SKSE::RUNTIME_SSE_1_5_97",
            source,
        )

    def test_cmake_exports_se_ae_runtime_family_marker(self) -> None:
        cmake = (WORKSPACE / "CMakeLists.txt").read_text(encoding="utf-8")
        header = (WORKSPACE / "src" / "CosAdaptiveVersion.h.in").read_text(
            encoding="utf-8"
        )
        self.assertIn('set(COS_ADAPTIVE_RUNTIME_FAMILY "SE+AE")', cmake)
        self.assertIn("COS_ADAPTIVE_PANTYHOSE_RUNTIME_FAMILY", header)
        self.assertIn("COS_ADAPTIVE_PANTYHOSE_RUNTIME_MARKER", header)

    def test_vr_is_explicitly_out_of_scope(self) -> None:
        cmake = (WORKSPACE / "CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("does not target Skyrim VR", cmake)
        self.assertRegex(
            cmake,
            r"if\(ENABLE_SKYRIM_VR\)\s+message\(FATAL_ERROR",
        )


if __name__ == "__main__":
    unittest.main()
