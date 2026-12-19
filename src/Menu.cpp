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

#include <SKSEMenuFramework.h>
#include <cstdarg>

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

#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
void DrawCurrentShoeClippingControls(Manager& a_manager,
                                     const Snapshot& a_snapshot)
{
    const auto settings = a_manager.GetSettings();
    ImGuiMCP::SeparatorText(L("settings.clipping_section").c_str());
    bool enabled = settings.clippingExperiment;
    const auto enabledLabel = std::format(
        "{}##clipping-experiment",
        L("settings.clipping_experiment"));
    if (ImGuiMCP::Checkbox(enabledLabel.c_str(), &enabled)) {
        a_manager.SetSetting(SettingId::kClippingExperiment, enabled);
    }
    if (ImGuiMCP::IsItemHovered()) {
        ShowWrappedTooltip(L("settings.clipping_experiment_help"));
    }
    TextDisabledWrapped(
        "%s",
        L("settings.clipping_experiment_help").c_str());
    if (!settings.clippingExperiment) {
        TextDisabledWrapped(
            "%s",
            L("settings.clipping_default_off").c_str());
        return;
    }
    if (a_snapshot.shoeKey.empty()) {
        TextDisabledWrapped(
            "%s",
            L("settings.clipping_no_current_shoe").c_str());
        return;
    }

    static std::string committedShoeKey;
    static int committedSurfaceStrength = -1;
    static int committedToeStrength = -1;
    static bool committedIslandCleanup = true;
    static float pendingSurfaceStrength =
        static_cast<float>(CosAdaptive::kUnknownShoeClippingStrengthDefault);
    static float pendingToeStrength =
        static_cast<float>(CosAdaptive::kUnknownShoeClippingStrengthDefault);
    static bool pendingIslandCleanup = true;
    if (committedShoeKey != a_snapshot.shoeKey ||
        committedSurfaceStrength != a_snapshot.clippingSurfaceStrength ||
        committedToeStrength != a_snapshot.clippingToeStrength ||
        committedIslandCleanup != a_snapshot.clippingIslandCleanup) {
        committedShoeKey = a_snapshot.shoeKey;
        committedSurfaceStrength = a_snapshot.clippingSurfaceStrength;
        committedToeStrength = a_snapshot.clippingToeStrength;
        committedIslandCleanup = a_snapshot.clippingIslandCleanup;
        pendingSurfaceStrength = static_cast<float>(committedSurfaceStrength);
        pendingToeStrength = static_cast<float>(committedToeStrength);
        pendingIslandCleanup = committedIslandCleanup;
    }

    if (a_snapshot.clippingTuningSaved) {
        TextDisabledWrapped(
            "%s",
            L("settings.clipping_tuning_current_saved").c_str());
    } else {
        TextDisabledWrapped(
            "%s",
            L("settings.clipping_tuning_current_default").c_str());
    }

    constexpr auto tuningTableFlags =
        ImGuiMCP::ImGuiTableFlags_SizingStretchProp |
        ImGuiMCP::ImGuiTableFlags_PadOuterX;
    if (ImGuiMCP::BeginTable("current-shoe-clipping-tuning",
                             2,
                             tuningTableFlags)) {
        ImGuiMCP::TableSetupColumn(
            "##current-shoe-clipping-label",
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.2F);
        ImGuiMCP::TableSetupColumn(
            "##current-shoe-clipping-control",
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.8F);

        ImGuiMCP::TableNextRow();
        ImGuiMCP::TableSetColumnIndex(0);
        TextWrappedWithTooltip(
            L("settings.clipping_island_cleanup"),
            L("settings.clipping_island_cleanup_help"));
        ImGuiMCP::TableSetColumnIndex(1);
        ImGuiMCP::Checkbox(
            "##clipping-island-cleanup",
            &pendingIslandCleanup);

        ImGuiMCP::TableNextRow();
        ImGuiMCP::TableSetColumnIndex(0);
        TextWrappedWithTooltip(
            L("settings.clipping_surface_strength"),
            L("settings.clipping_surface_strength_help"));
        ImGuiMCP::TableSetColumnIndex(1);
        ImGuiMCP::SetNextItemWidth(
            std::max(180.0F, ImGuiMCP::GetContentRegionAvail().x - 8.0F));
        ImGuiMCP::SliderFloat(
            "##clipping-surface-strength",
            &pendingSurfaceStrength,
            static_cast<float>(CosAdaptive::kUnknownShoeClippingStrengthMin),
            static_cast<float>(CosAdaptive::kUnknownShoeClippingStrengthMax),
            "%.0f%%");

        ImGuiMCP::TableNextRow();
        ImGuiMCP::TableSetColumnIndex(0);
        TextWrappedWithTooltip(
            L("settings.clipping_toe_strength"),
            L("settings.clipping_toe_strength_help"));
        ImGuiMCP::TableSetColumnIndex(1);
        ImGuiMCP::SetNextItemWidth(
            std::max(180.0F, ImGuiMCP::GetContentRegionAvail().x - 8.0F));
        ImGuiMCP::SliderFloat(
            "##clipping-toe-strength",
            &pendingToeStrength,
            static_cast<float>(CosAdaptive::kUnknownShoeClippingStrengthMin),
            static_cast<float>(CosAdaptive::kUnknownShoeClippingStrengthMax),
            "%.0f%%");
        ImGuiMCP::EndTable();
    }

    const auto roundedSurface =
        static_cast<int>(pendingSurfaceStrength + 0.5F);
    const auto roundedToe =
        static_cast<int>(pendingToeStrength + 0.5F);
    const bool tuningDirty =
        roundedSurface != committedSurfaceStrength ||
        roundedToe != committedToeStrength ||
        pendingIslandCleanup != committedIslandCleanup;
    if (tuningDirty) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(1.0F, 0.72F, 0.25F, 1.0F),
            "%s",
            L("settings.clipping_tuning_pending").c_str());
    } else {
        TextDisabledWrapped(
            "%s",
            L("settings.clipping_tuning_shoe_help").c_str());
    }
    ImGuiMCP::BeginDisabled(!tuningDirty);
    const auto applyLabel = std::format(
        "{}##clipping-tuning-apply",
        L("settings.clipping_tuning_apply"));
    if (ImGuiMCP::Button(
            applyLabel.c_str(),
            ImGuiMCP::ImVec2(130.0F, 0.0F))) {
        a_manager.SetClippingTuning(
            a_snapshot.shoeKey,
            roundedSurface,
            roundedToe,
            pendingIslandCleanup);
    }
    ImGuiMCP::EndDisabled();
    ImGuiMCP::SameLine();
    const auto resetLabel = std::format(
        "{}##clipping-tuning-reset",
        L("settings.clipping_tuning_reset"));
    if (ImGuiMCP::Button(
            resetLabel.c_str(),
            ImGuiMCP::ImVec2(190.0F, 0.0F))) {
        const auto defaultStrength =
            static_cast<float>(CosAdaptive::kUnknownShoeClippingStrengthDefault);
        pendingSurfaceStrength = defaultStrength;
        pendingToeStrength = defaultStrength;
        pendingIslandCleanup = true;
        a_manager.SetClippingTuning(
            a_snapshot.shoeKey,
            CosAdaptive::kUnknownShoeClippingStrengthDefault,
            CosAdaptive::kUnknownShoeClippingStrengthDefault,
            true);
    }
}
#endif

void DrawShoeManagement()
{
    auto& manager = Manager::GetSingleton();
    const auto snapshot = manager.GetSnapshot();
    if (!snapshot.dataLoaded) {
        TextWrappedUnformatted(L("shoes.not_loaded"));
        return;
    }

    DrawStatusHeader(snapshot);
    ImGuiMCP::SeparatorText(L("shoes.morph_adjust").c_str());
    const auto currentFootState = FootStateDisplay(snapshot.heelElevation);
    ImGuiMCP::TextWrapped(L("shoes.foot_auto_fmt").c_str(),
                          snapshot.heelElevation,
                          currentFootState.c_str());
    TextDisabledWrapped("%s", L("shoes.foot_auto_help").c_str());
    const bool canRefreshFootAngle =
        snapshot.dataValid &&
        !snapshot.legacyConflict &&
        snapshot.stockingApplicable &&
        snapshot.profileVerified &&
        !snapshot.previewStateStale &&
        !snapshot.previewActive &&
        !snapshot.manualCalibrationRequired &&
        snapshot.source != "safe-uninstall";
    ActionFlow refreshFootAngleActions;
    if (DrawCompactButton(
            refreshFootAngleActions,
            L("shoes.refresh_foot_angle"),
            L("shoes.refresh_foot_angle_help"),
            canRefreshFootAngle)) {
        manager.ForceApply();
    }
    ImGuiMCP::Spacing();
    const bool canAdjust =
        snapshot.dataValid &&
        !snapshot.legacyConflict &&
        snapshot.stockingApplicable &&
        snapshot.profileVerified &&
        !snapshot.previewStateStale;
    if (snapshot.previewStateStale) {
        TextDisabledWrapped("%s", L("shoes.preview_state_stale").c_str());
    }
    ImGuiMCP::BeginDisabled(!canAdjust);

    std::vector<CosAdaptive::MorphValue> editChannels = snapshot.channels;
    if (editChannels.empty()) {
        TextDisabledWrapped("%s", L("shoes.profile_no_channels").c_str());
    }
    for (const auto& channel : editChannels) {
        const auto displayName = ChannelDisplayName(channel.name);
        ImGuiMCP::Spacing();
        TextWrappedUnformatted(displayName);
        const auto label = std::format("##morph-{}", channel.name);
        float value = channel.value;
        ImGuiMCP::SetNextItemWidth(std::max(180.0F, ImGuiMCP::GetContentRegionAvail().x - 8.0F));
        if (ImGuiMCP::SliderFloat(label.c_str(), &value, channel.min, channel.max, "%.3f")) {
            manager.PreviewChannel(channel.name, value);
        }
        TextDisabledWrapped(
            L("shoes.range_fmt").c_str(),
            channel.min,
            channel.max,
            value);
    }
    if (snapshot.shoeKey.empty() && snapshot.barefootTuningSaved) {
        TextDisabledWrapped(
            "%s",
            L("shoes.barefoot_angle_saved").c_str());
    }
    ImGuiMCP::Spacing();
    ActionFlow morphActions;
    if (DrawCompactButton(morphActions,
                          L("shoes.cancel_preview"),
                          L("shoes.cancel_preview_help"),
                          snapshot.previewActive)) {
        manager.CancelPreview();
    }
    ImGuiMCP::EndDisabled();

    const auto canLearn = !snapshot.shoeKey.empty() && snapshot.dataValid &&
                          !snapshot.legacyConflict && snapshot.profileVerified &&
                          !snapshot.previewStateStale;
    if (DrawCompactButton(morphActions,
                          L("shoes.learn"),
                          L("shoes.learn_help"),
                          canLearn)) {
        manager.RegisterCurrent();
    }
    const bool canSaveBarefoot =
        snapshot.shoeKey.empty() &&
        snapshot.previewActive &&
        snapshot.stockingApplicable &&
        snapshot.profileVerified &&
        !snapshot.previewStateStale;
    const auto canSave =
        snapshot.previewActive && (canLearn || canSaveBarefoot);
    if (DrawCompactButton(morphActions,
                          L("shoes.save_close"),
                          L("shoes.save_close_help"),
                          canSave)) {
        manager.SaveCurrent();
        CloseMainWindow();
    }

#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    DrawCurrentShoeClippingControls(manager, snapshot);
#endif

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
            L("shoes.delete_warning").c_str());
        const auto action = L(currentRow->builtIn ? "shoes.restore_current"
                                                  : "shoes.delete_current");
        ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, ImGuiMCP::ImVec4(0.45F, 0.14F, 0.12F, 1.0F));
        ActionFlow currentAction;
        if (DrawCompactButton(
                currentAction,
                action,
                L(currentRow->builtIn ? "shoes.restore_current_help"
                                      : "shoes.delete_current_help"))) {
            manager.RestoreOverride(currentRow->key);
        }
        ImGuiMCP::PopStyleColor();
    }

    TextDisabledWrapped("%s", L("shoes.close_undo_hint").c_str());
    ImGuiMCP::Separator();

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

    auto rows = snapshot.rows;
    const auto query = LowerCopy(search);
    if (!query.empty()) {
        std::erase_if(rows, [&](const auto& row) {
            return !LowerCopy(row.name).contains(query) && !LowerCopy(row.key).contains(query);
        });
    }
    std::erase_if(rows, [&](const auto& row) { return !SourceMatches(row, sourceFilter); });
    if (currentFirst) {
        std::ranges::stable_sort(rows, [](const auto& a_lhs, const auto& a_rhs) {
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
        std::max(ImGuiMCP::CalcTextSize(L("shoes.action.restore").c_str()).x,
                 ImGuiMCP::CalcTextSize(L("shoes.action.delete").c_str()).x) +
        (style->FramePadding.x + 3.0F) * 2.0F;
    const auto actionColumnWidth =
        std::max(actionButtonWidth,
                 ImGuiMCP::CalcTextSize(L("shoes.table.actions").c_str()).x) +
        style->CellPadding.x * 2.0F;

    if (ImGuiMCP::BeginTable("cos-shoes",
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
            ImGuiMCP::TextWrapped("%s", YesNo(row.enabled).c_str());
            TextDisabledWrapped(
                L("shoes.table.source_fmt").c_str(),
                SourceDisplay(row.source).c_str());
            ImGuiMCP::TableSetColumnIndex(3);
            const auto noheel =
                row.hasNoheel ? FormatFloat(row.noheel)
                              : L("shoes.value_not_set");
            ImGuiMCP::TextWrapped(
                L("shoes.table.angle_value_fmt").c_str(),
                noheel.c_str());
            ImGuiMCP::TextWrapped("%s", FootStateDisplay(row.heelElevation).c_str());
            TextDisabledWrapped(
                L("shoes.table.confidence_value_fmt").c_str(),
                row.confidence);
            ImGuiMCP::TableSetColumnIndex(4);
            TextWrappedWithTooltip(
                L(row.pathChanged ? "common.path_changed" : "common.normal"),
                L(row.pathChanged ? "shoes.table.path_changed_help"
                                  : "shoes.table.path_normal_help"));
            ImGuiMCP::TableSetColumnIndex(5);
            if (row.hasOverride) {
                const auto action = L(row.builtIn ? "shoes.action.restore"
                                                  : "shoes.action.delete");
                const auto actionLabel =
                    std::format("{}##{}:{}",
                                action,
                                row.builtIn ? "restore" : "delete",
                                row.key);
                ActionFlow actionFlow;
                if (DrawCompactButton(
                        actionFlow,
                        actionLabel,
                        CosAdaptive::Localization::Format(
                            row.builtIn ? "shoes.action.restore_help"
                                        : "shoes.action.delete_help",
                            row.key))) {
                    manager.RestoreOverride(row.key);
                }
            } else {
                ImGuiMCP::TextDisabled("—");
            }
        }
        ImGuiMCP::EndTable();
    }
}

void DrawStatusAndLog()
{
    auto& manager = Manager::GetSingleton();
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
    const auto snapshot = manager.GetSnapshot();
    const auto settings = manager.GetSettings();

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
        const auto label = std::format("{} [{}] p={} · {}",
                                       ProfileDisplayName(profile.id, profile.name),
                                       profile.id,
                                       profile.priority,
                                       profile.verificationStatus);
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
    if (ImGuiMCP::Combo("##preferred-profile",
                        &selectedIndex,
                        labels.data(),
                        static_cast<int>(labels.size()))) {
        manager.SetPreferredProfile(profileIds[static_cast<std::size_t>(selectedIndex)]);
    }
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
                          L("profiles.reload_help"))) {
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
                    "verified");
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
    auto& manager = Manager::GetSingleton();
    auto settings = manager.GetSettings();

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
        ImGuiMCP::EndTable();
    }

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

    ImGuiMCP::SeparatorText(L("settings.safe_uninstall_section").c_str());
    if (settings.safeUninstallMode) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(0.40F, 0.90F, 0.50F, 1.0F),
            "%s",
            L("settings.safe_paused").c_str());
        TextDisabledWrapped("%s", L("settings.safe_resume_help").c_str());
        ActionFlow safeActions;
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
        ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button,
                                 ImGuiMCP::ImVec4(0.48F, 0.15F, 0.12F, 1.0F));
        ActionFlow safeActions;
        if (DrawCompactButton(safeActions,
                              L("settings.safe_uninstall"),
                              L("settings.safe_uninstall_help"))) {
            manager.SafeUninstall();
        }
        ImGuiMCP::PopStyleColor();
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

void __stdcall RenderProfiles()
{
    DrawProfiles();
}

void __stdcall RenderSettings()
{
    DrawSettings();
}

void __stdcall OnMenuEvent(SKSEMenuFramework::Model::EventType a_eventType)
{
    auto& manager = Manager::GetSingleton();
    if (a_eventType == SKSEMenuFramework::Model::EventType::kOpenMenu) {
        manager.RequestApply("reason.menu_open");
        return;
    }

    if (a_eventType == SKSEMenuFramework::Model::EventType::kCloseMenu) {
        manager.CancelPreview();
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
        !addItem("menu.tab.profiles", RenderProfiles) ||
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
