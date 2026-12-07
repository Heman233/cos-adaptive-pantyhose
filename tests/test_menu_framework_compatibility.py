from __future__ import annotations

from pathlib import Path
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


class MenuFrameworkCompatibilityTests(unittest.TestCase):
    def setUp(self) -> None:
        self.menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.main = (WORKSPACE / "src" / "main.cpp").read_text(encoding="utf-8")
        self.bridge = (
            WORKSPACE / "src" / "MenuFrameworkCompatibility.cpp"
        ).read_text(encoding="utf-8")

    def test_registration_retries_after_late_framework_initialization(self) -> None:
        self.assertIn("kPostLoad:", self.main)
        self.assertIn("Menu::ProbeFramework();", self.main)
        data_loaded = self.main.index("kDataLoaded:")
        post_load_game = self.main.index("kPostLoadGame:", data_loaded)
        new_game = self.main.index("kNewGame:", post_load_game)
        self.assertIn("Menu::Register();", self.main[data_loaded:post_load_game])
        self.assertIn("Menu::Register();", self.main[post_load_game:new_game])
        self.assertIn("Menu::Register();", self.main[new_game:])

    def test_file_existence_is_not_treated_as_a_loaded_framework(self) -> None:
        self.assertNotIn("SKSEMenuFramework::IsInstalled()", self.menu)
        self.assertNotIn("SKSEMenuFramework::GetMenuFrameworkAPIVersion()", self.menu)
        self.assertIn("GetModuleHandleW(L\"SKSEMenuFramework\")", self.bridge)
        self.assertIn("Data\\\\SKSE\\\\Plugins\\\\SKSEMenuFramework.dll", self.bridge)

    def test_legacy_and_newer_api_paths_use_capability_probe(self) -> None:
        self.assertIn("State::kLegacyCompatible", self.bridge)
        self.assertIn("State::kNewerApiCompatible", self.bridge)
        self.assertIn("missingRequiredExports", self.bridge)
        self.assertIn("CanRegisterMenu()", self.menu)

    def test_optional_operations_degrade_instead_of_blocking_menu(self) -> None:
        self.assertIn('"RegisterEventPriority"', self.bridge)
        self.assertIn('"RegisterEvent"', self.bridge)
        self.assertIn('"RenameSection"', self.bridge)
        self.assertIn('"GetMainWindow"', self.bridge)
        self.assertIn("if (!g_frameworkCapabilities.renameSection)", self.menu)
        self.assertIn("RegisterMenuEvent(OnMenuEvent)", self.menu)

    def test_required_export_probe_covers_menu_imgui_surface(self) -> None:
        required = {
            "igBeginChild_Str",
            "igBeginDisabled",
            "igBeginTable",
            "igBeginTooltip",
            "igButton",
            "igCalcTextSize",
            "igCheckbox",
            "igCombo_Str_arr",
            "igEndChild",
            "igEndDisabled",
            "igEndTable",
            "igEndTooltip",
            "igGetContentRegionAvail",
            "igGetFontSize",
            "igGetStyle",
            "igInputText",
            "igIsItemHovered",
            "igPopStyleColor",
            "igPopStyleVar",
            "igPopTextWrapPos",
            "igPushStyleColor_Vec4",
            "igPushStyleVar_Vec2",
            "igPushTextWrapPos",
            "igSameLine",
            "igSeparator",
            "igSeparatorText",
            "igSetNextItemWidth",
            "igSliderFloat",
            "igSpacing",
            "igTableHeadersRow",
            "igTableNextRow",
            "igTableSetColumnIndex",
            "igTableSetupColumn",
            "igTableSetupScrollFreeze",
            "igTextColoredV",
            "igTextDisabledV",
            "igTextUnformatted",
            "igTextV",
            "igTextWrappedV",
        }
        for export_name in sorted(required):
            with self.subTest(export=export_name):
                self.assertIn(f'"{export_name}"', self.bridge)


if __name__ == "__main__":
    unittest.main()
