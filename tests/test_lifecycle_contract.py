from __future__ import annotations

import json
from pathlib import Path
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


class LifecycleContractTests(unittest.TestCase):
    def test_lifecycle_uses_events_not_sleep_or_frame_polling(self) -> None:
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        self.assertIn("[Lifecycle] EquipEvent", source)
        self.assertIn("[Lifecycle] ChannelCommit", source)
        self.assertNotIn("sleep_for", source)
        self.assertNotIn("Sleep(", source)
        self.assertNotIn("GetPlayerRuntimeData", source)
        self.assertNotIn("frameCount", source)

    def test_lifecycle_matrix_covers_required_orderings(self) -> None:
        matrix = (WORKSPACE / "tests" / "fixtures" / "lifecycle-matrix.md").read_text(
            encoding="utf-8"
        )
        for scenario in (
            "先穿袜，再穿鞋",
            "先穿鞋，再穿袜",
            "同帧穿袜和鞋",
            "共享 morph 网格",
            "换鞋",
            "换袜",
            "只脱鞋",
            "只脱袜",
            "重启并读档",
            "安全卸载",
        ):
            self.assertIn(scenario, matrix)

    def test_lifecycle_plan_remains_pending_until_runtime_test(self) -> None:
        plan = json.loads(
            (WORKSPACE / "evidence" / "lifecycle-test-plan.json").read_text(
                encoding="utf-8"
            )
        )
        self.assertEqual(plan["status"], "pending_candidate_deployment")
        self.assertEqual(len(plan["scenarios"]), 12)
        self.assertEqual(plan["results"], [])


if __name__ == "__main__":
    unittest.main()
