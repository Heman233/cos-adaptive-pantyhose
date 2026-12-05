from __future__ import annotations

import hashlib
import json
from pathlib import Path
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]

GARTER_RECORDS = {
    "[Caenarvon] Cosplay Pack.esp|0008CA",
    "[Caenarvon] Cosplay Pack.esp|000E0C",
}
BUNNY_RECORDS = {
    "[Caenarvon] Cosplay Pack Bunny.esp|000DB0",
    "[Caenarvon] Cosplay Pack Bunny.esp|000DC2",
    "[Caenarvon] Cosplay Pack.esp|00088F",
    "[Caenarvon] Cosplay Pack.esp|000890",
    "[Caenarvon] Cosplay Pack.esp|000DF1",
}
TARGET_RECORDS = GARTER_RECORDS | BUNNY_RECORDS
TARGET_ASSETS = {
    "[Caenarvon] Cosplay Pack.esp|Sailor_Garter_1",
    "[Caenarvon] Cosplay Pack.esp|bunny_stocking_1",
    "[Caenarvon] Cosplay Pack Bunny.esp|Bunny_Stocking_1",
}


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest().upper()


class CosplayGarterBunnySupportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.baseline = json.loads(
            (WORKSPACE / "data" / "baseline.json").read_text(encoding="utf-8")
        )
        cls.profile = json.loads(
            (WORKSPACE / "data" / "profiles" / "cos-caenarvon.json").read_text(
                encoding="utf-8"
            )
        )
        cls.verification = json.loads(
            (WORKSPACE / "evidence" / "profile-verification.json").read_text(
                encoding="utf-8"
            )
        )
        cls.evidence = json.loads(
            (
                WORKSPACE
                / "evidence"
                / "cosplay-garter-bunny-support-20261205.json"
            ).read_text(encoding="utf-8")
        )

    def test_all_target_records_are_active_without_collision_issues(self) -> None:
        records = {item["key"]: item for item in self.baseline["stockings"]}
        self.assertTrue(TARGET_RECORDS.issubset(records))
        for key in TARGET_RECORDS:
            self.assertTrue(records[key]["enabled"], key)
            self.assertEqual(records[key]["status"], "active", key)
            self.assertNotIn("issue", records[key], key)
        self.assertEqual(self.baseline["counts"]["pendingStockingRecords"], 0)

    def test_profile_selects_all_target_keys_and_assets(self) -> None:
        selector = self.profile["selector"]
        self.assertTrue(TARGET_RECORDS.issubset(set(selector["stockingKeys"])))
        asset_keys = {item.casefold() for item in selector["stockingAssetKeys"]}
        self.assertTrue(
            {item.casefold() for item in TARGET_ASSETS}.issubset(asset_keys)
        )
        self.assertEqual(len(selector["stockingAssetKeys"]), 43)
        self.assertEqual(len(selector["stockingKeys"]), 196)
        self.assertEqual(selector["slots"], ["kCalves", "kModMisc1"])

    def test_target_assets_have_the_expected_noheel_shape(self) -> None:
        assets = {item["assetKey"]: item for item in self.baseline["stockingAssets"]}
        expected = {
            "[Caenarvon] Cosplay Pack.esp|Sailor_Garter_1": "acc_stocking",
            "[Caenarvon] Cosplay Pack.esp|bunny_stocking_1": "3_stocking",
            "[Caenarvon] Cosplay Pack Bunny.esp|Bunny_Stocking_1": "3_stocking",
        }
        for key, shape in expected.items():
            self.assertEqual(assets[key]["status"], "active")
            self.assertEqual(assets[key]["eligibleShapes"], [shape])

    def test_support_evidence_binds_exact_records_and_static_classification(self) -> None:
        evidence_records = {
            record["key"]
            for asset in self.evidence["assets"]
            for record in asset["records"]
        }
        self.assertEqual(evidence_records, TARGET_RECORDS)
        self.assertTrue(
            all(
                asset["classification"] == "verified_static"
                for asset in self.evidence["assets"]
            )
        )
        shapes = {
            asset["assetKey"] if "assetKey" in asset else asset["assetKeys"][0]:
                asset["eligibleShape"]["name"]
            for asset in self.evidence["assets"]
        }
        self.assertEqual(shapes["[Caenarvon] Cosplay Pack.esp|Sailor_Garter_1"], "acc_stocking")
        self.assertEqual(
            shapes["[Caenarvon] Cosplay Pack Bunny.esp|Bunny_Stocking_1"],
            "3_stocking",
        )

    def test_verification_hash_and_channel_bind_the_updated_profile(self) -> None:
        profile_path = WORKSPACE / "data" / "profiles" / "cos-caenarvon.json"
        entry = next(
            item for item in self.verification["profiles"] if item["id"] == "cos-caenarvon"
        )
        self.assertEqual(entry["status"], "verified")
        self.assertEqual(entry["profileSha256"], sha256(profile_path))
        channel = entry["channels"][0]
        self.assertEqual(channel["name"], "NoHeel")
        self.assertEqual(channel["direction"], "descending")
        self.assertEqual(channel["collision"], "none")
        self.assertEqual(channel["targetCount"], 43)


if __name__ == "__main__":
    unittest.main()
