from __future__ import annotations

import json
import re
import sys
from pathlib import Path
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


def project_version() -> str:
    cmake = (WORKSPACE / "CMakeLists.txt").read_text(encoding="utf-8")
    match = re.search(
        r"project\s*\(\s*CosAdaptivePantyhose\s+VERSION\s+(\d+\.\d+\.\d+)",
        cmake,
    )
    if not match:
        raise AssertionError("Could not read project version from CMakeLists.txt")
    return match.group(1)


class BaselineDataTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.curation = json.loads(
            (WORKSPACE / "curation" / "records.json").read_text(encoding="utf-8")
        )
        cls.baseline = json.loads(
            (WORKSPACE / "data" / "baseline.json").read_text(encoding="utf-8")
        )
        cls.overrides = json.loads(
            (WORKSPACE / "data" / "overrides.json").read_text(encoding="utf-8")
        )

    def test_curation_counts(self) -> None:
        self.assertEqual(len(self.curation["stockings"]), 184)
        self.assertEqual(
            sum(item["status"] == "active" for item in self.curation["stockings"]),
            179,
        )
        self.assertEqual(
            sum(item["status"] == "pending" for item in self.curation["stockings"]),
            5,
        )
        self.assertEqual(len(self.curation["shoes"]), 109)
        self.assertEqual(
            sum(item["category"] == "high_heel" for item in self.curation["shoes"]),
            101,
        )
        self.assertEqual(
            sum(item["category"] == "flat" for item in self.curation["shoes"]),
            8,
        )

    def test_baseline_counts(self) -> None:
        self.assertEqual(self.baseline["modVersion"], project_version())
        self.assertEqual(len(self.baseline["stockings"]), 184)
        self.assertEqual(sum(item["enabled"] for item in self.baseline["stockings"]), 179)
        self.assertEqual(len(self.baseline["stockingAssets"]), 42)
        self.assertEqual(len(self.baseline["shoes"]), 109)
        self.assertEqual(len(self.baseline["excludedStockings"]), 2)

    def test_barefoot_default_uses_flat_angle(self) -> None:
        defaults = self.baseline["defaults"]
        self.assertEqual(defaults["highHeelNoheel"], 0.0)
        self.assertEqual(defaults["noheel"], 1.0)
        flat_values = {
            shoe["noheel"] for shoe in self.baseline["shoes"] if shoe["category"] == "flat"
        }
        self.assertEqual(flat_values, {defaults["noheel"]})

    def test_shoe_values_follow_frozen_categories(self) -> None:
        for shoe in self.baseline["shoes"]:
            expected = 0.0 if shoe["category"] == "high_heel" else 1.0
            self.assertEqual(shoe["noheel"], expected, shoe["editorId"])

    def test_stable_keys_are_unique(self) -> None:
        stockings = [item["key"] for item in self.baseline["stockings"]]
        shoes = [item["key"] for item in self.baseline["shoes"]]
        self.assertEqual(len(stockings), len(set(stockings)))
        self.assertEqual(len(shoes), len(set(shoes)))
        self.assertTrue(all(key.count("|") == 1 for key in stockings + shoes))

    def test_pending_stockings_are_disabled(self) -> None:
        pending = [item for item in self.baseline["stockings"] if item["status"] == "pending"]
        self.assertEqual(len(pending), 5)
        self.assertTrue(all(not item["enabled"] for item in pending))
        self.assertTrue(all(item["issue"].startswith("case_insensitive_") for item in pending))

    def test_active_assets_have_noheel_shapes(self) -> None:
        active_assets = [
            item for item in self.baseline["stockingAssets"] if item["status"] == "active"
        ]
        self.assertEqual(len(active_assets), 40)
        self.assertTrue(all(item["eligibleShapes"] for item in active_assets))

    def test_cosplay_pack_expansion_is_represented(self) -> None:
        stocking_plugins = {
            item["plugin"] for item in self.baseline["stockings"]
        }
        shoe_plugins = {item["plugin"] for item in self.baseline["shoes"]}
        self.assertIn("[Caenarvon] Cosplay Basics.esp", stocking_plugins)
        self.assertIn("[Caenarvon] Cosplay Pack Casual.esp", stocking_plugins)
        self.assertIn("[Caenarvon] Cosplay Pack Bunny.esp", stocking_plugins)
        self.assertIn("[Caenarvon] Cosplay Pack Gala.esp", shoe_plugins)
        self.assertIn("[Caenarvon] Cosplay Pack Casual.esp", shoe_plugins)
        self.assertIn("The Thief Master Cosplay.ESP", shoe_plugins)

    def test_overrides_is_empty_and_valid_shape(self) -> None:
        self.assertEqual(self.overrides, {"schemaVersion": 2, "shoes": []})


if __name__ == "__main__":
    unittest.main()

