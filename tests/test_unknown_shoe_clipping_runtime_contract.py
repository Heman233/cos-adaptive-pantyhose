from __future__ import annotations

import re
import unittest
from pathlib import Path


WORKSPACE = Path(__file__).resolve().parents[1]


class UnknownShoeClippingRuntimeContractTests(unittest.TestCase):
    def test_runtime_is_opt_in_for_normal_builds(self) -> None:
        cmake = (WORKSPACE / "CMakeLists.txt").read_text(encoding="utf-8")
        self.assertRegex(
            cmake,
            r'option\(COS_BUILD_UNKNOWN_SHOE_CLIPPING_RUNTIME\s+'
            r'"[^"]+"\s+OFF\)',
        )
        self.assertIn("COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT=1", cmake)

    def test_runtime_uses_no_code_hooks_or_asset_writes(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        for forbidden in (
            "write_vfunc",
            "write_call",
            "write_branch",
            "safe_write",
            "SaveBinary",
            "NiFile::Save",
        ):
            self.assertNotIn(forbidden, runtime)
        for required in (
            "CreateDeepCopy",
            "ConvertIndicesToUint16",
            "RendererLock",
            "RestoreAdoptedPartition",
            "PartitionsMatch",
            "toeRegionDepth",
            "toeCoverDistance",
            "relaxToeBoundary",
            "toeOverflowDistance",
            "toeOverflowMargin",
            "toeOverflowRings",
            "surfaceOverflowDistance",
            "surfaceOverflowRings",
            "skinPartition = copiedPointer",
            "skinPartition = entry.original",
            "rawVertexData",
            "vertexBuffer",
            "UploadBufferLocked",
        ):
            self.assertIn(required, runtime)
        self.assertNotIn("a_plan.culledIndices.data()", runtime)
        self.assertNotIn("envelopeOverflow", runtime)

    def test_shape_fit_shares_one_reversible_partition_owner(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            "CaptureTargetFeetGeometries",
            "ShapeFit::PlanShapeFit",
            "VertexCodec::EncodeAndVerifyPositions",
            "VertexCodec::DecodePositions",
            "unsafe_or_shared_vertex_buffer",
            "vertex_position_encode_verify_failed",
            "vertex_upload_failed",
            "PartitionsMatch",
            "shapeFit.exchange",
            "fit_shapes={}",
            "fit_max_push={:.3f}",
            "fit_max_pull={:.3f}",
        ):
            self.assertIn(required, runtime)
        self.assertNotIn("clip_skin_partition", runtime)
        self.assertNotIn("shape_fit_partition", runtime)

    def test_manual_mask_and_independent_shape_fit_rebuild_from_pristine_mesh(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        start = runtime.index("void EvaluateMain(")
        end = runtime.index("bool ApplyPlan(", start)
        block = runtime[start:end]
        for required in (
            "const bool clippingRequested = settings.clippingExperiment;",
            "MergeManualClipMask(",
            "EnsureMaskStoreLoaded()",
            "const bool fitRequested =",
            "settings.shapeFitExperiment &&",
            "this->shapeFit.load() &&",
            "shapeFitStrength > 0",
            "ShapeFit::PlanShapeFit(\n\t\t\t\t\t\t\tbaseStockingView",
            "CountShapeFitShoePenetrations(",
            "constexpr std::array<float, 5> kFitScales",
            "visibleVertices",
            "if (!RestoreApplied(\"recompute\"))",
        ):
            self.assertIn(required, block)
        self.assertNotIn("PlanClipping(", block)
        self.assertIn("AdoptedRestore::replaced", runtime)
        self.assertIn("partition became unavailable", block)

    def test_runtime_evaluations_are_debounced_and_never_self_requeued(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        dispatch_start = runtime.index("void DispatchLoop()")
        dispatch_end = runtime.index("void Register()", dispatch_start)
        dispatch_block = runtime[dispatch_start:dispatch_end]
        request_start = runtime.index("void Runtime::RequestEvaluation")
        request_end = runtime.index("void Runtime::RestoreNow", request_start)
        request_block = runtime[request_start:request_end]
        for required in (
            "std::condition_variable dispatchCv",
            "std::uint64_t dispatchGeneration",
            "kEvaluationDebounce",
            "dispatchCv.wait_for(",
            "taskQueued.load()",
            "EvaluateMain(reason);",
            "taskQueued.store(false);",
            "dispatchCv.notify_one();",
        ):
            self.assertIn(required, runtime)
        self.assertIn("tasks->AddTask(", dispatch_block)
        self.assertLess(
            dispatch_block.index("EvaluateMain(reason);"),
            dispatch_block.rindex("taskQueued.store(false);"),
        )
        self.assertNotIn("tasks->AddTask(", request_block)
        self.assertIn("++m_impl->dispatchGeneration", request_block)
        self.assertIn("m_impl->dispatchCv.notify_one()", request_block)

    def test_rebuilt_partition_retires_old_copy_and_preserves_morph_delta(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        restore_start = runtime.index("AdoptedRestore RestoreAdoptedPartition")
        restore_end = runtime.index("class EventSink", restore_start)
        restore_block = runtime[restore_start:restore_end]
        for required in (
            "AdoptedRestore::replaced",
            "exactOurs",
            "indexChanged",
            "EncodeAndVerifyPositions(",
            "const bool a_fullPrecision",
        ):
            self.assertIn(required, restore_block)
        applied_start = runtime.index("bool RestoreApplied")
        applied_end = runtime.index("void SetStatus", applied_start)
        applied_block = runtime[applied_start:applied_end]
        for required in (
            "adopted == AdoptedRestore::replaced",
            "++replacedCount",
            "Retire(entry.ours)",
            "continue;",
        ):
            self.assertIn(required, applied_block)
        self.assertNotIn("restore skipped", applied_block)

    def test_static_shoe_and_target_geometry_are_cached_until_equipment_changes(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            "geometryCacheRefresh.exchange(false)",
            "cachedShoeRoot == feet.partClone.get()",
            "cachedTargetRoot == feet.partClone.get()",
            "shoe = &cachedShoe",
            "targetFeet = &cachedTarget",
            'a_reason == "equip"',
            "m_impl->geometryCacheRefresh.store(true)",
            "cache_shoe={} cache_target={}",
            "capture_ms={}",
        ):
            self.assertIn(required, runtime)

    def test_experimental_learn_action_requests_real_runtime_fit(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        for required in (
            'L("settings.shape_fit_apply")',
            "a_manager.AutoFitCurrent(roundedShapeFit)",
            "COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT",
        ):
            self.assertIn(required, menu)
        for required in (
            "void Manager::AutoFitCurrent(const int a_strength)",
            "m_settings.shapeFitExperiment = true",
            "m_settings.clippingShapeFit = true",
            "SaveShapeFitTuningLocked()",
            "runtime.SetShapeFitTuning(true, strength)",
            'runtime.RequestEvaluation("auto_fit_button")',
            'Localization::Tr("activity.auto_fit_unavailable")',
        ):
            self.assertIn(required, source)
        auto_fit = source[
            source.index("void Manager::AutoFitCurrent(const int a_strength)"):
            source.index(
                "auto Manager::SaveCurrent",
                source.index(
                    "void Manager::AutoFitCurrent(const int a_strength)"
                ),
            )
        ]
        self.assertNotIn("m_settings.clippingExperiment = true", auto_fit)
        self.assertNotIn("m_clippingTuning[shoeKey]", auto_fit)

    def test_persistence_keeps_shape_fit_and_clipping_independent(self) -> None:
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        clipping_start = source.index("void Manager::SetClippingTuning")
        clipping_end = source.index(
            "void Manager::SetShapeFitTuning", clipping_start
        )
        clipping_block = source[clipping_start:clipping_end]
        shape_start = clipping_end
        shape_end = source.index("void Manager::SetLanguage", shape_start)
        shape_block = source[shape_start:shape_end]
        for required in (
            "SaveClippingTuningLocked()",
            "runtime.SetTuning(",
        ):
            self.assertIn(required, clipping_block)
        for forbidden in (
            "SetShapeFitTuning",
            "SaveShapeFitTuningLocked",
            "m_shapeFitTuning[shoeKey]",
            "shape-fit-tuning.json",
        ):
            self.assertNotIn(forbidden, clipping_block)
        for required in (
            "SaveShapeFitTuningLocked()",
            "runtime.SetShapeFitTuning",
        ):
            self.assertIn(required, shape_block)
        for forbidden in (
            "SetClippingTuning",
            "SaveClippingTuningLocked",
            "m_clippingTuning[shoeKey]",
            "clipping-tuning.json",
        ):
            self.assertNotIn(forbidden, shape_block)
        self.assertIn("clipping-tuning.json", source)
        self.assertIn("shape-fit-tuning.json", source)

    def test_all_verified_stockings_use_manager_matching(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        self.assertNotIn("kStockingRule", runtime)
        for required in (
            "snapshot.stockingApplicable",
            "snapshot.profileVerified",
            "kCalves",
            "kModMisc1",
            "CaptureAllStockingGeometries",
        ):
            self.assertIn(required, runtime)

    def test_all_opaque_shoes_are_discovered_geometrically(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            "CaptureAllShoeGeometries",
            "IsOpaqueLightingShape",
            "kFaceGenRGBTint",
        ):
            self.assertIn(required, runtime)
        self.assertNotIn("CleanupMode", runtime)
        self.assertNotIn("kShoeRules", runtime)
        self.assertNotIn("explicit experiment allowlist", runtime)

    def test_legacy_tuning_is_retained_but_only_hints_use_planner(self) -> None:
        header = (WORKSPACE / "src" / "CosAdaptive.h").read_text(encoding="utf-8")
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        settings = (WORKSPACE / "data" / "settings.ini").read_text(
            encoding="utf-8"
        )

        self.assertIn(
            "kUnknownShoeClippingStrengthDefault = 50",
            header,
        )
        for required in (
            "int clippingSurfaceStrength",
            "int clippingToeStrength",
            "bool clippingIslandCleanup = false",
            "bool clippingShapeFit = true",
            "int clippingShapeFitStrength",
            "struct ShapeFitTuning",
            "std::string_view a_shoeKey",
            "bool a_islandCleanup",
        ):
            self.assertIn(required, header)
        for required in (
            "UnknownShoeClippingSurfaceStrength",
            "UnknownShoeClippingToeStrength",
            "CleanUnknownShoeIslands",
            "FitUnknownShoeShape",
            "UnknownShoeShapeFitStrength",
            "ClampClippingStrength",
            "void Manager::SetClippingTuning",
            "clipping_tuning_changed",
            "clipping-tuning.json",
            "shape-fit-tuning.json",
            "m_clippingTuning",
            "m_shapeFitTuning",
            "clippingTuningSaved",
            "shapeFitTuningSaved",
        ):
            self.assertIn(required, source)
        for required in (
            "##shape-fit-experiment",
            "##shape-fit-strength",
            "##shape-fit-apply",
            "##shape-fit-reset",
            "##clipping-experiment",
            "clipping_manual_only_help",
            "AutoFitCurrent(",
            "shapeFitDirty",
        ):
            self.assertIn(required, menu)
        for required in (
            "MakeHintPlannerConfig()",
            "SurfaceOverflowDistance",
            "SurfaceOverflowRings",
            "ToeOverflowDistance",
            "ToeOverflowRings",
            "config.surfaceEnabled = true",
            "config.toeEnabled = true",
            "config.islandCleanupDistance = 0.0F",
            "config.maxIslandCleanupTriangles = 0",
            "config.surfaceOverflowMaxVerticesTotal",
            "config.bridgeCleanupErosionRings",
            "shapeFitStrength.load()",
            "shapeFitConfig.maxBindDistance",
            "shapeFitConfig.maximumEdgeStretch",
            "manual_reapply_ms={}",
            "morph_deferred={}",
        ):
            self.assertIn(required, runtime)
        self.assertNotIn("plannerConfig.maxHiddenTriangleFraction =", runtime)
        self.assertIn(
            "UnknownShoeClippingSurfaceStrength = 0",
            settings,
        )
        self.assertIn(
            "UnknownShoeClippingSurfaceCurveVersion = 2",
            settings,
        )
        self.assertIn(
            "UnknownShoeClippingToeStrength = 50",
            settings,
        )
        self.assertIn("CleanUnknownShoeIslands = false", settings)
        self.assertIn("FitUnknownShoeShape = true", settings)
        self.assertIn("UnknownShoeShapeFitStrength = 50", settings)
        self.assertIn("EnableUnknownShoeShapeFit = false", settings)
        self.assertIn("EnableUnknownShoeClipping = true", settings)

    def test_clipping_module_is_first_page_enabled_by_default_and_per_shoe(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        package = (
            WORKSPACE / "tools" / "package_experimental.ps1"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        shoes_start = menu.index("void DrawShoeManagement()")
        settings_start = menu.index("void DrawSettings()")
        shoes_block = menu[shoes_start:settings_start]
        settings_block = menu[settings_start:]
        self.assertIn(
            "DrawCurrentShoeClippingControls(manager, snapshot)",
            shoes_block,
        )
        self.assertLess(
            shoes_block.index("DrawCurrentShoeClippingControls(manager, snapshot)"),
            shoes_block.index('L("shoes.current_data")'),
        )
        self.assertNotIn("clipping-tuning", settings_block)

        clipping_start = menu.index(
            "void DrawCurrentShoeClippingControls",
            menu.index("void DrawClipMaskPainterPage"),
        )
        clipping_end = menu.index("void DrawShoeManagement", clipping_start)
        clipping_block = menu[clipping_start:clipping_end]
        clipping_block = re.sub(
            r"#if 0.*?#endif",
            "",
            clipping_block,
            flags=re.DOTALL,
        )
        for required in (
            'L("settings.runtime_section")',
            'L("settings.shape_fit_title")',
            'L("settings.clipping_title")',
            "a_manager.AutoFitCurrent(",
            "a_snapshot.shoeKey",
            "pendingShapeFitStrength",
        ):
            self.assertIn(required, clipping_block)
        self.assertNotIn("clipping_mask_painter_open", clipping_block)
        self.assertNotIn("pendingSurfaceStrength", clipping_block)
        self.assertNotIn("a_manager.SetClippingTuning(", clipping_block)
        self.assertIn(
            "@{ Key = 'EnableUnknownShoeClipping'; Value = 'true' }",
            package,
        )
        self.assertIn(
            "manual_clipping_enabled_in_packaged_settings = $true",
            package,
        )
        self.assertIn("FitUnknownShoeShape", package)
        self.assertIn("UnknownShoeShapeFitStrength", package)
        self.assertIn(
            "@{ Key = 'CleanUnknownShoeIslands'; Value = 'false' }",
            package,
        )
        self.assertIn("EnableUnknownShoeShapeFit", package)
        self.assertIn("default_language = 'en'", package)

    def test_planner_has_bounded_disconnected_island_cleanup(self) -> None:
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClipPlanner.h"
        ).read_text(encoding="utf-8")
        planner = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClipPlanner.cpp"
        ).read_text(encoding="utf-8")
        native_test = (
            WORKSPACE / "tests" / "native" / "unknown_shoe_clipping_tests.cpp"
        ).read_text(encoding="utf-8")

        for required in (
            "islandCleanupDistance",
            "maxIslandCleanupTriangles",
            "islandCleanupVertices",
            "islandCleanupTriangles",
        ):
            self.assertIn(required, header)
        for required in (
            "CleanupDisconnectedIslands",
            "index == largestComponent",
            "componentNearVertices",
            "componentHasIneligibleVertex",
            "CleanupBridgedFootSoleResidue",
            "bridgeCleanupErosionRings",
        ):
            self.assertIn(required, planner)
        self.assertNotIn("a_stats.eligibleTriangles / 10U", planner)
        self.assertIn(
            "TestDisconnectedNearShoeIslandIsCleanedWithoutConnectedSeed",
            native_test,
        )

    def test_runtime_follows_the_flatrim_se_ae_build_matrix(self) -> None:
        preset = (WORKSPACE / "CMakePresets.json").read_text(encoding="utf-8")
        cmake = (WORKSPACE / "CMakeLists.txt").read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")

        self.assertIn('"ENABLE_SKYRIM_SE": "ON"', preset)
        self.assertIn('"ENABLE_SKYRIM_AE": "ON"', preset)
        self.assertIn("SE+AE runtime clipping experiment", cmake)
        start = runtime.index(
            "const auto settings = Manager::GetSingleton().GetSettings()"
        )
        block = runtime[start : runtime.index("SetStatus", start)]
        self.assertNotIn("REL::Module::IsAE()", block)
        self.assertIn('REL::Module::IsAE() ? "AE" : "SE"', runtime)
        self.assertIn("experiment runtime registered; runtime={}", runtime)

    def test_zero_percent_is_a_true_disabled_mode_boundary(self) -> None:
        planner_header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClipPlanner.h"
        ).read_text(encoding="utf-8")
        planner = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClipPlanner.cpp"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            "bool surfaceEnabled",
            "bool toeEnabled",
            "surfaceDirectTriangles",
            "toeDirectTriangles",
        ):
            self.assertIn(required, planner_header)
        for required in (
            "surfaceDirect",
            "toeDirect",
            "surfaceEdge",
            "toeEdge",
            "a_config.surfaceEnabled",
            "a_config.toeEnabled",
        ):
            self.assertIn(required, planner)
        for required in (
            "MakeHintPlannerConfig()",
            "config.surfaceEnabled = true",
            "config.toeEnabled = true",
            "const bool clippingRequested = settings.clippingExperiment;",
            "fitRequested =",
            "shapeFitStrength > 0",
        ):
            self.assertIn(required, runtime)
        self.assertNotIn("MakePlannerConfig()", runtime)

    def test_surface_curve_schema_and_new_defaults_do_not_rewrite_old_records(self) -> None:
        header = (WORKSPACE / "src" / "CosAdaptive.h").read_text(
            encoding="utf-8"
        )
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        settings = (WORKSPACE / "data" / "settings.ini").read_text(
            encoding="utf-8"
        )
        package = (
            WORKSPACE / "tools" / "package_experimental.ps1"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            "kUnknownShoeClippingSurfaceStrengthDefault = 0",
            "kUnknownShoeClippingToeStrengthDefault = 50",
            "surfaceCurveVersion",
        ):
            self.assertIn(required, header)
        for required in (
            "UnknownShoeClippingSurfaceCurveVersion",
            '"schemaVersion", 2',
            '"surfaceCurveVersion"',
            "kUnknownShoeClippingSurfaceCurveVersion",
        ):
            self.assertIn(required, source)
        self.assertIn("SurfaceCurveVersion::bounded", runtime)
        self.assertIn("UnknownShoeClippingSurfaceStrength = 0", settings)
        self.assertIn(
            "UnknownShoeClippingSurfaceCurveVersion = 2",
            settings,
        )
        self.assertIn(
            "@{ Key = 'UnknownShoeClippingSurfaceStrength'; Value = '0' }",
            package,
        )
        self.assertIn(
            "@{ Key = 'UnknownShoeClippingSurfaceCurveVersion'; Value = $surfaceCurveVersion }",
            package,
        )
        self.assertIn("$surfaceCurveVersion", package)
        self.assertIn("{ '1' } else { '2' }", package)

    def test_shape_fit_publishes_structured_disabled_and_failure_states(self) -> None:
        runtime_header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.h"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        shape = (
            WORKSPACE / "src" / "UnknownShoeShapeFit" / "ShapeFitPlanner.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            "ShapeFitState",
            "disabled",
            "missingFeet",
            "noSafeVertices",
            "skippedForPenetration",
        ):
            self.assertIn(required, runtime_header)
        for required in (
            "fitRequested =",
            "shapeFitStrength > 0",
            "ShapeFitState::disabled",
            "ShapeFitState::missingFeet",
            "ShapeFitState::noSafeVertices",
            "ShapeFitState::applied",
            "ShapeFitState::reduced",
            "ShapeFitState::skippedForPenetration",
        ):
            self.assertIn(required, runtime)
        self.assertIn("ShapeFitStatus::disabled", shape)
        self.assertIn('"strength_zero"', shape)

    def test_experimental_packager_does_not_consume_following_ini_section(self) -> None:
        package = (
            WORKSPACE / "tools" / "package_experimental.ps1"
        ).read_text(encoding="utf-8")
        self.assertIn("[^\\r\\n]*", package)
        self.assertIn(
            "$settings = [regex]::Replace($settings, '\\r?\\n', \"`r`n\")",
            package,
        )
        self.assertNotIn("(?m)^($key\\s*=\\s*).*$", package)
        self.assertNotIn(
            "(?m)^(PreferredProfile\\s*=\\s*).*$",
            package,
        )

    def test_manual_mask_store_is_per_pair_topology_and_reversible(self) -> None:
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClipMaskStore.h"
        ).read_text(encoding="utf-8")
        source = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClipMaskStore.cpp"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        native = (
            WORKSPACE / "tests" / "native" / "clip_mask_painter_tests.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            "profileId",
            "stockingKey",
            "shoeKey",
            "shapeName",
            "topology",
            "keepVisible",
            "TopologySignature",
            "MergeManualClipMask",
        ):
            self.assertIn(required, header)
        for required in (
            '"schemaVersion", 3',
            '"subdivision"',
            '"refinedParents"',
            ".bak",
            "MoveFileExW",
            "NormalizeTriangleRanges",
            "topologyMismatch",
        ):
            self.assertIn(required, source)
        for required in (
            "EnsureMaskStoreLoaded",
            "MergeManualClipMask(",
            "manual_hidden={}",
            "manual_kept={}",
            "manual_stale={}",
            "SaveMaskPainterSession",
            "clipping-masks.json",
            "CloseMaskPainter",
        ):
            self.assertIn(required, runtime)
        self.assertIn("TestManualMaskMergeAndTopologyMismatch", native)
        self.assertIn("TestStoreRoundTripAndReplace", native)

    def test_mesh_subdivision_is_gated_reversible_and_diagnosable(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        package = (
            WORKSPACE / "tools" / "package_experimental.ps1"
        ).read_text(encoding="utf-8")
        try_block = runtime[
            runtime.index("bool TrySubdividePartition(") :
            runtime.index("bool ApplyPlan(")
        ]
        for required in (
            "subdivision_buffer_missing",
            "subdivision_shared_buffer_storage",
            "subdivision_cpu_skin_arrays",
            "a_part.bones != nullptr",
            "a_part.weights != nullptr",
            "a_part.vertexMap != nullptr",
            "a_part.bonePalette != nullptr",
            "a_part.triList != nullptr",
            "subdivision_unsupported_vertex_flags",
            "BuildAdaptiveMidpointTopology(",
            "a_refinedParents",
            "subdivision_capacity",
            "subdivision_gpu_buffer_create_failed",
            "subdivision_cpu_alloc_failed",
            "a_part.vertices =",
            "a_part.triangles =",
            "a_copied->vertexCount =",
        ):
            self.assertIn(required, try_block)

        for required in (
            "a_manualRecord->identity.subdivision == 2",
            "TrySubdividePartition(",
            "subdivision fallback shape=",
            "subdivision applied shape=",
            "SelectAdaptiveRefinedParents",
            "chooseWithMirror",
            "BuildMirrorTriangleMap(",
            "RefinedParentLimit",
            "RemapFullSubdivisionRangesToAdaptive",
            "CollapseMappedChildRangesToParents",
            "record.refinedParents =",
            "applied.subdivided = subdivided",
            "if (entry.subdivided)",
        ):
            self.assertIn(required, runtime)
        self.assertIn(
            'L(part.subdivision == 2 ?\n'
            '              "mask_painter.triangle_mode_subdivided" :\n'
            '              "mask_painter.triangle_mode")',
            menu,
        )
        self.assertNotIn("Runtime mesh subdivision is still", package)
        self.assertIn(
            "Local four-way midpoint subdivision is an experimental prototype",
            package,
        )
        self.assertIn("not yet\n  full skeletal-weight interpolation", package)
        self.assertIn(
            "Symmetric brush edits are enabled by default",
            package,
        )
        self.assertIn(
            "any hidden child\n  triangle expands to its original parent triangle",
            package,
        )

    def test_experiment_clipping_defaults_on_but_user_can_disable_it(self) -> None:
        header = (WORKSPACE / "src" / "CosAdaptive.h").read_text(
            encoding="utf-8"
        )
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        settings = (WORKSPACE / "data" / "settings.ini").read_text(
            encoding="utf-8"
        )
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        package = (
            WORKSPACE / "tools" / "package_experimental.ps1"
        ).read_text(encoding="utf-8")
        self.assertIn("bool clippingExperiment = true;", header)
        self.assertIn(
            '"EnableUnknownShoeClipping",\n'
            '                true);',
            source,
        )
        self.assertIn("EnableUnknownShoeClipping = true", settings)
        self.assertIn(
            "@{ Key = 'EnableUnknownShoeClipping'; Value = 'true' }",
            package,
        )
        self.assertIn("SettingId::kClippingExperiment", menu)
        self.assertIn(
            "m_settings.clippingExperiment = a_value;",
            source,
        )

    def test_mask_painter_math_is_testable_and_depth_gated(self) -> None:
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "MaskPainterMath.h"
        ).read_text(encoding="utf-8")
        source = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "MaskPainterMath.cpp"
        ).read_text(encoding="utf-8")
        native = (
            WORKSPACE / "tests" / "native" / "clip_mask_painter_tests.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            "MakeOrbitCamera",
            "PointSegmentDistance2D",
            "PickBrushTriangles",
            "a_depthTolerance",
        ):
            self.assertIn(required, header)
        for required in (
            "focusDepth",
            "PointInTriangle2D",
            "PointSegmentDistance2D",
            "a_depthTolerance",
        ):
            self.assertIn(required, source)
        self.assertIn("TestOrbitProjectionAndBrushPick", native)

    def test_runtime_evaluation_is_manual_only_and_hint_calculation_is_explicit(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.h"
        ).read_text(encoding="utf-8")
        evaluate = runtime[
            runtime.index("void EvaluateMain(") : runtime.index(
                "bool ApplyPlan("
            )
        ]
        self.assertNotIn("PlanClipping(", evaluate)
        self.assertIn("if (fitRequested)", evaluate)
        build = runtime[
            runtime.index("void BuildMaskPainterSession(") : runtime.index(
                "void SaveMaskPainterSession("
            )
        ]
        self.assertNotIn("PlanClipping(", build)
        self.assertIn("RequestMaskPainterHint(", header)
        self.assertIn("GetMaskPainterHintResult(", header)
        self.assertIn("SetMorphPreviewActive(", header)
        for required in (
            "morph_deferred",
            "manual_reapply_ms",
            "RequestMaskPainterHint",
            "BuildMaskPainterHint",
        ):
            self.assertIn(required, runtime)
        self.assertIn("RequestMaskPainter(", header)
        self.assertIn("GetMaskPainterResult(", header)

    def test_hint_worker_is_read_only_and_coalesces_requests(self) -> None:
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.h"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        self.assertIn("MaskPainterHintResult", header)
        self.assertIn("suggestedHidden", header)
        for required in (
            "hintThread",
            "hintCv",
            "hintStop",
            "painterHintRequest",
            "painterHintCompleted",
            "the mesh painter session is no longer current",
        ):
            self.assertIn(required, runtime)

    def test_live_canvas_geometry_refresh_reuses_session_and_preserves_drafts(self) -> None:
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.h"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn("RequestMaskPainterGeometryRefresh", header)
        for required in (
            "RefreshMaskPainterGeometryMain",
            "painterGeometryRefreshQueued",
            "CaptureAllStockingGeometries(",
            "part.vertices = found->vertices;",
            "painterSession.get() == current.get()",
        ):
            self.assertIn(required, runtime)
        refresh_block = runtime[
            runtime.index("void RefreshMaskPainterGeometryMain"):
            runtime.index("void SaveMaskPainterSession")
        ]
        self.assertNotIn("part.triangles =", refresh_block)
        self.assertNotIn("draft.hidden", refresh_block)
        for required in (
            "RequestMaskPainterGeometryRefresh(",
            "latestGeometry.session.get() != g_painter.session.get()",
            "g_painter.session = latestGeometry.session;",
        ):
            self.assertIn(required, menu)


if __name__ == "__main__":
    unittest.main()
