from __future__ import annotations

import json
import unittest
from pathlib import Path


WORKSPACE = Path(__file__).resolve().parents[1]


class CalibratedShapeFitSaveContractTests(unittest.TestCase):
    def read(self, relative: str) -> str:
        return (WORKSPACE / relative).read_text(encoding="utf-8")

    def test_pending_auto_calibration_saves_the_calibrated_pose_channels(self) -> None:
        source = self.read("src/CosAdaptive.cpp")
        save = source[
            source.index("auto Manager::SaveCurrent("):
            source.index("auto Manager::GetSaveResult(")
        ]
        branch_start = save.index("m_pendingCalibrationHeight.has_value()")
        branch_end = save.index("const bool morphRequested", branch_start)
        branch = save[branch_start:branch_end]
        self.assertIn("temporaryAppliedChannels", branch)
        self.assertIn("calibratedChannels", branch)
        self.assertIn("InferHeelElevationForChannels(", branch)
        self.assertLess(
            branch.index("temporaryAppliedChannels"),
            branch.index("previewMatches = true"),
        )
        self.assertLess(
            save.index("matchingPreview"),
            save.index("temporaryAppliedChannels"),
            "an explicit preview must still win over the calibrated pose",
        )

    def test_calibrated_pose_does_not_replace_pending_rollback_snapshot(self) -> None:
        source = self.read("src/CosAdaptive.cpp")
        auto = source[
            source.index("void Manager::AutoCalibrateCurrent()"):
            source.index("void Manager::OnAutoCalibrationFlatReferenceCaptured(")
        ]
        self.assertIn("pending.temporaryAppliedChannels", auto)
        self.assertIn("clearedChannels", auto)
        self.assertNotIn("pending.channels = clearedChannels", auto)

    def test_elevation_inference_uses_profile_channel_curves(self) -> None:
        source = self.read("src/CosAdaptive.cpp")
        helper = source[
            source.index("auto InferHeelElevationForChannels("):
            source.index(
                "auto HasAnyToken(",
                source.index("auto InferHeelElevationForChannels("),
            )
        ]
        for required in (
            "std::isfinite",
            "EvaluateChannel(*target.channel, a_elevation)",
            "kMinimumElevation",
            "kMaximumElevation",
            "std::abs(elevation - fallback)",
        ):
            self.assertIn(required, helper)

    def test_clearing_managed_channels_maps_back_to_heel_elevation(self) -> None:
        profile = json.loads(
            self.read("data/profiles/cos-caenarvon-paired.json")
        )
        channel = profile["channels"][0]
        self.assertEqual(channel["name"], "NoHeel")
        self.assertEqual(
            channel["points"],
            [
                {"heelElevation": 0.0, "value": 1.0},
                {"heelElevation": 1.0, "value": 0.0},
            ],
        )
        # Calibration clears every managed channel to 0.0. Under the paired
        # profile curve that pose is heelElevation 1.0.
        self.assertEqual(channel["points"][-1]["value"], 0.0)
        self.assertEqual(channel["points"][-1]["heelElevation"], 1.0)


if __name__ == "__main__":
    unittest.main()
