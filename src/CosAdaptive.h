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

#include "CosAdaptiveVersion.h"
#include "MorphWritePolicy.h"
#include "PreviewScope.h"
#include "RuntimePolicy.h"

#include <nlohmann/json.hpp>

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace RE {
class Actor;
class TESObjectARMO;
}

namespace CosAdaptive {

inline constexpr std::string_view kPluginVersion = COS_ADAPTIVE_PANTYHOSE_VERSION;
inline constexpr std::string_view kPluginRuntimeFamily =
    COS_ADAPTIVE_PANTYHOSE_RUNTIME_FAMILY;
inline constexpr std::string_view kPluginVersionMarker =
    "CosAdaptivePantyhose version marker: " COS_ADAPTIVE_PANTYHOSE_VERSION;
inline constexpr std::string_view kPluginRuntimeMarker =
    COS_ADAPTIVE_PANTYHOSE_RUNTIME_MARKER;
inline constexpr std::string_view kNoHeelMorph = "NoHeel"sv;
inline constexpr std::string_view kProfileVerificationFile = "profile-verification.json"sv;

enum class UnknownShoeStrategy {
    kUnresolvedNoWrite,
    kManualRequired,
    kTreatAsFlat,
    kTreatAsHigh,
    kPreserveLast,
};

inline constexpr int kUnknownShoeClippingStrengthMin = 0;
inline constexpr int kUnknownShoeClippingStrengthDefault = 50;
inline constexpr int kUnknownShoeClippingStrengthMax = 100;
inline constexpr int kUnknownShoeClippingSurfaceStrengthDefault = 0;
inline constexpr int kUnknownShoeClippingToeStrengthDefault = 50;
inline constexpr std::uint32_t kUnknownShoeClippingSurfaceCurveVersion = 2;
inline constexpr int kUnknownShoeShapeFitStrengthMin = 0;
inline constexpr int kUnknownShoeShapeFitStrengthDefault = 100;
inline constexpr int kUnknownShoeShapeFitStrengthMax = 100;

struct ClippingTuning {
    int surfaceStrength = kUnknownShoeClippingSurfaceStrengthDefault;
    int toeStrength = kUnknownShoeClippingToeStrengthDefault;
    bool islandCleanup = false;
    bool fitShape = true;
    int fitStrength = kUnknownShoeShapeFitStrengthDefault;
    std::uint32_t surfaceCurveVersion =
        kUnknownShoeClippingSurfaceCurveVersion;
};

struct ShapeFitTuning {
    bool enabled = true;
    int strength = kUnknownShoeShapeFitStrengthDefault;

    [[nodiscard]] bool operator==(
        const ShapeFitTuning&) const = default;
};

struct BarefootAngle {
    std::string profileId;
    std::string stockingKey;
    std::unordered_map<std::string, float> channels;
};

struct Settings {
    bool realTimePreview = true;
    bool userOverrides = true;
    bool builtInData = true;
    bool debugLogging = true;
    bool safeUninstallMode = false;
    bool shapeFitExperiment = false;
    bool clippingExperiment = true;
    int clippingSurfaceStrength = kUnknownShoeClippingSurfaceStrengthDefault;
    int clippingToeStrength = kUnknownShoeClippingToeStrengthDefault;
    bool clippingIslandCleanup = false;
    std::uint32_t clippingSurfaceCurveVersion =
        kUnknownShoeClippingSurfaceCurveVersion;
    bool clippingShapeFit = true;
    int clippingShapeFitStrength = kUnknownShoeShapeFitStrengthDefault;
    std::string language = "en";
    std::string preferredProfile;
    UnknownShoeStrategy unknownShoeStrategy = UnknownShoeStrategy::kManualRequired;
    bool npcAdaptation = false;
    std::uint32_t npcWorkbenchHotkey = 0;
};

enum class SettingId {
    kRealTimePreview,
    kUserOverrides,
    kBuiltInData,
    kDebugLogging,
    kShapeFitExperiment,
    kClippingExperiment,
    kLanguage,
    kPreferredProfile,
    kUnknownShoeStrategy,
    kNpcAdaptation,
};

struct MorphPoint {
    float heelElevation = 0.0F;
    float value = 0.0F;
};

struct MorphChannel {
    std::string name;
    float min = -3.0F;
    float max = 2.0F;
    std::vector<MorphPoint> points;
};

struct ProfileShoeRule {
    std::string key;
    std::string normalizedKey;
    std::string category;
    float heelElevation = 0.0F;
    float confidence = 1.0F;
    std::string source;
    std::vector<std::string> assetModels;
};

struct ProfileKeywordRule {
    std::string contains;
    std::string category;
    float heelElevation = 0.0F;
    float confidence = 0.5F;
};

struct StockingProfile {
    std::string id;
    std::string name;
    bool enabled = true;
    bool builtIn = false;
    int priority = 0;
    bool matchAll = false;
    std::vector<std::string> stockingKeys;
    std::vector<std::string> stockingEditorIds;
    std::vector<std::string> stockingAssetKeys;
    std::vector<std::string> slots;
    std::vector<MorphChannel> channels;
    std::vector<ProfileShoeRule> shoeRules;
    std::vector<ProfileKeywordRule> keywordRules;
    std::string sourcePath;
    std::string profileSha256;
    std::string verificationStatus = "unverified";
    std::vector<std::string> verificationReasons;
};

struct ProfileVerificationEntry {
    std::string status;
    std::string profileSha256;
    std::vector<std::string> reasons;
};

struct MorphValue {
    std::string name;
    float min = -3.0F;
    float max = 2.0F;
    float value = 0.0F;
    bool managed = false;
};

struct NpcMorphPlan {
    bool profileMatched = false;
    bool profileVerified = false;
    bool manualRequired = false;
    bool keepExisting = false;
    bool applyChannels = false;
    bool hasShoe = false;
    std::string profileId;
    std::string profileName;
    std::string stockingKey;
    std::string stockingName;
    std::string shoeKey;
    std::string shoeName;
    std::string shoeEditorId;
    std::string source;
    std::string status;
    std::string reason;
    float heelElevation = 0.0F;
    std::vector<MorphValue> channels;
    std::vector<MorphValue> profileChannels;
};

struct AppliedChannelLedgerEntry {
    std::string name;
    std::string firstUsedAt;
    std::string lastUsedAt;
};

struct ProfileRow {
    std::string id;
    std::string name;
    std::string sourcePath;
    int priority = 0;
    bool enabled = true;
    bool builtIn = false;
    bool selected = false;
    bool matchesCurrent = false;
    bool verified = false;
    std::size_t channelCount = 0;
    std::string verificationStatus = "unverified";
};

struct ShoeRecord {
    std::string key;
    std::string normalizedKey;
    std::string plugin;
    std::string localFormId;
    std::string editorId;
    std::string name;
    std::string category;
    std::string baselineModel;
    float noheel = 0.0F;
    float heelElevation = 0.0F;
    float confidence = 1.0F;
    std::string source;
};

struct ShoeOverride {
    std::string key;
    std::string normalizedKey;
    std::string plugin;
    std::string localFormId;
    std::string editorId;
    std::string name;
    std::string mode;
    std::string profileId;
    std::string legacyReason;
    std::string updatedAt;
    std::vector<std::string> armaModels;
    std::unordered_map<std::string, float> channels;
    std::optional<float> heelElevation;
    float noheel = 0.0F;
    bool enabled = true;
    bool legacy = false;
};

struct ShoeRow {
    std::string key;
    std::string name;
    std::string source;
    std::string category;
    std::string updatedAt;
    float noheel = 0.0F;
    float heelElevation = 0.0F;
    float confidence = 0.0F;
    bool enabled = true;
    bool current = false;
    bool hasNoheel = false;
    bool hasOverride = false;
    bool builtIn = false;
    bool pathChanged = false;
    bool hasShapeFitCache = false;
    int shapeFitStrength = 0;
    std::size_t shapeFitMovedVertices = 0;
    bool hasClippingMasks = false;
    std::size_t clippingMaskRecords = 0;
    std::size_t clippingMaskHiddenTriangles = 0;
    bool hasShapeFitTuning = false;
    bool hasClippingTuning = false;
};

struct Snapshot {
    bool dataLoaded = false;
    bool dataValid = false;
    bool skeeAvailable = false;
    bool legacyConflict = false;
    std::string conflictProvider;
    bool stockingApplicable = false;
    bool previewActive = false;
    bool previewStateStale = false;
    bool manualCalibrationRequired = false;
    bool manualCalibrationReadUnavailable = false;
    bool profileVerified = false;
    bool currentHasNoheel = false;
    bool currentPathChanged = false;
    float currentNoheel = 0.0F;
    float previewValue = 0.0F;
    float heelElevation = 0.0F;
    float confidence = 0.0F;
    int clippingSurfaceStrength = kUnknownShoeClippingSurfaceStrengthDefault;
    int clippingToeStrength = kUnknownShoeClippingToeStrengthDefault;
    bool clippingIslandCleanup = false;
    std::uint32_t clippingSurfaceCurveVersion =
        kUnknownShoeClippingSurfaceCurveVersion;
    bool clippingShapeFit = true;
    int clippingShapeFitStrength = kUnknownShoeShapeFitStrengthDefault;
    bool clippingTuningSaved = false;
    bool shapeFitTuningSaved = false;
    bool barefootTuningSaved = false;
    std::string stockingKey;
    std::string stockingName;
    std::string stockingEditorId;
    std::vector<std::string> stockingAssetKeys;
    std::string profileId;
    std::string profileName;
    std::string profileVerificationStatus = "unverified";
    std::vector<std::string> profileVerificationReasons;
    std::string shoeKey;
    std::string shoeName;
    std::string shoePlugin;
    std::string shoeEditorId;
    std::string shoeCategory;
    std::vector<std::string> shoeModels;
    std::string source;
    std::string sourceDetail;
    std::string reason;
    std::string fallbackStrategy;
    std::string status;
    std::string lastAction;
    std::size_t appliedChannelLedgerCount = 0;
    std::vector<std::string> sharedMorphWarnings;
    std::vector<MorphValue> channels;
    std::vector<MorphValue> defaultChannels;
    std::string defaultChannelSource;
    std::vector<ShoeRow> rows;
    std::vector<ProfileRow> profiles;
    std::vector<std::string> activity;
};

class Manager {
public:
    static auto GetSingleton() -> Manager&;

    void ConfigureRuntimePolicy(RuntimePolicy::Decision a_decision);
    void Load();
    void RequestApply(
        std::string_view a_reason,
        bool a_suppressRuntimeEvaluation = false,
        bool a_reapplySavedShapeFitAfterMorph = false);
    void OnPostLoadGame(bool a_success);
    void OnNewGame();
    void OnEquip(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_equipped);

    [[nodiscard]] auto GetSnapshot() const -> Snapshot;
    [[nodiscard]] auto GetSettings() const -> Settings;
    [[nodiscard]] auto IsDataReady() const -> bool;
    [[nodiscard]] auto CanWriteNormalMorphs() const -> bool;

    void PreviewChannel(std::string_view a_channel, float a_value);
    void PreviewDefaultChannels();
    void CancelPreview();
    void RegisterCurrent();
    void AutoFitCurrent(int a_strength);
    void AutoCalibrateCurrent();
    void OnAutoCalibrationFlatReferenceCaptured(
        std::uint64_t a_requestId,
        bool a_modelUpdateSucceeded = true,
        std::string_view a_reason = {});
    void OnAutoCalibrationResolved(
        std::uint64_t a_transactionId,
        bool a_succeeded,
        std::string_view a_reason);
    [[nodiscard]] auto SaveCurrent(
        std::optional<int> a_shapeFitStrength = std::nullopt)
        -> std::uint64_t;
    [[nodiscard]] auto GetSaveResult(
        std::uint64_t a_requestId,
        bool& a_succeeded) const -> bool;
    void RestoreBuiltin();
    void RestoreOverride(std::string_view a_key);
    void DeleteOverride();
    void DeleteShoeData(std::string_view a_key);
    void ForceApply();
    void RefreshStockingMesh();
    void SetSetting(SettingId a_setting, bool a_value);
    void SetClippingTuning(
        std::string_view a_shoeKey,
        int a_surfaceStrength,
        int a_toeStrength,
        bool a_islandCleanup);
    void SetShapeFitTuning(
        std::string_view a_shoeKey,
        bool a_enabled,
        int a_strength);
    void SetLanguage(std::string_view a_language);
    void SetPreferredProfile(std::string_view a_profileId);
    void SetUnknownShoeStrategy(UnknownShoeStrategy a_strategy);
    void SetNpcWorkbenchHotkey(std::uint32_t a_key);
    [[nodiscard]] auto BuildNpcMorphPlan(RE::Actor& a_actor) const -> NpcMorphPlan;
    [[nodiscard]] auto SaveNpcSharedOverride(
        RE::Actor& a_actor,
        const NpcMorphPlan& a_expected,
        const std::unordered_map<std::string, float>& a_channels,
        std::string& a_errorKey) -> bool;
    [[nodiscard]] auto GetManagedMorphNames() const -> std::vector<std::string>;
    [[nodiscard]] auto GetSharedDataRevision() const -> std::uint64_t;
    void ReloadProfiles();
    void SafeUninstall();
    void ResumeAutomaticAdaptation();
    void OpenConfigDirectory() const;

    [[nodiscard]] auto ConfigDirectory() const -> fs::path;

private:
    Manager() = default;

    struct PendingCalibrationHeight {
        std::string profileId;
        std::string shoeKey;
        std::string stockingKey;
        std::unordered_map<std::string, float> channels;
        std::optional<float> heelElevation;
        std::optional<ShoeOverride> previousOverride;
        std::vector<MorphValue> previousAppliedChannels;
        std::vector<MorphValue> temporaryAppliedChannels;
        bool restoreShapeFitSettings = false;
        bool previousShapeFitExperiment = false;
        bool previousClippingShapeFit = false;
        bool hadPreviousShapeFitTuning = false;
        std::optional<ShapeFitTuning> previousShapeFitTuning;
        ShapeFitTuning temporaryShapeFitTuning{};
        bool temporaryShapeFitExperiment = false;
        bool temporaryClippingShapeFit = false;
        std::uint64_t sessionId = 0;
        std::uint64_t transactionId = 0;
        std::uint64_t flatReferenceCaptureRequest = 0;
        float flatReferenceNoheel = 0.0F;
        std::uint64_t appliedChannelOwnerToken = 0;
        bool flatReferenceCaptureQueued = false;
        bool deferredGeometryRolledBack = false;
    };

    void EvaluatePlayer(
        RE::Actor& a_player,
        std::string_view a_reason,
        bool a_suppressRuntimeEvaluation = false,
        bool a_reapplySavedShapeFitAfterMorph = false);
    [[nodiscard]] auto BuildRows(const Snapshot& a_snapshot) const -> std::vector<ShoeRow>;
    [[nodiscard]] auto BuildProfileRows(std::string_view a_selected,
                                        std::string_view a_stockingKey,
                                        std::string_view a_stockingEditorId,
                                        const std::vector<std::string>& a_stockingAssetKeys) const
        -> std::vector<ProfileRow>;
    [[nodiscard]] auto ResolvePathChanged(const ShoeRecord& a_baseline,
                                          const ShoeOverride* a_override,
                                          const std::vector<std::string>& a_currentModels) const -> bool;

    void LoadSettings();
    void LoadClippingTuning();
    void LoadShapeFitTuning();
    void LoadBarefootAngle();
    void LoadBaseline();
    void LoadLegacyCosProfile();
    void LoadProfiles();
    [[nodiscard]] auto LoadProfileFile(const fs::path& a_path, StockingProfile& a_out) const -> bool;
    void LoadOverrides();
    void LoadAppliedChannelLedger();
    void LoadAssetMorphIndex();
    void LoadProfileVerification();
    void ApplyProfileVerification(StockingProfile& a_profile) const;
    [[nodiscard]] auto SaveOverridesLocked() -> bool;
    [[nodiscard]] auto SaveAppliedChannelLedgerLocked() -> bool;
    [[nodiscard]] auto SaveSettingsLocked() -> bool;
    [[nodiscard]] auto SaveClippingTuningLocked() -> bool;
    [[nodiscard]] auto SaveShapeFitTuningLocked() -> bool;
    [[nodiscard]] auto SaveBarefootAngleLocked() -> bool;
    void RecoverCorruptOverridesLocked(std::string_view a_reason);
    [[nodiscard]] auto RecordAppliedChannelsLocked(
        const std::unordered_set<std::string>& a_names) -> bool;

    void QueueTask(std::function<void()> a_task);
    void AppendActivity(std::string a_message);
    [[nodiscard]] std::uint64_t
    DiscardPendingCalibrationHeightLocked();
    void CancelDeferredCalibrationGeometry(
        std::uint64_t a_transactionId,
        std::string_view a_reason);
    [[nodiscard]] auto RollbackPendingCalibrationBeforeMeshRefresh()
        -> bool;
    [[nodiscard]] auto
    SettlePendingCalibrationForTargetChange() -> bool;
    void DetachExplicitlyPersistedPendingDataLocked(
        std::string_view a_profileId,
        std::string_view a_shoeKey,
        std::string_view a_stockingKey,
        bool a_overridePersisted,
        bool a_shapeFitTuningPersisted);
    [[nodiscard]] static auto PendingMatchesEquipment(
        const PendingCalibrationHeight& a_pending,
        std::string_view a_profileId,
        std::string_view a_shoeKey,
        std::string_view a_stockingKey) -> bool;
    [[nodiscard]] static auto PendingMatchesTransaction(
        const PendingCalibrationHeight& a_pending,
        const PendingCalibrationHeight& a_expected) -> bool;
    [[nodiscard]] auto NormalMorphWritesAllowed() const -> bool;
    void ClearPreviewStateLocked();
    void ClearPreviewLocked();
    void MarkPreviewSnapshotStaleLocked();
    bool ApplyChannels(
        RE::Actor& a_player,
        const std::vector<MorphValue>& a_channels,
        bool a_mustUpdate,
        MorphWritePolicy::Intent a_intent =
            MorphWritePolicy::Intent::kNormal,
        bool a_requestRuntimeEvaluation = true,
        bool a_reapplySavedShapeFitAfterMorph = false,
        bool a_preserveUnlistedApplied = false,
        std::uint64_t a_ownershipToken = 0,
        MorphWritePolicy::CommitOutcome*
            a_outcome = nullptr);

    mutable std::mutex m_mutex;
    Snapshot m_snapshot;
    Settings m_settings;
    std::unordered_map<std::string, ClippingTuning> m_clippingTuning;
    std::unordered_map<std::string, ShapeFitTuning> m_shapeFitTuning;
    std::unordered_map<std::string, BarefootAngle> m_barefootAngles;
    std::vector<std::string> m_activity;
    std::unordered_map<std::string, std::string> m_activeStockings;
    std::unordered_map<std::string, ShoeRecord> m_baselineShoes;
    std::unordered_map<std::string, ShoeOverride> m_overrides;
    std::optional<PendingCalibrationHeight>
        m_pendingCalibrationHeight;
    std::uint64_t m_autoCalibrationTransactionSequence = 0;
    std::vector<ShoeOverride> m_legacyOverrides;
    std::vector<nlohmann::json> m_quarantinedOverrides;
    std::unordered_map<std::string, StockingProfile> m_profiles;
    std::unordered_map<std::string, ProfileVerificationEntry> m_profileVerifications;

    RuntimePolicy::Decision m_runtimePolicy;
    PreviewScope::Slot m_preview;
    std::unordered_map<std::string, float> m_lastApplied;
    std::unordered_map<std::string, std::uint64_t>
        m_appliedChannelOwner;
    std::uint64_t m_morphOwnershipSequence = 0;
    std::unordered_map<std::string, AppliedChannelLedgerEntry> m_appliedChannelLedger;
    std::unordered_map<std::string, std::size_t> m_shoeMorphAssetCounts;
    std::atomic_bool m_applyPending{false};
    std::atomic_bool m_loaded{false};
    std::atomic_uint64_t m_equipSequence{0};
    std::atomic_uint64_t m_saveRequestSequence{0};
    std::atomic_uint64_t m_saveCompletedSequence{0};
    std::atomic_bool m_saveSucceeded{false};
    std::atomic_uint64_t m_sharedDataRevision{0};
    bool m_dataValid = false;
    bool m_legacyConflict = false;
    std::string m_conflictProvider;
    bool m_appliedChannelLedgerDirty = false;
    bool m_appliedChannelLedgerRestoredFromBackup = false;
    float m_defaultNoheel = 1.0F;
    std::size_t m_profileErrorCount = 0;
};

}  // namespace CosAdaptive
