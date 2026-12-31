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

#include "pch.h"

#include "MenuFrameworkCompatibility.h"

#include <array>

namespace {

using GetMenuFrameworkAPIVersionFunction = std::uint32_t (*)();
using GetMenuFrameworkVersionFunction = float (*)();
using AddSectionItemFunction =
    void (*)(const char*, SKSEMenuFramework::Model::RenderFunction);
using RenameSectionFunction = bool (*)(const char*, const char*);
using GetMainWindowFunction =
    SKSEMenuFramework::Model::WindowInterface* (*)();
using RegisterEventPriorityFunction =
    std::int64_t (*)(SKSEMenuFramework::Model::EventCallback, float);
using RegisterEventFunction =
    std::int64_t (*)(SKSEMenuFramework::Model::EventCallback);
using RegisterInputEventFunction =
    std::int64_t (*)(SKSEMenuFramework::Model::InputEventCallback);

// These are the framework and ImGui exports actually reached by the current
// menu renderers. Registering only after all of them resolve prevents a legacy
// or partially packaged framework from turning missing symbols into a crash.
constexpr auto kRequiredExports = std::to_array<std::string_view>({
    "AddSectionItem",
    "igBeginChild_Str",
    "igBeginDisabled",
    "igBeginTable",
    "igBeginTooltip",
    "igButton",
    "igCalcTextSize",
    "igCheckbox",
    "igCombo_Str_arr",
    "igEndChild",
    "igEndDisabled",
    "igEndTable",
    "igEndTooltip",
    "igGetContentRegionAvail",
    "igGetFontSize",
    "igGetStyle",
    "igInputText",
    "igIsItemHovered",
    "igPopStyleColor",
    "igPopStyleVar",
    "igPopTextWrapPos",
    "igPushStyleColor_Vec4",
    "igPushStyleVar_Vec2",
    "igPushTextWrapPos",
    "igSameLine",
    "igSeparator",
    "igSeparatorText",
    "igSetNextItemWidth",
    "igSliderFloat",
    "igSpacing",
    "igTableHeadersRow",
    "igTableNextRow",
    "igTableSetColumnIndex",
    "igTableSetupColumn",
    "igTableSetupScrollFreeze",
    "igTextColoredV",
    "igTextDisabledV",
    "igTextUnformatted",
    "igTextV",
    "igTextWrappedV",
});

constexpr auto kPainterExports = std::to_array<std::string_view>({
    "igGetCursorScreenPos",
    "igGetIO",
    "igGetMousePos",
    "igGetWindowDrawList",
    "igInvisibleButton",
    "igIsItemActive",
    "igIsMouseClicked_Bool",
    "igIsMouseDown_Nil",
    "igIsMouseReleased_Nil",
    "ImDrawList_AddCircle",
    "ImDrawList_AddLine",
    "ImDrawList_AddRectFilled",
    "ImDrawList_AddTriangleFilled",
    "ImDrawList_PopClipRect",
    "ImDrawList_PushClipRect",
});

[[nodiscard]] auto Resolve(HMODULE a_module, std::string_view a_name) -> FARPROC
{
    if (a_module == nullptr || a_name.empty()) {
        return nullptr;
    }
    return GetProcAddress(a_module, std::string{a_name}.c_str());
}

template <class T>
[[nodiscard]] auto Resolve(HMODULE a_module, std::string_view a_name) -> T
{
    return reinterpret_cast<T>(Resolve(a_module, a_name));
}

}  // namespace

namespace CosAdaptive::MenuFrameworkCompatibility {

auto Capabilities::CanRegisterMenu() const noexcept -> bool
{
    return state == State::kLegacyCompatible ||
           state == State::kApiCompatible ||
           state == State::kNewerApiCompatible;
}

auto Capabilities::IsLegacyMode() const noexcept -> bool
{
    return state == State::kLegacyCompatible;
}

auto Capabilities::StateName() const noexcept -> std::string_view
{
    switch (state) {
        case State::kUnavailable:
            return "unavailable";
        case State::kMissingRequiredExports:
            return "missing-required-exports";
        case State::kLegacyCompatible:
            return "legacy-compatible";
        case State::kApiCompatible:
            return "api-compatible";
        case State::kNewerApiCompatible:
            return "newer-api-compatible";
        default:
            return "unknown";
    }
}

auto Capabilities::StatusSignature() const -> std::string
{
    return std::format(
            "{}|module={}|file={}|apiExport={}|api={}|missing={}|rename={}|window={}"
            "|eventPriority={}|event={}|painter={}|painterMissing={}",
        StateName(),
        module != nullptr,
        dllFilePresent,
        apiVersionExported,
        apiVersion,
        MissingExportsSummary(),
        renameSection,
        getMainWindow,
        registerEventPriority,
        registerEvent,
        painterAvailable,
        MissingPainterExportsSummary());
}

auto Capabilities::MissingExportsSummary() const -> std::string
{
    if (missingRequiredExports.empty()) {
        return "none";
    }

    std::string result;
    constexpr std::size_t kReportedLimit = 8;
    const auto count = std::min(missingRequiredExports.size(), kReportedLimit);
    for (std::size_t index = 0; index < count; ++index) {
        if (!result.empty()) {
            result += ", ";
        }
        result += missingRequiredExports[index];
    }
    if (missingRequiredExports.size() > count) {
        result += std::format(", +{} more", missingRequiredExports.size() - count);
    }
    return result;
}

auto Capabilities::MissingPainterExportsSummary() const -> std::string
{
    if (missingPainterExports.empty())
    {
        return "none";
    }
    std::string result;
    constexpr std::size_t kReportedLimit = 8;
    const auto count =
        std::min(missingPainterExports.size(), kReportedLimit);
    for (std::size_t index = 0; index < count; ++index)
    {
        if (!result.empty())
        {
            result += ", ";
        }
        result += missingPainterExports[index];
    }
    if (missingPainterExports.size() > count)
    {
        result += std::format(
            ", +{} more",
            missingPainterExports.size() - count);
    }
    return result;
}

auto Probe() -> Capabilities
{
    Capabilities result;
    result.module = GetModuleHandleW(L"SKSEMenuFramework");
    result.dllFilePresent =
        GetFileAttributesW(L"Data\\SKSE\\Plugins\\SKSEMenuFramework.dll") !=
        INVALID_FILE_ATTRIBUTES;

    if (result.module == nullptr) {
        return result;
    }

    for (const auto exportName : kRequiredExports) {
        if (Resolve(result.module, exportName) == nullptr) {
            result.missingRequiredExports.emplace_back(exportName);
        }
    }
    for (const auto exportName : kPainterExports) {
        if (Resolve(result.module, exportName) == nullptr) {
            result.missingPainterExports.emplace_back(exportName);
        }
    }

    result.addSectionItem =
        Resolve(result.module, "AddSectionItem") != nullptr;
    result.renameSection =
        Resolve(result.module, "RenameSection") != nullptr;
    result.getMainWindow =
        Resolve(result.module, "GetMainWindow") != nullptr;
    result.registerEventPriority =
        Resolve(result.module, "RegisterEventPriority") != nullptr;
    result.registerEvent =
        Resolve(result.module, "RegisterEvent") != nullptr;
    result.painterAvailable =
        result.missingPainterExports.empty();

    if (!result.missingRequiredExports.empty()) {
        result.state = State::kMissingRequiredExports;
        return result;
    }

    if (const auto getApiVersion =
            Resolve<GetMenuFrameworkAPIVersionFunction>(
                result.module,
                "GetMenuFrameworkAPIVersion");
        getApiVersion != nullptr) {
        result.apiVersionExported = true;
        result.apiVersion = getApiVersion();
    }

    if (const auto getFrameworkVersion =
            Resolve<GetMenuFrameworkVersionFunction>(
                result.module,
                "GetMenuFrameworkVersion");
        getFrameworkVersion != nullptr) {
        result.reportedFrameworkVersionExported = true;
        result.reportedFrameworkVersion = getFrameworkVersion();
    }

    if (!result.apiVersionExported || result.apiVersion == 0) {
        result.state = State::kLegacyCompatible;
    } else if (result.apiVersion == 1) {
        result.state = State::kApiCompatible;
    } else {
        result.state = State::kNewerApiCompatible;
    }
    return result;
}

auto AddSectionItem(
    std::string_view a_path,
    SKSEMenuFramework::Model::RenderFunction a_renderer) -> bool
{
    const auto function = Resolve<AddSectionItemFunction>(
        GetModuleHandleW(L"SKSEMenuFramework"),
        "AddSectionItem");
    if (function == nullptr || a_path.empty() || a_renderer == nullptr) {
        return false;
    }

    const std::string path{a_path};
    function(path.c_str(), a_renderer);
    return true;
}

auto RenameSection(
    std::string_view a_path,
    std::string_view a_newName) -> bool
{
    const auto function = Resolve<RenameSectionFunction>(
        GetModuleHandleW(L"SKSEMenuFramework"),
        "RenameSection");
    if (function == nullptr || a_path.empty() || a_newName.empty()) {
        return false;
    }

    const std::string path{a_path};
    const std::string newName{a_newName};
    return function(path.c_str(), newName.c_str());
}

auto GetMainWindow() -> SKSEMenuFramework::Model::WindowInterface*
{
    const auto function = Resolve<GetMainWindowFunction>(
        GetModuleHandleW(L"SKSEMenuFramework"),
        "GetMainWindow");
    return function != nullptr ? function() : nullptr;
}

auto RegisterMenuEvent(
    SKSEMenuFramework::Model::EventCallback a_callback) -> bool
{
    if (a_callback == nullptr) {
        return false;
    }

    const auto module = GetModuleHandleW(L"SKSEMenuFramework");
    if (const auto priorityFunction =
            Resolve<RegisterEventPriorityFunction>(
                module,
                "RegisterEventPriority");
        priorityFunction != nullptr) {
        priorityFunction(a_callback, 0.0F);
        return true;
    }

    if (const auto legacyFunction =
            Resolve<RegisterEventFunction>(module, "RegisterEvent");
        legacyFunction != nullptr) {
        legacyFunction(a_callback);
        return true;
    }

    return false;
}

auto RegisterInputEvent(
    SKSEMenuFramework::Model::InputEventCallback a_callback) -> bool
{
    if (a_callback == nullptr) {
        return false;
    }
    const auto function = Resolve<RegisterInputEventFunction>(
        GetModuleHandleW(L"SKSEMenuFramework"),
        "RegisterInpoutEvent");
    if (function == nullptr) {
        return false;
    }
    function(a_callback);
    return true;
}

}  // namespace CosAdaptive::MenuFrameworkCompatibility
