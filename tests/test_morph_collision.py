from __future__ import annotations

import argparse
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


def load_tool_module():
    path = WORKSPACE / "tools" / "hfa_profile_tool.py"
    spec = importlib.util.spec_from_file_location("hfa_profile_tool", path)
    if spec is None or spec.loader is None:
        raise AssertionError("Could not load hfa_profile_tool.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class MorphCollisionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.tool = load_tool_module()
        cls.index_path = WORKSPACE / "evidence" / "asset-morph-index.json"
        cls.index = json.loads(cls.index_path.read_text(encoding="utf-8"))
        cls.baseline_path = WORKSPACE / "data" / "baseline.json"
        cls.builtin_path = WORKSPACE / "data" / "profiles" / "cos-caenarvon.json"

    def test_index_scans_all_unique_shoe_assets(self) -> None:
        counts = self.index["counts"]
        self.assertTrue(self.index["ok"])
        self.assertEqual(counts["uniqueAssets"], 34)
        self.assertEqual(counts["parsedAssets"], 34)
        self.assertEqual(counts["failedAssets"], 0)
        self.assertEqual(counts["assetsWithNoHeel"], 2)
        self.assertEqual(counts["assetsWithHeel"], 26)
        self.assertEqual(len(self.index["byMorph"]["NoHeel"]), 2)
        self.assertEqual(len(self.index["byMorph"]["Heel"]), 26)

    def test_builtin_profile_is_not_high_risk(self) -> None:
        result = self.tool.command_collision(
            argparse.Namespace(
                index=str(self.index_path),
                baseline=str(self.baseline_path),
                profile=[str(self.builtin_path)],
            )
        )
        self.assertTrue(result["ok"])
        summary = result["profiles"][0]["summary"]
        self.assertEqual(summary["high"], 0)
        self.assertEqual(summary["medium"], 1)
        channel = result["profiles"][0]["channels"][0]
        self.assertEqual(channel["channel"], "NoHeel")
        self.assertEqual(channel["targetAssetCount"], 2)
        self.assertEqual(channel["nonzeroAssetCount"], 0)

    def test_custom_heel_profile_is_reported_high_risk(self) -> None:
        profile = json.loads(self.builtin_path.read_text(encoding="utf-8"))
        profile["id"] = "test-heel-collision"
        profile["name"] = "Test Heel Collision"
        profile["builtIn"] = False
        profile["channels"] = [
            {
                "name": "Heel",
                "min": 0.0,
                "max": 1.0,
                "points": [
                    {"heelElevation": 0.0, "value": 1.0},
                    {"heelElevation": 1.0, "value": 1.0},
                ],
            }
        ]
        with tempfile.TemporaryDirectory() as directory:
            profile_path = Path(directory) / "test-heel-collision.json"
            profile_path.write_text(
                json.dumps(profile, ensure_ascii=False, indent=2),
                encoding="utf-8",
            )
            result = self.tool.command_collision(
                argparse.Namespace(
                    index=str(self.index_path),
                    baseline=str(self.baseline_path),
                    profile=[str(profile_path)],
                )
            )
        channel = result["profiles"][0]["channels"][0]
        self.assertEqual(channel["risk"], "high")
        self.assertEqual(channel["targetAssetCount"], 26)
        self.assertGreater(channel["nonzeroAssetCount"], 0)

    def test_runtime_menu_uses_the_same_verified_index(self) -> None:
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        package = (WORKSPACE / "tools" / "package_dist.ps1").read_text(
            encoding="utf-8"
        )
        self.assertIn('kAssetMorphIndexFile = "asset-morph-index.json"sv', source)
        self.assertIn("LoadAssetMorphIndex", source)
        self.assertIn("sharedMorphWarnings", source)
        self.assertIn('L("status.shared_morph_fmt")', menu)
        localization = json.loads(
            (WORKSPACE / "data" / "localization" / "zh-CN.json").read_text(
                encoding="utf-8"
            )
        )
        self.assertIn("鞋袜共享 morph", localization["strings"]["status.shared_morph_fmt"])
        self.assertIn(
            "evidence\\asset-morph-index.json",
            package,
        )


if __name__ == "__main__":
    unittest.main()
