from __future__ import annotations

import json
import re
import unittest
from pathlib import Path


WORKSPACE = Path(__file__).resolve().parents[1]


def call_arguments(source: str, callee: str) -> list[list[str]]:
    calls = []
    index = 0
    while True:
        start = source.find(callee + "(", index)
        if start < 0:
            break
        pos = start + len(callee) + 1
        depth = 1
        args = []
        current = []
        quote = ""
        while pos < len(source):
            char = source[pos]
            if quote:
                current.append(char)
                if char == "\\":
                    pos += 1
                    if pos < len(source):
                        current.append(source[pos])
                elif char == quote:
                    quote = ""
            elif char in "\"'":
                quote = char
                current.append(char)
            elif char == "(":
                depth += 1
                current.append(char)
            elif char == ")":
                depth -= 1
                if depth == 0:
                    args.append("".join(current).strip())
                    break
                current.append(char)
            elif char == "," and depth == 1:
                args.append("".join(current).strip())
                current = []
            else:
                current.append(char)
            pos += 1
        calls.append(args)
        index = pos + 1
    return calls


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
            "CaptureFootGeometryFromPointer",
            "CaptureFootWeights",
            "CapturePlayerReferenceFeet",
            "ShapeFit::PlanReferenceShapeTransfer",
            "stocking.footWeights",
            "stocking.toeWeights",
            "part.flatVertices",
            "BuildFootReferenceSlice(",
            "FootReferenceMatches(",
            "flatFootReferenceCache",
            "LoadPackagedFlatFootReferences(",
            "foot-reference-cache.json",
            "packaged flat foot references loaded",
            "VertexCodec::EncodeAndVerifyPositions",
            "EncodeAndVerifyShadingAttributes",
            "VertexCodec::DecodePositions",
            "unsafe_or_shared_vertex_buffer",
            "vertex_position_encode_verify_failed",
            "shape_fit_shading_attribute_encode_failed",
            "vertex_upload_failed",
            "PartitionsMatch",
            "shapeFit.exchange",
            "fit_shapes={}",
            "fit_bound={}",
            "fit_source={}",
            "fit_clearance_fixes={}",
            "fit_max_push={:.3f}",
            "fit_max_pull={:.3f}",
            "constraint_basis='{}' result_source='{}' route={}",
        ):
            self.assertIn(required, runtime)
        self.assertEqual(
            runtime.count("ShapeFit::PlanBoundShapeFit("),
            1,
        )
        self.assertNotIn("clip_skin_partition", runtime)
        self.assertNotIn("shape_fit_partition", runtime)

    def test_feet_capture_is_material_independent_multi_partition_and_weighted(
        self,
    ) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        start = runtime.index("bool CaptureFootGeometryFromPointer(")
        end = runtime.index("bool CaptureTargetFeetGeometries(", start)
        capture = runtime[start:end]
        for required in (
            "partitions->numPartitions",
            "for (std::uint32_t partitionIndex = 0;",
            "CaptureFootWeights(",
            "feet_indexed_strips_not_supported",
            "partitionCount",
        ):
            self.assertIn(required, capture)
        self.assertNotIn("IsOpaqueLightingShape", capture)
        self.assertNotIn("skin_tint_surface", capture)
        selection_start = end
        selection_end = runtime.index(
            "std::vector<Vec3> BuildSmoothNormals(",
            selection_start,
        )
        selection = runtime[selection_start:selection_end]
        for required in (
            "feet_ambiguous_variants",
            "candidate.bilateral",
            "negative",
            "positive",
            "combined.footWeights",
            "combined.toeWeights",
        ):
            self.assertIn(required, selection)

    def test_manual_mask_and_independent_shape_fit_rebuild_from_pristine_mesh(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        start = runtime.index("void EvaluateMain(")
        end = runtime.index("bool ApplyPlan(", start)
        block = runtime[start:end]
        for required in (
            "const bool clippingRequested = settings.clippingExperiment;",
            "ComposeManualClipMasks(",
            "MaskScope::appearance",
            "MaskScope::shoe",
            "ResolveMaskLayer(",
            "EnsureMaskStoreLoaded()",
            "const bool fitRequested =",
            "settings.shapeFitExperiment &&",
            "this->shapeFit.load() &&",
            "shapeFitStrength > 0",
            "visibleVertices",
            "RestoreAppliedDetailed(\"recompute\")",
            "currentShapeInputTrust",
            "LookupShapeFitContext(",
            "ResolveShapeFitJob(",
            "BuildShapeFitJob(",
            "ValidateShapeFitWorkerResult(",
            "InvalidateShapeFit()",
        ):
            self.assertIn(required, block)
        self.assertNotIn('if (!RestoreApplied("recompute"))', block)
        evaluate = runtime[
            runtime.index("void EvaluateMain("):
            runtime.index("bool ApplyPlan(", runtime.index("void EvaluateMain("))
        ]
        self.assertNotIn("ShapeFit::PlanBoundShapeFit(", evaluate)
        self.assertNotIn("ApplyLocalShapeFitClearance(", evaluate)
        self.assertNotIn("constexpr std::array<float, 5> kFitScales", evaluate)
        job_builder = runtime[
            runtime.index("ShapeFitJob BuildShapeFitJob("):
            runtime.index("static ShapeFitWorkerResult RunShapeFitJob(")
        ]
        self.assertIn("stocking.footWeights", job_builder)
        self.assertIn("stocking.toeWeights", job_builder)
        self.assertIn("HasUsableWeightVectors(", job_builder)
        self.assertNotIn("PlanClipping(", block)
        self.assertNotIn("AdoptedRestore::replaced", runtime)
        self.assertIn(
            "eligible shapes will continue independently",
            block,
            "an unverified replacement must be isolated per Shape",
        )

    def test_shape_fit_worker_is_pure_coalesced_and_generation_checked(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        worker = runtime[
            runtime.index("static ShapeFitWorkerResult RunShapeFitJob("):
            runtime.index("void InvalidateShapeFit()")
        ]
        for required in (
            "ShapeFit::PlanReferenceShapeTransfer(",
            "part.flatVertices",
            "part.footWeights",
            "part.toeWeights",
            "a_job.targetFeet",
            "result.planMs",
            "reference_foot_topology_mismatch",
            "ShapeFit::PlanBoundShapeFit(",
            "partResult.topologyFallback = true",
        ):
            self.assertIn(required, worker)
        self.assertLess(
            worker.index("ShapeFit::PlanReferenceShapeTransfer("),
            worker.index("reference_foot_topology_mismatch"),
        )
        self.assertLess(
            worker.index("reference_foot_topology_mismatch"),
            worker.index("ShapeFit::PlanBoundShapeFit("),
        )
        for forbidden in (
            "RE::",
            "NiPointer",
            "BSGeometry",
            "NiNode",
            "Renderer",
            "Manager::GetSingleton",
            "PlanReferenceShapeTransfer(\n\t\t\t\t\t\tstocking,",  # only job copies reach worker
        ):
            self.assertNotIn(forbidden, worker)
        job_types = runtime[
            runtime.index("struct ShapeFitJobPart"):
            runtime.index(
                "[[nodiscard]] static bool HasUsableWeightVectors(",
                runtime.index("struct ShapeFitJobPart"),
            )
        ]
        for forbidden in (
            "RE::",
            "NiPointer",
            "BSGeometry",
            "NiNode",
            "Renderer",
            "Manager::GetSingleton",
        ):
            self.assertNotIn(forbidden, job_types)

        coalescing = runtime[
            runtime.index("ShapeFitJobLookup ResolveShapeFitJob"):
            runtime.index("void ShapeFitLoop()")
        ]
        for required in (
            "shapeFitRequestedContext ==",
            "a_job.contextKey",
            "shapeFitRequestGeneration",
            "shapeFitReady",
            "shapeFitJob = std::move(a_job)",
            "shapeFitCv.notify_one()",
        ):
            self.assertIn(required, coalescing)

        loop = runtime[
            runtime.index("void ShapeFitLoop()"):
            runtime.index("~Impl()", runtime.index("void ShapeFitLoop()"))
        ]
        for required in (
            "shapeFitCv.wait(",
            "shapeFitStop ||",
            "shapeFitJob.has_value()",
            "shapeFitRequestGeneration ==",
            "job.generation",
            "shapeFitRequestedContext ==",
            "shapeFitReady =",
            "Runtime::GetSingleton().RequestEvaluation(",
            '"shape_fit_worker_ready"',
            "cancelled generation={} reason=superseded",
        ):
            self.assertIn(required, loop)

        evaluate = runtime[
            runtime.index("void EvaluateMain("):
            runtime.index("bool ApplyPlan(", runtime.index("void EvaluateMain("))
        ]
        preview = evaluate.index(
            'SetStatus("deferred: morph preview active");'
        )
        lookup = evaluate.index("LookupShapeFitContext(")
        self.assertLess(preview, lookup)
        fit_condition = (
            "if (fitRequested &&\n"
            "\t\t\t    hasTargetFeet &&\n"
            "\t\t\t    sourceFeet->available &&\n"
            "\t\t\t    hasFlatReference)"
        )
        self.assertIn(fit_condition, evaluate)
        self.assertIn(
            "fitMissingTargetWeights = true;",
            evaluate[evaluate.index(fit_condition):],
        )
        self.assertIn(
            "InvalidateShapeFit();",
            evaluate[evaluate.index(fit_condition):],
        )
        self.assertNotIn(
            "fitApplied ? &combinedNormals : nullptr",
            evaluate,
            "shape fitting must preserve original normal/tangent attributes",
        )
        self.assertIn("config.minimumNormalDot = 0.0F;", runtime)
        self.assertIn("config.maximumEdgeStretch = 4.0F;", runtime)

    def test_height_preview_does_not_request_shape_fit_runtime_evaluation(self) -> None:
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.h"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn("ResetShapeFitSession()", header)
        self.assertIn("RequestShapeFitCalibration", header)
        self.assertNotIn("BeginManualShapeFitTakeover(", header)
        self.assertNotIn("manualOverride", header)
        for forbidden in (
            "BeginManualShapeFitTakeover(",
            "ShapeFitSessionMode::manual",
            "manualOverride",
            "fitManualOverride",
        ):
            self.assertNotIn(forbidden, runtime)
        self.assertIn("explicitShapeFitCalibration", runtime)
        self.assertNotIn("cacheFirstShapeFit", runtime)
        self.assertIn("shapeFitCalibrationRequested", runtime)
        self.assertIn("shapeFitCalibrationRequested.load()", runtime)
        self.assertIn("RequestShapeFitCalibration(", runtime)
        self.assertIn(
            "shapeFitCalibrationRequested.store(false);",
            runtime,
        )
        self.assertIn(
            "shapeFitCalibrationRequested.store(true);",
            runtime,
        )
        self.assertIn("CompleteShapeFitSession(fitSessionKey)", runtime)
        self.assertNotIn("completedSessionNeedsNewContext", runtime)

        preview = source[
            source.index("void Manager::PreviewChannel("):
            source.index("void Manager::PreviewDefaultChannels()")
        ]
        self.assertNotIn("BeginManualShapeFitTakeover(", preview)
        self.assertIn(
            'RequestApply("reason.live_preview", false);',
            preview,
        )
        restore = source[
            source.index("void Manager::PreviewDefaultChannels()"):
            source.index("void Manager::CancelPreview()")
        ]
        self.assertIn(
            'RequestApply("reason.restore_default_preview", false);',
            restore,
        )
        cancel = source[
            source.index("void Manager::CancelPreview()"):
            source.index("void Manager::RegisterCurrent()")
        ]
        self.assertNotIn("ResetShapeFitSession();", cancel)
        self.assertIn(
            "reason.cancel_preview",
            cancel,
        )
        self.assertIn(
            "MorphWritePolicy::Intent::kNormal,\n"
            "                        false);",
            cancel,
        )
        self.assertIn("SetMorphPreviewActive(false);", cancel)
        self.assertIn(
            "activity.preview_cancel_failed",
            cancel,
            "preview cancellation must report rollback failure",
        )
        channels = source[
            source.index("auto Manager::ApplyChannels("):
            source.index("auto Manager::ResolvePathChanged(", source.index("auto Manager::ApplyChannels("))
        ]
        self.assertIn("if (a_requestRuntimeEvaluation)", channels)
        self.assertIn("RequestEvaluation(", channels)
        self.assertIn("morph_update", channels)
        self.assertIn(
            "const bool requestRuntimeAfterMorph =\n"
            "                    a_requestRuntimeEvaluation ||\n"
            "                    a_reapplySavedShapeFitAfterMorph;",
            channels,
        )
        self.assertIn(
            "if (!skee.QueueModelUpdate(\n"
            "                        a_player,\n"
            "                        true,\n"
            "                        requestRuntimeAfterMorph,\n"
            "                        0,\n"
            "                        a_reapplySavedShapeFitAfterMorph))",
            channels,
        )
        self.assertIn(
            "} else if (!a_reapplySavedShapeFitAfterMorph) {",
            channels,
            "ordinary height-only previews must keep suppressing Runtime evaluation",
        )
        skee = (
            WORKSPACE / "src" / "SKEEIntegration.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            "a_requestRuntimeAfterMorph",
            'RequestEvaluation("morph_update_complete")',
        ):
            self.assertIn(required, skee)
        evaluate = source.index("void Manager::EvaluatePlayer(")
        self.assertIn(
            "!a_suppressRuntimeEvaluation",
            source[
                evaluate:
                source.index("snapshot.rows = BuildRows", evaluate)
            ],
        )
        self.assertIn(
            "autoCalibrationBaselineActive",
            source[
                evaluate:
                source.index("snapshot.rows = BuildRows", evaluate)
            ],
        )
        self.assertIn(
            "keeping the temporary zero-height snapshot",
            source[
                evaluate:
                source.index("snapshot.rows = BuildRows", evaluate)
            ],
        )
        self.assertIn(
            "shapeFitTuning.strength,\n"
            "        false);",
            source[
                evaluate:
                source.index("snapshot.rows = BuildRows", evaluate)
            ],
        )
        self.assertIn(
            'RequestApply("reason.apply_after_save", true);',
            source,
        )
        calibrate = source[
            source.index("void Manager::AutoCalibrateCurrent()"):
            source.index("auto Manager::SaveCurrent(", source.index("void Manager::AutoCalibrateCurrent()"))
        ]
        for required in (
            "PendingCalibrationHeight pending;",
            "pending.channels",
            "pending.heelElevation",
            "m_pendingCalibrationHeight =",
            "m_overrides.erase(*scopedKey);",
            "ClearPreviewStateLocked();",
            "m_snapshot.previewStateStale = false;",
            "m_snapshot.currentNoheel = 0.0F;",
            "transactionId =",
            "clearedChannels",
            "ApplyChannels(",
            "SetFootReferenceState(",
            'RefreshCurrentStockingMesh(\n'
            '                "auto_calibrate_clean_base",\n'
            '                Clipping::StockingMeshBaseCommitMode::deferred,\n'
            '                autoCalibrationTransaction)',
            "skee.QueueModelUpdate(",
            "autoCalibrationTransaction",
        ):
            self.assertIn(required, calibrate)
        self.assertLess(
            calibrate.index("SetFootReferenceState("),
            calibrate.index("skee.QueueModelUpdate("),
        )
        self.assertNotIn("ClearPreviewLocked();", calibrate)
        for removed in (
            "SaveOverridesLocked();",
            'RequestApply("reason.auto_calibrate_requested", true);',
        ):
            self.assertNotIn(
                removed,
                calibrate,
                "auto calibration must clean runtime geometry without deleting saved height on disk",
            )
        self.assertNotIn(
            'runtime.RequestShapeFitCalibration(\n'
            '            "auto_calibrate_requested",\n'
            '            autoCalibrationTransaction);',
            calibrate,
        )
        self.assertNotIn("auto_calibrate no-op", calibrate)

        close_painter = runtime[
            runtime.index("void Runtime::CloseMaskPainter()"):
            runtime.index("void Runtime::SetMorphPreviewActive(", runtime.index("void Runtime::CloseMaskPainter()"))
        ]
        self.assertNotIn("RequestEvaluation", close_painter)
        preview_state = runtime[
            runtime.index("void Runtime::SetMorphPreviewActive("):
            runtime.index("void Runtime::ResetShapeFitSession()", runtime.index("void Runtime::SetMorphPreviewActive("))
        ]
        self.assertIn("morphPreviewDeferredRuntime", preview_state)
        self.assertIn("RequestEvaluation(", preview_state)
        self.assertIn("morph_preview_deferred_runtime", preview_state)
        self.assertNotIn("morph_preview_end", preview_state)

        menu_event = menu[
            menu.index("void __stdcall OnMenuEvent"):
            menu.index("namespace CosAdaptive::Menu", menu.index("void __stdcall OnMenuEvent"))
        ]
        self.assertNotIn("reason.menu_open", menu_event)
        self.assertIn("CancelPreview();", menu_event)

        mask_capture = runtime[
            runtime.index("void BuildMaskPainterSession("):
            runtime.index("void SaveMaskPainterSession(", runtime.index("void BuildMaskPainterSession("))
        ]
        self.assertNotIn('RestoreApplied("mask_painter_capture")', mask_capture)
        self.assertIn("partitionOverrides", mask_capture)
        self.assertIn("activeStockings", mask_capture)
        self.assertIn("activeUsesBaseTopology", mask_capture)
        self.assertIn("canvas follows runtime base topology", mask_capture)
        self.assertIn(
            "CollapseMappedChildRangesToParents(",
            mask_capture,
        )
        self.assertIn(
            "activeTopologyCompatible",
            mask_capture,
        )
        self.assertIn("live[0] == live[1]", mask_capture)
        self.assertIn("live ==", mask_capture)
        self.assertIn(
            "active->vertices.begin()",
            mask_capture,
        )
        self.assertIn("a_partitionOverrides", runtime)

    def test_equip_runtime_ignores_unrelated_items(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        sink = runtime[
            runtime.index("class EventSink"):
            runtime.index("struct Runtime::Impl")
        ]
        self.assertIn("a_event->baseObject", sink)
        self.assertIn(
            "RE::TESForm::LookupByID<",
            sink,
        )
        self.assertIn("RE::TESObjectARMO", sink)
        self.assertIn(
            "RE::BGSBipedObjectForm::",
            sink,
        )
        self.assertIn("BipedObjectSlot::kFeet", sink)
        self.assertIn("BipedObjectSlot::kCalves", sink)

    def test_player_node_update_preserves_intact_applied_fit(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        guard = runtime[
            runtime.index("ShouldPreserveAppliedShapeFitOnRefresh() const"):
            runtime.index("void EvaluateMain(")
        ]
        for required in (
            "if (active.empty())",
            "player->GetBiped(false)",
            "FindCurrentStockingObject(*biped, snapshot)",
            "FindGeometry(",
            "skinInstance.get() !=",
            "skinPartition.get() !=",
            "entry.ours.get()",
        ):
            self.assertIn(required, guard)
        for required in (
            "if (player == nullptr)\n\t\t\t{\n\t\t\t\treturn false;",
            "if (!biped)\n\t\t\t{\n\t\t\t\treturn false;",
            "if (current == nullptr)\n\t\t\t\t{\n\t\t\t\t\treturn false;",
        ):
            self.assertIn(
                required,
                guard,
                "missing player, Biped, stocking, or Shape must never be treated as intact",
            )
        self.assertEqual(guard.count("return true;"), 1)

        evaluate = runtime[
            runtime.index("void EvaluateMain("):
            runtime.index("TrySubdividePartition(", runtime.index("void EvaluateMain("))
        ]
        guard_call = (
            'if ((a_reason == "player_node_update" ||\n'
            '\t\t\t     a_reason == "player_scene_change_final" ||\n'
            '\t\t\t     a_reason == "player_scene_verify" ||\n'
            '\t\t\t     a_reason == "player_model_ready") &&\n'
            "\t\t\t    ShouldPreserveAppliedShapeFitOnRefresh())"
        )
        self.assertIn(guard_call, evaluate)
        self.assertIn(
            "{} kept intact applied fit shapes={}",
            evaluate,
        )
        model_guard = evaluate[
            evaluate.index("const bool modelRefreshReason ="):
            evaluate.index("ShouldPreserveAppliedShapeFitOnRefresh())")
        ]
        for required in (
            'a_reason == "player_node_update"',
            'a_reason == "post_load_final"',
            'a_reason == "player_scene_change_final"',
            'a_reason == "player_scene_verify"',
            'a_reason == "player_model_ready"',
            "player == nullptr || biped == nullptr ||",
            "(expectsStocking && !stockingReady)",
            "deferred reason=model_not_ready",
            'ArmPostLoadRecoveryIfIdle(\n\t\t\t\t\t\t\t"player_model_ready")',
        ):
            self.assertIn(required, model_guard)
        self.assertNotIn("RestoreApplied", model_guard)
        self.assertNotIn("RestoreAppliedDetailed", model_guard)
        self.assertNotIn("ResolveShapeFitJob", model_guard)
        self.assertNotIn("shapeFitCalibrationRequested.store(true", model_guard)
        self.assertLess(
            evaluate.index("ArmPostLoadRecoveryIfIdle("),
            evaluate.index("ShouldPreserveAppliedShapeFitOnRefresh()"),
            "an unready model must be deferred before the intact-fit guard or restore",
        )
        self.assertLess(
            evaluate.index("ShouldPreserveAppliedShapeFitOnRefresh()"),
            evaluate.index("RestoreAppliedDetailed("),
            "an intact applied fit must be preserved before the recompute restore",
        )

    def test_scene_changes_trigger_deferred_player_fit_recovery(self) -> None:
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.h"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        self.assertIn("void RequestSceneChangeRecovery();", header)
        self.assertIn("void Runtime::RequestSceneChangeRecovery()", runtime)
        self.assertIn('RequestEvaluation("player_scene_change")', runtime)
        sink = runtime[
            runtime.index("class EventSink"):
            runtime.index("struct Runtime::Impl")
        ]
        for required in (
            "RE::BSTEventSink<RE::TESCellFullyLoadedEvent>",
            "RE::BSTEventSink<RE::TESFastTravelEndEvent>",
            "holder->AddEventSink<RE::TESCellFullyLoadedEvent>(this)",
            "holder->AddEventSink<RE::TESFastTravelEndEvent>(this)",
            "RequestSceneChangeRecovery();",
        ):
            self.assertIn(required, sink)
        for required in (
            'a_reason == "player_scene_change"',
            'ArmPostLoadRecovery("player_scene_change_final")',
            "scene-change fit deferred reason=await_loaded_pose",
            "postLoadRecoveryFinalReason",
            "RequestEvaluation(finalReason)",
            '"player_scene_change_final"',
        ):
            self.assertIn(required, runtime)
        evaluate = runtime[
            runtime.index("void EvaluateMain("):
            runtime.index("TrySubdividePartition(", runtime.index("void EvaluateMain("))
        ]
        self.assertLess(
            evaluate.index('a_reason == "player_scene_change"'),
            evaluate.index("ArmPostLoadRecovery(\"player_scene_change_final\")"),
            "the scene switch must be deferred until the new geometry is ready",
        )

    def test_player_node_updates_reapply_cache_without_auto_calculation(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        sink = runtime[
            runtime.index("class EventSink"):
            runtime.index("struct Runtime::Impl")
        ]
        for required in (
            "RE::BSTEventSink<SKSE::NiNodeUpdateEvent>",
            "SKSE::GetNiNodeUpdateEventSource()",
            "source->AddEventSink<SKSE::NiNodeUpdateEvent>",
            "a_event->reference->IsPlayerRef()",
            'RequestEvaluation(\n\t\t\t\t\t\t"player_node_update")',
        ):
            self.assertIn(required, sink)

        evaluate = runtime[
            runtime.index("void EvaluateMain("):
            runtime.index("TrySubdividePartition(", runtime.index("void EvaluateMain("))
        ]
        for required in (
            "explicitShapeFitCalibration",
            'a_reason == "player_node_update"',
            "player node update kept unverified replacement shapes",
            "!lookup.contextMatched &&",
            "fitWorkerResult == nullptr",
            "BuildPersistedShapeFitResult(",
            "persisted result cache hit without reference inputs",
        ):
            self.assertIn(required, evaluate)
        self.assertNotIn("accepted refreshed player node input", evaluate)
        self.assertLess(
            evaluate.index("BuildPersistedShapeFitResult("),
            evaluate.index("ResolveShapeFitJob("),
            "a node refresh must reuse the compatible displacement cache before calculation",
        )
        calibration_gate = evaluate[
            evaluate.index(
                "if (!lookup.contextMatched &&",
                evaluate.index("BuildPersistedShapeFitResult("),
            ):
            evaluate.index("ResolveShapeFitJob(")
        ]
        self.assertIn("explicitShapeFitCalibration", calibration_gate)
        self.assertNotIn("cacheFirstShapeFit", evaluate)
        self.assertNotIn('a_reason == "equip"', calibration_gate)
        self.assertNotIn('a_reason == "player_node_update"', calibration_gate)

        restore = runtime[
            runtime.index("RestoreAppliedDetailed("):
            runtime.index(
                "void RequestPainterRefreshAfterApply(",
                runtime.index("RestoreAppliedDetailed("),
            )
        ]
        self.assertNotIn("AdoptedRestore", restore)
        self.assertIn(
            "pristinePartitions[entry.geometry.get()] =",
            restore,
        )
        self.assertIn("currentPointer.reset(current);", restore)
        self.assertIn("Retire(entry.ours);", restore)
        self.assertIn("replacedUnverified", restore)

    def test_equip_settles_pending_morphs_before_new_evaluation(self) -> None:
        source = (
            WORKSPACE / "src" / "CosAdaptive.cpp"
        ).read_text(encoding="utf-8")
        equip = source[
            source.index("void Manager::OnEquip("):
            source.index("auto Manager::ApplyChannels(")
        ]
        self.assertIn(
            "RollbackPendingCalibrationBeforeMeshRefresh()",
            equip,
        )
        self.assertNotIn(
            "DiscardPendingCalibrationHeightLocked();",
            equip,
            "equipment changes must not discard a Pending before Morph settlement",
        )
        self.assertIn("MarkPreviewSnapshotStaleLocked();", equip)
        self.assertIn("RequestApply(", equip)

        rollback = source[
            source.index(
                "auto Manager::RollbackPendingCalibrationBeforeMeshRefresh()"
            ):
            source.index(
                "void Manager::MarkPreviewSnapshotStaleLocked()",
                source.index(
                    "auto Manager::RollbackPendingCalibrationBeforeMeshRefresh()"
                ),
            )
        ]
        for required in (
            "PendingMatchesTransaction(",
            "DecideChannelRestore(",
            "m_appliedChannelOwner",
            "temporaryAppliedChannels",
            "appliedChannelOwnerToken",
            "CanRestoreMissingEntry(",
            "CanRestoreOwnedValue(",
        ):
            self.assertIn(required, rollback)
        self.assertLess(
            rollback.index("DecideChannelRestore("),
            rollback.index("m_pendingCalibrationHeight.reset()"),
            "actual per-channel ownership must be settled before Pending is cleared",
        )

    def test_persisted_shape_fit_results_are_reused_safely_per_shoe(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            'kShapeFitResultCacheFile =',
            '"shape-fit-results.json"',
            '"shapeFitResults"',
            '"schemaVersion", 4',
            "schemaVersion != 3",
            "schemaVersion == 3 ?",
            "LoadShapeFitResultCache",
            "SaveShapeFitResultCache",
            "WriteTextAtomic",
            "JsonSupport::LoadFileWithBackup",
            "BuildPersistedShapeFitResult",
            "BuildShapeFitContextKey(",
            "a_includeCurrentStockingVertices",
            "a_includeShoeVertices",
            "shapeFitContextKey",
            "legacyShapeFitPersistentKey",
            "productionContextKey",
            "inputVertexFingerprint",
            "flatReferenceFingerprint",
            "outputVertexFingerprint",
            "HasCurrentProductionIdentity(",
            "part.inputProof;",
            "shapeFitStrength,\n"
            "\t\t\t\t\t\t\tfalse,\n"
            "\t\t\t\t\t\t\ttrue);",
            "ShapeFit::ValidateOutput(",
            "persisted_shape_fit_result",
            "PersistShapeFitResult(",
            "shapeFitResultCache",
            "kShapeFitResultAlgorithmVersion",
            "kLegacyShapeFitResultAlgorithmVersion",
            "IsSupportedCacheAlgorithm(",
            "legacyRecord",
            '"algorithmVersion",',
            'partJson["finalVertices"] =',
            'partJson["vertexDisplacements"] =',
            '"movedVertices",',
            '"topologyFallback",',
            '"sparseFinalVertices",',
            '"sparseFinalVerticesFingerprint",',
            "sparseDisplacements",
            "vertexDisplacements",
            "FingerprintSparseFinalVertices(",
            "parsedSparseFinalFingerprint",
            "persistedSparseFinalVertices",
            "retained validated persisted result",
            "StoreShapeFitResult",
            "result persisted automatically",
        ):
            self.assertIn(required, runtime)
        self.assertIn(
            "\t\t\t\t!snapshot.shoeKey.empty();",
            runtime,
            "barefoot must never request automatic foot-shape fitting",
        )
        persisted = runtime[
            runtime.index("BuildPersistedShapeFitResult("):
            runtime.index("PersistShapeFitResult(", runtime.index("BuildPersistedShapeFitResult("))
        ]
        self.assertIn("cached.strength != a_strength", persisted)
        self.assertIn("a_legacyPersistentKey", persisted)
        self.assertIn("legacy->second.cacheFormatVersion == 3", persisted)
        self.assertIn("cachedPart->sparseDisplacements", persisted)
        self.assertIn("candidate[displacement.index]", persisted)
        self.assertIn("input.x +", persisted)
        self.assertIn("FingerprintVertices(", persisted)
        self.assertIn("revalidateGeometry", persisted)
        self.assertIn("std::ranges::any_of(", persisted)
        self.assertIn("seen[final.index] != 0", persisted)
        self.assertIn("final.position", persisted)
        self.assertIn(
            "!cachedPart->sparseFinalVertices &&",
            persisted,
            "schema 3 absolute vertices remain readable only as a migration path",
        )
        self.assertIn("valid = false;", persisted)
        self.assertNotIn("matchedStableIdentity", persisted)
        self.assertNotIn("persisted result matched by stable equipment identity", persisted)
        self.assertIn("index <= previousIndex", runtime)
        self.assertNotIn(
            "config.maxPush *\n\t\t\t\t\t\t\t    4.0F",
            persisted,
            "cache restore must never widen the production displacement limit",
        )
        self.assertIn("ShapeFit::ValidateOutput(", persisted)
        self.assertIn("cachedPart->topologyFallback", persisted)
        self.assertIn(
            "(displacementRecord ||",
            persisted,
        )
        self.assertNotIn("matchedStableIdentity", runtime)
        self.assertNotIn("cached.algorithmVersion <", persisted)
        self.assertIn(
            "ShapeFit::HasCurrentProductionIdentity(",
            persisted,
            "cache hit must prove the production algorithm while revalidating saved vertices against the current baseline",
        )
        self.assertIn('"saved"', runtime)
        saved = runtime[
            runtime.index("void PersistShapeFitResult("):
            runtime.index(
                "BuildShapeFitSessionKey(",
                runtime.index("void PersistShapeFitResult("),
            )
        ]
        self.assertIn("result.topologyFallback", saved)
        self.assertIn("record.cacheFormatVersion = 4;", saved)
        self.assertIn("part.displacements.reserve(", saved)
        self.assertIn("part.movedVertices =", saved)
        self.assertIn("part.outputVertexFingerprint =", saved)
        self.assertIn("part.inputProof = result.inputProof;", saved)
        self.assertIn("part.displacements.push_back(", saved)
        self.assertIn("part.sparseDisplacements = true;", saved)
        self.assertIn("const Vec3 movement = Subtract(", saved)
        self.assertIn(
            "if (movementSquared <= 1.0e-10F)",
            saved,
        )
        self.assertNotIn("part.finalVertices.reserve(", saved)
        self.assertNotIn("part.sparseFinalVertices = true;", saved)
        self.assertIn("StoreShapeFitResult(", saved)
        self.assertIn("result persisted automatically", saved)

    def test_shape_fit_lifecycle_proof_is_enforced_end_to_end(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        trust = (
            WORKSPACE / "src" / "UnknownShoeShapeFit" / "ShapeFitTrust.cpp"
        ).read_text(encoding="utf-8")
        native = (
            WORKSPACE / "tests" / "native" / "unknown_shoe_shape_fit_tests.cpp"
        ).read_text(encoding="utf-8")

        job_builder = runtime[
            runtime.index("ShapeFitJob BuildShapeFitJob("):
            runtime.index("static ShapeFitWorkerResult RunShapeFitJob(")
        ]
        guard = job_builder.index(
            "if (!ShapeFit::AllowsShapeFitInput("
        )
        part_creation = job_builder.index("ShapeFitJobPart part;")
        self.assertLess(
            guard,
            part_creation,
            "an untrusted Shape must not even enter the Worker job",
        )
        for required in (
            "part.inputProof =",
            "BuildShapeFitInputProof(",
            "ShapeFit::kProductionAlgorithmVersion",
            "ShapeFit::kProductionCoordinateSpace",
        ):
            self.assertIn(required, job_builder)

        worker = runtime[
            runtime.index("static ShapeFitWorkerResult RunShapeFitJob("):
            runtime.index("ValidateShapeFitWorkerResult(")
        ]
        for required in (
            "partResult.inputProof =",
            "partResult.outputVertexFingerprint =",
            "result.strength =",
            "result.algorithmVersion =",
            "result.coordinateSpace =",
        ):
            self.assertIn(required, worker)

        validation = runtime[
            runtime.index("ValidateShapeFitWorkerResult("):
            runtime.index("void InvalidateShapeFit()")
        ]
        for required in (
            "a_result->contextKey != a_contextKey",
            "ShapeFit::ValidateOutput(",
            "!normalized.topologyFallback,",
            "!normalized.persistedSparseFinalVertices);",
            "output rejected shape=",
            "validated->parts.push_back(",
        ):
            self.assertIn(required, validation)

        persisted = runtime[
            runtime.index("BuildPersistedShapeFitResult("):
            runtime.index("void PersistShapeFitResult(")
        ]
        for required in (
            "ShapeFit::HasCurrentProductionIdentity(",
            "cachedPart->sparseDisplacements",
            "candidate[displacement.index]",
            "auto recordedProof =",
            "part.inputProof;",
            "ShapeFit::FingerprintVertices(",
            "ShapeFit::ValidateOutput(",
            "!part.topologyFallback &&",
            "hasFlatForShape,",
            "revalidateGeometry,",
            "!hasFlatForShape);",
            "a_allowReplayScan",
            "persisted displacement replay unavailable",
            "persisted result rejected shape=",
        ):
            self.assertIn(required, persisted)
        self.assertNotIn("matchedStableIdentity", persisted)
        self.assertIn(
            "a_useFlatConstraintBaseline ?",
            trust,
        )
        self.assertIn(
            "a_flatVertices :",
            trust,
        )
        self.assertIn(
            "a_revalidateGeometry",
            trust,
        )
        context_key = runtime[
            runtime.index("BuildShapeFitContextKey("):
            runtime.index("BuildShapeFitInputProof(", runtime.index("BuildShapeFitContextKey("))
        ]
        self.assertGreaterEqual(
            context_key.count("if (a_includeCurrentStockingVertices)"),
            3,
            "live geometry vertices belong only to the realtime context key",
        )

        for required in (
            "shape_fit_input_source_untrusted",
            "shape_fit_result_identity_mismatch",
            "shape_fit_input_proof_mismatch",
            "shape_fit_input_non_finite",
            "shape_fit_flat_reference_non_finite",
            "shape_fit_input_triangle_out_of_range",
            "shape_fit_output_fingerprint_mismatch",
            "shape_fit_output_non_finite",
            "shape_fit_output_displacement_exceeds_limit",
            "shape_fit_output_geometry_constraints_rejected",
            "shape_fit_applied_with_residual_shoe_clearance",
            "residualShoePenetrationVertices",
        ):
            self.assertIn(required, trust)
        for behavior in (
            "TestRepeatedShapeFitHasStableFingerprints",
            "TestCachedDisplacementAppliesToMovedInput",
            "TestRestoreTrustIsPerShape",
            "TestSameTopologyDifferentVerticesMissesCache",
            "TestLegacyCacheParsesButCannotHit",
            "TestExactReferenceValidationUsesPlanConstraintBaseline",
            "TestOutputValidationRejectsUnsafeResults",
            "TestOneUntrustedShapeDoesNotRejectTrustedShape",
            "TestOutputValidationWarnsResidualShoeCoverage",
        ):
            self.assertIn(behavior, native)

    def test_shape_fit_cache_rows_are_visible_in_shoe_archive(self) -> None:
        source = (
            WORKSPACE / "src" / "CosAdaptive.cpp"
        ).read_text(encoding="utf-8")
        menu = (
            WORKSPACE / "src" / "Menu.cpp"
        ).read_text(encoding="utf-8")
        rows = source[
            source.index("auto Manager::BuildRows("):
            source.index("auto Manager::BuildProfileRows(")
        ]
        for required in (
            "GetPersistedShapeFitShoes()",
            "GetPersistedMaskShoes()",
            "shapeFitCacheRows",
            "clippingMaskRows",
            "hasShapeFitCache = true",
            "hasClippingMasks = true",
            'row.source = "玩家鞋履数据"',
            "shapeFitMovedVertices",
            "clippingMaskRecords",
        ):
            self.assertIn(required, rows)
        self.assertIn('a_manager.DeleteShoeData(row.key);', menu)
        self.assertIn('"shoes.action.delete_all"', menu)
        self.assertNotIn('"shoes.filter.shape_fit_cache"', menu)
        self.assertIn(
            'shoes.table.shape_fit_cache_fmt',
            menu,
        )
        self.assertIn('shoes.table.clipping_cache_fmt', menu)

    def test_shape_fit_results_persist_with_pending_fallback(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        source = (
            WORKSPACE / "src" / "CosAdaptive.cpp"
        ).read_text(encoding="utf-8")
        menu = (
            WORKSPACE / "src" / "Menu.cpp"
        ).read_text(encoding="utf-8")
        stage = runtime[
            runtime.index("void PersistShapeFitResult("):
            runtime.index(
                "[[nodiscard]] static std::string BuildShapeFitSessionKey",
                runtime.index("void PersistShapeFitResult("),
            )
        ]
        self.assertIn("pendingShapeFitResult =", stage)
        self.assertIn("autoCalibrationTransaction.load() == 0", stage)
        self.assertIn("StoreShapeFitResult(", stage)
        self.assertIn("result persisted automatically", stage)
        self.assertIn("manual save remains available", stage)
        self.assertNotIn("result staged for manual save", stage)
        self.assertIn("CommitPendingShapeFitResult", source)
        self.assertIn("shapeFitSavePending", source)
        self.assertIn("shapeFitSavePending", menu)
        self.assertIn("save_all_pending_apply", menu)
        self.assertIn("shapeFitRuntimeStatus", source)
        self.assertIn("pendingShapeFitMatchesRequest", source)
        self.assertIn(
            "m_pendingCalibrationHeight->channels",
            source,
        )
        self.assertIn(
            "m_pendingCalibrationHeight.reset();",
            source,
        )
        self.assertIn(
            "DiscardPendingCalibrationHeightLocked();",
            source,
        )
        self.assertIn(
            "CancelDeferredCalibrationGeometry(",
            source,
        )
        self.assertIn(
            "RollbackDeferredStockingMeshBase(",
            source,
        )
        self.assertIn(
            "m_pendingCalibrationHeight->heelElevation;",
            source,
        )
        self.assertIn("shapeFitSavePendingStrength", runtime)
        self.assertIn("shapeFitSavePendingStrength", source)
        self.assertNotIn(
            "settings.shape_fit_result_pending_save",
            menu,
            "pending status belongs inside the unified save button",
        )
        self.assertIn(
            '"reason.shape_fit_result_saved"',
            runtime,
        )
        commit = runtime[
            runtime.index("auto Runtime::CommitPendingShapeFitResult("):
            runtime.index(
                "auto Runtime::DeletePersistedShoeData(",
                runtime.index("auto Runtime::CommitPendingShapeFitResult("),
            )
        ]
        self.assertIn(
            'RequestApply(\n'
            '\t\t\t"reason.shape_fit_result_saved",\n'
            '\t\t\ttrue,\n'
            '\t\t\ttrue);',
            commit,
            "saving an already applied fit must defer Runtime reapplication until the saved height Morph completes",
        )
        committed_record = commit.index(
            "auto committedRecord ="
        )
        pending_reset = commit.index(
            "m_impl->pendingShapeFitResult.reset();",
            committed_record,
        )
        reapply_scope = commit.index(
            "reapply.profileId =",
            pending_reset,
        )
        self.assertLess(
            committed_record,
            pending_reset,
            "successful save must move the pending record before resetting it",
        )
        self.assertLess(
            pending_reset,
            reapply_scope,
            "saved Morph reapply scope must be populated after moving the pending record",
        )
        for required in (
            "std::move(committedRecord.profileId)",
            "std::move(committedRecord.stockingKey)",
            "std::move(committedRecord.shoeKey)",
            "for (const auto& part : committedRecord.parts)",
        ):
            self.assertIn(required, commit)
        self.assertNotIn(
            "record.profileId",
            commit[pending_reset:],
            "saved reapply must not read the pending record after it is destroyed",
        )
        evaluate = source[
            source.index("void Manager::EvaluatePlayer("):
            source.index("snapshot.rows = BuildRows", source.index("void Manager::EvaluatePlayer("))
        ]
        self.assertIn(
            "std::optional<MorphWritePolicy::CommitOutcome>\n"
            "        morphApplyFailure;",
            evaluate,
        )
        self.assertIn(
            "if (!a_mustUpdate && !changed)",
            source,
        )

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

    def test_barefoot_snapshot_cancels_foot_fit_and_restores_base_geometry(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        source = (
            WORKSPACE / "src" / "CosAdaptive.cpp"
        ).read_text(encoding="utf-8")
        restore_block = runtime[
            runtime.index("RestoreAppliedReport RestoreAppliedDetailed("):
            runtime.index("void RequestPainterRefreshAfterApply()")
        ]
        self.assertIn(
            "return RestoreAppliedDetailed(a_reason).AllRestored() &&\n"
            "\t\t\t       persistentShapeInputTrust.empty();",
            restore_block,
            "a replacement, retry, or abandoned Shape must never be treated as a clean base",
        )
        self.assertIn(
            "replacedUnverified",
            restore_block,
        )
        barefoot = runtime[
            runtime.index("void Runtime::OnBarefootSnapshot("):
            runtime.index(
                "void Runtime::RequestShapeFitCalibration(",
                runtime.index("void Runtime::OnBarefootSnapshot("),
            )
        ]
        for required in (
            "ClearShapeFitSession();",
            "RestoreApplied(a_reason)",
            'RequestEvaluation("barefoot_restore_retry")',
        ):
            self.assertIn(required, barefoot)
        evaluate = source[
            source.index("const auto finalSnapshot = GetSnapshot();"):
            source.index(
                "if (settings.debugLogging)",
                source.index("const auto finalSnapshot = GetSnapshot();"),
            )
        ]
        self.assertIn("shoeIdentity.normalizedKey.empty()", evaluate)
        self.assertIn("OnBarefootSnapshot(", evaluate)
        self.assertIn("barefoot_snapshot_reapply", evaluate)

    def test_preview_hint_and_wrapped_legend_are_separate_atomic_clauses(self) -> None:
        menu = (
            WORKSPACE / "src" / "Menu.cpp"
        ).read_text(encoding="utf-8")
        page = menu[
            menu.index("void DrawClipMaskPainterPage("):
            menu.index(
                "void DrawCurrentShoeClippingControls(",
                menu.index("void DrawClipMaskPainterPage("),
            )
        ]
        for required in (
            "mask_painter.legend_hint",
            "mask_painter.no_shoe_mesh_hint",
            "mask_painter.legend_effects",
            "mask_painter.legend_controls",
        ):
            self.assertIn(required, page)
        self.assertLess(
            page.index("mask_painter.legend_hint"),
            page.index("mask_painter.no_shoe_mesh_hint"),
        )
        self.assertLess(
            page.index("mask_painter.no_shoe_mesh_hint"),
            page.index("mask_painter.legend_effects"),
        )
        strings = json.loads(
            (
                WORKSPACE
                / "data"
                / "localization"
                / "zh-CN.json"
            ).read_text(encoding="utf-8")
        )["strings"]
        for key in (
            "mask_painter.legend_hint",
            "mask_painter.legend_effects",
            "mask_painter.legend_controls",
        ):
            self.assertNotIn("=", strings[key])
        self.assertIn(
            "青色：鞋子位于袜子前方的透视参考",
            strings["mask_painter.legend_effects"],
        )

    def test_external_partition_is_adopted_without_differential_restore(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        self.assertNotIn("RestoreAdoptedPartition", runtime)
        self.assertNotIn("AdoptedRestore", runtime)
        self.assertNotIn("ourPositions[vertex]", runtime)
        self.assertNotIn("currentPositions[vertex]", runtime)
        applied_start = runtime.index(
            "RestoreAppliedReport RestoreAppliedDetailed("
        )
        applied_end = runtime.index("void SetStatus", applied_start)
        applied_block = runtime[applied_start:applied_end]
        for required in (
            "currentPointer.reset(current);",
            "++report.replacedCount",
            "ShapeFit::GeometrySource::",
            "replacedUnverified",
            "Retire(entry.ours)",
            "continue;",
        ):
            self.assertIn(required, applied_block)
        self.assertIn(
            "Never derive vertices by subtracting our old",
            applied_block,
            "an external replacement must never be inverse-transformed from stale ownership state",
        )
        self.assertNotIn("restore skipped", applied_block)

    def test_static_shoe_and_target_geometry_are_cached_until_equipment_changes(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            "geometryCacheRefresh.exchange(false)",
            "cachedShoeRoot == feet.partClone.get()",
            "CapturePlayerReferenceFeet(",
            "cachedTargetRoot == feet.partClone.get()",
            "BuildFlatFootReferenceBucketKey(",
            "CachedFlatFootReference",
            "FootReferenceMatches(",
            "kMaximumWeightDifference = 0.001F",
            "flatFootReferenceCache",
            "shared flat foot reference hits=",
            "SetFootReferenceState(",
            "shoe = &cachedShoe",
            "targetFeet = &cachedTarget",
            'a_reason == "equip"',
            'a_reason == "post_load_game"',
            "m_impl->geometryCacheRefresh.store(true)",
            "reference_feet={} target_feet={} target_partitions={}",
            "capture_ms={}",
        ):
            self.assertIn(required, runtime)
        self.assertNotIn("BuildFlatStockingReferenceKey", runtime)
        self.assertNotIn("flatStockingReferenceCache", runtime)

    def test_post_load_fit_waits_once_and_is_cancelled_by_user_actions(self) -> None:
        main = (WORKSPACE / "src" / "main.cpp").read_text(encoding="utf-8")
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.h"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        self.assertIn("RequestPostLoadRecovery();", main)
        self.assertIn("void RequestPostLoadRecovery();", header)
        for required in (
            "std::chrono::milliseconds{ 1500 }",
            '"post_load_final"',
            "post-load fit deferred reason=await_loaded_pose",
            "if (apply &&",
            "autoCalibrationTransaction.load() ==",
            "void CancelPostLoadRecovery()",
            "m_impl->CancelPostLoadRecovery();",
            "postLoadRecoveryArmed = false",
        ):
            self.assertIn(required, runtime)
        self.assertNotIn(
            "AppliedPartitionsCurrent()",
            runtime,
            "v16 must not infer rendered fit health from our old partition bytes",
        )
        self.assertNotIn(
            "post-load recovery skipped reason=applied_partition_current",
            runtime,
        )
        self.assertNotIn(
            "std::chrono::milliseconds{ 500 }",
            runtime,
        )
        self.assertNotIn(
            "std::chrono::milliseconds{ 3500 }",
            runtime,
        )
        self.assertIn(
            'if (a_reason == "equip")',
            runtime[
                runtime.index("void Runtime::RequestEvaluation("):
                runtime.index("void Runtime::RestoreNow(", runtime.index("void Runtime::RequestEvaluation("))
            ],
        )

    def test_shape_fit_uses_the_shared_save_action(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        skee = (WORKSPACE / "src" / "SKEEIntegration.cpp").read_text(
            encoding="utf-8"
        )
        for required in (
            "shapeFitOnlyDraft",
            "a_manager.SaveCurrent(",
            "std::optional<int>{static_cast<int>(",
            "settings.shape_fit_save_close_help",
        ):
            self.assertIn(required, menu)
        self.assertNotIn('L("settings.shape_fit_apply")', menu)
        self.assertNotIn("a_manager.AutoFitCurrent(roundedShapeFit", menu)
        for required in (
            "void Manager::AutoFitCurrent(const int a_strength)",
            "m_settings.shapeFitExperiment = true",
            "m_settings.clippingShapeFit = true",
            "SaveShapeFitTuningLocked()",
            "runtime.SetShapeFitTuning(true, strength)",
            'runtime.RequestShapeFitCalibration("auto_fit_requested")',
            'Localization::Tr("activity.auto_fit_unavailable")',
            "std::optional<int> a_shapeFitStrength",
        ):
            self.assertIn(required, source)
        for required in (
            "void Manager::AutoCalibrateCurrent()",
            "PendingCalibrationHeight pending;",
            "m_pendingCalibrationHeight =",
            "previousAppliedChannels",
            "transactionId",
            "clearedChannels",
            "ApplyChannels(",
            "ClearPreviewStateLocked();",
            "m_snapshot.previewStateStale = false;",
            "SetFootReferenceState(",
            'RefreshCurrentStockingMesh(\n'
            '                "auto_calibrate_clean_base",\n'
            '                Clipping::StockingMeshBaseCommitMode::deferred,\n'
            '                autoCalibrationTransaction)',
            "skee.QueueModelUpdate(",
            "autoCalibrationTransaction",
            "runtime.PendingDeferredStockingMeshBaseTransaction();",
        ):
            self.assertIn(required, source)
        auto_calibrate = source[
            source.index("void Manager::AutoCalibrateCurrent()"):
            source.index(
                "auto Manager::SaveCurrent",
                source.index("void Manager::AutoCalibrateCurrent()"),
            )
        ]
        for removed in (
            "SaveOverridesLocked();",
            'RequestApply("reason.auto_calibrate_requested", true);',
        ):
            self.assertNotIn(removed, auto_calibrate)
        self.assertLess(
            auto_calibrate.index("ApplyChannels("),
            auto_calibrate.index(
                "skee.QueueModelUpdate("
            ),
        )
        self.assertIn(
            "ContinueDeferredStockingMeshBaseForAutoCalibration(",
            runtime,
        )
        continue_block = runtime[
            runtime.index(
                "ContinueDeferredStockingMeshBaseForAutoCalibration("
            ):
            runtime.index(
                "void Runtime::NotifyKnownMorphModelUpdateCompleted(",
                runtime.index(
                    "ContinueDeferredStockingMeshBaseForAutoCalibration("
                ),
            )
        ]
        self.assertLess(
            continue_block.index("ActivateDeferredStockingMeshBase("),
            continue_block.index("RequestShapeFitCalibration("),
        )
        self.assertIn(
            "ContinueDeferredStockingMeshBaseForAutoCalibration(",
            skee,
        )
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
            "##shape-fit-refresh-mesh",
            "##clipping-experiment",
            "clipping_manual_only_help",
            "shapeFitOnlyDraft",
            "settings.shape_fit_save_close_help",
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
            "config.maxBindDistance = 6.0F",
            "config.maximumEdgeStretch = 4.0F",
            "config.maxPush = 12.0F",
            "config.maxPull = 12.0F",
            "worker_plan_ms={}",
            "apply_ms={}",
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
        self.assertIn("UnknownShoeShapeFitStrength = 100", settings)
        self.assertIn("EnableFootTargetBindingFit = false", settings)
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
        morph_start = menu.index("auto DrawMorphAdjustmentSection")
        morph_block = menu[
            morph_start : menu.index("void DrawMorphSaveCloseAction", morph_start)
        ]
        self.assertIn(
            "DrawCurrentShoeClippingControls(a_manager, a_snapshot);",
            morph_block,
        )
        self.assertNotIn(
            "DrawCurrentShoeClippingControls(manager, snapshot)",
            shoes_block,
        )
        self.assertIn("DrawMorphAdjustmentSection(", shoes_block)
        settings_block = menu[settings_start:]
        self.assertLess(
            shoes_block.index("DrawMorphAdjustmentSection("),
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
            'L("settings.shape_fit_title")',
            'L("settings.shape_fit_toggle")',
            'L("settings.clipping_title")',
            "a_snapshot.shoeKey",
            "pendingShapeFitStrength",
            "settings.shape_fit_pending_save_close",
        ):
            self.assertIn(required, clipping_block)
        self.assertNotIn('L("settings.runtime_section")', clipping_block)
        self.assertNotIn("a_manager.AutoFitCurrent(", clipping_block)
        self.assertNotIn("clipping_mask_painter_open", clipping_block)
        self.assertNotIn("pendingSurfaceStrength", clipping_block)
        self.assertNotIn("a_manager.SetClippingTuning(", clipping_block)
        self.assertIn(
            "@{ Key = 'EnableUnknownShoeClipping'; Value = 'true' }",
            package,
        )
        self.assertIn(
            "@{ Key = 'EnableFootTargetBindingFit'; Value = 'false' }",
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
            "pending",
            "missingFeet",
            "missingSourceWeights",
            "missingTargetWeights",
            "ambiguousFeet",
            "calibrationRequired",
            "rejectedFlips",
            "rejectedStretch",
            "noSafeVertices",
            "skippedForPenetration",
            "ShouldCaptureFlatFootReference",
            "lastAutoCalibrationFailure",
        ):
            self.assertIn(required, runtime_header)
        for required in (
            "fitRequested =",
            "shapeFitStrength > 0",
            "ShapeFitState::disabled",
            "ShapeFitState::pending",
            "ShapeFitState::missingFeet",
            "ShapeFitState::missingSourceWeights",
            "ShapeFitState::missingTargetWeights",
            "ShapeFitState::ambiguousFeet",
            "ShapeFitState::calibrationRequired",
            "ShapeFitState::rejectedFlips",
            "ShapeFitState::rejectedStretch",
            "ShapeFitState::noSafeVertices",
            "ResolveAutoCalibration(",
            "OnAutoCalibrationResolved(",
            "ShapeFitState::applied",
            "ShapeFitState::topologyFallback",
            "ShapeFitState::reduced",
        ):
            self.assertIn(required, runtime)
        self.assertIn("ShapeFitStatus::disabled", shape)
        self.assertIn('"strength_zero"', shape)

    def test_shape_fit_tuning_v1_is_preserved_and_first_save_upgrades_v2(self) -> None:
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        load = source[
            source.index("void Manager::LoadShapeFitTuning()"):
            source.index("void Manager::LoadBarefootAngle()")
        ]
        save = source[
            source.index("auto Manager::SaveShapeFitTuningLocked()"):
            source.index("auto Manager::SaveBarefootAngleLocked()")
        ]
        for required in (
            'JsonInt(root, "schemaVersion", 1)',
            "schemaVersion < 1 || schemaVersion > 2",
            'root.find("shoes")',
            '"strength",',
            "strength > 0",
            "m_shapeFitTuning[key] = tuning",
        ):
            self.assertIn(required, load)
        self.assertNotIn('fs::remove(path', load)
        for required in (
            '{ "schemaVersion", 2 }',
            '{ "algorithm", "exact_reference_shape_transfer_v2" }',
            "m_shapeFitTuning",
            "WriteTextAtomic(",
            "ConfigPath(kShapeFitTuningFile)",
            "true);",
        ):
            self.assertIn(required, save)
        native = (
            WORKSPACE / "tests" / "native" / "unknown_shoe_shape_fit_tests.cpp"
        ).read_text(encoding="utf-8")
        self.assertIn(
            "TestLocalStretchFallbackPreservesOtherMotion",
            native,
        )
        self.assertIn(
            "TestPartialFootWeightRemainsUsefulAndBounded",
            native,
        )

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
            "MaskScope",
            "profileId",
            "stockingKey",
            "shoeKey",
            "shapeName",
            "topology",
            "keepVisible",
            "TopologySignature",
            "MergeManualClipMask",
            "ComposeManualClipMasks",
        ):
            self.assertIn(required, header)
        for required in (
            '"schemaVersion", 4',
            "legacyShoeRecords",
            "appearanceRecords",
            "MaskScopeName",
            '"scope"',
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
            "ComposeManualClipMasks(",
            "manual_hidden={}",
            "manual_kept={}",
            "appearance_hidden={}",
            "shoe_hidden={}",
            "manual_stale={}",
            "SaveMaskPainterSession",
            "clipping-masks.json",
            "CloseMaskPainter",
        ):
            self.assertIn(required, runtime)
        self.assertIn("TestManualMaskMergeAndTopologyMismatch", native)
        self.assertIn(
            "TestLayeredManualCompositionKeepsAppearanceAuthority",
            native,
        )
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
        ):
            self.assertIn(required, runtime)
        self.assertNotIn(
            "if (entry.subdivided)",
            runtime,
            "external replacement handling must not special-case old subdivision ownership",
        )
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
            "worker_plan_ms={}",
            "apply_ms={}",
            "cache_hit={}",
            "cancelled=0",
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
        skee = (
            WORKSPACE / "src" / "SKEEIntegration.cpp"
        ).read_text(encoding="utf-8")
        self.assertIn("RequestMaskPainterGeometryRefresh", header)
        self.assertIn("RefreshMaskPainterAfterMorphUpdate", header)
        self.assertNotIn("PrepareManualHeightOverlay", header)
        self.assertNotIn("FinishManualHeightOverlay", header)
        for required in (
            "RefreshMaskPainterGeometryMain",
            "painterGeometryRefreshQueued",
            "std::atomic<std::uint64_t>",
            "painterGeometryRefreshPendingRequest{ 0 }",
            "const auto laterRequest",
            "CaptureAllStockingGeometries(",
            "part.vertices = found->vertices;",
            "runtimeTopology",
            "refinedRuntimeTopology",
            "baseProjectionFromRefinedRuntime",
            "part.vertices.assign(",
            "part.normals = BuildSmoothNormals(",
            "painterSession.get() == current.get()",
            "RefreshMaskPainterAfterMorphUpdate",
            "RequestPainterRefreshAfterApply();",
            "canvas geometry refreshed",
        ):
            self.assertIn(required, runtime)
        refresh_request = runtime[
            runtime.index("void Runtime::RequestMaskPainterGeometryRefresh"):
            runtime.index(
                "auto Runtime::RequestMaskPainterHint",
                runtime.index(
                    "void Runtime::RequestMaskPainterGeometryRefresh"
                ),
            )
        ]
        for required in (
            "painterGeometryRefreshPendingRequest",
            "compare_exchange_weak(",
            ".exchange(",
            "memory_order_acq_rel",
            "const auto laterRequest",
        ):
            self.assertIn(required, refresh_request)
        self.assertNotIn(
            "std::atomic_bool painterGeometryRefreshPending{ false }",
            runtime,
        )
        for required in (
            "RefreshMaskPainterAfterMorphUpdate();",
            "a_refreshCanvasAfterMorph",
        ):
            self.assertIn(required, skee)
        self.assertLess(
            skee.index("bodyMorph->ApplyBodyMorphs(actor, false);"),
            skee.index(
                "RefreshMaskPainterAfterMorphUpdate();",
                skee.index("bodyMorph->ApplyBodyMorphs(actor, false);"),
            ),
        )
        morph_refresh = runtime[
            runtime.index("void Runtime::RefreshMaskPainterAfterMorphUpdate()"):
            runtime.index(
                "auto Runtime::RefreshCurrentStockingMesh(",
                runtime.index(
                    "void Runtime::RefreshMaskPainterAfterMorphUpdate()"
                ),
            )
        ]
        self.assertIn(
            "m_impl->RefreshMaskPainterGeometryMain(request);",
            morph_refresh,
        )
        self.assertNotIn(
            "RequestPainterRefreshAfterApply();",
            morph_refresh,
        )
        self.assertNotIn("PrepareManualHeightOverlay", skee)
        self.assertNotIn("FinishManualHeightOverlay", skee)
        refresh_block = runtime[
            runtime.index("void RefreshMaskPainterGeometryMain"):
            runtime.index("void SaveMaskPainterSession")
        ]
        self.assertNotIn("part.triangles =", refresh_block)
        self.assertNotIn("draft.hidden", refresh_block)
        for required in (
            "latestGeometry.session.get() != g_painter.session.get()",
            "g_painter.session = latestGeometry.session;",
            "lastGeometryRefresh",
            "pendingFinalGeometryRefresh",
            "finalGeometryRefreshDeadline",
            "std::chrono::milliseconds{ 50 }",
            "std::chrono::milliseconds{ 80 }",
            "RequestMaskPainterGeometryRefresh(",
        ):
            self.assertIn(required, menu)
        self.assertIn(
            "runtime.RequestMaskPainterGeometryRefresh(\n"
            "                g_painter.loadRequest);",
            menu,
        )

    def test_v24_regressions_use_deferred_calibration_and_final_clearance_gate(
        self,
    ) -> None:
        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        skee = (WORKSPACE / "src" / "SKEEIntegration.cpp").read_text(
            encoding="utf-8"
        )
        trust = (
            WORKSPACE / "src" / "UnknownShoeShapeFit" / "ShapeFitTrust.cpp"
        ).read_text(encoding="utf-8")

        auto_calibrate = manager[
            manager.index("void Manager::AutoCalibrateCurrent()"):
            manager.index("void Manager::OnAutoCalibrationResolved(")
        ]
        self.assertIn(
            "runtime.PendingDeferredStockingMeshBaseTransaction();",
            auto_calibrate,
        )
        self.assertNotIn(
            "runtime.ActivateDeferredStockingMeshBase(",
            auto_calibrate,
        )
        self.assertLess(
            auto_calibrate.index("ApplyChannels("),
            auto_calibrate.index("skee.QueueModelUpdate("),
        )
        self.assertIn(
            "ContinueDeferredStockingMeshBaseForAutoCalibration(",
            skee,
        )
        self.assertLess(
            skee.index("bodyMorph->ApplyBodyMorphs("),
            skee.index("NotifyKnownMorphModelUpdateCompleted("),
        )
        self.assertLess(
            skee.index("NotifyKnownMorphModelUpdateCompleted("),
            skee.index(
                "ContinueDeferredStockingMeshBaseForAutoCalibration("
            ),
        )
        self.assertIn(
            "CanAcceptKnownMorphRebuildForDeferredActivation(",
            runtime,
        )
        self.assertLess(
            runtime.index("allStaged"),
            runtime.index("CanAcceptKnownMorphRebuildForDeferredActivation("),
        )

        worker = runtime[
            runtime.index("RunShapeFitJob("):
            runtime.index(
                "ValidateShapeFitWorkerResult(",
                runtime.index("RunShapeFitJob("),
            )
        ]
        self.assertLess(
            worker.index("ApplyLocalShapeFitClearance("),
            worker.index("FingerprintVertices("),
        )
        clearance = runtime[
            runtime.index("static void ApplyLocalShapeFitClearance("):
            runtime.index("bool UploadBufferLocked(", runtime.index("static void ApplyLocalShapeFitClearance("))
        ]
        self.assertIn("const auto plannedFit = a_fit;", clearance)
        self.assertIn("a_fit = plannedFit;", clearance)
        self.assertIn("local_clearance_skipped_constraints", clearance)
        self.assertNotIn("local_shape_constraints_unresolved", clearance)
        self.assertIn(
            "shape_fit_applied_with_residual_shoe_clearance",
            trust,
        )
        self.assertIn(
            "residualShoePenetrationVertices",
            trust,
        )
        self.assertIn(
            "shape_fit_output_geometry_constraints_rejected",
            trust,
        )
        self.assertGreaterEqual(runtime.count(".finalVertices"), 2)
        self.assertGreaterEqual(runtime.count(".finalNormals"), 2)
        self.assertGreaterEqual(
            runtime.count("validation.repairedGeometry"),
            2,
        )

        refresh = manager[
            manager.index("void Manager::RefreshStockingMesh()"):
            manager.index("void Manager::SetSetting(")
        ]
        self.assertIn(
            "Clipping::StockingMeshBaseCommitMode::immediate,\n"
            "                    0,\n"
            "                    true);",
            refresh,
        )
        runtime_refresh = runtime[
            runtime.index(
                "StockingMeshRefreshResult RefreshCurrentStockingMesh("
            ):
            runtime.index(
                "bool ActivateDeferredStockingMeshBase(",
                runtime.index(
                    "StockingMeshRefreshResult RefreshCurrentStockingMesh("
                ),
            )
        ]
        for required in (
            "replacedUnverified",
            "ResolveManualPristineRecovery(",
            "restoredPristineShapes",
        ):
            self.assertIn(required, runtime_refresh)
        self.assertIn("pristinePartitions", runtime_refresh)
        self.assertIn(".erase(iter);", runtime_refresh)
        self.assertNotIn(
            "ClearPersistedExperimentData(",
            runtime_refresh,
        )

    def test_reason_lifetime_and_incremental_evaluation_optimizations(self) -> None:
        planner = (
            WORKSPACE / "src" / "UnknownShoeShapeFit" / "ShapeFitPlanner.h"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        package_script = (
            WORKSPACE / "tools" / "package_experimental.ps1"
        ).read_text(encoding="utf-8")
        self.assertIn("std::string reason;", planner)
        self.assertNotIn("std::string_view reason;", planner)

        validation = runtime[
            runtime.index("ValidateShapeFitWorkerResult("):
            runtime.index("void InvalidateShapeFit()")
        ]
        for required in (
            "auto resultProof =",
            "accepted trusted source transition",
            "resultProof.source =",
            "ShapeFit::ValidateOutput(",
        ):
            self.assertIn(required, validation)

        self.assertIn(
            "persisted result cache miss reason=constraints_rejected "
            "detail='{}' shape='{}'",
            runtime,
        )
        for diagnostic in (
            "persisted result kept with residual shoe clearance",
            "planned result kept with residual shoe clearance",
        ):
            message_index = runtime.index(diagnostic)
            self.assertIn(
                "logger::debug(",
                runtime[max(0, message_index - 120):message_index],
            )
        for required in (
            "skipShapeFitRevalidation",
            'a_reason == "manual_mask_saved"',
            "!fitFromPersistedCache",
            "retained already validated in-memory result after manual mask save",
        ):
            self.assertIn(required, runtime)
        self.assertIn(
            "runtime.GetStatus().shapeFitState ==\n"
            "            Clipping::ShapeFitState::pending",
            manager,
        )
        self.assertIn(
            "activity.auto_calibrate_in_progress",
            manager,
        )
        for required in (
            "ProductionShapeFitResultAbiIdentity()",
            "shape_fit_result_abi_mismatch",
        ):
            self.assertIn(required, runtime)
        for required in (
            "savedShapeFitMorphReapply",
            "finalGeometryReady",
            "PrepareSavedShapeFitMorphRecovery()",
            "saved Shape Fit Morph recovery prepared from known Morph rebuild",
            "saved Shape Fit final-geometry recovery armed once",
            "saved Shape Fit final-geometry recovery started once",
            "saved Shape Fit final-geometry recovery could not start",
            '"reason.shape_fit_result_saved",\n\t\t\ttrue,\n\t\t\ttrue',
        ):
            self.assertIn(required, runtime)
        self.assertNotIn(
            "ConsumeSavedShapeFitMorphReapply()",
            runtime,
            "saved Morph recovery must survive until the final-geometry evaluation consumes it once",
        )
        self.assertIn(
            "a_reapplySavedShapeFitAfterMorph",
            manager,
        )
        for required in (
            "Refusing to package a potentially mixed-ABI build",
            "Stale object count:",
            "cmake --build --preset msvc-flatrim-release --clean-first",
            "(Join-Path $buildFull 'CMakeFiles\\CosAdaptivePantyhose.dir'),",
            "(Join-Path $buildFull "
            "'CMakeFiles\\cos_unknown_shoe_clipping_core.dir')",
        ):
            self.assertIn(required, package_script)

    def test_force_refresh_rebuilds_clean_stocking_base(self) -> None:
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.h"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        manager_header = (WORKSPACE / "src" / "CosAdaptive.h").read_text(
            encoding="utf-8"
        )
        manager = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(
            encoding="utf-8"
        )
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        chinese = json.loads(
            (WORKSPACE / "data" / "localization" / "zh-CN.json").read_text(
                encoding="utf-8"
            )
        )["strings"]
        self.assertIn("RefreshCurrentStockingMesh(", header)
        self.assertIn("StockingMeshBaseCommitMode", header)
        self.assertIn("ActivateDeferredStockingMeshBase(", header)
        self.assertIn("CommitDeferredStockingMeshBase(", header)
        self.assertIn("RollbackDeferredStockingMeshBase(", header)
        self.assertIn(
            "ContinueDeferredStockingMeshBaseForAutoCalibration(",
            header,
        )
        self.assertIn(
            "PendingDeferredStockingMeshBaseTransaction(",
            header,
        )
        self.assertIn("ValidateShapeFitBaseline(", header)
        self.assertIn("StockingMeshRefreshResult", header)
        self.assertIn("HasTrustedStockingMeshBaseline(", header)
        self.assertIn("bool hasUsableShapes{}", header)
        self.assertIn("RefreshStockingMesh()", manager_header)
        self.assertIn(
            "RollbackPendingCalibrationBeforeMeshRefresh()",
            manager_header,
        )
        validation_block = runtime[
            runtime.index(
                "StockingMeshRefreshResult ValidateShapeFitBaseline("
            ):
            runtime.index(
                "StockingMeshRefreshResult RefreshCurrentStockingMesh(",
                runtime.index(
                    "StockingMeshRefreshResult ValidateShapeFitBaseline("
                ),
            )
        ]
        for required in (
            "RestoreAppliedDetailed(a_reason)",
            "CacheFlatFootReferences(snapshot, stockings)",
            "ShapeFit::AllowsShapeFitInput(",
            "BuildFlatBaselineCandidate(",
            "input_source_untrusted:",
            "StockingMeshRefreshShapeStatus::",
            "HasTrustedStockingMeshBaseline(",
            "result.hasUsableShapes",
        ):
            self.assertIn(required, validation_block)
        self.assertNotIn(
            "StockingMeshRefreshShapeStatus::\n\t\t\t\t\t\t\t\tfailed",
            validation_block,
            "missing references and untrusted Shapes must be skipped independently",
        )
        self.assertNotIn("ClearShapeFitSession();", validation_block)
        self.assertNotIn("ApplyPlan(", validation_block)
        cache_block = runtime[
            runtime.index("std::size_t CacheFlatFootReferences("):
            runtime.index(
                "void LoadPackagedFlatFootReferences(",
                runtime.index("std::size_t CacheFlatFootReferences("),
            )
        ]
        for required in (
            "ShouldCaptureFlatFootReference(",
            "ShapeFit::AllowsShapeFitInput(",
            "BuildFootReferenceSlice(",
            "FootReferenceMatches(",
        ):
            self.assertIn(required, cache_block)
        refresh_block = runtime[
            runtime.index("StockingMeshRefreshResult RefreshCurrentStockingMesh("):
            runtime.index(
                "Runtime::Runtime()",
                runtime.index(
                    "StockingMeshRefreshResult RefreshCurrentStockingMesh("
                ),
            )
        ]
        for required in (
            "ClearShapeFitSession();",
            "RestoreAppliedDetailed(a_reason)",
            "LoadPackagedFlatFootReferences();",
            "CaptureAllStockingGeometries(",
            "BuildFlatBaselineCandidate(",
            "ShapeFit::AllowsShapeFitInput(",
            "rollbackAddedShape(",
            "ApplyPlan(",
            "CreateDeepCopy(",
            "active.back().original =",
            "geometryCacheRefresh.store(true);",
            "result.hasUsableShapes",
            "result.complete",
            "restoredPristineShapes",
            "replacedUnverified",
            "ResolveManualPristineRecovery(",
        ):
            self.assertIn(required, refresh_block)
        self.assertIn("active.pop_back();", refresh_block)
        self.assertNotIn("Retire(applied.original);", refresh_block)
        self.assertNotIn("BuildSmoothNormals(", refresh_block)
        self.assertIn(
            "if (!pristinePartitions.contains(",
            runtime,
        )
        refresh_apply = refresh_block[
            refresh_block.index("if (!ApplyPlan("):
            refresh_block.index(
                "force refresh write failed shape=",
                refresh_block.index("if (!ApplyPlan("),
            )
        ]
        self.assertIn("&candidate,", refresh_apply)
        self.assertNotIn("&normals", refresh_apply)
        auto_calibrate = manager[
            manager.index("void Manager::AutoCalibrateCurrent()"):
            manager.index("void Manager::OnAutoCalibrationFlatReferenceCaptured(", manager.index("void Manager::AutoCalibrateCurrent()"))
        ]
        self.assertIn(
            'RefreshCurrentStockingMesh(\n'
            '                "auto_calibrate_clean_base",\n'
            '                Clipping::StockingMeshBaseCommitMode::deferred,\n'
            '                autoCalibrationTransaction)',
            auto_calibrate,
        )
        self.assertIn(
            'ValidateShapeFitBaseline(\n                "auto_calibrate_preflight")',
            auto_calibrate,
        )
        self.assertIn(
            '"auto_calibrate_pristine_recovery"',
            auto_calibrate,
        )
        self.assertIn(
            '"auto_calibrate_preflight_after_pristine"',
            auto_calibrate,
        )
        self.assertLess(
            auto_calibrate.index(
                '"auto_calibrate_pristine_recovery"'
            ),
            auto_calibrate.index(
                '"auto_calibrate_preflight_after_pristine"'
            ),
        )
        self.assertLess(
            auto_calibrate.rindex(
                "ValidateShapeFitBaseline(",
                0,
                auto_calibrate.index(
                    "SaveShapeFitTuningLocked()"
                ),
            ),
            auto_calibrate.index("SaveShapeFitTuningLocked()"),
            "the post-recovery Shape baseline must be validated before persistent or Morph state changes",
        )
        self.assertIn(
            "if (!baselineValidation.hasUsableShapes)",
            auto_calibrate,
            "a usable trusted Shape must be sufficient without accepting skipped Shapes",
        )
        self.assertNotIn(
            "if (!baselineValidation.complete)",
            auto_calibrate,
            "one missing Shape reference must not reject the entire socks baseline",
        )
        self.assertIn("runtime.RestoreActiveNow(", auto_calibrate)
        self.assertNotIn("runtime.RestoreNow(", auto_calibrate)
        self.assertNotIn(
            "runtime.ActivateDeferredStockingMeshBase(",
            auto_calibrate,
            "Automatic calibration must activate only after SKEE completes the queued Morph update",
        )
        deferred_at = auto_calibrate.index(
            "StockingMeshBaseCommitMode::deferred"
        )
        final_apply_at = auto_calibrate.index(
            "ApplyChannels(",
            deferred_at,
        )
        final_model_update_at = auto_calibrate.index(
            "skee.QueueModelUpdate(",
            final_apply_at,
        )
        self.assertLess(final_apply_at, final_model_update_at)
        self.assertIn(
            "ContinueDeferredStockingMeshBaseForAutoCalibration(",
            runtime,
        )
        continue_block = runtime[
            runtime.index(
                "ContinueDeferredStockingMeshBaseForAutoCalibration("
            ):
            runtime.index(
                "void Runtime::NotifyKnownMorphModelUpdateCompleted(",
                runtime.index(
                    "ContinueDeferredStockingMeshBaseForAutoCalibration("
                ),
            )
        ]
        self.assertLess(
            continue_block.index("ActivateDeferredStockingMeshBase("),
            continue_block.index("RequestShapeFitCalibration("),
        )
        self.assertLess(deferred_at, final_apply_at)
        manual_refresh = manager[
            manager.index("void Manager::RefreshStockingMesh()"):
            manager.index("void Manager::SetSetting(")
        ]
        self.assertIn(
            'RefreshCurrentStockingMesh(\n'
            '                    "manual_refresh",\n'
            '                    Clipping::StockingMeshBaseCommitMode::immediate,\n'
            '                    0,\n'
            '                    true);',
            manual_refresh,
        )
        safe_uninstall = manager[
            manager.index("void Manager::SafeUninstall()"):
            manager.index(
                "void Manager::ResumeAutomaticAdaptation()",
                manager.index("void Manager::SafeUninstall()"),
            )
        ]
        for required in (
            "runtime.ResetShapeFitSession();",
            'runtime.RestoreNow("safe_uninstall");',
        ):
            self.assertIn(required, safe_uninstall)
        self.assertNotIn(
            'RefreshCurrentStockingMesh(\n                "safe_uninstall")',
            safe_uninstall,
        )
        rollback = manager[
            manager.index(
                "auto Manager::RollbackPendingCalibrationBeforeMeshRefresh()"
            ):
            manager.index(
                "void Manager::MarkPreviewSnapshotStaleLocked()",
                manager.index(
                    "auto Manager::RollbackPendingCalibrationBeforeMeshRefresh()"
                ),
            )
        ]
        for required in (
            "m_pendingCalibrationHeight",
            "pending.previousOverride",
            "pending.previousAppliedChannels",
            "temporaryAppliedChannels",
            "temporaryShapeFitExperiment",
            "temporaryShapeFitTuning",
            "CanRestoreMissingEntry(",
            "CanRestoreOwnedValue(",
            "DecideChannelRestore(",
            "m_appliedChannelOwner",
            "PendingCalibrationRestore::BuildSnapshotPlan(",
            "PendingCalibrationRestore::CanCommitPendingRestore(",
            "ApplyChannels(",
            "SetFootReferenceState(",
            "SaveSettingsLocked()",
            "SaveShapeFitTuningLocked()",
            "RollbackDeferredStockingMeshBase(",
        ):
            self.assertIn(required, rollback)
        self.assertIn(
            "if (settingsRestored && currentPlan.restoreSnapshot)",
            rollback,
        )
        snapshot_restore = rollback[
            rollback.index(
                "if (settingsRestored && currentPlan.restoreSnapshot)"
            ):
            rollback.index(
                "PendingCalibrationRestore::CanCommitPendingRestore("
            )
        ]
        self.assertIn("m_snapshot.channels", snapshot_restore)
        self.assertIn("m_snapshot.currentNoheel", snapshot_restore)
        self.assertLess(
            rollback.index(
                "RollbackDeferredStockingMeshBase("
            ),
            rollback.index("ApplyChannels("),
        )
        self.assertLess(
            rollback.index("ApplyChannels("),
            rollback.index("m_pendingCalibrationHeight.reset()"),
            "model-update enqueue failure must keep Pending for a safe retry",
        )
        resolved = manager[
            manager.index("void Manager::OnAutoCalibrationResolved("):
            manager.index(
                "auto Manager::SaveCurrent(",
                manager.index("void Manager::OnAutoCalibrationResolved("),
            )
        ]
        for required in (
            "CommitDeferredStockingMeshBase(",
            "RollbackDeferredStockingMeshBase(",
            "RollbackPendingCalibrationBeforeMeshRefresh()",
            "PendingCalibrationRestore::EquipmentIdentityMatches(",
            "deferredGeometryRolledBack = true",
        ):
            self.assertIn(required, resolved)
        self.assertLess(
            resolved.index("CommitDeferredStockingMeshBase("),
            resolved.index(
                "m_pendingCalibrationHeight->transactionId = 0"
            ),
        )
        self.assertLess(
            resolved.index(
                "deferredGeometryRolledBack = true"
            ),
            resolved.index(
                "RollbackPendingCalibrationBeforeMeshRefresh()"
            ),
            "deferred geometry rollback must complete before shared channel restore",
        )
        for failure_marker in (
            "auto_calibrate_commit_failed",
            "auto_calibrate_failed",
        ):
            self.assertIn(failure_marker, resolved)
        manual_refresh = manager[
            manager.index("void Manager::RefreshStockingMesh()"):
            manager.index(
                "void Manager::SetSetting(",
                manager.index("void Manager::RefreshStockingMesh()"),
            )
        ]
        self.assertIn(
            "!RollbackPendingCalibrationBeforeMeshRefresh()",
            manual_refresh,
        )
        self.assertNotIn(
            "StockingMeshBaseCommitMode::deferred",
            manual_refresh,
            "manual refresh must keep immediate baseline commit semantics",
        )
        self.assertIn(
            "RollbackPendingCalibrationBeforeMeshRefresh();",
            safe_uninstall,
        )
        self.assertIn("void Manager::RefreshStockingMesh()", manager)
        restore_now = runtime[
            runtime.index("void Runtime::RestoreNow("):
            runtime.index(
                "void Runtime::OnDisable(",
                runtime.index("void Runtime::RestoreNow("),
            )
        ]
        self.assertIn(
            "m_impl->RestorePristineApplied(a_reason);",
            restore_now,
        )
        pristine_restore = runtime[
            runtime.index("bool RestorePristineApplied("):
            runtime.index(
                "void RequestPainterRefreshAfterApply()",
                runtime.index("bool RestorePristineApplied(")
            )
        ]
        for required in (
            "pristinePartitions",
            "pristine.skin->skinPartition =",
            "pristine.partition;",
            "active.erase(iter);",
            "remaining.emplace(",
            "pristinePartitions =\n\t\t\t\tstd::move(remaining);",
        ):
            self.assertIn(required, pristine_restore)
        self.assertNotIn("pristinePartitions.clear();", pristine_restore)
        self.assertIn('L("settings.shape_fit_refresh_mesh")', menu)
        self.assertIn('L("settings.shape_fit_refresh_mesh_help")', menu)
        self.assertIn("a_manager.RefreshStockingMesh();", menu)
        self.assertNotIn("settings.shape_fit_reset", menu)
        refresh_button = menu[
            menu.index("const auto shapeFitRefreshMeshLabel"):
            menu.index(
                "runtimeStatus.fitTargetPartitions",
                menu.index("const auto shapeFitRefreshMeshLabel"),
            )
        ]
        self.assertIn("const bool canRefreshStockingMesh", refresh_button)
        self.assertIn("a_snapshot.stockingApplicable", refresh_button)
        self.assertIn("a_snapshot.profileVerified", refresh_button)
        self.assertNotIn("!a_snapshot.shoeKey.empty()", refresh_button)
        self.assertEqual(
            chinese["settings.shape_fit_refresh_mesh"],
            "刷新丝袜网格",
        )

    def test_saved_shape_fit_runs_one_final_geometry_recovery(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")

        self.assertEqual(
            runtime.count("savedShapeFitMorphReapply.emplace()"),
            1,
            "only a committed manual Shape Fit save may arm Morph recovery",
        )
        commit = runtime[
            runtime.index("auto Runtime::CommitPendingShapeFitResult("):
            runtime.index("auto Runtime::DeletePersistedShoeData(")
        ]
        self.assertIn("savedShapeFitMorphReapply.emplace()", commit)
        self.assertIn(
            '"reason.shape_fit_result_saved",\n'
            "\t\t\ttrue,\n"
            "\t\t\ttrue",
            commit,
        )

        prepare = runtime[
            runtime.index("bool PrepareSavedShapeFitMorphRecovery()"):
            runtime.index("void NotifyKnownMorphModelUpdateCompleted(")
        ]
        for required in (
            "FoldAscii(saved.profileId)",
            "FoldAscii(saved.stockingKey)",
            "FoldAscii(saved.shoeKey)",
            "pristinePartitions[",
            "currentPointer.reset(current);",
            "saved.finalGeometryReady = true;",
            "saved Shape Fit Morph recovery prepared from known Morph rebuild",
        ):
            self.assertIn(required, prepare)
        self.assertLess(
            prepare.index("currentPointer.reset(current);"),
            prepare.index("saved.finalGeometryReady = true;"),
            "the final Morph partition must become the new pristine baseline",
        )

        notify = runtime[
            runtime.index("void NotifyKnownMorphModelUpdateCompleted("):
            runtime.index("StockingMeshRefreshResult RefreshCurrentStockingMesh(")
        ]
        self.assertIn(
            "else if (a_reapplySavedShapeFit)\n"
            "\t\t\t{\n"
            "\t\t\t\t(void)PrepareSavedShapeFitMorphRecovery();",
            notify,
        )

        evaluate = runtime[
            runtime.index("void EvaluateMain("):
            runtime.index("bool ApplyPlan(", runtime.index("void EvaluateMain("))
        ]
        consume_start = evaluate.index(
            "std::optional<SavedShapeFitMorphReapply>"
        )
        consume_end = evaluate.index(
            "const bool savedShapeFitMorphRecoveryMatches"
        )
        consume = evaluate[consume_start:consume_end]
        self.assertIn(
            "savedShapeFitMorphReapply->finalGeometryReady",
            consume,
        )
        self.assertLess(
            consume.index("savedShapeFitMorphRecovery ="),
            consume.index("savedShapeFitMorphReapply.reset();"),
        )
        explicit_definition = evaluate[
            evaluate.index("const bool explicitShapeFitCalibration ="):
            evaluate.index(
                "// A replacement partition",
                evaluate.index("const bool explicitShapeFitCalibration ="),
            )
        ]
        self.assertIn("shapeFitCalibrationRequested.load()", explicit_definition)
        self.assertNotIn(
            "savedShapeFitMorphRecoveryMatches",
            explicit_definition,
            "saved Morph recovery must never turn into an automatic Worker request",
        )
        self.assertIn(
            "explicitShapeFitCalibration &&",
            evaluate,
        )
        self.assertIn(
            "saved Shape Fit final-geometry recovery started once",
            evaluate,
        )
        self.assertIn(
            "saved Shape Fit final-geometry recovery could not start; cache replay unavailable, waiting for an explicit retry",
            evaluate,
        )
        self.assertNotIn("cacheFirstShapeFit", evaluate)

    def test_persistent_canvas_accepts_barefoot_and_layers_appearance_masks(self) -> None:
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.h"
        ).read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        for required in (
            "MaskScope scope{ MaskScope::shoe };",
            "bool barefoot{};",
            "bool shoeGeometryAvailable{};",
            "std::string shoeGeometryReason;",
            "contextHidden",
            "contextKeepVisible",
        ):
            self.assertIn(required, header)
        build = runtime[
            runtime.index("void BuildMaskPainterSession("):
            runtime.index("void RefreshMaskPainterGeometryMain(")
        ]
        gate = build[:build.index("std::vector<CapturedGeometry> stockings;")]
        self.assertNotIn("snapshot.shoeKey.empty()", gate)
        for required in (
            "OptionalGeometryCapture CaptureAllShoeGeometries(",
            "session->barefoot = snapshot.shoeKey.empty();",
            "session->scope =",
            "session->shoeGeometryAvailable =",
            "MaskScope::appearance",
            "MaskScope::shoe",
            "canvas session ready scope={} barefoot={} shoe_geometry={}",
        ):
            self.assertIn(required, runtime)
        self.assertIn("MapLayerMaskToTopology(", build)
        evaluate = runtime[
            runtime.index("void EvaluateMain("):
            runtime.index("bool ApplyPlan(")
        ]
        self.assertNotIn("feet.item == nullptr", evaluate)
        self.assertNotIn("feet.partClone == nullptr", evaluate)
        for required in (
            "ComposeManualClipMasks(",
            "MaskScope::appearance",
            "MaskScope::shoe",
            "MapLayerMaskToTopology(",
            "CollapseMappedChildRangesToParents(",
            "appearance_hidden={}",
            "shoe_hidden={}",
        ):
            self.assertIn(required, evaluate)
        start = menu[
            menu.index("void DrawShoeManagement()"):
            menu.index("void DrawStatusAndLog")
        ]
        self.assertNotIn("!snapshot.shoeKey.empty()", start)
        self.assertNotIn("autoStartSuppressed", menu)
        for required in (
            "g_clipPainterFailedAutoStartContext",
            "ClipPainterContextKey(snapshot)",
            "mask_painter.scope_appearance",
            "mask_painter.scope_shoe",
            "mask_painter.no_shoe_mesh_hint",
            "mask_painter.hint_state_unavailable",
            "mask_painter.context_protection",
            "contextKeepVisible",
            "const bool hintAvailable =",
        ):
            self.assertIn(required, menu)
        for key in (
            "mask_painter.object_barefoot_fmt",
            "mask_painter.scope_appearance",
            "mask_painter.scope_shoe",
            "mask_painter.no_shoe_mesh_hint",
            "mask_painter.context_protection",
            "mask_painter.context_counts_fmt",
            "mask_painter.hint_state_unavailable",
        ):
            for language in ("en", "zh-CN"):
                strings = json.loads(
                    (
                        WORKSPACE
                        / "data"
                        / "localization"
                        / f"{language}.json"
                    ).read_text(encoding="utf-8")
                )["strings"]
                self.assertIn(key, strings)


    def test_shape_fit_cache_replay_is_separate_from_compute(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        trust_h = (
            WORKSPACE / "src" / "UnknownShoeShapeFit" / "ShapeFitTrust.h"
        ).read_text(encoding="utf-8")
        trust_cpp = (
            WORKSPACE / "src" / "UnknownShoeShapeFit" / "ShapeFitTrust.cpp"
        ).read_text(encoding="utf-8")

        self.assertEqual(
            runtime.count("ResolveShapeFitJob("),
            2,
            "ResolveShapeFitJob must keep one definition and one explicit-calibration call site",
        )
        explicit = runtime[
            runtime.index("const bool explicitShapeFitCalibration ="):
            runtime.index("// A replacement partition")
        ]
        self.assertNotIn("savedShapeFitMorphRecoveryMatches", explicit)
        self.assertIn("shapeFitCalibrationRequested.load()", explicit)

        replay = runtime[
            runtime.index("else if (fitRequested &&"):
            runtime.index("const bool skipShapeFitRevalidation =")
        ]
        self.assertIn("!explicitShapeFitCalibration", replay)
        self.assertIn("BuildPersistedShapeFitResult(", replay)
        self.assertIn("persisted result cache hit without reference inputs", replay)
        self.assertNotIn("ResolveShapeFitJob(", replay)
        self.assertNotIn("shapeFitCalibrationRequested.store(true", replay)

        persisted = runtime[
            runtime.index("BuildPersistedShapeFitResult("):
            runtime.index("void PersistShapeFitResult(")
        ]
        for required in (
            "a_allowReplayScan",
            "record.cacheFormatVersion != 4",
            "part.topology ==",
            "part.inputProof",
            "record.targetPartitions !=",
            "record.targetVertices !=",
            "persisted displacement replay unavailable",
            "persisted displacement replay matched without reference inputs",
            "!hasFlatForShape);",
        ):
            self.assertIn(required, persisted)

        for required in (
            "a_allowMissingFlatReference",
            "missingFlatAllowed",
            "shape_fit_flat_reference_missing",
            "flatReferenceFingerprint == 0",
        ):
            self.assertIn(required, trust_h + trust_cpp)

        restore = runtime[
            runtime.index("RestoreAppliedDetailed("):
            runtime.index("void RequestPainterRefreshAfterApply()")
        ]
        self.assertIn("PartitionsMatch(", restore)
        self.assertIn("fitted-copy restore deferred", restore)
        self.assertIn("replacedUnverified", restore)

        for required in (
            "already-fitted copy",
            "saved Shape Fit Morph recovery restored base from an already-fitted copy",
        ):
            self.assertIn(required, runtime)

    def test_normal_reference_cache_miss_enables_format4_replay_scan(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        evaluate = runtime[
            runtime.index("void EvaluateMain("):
            runtime.index("TrySubdividePartition(", runtime.index("void EvaluateMain("))
        ]
        calls = call_arguments(evaluate, "BuildPersistedShapeFitResult")
        self.assertEqual(
            len(calls),
            2,
            "EvaluateMain must keep the normal and missing-reference replay calls",
        )
        normal_call = calls[0]
        self.assertEqual(
            len(normal_call),
            10,
            "the normal full-reference call must pass a_allowReplayScan explicitly",
        )
        self.assertEqual(normal_call[0], "shapeFitPersistentKey")
        self.assertEqual(normal_call[1], "legacyShapeFitPersistentKey")
        self.assertEqual(normal_call[2], "shapeFitContextKey")
        self.assertEqual(normal_call[8], "shapeFitStrength")
        self.assertEqual(
            normal_call[9],
            "true",
            "normal full-reference cache misses must use the existing format-4 replay scan",
        )
        self.assertEqual(len(calls[1]), 10)
        self.assertEqual(calls[1][9], "true")

    def test_scene_reconstruction_diagnostic_is_build_gated_and_v5_free(self) -> None:
        cmake = (WORKSPACE / "CMakeLists.txt").read_text(encoding="utf-8")
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        header = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.h"
        ).read_text(encoding="utf-8")
        self.assertIn("COS_BUILD_SCENE_RECONSTRUCTION_DIAGNOSTICS", cmake)
        self.assertIn("COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD=1", cmake)
        self.assertIn("void LogSceneReconstructionEvent(", header)
        self.assertNotIn("AddMorphShapeCallback", runtime)
        self.assertNotIn("MorphShapeCallback", runtime)
        sink = runtime[
            runtime.index("class EventSink"):
            runtime.index("struct Runtime::Impl")
        ]
        for required in (
            "RE::TESCellAttachDetachEvent",
            "RE::TESObjectLoadedEvent",
            "RE::TESWaitStopEvent",
            "RE::TESCellFullyLoadedEvent",
            "RE::TESFastTravelEndEvent",
            "SKSE::NiNodeUpdateEvent",
            "a_event->reference.get() == player",
            "a_event->formID == player->GetFormID()",
            'LogSceneReconstructionEvent(\n\t\t\t\t\t\t"cell_fully_loaded",',
            'LogSceneReconstructionEvent(\n\t\t\t\t\t\t"fast_travel_end",',
        ):
            self.assertIn(required, sink)
        diagnostic = runtime[
            runtime.index("void LogSceneReconstructionEvent("):
            runtime.index("ShouldPreserveAppliedShapeFitOnRefresh() const")
        ]
        for required in (
            "player={} biped={:#x} stocking={:#x} stocking_item={:#x} part_clone={:#x}",
            "mounted={} expected_mounted={} cache_hit={} shapes={}{}",
            "expected_partition={:#x} attached={} changed={}",
            "sceneReconstructionShapes",
            "activeMounted",
            "expectedMounted",
            '"cache_hit"',
        ):
            self.assertIn(required, diagnostic)
        for required in (
            '"persisted_with_references"',
            '"persisted_without_references"',
        ):
            self.assertIn(required, runtime)

    def test_player_model_ready_retry_is_bounded(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        arm = runtime[
            runtime.index("void ArmPostLoadRecoveryIfIdle("):
            runtime.index("void PostLoadRecoveryLoop(")
        ]
        self.assertIn("!postLoadRecoveryArmed", arm)
        self.assertIn("postLoadRecoveryArmed = true;", arm)
        self.assertIn("++postLoadRecoverySequence;", arm)
        evaluate = runtime[
            runtime.index("const bool modelRefreshReason ="):
            runtime.index("ShouldPreserveAppliedShapeFitOnRefresh())")
        ]
        self.assertIn('if (a_reason != "player_model_ready")', evaluate)
        self.assertIn('ArmPostLoadRecoveryIfIdle(\n\t\t\t\t\t\t\t"player_model_ready")', evaluate)
        self.assertEqual(
            runtime.count("ResolveShapeFitJob("),
            2,
            "cache replay must not add a Worker start path",
        )

        persisted = runtime[
            runtime.index("BuildPersistedShapeFitResult("):
            runtime.index("void PersistShapeFitResult(")
        ]
        exact_lookup = persisted.index("shapeFitResultCache.find(")
        legacy_lookup = persisted.index(
            "shapeFitResultCache.find(", exact_lookup + 1
        )
        scan_lookup = persisted.index(
            "if (cachedPtr == nullptr && a_allowReplayScan)"
        )
        self.assertLess(exact_lookup, legacy_lookup)
        self.assertLess(legacy_lookup, scan_lookup)
        self.assertIn("cachedPtr = &found->second;", persisted)
        self.assertIn("cachedPtr = &legacy->second;", persisted)
        self.assertIn("legacy->second.cacheFormatVersion == 3", persisted)
        self.assertIn("record.cacheFormatVersion != 4", persisted)
        self.assertIn("ShapeFit::ValidateOutput(", persisted)
        self.assertIn("persisted displacement replay unavailable", persisted)
        self.assertIn("reason=key_not_found", persisted)
        self.assertIn("persisted_shape_fit_output_rejected", persisted)
        self.assertIn("if (planned == 0)", persisted)
        self.assertIn("return nullptr;", persisted)

    def test_scene_verification_is_bounded_and_catches_late_rebuilds(self) -> None:
        runtime = (
            WORKSPACE / "src" / "UnknownShoeClipping" / "ClippingRuntime.cpp"
        ).read_text(encoding="utf-8")
        for required in (
            "constexpr auto kSceneVerificationWindow = std::chrono::seconds{ 30 };",
            "constexpr auto kSceneVerificationInterval = std::chrono::milliseconds{ 2000 };",
            "std::atomic<std::int64_t> sceneVerificationDeadlineNs{ 0 };",
            "bool SceneVerificationActive() const noexcept",
            "return nowNs < deadlineNs;",
            "void BeginSceneVerification() noexcept",
            "void CancelSceneVerification() noexcept",
            "void ArmNextSceneVerificationIfNeeded(",
            "std::chrono::milliseconds postLoadRecoveryDelay{ 1500 };",
        ):
            self.assertIn(required, runtime)
        verify = runtime[
            runtime.index("void ArmNextSceneVerificationIfNeeded("):
            runtime.index("void PostLoadRecoveryLoop(")
        ]
        for required in (
            'a_reason != "player_scene_change_final"',
            'a_reason != "player_scene_verify"',
            "if (!SceneVerificationActive())",
            'ArmPostLoadRecoveryIfIdle(\n\t\t\t\t"player_scene_verify",\n\t\t\t\tkSceneVerificationInterval)',
        ):
            self.assertIn(required, verify)
        self.assertNotIn("while", verify, "the scene verification chain must be deadline-bounded")
        loop = runtime[
            runtime.index("void PostLoadRecoveryLoop("):
            runtime.index("void DispatchLoop(")
        ]
        self.assertIn("postLoadRecoveryDelay,", loop)
        self.assertNotIn("constexpr auto kDelay", loop)
        evaluate = runtime[
            runtime.index("void EvaluateMain("):
            runtime.index("TrySubdividePartition(", runtime.index("void EvaluateMain("))
        ]
        self.assertIn("ArmNextSceneVerificationIfNeeded(a_reason);", evaluate)
        scene = evaluate[
            evaluate.index('if (a_reason == "player_scene_change")'):
            evaluate.index('if (geometryCacheRefresh.exchange(false))')
        ]
        self.assertLess(
            scene.index("if (!active.empty())"),
            scene.index("BeginSceneVerification();"),
        )
        self.assertLess(
            scene.index("BeginSceneVerification();"),
            scene.index('ArmPostLoadRecovery("player_scene_change_final")'),
        )
        self.assertIn("scene verification started window_ms={} interval_ms={}", scene)
        self.assertIn("shapeFitCalibrationRequested", runtime)
        request = runtime[
            runtime.index("void Runtime::RequestEvaluation("):
            runtime.index("void Runtime::RestoreNow(")
        ]
        for required in (
            'if (a_reason == "player_scene_verify" &&\n\t\t    !m_impl->SceneVerificationActive())',
            "const bool cancelSceneVerification =",
            'a_reason == "equip" ||',
            'a_reason == "post_load_game" ||',
            'a_reason == "profile_changed" ||',
            'a_reason == "shape_fit_tuning_changed" ||',
            "m_impl->CancelSceneVerification();",
            'a_reason == "player_scene_verify" ||',
        ):
            self.assertIn(required, request)
        for method in ("RestoreNow", "RestoreActiveNow"):
            body = runtime[
                runtime.index(f"void Runtime::{method}("):
                runtime.index("void Runtime::", runtime.index(f"void Runtime::{method}(") + 10)
            ]
            self.assertIn("m_impl->CancelSceneVerification();", body)
        scene_recovery = runtime[
            runtime.index("void Runtime::RequestSceneChangeRecovery()"):
            runtime.index("void Runtime::LogSceneReconstructionEvent(")
        ]
        for required in (
            'm_impl->postLoadRecoveryFinalReason ==\n\t\t\t\t    "post_load_final"',
            "m_impl->postLoadRecoveryArmed = false;",
            "++m_impl->postLoadRecoverySequence;",
            "m_impl->CancelSceneVerification();",
            "m_impl->postLoadRecoveryCv.notify_all();",
            'RequestEvaluation("player_scene_change");',
        ):
            self.assertIn(required, scene_recovery)

    def test_auto_calibration_apply_channels_pass_ownership_tokens(self) -> None:
        source = (
            WORKSPACE / "src" / "CosAdaptive.cpp"
        ).read_text(encoding="utf-8")
        calls = call_arguments(source, "ApplyChannels")
        target_calls = [
            call
            for call in calls
            if len(call) > 1 and call[1] in {"captureChannels", "clearedChannels"}
        ]
        self.assertEqual(len(target_calls), 2)
        expected_tokens = {
            "captureChannels": "captureOwnershipToken",
            "clearedChannels": "autoCalibrationOwnershipToken",
        }
        for call in target_calls:
            self.assertEqual(
                len(call),
                8,
                "auto-calibration ApplyChannels calls must pass ownership token as argument 8",
            )
            self.assertEqual(call[0], "*player")
            self.assertEqual(
                call[6],
                "false",
                "a_preserveUnlistedApplied must not receive the ownership token",
            )
            self.assertEqual(call[7], expected_tokens[call[1]])
        others = [call for call in calls if call not in target_calls]
        self.assertEqual(len(others), 6)
        self.assertEqual(sorted(len(call) for call in others), [5, 8, 9, 9, 9, 9])


if __name__ == "__main__":
    unittest.main()
