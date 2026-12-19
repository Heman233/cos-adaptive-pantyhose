from __future__ import annotations

import hashlib
import json
from pathlib import Path
import unittest

import jsonschema


WORKSPACE = Path(__file__).resolve().parents[1]


class CosCaenarvonPairedProfileTests(unittest.TestCase):
    def test_profile_is_a_narrow_priority_override_without_a_heel_slider(self) -> None:
        profile_path = (
            WORKSPACE / "data" / "profiles" / "cos-caenarvon-paired.json"
        )
        base_path = WORKSPACE / "data" / "profiles" / "cos-caenarvon.json"
        profile = json.loads(profile_path.read_text(encoding="utf-8"))
        base = json.loads(base_path.read_text(encoding="utf-8"))
        schema = json.loads(
            (WORKSPACE / "schemas" / "profile.schema.json").read_text(
                encoding="utf-8"
            )
        )
        jsonschema.validate(profile, schema)

        self.assertEqual(profile["id"], "cos-caenarvon-paired")
        self.assertTrue(profile["enabled"])
        self.assertTrue(profile["builtIn"])
        self.assertGreater(profile["priority"], base["priority"])
        self.assertEqual([channel["name"] for channel in profile["channels"]], ["NoHeel"])
        self.assertEqual(
            profile["channels"][0]["points"],
            [
                {"heelElevation": 0.0, "value": 1.0},
                {"heelElevation": 1.0, "value": 0.0},
            ],
        )
        self.assertNotIn("Heel", [channel["name"] for channel in profile["channels"]])

        selector = profile["selector"]
        self.assertEqual(len(selector["stockingKeys"]), 155)
        self.assertEqual(len(selector["stockingAssetKeys"]), 30)
        self.assertTrue(
            set(selector["stockingKeys"]).issubset(
                set(base["selector"]["stockingKeys"])
            )
        )
        for asset in (
            "[caenarvon] cosplay basics.esp|cpb_sg_1",
            "[caenarvon] cosplay basics.esp|cpb_sexectype2_1",
        ):
            self.assertIn(asset, selector["stockingAssetKeys"])
        for excluded in (
            "[caenarvon] cosplay pack.esp|ghosted_stocking_1",
            "[caenarvon] cosplay pack.esp|sailor_stocking_1",
            "[caenarvon] cosplay pack bunny.esp|bunny_pantyhose_1",
        ):
            self.assertNotIn(excluded, selector["stockingAssetKeys"])

    def test_verification_binds_exact_hash_and_channel_contract(self) -> None:
        profile_path = (
            WORKSPACE / "data" / "profiles" / "cos-caenarvon-paired.json"
        )
        profile = json.loads(profile_path.read_text(encoding="utf-8"))
        index = json.loads(
            (WORKSPACE / "evidence" / "profile-verification.json").read_text(
                encoding="utf-8"
            )
        )
        schema = json.loads(
            (
                WORKSPACE / "schemas" / "profile-verification.schema.json"
            ).read_text(encoding="utf-8")
        )
        jsonschema.validate(index, schema)

        entry = next(
            item
            for item in index["profiles"]
            if item["id"] == profile["id"]
        )
        self.assertEqual(entry["status"], "verified")
        self.assertEqual(
            entry["profileSha256"],
            hashlib.sha256(profile_path.read_bytes()).hexdigest().upper(),
        )
        self.assertEqual(
            [channel["name"] for channel in entry["channels"]],
            ["NoHeel"],
        )
        self.assertEqual(entry["channels"][0]["direction"], "descending")
        self.assertEqual(entry["channels"][0]["targetCount"], 30)

    def test_refresh_clears_known_legacy_keys_and_reapplies_vertices(self) -> None:
        source = (
            WORKSPACE / "src" / "SKEEIntegration.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            'const std::string originalPluginKey = a_morphName + "Key";',
            '"AdeptivePantyhoseMorphKey"',
            '"CH_AdeptivePantyhoseMorphKey"',
            "a_bodyMorph->ClearMorph",
            "bodyMorph->ApplyBodyMorphs(actor, false)",
            "if (actor->Is3DLoaded())",
            'if (morphName == "NoHeel")',
            'ClearKnownMorphKeys(m_bodyMorph, a_actor, "Heel")',
        ):
            self.assertIn(required, source)
        for forbidden in (
            "ClearBodyMorphNames(",
            "ClearBodyMorphKeys(",
            "ClearMorphs(",
        ):
            self.assertNotIn(forbidden, source)


if __name__ == "__main__":
    unittest.main()
