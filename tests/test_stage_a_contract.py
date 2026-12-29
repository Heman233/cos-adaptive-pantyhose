from __future__ import annotations

import importlib.util
import json
import struct
import tempfile
import unittest
from pathlib import Path

import jsonschema


WORKSPACE = Path(__file__).resolve().parents[1]
FIXTURES = WORKSPACE / "tests" / "fixtures" / "stage-a"


def load_module(name: str, relative_path: str):
    path = WORKSPACE / relative_path
    spec = importlib.util.spec_from_file_location(name, path)
    assert spec and spec.loader
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class StageAChannelTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.hfa = load_module("hfa_profile_tool_stage_a", "tools/hfa_profile_tool.py")
        cls.profile_paths = [
            FIXTURES / "noheel-profile.json",
            FIXTURES / "heel-profile.json",
            FIXTURES / "highheel-profile.json",
            FIXTURES / "reverse-profile.json",
            FIXTURES / "ube-dual-profile.json",
            FIXTURES / "external-selector-profile.json",
            FIXTURES / "rayzar-magnus-lotus-profile.json",
        ]

    def test_all_stage_a_profiles_validate(self) -> None:
        schema = json.loads(
            (WORKSPACE / "schemas" / "profile.schema.json").read_text(encoding="utf-8")
        )
        for path in self.profile_paths:
            profile = json.loads(path.read_text(encoding="utf-8"))
            self.assertEqual(self.hfa.validate_profile(profile), [], path.name)
            jsonschema.validate(profile, schema)

    def test_non_noheel_profiles_are_first_class_channels(self) -> None:
        for name, expected in (
            ("heel-profile.json", "Heel"),
            ("highheel-profile.json", "HighHeel"),
        ):
            profile = json.loads((FIXTURES / name).read_text(encoding="utf-8"))
            channel_names = [channel["name"] for channel in profile["channels"]]
            self.assertEqual(channel_names, [expected])
            self.assertNotIn("NoHeel", channel_names)

    def test_reverse_and_ube_channels_evaluate_without_name_inference(self) -> None:
        reverse = json.loads(
            (FIXTURES / "reverse-profile.json").read_text(encoding="utf-8")
        )["channels"][0]
        self.assertGreater(
            self.hfa.evaluate_channel_value(reverse, 0.0),
            self.hfa.evaluate_channel_value(reverse, 1.0),
        )
        ube = json.loads(
            (FIXTURES / "ube-dual-profile.json").read_text(encoding="utf-8")
        )["channels"]
        self.assertEqual([channel["name"] for channel in ube], [
            "HiHeelz_CBBE",
            "HiHeelz_CBBE_to_UBE",
        ])
        for elevation in (0.0, 0.5, 1.0):
            values = [self.hfa.evaluate_channel_value(channel, elevation) for channel in ube]
            self.assertEqual(values, [elevation, elevation])

    def test_runtime_removes_synthetic_noheel_fallback(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        self.assertNotIn("editChannels.push_back(CosAdaptive::MorphValue{", menu)
        register_body = source[
            source.index("void Manager::RegisterCurrent()") :
            source.index("auto Manager::SaveCurrent(")
        ]
        self.assertNotIn("values[std::string{kNoHeelMorph}]", register_body)
        self.assertIn('"activity.register_failed.no_channels"', register_body)

    def test_multichannel_commit_and_cleanup_are_single_operations(self) -> None:
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        apply_body = source[
            source.index("auto Manager::ApplyChannels") :
            source.index("auto Manager::ResolvePathChanged")
        ]
        self.assertIn("for (const auto& channel : a_channels)", apply_body)
        self.assertIn("for (const auto& [name, _] : m_lastApplied)", apply_body)
        self.assertEqual(apply_body.count("QueueModelUpdate"), 1)
        self.assertIn("[&]() -> bool", apply_body)
        self.assertIn(
            "m_lastApplied =\n"
            "                        std::move(targets)",
            apply_body,
        )
        self.assertIn(
            "a_ownershipToken != 0 ?",
            apply_body,
            "an explicit capture or rollback token must claim an unchanged managed channel",
        )
        queue_at = apply_body.index(
            "if (!skee.QueueModelUpdate("
        )
        self.assertLess(
            apply_body.index("return false;", queue_at),
            apply_body.index(
                "m_lastApplied =",
                queue_at,
            ),
            "failed model-update enqueue must not commit m_lastApplied",
        )

        evaluate_start = source.index("void Manager::EvaluatePlayer")
        evaluate_body = source[
            evaluate_start:
            source.index("void Manager::AppendActivity", evaluate_start)
        ]
        self.assertIn(
            "std::optional<MorphWritePolicy::CommitOutcome>",
            evaluate_body,
        )
        self.assertIn("&outcome", evaluate_body)
        self.assertIn(
            "MorphWritePolicy::DescribeCommitFailure(",
            evaluate_body,
        )
        presentation_at = evaluate_body.index(
            "MorphWritePolicy::DescribeCommitFailure("
        )
        self.assertLess(
            presentation_at,
            evaluate_body.index(
                "presentation.appendRuntimeSuffix",
                presentation_at,
            ),
            "candidate-runtime status must be composed after the CommitOutcome text",
        )

        uninstall_body = source[
            source.index("void Manager::SafeUninstall()") :
            source.index("void Manager::ResumeAutomaticAdaptation()")
        ]
        self.assertIn("m_lastApplied", uninstall_body)
        self.assertIn("m_appliedChannelLedger", uninstall_body)
        self.assertIn("m_snapshot.channels", uninstall_body)
        self.assertEqual(uninstall_body.count("QueueModelUpdate"), 1)


class StageASlotAndProfileTests(unittest.TestCase):
    def test_bodystocking_slot_keys_and_slots_are_present(self) -> None:
        profile = json.loads(
            (WORKSPACE / "data" / "profiles" / "cos-caenarvon.json").read_text(
                encoding="utf-8"
            )
        )
        required = {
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
        }
        selected = set(profile["selector"]["stockingKeys"])
        self.assertTrue(required.issubset(selected))
        self.assertEqual(profile["selector"]["slots"], ["kCalves", "kModMisc1"])

    def test_external_selector_fields_are_represented(self) -> None:
        profile = json.loads(
            (FIXTURES / "external-selector-profile.json").read_text(encoding="utf-8")
        )
        selector = profile["selector"]
        self.assertTrue(selector["stockingKeys"])
        self.assertTrue(selector["stockingEditorIds"])
        self.assertTrue(selector["stockingAssetKeys"])
        self.assertIn("kModMisc1", selector["slots"])
        self.assertTrue(profile["shoeRules"])

    def test_verification_index_binds_profile_hash_and_channels(self) -> None:
        profile_path = WORKSPACE / "data" / "profiles" / "cos-caenarvon.json"
        profile = json.loads(profile_path.read_text(encoding="utf-8"))
        index_path = WORKSPACE / "evidence" / "profile-verification.json"
        index = json.loads(index_path.read_text(encoding="utf-8"))
        schema = json.loads(
            (WORKSPACE / "schemas" / "profile-verification.schema.json").read_text(
                encoding="utf-8"
            )
        )
        jsonschema.validate(index, schema)
        entry = next(item for item in index["profiles"] if item["id"] == profile["id"])
        self.assertEqual(entry["status"], "verified")
        expected_hash = load_module(
            "hfa_profile_tool_hash",
            "tools/hfa_profile_tool.py",
        ).sha256_file(profile_path)
        self.assertEqual(entry["profileSha256"], expected_hash)
        self.assertEqual(
            [channel["name"] for channel in entry["channels"]],
            [channel["name"] for channel in profile["channels"]],
        )

    def test_runtime_blocks_profiles_that_are_not_verified(self) -> None:
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        self.assertLess(
            source.index("LoadProfileVerification();"),
            source.index("LoadProfiles();"),
        )
        self.assertIn('verificationStatus == "verified"', source)
        self.assertIn('snapshot.source = "profile-blocked"', source)
        self.assertIn('"status.apply.profile_blocked"', source)

    def test_verification_builder_rejects_missing_required_channel(self) -> None:
        hfa = load_module("hfa_profile_tool_verify", "tools/hfa_profile_tool.py")
        source = json.loads(
            (FIXTURES / "verification-missing-channel.json").read_text(encoding="utf-8")
        )
        result, errors = hfa.build_profile_verification(source, WORKSPACE)
        self.assertFalse(result["ok"])
        self.assertTrue(any("missing channel evidence" in str(error) for error in errors))

    def test_high_risk_profile_is_not_reported_as_verified(self) -> None:
        hfa = load_module("hfa_profile_tool_high_risk", "tools/hfa_profile_tool.py")
        source = json.loads(
            (FIXTURES / "verification-high-risk.json").read_text(encoding="utf-8")
        )
        result, errors = hfa.build_profile_verification(source, WORKSPACE)
        self.assertEqual(errors, [])
        self.assertTrue(result["ok"])
        self.assertEqual(result["profiles"][0]["status"], "high_risk")
        self.assertEqual(
            result["profiles"][0]["channels"][0]["collision"],
            "unresolved",
        )


class StageARayzarTests(unittest.TestCase):
    def test_rayzar_one_piece_is_diagnostic_only(self) -> None:
        evidence = json.loads(
            (WORKSPACE / "evidence" / "rayzar-endpoint-evaluation.json").read_text(
                encoding="utf-8"
            )
        )
        statuses = {asset["editorId"]: asset["runtimeStatus"] for asset in evidence["assets"]}
        self.assertEqual(statuses["ML_Stockings"], "unsupported")
        self.assertEqual(statuses["ML_HeelStockings"], "high_risk")
        self.assertFalse(evidence["conclusion"]["productionProfileCreated"])
        self.assertFalse((WORKSPACE / "data" / "profiles" / "rayzar-magnus-lotus.json").exists())
        heel = next(
            asset for asset in evidence["assets"] if asset["editorId"] == "ML_HeelStockings"
        )
        self.assertTrue(heel["sharedCollision"])
        self.assertIn(
            "QueenMarika_Heels",
            next(channel for channel in heel["channels"] if channel["name"] == "Heel")[
                "targetShapes"
            ],
        )

    def test_rayzar_osd_contains_both_heel_directions(self) -> None:
        stockings = json.loads(
            (WORKSPACE / "evidence" / "rayzar-stockings-osd.json").read_text(
                encoding="utf-8"
            )
        )
        for shape in ("Stockings", "Feet", "1_stocking"):
            sliders = stockings["shapes"][shape]
            self.assertIn("Heel", sliders)
            self.assertIn("NoHeel", sliders)
            self.assertLess(sliders["Heel"]["axisMean"][2], 0)
            self.assertGreater(sliders["NoHeel"]["axisMean"][2], 0)


class OSDReaderTests(unittest.TestCase):
    def test_minimal_osd_round_trip_and_split(self) -> None:
        tool = load_module("osd_evidence_stage_a", "tools/osd_evidence.py")
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.osd"
            compound = b"StockingsNoHeel"
            payload = (
                b"\x00DSO"
                + struct.pack("<I", 1)
                + struct.pack("<I", 1)
                + struct.pack("<B", len(compound))
                + compound
                + struct.pack("<H", 2)
                + struct.pack("<H3f", 1, 0.0, 0.5, 1.0)
                + struct.pack("<H3f", 2, 0.0, -0.25, -0.5)
            )
            path.write_bytes(payload)
            version, entries = tool.read_entries(path)
            shapes, unmatched = tool.split_entries(entries, ["Stockings"])
        self.assertEqual(version, 1)
        self.assertEqual(unmatched, [])
        self.assertEqual(shapes["Stockings"]["NoHeel"]["deltaCount"], 2)
        self.assertEqual(shapes["Stockings"]["NoHeel"]["vertexIndexMax"], 2)


if __name__ == "__main__":
    unittest.main()
