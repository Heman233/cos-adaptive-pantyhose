import json
import unittest
from pathlib import Path


WORKSPACE = Path(__file__).resolve().parents[1]


def block(source: str, start: str, end: str) -> str:
    begin = source.index(start)
    return source[begin : source.index(end, begin)]


class MenuDataLifecycleContractTests(unittest.TestCase):
    def test_shoe_delete_saves_copies_before_swapping_memory(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        delete = block(
            runtime,
            "auto Runtime::DeletePersistedShoeData(",
            "auto Runtime::ClearPersistedExperimentData()",
        )
        self.assertIn("auto nextShapeFitResults =", delete)
        self.assertIn("auto nextMasks =", delete)
        self.assertLess(
            delete.index("SaveShapeFitResultCache("),
            delete.index("m_impl->shapeFitResultCache ="),
        )
        self.assertLess(
            delete.index("nextMasks.Save("),
            delete.index("m_impl->maskStore ="),
        )
        self.assertIn("shape-fit-results.json rollback failed", delete)
        self.assertIn("result.succeeded = false", delete)
        self.assertIn("MaskScope::shoe", delete)
        self.assertNotIn("MaskScope::appearance", delete)

    def test_safe_uninstall_clears_plugin_data_before_morph_cleanup(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        clear = block(
            runtime,
            "auto Runtime::ClearPersistedExperimentData()",
            "auto Runtime::RequestMaskPainter()",
        )
        self.assertIn("emptyShapeFitResults", clear)
        self.assertIn("emptyMasks.Save(", clear)
        self.assertIn("RemoveRecoveryCopies(shapeFitPath", clear)
        self.assertIn("RemoveRecoveryCopies(maskPath", clear)
        self.assertLess(
            clear.index("emptyMasks.Save("),
            clear.index("m_impl->maskStore = ClipMaskStore{}"),
        )

        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        safe = block(
            manager,
            "void Manager::SafeUninstall()",
            "void Manager::ResumeAutomaticAdaptation()",
        )
        self.assertLess(
            safe.index("runtime.ClearPersistedExperimentData()"),
            safe.index("skee.SetAbsolute("),
        )
        self.assertIn("if (!persistentCleanupSucceeded)", safe)
        self.assertIn("activity.safe_uninstall_cleanup_failed", safe)

    def test_manager_shoe_delete_has_failure_rollback_and_runtime_result(self) -> None:
        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        delete = block(
            manager,
            "void Manager::DeleteShoeData(",
            "void Manager::ForceApply()",
        )
        self.assertNotIn(
            "saved = SaveOverridesLocked() &&",
            delete,
        )
        for required in (
            "const auto overridesSaved =",
            "const auto shapeFitSaved =",
            "const auto clippingSaved =",
            "restoreManagerState",
            "const auto runtimeDelete =",
            "if (!runtimeDelete.succeeded)",
            "activity.shoe_data_not_found",
        ):
            self.assertIn(required, delete)

    def test_profile_target_changes_settle_pending_before_resolution(self) -> None:
        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        for start, end, target_mutation in (
            (
                "void Manager::SetPreferredProfile(",
                "void Manager::SetUnknownShoeStrategy(",
                "m_settings.preferredProfile = preferred;",
            ),
            (
                "void Manager::SetUnknownShoeStrategy(",
                "void Manager::ReloadProfiles(",
                "m_settings.unknownShoeStrategy = a_strategy;",
            ),
            (
                "void Manager::ReloadProfiles(",
                "void Manager::SafeUninstall(",
                "LoadProfiles();",
            ),
        ):
            section = block(manager, start, end)
            settle_at = section.index(
                "if (!SettlePendingCalibrationForTargetChange())"
            )
            self.assertLess(
                settle_at,
                section.index(target_mutation),
                f"{start} must settle Pending before changing its resolution target",
            )
            settlement = section[
                settle_at : section.index(target_mutation)
            ]
            self.assertIn("return;", settlement)

    def test_override_restore_and_shoe_delete_persist_before_pending_settlement(
        self,
    ) -> None:
        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        restore = block(
            manager,
            "void Manager::RestoreOverride(",
            "void Manager::DeleteOverride(",
        )
        restore_save_at = restore.index("SaveOverridesLocked();")
        restore_detach_at = restore.index(
            "DetachExplicitlyPersistedPendingDataLocked("
        )
        restore_rollback_at = restore.index(
            "RollbackPendingCalibrationBeforeMeshRefresh()",
            restore_detach_at,
        )
        self.assertLess(restore_save_at, restore_detach_at)
        self.assertLess(restore_detach_at, restore_rollback_at)
        restore_failed = restore[
            restore.index("if (!saved)") : restore_detach_at
        ]
        self.assertIn("return;", restore_failed)
        self.assertNotIn(
            "RollbackPendingCalibrationBeforeMeshRefresh",
            restore_failed,
        )

        delete = block(
            manager,
            "void Manager::DeleteShoeData(",
            "void Manager::ForceApply()",
        )
        delete_save_at = delete.index(
            "SaveOverridesLocked();"
        )
        delete_runtime_at = delete.index(
            "DeletePersistedShoeData("
        )
        delete_detach_at = delete.index(
            "DetachExplicitlyPersistedPendingDataLocked("
        )
        delete_rollback_at = delete.index(
            "RollbackPendingCalibrationBeforeMeshRefresh()",
            delete_detach_at,
        )
        self.assertLess(delete_save_at, delete_runtime_at)
        self.assertLess(delete_runtime_at, delete_detach_at)
        self.assertLess(delete_detach_at, delete_rollback_at)
        before_detach = delete[:delete_detach_at]
        self.assertGreaterEqual(before_detach.count("if (!saved)"), 2)
        self.assertNotIn(
            "RollbackPendingCalibrationBeforeMeshRefresh",
            before_detach,
        )
        persisted_rollback_at = delete.index(
            "PersistedValueForRollback("
        )
        self.assertLess(
            persisted_rollback_at,
            delete.index("auto restoreManagerState ="),
            "failed delete must capture a Pending-owned Override before building the disk rollback",
        )

    def test_mask_draft_is_unsaved_without_blocking_profile_changes(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn("HasNonPainterUnsavedDraft()", menu)
        self.assertIn(
            "return HasNonPainterUnsavedDraft() ||\n               PainterHasUnsavedMasks();",
            menu,
        )
        profiles = block(menu, "void DrawProfiles()", "void DrawSettings()")
        self.assertIn("HasNonPainterUnsavedDraft()", profiles)
        self.assertIn("profiles.mask_draft_stays_open", profiles)
        self.assertNotIn("g_ui.HasUnsavedDraft()", profiles)

    def test_workbench_shows_owner_and_current_equipment_separately(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        for required in (
            "ClipPainterSessionMatchesSnapshot(",
            "mask_painter.current_object_fmt",
            "mask_painter.draft_owner_fmt",
            "mask_painter.draft_shape_fmt",
            "mask_painter.saved_original_owner_only",
            "g_painter.contextMatchesCurrent",
        ):
            self.assertIn(required, menu)
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        refresh = block(
            runtime,
            "void RefreshMaskPainterGeometryMain(",
            "void SaveMaskPainterSession(",
        )
        self.assertIn("FoldAscii(current->profileId)", refresh)
        self.assertIn("FoldAscii(current->shoeKey)", refresh)
        self.assertIn("current->scope != expectedScope", refresh)

    def test_return_discard_and_safe_uninstall_never_silent_drop(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn(
            "UnknownShoeClipping/MaskPainterSaveFlow.h",
            menu,
        )
        footer = block(
            menu,
            "auto DrawClipMaskPainterFooter(",
            "void DrawCurrentShoeClippingControls",
        )
        self.assertIn("mask_painter.return_to_equipment", footer)
        self.assertIn("g_painter.confirmDiscard = true", footer)
        self.assertNotIn("ResetClipPainter(true)", footer)
        page = block(
            menu,
            "void DrawClipMaskPainterPage(",
            "void DrawCurrentShoeClippingControls",
        )
        blocked = page[
            page.index("if (settings.safeUninstallMode ||"):
            page.index("if (g_painter.phase == ClipPainterUi::Phase::loading)")
        ]
        self.assertIn("if (!PainterHasUnsavedMasks())", blocked)
        self.assertIn("ResetClipPainter(true);", blocked)
        self.assertIn("mask_painter.enable_and_continue", blocked)
        self.assertIn("mask_painter.resume_safe_uninstall_help", blocked)
        self.assertIn("a_manager.SetSetting(", blocked)
        self.assertIn("a_manager.ResumeAutomaticAdaptation();", blocked)
        self.assertIn("mask_painter.discard_and_return", blocked)
        self.assertIn("ReturnFromClipPainter();", blocked)
        self.assertNotIn("Delete", blocked)
        self.assertIn("mask_painter.discard_and_return", page)
        self.assertIn("ReturnFromClipPainter()", page)
        self.assertLess(
            page.index("PollPendingUiSaves(a_manager);"),
            page.index("if (settings.safeUninstallMode ||"),
        )
        save_flow = block(
            menu,
            "void AdvanceClipMaskPainterSave(",
            "// 纯 UI 抽取：遮罩操作栏",
        )
        for required in (
            "ResolveMaskPainterSaveAction(",
            "GetMaskPainterSaveResult(",
            "g_painter.saving = false;",
            "savedDraft.committedHidden =",
            "g_painter.message",
        ):
            self.assertIn(required, save_flow)
        event = menu[menu.index("void __stdcall OnMenuEvent"):]
        self.assertIn("!PainterHasUnsavedMasks()", event)
        settings = menu[menu.index("void DrawSettings()"):]
        self.assertIn("g_ui.pendingSafeUninstall", settings)
        self.assertIn("settings.safe_uninstall_unsaved", settings)

    def test_feature_gates_match_ui_and_runtime(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        evaluate = block(
            runtime,
            "void EvaluateMain(",
            "StockingMeshRefreshResult ValidateShapeFitBaseline(",
        )
        self.assertIn("const bool runtimeEnabled =\n\t\t\t\t!settings.safeUninstallMode;", evaluate)
        self.assertIn("clippingRequested ?\n\t\t\t\t\t\tResolveMaskLayer(", evaluate)
        self.assertIn("clippingRequested &&\n\t\t\t\t\t\t\t!snapshot.shoeKey.empty() ?", evaluate)

        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn(
            "!settings.safeUninstallMode &&\n            settings.clippingExperiment &&",
            menu,
        )
        self.assertIn("mask_painter.clipping_disabled_readonly", menu)

    def test_auto_calibration_checks_gates_and_rolls_back_before_clear(self) -> None:
        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        auto = block(
            manager,
            "void Manager::AutoCalibrateCurrent()",
            "void Manager::OnAutoCalibrationFlatReferenceCaptured(",
        )
        self.assertIn("normalMorphWritesAllowed &&", auto)
        self.assertIn("skeeAvailable;", auto)
        self.assertIn("activity.auto_calibrate_clean_base_failed", auto)
        self.assertIn("activity.auto_calibrate_morph_clear_failed", auto)
        self.assertIn("RollbackPendingCalibrationBeforeMeshRefresh();", auto)
        self.assertIn("runtime.ResetShapeFitSession();", auto)
        refresh_failure = auto[
            auto.index("const auto refreshResult ="):
            auto.index("auto* player =", auto.index("const auto refreshResult ="))
        ]
        for required in (
            "if (!refreshResult.complete)",
            "RollbackPendingCalibrationBeforeMeshRefresh();",
            "runtime.ResetShapeFitSession();",
            "return;",
        ):
            self.assertIn(required, refresh_failure)
        self.assertIn(
            "Clipping::StockingMeshBaseCommitMode::deferred,",
            refresh_failure,
        )
        morph_failure = auto[
            auto.index("if (!cleared)"):
            auto.index("} else {", auto.index("if (!cleared)"))
        ]
        for required in (
            "RollbackPendingCalibrationBeforeMeshRefresh();",
            "runtime.ResetShapeFitSession();",
            "return;",
        ):
            self.assertIn(required, morph_failure)
        self.assertNotIn("RequestShapeFitCalibration(", morph_failure)
        self.assertNotIn(
            "runtime.ActivateDeferredStockingMeshBase(",
            auto,
            "Automatic calibration must activate after the queued SKEE Morph update",
        )
        self.assertIn("runtimePendingTransaction", auto)
        self.assertIn(
            "runtime.PendingDeferredStockingMeshBaseTransaction();",
            auto,
        )
        self.assertIn(
            "managerPendingTransaction != 0 &&\n"
            "                       runtimePendingTransaction == 0",
            auto,
        )
        self.assertIn("skee.QueueModelUpdate(", auto)
        self.assertIn("autoCalibrationTransaction", auto)

        setter = block(
            manager,
            "void Manager::SetSetting(",
            "void Manager::SetClippingTuning(",
        )
        self.assertIn("m_settings = previousSettings;", setter)
        self.assertIn("if (!saved) {\n            return;\n        }", setter)
        self.assertIn("runtime.ResetShapeFitSession();", setter)

    def test_auto_calibration_flat_capture_runs_before_clear_and_waits_for_skee(self) -> None:
        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        skee = (WORKSPACE / "src" / "SKEEIntegration.cpp").read_text(
            encoding="utf-8"
        )
        auto = block(
            manager,
            "void Manager::AutoCalibrateCurrent()",
            "void Manager::OnAutoCalibrationFlatReferenceCaptured(",
        )
        capture = block(
            manager,
            "void Manager::OnAutoCalibrationFlatReferenceCaptured(",
            "void Manager::OnAutoCalibrationResolved(",
        )

        self.assertIn(
            "NeedsFlatReferenceCaptureForAutoCalibration(",
            auto,
        )
        capture_pending = auto[
            auto.index("hadPendingFlatCapture"):
            auto.index("bool hadPendingCalibration = false;")
        ]
        active_capture = capture_pending[
            :capture_pending.index("if (hadUnqueuedFlatCapture)")
        ]
        self.assertIn(
            "activity.auto_calibrate_in_progress",
            active_capture,
        )
        self.assertNotIn(
            "RollbackPendingCalibrationBeforeMeshRefresh();",
            active_capture,
            "a repeated click must let a queued capture finish",
        )
        self.assertIn(
            "hadUnqueuedFlatCapture",
            capture_pending,
        )
        self.assertIn(
            "flatReferenceCaptureQueued",
            capture_pending,
        )
        self.assertIn(
            "RollbackPendingCalibrationBeforeMeshRefresh();",
            capture_pending[
                capture_pending.index("if (hadUnqueuedFlatCapture)"):
            ],
            "an unqueued capture request must be recoverable on retry",
        )
        self.assertIn("captureRequest", auto)
        self.assertLess(
            auto.index("ApplyChannels("),
            auto.index("skee.QueueModelUpdate("),
        )
        self.assertLess(
            auto.index("skee.QueueModelUpdate("),
            auto.index("m_overrides.erase(*scopedKey);"),
            "flat-reference preparation must not clear saved Overrides before capture succeeds",
        )
        capture_queue_at = auto.index("skee.QueueModelUpdate(")
        self.assertLess(
            capture_queue_at,
            auto.index(
                "flatReferenceCaptureQueued =",
                capture_queue_at,
            ),
            "capture must be marked in-flight only after its model update is queued",
        )

        validate_at = capture.index(
            'runtime.ValidateShapeFitBaseline(\n'
            '            "auto_calibrate_flat_reference_capture")'
        )
        restore_at = capture.index(
            'restorePendingCapture("reference_capture_complete")',
            validate_at,
        )
        resume_at = capture.index("AutoCalibrateCurrent();", restore_at)
        self.assertLess(
            validate_at,
            restore_at,
        )
        self.assertLess(
            restore_at,
            resume_at,
            "the restored Morph update must be queued before auto calibration resumes",
        )
        self.assertIn(
            "RollbackPendingCalibrationBeforeMeshRefresh();",
            capture,
        )

        model_update_at = skee.index(
            "ApplyBodyMorphs(actor, false)"
        )
        capture_callback_at = skee.index(
            "OnAutoCalibrationFlatReferenceCaptured(",
            model_update_at,
        )
        self.assertLess(model_update_at, capture_callback_at)
        self.assertIn(
            "morph_update_actor_unavailable",
            skee,
        )
        self.assertIn(
            "morph_update_not_3d_loaded",
            skee,
        )
        self.assertIn(
            "VisitPendingModelUpdateActions(",
            skee,
        )
        self.assertNotIn(
            "autoCalibrationFlatCaptureRequest == 0 &&",
            skee,
            "capture completion must not suppress coalesced transaction or runtime continuations",
        )
        self.assertLess(
            capture_callback_at,
            skee.index(
                "ContinueDeferredStockingMeshBaseForAutoCalibration(",
                capture_callback_at,
            ),
            "flat capture must complete before the normal deferred calibration path",
        )
        self.assertLess(
            capture.index("if (!a_modelUpdateSucceeded)"),
            capture.index(
                'runtime.ValidateShapeFitBaseline(\n'
                '            "auto_calibrate_flat_reference_capture")'
            ),
            "a failed or incomplete SKEE update must restore before geometry capture",
        )
        capture_decision_at = capture.index(
            "DecideFlatReferenceCapture("
        )
        self.assertLess(
            capture.index("MakeArmorIdentity("),
            capture_decision_at,
            "capture must re-read the live worn equipment before accepting the reference",
        )
        self.assertIn(
            "m_appliedChannelOwner.find(",
            capture,
        )
        self.assertIn(
            "skee.GetNamespacedMorphValue(",
            capture,
        )
        self.assertLess(
            capture_decision_at,
            validate_at,
            "the current NoHeel value and owner must be checked before saving geometry",
        )
        rejected_capture = capture[
            capture_decision_at : capture.index(
                "runtime.SetFootReferenceState(",
                capture_decision_at,
            )
        ]
        self.assertIn("restorePendingCapture(reason)", rejected_capture)
        self.assertIn("return;", rejected_capture)

    def test_archive_restore_and_delete_remain_distinct(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        archive = block(
            menu,
            "void DrawShoeRecordArchive(",
            "void DrawShoeManagement()",
        )
        self.assertIn("a_manager.RestoreOverride(row.key);", archive)
        self.assertIn("a_manager.DeleteShoeData(row.key);", archive)
        self.assertLess(
            archive.index("a_manager.RestoreOverride(row.key);"),
            archive.index("a_manager.DeleteShoeData(row.key);"),
        )

    def test_defaults_never_use_preview_or_applied_as_profile_baseline(self) -> None:
        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        self.assertIn('snapshot.defaultChannelSource = "profile";', manager)
        self.assertNotIn('snapshot.defaultChannelSource = "preview";', manager)
        self.assertNotIn('snapshot.defaultChannelSource = "applied";', manager)

    def test_settings_and_resume_restore_memory_before_runtime_use(self) -> None:
        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        for start, end in (
            ("void Manager::SetPreferredProfile(", "void Manager::SetUnknownShoeStrategy("),
            ("void Manager::SetUnknownShoeStrategy(", "void Manager::ReloadProfiles("),
            ("void Manager::ResumeAutomaticAdaptation()", "void Manager::OpenConfigDirectory("),
        ):
            section = block(manager, start, end)
            self.assertIn("previousSettings", section)
            self.assertTrue(
                "if (!saved)" in section or
                "if (!settingsSaved)" in section
            )
            self.assertIn("return;", section)

    def test_open_config_directory_uses_physical_vfs_backing_path(self) -> None:
        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        self.assertIn("NormalizePhysicalPath(", manager)
        self.assertIn("ResolvePhysicalDirectoryPath(", manager)
        for required in (
            "::CreateFileW(",
            "FILE_READ_ATTRIBUTES",
            "FILE_FLAG_BACKUP_SEMANTICS",
            "::GetFinalPathNameByHandleW(",
            "FILE_NAME_NORMALIZED | VOLUME_NAME_DOS",
        ):
            self.assertIn(required, manager)

        opener = block(
            manager,
            "void Manager::OpenConfigDirectory() const",
            "}  // namespace CosAdaptive",
        )
        self.assertLess(
            opener.index("fs::create_directories(absolute, ec);"),
            opener.index("ResolvePhysicalDirectoryPath(absolute)"),
        )
        self.assertIn("if (ec)", opener)
        self.assertIn("const auto launchPath =", opener)
        self.assertIn(
            "::ShellExecuteW(nullptr, L\"open\", launchPath.c_str()",
            opener,
        )
        self.assertNotIn(
            "::ShellExecuteW(nullptr, L\"open\", absolute.c_str()",
            opener,
        )

    def test_new_user_facing_keys_exist_in_both_languages(self) -> None:
        keys = {
            "mask_painter.current_object_fmt",
            "mask_painter.draft_owner_fmt",
            "mask_painter.return_to_equipment",
            "mask_painter.discard_and_return",
            "mask_painter.enable_and_continue",
            "mask_painter.enable_and_continue_help",
            "mask_painter.resume_safe_uninstall_help",
            "mask_painter.geometry_stale_unsaved",
            "mask_painter.clipping_disabled_readonly",
            "profiles.mask_draft_stays_open",
            "settings.safe_uninstall_unsaved",
            "settings.shape_fit_toggle_busy",
            "activity.safe_uninstall_cleanup_failed",
            "activity.auto_calibrate_rollback_failed",
            "status.safe_uninstall.persistence_failed",
        }
        for language in ("en", "zh-CN"):
            strings = json.loads(
                (
                    WORKSPACE
                    / "data"
                    / "localization"
                    / f"{language}.json"
                ).read_text(encoding="utf-8")
            )["strings"]
            missing = keys - strings.keys()
            self.assertFalse(missing, f"{language} missing {sorted(missing)}")


if __name__ == "__main__":
    unittest.main()
