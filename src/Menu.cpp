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

#include "Menu.h"

#include "CosAdaptive.h"
#include "Localization.h"
#include "MenuFrameworkCompatibility.h"
#include "NpcSupport.h"

#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
#include "UnknownShoeClipping/ClippingRuntime.h"
#include "UnknownShoeClipping/MaskPainterSaveFlow.h"
#include "UnknownShoeClipping/MaskPainterMath.h"
#endif

#include <SKSEMenuFramework.h>
#include <chrono>
#include <cstdio>
#include <cstdarg>
#include <limits>

namespace {

using CosAdaptive::Manager;
using CosAdaptive::SettingId;
using CosAdaptive::ShoeRow;
using CosAdaptive::Snapshot;
using CosAdaptive::UnknownShoeStrategy;

bool g_registered = false;
bool g_menuEventRegistered = false;
CosAdaptive::MenuFrameworkCompatibility::Capabilities g_frameworkCapabilities;
std::string g_lastFrameworkStatus;
std::string g_sectionPath;
std::vector<std::pair<std::string, std::string>> g_tabPaths;

#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
auto PainterHasUnsavedMasks() -> bool;
#endif

struct UiDraftState {
    std::string morphEditorKey;
    std::vector<float> morphEditorValues;
    bool morphEditorPending = false;
    bool morphEditorAwaitingPreview = false;
    bool morphDirty = false;

    std::string shapeFitShoeKey;
    int committedShapeFitStrength = -1;
    bool committedShapeFitEnabled = false;
    float pendingShapeFitStrength =
        static_cast<float>(CosAdaptive::kUnknownShoeShapeFitStrengthDefault);
    bool shapeFitDirty = false;

    std::string clippingShoeKey;
    int committedSurfaceStrength = -1;
    int committedToeStrength = -1;
    bool committedIslandCleanup = false;
    std::uint32_t committedSurfaceCurveVersion =
        CosAdaptive::kUnknownShoeClippingSurfaceCurveVersion;
    float pendingSurfaceStrength = static_cast<float>(
        CosAdaptive::kUnknownShoeClippingSurfaceStrengthDefault);
    float pendingToeStrength = static_cast<float>(
        CosAdaptive::kUnknownShoeClippingToeStrengthDefault);
    bool pendingIslandCleanup = false;
    bool clippingDirty = false;

    bool runtimeShapeApplied = false;
    bool runtimeClippingApplied = false;
    bool safeUninstallMode = false;
    bool profileSwitchGuard = false;
    std::uint64_t pendingSaveRequest = 0;
    bool shapeFitSaveKeepOpen = false;
    bool shapeFitSaveSubmitted = false;
    bool saveFailed = false;

    [[nodiscard]] auto HasNonPainterUnsavedDraft() const -> bool {
        return morphDirty ||
               shapeFitDirty ||
               clippingDirty ||
               pendingSaveRequest != 0;
    }

    [[nodiscard]] auto HasUnsavedDraft() const -> bool {
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        return HasNonPainterUnsavedDraft() ||
               PainterHasUnsavedMasks();
#else
        return HasNonPainterUnsavedDraft();
#endif
    }

    bool pendingSafeUninstall = false;
};

UiDraftState g_ui;

#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
struct PainterPartDraft {
    std::vector<std::uint8_t> hidden;
    std::vector<std::uint8_t> keepVisible;
    std::vector<std::uint8_t> committedHidden;
    std::vector<std::uint8_t> committedKeepVisible;
    std::vector<std::vector<std::uint8_t>> undoHidden;
    std::vector<std::vector<std::uint8_t>> undoKeepVisible;
    bool dirty = false;
};

constexpr float kPainterFrontYaw = 3.14159265358979323846F;
constexpr float kPainterFrontPitch = 0.0F;

struct ClipPainterUi {
    enum class Phase {
        idle,
        loading,
        ready,
        failed,
    };
    enum class HintState {
        idle,
        calculating,
        ready,
        failed,
        stale,
    };

    bool open = false;
    Phase phase = Phase::idle;
    HintState hintState = HintState::idle;
    std::uint64_t loadRequest = 0;
    std::uint64_t hintRequest = 0;
    std::uint64_t saveRequest = 0;
    bool saving = false;
    bool morphSaveKeepOpen = false;
    bool morphSaveFollowWithMask = false;
    bool maskSaveAfterHeight = false;
    std::string message;
    std::shared_ptr<const CosAdaptive::Clipping::MaskPainterSession> session;
    std::vector<PainterPartDraft> drafts;
    std::vector<std::vector<std::uint8_t>> suggestedHidden;
    std::vector<std::vector<std::array<std::uint32_t, 2>>> partFeatureEdges;
    std::vector<std::vector<std::int32_t>> mirrorTriangles;
    std::vector<std::array<std::uint32_t, 2>> shoeFeatureEdges;
    int selectedPart = 0;
    float brushPixels = 24.0F;
    bool restoreBrush = false;
    bool symmetry = true;
    bool showHidden = false;
    bool showStockingOutline = true;
    bool showShoeOutline = true;
    bool shoeXray = true;
    bool showHint = true;
    bool showShoe = true;
    bool shoeWireframe = false;
    float shoeAlpha = 0.24F;
    float yaw = kPainterFrontYaw;
    float pitch = kPainterFrontPitch;
    float distance = 180.0F;
    float defaultDistance = 180.0F;
    float modelRadius = 60.0F;
    CosAdaptive::Clipping::Vec3 baseCenter;
    CosAdaptive::Clipping::Vec3 pan;
    bool painting = false;
    ImGuiMCP::ImVec2 lastMouse{ 0.0F, 0.0F };
    CosAdaptive::Clipping::Vec3 lastCameraRight;
    CosAdaptive::Clipping::Vec3 lastCameraUp;
    std::chrono::steady_clock::time_point lastGeometryRefresh{};
    bool pendingFinalGeometryRefresh = false;
    std::chrono::steady_clock::time_point finalGeometryRefreshDeadline{};
    std::string contextKey;
    bool contextMatchesCurrent = true;
    bool geometryStale = false;
    bool confirmDiscard = false;
};

ClipPainterUi g_painter;
std::string g_clipPainterFailedAutoStartContext;
#endif

auto LowerCopy(std::string_view a_value) -> std::string
{
    std::string result{a_value};
    std::ranges::transform(result, result.begin(), [](unsigned char a_char) {
        return static_cast<char>(std::tolower(a_char));
    });
    return result;
}

auto FormatFloat(float a_value) -> std::string
{
    return std::format("{:.3f}", a_value);
}

auto L(std::string_view a_key) -> std::string
{
    return CosAdaptive::Localization::Tr(a_key);
}

void LogFrameworkStatus()
{
    const auto signature = g_frameworkCapabilities.StatusSignature();
    if (signature == g_lastFrameworkStatus) {
        return;
    }
    g_lastFrameworkStatus = signature;

    using CosAdaptive::MenuFrameworkCompatibility::State;
    switch (g_frameworkCapabilities.state) {
        case State::kUnavailable:
            if (g_frameworkCapabilities.dllFilePresent) {
                logger::warn(
                    "SKSE Menu Framework DLL is present but was not loaded; menu "
                    "registration skipped. Check skse64.log for dependency or runtime "
                    "load failure");
            } else {
                logger::warn(
                    "SKSE Menu Framework is not loaded; automatic matching remains "
                    "available, but the menu and unknown-shoe calibration are unavailable");
            }
            return;
        case State::kMissingRequiredExports:
            logger::warn(
                "SKSE Menu Framework is loaded but lacks required menu exports: {}; "
                "registration skipped to avoid calling missing functions",
                g_frameworkCapabilities.MissingExportsSummary());
            return;
        case State::kLegacyCompatible:
            logger::info(
                "SKSE Menu Framework legacy compatibility mode enabled "
                "(API export={}, reported version={}); core menu exports are available",
                g_frameworkCapabilities.apiVersionExported ? "yes" : "no",
                g_frameworkCapabilities.reportedFrameworkVersionExported
                    ? std::format("{:.2f}",
                                  g_frameworkCapabilities.reportedFrameworkVersion)
                    : "unknown");
            break;
        case State::kApiCompatible:
            logger::info(
                "SKSE Menu Framework API {} detected; menu capability probe passed",
                g_frameworkCapabilities.apiVersion);
            break;
        case State::kNewerApiCompatible:
            logger::warn(
                "SKSE Menu Framework reports newer API {}; registering through the "
                "verified backward-compatible capability surface",
                g_frameworkCapabilities.apiVersion);
            break;
        default:
            logger::warn("SKSE Menu Framework capability state is unknown");
            return;
    }

    if (!g_frameworkCapabilities.renameSection ||
        !g_frameworkCapabilities.getMainWindow ||
        (!g_frameworkCapabilities.registerEventPriority &&
         !g_frameworkCapabilities.registerEvent)) {
        logger::info(
            "SKSE Menu Framework compatibility degradation: rename={}, "
            "mainWindow={}, menuEvent={}",
            g_frameworkCapabilities.renameSection,
            g_frameworkCapabilities.getMainWindow,
            g_frameworkCapabilities.registerEventPriority ||
                g_frameworkCapabilities.registerEvent);
    }
}

void TextWrappedUnformatted(std::string_view a_text)
{
    ImGuiMCP::TextWrapped("%.*s",
                          static_cast<int>(a_text.size()),
                          a_text.data());
}

void TextDisabledWrapped(const char* a_format, ...)
{
    va_list args;
    va_start(args, a_format);
    ImGuiMCP::PushTextWrapPos(0.0F);
    ImGuiMCP::TextDisabledV(a_format, args);
    ImGuiMCP::PopTextWrapPos();
    va_end(args);
}

void TextColoredWrapped(const ImGuiMCP::ImVec4& a_color,
                        const char* a_format,
                        ...)
{
    va_list args;
    va_start(args, a_format);
    ImGuiMCP::PushTextWrapPos(0.0F);
    ImGuiMCP::TextColoredV(a_color, a_format, args);
    ImGuiMCP::PopTextWrapPos();
    va_end(args);
}

auto YesNo(bool a_value) -> std::string
{
    return L(a_value ? "common.yes" : "common.no");
}

void ShowWrappedTooltip(std::string_view a_text)
{
    if (a_text.empty() || !ImGuiMCP::BeginTooltip()) {
        return;
    }
    ImGuiMCP::PushTextWrapPos(ImGuiMCP::GetFontSize() * 32.0F);
    TextWrappedUnformatted(a_text);
    ImGuiMCP::PopTextWrapPos();
    ImGuiMCP::EndTooltip();
}

void TextWrappedWithTooltip(std::string_view a_text,
                            std::string_view a_tooltip = {})
{
    TextWrappedUnformatted(a_text);
    if (ImGuiMCP::IsItemHovered()) {
        ShowWrappedTooltip(a_tooltip.empty() ? a_text : a_tooltip);
    }
}

struct ActionFlow {
    bool hasItem = false;
    float availableWidth = 0.0F;
    float usedWidth = 0.0F;
};

auto CompactButtonWidth(std::string_view a_label) -> float
{
    const auto* style = ImGuiMCP::GetStyle();
    const auto horizontalPadding = style->FramePadding.x + 3.0F;
    if (const auto idSeparator = a_label.find("##");
        idSeparator != std::string_view::npos) {
        a_label = a_label.substr(0, idSeparator);
    }
    return ImGuiMCP::CalcTextSize(
               a_label.data(),
               a_label.data() + a_label.size())
               .x +
           horizontalPadding * 2.0F;
}

auto DrawCompactButton(ActionFlow& a_flow,
                       const std::string& a_label,
                       std::string_view a_tooltip = {},
                       bool a_enabled = true) -> bool
{
    const auto* style = ImGuiMCP::GetStyle();
    const auto width = CompactButtonWidth(a_label);
    const auto gap = style->ItemSpacing.x;
    if (!a_flow.hasItem) {
        a_flow.availableWidth = ImGuiMCP::GetContentRegionAvail().x;
        a_flow.usedWidth = width;
        a_flow.hasItem = true;
    } else if (a_flow.usedWidth + gap + width <= a_flow.availableWidth) {
        ImGuiMCP::SameLine();
        a_flow.usedWidth += gap + width;
    } else {
        a_flow.usedWidth = width;
    }

    const auto horizontalPadding = style->FramePadding.x + 3.0F;
    const auto verticalPadding = std::max(3.0F, style->FramePadding.y - 1.0F);
    ImGuiMCP::PushStyleVar(
        ImGuiMCP::ImGuiStyleVar_FramePadding,
        ImGuiMCP::ImVec2(horizontalPadding, verticalPadding));
    ImGuiMCP::BeginDisabled(!a_enabled);
    const auto clicked =
        ImGuiMCP::Button(a_label.c_str(), ImGuiMCP::ImVec2(width, 0.0F));
    ImGuiMCP::EndDisabled();
    ImGuiMCP::PopStyleVar();

    if (ImGuiMCP::IsItemHovered(
            ImGuiMCP::ImGuiHoveredFlags_AllowWhenDisabled)) {
        ShowWrappedTooltip(a_tooltip);
    }
    return clicked && a_enabled;
}

void DrawStrengthLabel(std::string_view a_id,
                       std::string_view a_label,
                       int a_value)
{
    const auto tableFlags =
        ImGuiMCP::ImGuiTableFlags_SizingStretchProp |
        ImGuiMCP::ImGuiTableFlags_NoSavedSettings;
    if (ImGuiMCP::BeginTable(
            std::string{a_id}.c_str(),
            2,
            tableFlags)) {
        ImGuiMCP::TableSetupColumn(
            "##strength-label",
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.0F);
        ImGuiMCP::TableSetupColumn(
            "##strength-value",
            ImGuiMCP::ImGuiTableColumnFlags_WidthFixed,
            112.0F);
        ImGuiMCP::TableNextRow();
        ImGuiMCP::TableSetColumnIndex(0);
        TextWrappedUnformatted(a_label);
        ImGuiMCP::TableSetColumnIndex(1);
        const auto suffix = a_value == 0
                                ? std::format(" · {}", L("common.off"))
                                : std::string{};
        ImGuiMCP::Text("%d%%%s", a_value, suffix.c_str());
        ImGuiMCP::EndTable();
    }
}

auto DrawLabeledSlider(const char* a_id,
                       std::string_view a_label,
                       float* a_value,
                       float a_min,
                       float a_max,
                       const char* a_value_format) -> bool
{
    const auto tableId = std::format("{}-label", a_id);
    const auto tableFlags =
        ImGuiMCP::ImGuiTableFlags_SizingStretchProp |
        ImGuiMCP::ImGuiTableFlags_NoSavedSettings;
    if (ImGuiMCP::BeginTable(tableId.c_str(), 2, tableFlags)) {
        ImGuiMCP::TableSetupColumn(
            "##slider-label",
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.0F);
        ImGuiMCP::TableSetupColumn(
            "##slider-value",
            ImGuiMCP::ImGuiTableColumnFlags_WidthFixed,
            112.0F);
        ImGuiMCP::TableNextRow();
        ImGuiMCP::TableSetColumnIndex(0);
        TextWrappedUnformatted(a_label);
        ImGuiMCP::TableSetColumnIndex(1);
        char valueText[64]{};
        std::snprintf(
            valueText,
            sizeof(valueText),
            a_value_format,
            static_cast<double>(*a_value));
        const std::string_view valueView{ valueText };
        const auto valueWidth = ImGuiMCP::CalcTextSize(
                                    valueView.data(),
                                    valueView.data() + valueView.size())
                                    .x;
        const auto room = ImGuiMCP::GetContentRegionAvail().x;
        if (room > valueWidth) {
            ImGuiMCP::SetCursorPosX(
                ImGuiMCP::GetCursorPosX() + room - valueWidth);
        }
        ImGuiMCP::Text("%s", valueText);
        ImGuiMCP::EndTable();
    }
    ImGuiMCP::SetNextItemWidth(
        std::max(120.0F, ImGuiMCP::GetContentRegionAvail().x));
    return ImGuiMCP::SliderFloat(
        a_id,
        a_value,
        a_min,
        a_max,
        a_value_format);
}

auto ChannelDisplayName(std::string_view a_name) -> std::string
{
    if (LowerCopy(a_name) == "noheel") {
        return L("channel.noheel");
    }
    return std::string{a_name};
}

auto FootStateDisplay(float a_value) -> std::string
{
    if (a_value <= 0.125F) {
        return L("foot.flat");
    }
    if (a_value <= 0.375F) {
        return L("foot.low");
    }
    if (a_value <= 0.750F) {
        return L("foot.mid");
    }
    if (a_value <= 1.125F) {
        return L("foot.high");
    }
    return L("foot.custom");
}

auto StrategyDisplay(UnknownShoeStrategy a_strategy) -> std::string
{
    switch (a_strategy) {
        case UnknownShoeStrategy::kManualRequired:
            return L("strategy.manual");
        case UnknownShoeStrategy::kTreatAsFlat:
            return L("strategy.flat");
        case UnknownShoeStrategy::kTreatAsHigh:
            return L("strategy.high");
        case UnknownShoeStrategy::kPreserveLast:
            return L("strategy.preserve");
        default:
            return L("strategy.unresolved");
    }
}

auto SourceDisplay(std::string_view a_source) -> std::string
{
    if (a_source == "内置数据") {
        return L("shoes.filter.builtin");
    }
    if (a_source == "玩家覆盖" || a_source == "玩家校准") {
        return L("shoes.filter.player");
    }
    if (a_source == "外部注册") {
        return L("shoes.filter.external");
    }
    if (a_source == "玩家鞋履数据") {
        return L("shoes.filter.player");
    }
    if (a_source == "内置数据（覆盖停用）") {
        return std::format("{} ({})", L("shoes.filter.builtin"), L("common.disabled"));
    }
    const auto sourceKey = std::format("resolution.source.{}", a_source);
    const auto translatedSource = L(sourceKey);
    if (translatedSource != sourceKey) {
        return translatedSource;
    }
    return std::string{a_source};
}

auto ProfileDisplayName(std::string_view a_id, std::string_view a_name) -> std::string
{
    if (a_id == "cos-caenarvon") {
        return L("profile.cos_caenarvon.name");
    }
    return std::string{a_name};
}

void CloseMainWindow()
{
    if (auto* window = CosAdaptive::MenuFrameworkCompatibility::GetMainWindow();
        window != nullptr) {
        window->IsOpen.store(false);
    }
}

void PollPendingMorphSave(Manager& a_manager)
{
    if (g_ui.pendingSaveRequest == 0) {
        return;
    }
    bool succeeded = false;
    if (!a_manager.GetSaveResult(
            g_ui.pendingSaveRequest,
            succeeded)) {
        return;
    }
    bool keepOpen = false;
    bool followWithMask = false;
    const bool savedShapeFit =
        g_ui.shapeFitDirty ||
        g_ui.shapeFitSaveSubmitted;
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    keepOpen =
        (g_painter.open && g_painter.morphSaveKeepOpen) ||
        g_ui.shapeFitSaveKeepOpen;
    followWithMask =
        keepOpen && g_painter.morphSaveFollowWithMask;
#endif
    g_ui.pendingSaveRequest = 0;
    g_ui.shapeFitSaveKeepOpen = false;
    g_ui.shapeFitSaveSubmitted = false;
    g_ui.saveFailed = !succeeded;
    if (succeeded && g_ui.shapeFitDirty) {
        g_ui.shapeFitDirty = false;
        g_ui.committedShapeFitStrength =
            static_cast<int>(
                g_ui.pendingShapeFitStrength + 0.5F);
        g_ui.committedShapeFitEnabled =
            g_ui.committedShapeFitStrength > 0;
    }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    if (keepOpen) {
        g_painter.morphSaveKeepOpen = false;
        g_painter.morphSaveFollowWithMask = false;
        if (succeeded) {
            if (followWithMask) {
                g_painter.maskSaveAfterHeight = true;
            } else {
                g_painter.message =
                    L(savedShapeFit ?
                          "mask_painter.adjustment_saved_stays_open" :
                          "mask_painter.height_saved_stays_open");
            }
        } else {
            g_painter.message =
                L("mask_painter.height_or_shape_fit_save_failed");
        }
    }
#endif
    if (succeeded && !keepOpen) {
        CloseMainWindow();
    }
}

void RefreshSectionLabels()
{
    if (g_sectionPath.empty()) {
        return;
    }
    if (!g_frameworkCapabilities.renameSection) {
        return;
    }

    for (auto& [path, key] : g_tabPaths) {
        const auto label = L(key);
        if (!CosAdaptive::MenuFrameworkCompatibility::RenameSection(path, label)) {
            logger::warn("Could not rename menu section '{}' to '{}'", path, label);
            continue;
        }
        path = std::format("{}/{}", g_sectionPath, label);
    }

    const auto rootLabel = L("app.title");
    if (rootLabel != g_sectionPath) {
        if (CosAdaptive::MenuFrameworkCompatibility::RenameSection(
                g_sectionPath, rootLabel)) {
            const auto oldPrefix = g_sectionPath + "/";
            g_sectionPath = rootLabel;
            const auto newPrefix = g_sectionPath + "/";
            for (auto& [path, key] : g_tabPaths) {
                if (path.starts_with(oldPrefix)) {
                    path = newPrefix + path.substr(oldPrefix.size());
                }
            }
        } else {
            logger::warn("Could not rename menu root '{}' to '{}'", g_sectionPath, rootLabel);
        }
    }
}

auto SourceMatches(const ShoeRow& a_row, int a_sourceFilter) -> bool
{
    switch (a_sourceFilter) {
        case 1:
            return a_row.source.starts_with("内置");
        case 2:
            return a_row.source.starts_with("玩家");
        case 3:
            return a_row.source.starts_with("外部");
        default:
            return true;
    }
}

void DrawStatusHeader(const Snapshot& a_snapshot)
{
    const auto none = L("common.none");
    const auto barefoot = L("common.barefoot_no_shoe");
    const auto unnamedShoe = L("common.unnamed_shoe");
    const auto unmatched = L("common.unmatched");
    ImGuiMCP::TextWrapped(
        L("shoes.header.current_stocking_fmt").c_str(),
        a_snapshot.stockingName.empty() ? none.c_str() : a_snapshot.stockingName.c_str());
    ImGuiMCP::TextWrapped(
        L("shoes.header.current_shoe_fmt").c_str(),
        a_snapshot.shoeKey.empty()
            ? barefoot.c_str()
            : (a_snapshot.shoeName.empty() ? unnamedShoe.c_str() : a_snapshot.shoeName.c_str()));
    const auto profileText = a_snapshot.profileName.empty()
                                 ? unmatched
                                 : std::format("{} ({})",
                                               ProfileDisplayName(
                                                   a_snapshot.profileId,
                                                   a_snapshot.profileName),
                                               a_snapshot.profileId);
    ImGuiMCP::TextWrapped(L("shoes.header.profile_fmt").c_str(), profileText.c_str());
    if (!a_snapshot.profileId.empty()) {
        const auto verified = a_snapshot.profileVerified;
        TextColoredWrapped(
            verified ? ImGuiMCP::ImVec4(0.40F, 0.90F, 0.50F, 1.0F)
                     : ImGuiMCP::ImVec4(1.0F, 0.70F, 0.20F, 1.0F),
            L("shoes.header.profile_verification_fmt").c_str(),
            a_snapshot.profileVerificationStatus.c_str());
        for (const auto& reason : a_snapshot.profileVerificationReasons) {
            TextDisabledWrapped(
                L("shoes.header.verification_reason_fmt").c_str(),
                reason.c_str());
        }
    }
    const auto matchSource =
        a_snapshot.source.empty() ? none : SourceDisplay(a_snapshot.source);
    ImGuiMCP::TextWrapped(
        L("shoes.header.match_source_fmt").c_str(),
        matchSource.c_str());
    const auto footState = FootStateDisplay(a_snapshot.heelElevation);
    ImGuiMCP::TextWrapped(L("shoes.header.foot_state_fmt").c_str(),
                          a_snapshot.heelElevation,
                          footState.c_str(),
                          a_snapshot.confidence);
    if (!a_snapshot.channels.empty()) {
        for (const auto& channel : a_snapshot.channels) {
            ImGuiMCP::TextWrapped(
                "%s = %.3f",
                ChannelDisplayName(channel.name).c_str(),
                channel.value);
        }
    } else {
        TextDisabledWrapped("%s", L("shoes.header.no_channels").c_str());
    }

    if (a_snapshot.legacyConflict) {
        ImGuiMCP::PushStyleColor(
            ImGuiMCP::ImGuiCol_Text,
            ImGuiMCP::ImVec4(1.0F, 0.35F, 0.25F, 1.0F));
        ImGuiMCP::TextWrapped(L("shoes.header.provider_conflict_fmt").c_str(),
                              a_snapshot.conflictProvider.c_str());
        ImGuiMCP::PopStyleColor();
    } else if (!a_snapshot.skeeAvailable) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.70F, 0.20F, 1.0F),
            L("shoes.header.skee_unavailable").c_str());
    } else {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(0.45F, 0.90F, 0.55F, 1.0F),
            L("shoes.header.skee_ready").c_str());
    }

    if (a_snapshot.previewActive) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(0.35F, 0.80F, 1.0F, 1.0F),
            L("shoes.header.preview_active").c_str());
    }
    if (a_snapshot.currentPathChanged) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.70F, 0.20F, 1.0F),
            L("shoes.header.path_changed").c_str());
    }
    TextWrappedUnformatted(a_snapshot.status);
    if (!a_snapshot.reason.empty()) {
        TextDisabledWrapped(
            L("shoes.header.reason_fmt").c_str(),
            a_snapshot.reason.c_str());
    }
}

void DrawCurrentShoeClippingControls(
    Manager& a_manager,
    const Snapshot& a_snapshot);

// 纯 UI 抽取：Morph 控件保持原有逻辑，只从页面渲染中拆成可复用区域。
auto DrawMorphAdjustmentSection(Manager& a_manager,
                                const Snapshot& a_snapshot,
                                const bool a_safePaused,
                                const bool a_currentEquipmentEditable)
    -> bool
{
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    const bool shapeFitSavePending =
        CosAdaptive::Clipping::Runtime::GetSingleton()
            .GetStatus()
            .shapeFitSavePending;
#else
    const bool shapeFitSavePending = false;
#endif
    ImGuiMCP::SeparatorText(L("shoes.morph_adjust").c_str());
    const auto currentFootState =
        FootStateDisplay(a_snapshot.heelElevation);
    ImGuiMCP::TextWrapped(L("shoes.foot_auto_fmt").c_str(),
                          a_snapshot.heelElevation,
                          currentFootState.c_str());
    TextDisabledWrapped("%s", L("shoes.foot_auto_help").c_str());
    ImGuiMCP::Spacing();
    const bool canAdjust =
        a_snapshot.dataValid &&
        !a_snapshot.legacyConflict &&
        a_snapshot.stockingApplicable &&
        a_snapshot.profileVerified &&
        !a_snapshot.previewStateStale &&
        !a_safePaused &&
        a_currentEquipmentEditable &&
        g_ui.pendingSaveRequest == 0;
    if (a_snapshot.previewStateStale) {
        TextDisabledWrapped(
            "%s",
            L("shoes.preview_state_stale").c_str());
    }
    ImGuiMCP::BeginDisabled(!canAdjust);

    std::vector<CosAdaptive::MorphValue> editChannels =
        a_snapshot.channels;
    if (editChannels.empty()) {
        TextDisabledWrapped(
            "%s",
            L("shoes.profile_no_channels").c_str());
    }
    auto editorKey = std::format(
        "{}|{}|{}",
        a_snapshot.profileId,
        a_snapshot.stockingKey,
        a_snapshot.shoeKey);
    for (const auto& channel : editChannels) {
        editorKey += std::format("|{}", channel.name);
    }
    std::vector<float> committedEditorValues;
    committedEditorValues.reserve(editChannels.size());
    for (const auto& channel : editChannels) {
        committedEditorValues.push_back(channel.value);
    }
    const bool canRestoreDefaults =
        canAdjust && !editChannels.empty();
    if (g_ui.morphEditorKey != editorKey ||
        g_ui.morphEditorValues.size() != editChannels.size()) {
        g_ui.morphEditorKey = std::move(editorKey);
        g_ui.morphEditorValues = committedEditorValues;
        g_ui.morphEditorPending = false;
        g_ui.morphEditorAwaitingPreview = false;
    } else if (!g_ui.morphEditorPending &&
               g_ui.morphEditorAwaitingPreview) {
        bool previewArrived = true;
        for (std::size_t index = 0;
             index < editChannels.size();
             ++index) {
            previewArrived =
                previewArrived &&
                std::abs(
                    g_ui.morphEditorValues[index] -
                    editChannels[index].value) <= 0.0005F;
        }
        if (!a_snapshot.previewActive || previewArrived) {
            g_ui.morphEditorValues = committedEditorValues;
            g_ui.morphEditorAwaitingPreview = false;
        }
    } else if (!g_ui.morphEditorPending) {
        g_ui.morphEditorValues = committedEditorValues;
    }

    for (std::size_t index = 0;
         index < editChannels.size();
         ++index) {
        const auto& channel = editChannels[index];
        const auto displayName =
            ChannelDisplayName(channel.name);
        ImGuiMCP::Spacing();
        TextWrappedUnformatted(displayName);
        const auto label =
            std::format("##morph-{}", channel.name);
        float value = g_ui.morphEditorValues[index];
        ImGuiMCP::SetNextItemWidth(std::max(
            120.0F,
            ImGuiMCP::GetContentRegionAvail().x));
        const bool changed = ImGuiMCP::SliderFloat(
            label.c_str(),
            &value,
            channel.min,
            channel.max,
            "%.3f");
        if (ImGuiMCP::IsItemActivated()) {
            CosAdaptive::Clipping::Runtime::GetSingleton()
                .SetMorphPreviewActive(true);
        }
        g_ui.morphEditorValues[index] = value;
        if (changed) {
            g_ui.morphEditorPending = true;
            // 拖动期间立即提交 Morph 预览；Manager 会把连续请求合并成一次待执行任务。
            a_manager.PreviewChannel(channel.name, value);
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
            if (g_painter.open &&
                g_painter.phase == ClipPainterUi::Phase::ready) {
                const auto now =
                    std::chrono::steady_clock::now();
                if (g_painter.lastGeometryRefresh ==
                        std::chrono::steady_clock::time_point{} ||
                    now - g_painter.lastGeometryRefresh >=
                        std::chrono::milliseconds{ 50 }) {
                    g_painter.lastGeometryRefresh = now;
                    CosAdaptive::Clipping::Runtime::GetSingleton()
                        .RequestMaskPainterGeometryRefresh(
                            g_painter.loadRequest);
                }
            }
#endif
        }
        if (ImGuiMCP::IsItemDeactivatedAfterEdit()) {
            CosAdaptive::Clipping::Runtime::GetSingleton()
                .SetMorphPreviewActive(false);
            a_manager.PreviewChannel(channel.name, value);
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
            if (g_painter.open &&
                g_painter.phase == ClipPainterUi::Phase::ready) {
                const auto now =
                    std::chrono::steady_clock::now();
                g_painter.lastGeometryRefresh = now;
                g_painter.pendingFinalGeometryRefresh = true;
                g_painter.finalGeometryRefreshDeadline =
                    now + std::chrono::milliseconds{ 80 };
            }
#endif
            g_ui.morphEditorPending = false;
            g_ui.morphEditorAwaitingPreview = true;
        } else if (ImGuiMCP::IsItemDeactivated()) {
            CosAdaptive::Clipping::Runtime::GetSingleton()
                .SetMorphPreviewActive(false);
        }
        TextDisabledWrapped(
            L("shoes.range_fmt").c_str(),
            channel.min,
            channel.max,
            value);
    }
    if (a_snapshot.shoeKey.empty() &&
        a_snapshot.barefootTuningSaved) {
        TextDisabledWrapped(
            "%s",
            L("shoes.barefoot_angle_saved").c_str());
    }
    g_ui.morphDirty =
        g_ui.morphEditorPending ||
        g_ui.morphEditorAwaitingPreview;
    for (std::size_t index = 0;
         index < g_ui.morphEditorValues.size() &&
         index < committedEditorValues.size();
         ++index) {
        g_ui.morphDirty =
            g_ui.morphDirty ||
            std::abs(
                g_ui.morphEditorValues[index] -
                committedEditorValues[index]) > 0.0005F;
    }
    ImGuiMCP::Spacing();
    ActionFlow morphActions;
    if (DrawCompactButton(
            morphActions,
            L("shoes.cancel_preview"),
            L("shoes.cancel_preview_help"),
            a_snapshot.previewActive)) {
        a_manager.CancelPreview();
    }
    if (DrawCompactButton(
            morphActions,
            L("shoes.restore_defaults"),
            L("shoes.restore_defaults_help"),
            canRestoreDefaults)) {
        a_manager.PreviewDefaultChannels();
        g_ui.morphEditorPending = false;
        g_ui.morphEditorAwaitingPreview = false;
    }
    ImGuiMCP::EndDisabled();

    const auto canLearn =
        !a_safePaused &&
        a_currentEquipmentEditable &&
        g_ui.pendingSaveRequest == 0 &&
        !a_snapshot.shoeKey.empty() &&
        a_snapshot.dataValid &&
        !a_snapshot.legacyConflict &&
        a_snapshot.profileVerified &&
        !a_snapshot.previewStateStale;
#ifndef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    if (DrawCompactButton(morphActions,
                          L("shoes.learn"),
                          L("shoes.learn_help"),
                          canLearn)) {
        a_manager.RegisterCurrent();
    }
#endif
    const bool canSaveBarefoot =
        a_snapshot.shoeKey.empty() &&
        a_snapshot.previewActive &&
        a_snapshot.stockingApplicable &&
        a_snapshot.profileVerified &&
        !a_snapshot.previewStateStale &&
        !a_safePaused &&
        a_currentEquipmentEditable &&
        g_ui.pendingSaveRequest == 0;
    const auto canSaveMorph =
        ((a_snapshot.previewActive &&
          (canLearn || canSaveBarefoot)) ||
         (shapeFitSavePending &&
          !a_snapshot.shoeKey.empty() &&
          a_snapshot.dataValid &&
          !a_snapshot.legacyConflict &&
          a_snapshot.profileVerified &&
          !a_snapshot.previewStateStale &&
          !a_safePaused &&
          a_currentEquipmentEditable &&
          g_ui.pendingSaveRequest == 0)) &&
        !g_ui.morphDirty;
    DrawCurrentShoeClippingControls(a_manager, a_snapshot);
    return canSaveMorph;
}

// 纯 UI 抽取：Morph 保存并关闭仍调用原 manager.SaveCurrent() / CloseMainWindow()。
void DrawMorphSaveCloseAction(Manager& a_manager,
                              const Snapshot& a_snapshot,
                              const bool a_safePaused,
                              const bool a_canSaveMorph,
                              const bool a_maskDraftBlocksClose)
{
    (void)a_snapshot;
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    const bool canCloseAppliedRuntime =
        !g_ui.HasUnsavedDraft() &&
        !a_maskDraftBlocksClose;
#else
    const bool canCloseAppliedRuntime = false;
#endif
    ActionFlow saveCloseActions;
    const bool shapeFitOnlyDraft =
        g_ui.shapeFitDirty &&
        !g_ui.morphDirty &&
        !g_ui.clippingDirty &&
        g_ui.pendingSaveRequest == 0;
    const auto canSave =
        !a_safePaused &&
        !a_maskDraftBlocksClose &&
        ((shapeFitOnlyDraft &&
          !a_snapshot.shoeKey.empty()) ||
         (!g_ui.HasUnsavedDraft() &&
          (a_canSaveMorph || canCloseAppliedRuntime)));
    const auto saveCloseHelp =
        a_maskDraftBlocksClose ?
            L("mask_painter.finish_mask_before_morph_close") :
            (g_ui.pendingSaveRequest != 0 ?
                 L("shoes.save_close_saving_help") :
                 (shapeFitOnlyDraft ?
                      L("settings.shape_fit_save_close_help") :
                      (g_ui.HasUnsavedDraft() ?
                      L("shoes.save_close_dirty_help") :
                      (canCloseAppliedRuntime &&
                               !a_canSaveMorph ?
                           L("shoes.save_close_runtime_help") :
                           L("shoes.save_close_help")))));
    if (DrawCompactButton(saveCloseActions,
                          L("shoes.save_close"),
                          saveCloseHelp,
                          canSave)) {
        if (a_canSaveMorph) {
            g_ui.saveFailed = false;
            if (shapeFitOnlyDraft) {
                g_ui.shapeFitSaveKeepOpen = true;
            }
            g_ui.pendingSaveRequest = a_manager.SaveCurrent(
                shapeFitOnlyDraft ?
                    std::optional<int>{static_cast<int>(
                        g_ui.pendingShapeFitStrength + 0.5F)} :
                    std::nullopt);
        } else if (shapeFitOnlyDraft) {
            g_ui.saveFailed = false;
            g_ui.shapeFitSaveKeepOpen = true;
            g_ui.pendingSaveRequest = a_manager.SaveCurrent(
                static_cast<int>(
                    g_ui.pendingShapeFitStrength + 0.5F));
        } else {
            CloseMainWindow();
        }
    }
    if (g_ui.pendingSaveRequest != 0) {
        TextDisabledWrapped(
            "%s",
            L("shoes.save_in_progress").c_str());
    }
    if (g_ui.saveFailed) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.45F, 0.30F, 1.0F),
            "%s",
            L("shoes.save_failed_stay_open").c_str());
    }
}

#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
auto ClipPainterContextKey(const Snapshot& a_snapshot) -> std::string
{
    return std::format(
        "{}|{}|{}",
        LowerCopy(a_snapshot.profileId),
        LowerCopy(a_snapshot.stockingKey),
        LowerCopy(a_snapshot.shoeKey));
}

auto ClipPainterSessionMatchesSnapshot(
    const CosAdaptive::Clipping::MaskPainterSession& a_session,
    const Snapshot& a_snapshot) -> bool
{
    const auto expectedScope =
        a_snapshot.shoeKey.empty() ?
            CosAdaptive::Clipping::MaskScope::appearance :
            CosAdaptive::Clipping::MaskScope::shoe;
    return LowerCopy(a_session.profileId) ==
               LowerCopy(a_snapshot.profileId) &&
           LowerCopy(a_session.stockingKey) ==
               LowerCopy(a_snapshot.stockingKey) &&
           LowerCopy(a_session.shoeKey) ==
               LowerCopy(a_snapshot.shoeKey) &&
           a_session.scope == expectedScope;
}

void ResetClipPainter(const bool a_closeRuntime)
{
    if (a_closeRuntime) {
        CosAdaptive::Clipping::Runtime::GetSingleton().CloseMaskPainter();
    }
    g_painter = ClipPainterUi{};
}

void ReturnFromClipPainter()
{
    const auto snapshot =
        Manager::GetSingleton().GetSnapshot();
    g_clipPainterFailedAutoStartContext =
        ClipPainterContextKey(snapshot);
    ResetClipPainter(true);
}

void BeginClipPainter()
{
    const auto snapshot =
        Manager::GetSingleton().GetSnapshot();
    g_painter = ClipPainterUi{};
    g_painter.open = true;
    g_painter.phase = ClipPainterUi::Phase::loading;
    g_painter.contextKey = ClipPainterContextKey(snapshot);
    g_painter.contextMatchesCurrent = true;
    g_painter.message = L("mask_painter.loading");
    g_painter.loadRequest =
        CosAdaptive::Clipping::Runtime::GetSingleton().RequestMaskPainter();
}

void InitializeClipPainter(
    const std::shared_ptr<const CosAdaptive::Clipping::MaskPainterSession>&
        a_session)
{
    g_painter.session = a_session;
    g_painter.drafts.resize(a_session->parts.size());
    g_painter.suggestedHidden.resize(a_session->parts.size());
    g_painter.partFeatureEdges.resize(a_session->parts.size());
    g_painter.mirrorTriangles.resize(a_session->parts.size());
    auto bestPart = 0;
    std::size_t bestScore = 0;
    for (std::size_t index = 0; index < a_session->parts.size(); ++index) {
        const auto& part = a_session->parts[index];
        auto& draft = g_painter.drafts[index];
        draft.hidden.assign(part.triangles.size(), 0);
        draft.keepVisible.assign(part.triangles.size(), 0);
        draft.committedHidden.assign(part.triangles.size(), 0);
        draft.committedKeepVisible.assign(
            part.triangles.size(),
            0);
        g_painter.suggestedHidden[index].assign(
            part.triangles.size(),
            0);
        g_painter.partFeatureEdges[index] =
            CosAdaptive::Clipping::BuildFeatureEdges(
                part.vertices,
                part.triangles,
                0.88F);
        for (const auto triangle : part.savedHidden) {
            if (triangle < draft.hidden.size()) {
                draft.hidden[triangle] = 1;
                draft.committedHidden[triangle] = 1;
            }
        }
        for (const auto triangle : part.savedKeepVisible) {
            if (triangle < draft.keepVisible.size()) {
                draft.keepVisible[triangle] = 1;
                draft.committedKeepVisible[triangle] = 1;
            }
        }
        const auto score =
            part.savedHidden.size() +
            static_cast<std::size_t>(
                std::ranges::count(part.autoHidden, std::uint8_t{1}));
        if (score > bestScore) {
            bestScore = score;
            bestPart = static_cast<int>(index);
        }
    }
    g_painter.shoeFeatureEdges =
        CosAdaptive::Clipping::BuildFeatureEdges(
            a_session->shoeVertices,
            a_session->shoeTriangles,
            0.88F);
    g_painter.selectedPart = bestPart;

    constexpr auto kLarge = std::numeric_limits<float>::max();
    CosAdaptive::Clipping::Vec3 allLow{ kLarge, kLarge, kLarge };
    CosAdaptive::Clipping::Vec3 allHigh{ -kLarge, -kLarge, -kLarge };
    CosAdaptive::Clipping::Vec3 focusLow{ kLarge, kLarge, kLarge };
    CosAdaptive::Clipping::Vec3 focusHigh{ -kLarge, -kLarge, -kLarge };
    const auto includeVertices =
        [](CosAdaptive::Clipping::Vec3& a_low,
           CosAdaptive::Clipping::Vec3& a_high,
           const std::vector<CosAdaptive::Clipping::Vec3>& a_vertices) {
            for (const auto& vertex : a_vertices) {
                a_low.x = std::min(a_low.x, vertex.x);
                a_low.y = std::min(a_low.y, vertex.y);
                a_low.z = std::min(a_low.z, vertex.z);
                a_high.x = std::max(a_high.x, vertex.x);
                a_high.y = std::max(a_high.y, vertex.y);
                a_high.z = std::max(a_high.z, vertex.z);
            }
        };
    for (const auto& part : a_session->parts) {
        includeVertices(allLow, allHigh, part.vertices);
    }
    includeVertices(allLow, allHigh, a_session->shoeVertices);
    const auto modelExtent = std::max({
        allHigh.x - allLow.x,
        allHigh.y - allLow.y,
        allHigh.z - allLow.z,
        1.0F
    });
    if (!a_session->shoeVertices.empty()) {
        includeVertices(focusLow, focusHigh, a_session->shoeVertices);
        const auto shoeExtent = std::max({
            focusHigh.x - focusLow.x,
            focusHigh.y - focusLow.y,
            focusHigh.z - focusLow.z,
            1.0F
        });
        const auto margin = shoeExtent * 0.12F;
        focusLow.x -= margin;
        focusLow.y -= margin;
        focusLow.z -= margin;
        focusHigh.x += margin;
        focusHigh.y += margin;
        focusHigh.z += margin;
    } else {
        // 无鞋壳时默认聚焦袜体的脚部到脚踝段，避免长筒袜把默认
        // 镜头拉成整条腿的远景；用户仍可用滚轮查看全腿。
        const auto verticalSpan =
            std::max(1.0F, allHigh.z - allLow.z);
        const auto focusCeiling =
            allLow.z + verticalSpan * 0.32F;
        for (const auto& part : a_session->parts) {
            for (const auto& vertex : part.vertices) {
                if (vertex.z > focusCeiling) {
                    continue;
                }
                focusLow.x = std::min(focusLow.x, vertex.x);
                focusLow.y = std::min(focusLow.y, vertex.y);
                focusLow.z = std::min(focusLow.z, vertex.z);
                focusHigh.x = std::max(focusHigh.x, vertex.x);
                focusHigh.y = std::max(focusHigh.y, vertex.y);
                focusHigh.z = std::max(focusHigh.z, vertex.z);
            }
        }
        if (!std::isfinite(focusLow.x) ||
            !std::isfinite(focusHigh.x)) {
            focusLow = allLow;
            focusHigh = allHigh;
        }
        const auto rawFocusExtent = std::max({
            focusHigh.x - focusLow.x,
            focusHigh.y - focusLow.y,
            focusHigh.z - focusLow.z,
            1.0F
        });
        const auto margin =
            std::max(1.0F, rawFocusExtent * 0.22F);
        focusLow.x -= margin;
        focusLow.y -= margin;
        focusLow.z -= margin;
        focusHigh.x += margin;
        focusHigh.y += margin;
        focusHigh.z += margin;
    }
    g_painter.baseCenter = {
        (focusLow.x + focusHigh.x) * 0.5F,
        (focusLow.y + focusHigh.y) * 0.5F,
        (focusLow.z + focusHigh.z) * 0.5F
    };
    const auto focusExtent = std::max({
        focusHigh.x - focusLow.x,
        focusHigh.y - focusLow.y,
        focusHigh.z - focusLow.z,
        1.0F
    });
    g_painter.modelRadius =
        std::max(1.0F, modelExtent * 0.5F);
    const auto mirrorTolerance =
        std::max(0.05F, g_painter.modelRadius * 0.001F);
    for (std::size_t index = 0;
         index < a_session->parts.size();
         ++index)
    {
        const auto& part = a_session->parts[index];
        g_painter.mirrorTriangles[index] =
            CosAdaptive::Clipping::BuildMirrorTriangleMap(
                part.vertices,
                part.triangles,
                g_painter.baseCenter.x,
                mirrorTolerance);
        std::size_t matched = 0;
        for (std::size_t triangle = 0;
             triangle < g_painter.mirrorTriangles[index].size();
             ++triangle)
        {
            const auto mirror =
                g_painter.mirrorTriangles[index][triangle];
            if (mirror >= 0 &&
                mirror != static_cast<std::int32_t>(triangle))
            {
                ++matched;
            }
        }
        logger::info(
            "[UnknownShoeClipping] symmetry map shape='{}' plane_x={:.3f} triangles={} cross_side_matched={}",
            part.shapeName,
            g_painter.baseCenter.x,
            part.triangles.size(),
            matched);
    }
    g_painter.defaultDistance =
        std::max(10.0F, focusExtent * 1.35F);
    g_painter.distance = g_painter.defaultDistance;
    g_painter.yaw = kPainterFrontYaw;
    g_painter.pitch = kPainterFrontPitch;
    g_painter.pan = {};
    g_painter.phase = ClipPainterUi::Phase::ready;
    g_painter.hintState = ClipPainterUi::HintState::idle;
    g_painter.hintRequest = 0;
    g_painter.message.clear();
}

auto PainterDraftDiffersFromCommitted(
    const PainterPartDraft& a_draft) -> bool
{
    return a_draft.hidden != a_draft.committedHidden ||
           a_draft.keepVisible !=
               a_draft.committedKeepVisible;
}

auto PainterHasUnsavedMasks() -> bool
{
    return std::ranges::any_of(
        g_painter.drafts,
        [](const PainterPartDraft& a_draft) {
            return PainterDraftDiffersFromCommitted(
                a_draft);
        });
}

auto PainterEditingLocked() -> bool
{
    return g_painter.saving ||
           g_painter.maskSaveAfterHeight ||
           g_ui.pendingSaveRequest != 0 ||
           g_painter.geometryStale;
}

void StartClipMaskSave()
{
    auto& runtime =
        CosAdaptive::Clipping::Runtime::GetSingleton();
    if (g_painter.session == nullptr ||
        g_painter.drafts.size() !=
            g_painter.session->parts.size()) {
        g_painter.maskSaveAfterHeight = false;
        g_painter.saving = false;
        g_painter.message = L("mask_painter.save_failed");
        return;
    }
    std::vector<CosAdaptive::Clipping::MaskPainterPartSave> parts;
    parts.reserve(g_painter.drafts.size());
    for (std::size_t index = 0;
         index < g_painter.drafts.size();
         ++index) {
        const auto& source = g_painter.session->parts[index];
        const auto& sourceDraft = g_painter.drafts[index];
        CosAdaptive::Clipping::MaskPainterPartSave saved;
        saved.shapeName = source.shapeName;
        saved.topology = source.topology;
        saved.subdivision = source.subdivision;
        saved.refinedParents = source.refinedParents;
        for (std::size_t triangle = 0;
             triangle < sourceDraft.hidden.size();
             ++triangle) {
            if (sourceDraft.hidden[triangle]) {
                saved.hidden.push_back(
                    static_cast<std::uint32_t>(triangle));
            }
            if (sourceDraft.keepVisible[triangle]) {
                saved.keepVisible.push_back(
                    static_cast<std::uint32_t>(triangle));
            }
        }
        parts.push_back(std::move(saved));
    }
    g_painter.saveRequest = runtime.SaveMaskPainter(
        g_painter.loadRequest,
        std::move(parts));
    g_painter.maskSaveAfterHeight = false;
    g_painter.saving = true;
    g_painter.message = L("mask_painter.saving");
}

void AdvanceClipMaskPainterSave(const Snapshot& a_snapshot)
{
    const auto action =
        CosAdaptive::Clipping::ResolveMaskPainterSaveAction(
            g_painter.open,
            g_painter.saving,
            g_painter.maskSaveAfterHeight,
            g_ui.pendingSaveRequest != 0,
            g_painter.saveRequest);
    if (action ==
        CosAdaptive::Clipping::MaskPainterSaveAction::startMask) {
        StartClipMaskSave();
        return;
    }
    if (action !=
        CosAdaptive::Clipping::MaskPainterSaveAction::pollMask) {
        return;
    }

    const auto result =
        CosAdaptive::Clipping::Runtime::GetSingleton()
            .GetMaskPainterSaveResult(g_painter.saveRequest);
    if (!result.complete) {
        return;
    }
    g_painter.saving = false;
    if (result.succeeded) {
        for (auto& savedDraft : g_painter.drafts) {
            savedDraft.dirty = false;
            savedDraft.committedHidden =
                savedDraft.hidden;
            savedDraft.committedKeepVisible =
                savedDraft.keepVisible;
        }
        const bool matchesCurrent =
            g_painter.session != nullptr &&
            ClipPainterSessionMatchesSnapshot(
                *g_painter.session,
                a_snapshot);
        g_painter.message =
            L(matchesCurrent ?
                  "mask_painter.saved_stays_open" :
                  "mask_painter.saved_original_owner_only");
        g_painter.confirmDiscard = false;
    } else {
        g_painter.message =
            result.message.empty() ?
                L("mask_painter.save_failed") :
                result.message;
    }
}

void PollPendingUiSaves(Manager& a_manager)
{
    PollPendingMorphSave(a_manager);
    AdvanceClipMaskPainterSave(
        a_manager.GetSnapshot());
}

// 纯 UI 抽取：遮罩操作栏保持原保存、撤销、清除、视角和返回行为。
auto DrawClipMaskPainterFooter(
    Manager& a_manager,
    const Snapshot& a_snapshot,
    const bool a_canSaveMorph) -> bool
{
    if (g_painter.session == nullptr ||
        g_painter.selectedPart < 0 ||
        g_painter.selectedPart >=
            static_cast<int>(g_painter.drafts.size())) {
        return false;
    }
    auto& draft = g_painter.drafts[
        static_cast<std::size_t>(g_painter.selectedPart)];

    const bool editingLocked = PainterEditingLocked();
    const bool heightPreviewActive =
        g_painter.contextMatchesCurrent &&
        a_snapshot.previewActive;
    const bool maskDirty =
        PainterHasUnsavedMasks();
    const auto runtimeStatus =
        CosAdaptive::Clipping::Runtime::GetSingleton()
            .GetStatus();
    const bool shapeFitStrengthDirty =
        g_painter.contextMatchesCurrent &&
        g_ui.shapeFitDirty &&
        !a_snapshot.shoeKey.empty();
    const bool shapeFitSavePending =
        g_painter.contextMatchesCurrent &&
        runtimeStatus.shapeFitSavePending &&
        !a_snapshot.shoeKey.empty();
    const bool shapeFitNeedsSave =
        shapeFitStrengthDirty ||
        shapeFitSavePending;
    const bool adjustmentDirty =
        heightPreviewActive ||
        maskDirty ||
        shapeFitNeedsSave;
    const auto primaryLabelKey =
        shapeFitNeedsSave ?
            "mask_painter.save_all_pending_apply" :
            ((heightPreviewActive && maskDirty) ?
                 "mask_painter.save_all_apply" :
                 (heightPreviewActive ?
                      "mask_painter.save_height" :
                      "mask_painter.save_apply"));
    const auto primaryHelpKey =
        heightPreviewActive && !a_canSaveMorph ?
            "mask_painter.save_wait_preview" :
            (shapeFitNeedsSave ?
                 "mask_painter.save_all_pending_help" :
                 ((heightPreviewActive && maskDirty) ?
                      "mask_painter.save_all_help" :
                      (heightPreviewActive ?
                           "mask_painter.save_height_help" :
                           "mask_painter.save_apply_help")));

    ActionFlow topActions;
    ImGuiMCP::PushStyleColor(
        ImGuiMCP::ImGuiCol_Button,
        shapeFitNeedsSave ?
            ImGuiMCP::ImVec4(0.54F, 0.36F, 0.10F, 1.0F) :
            ImGuiMCP::ImVec4(0.14F, 0.39F, 0.64F, 1.0F));
    if (DrawCompactButton(
            topActions,
            L(primaryLabelKey),
            L(primaryHelpKey),
            !editingLocked &&
                (!heightPreviewActive || a_canSaveMorph))) {
        g_ui.saveFailed = false;
        if (adjustmentDirty &&
            (heightPreviewActive || shapeFitNeedsSave)) {
            g_painter.morphSaveKeepOpen = true;
            g_ui.shapeFitSaveKeepOpen = true;
            g_ui.shapeFitSaveSubmitted =
                shapeFitNeedsSave;
            g_painter.morphSaveFollowWithMask = maskDirty;
            g_painter.maskSaveAfterHeight = false;
            g_painter.message =
                L("shoes.save_in_progress");
            g_ui.pendingSaveRequest =
                a_manager.SaveCurrent(
                    shapeFitStrengthDirty ?
                        std::optional<int>{
                            static_cast<int>(
                                g_ui.pendingShapeFitStrength +
                                0.5F)
                        } :
                        std::nullopt);
        } else {
            g_painter.confirmDiscard = false;
            StartClipMaskSave();
        }
    }
    ImGuiMCP::PopStyleColor();
    if (DrawCompactButton(
            topActions,
            L("mask_painter.undo"),
            L("mask_painter.undo_help"),
            !draft.undoHidden.empty() && !editingLocked)) {
        draft.hidden = std::move(draft.undoHidden.back());
        draft.keepVisible =
            std::move(draft.undoKeepVisible.back());
        draft.undoHidden.pop_back();
        draft.undoKeepVisible.pop_back();
        draft.dirty = true;
    }
    ImGuiMCP::PushStyleColor(
        ImGuiMCP::ImGuiCol_Button,
        ImGuiMCP::ImVec4(0.47F, 0.16F, 0.12F, 1.0F));
    const auto clearManual = DrawCompactButton(
        topActions,
        L("mask_painter.clear_manual"),
        L("mask_painter.clear_manual_help"),
        !editingLocked);
    ImGuiMCP::PopStyleColor();
    if (clearManual) {
        draft.undoHidden.push_back(draft.hidden);
        draft.undoKeepVisible.push_back(draft.keepVisible);
        std::ranges::fill(draft.hidden, 0);
        std::ranges::fill(draft.keepVisible, 0);
        draft.dirty = true;
    }
    if (DrawCompactButton(
            topActions,
            L("mask_painter.reset_view"),
            L("mask_painter.reset_view_help"),
            !editingLocked)) {
        g_painter.yaw = kPainterFrontYaw;
        g_painter.pitch = kPainterFrontPitch;
        g_painter.distance =
            g_painter.defaultDistance;
        g_painter.pan = {};
    }
    if (DrawCompactButton(
            topActions,
            L("mask_painter.return_to_equipment"),
            L("mask_painter.return_to_equipment_help"),
            !g_painter.saving &&
                !g_painter.maskSaveAfterHeight &&
                g_ui.pendingSaveRequest == 0)) {
        if (maskDirty) {
            g_painter.confirmDiscard = true;
        } else {
            ReturnFromClipPainter();
        }
        return false;
    }
    if (g_ui.pendingSaveRequest != 0 ||
        g_painter.maskSaveAfterHeight) {
        TextDisabledWrapped(
            "%s",
            L("shoes.save_in_progress").c_str());
    }
    if (g_ui.saveFailed) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.45F, 0.30F, 1.0F),
            "%s",
            L("mask_painter.height_or_shape_fit_save_failed").c_str());
    }
    return false;
}

void DrawCurrentShoeClippingControls(Manager& a_manager,
                                     const Snapshot& a_snapshot);

void DrawClipMaskPainterPage(Manager& a_manager)
{
    auto& runtime = CosAdaptive::Clipping::Runtime::GetSingleton();
    const auto settings = a_manager.GetSettings();
    const auto snapshot = a_manager.GetSnapshot();
    PollPendingUiSaves(a_manager);
    if (settings.safeUninstallMode ||
        !settings.clippingExperiment) {
        if (!PainterHasUnsavedMasks()) {
            ResetClipPainter(true);
            return;
        }
        TextWrappedUnformatted(L("mask_painter.title"));
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.72F, 0.30F, 1.0F),
            "%s",
            L(settings.safeUninstallMode ?
                  "mask_painter.safe_uninstall_blocked" :
                  "mask_painter.clipping_disabled_readonly")
                .c_str());
        const bool operationBusy =
            g_painter.saving ||
            g_painter.maskSaveAfterHeight ||
            g_ui.pendingSaveRequest != 0;
        ActionFlow blockedActions;
        if (settings.safeUninstallMode) {
            if (DrawCompactButton(
                    blockedActions,
                    L("settings.resume"),
                    L("mask_painter.resume_safe_uninstall_help"),
                    !operationBusy)) {
                a_manager.ResumeAutomaticAdaptation();
            }
        } else if (DrawCompactButton(
                       blockedActions,
                       L("mask_painter.enable_and_continue"),
                       L("mask_painter.enable_and_continue_help"),
                       !operationBusy)) {
            a_manager.SetSetting(
                SettingId::kClippingExperiment,
                true);
        }
        if (DrawCompactButton(
                blockedActions,
                L("mask_painter.discard_and_return"),
                L("mask_painter.discard_and_return_help"),
                !operationBusy)) {
            ReturnFromClipPainter();
            return;
        }
        if (operationBusy) {
            TextDisabledWrapped(
                "%s",
                L("shoes.save_in_progress").c_str());
        } else if (!g_painter.message.empty()) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(1.0F, 0.55F, 0.30F, 1.0F),
                "%s",
                g_painter.message.c_str());
        }
        return;
    }

    if (g_painter.phase == ClipPainterUi::Phase::loading) {
        const auto result =
            runtime.GetMaskPainterResult(g_painter.loadRequest);
        if (!result.complete) {
            TextDisabledWrapped("%s", L("mask_painter.loading").c_str());
        } else if (!result.succeeded || result.session == nullptr) {
            g_painter.phase = ClipPainterUi::Phase::failed;
            g_painter.message =
                result.message.empty() ?
                    L("mask_painter.load_failed") :
                    result.message;
        } else {
            InitializeClipPainter(result.session);
        }
    }

    if (g_painter.phase != ClipPainterUi::Phase::ready) {
        TextWrappedUnformatted(L("mask_painter.title"));
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.55F, 0.30F, 1.0F),
            "%s",
            g_painter.message.c_str());
        ActionFlow loadingActions;
        if (DrawCompactButton(
                loadingActions,
                L("mask_painter.back"),
                L("mask_painter.cancel_help"))) {
            g_clipPainterFailedAutoStartContext =
                g_painter.contextKey;
            ResetClipPainter(true);
        }
        return;
    }
    if (g_painter.session == nullptr ||
        g_painter.drafts.size() != g_painter.session->parts.size() ||
        g_painter.selectedPart < 0 ||
        g_painter.selectedPart >=
            static_cast<int>(g_painter.session->parts.size())) {
        ResetClipPainter(true);
        return;
    }
    if (g_painter.confirmDiscard) {
        TextWrappedUnformatted(L("mask_painter.title"));
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.55F, 0.30F, 1.0F),
            "%s",
            L("mask_painter.discard_confirm").c_str());
        ActionFlow discardActions;
        if (DrawCompactButton(
                discardActions,
                L("mask_painter.continue_editing"),
                L("mask_painter.continue_editing_help"))) {
            g_painter.confirmDiscard = false;
        }
        if (DrawCompactButton(
                discardActions,
                L("mask_painter.discard_and_return"),
                L("mask_painter.discard_and_return_help"))) {
            ReturnFromClipPainter();
        }
        return;
    }

    g_painter.contextMatchesCurrent =
        ClipPainterSessionMatchesSnapshot(
            *g_painter.session,
            snapshot);
    if (!g_painter.contextMatchesCurrent) {
        if (!PainterHasUnsavedMasks()) {
            BeginClipPainter();
            return;
        }
        g_painter.pendingFinalGeometryRefresh = false;
        g_painter.message =
            L("mask_painter.equipment_changed_unsaved");
    }
    if (g_painter.contextMatchesCurrent &&
        g_painter.pendingFinalGeometryRefresh) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= g_painter.finalGeometryRefreshDeadline) {
            g_painter.pendingFinalGeometryRefresh = false;
            g_painter.lastGeometryRefresh = now;
            runtime.RequestMaskPainterGeometryRefresh(
                g_painter.loadRequest);
        }
    }
    // 实时联动：只接收刷新后的顶点与法线快照，不覆盖手动遮罩草稿或撤销历史。
    const auto latestGeometry =
        runtime.GetMaskPainterResult(g_painter.loadRequest);
    if (latestGeometry.complete &&
        latestGeometry.succeeded) {
        const auto wasStale =
            g_painter.geometryStale;
        g_painter.geometryStale =
            latestGeometry.geometryRefreshStale;
        if (g_painter.geometryStale) {
            if (!PainterHasUnsavedMasks()) {
                BeginClipPainter();
                return;
            }
            g_painter.message =
                L("mask_painter.geometry_stale_unsaved");
        } else if (wasStale &&
                   g_painter.message ==
                       L("mask_painter.geometry_stale_unsaved")) {
            g_painter.message.clear();
        }
    }
    if (latestGeometry.complete &&
        latestGeometry.succeeded &&
        latestGeometry.session != nullptr &&
        latestGeometry.session.get() != g_painter.session.get() &&
        latestGeometry.session->parts.size() ==
            g_painter.session->parts.size()) {
        g_painter.session = latestGeometry.session;
        g_painter.partFeatureEdges.resize(
            g_painter.session->parts.size());
        for (std::size_t index = 0;
             index < g_painter.session->parts.size();
             ++index) {
            const auto& refreshedPart =
                g_painter.session->parts[index];
            g_painter.partFeatureEdges[index] =
                CosAdaptive::Clipping::BuildFeatureEdges(
                    refreshedPart.vertices,
                    refreshedPart.triangles,
                    0.88F);
        }
    }
    bool geometryChanged =
        g_painter.contextMatchesCurrent &&
        (
        std::abs(
            g_painter.session->heelElevation -
            snapshot.heelElevation) > 0.0005F ||
        g_painter.session->channels.size() !=
            snapshot.channels.size());
    if (!geometryChanged) {
        for (const auto& captured : g_painter.session->channels) {
            const auto current = std::ranges::find_if(
                snapshot.channels,
                [&](const auto& a_channel) {
                    return a_channel.name == captured.first;
                });
            if (current == snapshot.channels.end() ||
                std::abs(current->value - captured.second) >
                    0.0005F) {
                geometryChanged = true;
                break;
            }
        }
    }
    if (geometryChanged &&
        (g_painter.hintState == ClipPainterUi::HintState::ready ||
         g_painter.hintState ==
             ClipPainterUi::HintState::calculating)) {
        g_painter.hintState = ClipPainterUi::HintState::stale;
        g_painter.hintRequest = 0;
        for (auto& partHint : g_painter.suggestedHidden) {
            std::ranges::fill(partHint, std::uint8_t{0});
        }
    }

    if (g_painter.hintState == ClipPainterUi::HintState::calculating) {
        const auto result =
            runtime.GetMaskPainterHintResult(g_painter.hintRequest);
        if (result.complete) {
            if (!result.succeeded ||
                result.suggestedHidden.size() !=
                    g_painter.session->parts.size()) {
                g_painter.hintState = ClipPainterUi::HintState::failed;
                g_painter.message =
                    result.message.empty() ?
                        L("mask_painter.hint_failed") :
                        result.message;
            } else {
                for (std::size_t index = 0;
                     index < result.suggestedHidden.size();
                     ++index) {
                    auto& suggested =
                        g_painter.suggestedHidden[index];
                    suggested.assign(
                        g_painter.session->parts[index].triangles.size(),
                        0);
                    for (const auto triangle :
                         result.suggestedHidden[index]) {
                        if (triangle < suggested.size()) {
                            suggested[triangle] = 1;
                        }
                    }
                }
                g_painter.hintState =
                    ClipPainterUi::HintState::ready;
                g_painter.message.clear();
            }
        }
    }

    auto& part = g_painter.session->parts[
        static_cast<std::size_t>(g_painter.selectedPart)];
    auto& draft = g_painter.drafts[
        static_cast<std::size_t>(g_painter.selectedPart)];
    auto& suggested = g_painter.suggestedHidden[
        static_cast<std::size_t>(g_painter.selectedPart)];
    std::vector<std::uint8_t> contextHidden(
        part.triangles.size(),
        0);
    std::vector<std::uint8_t> contextKeepVisible(
        part.triangles.size(),
        0);
    for (std::size_t triangle = 0;
         triangle < part.triangles.size();
         ++triangle)
    {
        const auto index = static_cast<std::uint32_t>(triangle);
        contextHidden[triangle] =
            std::ranges::binary_search(
                part.contextHidden,
                index) ?
                1 :
                0;
        contextKeepVisible[triangle] =
            std::ranges::binary_search(
                part.contextKeepVisible,
                index) ?
                1 :
                0;
    }

    const auto pageAvailable =
        ImGuiMCP::GetContentRegionAvail();
    const auto fontSize = ImGuiMCP::GetFontSize();
    const auto* imguiStyle = ImGuiMCP::GetStyle();
    const auto itemSpacingY =
        imguiStyle != nullptr ?
            std::max(1.0F, imguiStyle->ItemSpacing.y) :
            4.0F;
    const auto itemSpacingX =
        imguiStyle != nullptr ?
            std::max(1.0F, imguiStyle->ItemSpacing.x) :
            8.0F;
    const auto framePaddingY =
        imguiStyle != nullptr ?
            std::max(2.0F, imguiStyle->FramePadding.y) :
            4.0F;
    const auto windowPaddingX =
        imguiStyle != nullptr ?
            std::max(2.0F, imguiStyle->WindowPadding.x) :
            8.0F;
    const auto windowPaddingY =
        imguiStyle != nullptr ?
            std::max(2.0F, imguiStyle->WindowPadding.y) :
            6.0F;
    const auto pageContentWidth = std::max(
        1.0F,
        pageAvailable.x - windowPaddingX * 2.0F);
    const auto pageContentHeight = std::max(
        1.0F,
        pageAvailable.y - windowPaddingY * 2.0F);
    const std::vector<std::string> footerLabels{
        L("mask_painter.save_all_apply"),
        L("mask_painter.undo"),
        L("mask_painter.clear_manual"),
        L("mask_painter.reset_view"),
    };
    const auto footerInnerWidth =
        std::max(
            fontSize * 8.0F,
            pageContentWidth);
    auto footerRows = 1;
    auto footerRowWidth = 0.0F;
    for (const auto& label : footerLabels) {
        const auto width = CompactButtonWidth(label);
        if (footerRowWidth > 0.0F &&
            footerRowWidth + itemSpacingX + width >
                footerInnerWidth) {
            ++footerRows;
            footerRowWidth = width;
        } else {
            footerRowWidth =
                footerRowWidth == 0.0F ?
                    width :
                    footerRowWidth +
                        itemSpacingX +
                        width;
        }
    }
    const auto footerHeight =
        static_cast<float>(footerRows) *
            (fontSize +
             framePaddingY * 2.0F +
             itemSpacingY) +
        windowPaddingY * 2.0F;
    const auto headerTextLines = 9.2F;
    const auto headerHeight =
        fontSize * headerTextLines +
        itemSpacingY * 6.0F;
    const auto bodyHeight = std::max(
        1.0F,
        pageContentHeight -
            headerHeight -
            footerHeight -
            itemSpacingY * 2.0F);

    ImGuiMCP::BeginChild(
        "##clip-painter-workspace",
        ImGuiMCP::ImVec2(0.0F, pageAvailable.y),
        ImGuiMCP::ImGuiChildFlags_Border,
        0);
    TextWrappedUnformatted(L("mask_painter.title"));
    if (snapshot.shoeKey.empty()) {
        ImGuiMCP::TextWrapped(
            L("mask_painter.current_object_barefoot_fmt").c_str(),
            snapshot.profileName.empty() ?
                snapshot.profileId.c_str() :
                snapshot.profileName.c_str(),
            snapshot.stockingName.empty() ?
                snapshot.stockingKey.c_str() :
                snapshot.stockingName.c_str());
    } else {
        ImGuiMCP::TextWrapped(
            L("mask_painter.current_object_fmt").c_str(),
            snapshot.profileName.empty() ?
                snapshot.profileId.c_str() :
                snapshot.profileName.c_str(),
            snapshot.stockingName.empty() ?
                snapshot.stockingKey.c_str() :
                snapshot.stockingName.c_str(),
            snapshot.shoeName.empty() ?
                snapshot.shoeKey.c_str() :
                snapshot.shoeName.c_str());
    }
    if (g_painter.session->scope ==
        CosAdaptive::Clipping::MaskScope::appearance) {
        ImGuiMCP::TextWrapped(
            L("mask_painter.draft_owner_barefoot_fmt")
                .c_str(),
            g_painter.session->profileId.c_str(),
            g_painter.session->stockingKey.c_str());
    } else {
        ImGuiMCP::TextWrapped(
            L("mask_painter.draft_owner_fmt").c_str(),
            g_painter.session->profileId.c_str(),
            g_painter.session->stockingKey.c_str(),
            g_painter.session->shoeName.empty() ?
                g_painter.session->shoeKey.c_str() :
                g_painter.session->shoeName.c_str());
    }
    const auto& draftShape =
        g_painter.session->parts[
            static_cast<std::size_t>(
                g_painter.selectedPart)];
    ImGuiMCP::TextWrapped(
        L("mask_painter.draft_shape_fmt").c_str(),
        draftShape.shapeName.c_str(),
        draftShape.topology);
    TextColoredWrapped(
        ImGuiMCP::ImVec4(0.38F, 0.78F, 0.94F, 1.0F),
        "%s",
        L(g_painter.session->scope ==
                  CosAdaptive::Clipping::MaskScope::appearance ?
              "mask_painter.scope_appearance" :
              "mask_painter.scope_shoe")
            .c_str());
    if (!g_painter.message.empty()) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.72F, 0.25F, 1.0F),
            "%s",
            g_painter.message.c_str());
    }

    const auto controlsMinimum =
        fontSize * 22.0F;
    const auto canvasMinimum =
        fontSize * 18.0F;
    const bool twoColumn =
        pageContentWidth >=
        controlsMinimum +
            canvasMinimum +
            itemSpacingX;
    const auto controlsWidth =
        twoColumn ?
            std::clamp(
                pageContentWidth * 0.35F,
                controlsMinimum,
                pageContentWidth -
                    canvasMinimum -
                    itemSpacingX) :
            pageContentWidth;
    const auto narrowControlsHeight =
        std::max(
            1.0F,
            std::min(
                bodyHeight,
                bodyHeight * 0.5F));
    const auto narrowCanvasHeight =
        std::max(
            1.0F,
            bodyHeight -
                narrowControlsHeight -
                itemSpacingY);

    ImGuiMCP::BeginChild(
        "##clip-painter-controls",
        ImGuiMCP::ImVec2(
            controlsWidth,
            twoColumn ?
                bodyHeight :
                narrowControlsHeight),
        ImGuiMCP::ImGuiChildFlags_Border |
            ImGuiMCP::ImGuiChildFlags_AlwaysUseWindowPadding,
        0);

    const auto canSaveMorph = DrawMorphAdjustmentSection(
        a_manager,
        snapshot,
        settings.safeUninstallMode,
        g_painter.contextMatchesCurrent);
    ImGuiMCP::Separator();

    ImGuiMCP::SeparatorText(L("mask_painter.hint_section").c_str());
    ActionFlow hintActions;
    const bool hintAvailable =
        g_painter.session->shoeGeometryAvailable &&
        !g_painter.session->shoeTriangles.empty();
    const auto hintCalculating =
        g_painter.hintState == ClipPainterUi::HintState::calculating;
    const auto hintReady =
        g_painter.hintState == ClipPainterUi::HintState::ready;
    if (DrawCompactButton(
            hintActions,
            L(hintReady ?
                  "mask_painter.recalculate_hint" :
                  "mask_painter.calculate_hint"),
            L("mask_painter.calculate_hint_help"),
            hintAvailable &&
                !hintCalculating &&
                !PainterEditingLocked())) {
        g_painter.hintRequest = runtime.RequestMaskPainterHint(
            g_painter.loadRequest);
        g_painter.hintState =
            ClipPainterUi::HintState::calculating;
        std::ranges::fill(suggested, std::uint8_t{0});
    }
    ImGuiMCP::PushStyleColor(
        ImGuiMCP::ImGuiCol_Button,
        ImGuiMCP::ImVec4(0.52F, 0.31F, 0.08F, 1.0F));
    const auto adoptHint = DrawCompactButton(
        hintActions,
        L("mask_painter.adopt_hint"),
        L("mask_painter.adopt_hint_help"),
        hintAvailable &&
            hintReady &&
            !PainterEditingLocked());
    ImGuiMCP::PopStyleColor();
    if (adoptHint) {
        bool changed = false;
        for (std::size_t triangle = 0;
             triangle < suggested.size() &&
             triangle < draft.hidden.size() &&
             triangle < draft.keepVisible.size();
             ++triangle) {
            const auto triangleIndex =
                static_cast<std::uint32_t>(triangle);
            const bool contextProtected =
                std::ranges::binary_search(
                    part.contextHidden,
                    triangleIndex) ||
                std::ranges::binary_search(
                    part.contextKeepVisible,
                    triangleIndex);
            if (!suggested[triangle] ||
                draft.keepVisible[triangle] ||
                contextProtected) {
                continue;
            }
            if (!draft.hidden[triangle]) {
                changed = true;
                break;
            }
        }
        if (changed) {
            if (draft.undoHidden.size() >= 24) {
                draft.undoHidden.erase(draft.undoHidden.begin());
                draft.undoKeepVisible.erase(
                    draft.undoKeepVisible.begin());
            }
            draft.undoHidden.push_back(draft.hidden);
            draft.undoKeepVisible.push_back(draft.keepVisible);
            for (std::size_t triangle = 0;
                 triangle < suggested.size() &&
                 triangle < draft.hidden.size() &&
                 triangle < draft.keepVisible.size();
                 ++triangle) {
                const auto triangleIndex =
                    static_cast<std::uint32_t>(triangle);
                const bool contextProtected =
                    std::ranges::binary_search(
                        part.contextHidden,
                        triangleIndex) ||
                    std::ranges::binary_search(
                        part.contextKeepVisible,
                        triangleIndex);
                if (suggested[triangle] &&
                    !draft.keepVisible[triangle] &&
                    !contextProtected) {
                    draft.hidden[triangle] = 1;
                }
            }
            draft.dirty = true;
        }
    }
    const auto showHintLabel = std::format(
        "{}##mask-painter-show-hint",
        L("mask_painter.show_hint"));
    ImGuiMCP::BeginDisabled(!hintAvailable);
    ImGuiMCP::Checkbox(
        showHintLabel.c_str(),
        &g_painter.showHint);
    ImGuiMCP::EndDisabled();
    const auto hintStateColor = [&]() {
        switch (g_painter.hintState) {
            case ClipPainterUi::HintState::calculating:
                return ImGuiMCP::ImVec4(0.35F, 0.80F, 1.0F, 1.0F);
            case ClipPainterUi::HintState::ready:
                return ImGuiMCP::ImVec4(1.0F, 0.69F, 0.22F, 1.0F);
            case ClipPainterUi::HintState::failed:
            case ClipPainterUi::HintState::stale:
                return ImGuiMCP::ImVec4(1.0F, 0.45F, 0.32F, 1.0F);
            default:
                return ImGuiMCP::ImVec4(0.68F, 0.68F, 0.68F, 1.0F);
        }
    }();
    const auto hintStateKey = [&]() {
        if (!hintAvailable) {
            return "mask_painter.hint_state_unavailable";
        }
        switch (g_painter.hintState) {
            case ClipPainterUi::HintState::calculating:
                return "mask_painter.hint_state_calculating";
            case ClipPainterUi::HintState::ready:
                return "mask_painter.hint_state_ready";
            case ClipPainterUi::HintState::failed:
                return "mask_painter.hint_state_failed";
            case ClipPainterUi::HintState::stale:
                return "mask_painter.hint_state_stale";
            default:
                return "mask_painter.hint_state_idle";
        }
    }();
    TextColoredWrapped(
        hintStateColor,
        "%s",
        L(hintStateKey).c_str());

    ImGuiMCP::SeparatorText(L("mask_painter.brush_section").c_str());
    ActionFlow brushModeActions;
    ImGuiMCP::PushStyleColor(
        ImGuiMCP::ImGuiCol_Button,
        g_painter.restoreBrush ?
            ImGuiMCP::ImVec4(0.27F, 0.27F, 0.27F, 1.0F) :
            ImGuiMCP::ImVec4(0.59F, 0.15F, 0.12F, 1.0F));
    const auto hideBrushPressed = DrawCompactButton(
        brushModeActions,
        L("mask_painter.hide_brush"),
        L("mask_painter.hide_brush_help"),
        !PainterEditingLocked());
    ImGuiMCP::PopStyleColor();
    if (hideBrushPressed) {
        g_painter.restoreBrush = false;
    }
    ImGuiMCP::PushStyleColor(
        ImGuiMCP::ImGuiCol_Button,
        g_painter.restoreBrush ?
            ImGuiMCP::ImVec4(0.12F, 0.49F, 0.23F, 1.0F) :
            ImGuiMCP::ImVec4(0.27F, 0.27F, 0.27F, 1.0F));
    const auto restoreBrushPressed = DrawCompactButton(
        brushModeActions,
        L("mask_painter.restore_brush"),
        L("mask_painter.restore_brush_help"),
        !PainterEditingLocked());
    ImGuiMCP::PopStyleColor();
    if (restoreBrushPressed) {
        g_painter.restoreBrush = true;
    }
    const auto symmetryLabel = std::format(
        "{}##mask-painter-symmetry",
        L("mask_painter.symmetry"));
    ImGuiMCP::Checkbox(
        symmetryLabel.c_str(),
        &g_painter.symmetry);
    if (ImGuiMCP::IsItemHovered()) {
        ShowWrappedTooltip(L("mask_painter.symmetry_help"));
    }
    if (g_painter.symmetry) {
        std::size_t matched = 0;
        const auto& mirror =
            g_painter.mirrorTriangles[
                static_cast<std::size_t>(
                    g_painter.selectedPart)];
        for (std::size_t triangle = 0;
             triangle < mirror.size();
             ++triangle)
        {
            if (mirror[triangle] >= 0 &&
                mirror[triangle] !=
                    static_cast<std::int32_t>(triangle))
            {
                ++matched;
            }
        }
        if (matched < part.triangles.size()) {
            TextDisabledWrapped(
                L("mask_painter.symmetry_partial_fmt").c_str(),
                matched,
                part.triangles.size());
        }
    }
    ImGuiMCP::BeginDisabled(PainterEditingLocked());
    DrawLabeledSlider(
        "##mask-painter-brush-size",
        L("mask_painter.brush_size"),
        &g_painter.brushPixels,
        2.0F,
        80.0F,
        "%.0f px");
    ImGuiMCP::EndDisabled();
    TextDisabledWrapped(
        "%s",
        L(part.subdivision == 2 ?
              "mask_painter.triangle_mode_subdivided" :
              "mask_painter.triangle_mode")
            .c_str());
    TextDisabledWrapped(
        "%s",
        L("mask_painter.hover_preview_help").c_str());

    if (ImGuiMCP::CollapsingHeader(
            L("mask_painter.display_section").c_str())) {
        const auto showHiddenLabel = std::format(
            "{}##mask-painter-show-hidden",
            L("mask_painter.show_hidden"));
        ImGuiMCP::Checkbox(
            showHiddenLabel.c_str(),
            &g_painter.showHidden);
        const auto showStockingOutlineLabel = std::format(
            "{}##mask-painter-stocking-outline",
            L("mask_painter.show_stocking_outline"));
        ImGuiMCP::Checkbox(
            showStockingOutlineLabel.c_str(),
            &g_painter.showStockingOutline);
        const bool shoeDisplayAvailable =
            g_painter.session->shoeGeometryAvailable &&
            !g_painter.session->shoeVertices.empty();
        const auto showShoeOutlineLabel = std::format(
            "{}##mask-painter-shoe-outline",
            L("mask_painter.show_shoe_outline"));
        ImGuiMCP::BeginDisabled(!shoeDisplayAvailable);
        ImGuiMCP::Checkbox(
            showShoeOutlineLabel.c_str(),
            &g_painter.showShoeOutline);
        const auto shoeXrayLabel = std::format(
            "{}##mask-painter-shoe-xray",
            L("mask_painter.shoe_xray"));
        ImGuiMCP::Checkbox(
            shoeXrayLabel.c_str(),
            &g_painter.shoeXray);
        const auto showShoeLabel = std::format(
            "{}##mask-painter-show-shoe",
            L("mask_painter.show_shoe"));
        ImGuiMCP::Checkbox(
            showShoeLabel.c_str(),
            &g_painter.showShoe);
        const auto wireframeLabel = std::format(
            "{}##mask-painter-shoe-wire",
            L("mask_painter.shoe_wireframe"));
        ImGuiMCP::Checkbox(
            wireframeLabel.c_str(),
            &g_painter.shoeWireframe);
        ImGuiMCP::BeginDisabled(
            !shoeDisplayAvailable ||
            PainterEditingLocked());
        DrawLabeledSlider(
            "##mask-painter-shoe-alpha",
            L("mask_painter.shoe_alpha"),
            &g_painter.shoeAlpha,
            0.05F,
            0.75F,
            "%.2f");
        ImGuiMCP::EndDisabled();
        ImGuiMCP::EndDisabled();
    }

    if (g_painter.session->parts.size() > 1) {
        ImGuiMCP::SeparatorText(
            L("mask_painter.shape_section").c_str());
        TextDisabledWrapped(
            "%s",
            L("mask_painter.shape_select_help").c_str());
        ActionFlow shapeActions;
        for (std::size_t index = 0;
             index < g_painter.session->parts.size();
             ++index) {
            const bool selected =
                static_cast<int>(index) == g_painter.selectedPart;
            const auto label = selected ?
                std::format(
                    "{}：{}##mask-painter-part-{}",
                    L("mask_painter.shape_selected"),
                    g_painter.session->parts[index].shapeName,
                    index) :
                std::format(
                    "{}：{}##mask-painter-part-{}",
                    L("mask_painter.shape_choose"),
                    g_painter.session->parts[index].shapeName,
                    index);
            ImGuiMCP::PushStyleColor(
                ImGuiMCP::ImGuiCol_Button,
                selected ?
                    ImGuiMCP::ImVec4(0.16F, 0.42F, 0.62F, 1.0F) :
                    ImGuiMCP::ImVec4(0.24F, 0.24F, 0.24F, 1.0F));
            if (DrawCompactButton(
                    shapeActions,
                    label,
                    L("mask_painter.shape_select_help"),
                    !PainterEditingLocked())) {
                g_painter.selectedPart = static_cast<int>(index);
                g_painter.painting = false;
            }
            ImGuiMCP::PopStyleColor();
        }
        TextDisabledWrapped(
            L("mask_painter.shape_current_fmt").c_str(),
            part.shapeName.c_str());
    }

    const auto savedHidden = static_cast<int>(
        std::ranges::count(draft.hidden, std::uint8_t{1}));
    const auto savedKept = static_cast<int>(
        std::ranges::count(draft.keepVisible, std::uint8_t{1}));
    const auto hintCount = static_cast<int>(
        std::ranges::count(suggested, std::uint8_t{1}));
    const auto contextHiddenCount = static_cast<int>(
        std::ranges::count(contextHidden, std::uint8_t{1}));
    ImGuiMCP::TextWrapped(
        L("mask_painter.counts_fmt").c_str(),
        savedHidden,
        savedKept,
        hintCount);
    if (g_painter.session->scope ==
            CosAdaptive::Clipping::MaskScope::shoe &&
        contextHiddenCount > 0) {
        TextDisabledWrapped(
            L("mask_painter.context_counts_fmt").c_str(),
            contextHiddenCount);
    }
    if (part.savedStale) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.72F, 0.25F, 1.0F),
            "%s",
            L("mask_painter.stale_mask").c_str());
    }

    ImGuiMCP::EndChild();
    if (twoColumn) {
        ImGuiMCP::SameLine();
    }
    ImGuiMCP::BeginChild(
        "##clip-painter-canvas-host",
        ImGuiMCP::ImVec2(
            0.0F,
            twoColumn ?
                bodyHeight :
                narrowCanvasHeight),
        ImGuiMCP::ImGuiChildFlags_Border,
        0);

    const auto available = ImGuiMCP::GetContentRegionAvail();
    const auto canvasSize = ImGuiMCP::ImVec2(
        std::max(1.0F, available.x),
        std::max(
            1.0F,
            available.y -
                fontSize * 4.2F -
                itemSpacingY * 3.0F));
    const auto canvasOrigin = ImGuiMCP::GetCursorScreenPos();
    ImGuiMCP::InvisibleButton(
        "##clip-mask-painter-canvas",
        canvasSize);
    const auto hovered = ImGuiMCP::IsItemHovered();
    const auto active = ImGuiMCP::IsItemActive();
    const auto painterCenter = CosAdaptive::Clipping::Vec3{
        g_painter.baseCenter.x + g_painter.pan.x,
        g_painter.baseCenter.y + g_painter.pan.y,
        g_painter.baseCenter.z + g_painter.pan.z
    };

    auto* io = ImGuiMCP::GetIO();
    if (io != nullptr && !PainterEditingLocked()) {
        const auto delta = io->MouseDelta;
        if ((hovered || active) && ImGuiMCP::IsMouseDown(
                                       ImGuiMCP::ImGuiMouseButton_Right) &&
            !io->KeyShift) {
            g_painter.yaw -= delta.x * 0.01F;
            g_painter.pitch = std::clamp(
                g_painter.pitch + delta.y * 0.01F,
                -1.45F,
                1.45F);
        }
        if ((hovered || active) &&
            (ImGuiMCP::IsMouseDown(
                 ImGuiMCP::ImGuiMouseButton_Middle) ||
             (ImGuiMCP::IsMouseDown(
                  ImGuiMCP::ImGuiMouseButton_Right) &&
              io->KeyShift))) {
            const auto basis = CosAdaptive::Clipping::MakeOrbitCamera(
                painterCenter,
                g_painter.yaw,
                g_painter.pitch,
                g_painter.distance,
                canvasSize.x,
                canvasSize.y);
            const auto scale =
                g_painter.distance /
                std::max(1.0F, basis.focal * 2.0F);
            g_painter.pan.x +=
                basis.right.x * (-delta.x * scale) +
                basis.up.x * (delta.y * scale);
            g_painter.pan.y +=
                basis.right.y * (-delta.x * scale) +
                basis.up.y * (delta.y * scale);
            g_painter.pan.z +=
                basis.right.z * (-delta.x * scale) +
                basis.up.z * (delta.y * scale);
        }
        if (hovered && io->MouseWheel != 0.0F) {
            g_painter.distance = std::clamp(
                g_painter.distance *
                    std::pow(0.88F, io->MouseWheel),
                std::max(
                    5.0F,
                    g_painter.defaultDistance * 0.45F),
                std::max(100.0F, g_painter.modelRadius * 8.0F));
        }
    }

    auto camera = CosAdaptive::Clipping::MakeOrbitCamera(
        painterCenter,
        g_painter.yaw,
        g_painter.pitch,
        g_painter.distance,
        canvasSize.x,
        canvasSize.y);
    camera.centerX += canvasOrigin.x;
    camera.centerY += canvasOrigin.y;
    g_painter.lastCameraRight = camera.right;
    g_painter.lastCameraUp = camera.up;

    const auto mouse = ImGuiMCP::GetMousePos();
    std::vector<std::uint8_t> hoverTargets(
        part.triangles.size(),
        0);
    bool hoverRestore = false;
    if (!PainterEditingLocked() &&
        !g_painter.painting &&
        hovered &&
        io != nullptr &&
        !ImGuiMCP::IsMouseDown(
            ImGuiMCP::ImGuiMouseButton_Right) &&
        !ImGuiMCP::IsMouseDown(
            ImGuiMCP::ImGuiMouseButton_Middle)) {
        hoverRestore =
            g_painter.restoreBrush != io->KeyShift;
        const auto preview =
            CosAdaptive::Clipping::PickBrushTriangles(
                part.vertices,
                part.triangles,
                camera,
                mouse.x,
                mouse.y,
                mouse.x,
                mouse.y,
                g_painter.brushPixels,
                std::max(2.0F, g_painter.distance * 0.05F));
        auto previewTargets = preview.triangles;
        if (g_painter.symmetry &&
            static_cast<std::size_t>(g_painter.selectedPart) <
                g_painter.mirrorTriangles.size())
        {
            previewTargets =
                CosAdaptive::Clipping::
                    ExpandMirroredTriangleSelection(
                        preview.triangles,
                        g_painter.mirrorTriangles[
                            static_cast<std::size_t>(
                                g_painter.selectedPart)]);
        }
        std::erase_if(
            previewTargets,
            [&](const std::uint32_t a_triangle) {
                return a_triangle < contextHidden.size() &&
                       (contextHidden[a_triangle] != 0 ||
                        contextKeepVisible[a_triangle] != 0);
            });
        for (const auto triangle : previewTargets) {
            if (triangle < hoverTargets.size()) {
                hoverTargets[triangle] = 1;
            }
        }
    }
    if (!PainterEditingLocked() &&
        hovered &&
        ImGuiMCP::IsMouseClicked(
            ImGuiMCP::ImGuiMouseButton_Left) &&
        !ImGuiMCP::IsMouseDown(
            ImGuiMCP::ImGuiMouseButton_Right) &&
        !ImGuiMCP::IsMouseDown(
            ImGuiMCP::ImGuiMouseButton_Middle)) {
        if (draft.undoHidden.size() >= 24) {
            draft.undoHidden.erase(draft.undoHidden.begin());
            draft.undoKeepVisible.erase(
                draft.undoKeepVisible.begin());
        }
        draft.undoHidden.push_back(draft.hidden);
        draft.undoKeepVisible.push_back(draft.keepVisible);
        g_painter.painting = true;
        g_painter.lastMouse = mouse;
    }
    if (g_painter.painting) {
        if (!PainterEditingLocked() &&
            ImGuiMCP::IsMouseDown(
                ImGuiMCP::ImGuiMouseButton_Left)) {
            const auto restore =
                g_painter.restoreBrush !=
                (io != nullptr && io->KeyShift);
            const auto picked =
                CosAdaptive::Clipping::PickBrushTriangles(
                    part.vertices,
                    part.triangles,
                    camera,
                    g_painter.lastMouse.x,
                    g_painter.lastMouse.y,
                    mouse.x,
                    mouse.y,
                    g_painter.brushPixels,
                    std::max(2.0F, g_painter.distance * 0.05F));
            auto pickedTriangles = picked.triangles;
            if (g_painter.symmetry &&
                static_cast<std::size_t>(g_painter.selectedPart) <
                    g_painter.mirrorTriangles.size())
            {
                pickedTriangles =
                    CosAdaptive::Clipping::
                        ExpandMirroredTriangleSelection(
                            picked.triangles,
                            g_painter.mirrorTriangles[
                                static_cast<std::size_t>(
                                    g_painter.selectedPart)]);
            }
            bool changed = false;
            bool contextProtected = false;
            for (const auto triangle : pickedTriangles) {
                if (triangle >= draft.hidden.size()) {
                    continue;
                }
                if (triangle < contextHidden.size() &&
                    (contextHidden[triangle] ||
                     contextKeepVisible[triangle])) {
                    contextProtected = true;
                    continue;
                }
                if (restore) {
                    if (!draft.keepVisible[triangle] ||
                        draft.hidden[triangle]) {
                        draft.keepVisible[triangle] = 1;
                        draft.hidden[triangle] = 0;
                        changed = true;
                    }
                } else if (!draft.hidden[triangle] ||
                           draft.keepVisible[triangle]) {
                    draft.hidden[triangle] = 1;
                    draft.keepVisible[triangle] = 0;
                    changed = true;
                }
            }
            draft.dirty = draft.dirty || changed;
            if (contextProtected) {
                g_painter.message =
                    L("mask_painter.context_protection");
            } else if (
                changed &&
                g_painter.message ==
                    L("mask_painter.context_protection")) {
                g_painter.message.clear();
            }
            g_painter.lastMouse = mouse;
        }
        if (ImGuiMCP::IsMouseReleased(
                ImGuiMCP::ImGuiMouseButton_Left) ||
            !ImGuiMCP::IsMouseDown(
                ImGuiMCP::ImGuiMouseButton_Left)) {
            g_painter.painting = false;
        }
    }

    const auto* style = ImGuiMCP::GetStyle();
    (void)style;
    auto* drawList = ImGuiMCP::GetWindowDrawList();
    if (drawList != nullptr) {
        const auto canvasMax = ImGuiMCP::ImVec2(
            canvasOrigin.x + canvasSize.x,
            canvasOrigin.y + canvasSize.y);
        ImGuiMCP::ImDrawListManager::PushClipRect(
            drawList,
            canvasOrigin,
            canvasMax,
            true);
        ImGuiMCP::ImDrawListManager::AddRectFilled(
            drawList,
            canvasOrigin,
            canvasMax,
            IM_COL32(16, 18, 22, 246),
            4.0F,
            0);

        std::vector<CosAdaptive::Clipping::BrushPoint> projectedShoe(
            g_painter.session->shoeVertices.size());
        if (g_painter.showShoe) {
            for (std::size_t vertex = 0;
                 vertex < projectedShoe.size();
                 ++vertex) {
                (void)camera.Project(
                    g_painter.session->shoeVertices[vertex],
                    projectedShoe[vertex]);
            }
            for (const auto& triangle :
                 g_painter.session->shoeTriangles) {
                const auto& a = projectedShoe[triangle[0]];
                const auto& b = projectedShoe[triangle[1]];
                const auto& c = projectedShoe[triangle[2]];
                if (a.depth <= 1.0F ||
                    b.depth <= 1.0F ||
                    c.depth <= 1.0F) {
                    continue;
                }
                const auto alpha = static_cast<int>(
                    std::clamp(g_painter.shoeAlpha, 0.05F, 0.75F) *
                    255.0F);
                ImGuiMCP::ImDrawListManager::AddTriangleFilled(
                    drawList,
                    { a.x, a.y },
                    { b.x, b.y },
                    { c.x, c.y },
                    IM_COL32(38, 150, 190, alpha));
                if (g_painter.shoeWireframe) {
                    const auto color = IM_COL32(50, 180, 220, 155);
                    ImGuiMCP::ImDrawListManager::AddLine(
                        drawList,
                        { a.x, a.y },
                        { b.x, b.y },
                        color,
                        1.0F);
                    ImGuiMCP::ImDrawListManager::AddLine(
                        drawList,
                        { b.x, b.y },
                        { c.x, c.y },
                        color,
                        1.0F);
                    ImGuiMCP::ImDrawListManager::AddLine(
                        drawList,
                        { c.x, c.y },
                        { a.x, a.y },
                        color,
                        1.0F);
                }
            }
            if (g_painter.showShoeOutline) {
                const auto outline =
                    IM_COL32(42, 220, 255, 230);
                for (const auto& edge :
                     g_painter.shoeFeatureEdges) {
                    if (edge[0] >= projectedShoe.size() ||
                        edge[1] >= projectedShoe.size()) {
                        continue;
                    }
                    const auto& a = projectedShoe[edge[0]];
                    const auto& b = projectedShoe[edge[1]];
                    if (a.depth <= 1.0F || b.depth <= 1.0F) {
                        continue;
                    }
                    ImGuiMCP::ImDrawListManager::AddLine(
                        drawList,
                        { a.x, a.y },
                        { b.x, b.y },
                        outline,
                        2.4F);
                }
            }
        }

        std::vector<CosAdaptive::Clipping::BrushPoint> projected(
            part.vertices.size());
        for (std::size_t vertex = 0; vertex < projected.size(); ++vertex) {
            (void)camera.Project(part.vertices[vertex], projected[vertex]);
        }
        std::vector<std::pair<float, std::uint32_t>> order;
        order.reserve(part.triangles.size());
        for (std::uint32_t index = 0;
             index < static_cast<std::uint32_t>(part.triangles.size());
             ++index) {
            const auto& triangle = part.triangles[index];
            const auto& a = projected[triangle[0]];
            const auto& b = projected[triangle[1]];
            const auto& c = projected[triangle[2]];
            if (a.depth <= 1.0F || b.depth <= 1.0F || c.depth <= 1.0F) {
                continue;
            }
            order.emplace_back(
                (a.depth + b.depth + c.depth) / 3.0F,
                index);
        }
        std::ranges::sort(order, [](const auto& a_left, const auto& a_right) {
            return a_left.first > a_right.first;
        });
        std::vector<std::uint32_t> hiddenTriangles;
        hiddenTriangles.reserve(order.size());
        for (const auto& [depth, index] : order) {
            (void)depth;
            const auto& triangle = part.triangles[index];
            const auto& a = projected[triangle[0]];
            const auto& b = projected[triangle[1]];
            const auto& c = projected[triangle[2]];
            const bool manualHide = draft.hidden[index] != 0;
            const bool keepVisible =
                draft.keepVisible[index] != 0;
            const bool appearanceHidden =
                index < contextHidden.size() &&
                contextHidden[index] != 0;
            const bool appearanceProtected =
                index < contextKeepVisible.size() &&
                contextKeepVisible[index] != 0;
            const bool committedKeepVisible =
                index < draft.committedKeepVisible.size() &&
                draft.committedKeepVisible[index] != 0;
            const bool restorePreview =
                keepVisible &&
                !committedKeepVisible &&
                !appearanceHidden;
            const bool hintVisible =
                suggested[index] != 0 &&
                g_painter.showHint &&
                !appearanceHidden &&
                !appearanceProtected &&
                !manualHide &&
                !keepVisible;
            const bool hidden =
                appearanceHidden ||
                (!keepVisible && manualHide);
            const bool hoveredTarget =
                index < hoverTargets.size() &&
                hoverTargets[index] != 0;
            const auto drawHoverTarget = [&]() {
                if (!hoveredTarget) {
                    return;
                }
                const auto hoverFill =
                    hoverRestore ?
                        IM_COL32(64, 225, 112, 76) :
                        IM_COL32(255, 92, 74, 66);
                const auto hoverEdge =
                    hoverRestore ?
                        IM_COL32(104, 255, 145, 245) :
                        IM_COL32(255, 145, 125, 240);
                ImGuiMCP::ImDrawListManager::AddTriangleFilled(
                    drawList,
                    { a.x, a.y },
                    { b.x, b.y },
                    { c.x, c.y },
                    hoverFill);
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { a.x, a.y },
                    { b.x, b.y },
                    hoverEdge,
                    2.4F);
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { b.x, b.y },
                    { c.x, c.y },
                    hoverEdge,
                    2.4F);
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { c.x, c.y },
                    { a.x, a.y },
                    hoverEdge,
                    2.4F);
            };
            if (hidden) {
                hiddenTriangles.push_back(index);
                continue;
            }
            ImGuiMCP::ImU32 fill = 0;
            ImGuiMCP::ImU32 edge = 0;
            if (restorePreview) {
                fill = IM_COL32(48, 176, 92, 150);
                edge = IM_COL32(90, 255, 135, 230);
            } else if (hintVisible) {
                fill = IM_COL32(255, 151, 35, 96);
                edge = IM_COL32(255, 176, 56, 248);
            } else {
                const auto& v0 = part.vertices[triangle[0]];
                const auto& v1 = part.vertices[triangle[1]];
                const auto& v2 = part.vertices[triangle[2]];
                const auto ux = v1.x - v0.x;
                const auto uy = v1.y - v0.y;
                const auto uz = v1.z - v0.z;
                const auto vx = v2.x - v0.x;
                const auto vy = v2.y - v0.y;
                const auto vz = v2.z - v0.z;
                const auto nx = uy * vz - uz * vy;
                const auto ny = uz * vx - ux * vz;
                const auto nz = ux * vy - uy * vx;
                const auto length =
                    std::sqrt(nx * nx + ny * ny + nz * nz);
                const auto shade =
                    length > 1.0E-6F ?
                    std::clamp(
                        std::abs(
                            (nx * camera.forward.x +
                             ny * camera.forward.y +
                             nz * camera.forward.z) /
                            length) *
                                0.48F +
                            0.40F,
                        0.30F,
                        0.95F) :
                    0.55F;
                const auto channel =
                    static_cast<int>(205.0F * shade);
                fill = IM_COL32(channel, channel, channel, 235);
                edge = IM_COL32(235, 235, 235, 120);
            }
            ImGuiMCP::ImDrawListManager::AddTriangleFilled(
                drawList,
                { a.x, a.y },
                { b.x, b.y },
                { c.x, c.y },
                fill);
            if (restorePreview || hintVisible) {
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { a.x, a.y },
                    { b.x, b.y },
                    edge,
                    hintVisible ? 2.6F : 1.5F);
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { b.x, b.y },
                    { c.x, c.y },
                    edge,
                    hintVisible ? 2.6F : 1.5F);
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { c.x, c.y },
                    { a.x, a.y },
                    edge,
                    hintVisible ? 2.6F : 1.5F);
            }
            drawHoverTarget();
        }
        // Hidden faces are a distinct red x-ray layer. Drawing them after the
        // ordinary depth-sorted surface makes this switch visibly reliable:
        // checked keeps erased faces inspectable, unchecked removes them.
        for (const auto index : hiddenTriangles) {
            const auto& triangle = part.triangles[index];
            const auto& a = projected[triangle[0]];
            const auto& b = projected[triangle[1]];
            const auto& c = projected[triangle[2]];
            if (g_painter.showHidden) {
                ImGuiMCP::ImDrawListManager::AddTriangleFilled(
                    drawList,
                    { a.x, a.y },
                    { b.x, b.y },
                    { c.x, c.y },
                    IM_COL32(190, 52, 46, 126));
                const auto hiddenEdge =
                    IM_COL32(255, 96, 76, 232);
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { a.x, a.y },
                    { b.x, b.y },
                    hiddenEdge,
                    2.2F);
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { b.x, b.y },
                    { c.x, c.y },
                    hiddenEdge,
                    2.2F);
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { c.x, c.y },
                    { a.x, a.y },
                    hiddenEdge,
                    2.2F);
            }
            if (index < hoverTargets.size() &&
                hoverTargets[index] != 0) {
                const auto hoverFill =
                    hoverRestore ?
                        IM_COL32(64, 225, 112, 76) :
                        IM_COL32(255, 92, 74, 66);
                const auto hoverEdge =
                    hoverRestore ?
                        IM_COL32(104, 255, 145, 245) :
                        IM_COL32(255, 145, 125, 240);
                ImGuiMCP::ImDrawListManager::AddTriangleFilled(
                    drawList,
                    { a.x, a.y },
                    { b.x, b.y },
                    { c.x, c.y },
                    hoverFill);
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { a.x, a.y },
                    { b.x, b.y },
                    hoverEdge,
                    2.4F);
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { b.x, b.y },
                    { c.x, c.y },
                    hoverEdge,
                    2.4F);
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { c.x, c.y },
                    { a.x, a.y },
                    hoverEdge,
                    2.4F);
            }
        }
        if (g_painter.showStockingOutline) {
            const auto outline =
                IM_COL32(232, 236, 240, 176);
            for (const auto& edge :
                 g_painter.partFeatureEdges[
                     static_cast<std::size_t>(
                         g_painter.selectedPart)]) {
                if (edge[0] >= projected.size() ||
                    edge[1] >= projected.size()) {
                    continue;
                }
                const auto& a = projected[edge[0]];
                const auto& b = projected[edge[1]];
                if (a.depth <= 1.0F || b.depth <= 1.0F) {
                    continue;
                }
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { a.x, a.y },
                    { b.x, b.y },
                    outline,
                    1.15F);
            }
        }
        if (g_painter.showShoe &&
            g_painter.shoeXray &&
            !projectedShoe.empty()) {
            // 鞋子透视层：在袜子之后用低透明青色重画鞋面和轮廓，
            // 让袜子擦除后是否仍与高跟重叠可以直接肉眼判断。
            for (const auto& triangle :
                 g_painter.session->shoeTriangles) {
                const auto& a = projectedShoe[triangle[0]];
                const auto& b = projectedShoe[triangle[1]];
                const auto& c = projectedShoe[triangle[2]];
                if (a.depth <= 1.0F ||
                    b.depth <= 1.0F ||
                    c.depth <= 1.0F) {
                    continue;
                }
                ImGuiMCP::ImDrawListManager::AddTriangleFilled(
                    drawList,
                    { a.x, a.y },
                    { b.x, b.y },
                    { c.x, c.y },
                    IM_COL32(38, 196, 235, 26));
                if (g_painter.shoeWireframe) {
                    const auto color =
                        IM_COL32(65, 225, 255, 72);
                    ImGuiMCP::ImDrawListManager::AddLine(
                        drawList,
                        { a.x, a.y },
                        { b.x, b.y },
                        color,
                        1.0F);
                    ImGuiMCP::ImDrawListManager::AddLine(
                        drawList,
                        { b.x, b.y },
                        { c.x, c.y },
                        color,
                        1.0F);
                    ImGuiMCP::ImDrawListManager::AddLine(
                        drawList,
                        { c.x, c.y },
                        { a.x, a.y },
                        color,
                        1.0F);
                }
            }
            for (const auto& edge :
                 g_painter.shoeFeatureEdges) {
                if (edge[0] >= projectedShoe.size() ||
                    edge[1] >= projectedShoe.size()) {
                    continue;
                }
                const auto& a = projectedShoe[edge[0]];
                const auto& b = projectedShoe[edge[1]];
                if (a.depth <= 1.0F || b.depth <= 1.0F) {
                    continue;
                }
                ImGuiMCP::ImDrawListManager::AddLine(
                    drawList,
                    { a.x, a.y },
                    { b.x, b.y },
                    IM_COL32(57, 224, 255, 210),
                    2.1F);
            }
        }
        if (!PainterEditingLocked() && (hovered || active)) {
            const auto restore =
                g_painter.restoreBrush !=
                (io != nullptr && io->KeyShift);
            ImGuiMCP::ImDrawListManager::AddCircle(
                drawList,
                mouse,
                g_painter.brushPixels,
                restore ?
                    IM_COL32(95, 255, 135, 240) :
                    IM_COL32(255, 92, 74, 240),
                40,
                2.0F);
        }
        ImGuiMCP::ImDrawListManager::PopClipRect(drawList);
    }
    TextColoredWrapped(
        ImGuiMCP::ImVec4(1.0F, 0.69F, 0.22F, 1.0F),
        "%s",
        L("mask_painter.legend_hint").c_str());
    if (!g_painter.session->barefoot &&
        !g_painter.session->shoeGeometryAvailable) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.72F, 0.25F, 1.0F),
            "%s",
            L("mask_painter.no_shoe_mesh_hint").c_str());
    }
    TextWrappedUnformatted(
        L("mask_painter.legend_effects"));
    TextWrappedUnformatted(L("mask_painter.legend_controls"));
    ImGuiMCP::EndChild();

    // 底部操作栏固定在当前页面子区域内；按钮可自动换行，不覆盖画布。
    ImGuiMCP::BeginChild(
        "##clip-painter-footer",
        ImGuiMCP::ImVec2(0.0F, footerHeight),
        ImGuiMCP::ImGuiChildFlags_Border |
            ImGuiMCP::ImGuiChildFlags_AlwaysUseWindowPadding,
        0);
    const bool returned = DrawClipMaskPainterFooter(
        a_manager,
        snapshot,
        canSaveMorph);
    ImGuiMCP::EndChild();
    ImGuiMCP::EndChild();
    if (returned) {
        return;
    }
}

void DrawCurrentShoeClippingControls(Manager& a_manager,
                                     const Snapshot& a_snapshot)
{
    const auto settings = a_manager.GetSettings();
    const auto runtimeStatus =
        CosAdaptive::Clipping::Runtime::GetSingleton().GetStatus();
    g_ui.runtimeShapeApplied = runtimeStatus.shapeFitApplied;
    g_ui.runtimeClippingApplied = runtimeStatus.clippingApplied;
    g_ui.safeUninstallMode = settings.safeUninstallMode;

    if (settings.safeUninstallMode) {
        TextDisabledWrapped(
            "%s",
            L("settings.safe_pauses_equipment_controls").c_str());
        g_ui.shapeFitDirty = false;
        g_ui.clippingDirty = false;
        return;
    }

    constexpr auto cardFlags =
        ImGuiMCP::ImGuiChildFlags_Border |
        ImGuiMCP::ImGuiChildFlags_AlwaysUseWindowPadding |
        ImGuiMCP::ImGuiChildFlags_AutoResizeY;

    ImGuiMCP::BeginChild(
        "shape-fit-card",
        ImGuiMCP::ImVec2(0.0F, 0.0F),
        cardFlags,
        0);
    ImGuiMCP::SeparatorText(L("settings.shape_fit_title").c_str());
    bool shapeFitEnabled = settings.shapeFitExperiment;
    const bool shapeFitTransactionBusy =
        g_ui.pendingSaveRequest != 0 ||
        runtimeStatus.shapeFitSavePending ||
        runtimeStatus.shapeFitState ==
            CosAdaptive::Clipping::ShapeFitState::pending;
    const auto shapeFitSwitchLabel = std::format(
        "{}##shape-fit-experiment",
        L("settings.shape_fit_toggle"));
    ImGuiMCP::BeginDisabled(
        shapeFitTransactionBusy);
    if (ImGuiMCP::Checkbox(
            shapeFitSwitchLabel.c_str(),
            &shapeFitEnabled)) {
        a_manager.SetSetting(
            SettingId::kShapeFitExperiment,
            shapeFitEnabled);
    }
    ImGuiMCP::EndDisabled();
    if (ImGuiMCP::IsItemHovered()) {
        ShowWrappedTooltip(
            L(shapeFitTransactionBusy ?
                  "settings.shape_fit_toggle_busy" :
                  "settings.shape_fit_experiment_help"));
    }
    if (!shapeFitEnabled) {
        g_ui.shapeFitDirty = false;
        TextDisabledWrapped(
            "%s",
            L("settings.shape_fit_default_off").c_str());
    } else {
        const auto committedStrength =
            a_snapshot.clippingShapeFit ?
                a_snapshot.clippingShapeFitStrength :
                0;
        if (g_ui.shapeFitShoeKey != a_snapshot.shoeKey ||
            g_ui.committedShapeFitStrength != committedStrength ||
            g_ui.committedShapeFitEnabled != a_snapshot.clippingShapeFit) {
            g_ui.shapeFitShoeKey = a_snapshot.shoeKey;
            g_ui.committedShapeFitStrength = committedStrength;
            g_ui.committedShapeFitEnabled = a_snapshot.clippingShapeFit;
            g_ui.pendingShapeFitStrength =
                static_cast<float>(committedStrength);
        }
        const auto roundedShapeFit =
            static_cast<int>(g_ui.pendingShapeFitStrength + 0.5F);
        const auto shapeFitStrength = roundedShapeFit;
        const bool shapeFitDraftChanged =
            roundedShapeFit != g_ui.committedShapeFitStrength;
        g_ui.shapeFitDirty = shapeFitDraftChanged;
        DrawStrengthLabel(
            "##shape-fit-strength-label",
            L("settings.shape_fit_strength"),
            roundedShapeFit);
        ImGuiMCP::SetNextItemWidth(
            std::max(
                180.0F,
                ImGuiMCP::GetContentRegionAvail().x - 8.0F));
        if (shapeFitDraftChanged) {
            ImGuiMCP::PushStyleColor(
                ImGuiMCP::ImGuiCol_FrameBg,
                ImGuiMCP::ImVec4(0.34F, 0.27F, 0.12F, 1.0F));
        }
        ImGuiMCP::SliderFloat(
            "##shape-fit-strength",
            &g_ui.pendingShapeFitStrength,
            0.0F,
            100.0F,
            "%.0f%%");
        if (shapeFitDraftChanged) {
            ImGuiMCP::PopStyleColor();
        }
        if (ImGuiMCP::IsItemHovered()) {
            ShowWrappedTooltip(
                L("settings.clipping_shape_fit_strength_help"));
        }
        if (shapeFitStrength == 0) {
            TextDisabledWrapped(
                "%s",
                L("settings.shape_fit_strength_off").c_str());
        }
        if (g_ui.shapeFitDirty) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(1.0F, 0.72F, 0.25F, 1.0F),
                "%s",
                L("settings.shape_fit_pending_save_close").c_str());
        }

        ActionFlow shapingActions;
        const bool canAutoCalibrate =
            !shapeFitTransactionBusy &&
            a_snapshot.dataValid &&
            !a_snapshot.legacyConflict &&
            !a_snapshot.shoeKey.empty() &&
            a_snapshot.stockingApplicable &&
            a_snapshot.profileVerified &&
            !a_snapshot.previewStateStale &&
            a_snapshot.skeeAvailable &&
            a_manager.CanWriteNormalMorphs();
        const auto autoCalibrateLabel = std::format(
            "{}##shape-fit-auto-calibrate",
            L("settings.shape_fit_auto_calibrate"));
        if (DrawCompactButton(
                shapingActions,
                autoCalibrateLabel,
                L("settings.shape_fit_auto_calibrate_help"),
                canAutoCalibrate)) {
            g_ui.pendingShapeFitStrength = static_cast<float>(
                CosAdaptive::kUnknownShoeShapeFitStrengthDefault);
            g_ui.shapeFitDirty = false;
            a_manager.AutoCalibrateCurrent();
        }
        const auto shapeFitRefreshMeshLabel = std::format(
            "{}##shape-fit-refresh-mesh",
            L("settings.shape_fit_refresh_mesh"));
        const bool canRefreshStockingMesh =
            a_snapshot.stockingApplicable &&
            a_snapshot.profileVerified &&
            !a_snapshot.previewStateStale &&
            g_ui.pendingSaveRequest == 0;
        if (DrawCompactButton(
                shapingActions,
                shapeFitRefreshMeshLabel,
                L("settings.shape_fit_refresh_mesh_help"),
                canRefreshStockingMesh)) {
            a_manager.RefreshStockingMesh();
        }

        if (runtimeStatus.fitTargetPartitions != 0)
        {
            TextDisabledWrapped(
                L("settings.shape_fit_detected_fmt").c_str(),
                runtimeStatus.fitTargetPartitions,
                runtimeStatus.fitTargetVertices,
                runtimeStatus.fitUsedSourceFeet ?
                    L("settings.shape_fit_source_feet").c_str() :
                    L("settings.shape_fit_source_weights").c_str());
        }
        if (runtimeStatus.shapeFitApplied &&
            runtimeStatus.fittedBoundVertices != 0)
        {
            TextDisabledWrapped(
                L("settings.shape_fit_binding_fmt").c_str(),
                runtimeStatus.fittedBoundVertices,
                runtimeStatus.fitClearanceFixes,
                runtimeStatus.fitLocalFallbacks);
        }
		if (runtimeStatus.lastAutoCalibrationFailure !=
		    CosAdaptive::Clipping::ShapeFitState::disabled)
		{
			const char* failureKey =
				"settings.shape_fit_auto_failed_restored";
			switch (runtimeStatus.lastAutoCalibrationFailure)
			{
			case CosAdaptive::Clipping::ShapeFitState::
				rejectedFlips:
				failureKey =
					"settings.shape_fit_auto_failed_flips";
				break;
			case CosAdaptive::Clipping::ShapeFitState::
				rejectedStretch:
				failureKey =
					"settings.shape_fit_auto_failed_stretch";
				break;
			case CosAdaptive::Clipping::ShapeFitState::
				missingFeet:
				failureKey =
					"settings.shape_fit_auto_failed_missing_feet";
				break;
			default:
				break;
			}
			TextColoredWrapped(
				ImGuiMCP::ImVec4(1.0F, 0.45F, 0.35F, 1.0F),
				"%s",
				L(failureKey).c_str());
		}
        if (!runtimeStatus.shapeFitSavePending) {
            if (runtimeStatus.shapeFitState ==
            CosAdaptive::Clipping::ShapeFitState::applied) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(0.45F, 0.90F, 0.55F, 1.0F),
                L("settings.shape_fit_status_applied_fmt").c_str(),
                runtimeStatus.movedVertices,
                runtimeStatus.fittedBoundVertices,
                runtimeStatus.fitLocalFallbacks);
        } else if (runtimeStatus.shapeFitState ==
                   CosAdaptive::Clipping::ShapeFitState::topologyFallback) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(0.35F, 0.80F, 1.0F, 1.0F),
                L("settings.shape_fit_status_topology_fallback_fmt").c_str(),
                runtimeStatus.movedVertices,
                runtimeStatus.shapeFitStrengthApplied,
                runtimeStatus.fitLocalFallbacks);
        } else if (runtimeStatus.shapeFitState ==
                   CosAdaptive::Clipping::ShapeFitState::reduced) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(1.0F, 0.72F, 0.25F, 1.0F),
                L("settings.shape_fit_status_reduced_fmt").c_str(),
                runtimeStatus.movedVertices,
                runtimeStatus.shapeFitStrengthApplied,
                runtimeStatus.fitLocalFallbacks);
        } else if (runtimeStatus.shapeFitState ==
                   CosAdaptive::Clipping::ShapeFitState::pending) {
            TextDisabledWrapped(
                "%s",
                L("settings.shape_fit_status_background").c_str());
        } else if (runtimeStatus.shapeFitState ==
                   CosAdaptive::Clipping::ShapeFitState::
                       skippedForPenetration) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(1.0F, 0.70F, 0.20F, 1.0F),
                "%s",
                L("settings.shape_fit_status_skipped_penetration").c_str());
        } else if (runtimeStatus.shapeFitState ==
                   CosAdaptive::Clipping::ShapeFitState::missingFeet) {
            TextDisabledWrapped(
                "%s",
                L("settings.shape_fit_status_missing_feet").c_str());
        } else if (runtimeStatus.shapeFitState ==
                   CosAdaptive::Clipping::ShapeFitState::
                       missingSourceWeights) {
            TextDisabledWrapped(
                "%s",
                L("settings.shape_fit_status_missing_source_weights")
                    .c_str());
        } else if (runtimeStatus.shapeFitState ==
                   CosAdaptive::Clipping::ShapeFitState::
                       missingTargetWeights) {
            TextDisabledWrapped(
                "%s",
                L("settings.shape_fit_status_missing_target_weights")
                    .c_str());
        } else if (runtimeStatus.shapeFitState ==
                   CosAdaptive::Clipping::ShapeFitState::ambiguousFeet) {
            TextDisabledWrapped(
                "%s",
                L("settings.shape_fit_status_ambiguous_feet").c_str());
        } else if (runtimeStatus.shapeFitState ==
                   CosAdaptive::Clipping::ShapeFitState::
                       calibrationRequired) {
            TextDisabledWrapped(
                "%s",
                L("settings.shape_fit_status_calibration_required")
                    .c_str());
        } else if (runtimeStatus.shapeFitState ==
			           CosAdaptive::Clipping::ShapeFitState::
			               rejectedFlips) {
				TextDisabledWrapped(
					"%s",
					L("settings.shape_fit_status_rejected_flips")
						.c_str());
			} else if (runtimeStatus.shapeFitState ==
			           CosAdaptive::Clipping::ShapeFitState::
			               rejectedStretch) {
				TextDisabledWrapped(
					"%s",
					L("settings.shape_fit_status_rejected_stretch")
						.c_str());
			} else if (runtimeStatus.shapeFitState ==
                   CosAdaptive::Clipping::ShapeFitState::noSafeVertices) {
            TextDisabledWrapped(
                "%s",
                L("settings.shape_fit_status_no_safe_vertices").c_str());
            } else if (shapeFitStrength > 0) {
                TextDisabledWrapped(
                    "%s",
                    L("settings.shape_fit_status_pending").c_str());
            }
        }
    }
    ImGuiMCP::EndChild();

    ImGuiMCP::BeginChild(
        "clipping-card",
        ImGuiMCP::ImVec2(0.0F, 0.0F),
        cardFlags,
        0);
    ImGuiMCP::SeparatorText(L("settings.clipping_title").c_str());
    bool clippingEnabled = settings.clippingExperiment;
    const auto clippingSwitchLabel = std::format(
        "{}##clipping-experiment",
        L("settings.clipping_experiment"));
    if (ImGuiMCP::Checkbox(
            clippingSwitchLabel.c_str(),
            &clippingEnabled)) {
        a_manager.SetSetting(
            SettingId::kClippingExperiment,
            clippingEnabled);
    }
    if (ImGuiMCP::IsItemHovered()) {
        ShowWrappedTooltip(L("settings.clipping_experiment_help"));
    }
    if (!clippingEnabled) {
        g_ui.clippingDirty = false;
        TextDisabledWrapped(
            "%s",
            L("settings.clipping_default_off").c_str());
    } else {
#if 0
        if (g_ui.clippingShoeKey != a_snapshot.shoeKey ||
            g_ui.committedSurfaceStrength !=
                a_snapshot.clippingSurfaceStrength ||
            g_ui.committedToeStrength !=
                a_snapshot.clippingToeStrength ||
            g_ui.committedIslandCleanup !=
                a_snapshot.clippingIslandCleanup ||
            g_ui.committedSurfaceCurveVersion !=
                a_snapshot.clippingSurfaceCurveVersion) {
            g_ui.clippingShoeKey = a_snapshot.shoeKey;
            g_ui.committedSurfaceStrength =
                a_snapshot.clippingSurfaceStrength;
            g_ui.committedToeStrength =
                a_snapshot.clippingToeStrength;
            g_ui.committedIslandCleanup =
                a_snapshot.clippingIslandCleanup;
            g_ui.committedSurfaceCurveVersion =
                a_snapshot.clippingSurfaceCurveVersion;
            g_ui.pendingSurfaceStrength =
                static_cast<float>(a_snapshot.clippingSurfaceStrength);
            g_ui.pendingToeStrength =
                static_cast<float>(a_snapshot.clippingToeStrength);
            g_ui.pendingIslandCleanup =
                a_snapshot.clippingIslandCleanup;
        }

        const auto islandCleanupLabel = std::format(
            "{}##clipping-island-cleanup",
            L("settings.clipping_island_cleanup"));
        const bool islandDraftChanged =
            g_ui.pendingIslandCleanup !=
            g_ui.committedIslandCleanup;
        if (islandDraftChanged) {
            ImGuiMCP::PushStyleColor(
                ImGuiMCP::ImGuiCol_FrameBg,
                ImGuiMCP::ImVec4(0.34F, 0.27F, 0.12F, 1.0F));
        }
        ImGuiMCP::Checkbox(
            islandCleanupLabel.c_str(),
            &g_ui.pendingIslandCleanup);
        if (islandDraftChanged) {
            ImGuiMCP::PopStyleColor();
        }
        if (ImGuiMCP::IsItemHovered()) {
            ShowWrappedTooltip(
                L("settings.clipping_island_cleanup_help"));
        }

        const auto roundedSurface =
            static_cast<int>(g_ui.pendingSurfaceStrength + 0.5F);
        const bool surfaceDraftChanged =
            roundedSurface != g_ui.committedSurfaceStrength;
        DrawStrengthLabel(
            "##clipping-surface-strength-label",
            L("settings.clipping_surface_strength"),
            roundedSurface);
        ImGuiMCP::SetNextItemWidth(
            std::max(
                180.0F,
                ImGuiMCP::GetContentRegionAvail().x - 8.0F));
        if (surfaceDraftChanged) {
            ImGuiMCP::PushStyleColor(
                ImGuiMCP::ImGuiCol_FrameBg,
                ImGuiMCP::ImVec4(0.34F, 0.27F, 0.12F, 1.0F));
        }
        ImGuiMCP::SliderFloat(
            "##clipping-surface-strength",
            &g_ui.pendingSurfaceStrength,
            0.0F,
            100.0F,
            "%.0f%%");
        if (surfaceDraftChanged) {
            ImGuiMCP::PopStyleColor();
        }
        if (ImGuiMCP::IsItemHovered()) {
            ShowWrappedTooltip(
                L("settings.clipping_surface_strength_help"));
        }
        if (roundedSurface == 0) {
            TextDisabledWrapped(
                "%s",
                L("settings.clipping_surface_strength_off").c_str());
        }
        if (g_ui.committedSurfaceCurveVersion <
            CosAdaptive::kUnknownShoeClippingSurfaceCurveVersion) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(1.0F, 0.72F, 0.25F, 1.0F),
                "%s",
                L("settings.clipping_old_mapping").c_str());
        }

        const auto roundedToe =
            static_cast<int>(g_ui.pendingToeStrength + 0.5F);
        const bool toeDraftChanged =
            roundedToe != g_ui.committedToeStrength;
        DrawStrengthLabel(
            "##clipping-toe-strength-label",
            L("settings.clipping_toe_strength"),
            roundedToe);
        ImGuiMCP::SetNextItemWidth(
            std::max(
                180.0F,
                ImGuiMCP::GetContentRegionAvail().x - 8.0F));
        if (toeDraftChanged) {
            ImGuiMCP::PushStyleColor(
                ImGuiMCP::ImGuiCol_FrameBg,
                ImGuiMCP::ImVec4(0.34F, 0.27F, 0.12F, 1.0F));
        }
        ImGuiMCP::SliderFloat(
            "##clipping-toe-strength",
            &g_ui.pendingToeStrength,
            0.0F,
            100.0F,
            "%.0f%%");
        if (toeDraftChanged) {
            ImGuiMCP::PopStyleColor();
        }
        if (ImGuiMCP::IsItemHovered()) {
            ShowWrappedTooltip(
                L("settings.clipping_toe_strength_help"));
        }

        g_ui.clippingDirty =
            roundedSurface != g_ui.committedSurfaceStrength ||
            roundedToe != g_ui.committedToeStrength ||
            g_ui.pendingIslandCleanup !=
                g_ui.committedIslandCleanup ||
            g_ui.committedSurfaceCurveVersion <
                CosAdaptive::kUnknownShoeClippingSurfaceCurveVersion;
        if (g_ui.clippingDirty) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(1.0F, 0.72F, 0.25F, 1.0F),
                "%s",
                L("settings.clipping_tuning_pending").c_str());
        }

        ActionFlow clippingActions;
        ImGuiMCP::PushStyleColor(
            ImGuiMCP::ImGuiCol_Button,
            ImGuiMCP::ImVec4(0.14F, 0.39F, 0.64F, 1.0F));
        const auto clippingApplyLabel = std::format(
            "{}##clipping-tuning-apply",
            L("settings.clipping_tuning_apply"));
        if (DrawCompactButton(
                clippingActions,
                clippingApplyLabel,
                L("settings.clipping_tuning_apply_help"),
                g_ui.clippingDirty &&
                    !a_snapshot.shoeKey.empty() &&
                    g_ui.pendingSaveRequest == 0)) {
            a_manager.SetClippingTuning(
                a_snapshot.shoeKey,
                roundedSurface,
                roundedToe,
                g_ui.pendingIslandCleanup);
        }
        ImGuiMCP::PopStyleColor();
        const auto clippingResetLabel = std::format(
            "{}##clipping-tuning-reset",
            L("settings.clipping_tuning_reset"));
        if (DrawCompactButton(
                clippingActions,
                clippingResetLabel,
                L("settings.clipping_tuning_reset_help"),
                !a_snapshot.shoeKey.empty() &&
                    g_ui.pendingSaveRequest == 0)) {
            g_ui.pendingSurfaceStrength = static_cast<float>(
                CosAdaptive::
                    kUnknownShoeClippingSurfaceStrengthDefault);
            g_ui.pendingToeStrength = static_cast<float>(
                CosAdaptive::kUnknownShoeClippingToeStrengthDefault);
            g_ui.pendingIslandCleanup = false;
        }
        ActionFlow maskPainterActions;
        const auto canOpenMaskPainter =
            g_frameworkCapabilities.painterAvailable &&
            clippingEnabled &&
            !a_snapshot.shoeKey.empty() &&
            !g_ui.clippingDirty &&
            g_ui.pendingSaveRequest == 0;
        if (DrawCompactButton(
                maskPainterActions,
                L("settings.clipping_mask_painter_open"),
                g_frameworkCapabilities.painterAvailable ?
                    L("settings.clipping_mask_painter_open_help") :
                    L("settings.clipping_mask_painter_unavailable"),
                canOpenMaskPainter)) {
            BeginClipPainter();
        }
        if (runtimeStatus.manualHiddenTriangles != 0 ||
            runtimeStatus.manualKeptTriangles != 0) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(0.45F, 0.90F, 0.55F, 1.0F),
                L("settings.clipping_manual_status_fmt").c_str(),
                runtimeStatus.manualHiddenTriangles,
                runtimeStatus.manualKeptTriangles);
        }

        if (runtimeStatus.clippingState ==
            CosAdaptive::Clipping::ClippingState::applied) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(0.45F, 0.90F, 0.55F, 1.0F),
                L("settings.clipping_status_sources_fmt").c_str(),
                runtimeStatus.hiddenTriangles,
                runtimeStatus.surfaceDirectTriangles,
                runtimeStatus.surfaceEdgeTriangles,
                runtimeStatus.toeDirectTriangles,
                runtimeStatus.toeEdgeTriangles,
                runtimeStatus.footSoleIslandTriangles,
                runtimeStatus.footSoleBridgeTriangles);
        } else if (runtimeStatus.clippingState ==
                   CosAdaptive::Clipping::ClippingState::noShoeSurface) {
            TextDisabledWrapped(
                "%s",
                L("settings.clipping_status_no_shoe").c_str());
        } else if (runtimeStatus.clippingState ==
                   CosAdaptive::Clipping::ClippingState::noCandidate) {
            TextDisabledWrapped(
                "%s",
                L("settings.clipping_status_no_candidate").c_str());
        } else if (roundedSurface == 0 &&
                   roundedToe == 0 &&
                   !g_ui.pendingIslandCleanup) {
            TextDisabledWrapped(
                "%s",
                L("settings.clipping_all_modes_off").c_str());
        } else {
            TextDisabledWrapped(
                "%s",
                L("settings.clipping_status_pending").c_str());
        }
#endif
        TextDisabledWrapped(
            "%s",
            L("settings.clipping_manual_only_help").c_str());
        if (runtimeStatus.manualHiddenTriangles != 0 ||
            runtimeStatus.manualKeptTriangles != 0) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(0.45F, 0.90F, 0.55F, 1.0F),
                L("settings.clipping_manual_status_fmt").c_str(),
                runtimeStatus.manualHiddenTriangles,
                runtimeStatus.manualKeptTriangles);
        } else {
            TextDisabledWrapped(
                "%s",
                L("settings.clipping_manual_empty").c_str());
        }
    }
    ImGuiMCP::EndChild();

    if (ImGuiMCP::CollapsingHeader(
            L("settings.runtime_diagnostics").c_str())) {
        TextDisabledWrapped(
            "%s",
            runtimeStatus.text.empty() ?
                L("settings.runtime_status_empty").c_str() :
                runtimeStatus.text.c_str());
    }
}
#endif

void DrawShoeRecordArchive(Manager& a_manager,
                           const Snapshot& a_snapshot)
{
    const auto menuSettings = a_manager.GetSettings();
    const bool safePaused = menuSettings.safeUninstallMode;
    static char search[128]{};
    static int sourceFilter = 0;
    static bool currentFirst = true;

    ImGuiMCP::SeparatorText(L("shoes.list_section").c_str());
    TextWrappedUnformatted(L("shoes.search_label"));
    ImGuiMCP::SetNextItemWidth(
        std::max(180.0F, ImGuiMCP::GetContentRegionAvail().x - 8.0F));
    ImGuiMCP::InputText("##shoe-search", search, sizeof(search));

    const std::vector<std::string> filterLabels{
        L("shoes.filter.all"),
        L("shoes.filter.builtin"),
        L("shoes.filter.player"),
        L("shoes.filter.external"),
    };
    std::vector<const char*> filterPointers;
    filterPointers.reserve(filterLabels.size());
    for (const auto& label : filterLabels) {
        filterPointers.emplace_back(label.c_str());
    }
    TextWrappedUnformatted(L("shoes.filter.label"));
    ImGuiMCP::SetNextItemWidth(
        std::max(180.0F, ImGuiMCP::GetContentRegionAvail().x - 8.0F));
    ImGuiMCP::Combo("##shoe-source-filter",
                    &sourceFilter,
                    filterPointers.data(),
                    static_cast<int>(filterPointers.size()));
    const auto currentFirstLabel =
        std::format("{}##shoe-current-first", L("shoes.current_first"));
    ImGuiMCP::Checkbox(currentFirstLabel.c_str(), &currentFirst);

    auto rows = a_snapshot.rows;
    const auto query = LowerCopy(search);
    if (!query.empty()) {
        std::erase_if(rows, [&](const auto& row) {
            return !LowerCopy(row.name).contains(query) &&
                   !LowerCopy(row.key).contains(query);
        });
    }
    std::erase_if(rows, [&](const auto& row) {
        return !SourceMatches(row, sourceFilter);
    });
    if (currentFirst) {
        std::ranges::stable_sort(
            rows,
            [](const auto& a_lhs, const auto& a_rhs) {
                return a_lhs.current > a_rhs.current;
            });
    }

    constexpr auto tableFlags =
        ImGuiMCP::ImGuiTableFlags_Resizable |
        ImGuiMCP::ImGuiTableFlags_Reorderable |
        ImGuiMCP::ImGuiTableFlags_Hideable |
        ImGuiMCP::ImGuiTableFlags_RowBg |
        ImGuiMCP::ImGuiTableFlags_BordersOuter |
        ImGuiMCP::ImGuiTableFlags_ScrollY |
        ImGuiMCP::ImGuiTableFlags_SizingStretchProp;
    const auto* style = ImGuiMCP::GetStyle();
    const auto currentColumnWidth =
        ImGuiMCP::CalcTextSize(L("shoes.table.current").c_str()).x +
        style->CellPadding.x * 2.0F;
    const auto actionButtonWidth =
        std::max(
            ImGuiMCP::CalcTextSize(
                L("shoes.action.restore").c_str())
                .x,
            std::max(
                ImGuiMCP::CalcTextSize(
                    L("shoes.action.delete").c_str())
                    .x,
                ImGuiMCP::CalcTextSize(
                    L("shoes.action.delete_all").c_str())
                    .x)) +
        (style->FramePadding.x + 3.0F) * 2.0F;
    const auto actionColumnWidth =
        std::max(
            actionButtonWidth,
            ImGuiMCP::CalcTextSize(
                L("shoes.table.actions").c_str())
                .x) +
        style->CellPadding.x * 2.0F;

    if (ImGuiMCP::BeginTable(
            "cos-shoes",
            6,
            tableFlags,
            ImGuiMCP::ImVec2(0.0F, 320.0F))) {
        ImGuiMCP::TableSetupColumn(
            L("shoes.table.current").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthFixed,
            currentColumnWidth);
        ImGuiMCP::TableSetupColumn(
            L("shoes.table.shoe").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            3.0F);
        ImGuiMCP::TableSetupColumn(
            L("shoes.table.state").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.35F);
        ImGuiMCP::TableSetupColumn(
            L("shoes.table.fit").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.65F);
        ImGuiMCP::TableSetupColumn(
            L("shoes.table.asset").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.0F);
        ImGuiMCP::TableSetupColumn(
            L("shoes.table.actions").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthFixed,
            actionColumnWidth);
        ImGuiMCP::TableSetupScrollFreeze(0, 1);
        ImGuiMCP::TableHeadersRow();
        for (const auto& row : rows) {
            ImGuiMCP::TableNextRow();
            ImGuiMCP::TableSetColumnIndex(0);
            if (row.current) {
                ImGuiMCP::TextColored(
                    ImGuiMCP::ImVec4(0.35F, 0.90F, 0.45F, 1.0F),
                    L("common.current").c_str());
            } else {
                ImGuiMCP::TextUnformatted("");
            }
            ImGuiMCP::TableSetColumnIndex(1);
            TextWrappedWithTooltip(row.name, row.name);
            ImGuiMCP::TextWrapped("%s", row.key.c_str());
            if (ImGuiMCP::IsItemHovered()) {
                ShowWrappedTooltip(row.key);
            }
            ImGuiMCP::TableSetColumnIndex(2);
            ImGuiMCP::TextWrapped(
                "%s",
                YesNo(row.enabled).c_str());
            TextDisabledWrapped(
                L("shoes.table.source_fmt").c_str(),
                SourceDisplay(row.source).c_str());
            ImGuiMCP::TableSetColumnIndex(3);
            bool showed = false;
            if (row.hasNoheel) {
                ImGuiMCP::TextWrapped(
                    L("shoes.table.angle_value_fmt").c_str(),
                    FormatFloat(row.noheel).c_str());
                ImGuiMCP::TextWrapped(
                    "%s",
                    FootStateDisplay(row.heelElevation).c_str());
                showed = true;
            }
            if (row.hasShapeFitCache) {
                TextWrappedWithTooltip(
                    CosAdaptive::Localization::Format(
                        "shoes.table.shape_fit_cache_fmt",
                        row.shapeFitStrength,
                        row.shapeFitMovedVertices),
                    CosAdaptive::Localization::Tr(
                        "shoes.table.shape_fit_cache_help"));
                showed = true;
            }
            if (row.hasClippingMasks) {
                TextDisabledWrapped(
                    L("shoes.table.clipping_cache_fmt").c_str(),
                    row.clippingMaskRecords,
                    row.clippingMaskHiddenTriangles);
                showed = true;
            }
            if (row.hasShapeFitTuning ||
                row.hasClippingTuning) {
                TextDisabledWrapped(
                    "%s",
                    L("shoes.table.tuning_saved").c_str());
                showed = true;
            }
            if (!showed) {
                TextDisabledWrapped(
                    L("shoes.table.confidence_value_fmt").c_str(),
                    row.confidence);
            }
            ImGuiMCP::TableSetColumnIndex(4);
            TextWrappedWithTooltip(
                L(row.pathChanged ?
                      "common.path_changed" :
                      "common.normal"),
                L(row.pathChanged ?
                      "shoes.table.path_changed_help" :
                      "shoes.table.path_normal_help"));
            ImGuiMCP::TableSetColumnIndex(5);
            bool showedAction = false;
            if (row.hasOverride) {
                ActionFlow restoreFlow;
                const auto restoreLabel =
                    std::format(
                        "{}##{}:{}",
                        L("shoes.action.restore"),
                        "restore",
                        row.key);
                if (DrawCompactButton(
                        restoreFlow,
                        restoreLabel,
                        CosAdaptive::Localization::Format(
                            "shoes.action.restore_help",
                            row.key),
                        !safePaused)) {
                    a_manager.RestoreOverride(row.key);
                }
                showedAction = true;
            }
            if (row.hasOverride ||
                row.hasShapeFitCache ||
                row.hasClippingMasks ||
                row.hasShapeFitTuning ||
                row.hasClippingTuning) {
                const auto action = L("shoes.action.delete_all");
                const auto actionLabel =
                    std::format(
                        "{}##{}:{}",
                        action,
                        "delete-all",
                        row.key);
                ActionFlow actionFlow;
                ImGuiMCP::PushStyleColor(
                    ImGuiMCP::ImGuiCol_Button,
                    ImGuiMCP::ImVec4(
                        0.45F,
                        0.14F,
                        0.12F,
                        1.0F));
                if (DrawCompactButton(
                        actionFlow,
                        actionLabel,
                        CosAdaptive::Localization::Format(
                            "shoes.action.delete_all_help",
                            row.key),
                        !safePaused)) {
                    a_manager.DeleteShoeData(row.key);
                }
                ImGuiMCP::PopStyleColor();
                showedAction = true;
            }
            if (!showedAction) {
                ImGuiMCP::TextDisabled("—");
            }
        }
        ImGuiMCP::EndTable();
    }
}

void DrawNpcWorkbenchPage(
    const CosAdaptive::NpcAdaptation::WorkbenchView& a_view)
{
    auto& service = CosAdaptive::NpcAdaptation::Service::GetSingleton();
    const auto title = CosAdaptive::Localization::Format(
        "npc.workbench.title", a_view.actorName, a_view.actorId);
    ImGuiMCP::SeparatorText(title.c_str());
    const auto profileName =
        a_view.profileName.empty() ? L("common.none") : a_view.profileName;
    const auto stockingName =
        a_view.stockingName.empty() ? L("common.none") : a_view.stockingName;
    const auto shoeName =
        a_view.shoeName.empty() ? L("common.none") : a_view.shoeName;
    TextWrappedUnformatted(CosAdaptive::Localization::Format(
        "npc.workbench.details", profileName, stockingName, shoeName));
    if (!a_view.status.empty()) {
        TextWrappedUnformatted(a_view.status);
    }
    if (a_view.saveFailed && !a_view.message.empty()) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.55F, 0.35F, 1.0F),
            "%s",
            a_view.message.c_str());
    }
    TextColoredWrapped(
        ImGuiMCP::ImVec4(1.0F, 0.72F, 0.30F, 1.0F),
        "%s",
        L("npc.workbench.shared_warning").c_str());

    if (a_view.profileVerified && !a_view.channels.empty()) {
        TextDisabledWrapped("%s", L("npc.workbench.slider_help").c_str());
        ImGuiMCP::BeginDisabled(a_view.savePending);
        for (const auto& channel : a_view.channels) {
            ImGuiMCP::TextWrapped("%s", channel.name.c_str());
            ImGuiMCP::SetNextItemWidth(std::max(
                260.0F, ImGuiMCP::GetContentRegionAvail().x - 8.0F));
            float value = channel.value;
            const auto id = std::format("##npc-channel-{}", channel.name);
            if (ImGuiMCP::SliderFloat(
                    id.c_str(),
                    &value,
                    channel.minValue,
                    channel.maxValue,
                    "%.3f")) {
                service.PreviewChannel(channel.name, value);
            }
        }
        ImGuiMCP::EndDisabled();
    } else {
        TextDisabledWrapped(
            "%s", L("npc.workbench.no_channels").c_str());
    }

    if (a_view.savePending) {
        TextDisabledWrapped("%s", L("npc.workbench.saving").c_str());
    }
    ActionFlow actions;
    const bool canReset =
        a_view.previewDirty && !a_view.savePending;
    if (DrawCompactButton(
            actions,
            L("npc.workbench.reset"),
            L("npc.workbench.reset_help"),
            canReset)) {
        service.ResetPreview();
    }
    const bool canSave =
        a_view.profileVerified && !a_view.channels.empty() &&
        !a_view.savePending;
    if (DrawCompactButton(
            actions,
            L("npc.workbench.save"),
            L("npc.workbench.save_help"),
            canSave)) {
        service.RequestSave();
    }
    if (DrawCompactButton(
            actions,
            L("npc.workbench.close"),
            L("npc.workbench.close_help"))) {
        service.RequestClose();
    }
}

auto DrawNpcOverlayIfActive() -> bool
{
    const auto npcView =
        CosAdaptive::NpcAdaptation::Service::GetSingleton()
            .GetWorkbenchView();
    if (npcView.valid) {
        DrawNpcWorkbenchPage(npcView);
        return true;
    }
    if (npcView.playerUiSuppressed) {
        TextWrappedUnformatted(L("npc.workbench.closed"));
        return true;
    }
    return false;
}

void DrawShoeManagement()
{
    if (DrawNpcOverlayIfActive()) {
        return;
    }
    auto& manager = Manager::GetSingleton();
    const auto snapshot = manager.GetSnapshot();
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    if (g_painter.open) {
        DrawClipMaskPainterPage(manager);
        return;
    }
    if (snapshot.dataLoaded &&
        g_frameworkCapabilities.painterAvailable) {
        const auto settings = manager.GetSettings();
        const bool canStartUnifiedWorkspace =
            !settings.safeUninstallMode &&
            settings.clippingExperiment &&
            snapshot.dataValid &&
            !snapshot.legacyConflict &&
            snapshot.stockingApplicable &&
            snapshot.profileVerified;
        if (canStartUnifiedWorkspace &&
            ClipPainterContextKey(snapshot) !=
                g_clipPainterFailedAutoStartContext) {
            // 整页调整：进入装备页时自动建立一次 3D 会话，不再另设“打开画布”按钮。
            BeginClipPainter();
            DrawClipMaskPainterPage(manager);
            return;
        }
        if (canStartUnifiedWorkspace) {
            ActionFlow reopenActions;
            if (DrawCompactButton(
                    reopenActions,
                    L("mask_painter.reopen"),
                    L("mask_painter.reopen_help"))) {
                BeginClipPainter();
                DrawClipMaskPainterPage(manager);
                return;
            }
        }
    }
#endif
    if (!snapshot.dataLoaded) {
        TextWrappedUnformatted(L("shoes.not_loaded"));
        return;
    }
    const auto menuSettings = manager.GetSettings();
    const bool safePaused = menuSettings.safeUninstallMode;
    g_ui.safeUninstallMode = safePaused;
    PollPendingUiSaves(manager);

    DrawStatusHeader(snapshot);
    if (safePaused) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.72F, 0.30F, 1.0F),
            "%s",
            L("settings.safe_pauses_equipment_controls").c_str());
    }
    const auto canSaveMorph = DrawMorphAdjustmentSection(
        manager,
        snapshot,
        safePaused,
        true);

    DrawMorphSaveCloseAction(
        manager,
        snapshot,
        safePaused,
        canSaveMorph,
        false);

    ImGuiMCP::SeparatorText(L("shoes.current_data").c_str());
    const auto currentRow = std::ranges::find_if(snapshot.rows, [](const auto& a_row) {
        return a_row.current;
    });
    if (snapshot.shoeKey.empty()) {
        TextDisabledWrapped("%s", L("shoes.barefoot_hint").c_str());
    } else if (currentRow == snapshot.rows.end()) {
        TextDisabledWrapped("%s", L("shoes.unregistered_hint").c_str());
    } else if (!currentRow->hasOverride) {
        TextDisabledWrapped("%s", L("shoes.builtin_hint").c_str());
    } else {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.72F, 0.30F, 1.0F),
            "%s",
            L("shoes.current_action_in_table").c_str());
    }

    TextDisabledWrapped("%s", L("shoes.close_undo_hint").c_str());
}

void DrawStatusAndLog()
{
    if (DrawNpcOverlayIfActive()) {
        return;
    }
    auto& manager = Manager::GetSingleton();
    PollPendingUiSaves(manager);
    const auto snapshot = manager.GetSnapshot();
    const auto settings = manager.GetSettings();
    const auto configDirectory = manager.ConfigDirectory().string();

    ImGuiMCP::TextWrapped(
        L("status.dll_version_fmt").c_str(),
        CosAdaptive::kPluginVersion.data());
    ImGuiMCP::TextWrapped(
        L("status.config_directory_fmt").c_str(),
        configDirectory.c_str());
    ImGuiMCP::TextWrapped(
        L("status.ledger_count_fmt").c_str(),
        snapshot.appliedChannelLedgerCount);
    if (!snapshot.sharedMorphWarnings.empty()) {
        ImGuiMCP::PushStyleColor(
            ImGuiMCP::ImGuiCol_Text,
            ImGuiMCP::ImVec4(1.0F, 0.70F, 0.20F, 1.0F));
        for (const auto& warning : snapshot.sharedMorphWarnings) {
            ImGuiMCP::TextWrapped(
                L("status.shared_morph_fmt").c_str(),
                warning.c_str());
        }
        ImGuiMCP::PopStyleColor();
    }
    ImGuiMCP::TextWrapped(
        L("status.menu_framework_fmt").c_str(),
        L(g_frameworkCapabilities.module != nullptr ? "common.installed"
                                                   : "common.not_installed")
            .c_str());
    ImGuiMCP::TextWrapped(L("status.menu_api_fmt").c_str(),
                          g_frameworkCapabilities.apiVersion);
    ImGuiMCP::TextWrapped(L("status.menu_mode_fmt").c_str(),
                          g_frameworkCapabilities.StateName().data());
    ImGuiMCP::TextWrapped(
        L("status.skee_fmt").c_str(),
        L(snapshot.skeeAvailable ? "common.available" : "common.unavailable").c_str());
    ImGuiMCP::TextWrapped(
        L("status.baseline_fmt").c_str(),
        L(snapshot.dataValid ? "common.valid" : "common.invalid").c_str());
    ImGuiMCP::TextWrapped(L("status.provider_conflict_fmt").c_str(),
                          snapshot.legacyConflict
                              ? snapshot.conflictProvider.c_str()
                              : L("common.no").c_str());
    ImGuiMCP::TextWrapped(
        L("status.player_overrides_fmt").c_str(),
        L(settings.userOverrides ? "common.enabled" : "common.disabled").c_str());
    ImGuiMCP::TextWrapped(
        L("status.builtin_data_fmt").c_str(),
        L(settings.builtInData ? "common.enabled" : "common.disabled").c_str());
    ImGuiMCP::TextWrapped(
        L("status.safe_uninstall_fmt").c_str(),
        settings.safeUninstallMode ? L("settings.safe_paused").c_str()
                                   : L("common.disabled").c_str());
    const auto unmatched = L("common.unmatched");
    ImGuiMCP::TextWrapped(
        L("status.current_profile_fmt").c_str(),
        snapshot.profileId.empty() ? unmatched.c_str() : snapshot.profileId.c_str());
    ImGuiMCP::TextWrapped(L("status.profile_verification_fmt").c_str(),
                          snapshot.profileVerificationStatus.c_str());
    ImGuiMCP::TextWrapped(L("status.foot_confidence_fmt").c_str(),
                          snapshot.heelElevation,
                          snapshot.confidence);
    ImGuiMCP::TextWrapped(L("status.resolution_source_fmt").c_str(),
                          SourceDisplay(snapshot.source).c_str(),
                          snapshot.sourceDetail.c_str());
    ImGuiMCP::TextWrapped(L("status.unknown_shoe_strategy_fmt").c_str(),
                          StrategyDisplay(settings.unknownShoeStrategy).c_str());
    for (const auto& channel : snapshot.channels) {
        ImGuiMCP::TextWrapped(L("status.managed_channel_fmt").c_str(),
                              ChannelDisplayName(channel.name).c_str(),
                              channel.value,
                              channel.min,
                              channel.max);
    }
    ImGuiMCP::Separator();
    ImGuiMCP::SeparatorText(
        L("data_archive.title").c_str());
    TextDisabledWrapped(
        "%s",
        L("data_archive.help").c_str());
    DrawShoeRecordArchive(manager, snapshot);
    ImGuiMCP::SeparatorText(
        L("data_archive.profiles").c_str());
    if (ImGuiMCP::BeginChild(
            "cos-profile-archive",
            ImGuiMCP::ImVec2(0.0F, 220.0F),
            0,
            0)) {
        if (snapshot.profiles.empty()) {
            TextDisabledWrapped(
                "%s",
                L("profiles.loaded_empty").c_str());
        } else {
            for (const auto& profile : snapshot.profiles) {
                const auto source =
                    profile.builtIn ?
                        L("shoes.filter.builtin") :
                        (profile.sourcePath.empty() ?
                             L("common.unmatched") :
                             profile.sourcePath);
                ImGuiMCP::TextWrapped(
                    L("data_archive.profile_row_fmt").c_str(),
                    ProfileDisplayName(
                        profile.id,
                        profile.name)
                        .c_str(),
                    profile.id.c_str(),
                    source.c_str(),
                    profile.priority,
                    profile.verificationStatus.c_str(),
                    YesNo(profile.matchesCurrent).c_str());
            }
        }
        ImGuiMCP::EndChild();
    }
    TextDisabledWrapped(
        "%s",
        L("data_archive.profile_management_help").c_str());
    ImGuiMCP::Separator();
    TextWrappedUnformatted(L("status.recent_actions"));
    if (ImGuiMCP::BeginChild("cos-activity", ImGuiMCP::ImVec2(0.0F, 360.0F), 0, 0)) {
        for (const auto& line : snapshot.activity) {
            TextWrappedUnformatted(line);
        }
        ImGuiMCP::EndChild();
    }
}

void DrawProfiles()
{
    auto& manager = Manager::GetSingleton();
    PollPendingUiSaves(manager);
    const auto snapshot = manager.GetSnapshot();
    const auto settings = manager.GetSettings();
    g_ui.profileSwitchGuard =
        g_ui.HasNonPainterUnsavedDraft() ||
        snapshot.previewActive;
    if (g_ui.profileSwitchGuard) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.72F, 0.25F, 1.0F),
            "%s",
            L("profiles.unsaved_block").c_str());
    }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    if (PainterHasUnsavedMasks()) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(0.38F, 0.78F, 0.94F, 1.0F),
            "%s",
            L("profiles.mask_draft_stays_open").c_str());
    }
#endif

    const auto unmatched = L("common.unmatched");
    ImGuiMCP::TextWrapped(
        L("profiles.current_match_fmt").c_str(),
        snapshot.profileId.empty() ? unmatched.c_str() : snapshot.profileId.c_str());
    const auto preferredLabel = settings.preferredProfile.empty()
                                    ? L("profiles.auto_by_priority")
                                    : settings.preferredProfile;
    ImGuiMCP::TextWrapped(L("profiles.preferred_fmt").c_str(),
                          preferredLabel.c_str());
    TextDisabledWrapped("%s", L("profiles.priority_chain").c_str());

    std::vector<std::string> profileIds{std::string{}};
    std::vector<std::string> profileLabels{L("common.auto_recommended")};
    for (const auto& profile : snapshot.profiles) {
        const auto verificationLabel =
            profile.verified ?
                L("profiles.verification.verified") :
                profile.verificationStatus;
        const auto label = std::format("{} [{}] p={} · {}",
                                       ProfileDisplayName(profile.id, profile.name),
                                       profile.id,
                                       profile.priority,
                                       verificationLabel);
        profileLabels.emplace_back(label);
        profileIds.emplace_back(profile.id);
    }

    auto selected = std::ranges::find(profileIds, settings.preferredProfile);
    int selectedIndex = selected == profileIds.end()
                            ? 0
                            : static_cast<int>(std::distance(profileIds.begin(), selected));
    std::vector<const char*> labels;
    labels.reserve(profileLabels.size());
    for (const auto& label : profileLabels) {
        labels.emplace_back(label.c_str());
    }
    TextWrappedUnformatted(L("profiles.preferred_label"));
    ImGuiMCP::SetNextItemWidth(std::max(180.0F, ImGuiMCP::GetContentRegionAvail().x - 8.0F));
    ImGuiMCP::BeginDisabled(g_ui.profileSwitchGuard);
    if (ImGuiMCP::Combo("##preferred-profile",
                        &selectedIndex,
                        labels.data(),
                        static_cast<int>(labels.size()))) {
        manager.SetPreferredProfile(profileIds[static_cast<std::size_t>(selectedIndex)]);
    }
    ImGuiMCP::EndDisabled();
    if (ImGuiMCP::IsItemHovered() &&
        selectedIndex >= 0 &&
        selectedIndex < static_cast<int>(profileLabels.size())) {
        ShowWrappedTooltip(
            profileLabels[static_cast<std::size_t>(selectedIndex)]);
    }
    ImGuiMCP::Spacing();
    ActionFlow profileActions;
    if (DrawCompactButton(profileActions,
                          L("profiles.reload"),
                          L("profiles.reload_help"),
                          !g_ui.profileSwitchGuard)) {
        manager.ReloadProfiles();
    }

    ImGuiMCP::Spacing();
    ImGuiMCP::SeparatorText(L("profiles.loaded_section").c_str());
    if (ImGuiMCP::BeginTable("hfa-profiles", 7,
                             ImGuiMCP::ImGuiTableFlags_Borders |
                                 ImGuiMCP::ImGuiTableFlags_RowBg |
                                 ImGuiMCP::ImGuiTableFlags_ScrollY |
                                 ImGuiMCP::ImGuiTableFlags_SizingStretchProp,
                             ImGuiMCP::ImVec2(0.0F, 300.0F))) {
        ImGuiMCP::TableSetupColumn(
            L("profiles.table.id").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.5F);
        ImGuiMCP::TableSetupColumn(
            L("profiles.table.name").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            2.2F);
        ImGuiMCP::TableSetupColumn(
            L("profiles.table.priority").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            0.8F);
        ImGuiMCP::TableSetupColumn(
            L("profiles.table.enabled").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            0.8F);
        ImGuiMCP::TableSetupColumn(
            L("profiles.table.matches").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.0F);
        ImGuiMCP::TableSetupColumn(
            L("profiles.table.verification").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.25F);
        ImGuiMCP::TableSetupColumn(
            L("profiles.table.channels").c_str(),
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            0.8F);
        ImGuiMCP::TableSetupScrollFreeze(0, 1);
        ImGuiMCP::TableHeadersRow();
        for (const auto& profile : snapshot.profiles) {
            ImGuiMCP::TableNextRow();
            ImGuiMCP::TableSetColumnIndex(0);
            TextWrappedWithTooltip(profile.id);
            ImGuiMCP::TableSetColumnIndex(1);
            TextWrappedWithTooltip(
                ProfileDisplayName(profile.id, profile.name));
            ImGuiMCP::TableSetColumnIndex(2);
            ImGuiMCP::Text("%d", profile.priority);
            ImGuiMCP::TableSetColumnIndex(3);
            ImGuiMCP::TextUnformatted(YesNo(profile.enabled).c_str());
            ImGuiMCP::TableSetColumnIndex(4);
            if (profile.matchesCurrent) {
                TextColoredWrapped(
                    ImGuiMCP::ImVec4(0.35F, 0.90F, 0.45F, 1.0F),
                    L("common.yes").c_str());
            } else {
                TextDisabledWrapped("%s", L("common.no").c_str());
            }
            ImGuiMCP::TableSetColumnIndex(5);
            if (profile.verified) {
                TextColoredWrapped(
                    ImGuiMCP::ImVec4(0.40F, 0.90F, 0.50F, 1.0F),
                    "%s",
                    L("profiles.verification.verified").c_str());
            } else {
                TextColoredWrapped(
                    ImGuiMCP::ImVec4(1.0F, 0.70F, 0.20F, 1.0F),
                    "%s",
                    profile.verificationStatus.c_str());
            }
            ImGuiMCP::TableSetColumnIndex(6);
            ImGuiMCP::Text("%zu", profile.channelCount);
        }
        ImGuiMCP::EndTable();
    }
    TextDisabledWrapped("%s", L("profiles.help").c_str());
}

void DrawSettings()
{
    if (DrawNpcOverlayIfActive()) {
        return;
    }
    auto& manager = Manager::GetSingleton();
    PollPendingUiSaves(manager);
    auto settings = manager.GetSettings();
    const auto snapshot = manager.GetSnapshot();

    const auto languages = CosAdaptive::Localization::AvailableLanguages();
    std::vector<std::string> languageLabels;
    languageLabels.reserve(languages.size());
    std::vector<std::string> languageCodes;
    languageCodes.reserve(languages.size());
    int selectedLanguage = 0;
    for (std::size_t index = 0; index < languages.size(); ++index) {
        const auto& language = languages[index];
        languageLabels.emplace_back(std::format("{} ({})",
                                                language.displayName,
                                                language.code));
        languageCodes.emplace_back(language.code);
        if (LowerCopy(language.code) == LowerCopy(settings.language)) {
            selectedLanguage = static_cast<int>(index);
        }
    }

    std::vector<const char*> languageLabelPointers;
    languageLabelPointers.reserve(languageLabels.size());
    for (const auto& label : languageLabels) {
        languageLabelPointers.emplace_back(label.c_str());
    }
    if (settings.safeUninstallMode) {
        TextDisabledWrapped(
            "%s",
            L("settings.safe_pauses_equipment_controls").c_str());
    }
    ImGuiMCP::BeginDisabled(settings.safeUninstallMode);
    if (!languageLabelPointers.empty()) {
        ImGuiMCP::SeparatorText(L("settings.language").c_str());
        ImGuiMCP::SetNextItemWidth(
            std::max(320.0F, ImGuiMCP::GetContentRegionAvail().x - 8.0F));
        if (ImGuiMCP::Combo("##ui-language",
                            &selectedLanguage,
                            languageLabelPointers.data(),
                            static_cast<int>(languageLabelPointers.size()))) {
            const auto selectedCode =
                languageCodes[static_cast<std::size_t>(selectedLanguage)];
            if (CosAdaptive::Localization::SetLanguage(selectedCode)) {
                manager.SetLanguage(selectedCode);
                RefreshSectionLabels();
            }
        }
        if (ImGuiMCP::IsItemHovered() &&
            selectedLanguage >= 0 &&
            selectedLanguage < static_cast<int>(languageLabels.size())) {
            ShowWrappedTooltip(
                languageLabels[static_cast<std::size_t>(selectedLanguage)]);
        }
        TextDisabledWrapped("%s", L("settings.language_help").c_str());
    }

    ImGuiMCP::SeparatorText(L("settings.general_section").c_str());
    constexpr auto settingsTableFlags =
        ImGuiMCP::ImGuiTableFlags_SizingStretchProp |
        ImGuiMCP::ImGuiTableFlags_PadOuterX;
    if (ImGuiMCP::BeginTable("settings-toggles", 2, settingsTableFlags)) {
        ImGuiMCP::TableSetupColumn(
            "##setting-label",
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.2F);
        ImGuiMCP::TableSetupColumn(
            "##setting-control",
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.8F);

        auto drawToggle = [&](std::string_view a_labelKey,
                              const char* a_id,
                              bool a_value,
                              SettingId a_setting) {
            ImGuiMCP::TableNextRow();
            ImGuiMCP::TableSetColumnIndex(0);
            ImGuiMCP::TextWrapped("%s", L(a_labelKey).c_str());
            ImGuiMCP::TableSetColumnIndex(1);
            bool value = a_value;
            if (ImGuiMCP::Checkbox(a_id, &value)) {
                manager.SetSetting(a_setting, value);
            }
        };

        drawToggle("settings.realtime_preview",
                   "##realtime-preview",
                   settings.realTimePreview,
                   SettingId::kRealTimePreview);
        drawToggle("settings.user_overrides",
                   "##user-overrides",
                   settings.userOverrides,
                   SettingId::kUserOverrides);
        drawToggle("settings.builtin_data",
                   "##builtin-data",
                   settings.builtInData,
                   SettingId::kBuiltInData);
        drawToggle("settings.debug_logging",
                   "##debug-logging",
                   settings.debugLogging,
                   SettingId::kDebugLogging);
        drawToggle("settings.npc_enable",
                   "##npc-adaptation",
                   settings.npcAdaptation,
                   SettingId::kNpcAdaptation);
        ImGuiMCP::EndTable();
    }
    TextDisabledWrapped("%s", L("settings.npc_help").c_str());

    ImGuiMCP::SeparatorText(L("settings.npc_hotkey_section").c_str());
    auto& npcService = CosAdaptive::NpcAdaptation::Service::GetSingleton();
    if (settings.npcWorkbenchHotkey == 0) {
        TextWrappedUnformatted(L("settings.npc_hotkey_unset"));
    } else {
        TextWrappedUnformatted(CosAdaptive::Localization::Format(
            "settings.npc_hotkey_set", settings.npcWorkbenchHotkey));
    }
    if (npcService.IsCapturingHotkey()) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.72F, 0.30F, 1.0F),
            "%s",
            L("settings.npc_hotkey_capture").c_str());
        ActionFlow captureActions;
        if (DrawCompactButton(
                captureActions,
                L("settings.npc_hotkey_cancel"),
                L("settings.npc_hotkey_cancel_help"))) {
            npcService.CancelHotkeyCapture();
        }
    } else {
        ActionFlow hotkeyActions;
        if (DrawCompactButton(
                hotkeyActions,
                L("settings.npc_hotkey_bind"),
                L("settings.npc_hotkey_bind_help"))) {
            npcService.BeginHotkeyCapture();
        }
        if (DrawCompactButton(
                hotkeyActions,
                L("settings.npc_hotkey_clear"),
                L("settings.npc_hotkey_clear_help"),
                settings.npcWorkbenchHotkey != 0)) {
            manager.SetNpcWorkbenchHotkey(0);
        }
    }
    TextDisabledWrapped(
        "%s", L("settings.npc_hotkey_only_enabled").c_str());

    ImGuiMCP::SeparatorText(L("settings.profiles_section").c_str());
    DrawProfiles();

    const std::vector<std::string> strategyLabels{
        L("settings.strategy.unresolved"),
        L("settings.strategy.manual"),
        L("settings.strategy.flat"),
        L("settings.strategy.high"),
        L("settings.strategy.preserve"),
    };
    std::vector<const char*> strategyPointers;
    strategyPointers.reserve(strategyLabels.size());
    for (const auto& label : strategyLabels) {
        strategyPointers.emplace_back(label.c_str());
    }
    int strategy = static_cast<int>(settings.unknownShoeStrategy);
    ImGuiMCP::SeparatorText(L("settings.unknown_strategy").c_str());
    TextWrappedUnformatted(L("settings.unknown_strategy_label"));
    ImGuiMCP::SetNextItemWidth(
        std::max(320.0F, ImGuiMCP::GetContentRegionAvail().x - 8.0F));
    if (ImGuiMCP::Combo("##unknown-shoe-strategy",
                        &strategy,
                        strategyPointers.data(),
                        static_cast<int>(strategyPointers.size()))) {
        manager.SetUnknownShoeStrategy(static_cast<UnknownShoeStrategy>(strategy));
    }
    if (ImGuiMCP::IsItemHovered() &&
        strategy >= 0 &&
        strategy < static_cast<int>(strategyLabels.size())) {
        ShowWrappedTooltip(strategyLabels[static_cast<std::size_t>(strategy)]);
    }
    ImGuiMCP::EndDisabled();

    ImGuiMCP::SeparatorText(L("settings.safe_uninstall_section").c_str());
    const bool safeUninstallBusy =
        g_ui.pendingSaveRequest != 0
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        || g_painter.saving ||
        g_painter.maskSaveAfterHeight
#endif
        ;
    const bool canRefreshFootAngle =
        snapshot.dataValid &&
        !snapshot.legacyConflict &&
        snapshot.stockingApplicable &&
        snapshot.profileVerified &&
        !snapshot.previewStateStale &&
        !snapshot.previewActive &&
        !snapshot.manualCalibrationRequired &&
        snapshot.source != "safe-uninstall" &&
        !settings.safeUninstallMode;
    if (settings.safeUninstallMode) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(0.40F, 0.90F, 0.50F, 1.0F),
            "%s",
            L("settings.safe_paused").c_str());
        TextDisabledWrapped("%s", L("settings.safe_resume_help").c_str());
        ActionFlow safeActions;
        if (DrawCompactButton(
                safeActions,
                L("shoes.refresh_foot_angle"),
                L("shoes.refresh_foot_angle_help"),
                canRefreshFootAngle)) {
            manager.ForceApply();
        }
        if (DrawCompactButton(safeActions,
                              L("settings.resume"),
                              L("settings.resume_help"))) {
            manager.ResumeAutomaticAdaptation();
        }
    } else {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.72F, 0.30F, 1.0F),
            "%s",
            L("settings.safe_warning").c_str());
        TextDisabledWrapped("%s", L("settings.safe_does_not_delete").c_str());
        ActionFlow safeActions;
        if (DrawCompactButton(
                safeActions,
                L("shoes.refresh_foot_angle"),
                L("shoes.refresh_foot_angle_help"),
                canRefreshFootAngle)) {
            manager.ForceApply();
        }
        ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button,
                                 ImGuiMCP::ImVec4(0.48F, 0.15F, 0.12F, 1.0F));
        if (DrawCompactButton(safeActions,
                              L("settings.safe_uninstall"),
                              L("settings.safe_uninstall_help"),
                              !safeUninstallBusy)) {
            if (g_ui.HasUnsavedDraft()) {
                g_ui.pendingSafeUninstall = true;
            } else {
                manager.SafeUninstall();
            }
        }
        ImGuiMCP::PopStyleColor();
        if (g_ui.pendingSafeUninstall) {
            TextColoredWrapped(
                ImGuiMCP::ImVec4(1.0F, 0.62F, 0.30F, 1.0F),
                "%s",
                L("settings.safe_uninstall_unsaved").c_str());
            ActionFlow pendingSafeActions;
            if (DrawCompactButton(
                    pendingSafeActions,
                    L("mask_painter.continue_editing"),
                    L("settings.safe_uninstall_keep_drafts_help"))) {
                g_ui.pendingSafeUninstall = false;
            }
            if (DrawCompactButton(
                    pendingSafeActions,
                    L("mask_painter.discard_and_uninstall"),
                    L("settings.safe_uninstall_discard_help"))) {
                g_ui.pendingSafeUninstall = false;
                g_ui.morphDirty = false;
                g_ui.shapeFitDirty = false;
                g_ui.clippingDirty = false;
                g_ui.morphEditorPending = false;
                g_ui.morphEditorAwaitingPreview = false;
                manager.CancelPreview();
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
                ResetClipPainter(true);
#endif
                manager.SafeUninstall();
            }
        }
    }

    ImGuiMCP::SeparatorText(L("settings.config_directory").c_str());
    TextWrappedUnformatted(manager.ConfigDirectory().string());
    ActionFlow configActions;
    if (DrawCompactButton(configActions,
                          L("settings.open_config"),
                          L("settings.open_config_help"))) {
        manager.OpenConfigDirectory();
    }
    TextWrappedUnformatted(L("settings.overrides_notice"));
}

void __stdcall RenderShoeManagement()
{
    DrawShoeManagement();
}

void __stdcall RenderStatusAndLog()
{
    DrawStatusAndLog();
}

void __stdcall RenderSettings()
{
    DrawSettings();
}

void __stdcall OnMenuEvent(SKSEMenuFramework::Model::EventType a_eventType)
{
    auto& manager = Manager::GetSingleton();
    if (a_eventType == SKSEMenuFramework::Model::EventType::kOpenMenu) {
        CosAdaptive::NpcAdaptation::Service::GetSingleton().OnMenuOpened();
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        g_clipPainterFailedAutoStartContext.clear();
#endif
        return;
    }

    if (a_eventType == SKSEMenuFramework::Model::EventType::kCloseMenu) {
        CosAdaptive::NpcAdaptation::Service::GetSingleton().OnMenuClosed();
        manager.CancelPreview();
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        if (g_painter.open &&
            !PainterHasUnsavedMasks()) {
            ResetClipPainter(true);
        }
        g_clipPainterFailedAutoStartContext.clear();
#endif
    }
}

}  // namespace

namespace CosAdaptive::Menu {

auto ProbeFramework() -> bool
{
    g_frameworkCapabilities =
        CosAdaptive::MenuFrameworkCompatibility::Probe();
    LogFrameworkStatus();
    return g_frameworkCapabilities.CanRegisterMenu();
}

auto Register() -> bool
{
    if (g_registered) {
        RefreshSectionLabels();
        return true;
    }
    if (!ProbeFramework()) {
        return false;
    }

    g_sectionPath = L("app.title");
    g_tabPaths.clear();
    const auto addItem = [](
                             std::string_view a_key,
                             SKSEMenuFramework::Model::RenderFunction a_renderer) {
        const auto label = L(a_key);
        const auto path = std::format("{}/{}", g_sectionPath, label);
        if (label.empty() ||
            !CosAdaptive::MenuFrameworkCompatibility::AddSectionItem(
                path, a_renderer)) {
            return false;
        }
        g_tabPaths.emplace_back(path, std::string{a_key});
        return true;
    };
    if (!addItem("menu.tab.shoes", RenderShoeManagement) ||
        !addItem("menu.tab.status", RenderStatusAndLog) ||
        !addItem("menu.tab.settings", RenderSettings)) {
        logger::error(
            "SKSE Menu Framework menu capability probe passed, but section "
            "registration failed");
        g_tabPaths.clear();
        return false;
    }
    g_menuEventRegistered =
        CosAdaptive::MenuFrameworkCompatibility::RegisterMenuEvent(OnMenuEvent);
    g_registered = true;
    logger::info(
        "SKSE Menu Framework registered (mode={}, API={}, menuEvent={})",
        g_frameworkCapabilities.StateName(),
        g_frameworkCapabilities.apiVersion,
        g_menuEventRegistered);
    return true;
}

auto IsRegistered() -> bool
{
    return g_registered;
}

}  // namespace CosAdaptive::Menu
