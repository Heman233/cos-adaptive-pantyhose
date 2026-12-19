from __future__ import annotations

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
            "IndicesMatch",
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
        ):
            self.assertIn(required, runtime)
        self.assertNotIn("a_plan.culledIndices.data()", runtime)
        self.assertNotIn("envelopeOverflow", runtime)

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

    def test_user_tuning_defaults_to_exp8_and_keeps_safety_guards_fixed(self) -> None:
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
            "bool clippingIslandCleanup = true",
            "std::string_view a_shoeKey",
            "bool a_islandCleanup",
        ):
            self.assertIn(required, header)
        for required in (
            "UnknownShoeClippingSurfaceStrength",
            "UnknownShoeClippingToeStrength",
            "CleanUnknownShoeIslands",
            "ClampClippingStrength",
            "void Manager::SetClippingTuning",
            "clipping_tuning_changed",
            "clipping-tuning.json",
            "m_clippingTuning",
            "clippingTuningSaved",
        ):
            self.assertIn(required, source)
        for required in (
            "##clipping-surface-strength",
            "##clipping-toe-strength",
            "##clipping-island-cleanup",
            "manager.SetClippingTuning",
            "clipping-tuning-reset",
            "BeginDisabled(!tuningDirty)",
        ):
            self.assertIn(required, menu)
        for required in (
            "surfaceStrength.load()",
            "toeStrength.load()",
            "islandCleanup.load()",
            "ScaleOverflowDistance",
            "ScaleOverflowRings",
            "plannerConfig.islandCleanupDistance",
            "plannerConfig.maxIslandCleanupTriangles",
            "island_cleanup={}",
            "islands={}",
            "surface_strength={}",
            "toe_strength={}",
        ):
            self.assertIn(required, runtime)
        self.assertNotIn("plannerConfig.maxHiddenTriangleFraction =", runtime)
        self.assertIn(
            "UnknownShoeClippingSurfaceStrength = 50",
            settings,
        )
        self.assertIn(
            "UnknownShoeClippingToeStrength = 50",
            settings,
        )
        self.assertIn("CleanUnknownShoeIslands = true", settings)
        self.assertIn("EnableUnknownShoeClipping = false", settings)

    def test_clipping_module_is_first_page_off_by_default_and_per_shoe(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        package = (
            WORKSPACE / "tools" / "package_experimental.ps1"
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

        clipping_start = menu.index("void DrawCurrentShoeClippingControls")
        clipping_end = menu.index("void DrawShoeManagement", clipping_start)
        clipping_block = menu[clipping_start:clipping_end]
        for required in (
            'L("settings.clipping_default_off")',
            'L("settings.clipping_no_current_shoe")',
            'L("settings.clipping_tuning_current_saved")',
            "a_manager.SetClippingTuning(",
            "a_snapshot.shoeKey",
        ):
            self.assertIn(required, clipping_block)
        self.assertIn(
            "'${1}false')",
            package,
        )
        self.assertIn("runtime_enabled_in_packaged_settings = $false", package)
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
            "a_stats.eligibleTriangles / 10U",
            "componentHasIneligibleVertex",
        ):
            self.assertIn(required, planner)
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
        start = runtime.index("if (!settings.clippingExperiment")
        block = runtime[start : runtime.index("SetStatus", start)]
        self.assertNotIn("REL::Module::IsAE()", block)
        self.assertIn('REL::Module::IsAE() ? "AE" : "SE"', runtime)
        self.assertIn("experiment runtime registered; runtime={}", runtime)


if __name__ == "__main__":
    unittest.main()
