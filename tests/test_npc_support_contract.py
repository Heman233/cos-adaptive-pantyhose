from __future__ import annotations

import json
from pathlib import Path
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    return (WORKSPACE / path).read_text(encoding="utf-8")


class NpcSupportContractTests(unittest.TestCase):
    def setUp(self) -> None:
        self.npc = read("src/NpcSupport.cpp")
        self.npc_header = read("src/NpcSupport.h")
        self.manager = read("src/CosAdaptive.cpp")
        self.manager_header = read("src/CosAdaptive.h")
        self.menu = read("src/Menu.cpp")
        self.main = read("src/main.cpp")
        self.skee = read("src/SKEEIntegration.cpp")

    def test_default_switch_is_off_and_features_are_registered(self) -> None:
        settings = read("data/settings.ini")
        self.assertIn("EnableNpcAdaptation = false", settings)
        self.assertIn("NpcWorkbenchHotkey = 0", settings)
        self.assertIn("bool npcAdaptation = false;", self.manager_header)
        self.assertIn("std::uint32_t npcWorkbenchHotkey = 0;", self.manager_header)
        self.assertIn('"EnableNpcAdaptation"', self.manager)
        self.assertIn('"NpcWorkbenchHotkey"', self.manager)
        cmake = read("CMakeLists.txt")
        self.assertIn("src/NpcSupport.cpp", cmake)
        self.assertIn("src/NpcSupport.h", cmake)

    def test_target_is_arbitrary_eligible_female_humanoid_npc(self) -> None:
        self.assertIn("base->GetSex() != RE::SEX::kFemale", self.npc)
        self.assertIn("0x00013794", self.npc)
        self.assertIn("race->HasKeyword(actorTypeNpc)", self.npc)
        self.assertIn("a_actor.IsChild()", self.npc)
        self.assertIn("a_actor.IsDead()", self.npc)
        self.assertIn("a_actor.Is3DLoaded()", self.npc)
        self.assertIn("RE::CrosshairPickData::GetSingleton()", self.npc)
        self.assertNotIn("IsPlayerTeammate", self.npc)
        self.assertNotIn("Follower", self.npc)

    def test_npc_runtime_is_memory_only_and_shared_data_is_reused(self) -> None:
        self.assertIn("std::unordered_map<RE::FormID, RuntimeState> states", self.npc)
        self.assertIn("SaveNpcSharedOverride", self.manager)
        self.assertIn("OverrideScope::MakeScopedKey", self.manager)
        self.assertNotRegex(self.npc, r"npcOverrides|NpcOverride|CoSave|co-save ledger")
        self.assertNotIn("SaveGame", self.npc)
        self.assertNotIn("SaveOverridesLocked", self.npc)
        self.assertIn("lastApplied", self.npc)

    def test_event_sources_and_bounded_scheduler(self) -> None:
        for token in (
            "TESEquipEvent",
            "TESObjectLoadedEvent",
            "TESInitScriptEvent",
            "MenuOpenCloseEvent",
            "CrosshairRefEvent",
            "NiNodeUpdateEvent",
            "InputEvent",
        ):
            with self.subTest(token=token):
                self.assertIn(token, self.npc)
        self.assertIn("kDebounce = std::chrono::milliseconds(1500)", self.npc)
        self.assertIn("kPeriodicScan = std::chrono::milliseconds(5000)", self.npc)
        self.assertIn("generation", self.npc)
        self.assertIn("condition_variable", self.npc)
        self.assertIn("mainTaskQueued", self.npc)
        self.assertNotIn("std::this_thread::sleep_for", self.npc)

    def test_input_event_loop_follows_the_next_link(self) -> None:
        self.assertIn(
            "for (auto* event = *a_events; event != nullptr; event = event->next)",
            self.npc,
        )
        self.assertNotIn("++a_events", self.npc)
        self.assertNotIn("++event", self.npc)
        self.assertNotIn(
            "for (auto event = a_events; *event != nullptr; ++event)",
            self.npc,
        )

    def test_player_paths_and_npc_paths_are_separated(self) -> None:
        self.assertNotIn("AutoCalibrateCurrent", self.npc)
        self.assertNotIn("ShapeFit", self.npc)
        self.assertNotIn("Clipping::Runtime", self.npc)
        self.assertNotIn("RequestMaskPainter", self.npc)
        self.assertIn("if (playerActor)", self.skee)
        self.assertIn("QueueNpcModelUpdate", self.skee)
        self.assertIn("QueueNpcModelUpdate", self.npc)

    def test_hotkey_capture_uses_menu_input_callback_and_writes_dik(self) -> None:
        compatibility_header = read("src/MenuFrameworkCompatibility.h")
        compatibility = read("src/MenuFrameworkCompatibility.cpp")
        self.assertIn("RegisterInputEvent(", compatibility_header)
        self.assertIn('"RegisterInpoutEvent"', compatibility)
        self.assertIn(
            "MenuFrameworkCompatibility::RegisterInputEvent(",
            self.npc,
        )
        self.assertIn("OnMenuInputEvent", self.npc)
        self.assertIn("HandleHotkeyCaptureInput", self.npc)
        self.assertIn("button->GetIDCode()", self.npc)
        self.assertIn("SetNpcWorkbenchHotkey(keyCode)", self.npc)
        self.assertIn(
            "return HandleHotkeyCaptureInput(a_event);",
            self.npc,
        )
        self.assertIn(
            "bool __stdcall OnMenuFrameworkInput(RE::InputEvent* a_event)",
            self.npc,
        )

    def test_workbench_is_hotkey_bound_and_never_falls_back_to_player(self) -> None:
        self.assertIn("struct Session", self.npc)
        self.assertIn("sessionToken", self.npc_header)
        self.assertIn("StartSession", self.npc)
        self.assertIn("EndSessionOnMain", self.npc)
        self.assertIn("target_changed", self.npc)
        self.assertIn("target_invalid", self.npc)
        self.assertIn("window->IsOpen.store(true)", self.npc)
        self.assertIn("GetWorkbenchView()", self.menu)
        self.assertIn("RequestSave()", self.menu)
        self.assertIn("RequestClose()", self.menu)
        self.assertNotIn("IsPlayerTeammate", self.npc)

    def test_settings_ui_hotkey_capture_and_safe_uninstall_hooks(self) -> None:
        self.assertIn('"settings.npc_enable"', self.menu)
        self.assertIn('"settings.npc_hotkey_bind"', self.menu)
        self.assertIn("BeginHotkeyCapture", self.menu)
        self.assertIn("SetNpcWorkbenchHotkey", self.manager)
        self.assertIn("OnSettingsChanged", self.manager)
        self.assertIn("OnSafeUninstall", self.npc_header)
        self.assertIn("NpcAdaptation::Register()", self.main)
        self.assertIn("OnPostLoadGame(success)", self.main)
        self.assertIn("OnNewGame()", self.main)
        self.assertIn("CleanupAll", self.npc)
        self.assertIn("GetManagedMorphNames", self.npc)

    def test_npc_localization_keys_exist_in_both_languages(self) -> None:
        keys = set()
        for path in ("data/localization/zh-CN.json", "data/localization/en.json"):
            data = json.loads(read(path))
            keys.add(frozenset(k for k in data["strings"] if k.startswith(("npc.", "settings.npc_", "activity.npc."))))
        self.assertEqual(len(keys), 1)
        localized = next(iter(keys))
        self.assertIn("settings.npc_enable", localized)
        self.assertIn("npc.workbench.title", localized)
        self.assertIn("npc.hud.no_target", localized)
        self.assertIn("npc.status.manual_required", localized)


if __name__ == "__main__":
    unittest.main()
