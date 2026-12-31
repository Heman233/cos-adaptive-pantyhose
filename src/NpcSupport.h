/*
 * Adjustable Pantyhose
 * Copyright (C) 2026 Cos Adaptive Pantyhose contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace RE {
class Actor;
class InputEvent;
class TESObjectREFR;
}  // namespace RE

namespace CosAdaptive::NpcAdaptation {

struct WorkbenchChannel {
    std::string name;
    float value = 0.0F;
    float minValue = -3.0F;
    float maxValue = 2.0F;
};

struct WorkbenchView {
    bool valid = false;
    std::uint32_t actorId = 0;
    std::string actorName;
    std::uint64_t sessionToken = 0;
    std::string profileId;
    std::string profileName;
    std::string stockingName;
    std::string shoeName;
    std::string source;
    std::string status;
    std::string reason;
    std::string message;
    bool profileVerified = false;
    bool manualRequired = false;
    bool hasShoe = false;
    bool previewDirty = false;
    bool previewActive = false;
    bool savePending = false;
    bool saveFailed = false;
    bool playerUiSuppressed = false;
    float heelElevation = 0.0F;
    std::vector<WorkbenchChannel> channels;
};

// First experimental NPC slice: automatic Morph adaptation, shared manual
// calibration, and the crosshair hotkey workbench. 3D canvas and manual mask
// runtime integration are intentionally not part of this module.
class Service {
public:
    static auto GetSingleton() -> Service&;

    Service(const Service&) = delete;
    Service(Service&&) = delete;
    auto operator=(const Service&) -> Service& = delete;
    auto operator=(Service&&) -> Service& = delete;
    ~Service();

    void Start();
    void OnPostLoadGame(bool a_success);
    void OnNewGame();
    void OnEquip(RE::Actor* a_actor, bool a_equipped);
    void OnObjectLoaded(RE::FormID a_formId, bool a_loaded);
    void OnInitScript(RE::TESObjectREFR* a_ref);
    void OnNiNodeUpdate(RE::TESObjectREFR* a_ref);
    void OnMenuOpenClose(std::string_view a_menuName, bool a_opening);
    void OnCrosshairRef(RE::TESObjectREFR* a_ref);
    [[nodiscard]] auto OnInputEvent(RE::InputEvent* const* a_events) -> bool;
    [[nodiscard]] auto OnMenuInputEvent(RE::InputEvent* a_event) -> bool;

    [[nodiscard]] auto IsCapturingHotkey() const -> bool;
    void BeginHotkeyCapture();
    void CancelHotkeyCapture();

    void OnMenuOpened();
    void OnMenuClosed();
    void OnSettingsChanged();
    void OnSafeUninstall();

    [[nodiscard]] auto HasActiveSession() const -> bool;
    [[nodiscard]] auto GetWorkbenchView() -> WorkbenchView;
    void PreviewChannel(std::string_view a_channel, float a_value);
    void ResetPreview();
    void RequestSave();
    void RequestClose();

private:
    Service();
    [[nodiscard]] auto HandleHotkeyCaptureInput(RE::InputEvent* a_event) -> bool;
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

// Registers the first NPC slice's event sinks and starts its bounded scheduler.
void Register();

}  // namespace CosAdaptive::NpcAdaptation
