from __future__ import annotations

import json
from pathlib import Path
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


class ProviderConflictTests(unittest.TestCase):
    def test_known_morph_providers_share_one_detection_list(self) -> None:
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        for module_name in (
            "AdeptivePantyhose_SE.dll",
            "AdeptivePantyhose_SE_Log.dll",
            "AdeptivePantyhose_AE.dll",
            "AdeptivePantyhose_AE_Log.dll",
            "Automatic_Stocking_Adaptation_for_Heel.dll",
        ):
            self.assertIn(module_name, source)
        self.assertIn("FindLoadedMorphProvider()", source)
        self.assertIn("Known morph provider", source)
        self.assertNotIn(
            'm_legacyConflict = ::GetModuleHandleW(L"AdeptivePantyhose_SE.dll")',
            source,
        )

    def test_conflict_provider_is_exposed_to_menu(self) -> None:
        header = (WORKSPACE / "src" / "CosAdaptive.h").read_text(encoding="utf-8")
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn("std::string conflictProvider", header)
        self.assertIn("snapshot.conflictProvider", menu)
        self.assertIn('L("status.provider_conflict_fmt")', menu)
        localization = json.loads(
            (WORKSPACE / "data" / "localization" / "zh-CN.json").read_text(
                encoding="utf-8"
            )
        )
        self.assertIn(
            "已知 morph 提供者冲突",
            localization["strings"]["status.provider_conflict_fmt"],
        )


if __name__ == "__main__":
    unittest.main()
