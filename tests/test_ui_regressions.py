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
        start = source.index("auto Manager::SaveCurrent()")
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
        register_end = source.index("auto Manager::SaveCurrent", register_start)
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
            "shoes.auto_fit",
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
                "shoes.auto_fit_help",
                "shoes.save_close_help",
                "profiles.reload_help",
                "settings.safe_uninstall_help",
            ):
                self.assertNotEqual(strings[key], strings[key.split("_help")[0]])

    def test_manual_clipping_controls_are_on_the_first_equipment_page(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        clipping = menu.index(
            "void DrawCurrentShoeClippingControls",
            menu.index("void DrawClipMaskPainterPage"),
        )
        shoes = menu.index("void DrawShoeManagement", clipping)
        block = menu[clipping:shoes]
        active = re.sub(r"#if 0.*?#endif", "", block, flags=re.DOTALL)
        for required in (
            "shape-fit-experiment",
            "shape-fit-strength",
            "shape-fit-apply",
            "shape-fit-reset",
            "clipping-experiment",
            "clipping_manual_status_fmt",
        ):
            self.assertIn(required, active)
        self.assertNotIn("clipping_mask_painter_open", active)
        for removed in (
            "clipping-island-cleanup",
            "clipping-surface-strength",
            "clipping-toe-strength",
            "clipping-tuning-apply",
            "clipping-tuning-reset",
            "manager.SetClippingTuning",
        ):
            self.assertNotIn(removed, active)
        self.assertIn('SeparatorText(L("settings.shape_fit_title")', active)
        self.assertIn('SeparatorText(L("settings.clipping_title")', active)
        self.assertIn("if (!shapeFitEnabled)", active)
        self.assertIn("if (!clippingEnabled)", active)
        self.assertNotIn('BeginTable("current-shoe-clipping-tuning"', active)
        settings = menu.index("void DrawSettings()", shoes)
        self.assertNotIn("current-shoe-clipping-tuning", menu[settings:])

    def test_morph_slider_previews_during_drag_and_commits_final_on_release(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        start = menu.index("auto DrawMorphAdjustmentSection")
        end = menu.index("void DrawMorphSaveCloseAction", start)
        block = menu[start:end]
        changed_start = block.index("if (changed) {")
        release_start = block.index("if (ImGuiMCP::IsItemDeactivatedAfterEdit())")
        for required in (
            "morphEditorPending = true",
            "IsItemDeactivatedAfterEdit()",
            "a_manager.PreviewChannel(channel.name, value)",
            "morphEditorAwaitingPreview = true",
            "RequestMaskPainterGeometryRefresh(",
        ):
            self.assertIn(required, block)
        self.assertIn(
            "a_manager.PreviewChannel(channel.name, value)",
            block[changed_start:release_start],
        )
        self.assertNotIn(
            "if (ImGuiMCP::SliderFloat(label.c_str(), &value, channel.min, channel.max, \"%.3f\")) {\n            manager.PreviewChannel",
            menu,
        )

    def test_saved_runtime_fit_can_close_without_empty_morph_preview(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        morph_start = menu.index("auto DrawMorphAdjustmentSection")
        save_start = menu.index("void DrawMorphSaveCloseAction", morph_start)
        action_start = menu.index('L("shoes.save_close"),', save_start)
        morph_block = menu[morph_start:save_start]
        save_block = menu[save_start:action_start]
        self.assertIn("a_snapshot.previewActive", morph_block)
        for required in (
            "canCloseAppliedRuntime",
            "const bool canCloseAppliedRuntime =",
            "!a_maskDraftBlocksClose",
            "(a_canSaveMorph || canCloseAppliedRuntime)",
            "shoes.save_close_dirty_help",
            "shoes.save_close_runtime_help",
        ):
            self.assertIn(required, save_block)
        action_end = menu.index("if (g_ui.pendingSaveRequest != 0)", action_start)
        action_block = menu[action_start:action_end]
        self.assertIn("if (a_canSaveMorph)", action_block)
        self.assertLess(
            action_block.index("if (a_canSaveMorph)"),
            action_block.index("a_manager.SaveCurrent()"),
        )

    def test_barefoot_stockings_are_adjustable_and_persisted(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        start = menu.index(
            "const bool canAdjust =",
            menu.index("auto DrawMorphAdjustmentSection"),
        )
        can_adjust = menu[
            start : menu.index("if (a_snapshot.previewStateStale)", start)
        ]
        self.assertNotIn("!a_snapshot.shoeKey.empty()", can_adjust)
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

    def test_ui_drafts_are_central_and_reset_is_not_a_write(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn("struct UiDraftState", menu)
        self.assertIn("UiDraftState g_ui", menu)
        self.assertNotIn("static int committedSurfaceStrength", menu)
        self.assertNotIn("static bool morphEditorPending", menu)

        clipping = menu[
            menu.index("void DrawCurrentShoeClippingControls") :
            menu.index("void DrawShoeManagement", menu.index("void DrawCurrentShoeClippingControls"))
        ]
        clipping_reset = clipping[
            clipping.index("const auto clippingResetLabel") :
            clipping.index("runtimeStatus.clippingState", clipping.index("const auto clippingResetLabel"))
        ]
        shape_reset = clipping[
            clipping.index("const auto shapeFitResetLabel") :
            clipping.index("runtimeStatus.shapeFitState", clipping.index("const auto shapeFitResetLabel"))
        ]
        self.assertNotIn("a_manager.SetClippingTuning", clipping_reset)
        self.assertNotIn("a_manager.SetShapeFitTuning", shape_reset)

    def test_save_close_waits_for_real_save_result_and_blocks_dirty_cards(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        header = (WORKSPACE / "src" / "CosAdaptive.h").read_text(encoding="utf-8")
        self.assertIn("GetSaveResult", header)
        self.assertIn("m_saveCompletedSequence", header)
        self.assertIn("Manager::SaveCurrent", source)
        self.assertIn("m_saveCompletedSequence.store", source)
        self.assertIn("g_ui.pendingSaveRequest", menu)
        self.assertIn("manager.GetSaveResult", menu)
        self.assertIn("g_ui.HasUnsavedDraft()", menu)
        save_definition = menu.index("void DrawMorphSaveCloseAction")
        save_block = menu[
            save_definition : menu.index(
                "void ResetClipPainter(",
                save_definition,
            )
        ]
        self.assertIn("g_ui.pendingSaveRequest = a_manager.SaveCurrent()", save_block)
        self.assertIn("CloseMainWindow()", save_block)
        self.assertIn("g_ui.saveFailed", menu)
        self.assertNotIn(
            "manager.SaveCurrent();\n        }\n        CloseMainWindow();",
            menu,
        )

    def test_card_layout_has_visible_slider_labels_and_no_fixed_button_width(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn("DrawStrengthLabel", menu)
        self.assertIn('L("settings.clipping_surface_strength")', menu)
        self.assertIn('L("settings.clipping_toe_strength")', menu)
        self.assertIn('L("settings.shape_fit_strength")', menu)
        self.assertIn("common.off", menu)
        self.assertIn("ImGuiChildFlags_Border", menu)
        self.assertIn("ImGuiChildFlags_AutoResizeY", menu)
        self.assertNotIn("ImVec2(130.0F", menu)
        self.assertNotIn("ImVec2(190.0F", menu)
        self.assertIn("ActionFlow", menu)

    def test_profile_switch_and_safe_uninstall_are_guarded(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn("profileSwitchGuard", menu)
        self.assertIn("profiles.unsaved_block", menu)
        self.assertIn("settings.safe_pauses_equipment_controls", menu)
        self.assertNotIn("manager.RestoreOverride(currentRow->key)", menu)

    def test_slider_zero_and_schema_guard_are_explicit(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn("settings.clipping_old_mapping", menu)
        self.assertIn("shapeFitStrength > 0", menu)
        self.assertIn("clipping_surface_strength_off", menu)

    def test_save_close_uses_a_fresh_action_flow_after_runtime_cards(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        cards = menu.index("DrawCurrentShoeClippingControls(manager, snapshot)")
        definition = menu.index("void DrawMorphSaveCloseAction")
        flow = menu.index("ActionFlow saveCloseActions;", definition)
        button = menu.index("DrawCompactButton(saveCloseActions,", flow)
        helper_call = menu.index("DrawMorphSaveCloseAction(", cards)
        self.assertLess(definition, cards)
        self.assertLess(cards, helper_call)
        self.assertLess(flow, button)
        self.assertNotIn(
            'DrawCompactButton(morphActions,\n                          L("shoes.save_close")',
            menu,
        )

    def test_manual_mask_painter_has_adjustable_brush_and_safe_lifecycle(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        for required in (
            "ClipPainterUi",
            "brushPixels",
            'L("mask_painter.brush_size")',
            '"mask_painter.triangle_mode_subdivided"',
            "bool symmetry = true;",
            "BuildMirrorTriangleMap(",
            "ExpandMirroredTriangleSelection(",
            'L("mask_painter.symmetry")',
            'L("mask_painter.symmetry_help")',
            'L("mask_painter.symmetry_partial_fmt")',
            "symmetry map shape=",
            "PickBrushTriangles(",
            "ImDrawListManager::AddTriangleFilled",
            "ImDrawListManager::AddCircle",
            'L("mask_painter.save_apply")',
            'L("mask_painter.back")',
            "ResetClipPainter(true)",
            "g_painter.open",
            "GetMaskPainterResult(",
            "SaveMaskPainter(",
            "GetMaskPainterSaveResult(",
        ):
            self.assertIn(required, menu)
        self.assertIn("g_painter.brushPixels,\n                    std::max", menu)
        self.assertIn("if (g_painter.open)", menu)
        self.assertIn("ResetClipPainter(true);", menu[menu.index("OnMenuEvent"):])

    def test_mask_painter_requires_optional_framework_exports(self) -> None:
        header = (WORKSPACE / "src" / "MenuFrameworkCompatibility.h").read_text(
            encoding="utf-8"
        )
        source = (WORKSPACE / "src" / "MenuFrameworkCompatibility.cpp").read_text(
            encoding="utf-8"
        )
        self.assertIn("painterAvailable", header)
        self.assertIn("missingPainterExports", header)
        self.assertIn("kPainterExports", source)
        for required in (
            "igGetWindowDrawList",
            "igInvisibleButton",
            "igIsMouseDown_Nil",
            "ImDrawList_AddTriangleFilled",
        ):
            self.assertIn(required, source)

    def test_manual_painter_is_grouped_and_uses_shared_labeled_sliders(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        for required in (
            "DrawLabeledSlider(",
            '##mask-painter-brush-size',
            '##mask-painter-shoe-alpha',
            'L("mask_painter.hint_section")',
            'L("mask_painter.brush_section")',
            'L("mask_painter.display_section")',
            '"mask_painter.calculate_hint"',
            'L("mask_painter.adopt_hint")',
            'L("mask_painter.show_stocking_outline")',
            'L("mask_painter.show_shoe_outline")',
            'L("mask_painter.show_hint")',
            "ImGuiMCP::CollapsingHeader(",
            "BuildFeatureEdges(",
            "IM_COL32(255, 151, 35",
        ):
            self.assertIn(required, menu)
        self.assertNotIn(
            'ImGuiMCP::SliderFloat(\n        L("mask_painter.brush_size")',
            menu,
        )
        self.assertNotIn(
            'ImGuiMCP::SliderFloat(\n        L("mask_painter.shoe_alpha")',
            menu,
        )

    def test_equipment_page_keeps_only_manual_clipping_controls(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        clipping_card = menu[
            menu.index('"clipping-card"') : menu.index(
                'L("settings.runtime_diagnostics")'
            )
        ]
        clipping_card = re.sub(
            r"#if 0.*?#endif",
            "",
            clipping_card,
            flags=re.DOTALL,
        )
        self.assertNotIn('L("settings.clipping_surface_strength")', clipping_card)
        self.assertNotIn('L("settings.clipping_toe_strength")', clipping_card)
        self.assertNotIn('L("settings.clipping_island_cleanup")', clipping_card)
        self.assertNotIn("pendingSurfaceStrength", clipping_card)
        self.assertNotIn("pendingToeStrength", clipping_card)
        self.assertNotIn("pendingIslandCleanup", clipping_card)
        self.assertNotIn('L("settings.clipping_mask_painter_open")', clipping_card)
        self.assertIn('L("settings.clipping_manual_status_fmt")', clipping_card)

    def test_morph_slider_marks_drag_activity_for_runtime_deferral(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        morph_slider = menu[
            menu.index("auto DrawMorphAdjustmentSection") :
            menu.index("void DrawMorphSaveCloseAction")
        ]
        self.assertIn("IsItemActivated()", morph_slider)
        self.assertIn("SetMorphPreviewActive(true)", morph_slider)
        self.assertIn("IsItemDeactivatedAfterEdit()", morph_slider)
        self.assertIn("SetMorphPreviewActive(false)", morph_slider)

    def test_hint_workflow_is_explicit_advisory_and_preserves_restore_masks(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        calculate = menu[
            menu.index("const auto hintCalculating =") : menu.index(
                "const auto hintStateColor"
            )
        ]
        self.assertIn("RequestMaskPainterHint(", calculate)
        self.assertIn("hintReady && !g_painter.saving", calculate)
        self.assertIn("draft.keepVisible[triangle]", calculate)
        self.assertIn("draft.undoHidden.push_back(draft.hidden)", calculate)
        self.assertNotIn("SaveMaskPainter(", calculate)
        self.assertNotIn("ResetClipPainter(", calculate)

        draw = menu[
            menu.index("const bool hintVisible =") : menu.index(
                "if (g_painter.showStockingOutline)"
            )
        ]
        self.assertIn("const bool hidden =", draw)
        self.assertIn("!keepVisible && manualHide;", draw)
        self.assertIn("hintVisible", draw)
        self.assertIn("IM_COL32(255, 151, 35", draw)

        stale = menu[
            menu.index("bool geometryChanged =") : menu.index(
                "if (g_painter.saving)"
            )
        ]
        self.assertIn("HintState::stale", stale)
        self.assertIn("snapshot.heelElevation", stale)
        self.assertIn("snapshot.channels", stale)

    def test_adjustment_layout_is_bounded_and_responsive(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        page = menu[
            menu.index("void DrawClipMaskPainterPage"):
            menu.index(
                "void DrawCurrentShoeClippingControls",
                menu.index("void DrawClipMaskPainterPage"),
            )
        ]
        for required in (
            "const auto fontSize = ImGuiMCP::GetFontSize();",
            "const auto controlsMinimum =",
            "const auto canvasMinimum =",
            'BeginChild(\n        "##clip-painter-workspace"',
            'BeginChild(\n        "##clip-painter-controls"',
            'BeginChild(\n        "##clip-painter-canvas-host"',
            'BeginChild(\n        "##clip-painter-footer"',
            "DrawMorphAdjustmentSection(",
            "DrawMorphSaveCloseAction(",
            "PainterHasUnsavedMasks()",
            "DrawClipMaskPainterFooter()",
            "std::max(1.0F, available.x)",
        ):
            self.assertIn(required, page)
        self.assertNotIn(">= 820.0F", page)
        self.assertNotIn("std::max(320.0F, available.x)", page)
        self.assertNotIn("std::max(360.0F", page)
        self.assertIn("PollPendingMorphSave(a_manager);", page)

    def test_clip_painter_footer_preserves_existing_actions(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        footer = menu[
            menu.index("auto DrawClipMaskPainterFooter()"):
            menu.index("void DrawClipMaskPainterPage")
        ]
        for required in (
            "ActionFlow topActions;",
            "L(\"mask_painter.save_apply\")",
            "runtime.SaveMaskPainter(",
            "L(\"mask_painter.undo\")",
            "L(\"mask_painter.clear_manual\")",
            "L(\"mask_painter.reset_view\")",
        ):
            self.assertIn(required, footer)
        self.assertNotIn('L("mask_painter.back")', footer)
        self.assertNotIn("ResetClipPainter(true);", footer)

    def test_equipment_page_uses_the_workspace_as_the_whole_page(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        shoes = menu[
            menu.index("void DrawShoeManagement()"):
            menu.index("void DrawStatusAndLog")
        ]
        for required in (
            "canStartUnifiedWorkspace",
            "BeginClipPainter();",
            "DrawClipMaskPainterPage(manager);",
        ):
            self.assertIn(required, shoes)
        self.assertNotIn("clipping_mask_painter_open", shoes)

        page = menu[
            menu.index("void DrawClipMaskPainterPage"):
            menu.index("void DrawCurrentShoeClippingControls", menu.index("void DrawClipMaskPainterPage"))
        ]
        self.assertIn("DrawCurrentShoeClippingControls(a_manager, snapshot);", page)
        self.assertIn("DrawMorphAdjustmentSection(", page)
        self.assertIn("L(\"mask_painter.saved_stays_open\")", page)
        self.assertNotIn(
            "if (result.succeeded) {\n                ResetClipPainter(true);",
            page,
        )

    def test_shoe_xray_and_shape_selector_are_visually_explicit(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        for required in (
            "bool shoeXray = true;",
            'L("mask_painter.shoe_xray")',
            "IM_COL32(38, 196, 235, 26)",
            'L("mask_painter.shape_section")',
            'L("mask_painter.shape_selected")',
            'L("mask_painter.shape_choose")',
            'L("mask_painter.shape_current_fmt")',
            "&g_painter.brushPixels,\n        2.0F,",
        ):
            self.assertIn(required, menu)

    def test_hover_range_preview_and_saved_restore_baseline(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        hover = menu[
            menu.index("std::vector<std::uint8_t> hoverTargets"):
            menu.index("if (!g_painter.saving &&\n        hovered &&")
        ]
        self.assertIn("PickBrushTriangles(", hover)
        self.assertIn("hoverRestore", hover)
        self.assertNotIn("draft.hidden[triangle] =", hover)
        self.assertNotIn("draft.keepVisible[triangle] =", hover)
        for required in (
            "const auto drawHoverTarget = [&]()",
            "IM_COL32(64, 225, 112, 76)",
            "IM_COL32(255, 92, 74, 66)",
            "std::vector<std::uint8_t> committedKeepVisible;",
            "savedDraft.committedKeepVisible =",
            "const bool restorePreview =",
            "keepVisible && !committedKeepVisible;",
        ):
            self.assertIn(required, menu)

    def test_default_camera_focuses_close_front_on_shoe_and_hosiery(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        camera = menu[
            menu.index("if (!a_session->shoeVertices.empty())"):
            menu.index("g_painter.phase = ClipPainterUi::Phase::ready")
        ]
        for required in (
            "includeVertices(focusLow, focusHigh, a_session->shoeVertices);",
            "const auto margin = shoeExtent * 0.12F;",
            "focusExtent * 1.35F",
            "g_painter.defaultDistance",
            "g_painter.yaw = kPainterFrontYaw;",
            "g_painter.pitch = kPainterFrontPitch;",
        ):
            self.assertIn(required, camera)
        self.assertIn("constexpr float kPainterFrontYaw", menu)
        self.assertIn("constexpr float kPainterFrontPitch = 0.0F;", menu)
        footer = menu[
            menu.index("auto DrawClipMaskPainterFooter"):
            menu.index("void DrawCurrentShoeClippingControls", menu.index("auto DrawClipMaskPainterFooter"))
        ]
        self.assertIn("g_painter.distance =\n            g_painter.defaultDistance;", footer)


if __name__ == "__main__":
    unittest.main()
