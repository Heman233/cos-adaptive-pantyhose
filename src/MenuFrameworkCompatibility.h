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

#include <SKSEMenuFramework.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace CosAdaptive::MenuFrameworkCompatibility {

enum class State {
    kUnavailable,
    kMissingRequiredExports,
    kLegacyCompatible,
    kApiCompatible,
    kNewerApiCompatible,
};

struct Capabilities {
    State state = State::kUnavailable;
    HMODULE module = nullptr;
    bool dllFilePresent = false;
    bool apiVersionExported = false;
    std::uint32_t apiVersion = 0;
    bool reportedFrameworkVersionExported = false;
    float reportedFrameworkVersion = 0.0F;
    bool addSectionItem = false;
    bool renameSection = false;
    bool getMainWindow = false;
    bool registerEventPriority = false;
    bool registerEvent = false;
    bool painterAvailable = false;
    std::vector<std::string_view> missingRequiredExports;
    std::vector<std::string_view> missingPainterExports;

    [[nodiscard]] auto CanRegisterMenu() const noexcept -> bool;
    [[nodiscard]] auto IsLegacyMode() const noexcept -> bool;
    [[nodiscard]] auto StateName() const noexcept -> std::string_view;
    [[nodiscard]] auto StatusSignature() const -> std::string;
    [[nodiscard]] auto MissingExportsSummary() const -> std::string;
    [[nodiscard]] auto MissingPainterExportsSummary() const -> std::string;
};

[[nodiscard]] auto Probe() -> Capabilities;

[[nodiscard]] auto AddSectionItem(
    std::string_view a_path,
    SKSEMenuFramework::Model::RenderFunction a_renderer) -> bool;

[[nodiscard]] auto RenameSection(
    std::string_view a_path,
    std::string_view a_newName) -> bool;

[[nodiscard]] auto GetMainWindow() -> SKSEMenuFramework::Model::WindowInterface*;

[[nodiscard]] auto RegisterMenuEvent(
    SKSEMenuFramework::Model::EventCallback a_callback) -> bool;

[[nodiscard]] auto RegisterInputEvent(
    SKSEMenuFramework::Model::InputEventCallback a_callback) -> bool;

}  // namespace CosAdaptive::MenuFrameworkCompatibility
