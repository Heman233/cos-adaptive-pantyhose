from __future__ import annotations

import json
from pathlib import Path
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


class AppliedChannelLedgerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        cls.header = (WORKSPACE / "src" / "CosAdaptive.h").read_text(
            encoding="utf-8"
        )

    def test_ledger_is_persisted_before_morph_writes(self) -> None:
        self.assertIn('kStateFile = "state.json"sv', self.source)
        self.assertIn("RecordAppliedChannelsLocked(names)", self.source)
        self.assertIn("SaveAppliedChannelLedgerLocked", self.source)
        self.assertIn("WriteTextAtomic", self.source)
        record_position = self.source.index("RecordAppliedChannelsLocked(names)")
        first_write_position = self.source.index(
            "skee.SetAbsolute(",
            record_position,
        )
        self.assertLess(record_position, first_write_position)
        self.assertIn("morph writes were aborted", self.source)

    def test_ledger_records_first_and_last_use_and_recovers_backup(self) -> None:
        self.assertIn("AppliedChannelLedgerEntry", self.header)
        self.assertIn("firstUsedAt", self.source)
        self.assertIn("lastUsedAt", self.source)
        self.assertIn('path.string() + ".bak"', self.source)
        self.assertIn("seeded the known legacy NoHeel channel", self.source)
        self.assertIn('root["schemaVersion"] = 1', self.source)

    def test_safe_uninstall_clears_history_not_unowned_profile_declarations(self) -> None:
        safe_start = self.source.index("void Manager::SafeUninstall()")
        safe_end = self.source.index(
            "void Manager::ResumeAutomaticAdaptation()",
            safe_start,
        )
        safe_block = self.source[safe_start:safe_end]
        self.assertIn("m_appliedChannelLedger", safe_block)
        self.assertIn("m_lastApplied", safe_block)
        self.assertIn("m_snapshot.channels", safe_block)
        self.assertIn("MorphWritePolicy::ExecuteSafeCleanup", safe_block)
        self.assertIn("Safe uninstall aborted before morph cleanup", safe_block)
        self.assertLess(
            safe_block.index("return SaveSettingsLocked()"),
            safe_block.index("skee.SetAbsolute(*player, name, 0.0F)"),
        )
        self.assertNotIn("profile.channels", safe_block)
        self.assertNotIn("override.channels", safe_block)

    def test_manager_has_no_unmediated_morph_write_path(self) -> None:
        apply_start = self.source.index("void Manager::ApplyChannels")
        apply_end = self.source.index("auto Manager::ResolvePathChanged", apply_start)
        apply_block = self.source[apply_start:apply_end]
        safe_start = self.source.index("void Manager::SafeUninstall()")
        safe_end = self.source.index(
            "void Manager::ResumeAutomaticAdaptation()",
            safe_start,
        )
        safe_block = self.source[safe_start:safe_end]

        self.assertEqual(self.source.count("skee.SetAbsolute("), 2)
        self.assertIn("MorphWritePolicy::ExecuteChannelCommit", apply_block)
        self.assertIn("MorphWritePolicy::ExecuteSafeCleanup", safe_block)

    def test_state_schema_and_package_contract(self) -> None:
        schema = json.loads(
            (WORKSPACE / "schemas" / "state.schema.json").read_text(
                encoding="utf-8"
            )
        )
        self.assertEqual(schema["properties"]["schemaVersion"]["const"], 1)
        required = set(schema["properties"]["channels"]["items"]["required"])
        self.assertEqual(required, {"name", "firstUsedAt", "lastUsedAt"})
        package = (WORKSPACE / "tools" / "package_dist.ps1").read_text(
            encoding="utf-8"
        )
        self.assertNotIn("state.schema.json", package)
        self.assertIn("LICENSES/CommonLibSSE-NG/COPYING.txt", package)


if __name__ == "__main__":
    unittest.main()
