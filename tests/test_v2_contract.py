from __future__ import annotations

import importlib.util
import json
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

import jsonschema


WORKSPACE = Path(__file__).resolve().parents[1]
TOOL_PATH = WORKSPACE / "tools" / "hfa_profile_tool.py"
SPEC = importlib.util.spec_from_file_location("hfa_profile_tool", TOOL_PATH)
assert SPEC and SPEC.loader
HFA = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(HFA)


class ProfileContractTests(unittest.TestCase):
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

    def test_builtin_profile_is_valid(self) -> None:
        self.assertEqual(HFA.validate_profile(self.profile), [])
        schema = json.loads(
            (WORKSPACE / "schemas" / "profile.schema.json").read_text(encoding="utf-8")
        )
        jsonschema.validate(self.profile, schema)

    def test_builtin_profile_preserves_v1_selection_and_shoe_mapping(self) -> None:
        active_keys = {item["key"] for item in self.baseline["stockings"] if item["enabled"]}
        profile_keys = set(self.profile["selector"]["stockingKeys"])
        self.assertTrue(active_keys.issubset(profile_keys))
        self.assertEqual(
            profile_keys - active_keys,
            {
                "[Caenarvon] Cosplay Basics.esp|000B96",
                "[Caenarvon] Cosplay Basics.esp|000B98",
                "[Caenarvon] Cosplay Basics.esp|000C4C",
                "[Caenarvon] Cosplay Basics.esp|000C4E",
                "[Caenarvon] Cosplay Basics.esp|000D1C",
                "[Caenarvon] Cosplay Basics.esp|000D1E",
                "[Caenarvon] Cosplay Basics.esp|000D7E",
                "[Caenarvon] Cosplay Basics.esp|000D80",
                "[Caenarvon] Cosplay Basics.esp|000F07",
                "[Caenarvon] Cosplay Basics.esp|000F08",
            },
        )
        rules = {rule["key"]: rule for rule in self.profile["shoeRules"]}
        self.assertEqual(len(rules), len(self.baseline["shoes"]))
        for shoe in self.baseline["shoes"]:
            expected = 1.0 if shoe["category"] == "high_heel" else 0.0
            self.assertEqual(rules[shoe["key"]]["heelElevation"], expected)

    def test_noheel_channel_preserves_barefoot_and_high_heel_endpoints(self) -> None:
        channel = self.profile["channels"][0]
        points = {point["heelElevation"]: point["value"] for point in channel["points"]}
        self.assertEqual(points[0.0], self.baseline["defaults"]["noheel"])
        self.assertEqual(points[1.0], self.baseline["defaults"]["highHeelNoheel"])

    def test_v1_reference_shoes_resolve_to_expected_states(self) -> None:
        high = HFA.command_resolve(
            SimpleNamespace(
                profile=str(WORKSPACE / "data" / "profiles" / "cos-caenarvon.json"),
                key="[Caenarvon] Cosplay Pack.esp|000E54",
                asset_key=[],
                editor_id="",
                name="",
            )
        )
        flat = HFA.command_resolve(
            SimpleNamespace(
                profile=str(WORKSPACE / "data" / "profiles" / "cos-caenarvon.json"),
                key="[Caenarvon] Cosplay Pack.esp|00096F",
                asset_key=[],
                editor_id="",
                name="",
            )
        )
        self.assertEqual(high["heelElevation"], 1.0)
        self.assertEqual(flat["heelElevation"], 0.0)

    def test_two_generic_profiles_with_different_channels_are_valid(self) -> None:
        reverse_profile = {
            "schemaVersion": 2,
            "kind": "stockingProfile",
            "id": "generic-reverse",
            "name": "Reverse test",
            "enabled": True,
            "priority": 10,
            "selector": {
                "stockingAssetKeys": ["Other.esp|stocking_a"],
                "slots": ["kCalves", "kModLegLeft"],
            },
            "channels": [
                {
                    "name": "Heel",
                    "min": 0.0,
                    "max": 1.0,
                    "points": [
                        {"heelElevation": 0.0, "value": 0.0},
                        {"heelElevation": 1.0, "value": 1.0},
                    ],
                }
            ],
        }
        multi_profile = {
            "schemaVersion": 2,
            "kind": "stockingProfile",
            "id": "generic-multi",
            "name": "Multi test",
            "enabled": True,
            "priority": 20,
            "selector": {
                "stockingEditorIds": ["CustomHosiery"],
                "slots": ["kModLegRight"],
            },
            "channels": [
                {
                    "name": "FootFit",
                    "min": -1.0,
                    "max": 2.0,
                    "points": [
                        {"heelElevation": 0.0, "value": 1.0},
                        {"heelElevation": 0.5, "value": 0.4},
                        {"heelElevation": 1.0, "value": -0.2},
                    ],
                },
                {
                    "name": "ToeLift",
                    "min": 0.0,
                    "max": 1.0,
                    "points": [
                        {"heelElevation": 0.0, "value": 0.0},
                        {"heelElevation": 1.0, "value": 1.0},
                    ],
                },
            ],
        }
        self.assertEqual(HFA.validate_profile(reverse_profile), [])
        self.assertEqual(HFA.validate_profile(multi_profile), [])

    def test_invalid_profile_is_rejected(self) -> None:
        invalid = json.loads(json.dumps(self.profile))
        invalid["channels"][0]["points"] = [
            {"heelElevation": 1.0, "value": 0.0},
            {"heelElevation": 0.0, "value": 1.0},
        ]
        errors = HFA.validate_profile(invalid)
        self.assertTrue(any("sorted" in error for error in errors))


class OverrideMigrationTests(unittest.TestCase):
    def test_v1_noheel_is_preserved_as_v2_channel(self) -> None:
        source = {
            "schemaVersion": 1,
            "shoes": [
                {
                    "key": "[COCO] Deliciously Bride.esp|000898",
                    "plugin": "[COCO] Deliciously Bride.esp",
                    "localFormId": "000898",
                    "editorId": "BrideShoes",
                    "name": "[COCO] Bride Shoes I",
                    "mode": "registered_external",
                    "noheel": -0.585,
                    "updatedAt": "2026-12-04T00:00:00Z",
                }
            ],
        }
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            input_path = root / "overrides.json"
            output_path = root / "overrides-v2.json"
            input_path.write_text(json.dumps(source), encoding="utf-8")
            result = HFA.command_migrate_overrides(
                SimpleNamespace(input=str(input_path), output=str(output_path), force=False)
            )
            self.assertTrue(result["ok"])
            migrated = json.loads(output_path.read_text(encoding="utf-8"))
            self.assertEqual(migrated["schemaVersion"], 2)
            self.assertEqual(migrated["shoes"][0]["channels"]["NoHeel"], -0.585)
            self.assertNotIn("profileId", migrated["shoes"][0])
            self.assertIs(migrated["shoes"][0]["legacy"], True)
            self.assertEqual(
                migrated["shoes"][0]["legacyReason"],
                "missing-profile-id",
            )
            self.assertEqual(result["legacyRecords"], 1)
            self.assertTrue((root / "overrides-v2.json.v1.json").exists())
            self.assertTrue((root / "overrides-v2.json.migration.json").exists())
            schema = json.loads(
                (WORKSPACE / "schemas" / "overrides.schema.json").read_text(
                    encoding="utf-8"
                )
            )
            jsonschema.validate(migrated, schema)

    def test_v2_profile_ids_are_preserved_for_same_shoe(self) -> None:
        base = {
            "key": "[Example] Shoes.esp|000ABC",
            "plugin": "[Example] Shoes.esp",
            "localFormId": "000ABC",
            "editorId": "ExampleShoes",
            "name": "Example Shoes",
            "mode": "manual_override",
            "noheel": 0.2,
            "channels": {"NoHeel": 0.2},
            "updatedAt": "2026-12-12T00:00:00Z",
        }
        source = {
            "schemaVersion": 2,
            "shoes": [
                {**base, "profileId": "profile-a"},
                {
                    **base,
                    "profileId": "profile-b",
                    "noheel": 0.5,
                    "channels": {"NoHeel": 0.5},
                },
            ],
        }
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            input_path = root / "overrides.json"
            output_path = root / "overrides-scoped.json"
            input_path.write_text(json.dumps(source), encoding="utf-8")
            result = HFA.command_migrate_overrides(
                SimpleNamespace(input=str(input_path), output=str(output_path), force=False)
            )
            self.assertTrue(result["ok"])
            self.assertEqual(result["legacyRecords"], 0)
            migrated = json.loads(output_path.read_text(encoding="utf-8"))
            self.assertEqual(
                [item["profileId"] for item in migrated["shoes"]],
                ["profile-a", "profile-b"],
            )
            self.assertTrue(
                all(item.get("legacy") is not True for item in migrated["shoes"])
            )
            schema = json.loads(
                (WORKSPACE / "schemas" / "overrides.schema.json").read_text(
                    encoding="utf-8"
                )
            )
            jsonschema.validate(migrated, schema)


if __name__ == "__main__":
    unittest.main()
