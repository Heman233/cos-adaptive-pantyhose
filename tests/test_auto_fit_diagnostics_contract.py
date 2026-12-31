from __future__ import annotations

from pathlib import Path
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


class AutoFitDiagnosticsContractTests(unittest.TestCase):
    def read(self, relative: str) -> str:
        return (WORKSPACE / relative).read_text(encoding="utf-8")

    def test_diagnostics_are_opt_in(self) -> None:
        cmake = self.read("CMakeLists.txt")
        preset = self.read("CMakePresets.json")
        self.assertRegex(
            cmake,
            r'option\(COS_BUILD_AUTO_FIT_DIAGNOSTICS[\s\S]*?OFF\)',
        )
        normal_preset = preset[
            preset.index('"name": "msvc-flatrim-release"') :
            preset.index('"name": "msvc-flatrim-diagnostic-release"')
        ]
        self.assertNotIn("COS_BUILD_AUTO_FIT_DIAGNOSTICS", normal_preset)
        diagnostic_preset = preset[
            preset.index('"name": "msvc-flatrim-diagnostic-release"') :
        ]
        self.assertIn('"COS_BUILD_AUTO_FIT_DIAGNOSTICS": "ON"', diagnostic_preset)

    def test_sampling_is_bounded_and_not_self_requeueing(self) -> None:
        source = self.read("src/AutoFitDiagnostics.cpp")
        self.assertIn("std::chrono::seconds{ 1 }", source)
        self.assertIn("std::chrono::seconds{ 120 }", source)
        self.assertIn("changeIntervals.size() >= 3", source)
        self.assertIn('state.stopReason = "first_fit_loss"', source)
        self.assertIn("timerState.cv.wait_for", source)
        self.assertIn("timerState.inFlight", source)
        timer_start = source.index("state.timer = std::thread")
        timer_end = source.index("return true;", timer_start)
        timer = source[timer_start:timer_end]
        self.assertNotIn("AddTask", timer)
        self.assertNotIn("GetTaskInterface", timer)

    def test_records_are_self_describing_and_changes_include_before_after(self) -> None:
        source = self.read("src/AutoFitDiagnostics.cpp")
        for required in (
            'a_record["utc"] = UtcNow()',
            'a_record["sessionId"] = a_state.sessionId',
            'a_record["sample"] = a_state.sampleCount',
            'a_record["profileId"] = a_state.baseline.profileId',
            'a_record["stockingKey"] = a_state.baseline.stockingKey',
            'a_record["shoeKey"] = a_state.baseline.shoeKey',
            '{ "baselineInitialized", true }',
            '"before"',
            '"after"',
            '"firstFitLossSeconds"',
            '"geometryReplaced"',
            '"skinReplaced"',
            '"partitionReplaced"',
            '"topologyChanged"',
            '"inPlaceVertexChange"',
        ):
            self.assertIn(required, source)

    def test_shape_observation_tracks_object_identity_and_full_vertex_content(self) -> None:
        observer = self.read("src/UnknownShoeClipping/ClippingRuntime.cpp")
        for required in (
            "DiagnosticAllPositionFingerprint(",
            "DiagnosticAllNormalFingerprint(",
            "DiagnosticVisibleTriangleCount(",
            "observation.vertexPositionFingerprint =",
            "observation.vertexNormalFingerprint =",
            "observation.fitPartitionOwned =",
            "observation.maskAppliedTriangles =",
        ):
            self.assertIn(required, observer)

    def test_observer_has_no_morph_or_geometry_writes(self) -> None:
        for relative in (
            "src/AutoFitDiagnostics.cpp",
            "src/AutoFitDiagnostics.h",
        ):
            source = self.read(relative)
            for forbidden in (
                "SetMorph(",
                "ClearMorph(",
                "ApplyBodyMorphs(",
                "UpdateModelWeight(",
                "AddMorphShapeCallback(",
                "skinPartition =",
                "rawVertexData",
            ):
                self.assertNotIn(forbidden, source)

    def test_runtime_calls_are_compile_time_guarded(self) -> None:
        for relative in (
            "src/SKEEIntegration.cpp",
            "src/UnknownShoeClipping/ClippingRuntime.cpp",
        ):
            source = self.read(relative)
            first_guard = source.index("#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD")
            self.assertLess(first_guard, len(source))
            self.assertIn("AutoFitDiagnostics::", source)

    def test_session_starts_only_after_applied_shape_fit(self) -> None:
        source = self.read(
            "src/UnknownShoeClipping/ClippingRuntime.cpp"
        )
        start = source.index("StartDiagnosticSession(", source.index("void EvaluateMain"))
        block = source[start - 700:start + 160]
        self.assertIn("fitShapes != 0", block)
        self.assertIn("diagnosticManualFitArmed", block)
        self.assertIn("#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD", block)
        self.assertIn('metadata.triggerKind =', source)
        self.assertIn('"explicit_manual_shape_fit"', source)
        self.assertIn('"manual_worker_final"', source)

    def test_diagnostic_events_cover_cache_mask_pristine_and_restore(self) -> None:
        observer = self.read("src/UnknownShoeClipping/ClippingRuntime.cpp")
        for event in (
            "shapeFitWorkerStarted",
            "shapeFitWorkerReady",
            "shapeFitCacheHit",
            "cacheDisplacementApplied",
            "cacheDisplacementRejected",
            "pristineBaselineEstablished",
            "maskRecomposed",
            "maskApplied",
            "restoreApplied",
            "restoreCompleted",
        ):
            self.assertIn(event, observer)
            self.assertIn(event, self.read("src/AutoFitDiagnostics.h"))

    def test_v5_callback_is_not_registered_by_diagnostic(self) -> None:
        source = self.read("src/SKEEIntegration.cpp")
        self.assertNotIn("AddMorphShapeCallback", source)
        diagnostics = self.read("src/UnknownShoeClipping/ClippingRuntime.cpp")
        self.assertIn("metadata.v5CallbackRegistered =\n\t\t\t\tfalse", diagnostics)

    def test_identity_boundaries_stop_the_session(self) -> None:
        source = self.read(
            "src/UnknownShoeClipping/ClippingRuntime.cpp"
        )
        start = source.index("const bool diagnosticIdentityBoundary")
        block = source[start:start + 900]
        for reason in (
            '"equip"',
            '"post_load_game"',
            '"new_game"',
            '"barefoot_snapshot"',
            '"profile_changed"',
            '"profiles_reloaded"',
            '"shape_fit_tuning_changed"',
        ):
            self.assertIn(reason, block)
        self.assertIn("AutoFitDiagnostics::Stop", block)

    def test_active_session_suppresses_plugin_node_reapply_only_when_diagnostic_build(self) -> None:
        source = self.read(
            "src/UnknownShoeClipping/ClippingRuntime.cpp"
        )
        self.assertIn(
            '"player_node_update observe_only_suppressed"',
            source,
        )
        request = source.index("void Runtime::RequestEvaluation(")
        request_block = source[request:request + 900]
        self.assertIn("#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD", request_block)
        self.assertIn("AutoFitDiagnostics::IsActive()", request_block)
        self.assertIn('a_reason == "player_node_update"', request_block)
        self.assertIn("return;", request_block)


if __name__ == "__main__":
    unittest.main()
