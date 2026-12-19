from __future__ import annotations

import json
from pathlib import Path
import re
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


class UiRegressionTests(unittest.TestCase):
    def test_release_version_is_consistent(self) -> None:
        cmake = (WORKSPACE / "CMakeLists.txt").read_text(encoding="utf-8")
        match = re.search(
            r"project\s*\(\s*CosAdaptivePantyhose\s+VERSION\s+(\d+\.\d+\.\d+)",
            cmake,
        )
        self.assertIsNotNone(match)
        version = match.group(1)
        header = (WORKSPACE / "src" / "CosAdaptive.h").read_text(encoding="utf-8")
        version_header = (WORKSPACE / "src" / "CosAdaptiveVersion.h.in").read_text(
            encoding="utf-8"
        )
        meta = (WORKSPACE / "packaging" / "meta.ini.in").read_text(encoding="utf-8")
        manifest = (WORKSPACE / "vcpkg.json").read_text(encoding="utf-8")
        readme = (WORKSPACE / "README.md").read_text(encoding="utf-8")
        release_readme = (WORKSPACE / "packaging" / "README.md").read_text(
            encoding="utf-8"
        )
        package = (WORKSPACE / "tools" / "package_dist.ps1").read_text(
            encoding="utf-8"
        )
        self.assertEqual(version, "2.5.2")
        self.assertIn("CMAKE_CXX_SCAN_FOR_MODULES OFF", cmake)
        self.assertIn("configure_file(", cmake)
        self.assertIn("OBJECT_DEPENDS", cmake)
        self.assertIn('COS_ADAPTIVE_PANTYHOSE_VERSION "@PROJECT_VERSION@"', version_header)
        self.assertIn("kPluginVersion = COS_ADAPTIVE_PANTYHOSE_VERSION", header)
        self.assertIn("version=@PROJECT_VERSION@", meta)
        self.assertIn(f'"version-string": "{version}"', manifest)
        self.assertIn(f"当前发布版本为 `{version}`", readme)
        self.assertIn(f"版本：{version}", release_readme)
        self.assertIn("$projectVersion = $Matches.version", package)
        self.assertIn("Assert-DllVersion", package)
        self.assertIn("version marker", package)
        self.assertIn("GetVersionInfo", package)
        self.assertIn("$projectName = 'Adjustable Pantyhose'", package)
        self.assertIn('$zipName = "$projectName-v$projectVersion.zip"', package)

    def test_foot_state_is_read_only_and_morph_labels_stay_visible(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn('L("shoes.foot_auto_fmt")', menu)
        self.assertNotIn('SliderFloat("##heel-elevation"', menu)
        self.assertIn('std::format("##morph-{}", channel.name)', menu)
        self.assertNotIn('std::format("{}##morph-{}", displayName, channel.name)', menu)

    def test_profile_reload_uses_a_compact_action_row(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        start = menu.index("void DrawProfiles()")
        end = menu.index("void DrawSettings()", start)
        block = menu[start:end]
        row = block.index('TextWrappedUnformatted(L("profiles.preferred_label"))')
        button = block.index('L("profiles.reload")')
        between = block[row:button]
        self.assertIn("GetContentRegionAvail().x - 8.0F", between)
        self.assertNotIn("SameLine", between)
        self.assertIn('Combo("##preferred-profile"', between)
        self.assertIn("DrawCompactButton(profileActions", between)

    def test_safe_uninstall_clears_channels_and_pauses_auto_apply(self) -> None:
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        start = source.index("void Manager::SafeUninstall")
        end = source.index("void Manager::ResumeAutomaticAdaptation", start)
        block = source[start:end]
        self.assertIn("m_settings.safeUninstallMode = true", block)
        self.assertIn("SaveSettingsLocked()", block)
        self.assertIn("skee.SetAbsolute(*player, name, 0.0F)", block)
        self.assertIn("skee.QueueModelUpdate(*player)", block)
        self.assertIn('Localization::Tr("activity.safe_uninstall_aborted")', block)
        self.assertIn("MorphWritePolicy::Intent::kSafeCleanup", source)
        self.assertIn("MorphWritePolicy::ExecuteChannelCommit", source)
        self.assertIn("MorphWritePolicy::ExecuteSafeCleanup", block)
        self.assertLess(
            block.index("SaveSettingsLocked()"),
            block.index("skee.SetAbsolute(*player, name, 0.0F)"),
        )

    def test_save_current_reconfirms_actual_profile_and_preview_scope(self) -> None:
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        start = source.index("void Manager::SaveCurrent")
        end = source.index("void Manager::RestoreBuiltin", start)
        block = source[start:end]
        self.assertIn("ResolveCurrentProfile(*player, profiles, settings)", block)
        self.assertIn("snapshot.previewStateStale", block)
        self.assertIn(
            "m_preview.ResolveForSave(\n"
            "                currentProfileId,\n"
            "                identity.normalizedKey,\n"
            "                snapshot.profileId,\n"
            "                snapshot.shoeKey)",
            block,
        )
        self.assertIn("record.profileId = currentProfileId", block)
        self.assertNotIn("record.profileId = snapshot.profileId", block)

    def test_stale_preview_snapshot_blocks_relearning_old_channels(self) -> None:
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        register_start = source.index("void Manager::RegisterCurrent")
        register_end = source.index("void Manager::SaveCurrent", register_start)
        register_block = source[register_start:register_end]

        self.assertIn("MarkPreviewSnapshotStaleLocked()", source)
        self.assertIn("snapshot.previewStateStale", register_block)
        self.assertIn("if (!m_preview.SnapshotFresh())", register_block)
        self.assertIn("snapshot.previewStateStale", menu)

    def test_settings_exposes_safe_uninstall_and_resume(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        settings = (WORKSPACE / "data" / "settings.ini").read_text(encoding="utf-8")
        self.assertIn('L("settings.safe_uninstall")', menu)
        self.assertIn('L("settings.resume")', menu)
        self.assertIn("SafeUninstallPending = false", settings)
        self.assertIn("Language = en", settings)
        self.assertIn("UnknownShoeStrategy = manual_required", settings)

    def test_unknown_shoe_defaults_to_manual_adaptation(self) -> None:
        header = (WORKSPACE / "src" / "CosAdaptive.h").read_text(encoding="utf-8")
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        skee = (WORKSPACE / "src" / "SKEEIntegration.cpp").read_text(
            encoding="utf-8"
        )
        self.assertIn(
            "UnknownShoeStrategy unknownShoeStrategy = UnknownShoeStrategy::kManualRequired",
            header,
        )
        self.assertIn('GetValue("General", "UnknownShoeStrategy", "manual_required")', source)
        self.assertIn("snapshot.manualCalibrationRequired = manualCalibrationRequired", source)
        self.assertIn("resolution.source == \"manual_required\"", source)
        self.assertIn(
            "GetNamespacedMorphValue(a_player, channel.name)",
            source,
        )
        self.assertIn("MorphRead::ReadNamespacedValue", skee)
        self.assertNotIn("GetBodyMorphs", skee)
        self.assertIn("manualCalibrationReadUnavailable", source)
        self.assertIn(
            "snapshot.manualCalibrationRequired && !snapshot.previewActive",
            source,
        )

    def test_user_manual_covers_supported_workflows(self) -> None:
        manual = (WORKSPACE / "docs" / "USER-MANUAL.md").read_text(encoding="utf-8")
        for required in (
            "快速开始",
            "学习 / 校准当前鞋",
            "脚部状态和丝袜角度",
            "适配档案页",
            "未知鞋策略",
            "一键安全卸载",
            "更新与回滚",
            "常见问题",
        ):
            self.assertIn(required, manual)
        package_script = (WORKSPACE / "tools" / "package_dist.ps1").read_text(
            encoding="utf-8"
        )
        self.assertNotIn("USER-MANUAL.md", package_script)
        self.assertIn("expectedReleaseFiles", package_script)
        self.assertIn("LICENSES/CommonLibSSE-NG/COPYING.txt", package_script)

    def test_long_text_wraps_without_oversized_button_cells(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn("TextWrappedUnformatted", menu)
        self.assertIn("TextDisabledWrapped", menu)
        self.assertIn("TextColoredWrapped", menu)
        self.assertIn("ImGuiTableFlags_SizingStretchProp", menu)
        self.assertNotIn("ImGuiWindowFlags_HorizontalScrollbar", menu)
        self.assertIn("IsItemHovered()", menu)
        self.assertIn("ShowWrappedTooltip", menu)
        self.assertIn("TextWrappedWithTooltip", menu)
        self.assertIn("CompactButtonWidth", menu)
        self.assertIn("ImGuiMCP::CalcTextSize", menu)
        self.assertIn("DrawCompactButton", menu)
        self.assertNotIn("FullWidthButton", menu)
        self.assertIn('BeginTable("settings-toggles", 2', menu)
        self.assertIn("##ui-language", menu)
        self.assertIn("##shoe-source-filter", menu)
        self.assertNotIn('Button(L("shoes.filter.all")', menu)

    def test_shoe_table_consolidates_columns_and_protects_actions(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn('BeginTable("cos-shoes",\n                             6,', menu)
        self.assertIn('L("shoes.table.shoe")', menu)
        self.assertIn('L("shoes.table.state")', menu)
        self.assertIn('L("shoes.table.fit")', menu)
        self.assertIn("TableSetupScrollFreeze(0, 1)", menu)
        self.assertNotIn('BeginTable("cos-shoes", 10', menu)

    def test_action_labels_are_single_line_and_tooltips_hold_details(self) -> None:
        english = json.loads(
            (WORKSPACE / "data" / "localization" / "en.json").read_text(
                encoding="utf-8"
            )
        )["strings"]
        chinese = json.loads(
            (WORKSPACE / "data" / "localization" / "zh-CN.json").read_text(
                encoding="utf-8"
            )
        )["strings"]
        keys = (
            "shoes.cancel_preview",
            "shoes.learn",
            "shoes.save_close",
            "shoes.restore_current",
            "shoes.delete_current",
            "profiles.reload",
            "settings.resume",
            "settings.safe_uninstall",
            "settings.open_config",
        )
        for language, strings in (("en", english), ("zh-CN", chinese)):
            for key in keys:
                with self.subTest(key=key, language=language):
                    self.assertNotIn("\n", strings[key])
            for key in (
                "shoes.cancel_preview_help",
                "shoes.learn_help",
                "shoes.save_close_help",
                "profiles.reload_help",
                "settings.safe_uninstall_help",
            ):
                self.assertNotEqual(strings[key], strings[key.split("_help")[0]])

    def test_clipping_controls_are_on_the_first_equipment_page(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        clipping = menu.index("void DrawCurrentShoeClippingControls")
        shoes = menu.index("void DrawShoeManagement", clipping)
        block = menu[clipping:shoes]
        for required in (
            "clipping-experiment",
            "clipping-island-cleanup",
            "clipping-surface-strength",
            "clipping-toe-strength",
            "clipping-tuning-apply",
            "clipping-tuning-reset",
        ):
            self.assertIn(required, block)
        self.assertIn('BeginTable("current-shoe-clipping-tuning"', block)
        settings = menu.index("void DrawSettings()", shoes)
        self.assertNotIn("current-shoe-clipping-tuning", menu[settings:])

    def test_barefoot_stockings_are_adjustable_and_persisted(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        start = menu.index("const bool canAdjust =", menu.index("void DrawShoeManagement()"))
        can_adjust = menu[start : menu.index("if (snapshot.previewStateStale)", start)]
        self.assertNotIn("!snapshot.shoeKey.empty()", can_adjust)
        self.assertIn("const bool canSaveBarefoot", menu)
        for required in (
            'kBarefootScopeKey',
            "BarefootAngleRecordKey",
            "SaveBarefootAngleLocked",
            "m_barefootAngles",
            "barefootTuningSaved",
        ):
            self.assertIn(required, source)

    def test_current_equipment_has_a_foot_angle_refresh_action(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        self.assertIn('L("shoes.refresh_foot_angle")', menu)
        self.assertIn('L("shoes.refresh_foot_angle_help")', menu)
        self.assertIn("manager.ForceApply()", menu)
        self.assertIn('RequestApply("reason.refresh_foot_angle")', source)


if __name__ == "__main__":
    unittest.main()
