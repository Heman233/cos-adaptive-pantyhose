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
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace RE {
class Actor;
}

class IBodyMorphInterface;

namespace CosAdaptive {

class SKEEIntegration {
public:
    SKEEIntegration() = default;
    SKEEIntegration(const SKEEIntegration&) = delete;
    SKEEIntegration(SKEEIntegration&&) = delete;
    auto operator=(const SKEEIntegration&) -> SKEEIntegration& = delete;
    auto operator=(SKEEIntegration&&) -> SKEEIntegration& = delete;

    static auto GetSingleton() -> SKEEIntegration&;

    void Initialize();
    [[nodiscard]] auto IsAvailable() const noexcept -> bool;

    void SetAbsolute(RE::Actor& a_actor, std::string_view a_morphName, float a_value);
    // Removes only this plugin's namespace key; known legacy-provider keys stay untouched.
    void ClearOwnNamespace(RE::Actor& a_actor, std::string_view a_morphName);
    [[nodiscard]] auto GetNamespacedMorphValue(RE::Actor& a_actor,
                                               std::string_view a_morphName) const
        -> std::optional<float>;
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
    [[nodiscard]] auto GetBodyMorphVersion() const noexcept -> std::uint32_t;
    [[nodiscard]] auto GetAggregateMorphValue(RE::Actor& a_actor,
                                              std::string_view a_morphName) const
        -> std::optional<float>;
    [[nodiscard]] auto GetMorphKeyValues(RE::Actor& a_actor,
                                         std::string_view a_morphName) const
        -> std::vector<std::pair<std::string, float>>;
#endif
    [[nodiscard]] bool QueueModelUpdate(
        RE::Actor& a_actor,
        bool a_refreshCanvasAfterMorph = false,
        bool a_requestRuntimeAfterMorph = false,
        std::uint64_t a_autoCalibrationTransaction = 0,
        bool a_reapplySavedShapeFitAfterMorph = false,
        std::uint64_t a_autoCalibrationFlatCaptureRequest = 0);
    // NPC callers never trigger player-only Shape Fit, canvas, or calibration callbacks.
    [[nodiscard]] bool QueueNpcModelUpdate(RE::Actor& a_actor);

private:
    IBodyMorphInterface* m_bodyMorph = nullptr;
};

}  // namespace CosAdaptive
