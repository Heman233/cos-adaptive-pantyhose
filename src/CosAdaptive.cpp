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

#include "CosAdaptive.h"

#include "JsonSupport.h"
#include "Localization.h"
#include "OverrideScope.h"
#include "ProfileSelection.h"
#include "SKEEIntegration.h"

#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
#include "UnknownShoeClipping/ClippingRuntime.h"
#endif

#include <bcrypt.h>

namespace {

constexpr std::string_view kDataRoot = "Data/SKSE/Plugins/CosAdaptivePantyhose"sv;
constexpr std::string_view kBaselineFile = "baseline.json"sv;
constexpr std::string_view kOverridesFile = "overrides.json"sv;
constexpr std::string_view kSettingsFile = "settings.ini"sv;
constexpr std::string_view kClippingTuningFile = "clipping-tuning.json"sv;
constexpr std::string_view kShapeFitTuningFile = "shape-fit-tuning.json"sv;
constexpr std::string_view kBarefootAngleFile = "barefoot-angle.json"sv;
constexpr std::string_view kBarefootScopeKey = "@barefoot"sv;
constexpr std::string_view kStateFile = "state.json"sv;
constexpr std::string_view kAssetMorphIndexFile = "asset-morph-index.json"sv;
constexpr std::string_view kProfilesDirectory = "profiles"sv;
constexpr std::string_view kLegacyCosProfileId = "cos-caenarvon"sv;

using CosAdaptive::MorphChannel;
using CosAdaptive::StockingProfile;
using CosAdaptive::UnknownShoeStrategy;

struct ArmorIdentity {
    RE::TESObjectARMO* armor = nullptr;
    std::string key;
    std::string normalizedKey;
    std::string plugin;
    std::string localFormId;
    std::string editorId;
    std::string name;
    std::vector<std::string> models;
    std::vector<std::string> assetKeys;
};

struct ShoeResolution {
    std::optional<float> heelElevation;
    std::unordered_map<std::string, float> learnedChannels;
    std::string category;
    std::string source;
    std::string detail;
    std::string reason;
    float confidence = 0.0F;
};

auto FindLoadedMorphProvider() -> std::optional<std::string>
{
    static constexpr std::array kKnownProviders{
        std::pair{L"AdeptivePantyhose_SE.dll"sv, "AdeptivePantyhose_SE.dll"sv},
        std::pair{L"AdeptivePantyhose_SE_Log.dll"sv, "AdeptivePantyhose_SE_Log.dll"sv},
        std::pair{L"AdeptivePantyhose_AE.dll"sv, "AdeptivePantyhose_AE.dll"sv},
        std::pair{L"AdeptivePantyhose_AE_Log.dll"sv, "AdeptivePantyhose_AE_Log.dll"sv},
        std::pair{
            L"Automatic_Stocking_Adaptation_for_Heel.dll"sv,
            "Automatic_Stocking_Adaptation_for_Heel.dll"sv,
        },
    };

    for (const auto& [moduleName, displayName] : kKnownProviders) {
        if (::GetModuleHandleW(moduleName.data()) != nullptr) {
            return std::string{displayName};
        }
    }
    return std::nullopt;
}

auto CaseFoldAscii(std::string_view a_value) -> std::string
{
    std::string result{a_value};
    std::ranges::transform(result, result.begin(), [](unsigned char a_char) {
        return static_cast<char>(std::tolower(a_char));
    });
    return result;
}

auto Sha256File(const fs::path& a_path) -> std::optional<std::string>
{
    std::ifstream input{a_path, std::ios::binary};
    if (!input) {
        return std::nullopt;
    }

    BCRYPT_ALG_HANDLE algorithm{};
    BCRYPT_HASH_HANDLE hash{};
    const auto cleanup = [&]() {
        if (hash != nullptr) {
            ::BCryptDestroyHash(hash);
            hash = nullptr;
        }
        if (algorithm != nullptr) {
            ::BCryptCloseAlgorithmProvider(algorithm, 0);
            algorithm = nullptr;
        }
    };

    if (::BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        cleanup();
        return std::nullopt;
    }

    DWORD objectLength = 0;
    DWORD resultLength = 0;
    if (::BCryptGetProperty(algorithm,
                            BCRYPT_OBJECT_LENGTH,
                            reinterpret_cast<PUCHAR>(&objectLength),
                            sizeof(objectLength),
                            &resultLength,
                            0) != 0) {
        cleanup();
        return std::nullopt;
    }

    DWORD digestLength = 0;
    if (::BCryptGetProperty(algorithm,
                            BCRYPT_HASH_LENGTH,
                            reinterpret_cast<PUCHAR>(&digestLength),
                            sizeof(digestLength),
                            &resultLength,
                            0) != 0) {
        cleanup();
        return std::nullopt;
    }

    std::vector<uint8_t> hashObject(objectLength);
    if (::BCryptCreateHash(algorithm,
                           &hash,
                           hashObject.data(),
                           static_cast<ULONG>(hashObject.size()),
                           nullptr,
                           0,
                           0) != 0) {
        cleanup();
        return std::nullopt;
    }

    std::array<uint8_t, 64 * 1024> buffer{};
    while (input) {
        input.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
        const auto count = static_cast<ULONG>(input.gcount());
        if (count > 0 &&
            ::BCryptHashData(hash, buffer.data(), count, 0) != 0) {
            cleanup();
            return std::nullopt;
        }
    }
    if (!input.eof()) {
        cleanup();
        return std::nullopt;
    }

    std::vector<uint8_t> digest(digestLength);
    if (::BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) != 0) {
        cleanup();
        return std::nullopt;
    }
    cleanup();

    std::string result;
    result.reserve(digest.size() * 2);
    for (const auto byte : digest) {
        result += std::format("{:02X}", byte);
    }
    return result;
}

auto NormalizeModelPath(std::string_view a_path) -> std::string
{
    std::string result{a_path};
    std::ranges::replace(result, '\\', '/');
    result = CaseFoldAscii(result);
    constexpr std::string_view kMeshesPrefix = "meshes/";
    if (result.starts_with(kMeshesPrefix)) {
        result.erase(0, kMeshesPrefix.size());
    }
    return result;
}

auto NormalizeFormKey(std::string_view a_key) -> std::string
{
    return CaseFoldAscii(a_key);
}

auto BarefootAngleRecordKey(std::string_view a_profileId,
                            std::string_view a_stockingKey) -> std::string
{
    return std::format(
        "{}|{}",
        CaseFoldAscii(a_profileId),
        CaseFoldAscii(NormalizeFormKey(a_stockingKey)));
}

auto AssetKeyForModel(std::string_view a_plugin, std::string_view a_model) -> std::string
{
    auto path = NormalizeModelPath(a_model);
    const auto slash = path.find_last_of('/');
    if (slash != std::string::npos) {
        path.erase(0, slash + 1);
    }
    const auto dot = path.find_last_of('.');
    if (dot != std::string::npos) {
        path.erase(dot);
    }
    return CaseFoldAscii(std::format("{}|{}", a_plugin, path));
}

auto NowUtc() -> std::string
{
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
    gmtime_s(&utc, &time);

    char buffer[32]{};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buffer;
}

auto ConfigPath(std::string_view a_fileName) -> fs::path
{
    return fs::path{kDataRoot} / a_fileName;
}

auto NormalizePhysicalPath(std::wstring a_path) -> fs::path
{
    constexpr std::wstring_view kExtendedUnc = LR"(\\?\UNC\)";
    constexpr std::wstring_view kExtended = LR"(\\?\)";
    if (a_path.starts_with(kExtendedUnc)) {
        a_path = LR"(\\)" + a_path.substr(kExtendedUnc.size());
    } else if (a_path.starts_with(kExtended)) {
        a_path.erase(0, kExtended.size());
    }
    return fs::path{a_path};
}

auto ResolvePhysicalPath(const fs::path& a_path) -> fs::path
{
    const auto handle = ::CreateFileW(
        a_path.c_str(),
        FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return {};
    }

    std::wstring buffer(32768, L'\0');
    auto length = ::GetFinalPathNameByHandleW(
        handle,
        buffer.data(),
        static_cast<DWORD>(buffer.size()),
        FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (length >= buffer.size()) {
        buffer.resize(static_cast<std::size_t>(length) + 1);
        length = ::GetFinalPathNameByHandleW(
            handle,
            buffer.data(),
            static_cast<DWORD>(buffer.size()),
            FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    }
    ::CloseHandle(handle);
    if (length == 0 || length >= buffer.size()) {
        return {};
    }
    buffer.resize(length);
    return NormalizePhysicalPath(std::move(buffer));
}

auto ResolvePhysicalDirectoryPath(const fs::path& a_path) -> fs::path
{
    if (const auto resolved = ResolvePhysicalPath(a_path);
        !resolved.empty() && fs::is_directory(resolved)) {
        return resolved;
    }
    for (const auto fileName : std::array{
             kSettingsFile,
             kOverridesFile,
             kBaselineFile,
         }) {
        if (const auto resolved =
                ResolvePhysicalPath(
                    a_path / std::string{fileName});
            !resolved.empty()) {
            return resolved.parent_path();
        }
    }
    return {};
}

auto JsonString(const json& a_node, std::string_view a_key, std::string a_default = {}) -> std::string
{
    return CosAdaptive::JsonSupport::StringOr(a_node, a_key, std::move(a_default));
}

auto JsonBool(const json& a_node, std::string_view a_key, bool a_default) -> bool
{
    return CosAdaptive::JsonSupport::BoolOr(a_node, a_key, a_default);
}

auto JsonFloat(const json& a_node, std::string_view a_key, float a_default) -> float
{
    return CosAdaptive::JsonSupport::FloatOr(a_node, a_key, a_default);
}

auto JsonInt(const json& a_node, std::string_view a_key, int a_default) -> int
{
    return CosAdaptive::JsonSupport::IntOr(a_node, a_key, a_default);
}

auto ClampClippingStrength(int a_value) -> int
{
    return std::clamp(
        a_value,
        CosAdaptive::kUnknownShoeClippingStrengthMin,
        CosAdaptive::kUnknownShoeClippingStrengthMax);
}

auto ClampShapeFitStrength(int a_value) -> int
{
    return std::clamp(
        a_value,
        CosAdaptive::kUnknownShoeShapeFitStrengthMin,
        CosAdaptive::kUnknownShoeShapeFitStrengthMax);
}

auto ParseUnknownShoeStrategy(std::string_view a_value) -> UnknownShoeStrategy
{
    const auto value = CaseFoldAscii(a_value);
    if (value == "manual_required") {
        return UnknownShoeStrategy::kManualRequired;
    }
    if (value == "treat_as_flat") {
        return UnknownShoeStrategy::kTreatAsFlat;
    }
    if (value == "treat_as_high") {
        return UnknownShoeStrategy::kTreatAsHigh;
    }
    if (value == "preserve_last") {
        return UnknownShoeStrategy::kPreserveLast;
    }
    return UnknownShoeStrategy::kManualRequired;
}

auto UnknownShoeStrategyName(UnknownShoeStrategy a_strategy) -> std::string_view
{
    switch (a_strategy) {
        case UnknownShoeStrategy::kManualRequired:
            return "manual_required"sv;
        case UnknownShoeStrategy::kTreatAsFlat:
            return "treat_as_flat"sv;
        case UnknownShoeStrategy::kTreatAsHigh:
            return "treat_as_high"sv;
        case UnknownShoeStrategy::kPreserveLast:
            return "preserve_last"sv;
        default:
            return "manual_required"sv;
    }
}

auto UnknownShoeStrategyDisplay(UnknownShoeStrategy a_strategy) -> std::string
{
    switch (a_strategy) {
        case UnknownShoeStrategy::kManualRequired:
            return CosAdaptive::Localization::Tr("strategy.manual");
        case UnknownShoeStrategy::kTreatAsFlat:
            return CosAdaptive::Localization::Tr("strategy.flat");
        case UnknownShoeStrategy::kTreatAsHigh:
            return CosAdaptive::Localization::Tr("strategy.high");
        case UnknownShoeStrategy::kPreserveLast:
            return CosAdaptive::Localization::Tr("strategy.preserve");
        default:
            return CosAdaptive::Localization::Tr("strategy.manual");
    }
}

auto ResolutionSourceDisplay(std::string_view a_source) -> std::string
{
    const auto key = std::format("resolution.source.{}", a_source);
    const auto translated = CosAdaptive::Localization::Tr(key);
    return translated == key ? std::string{a_source} : translated;
}

auto EvaluateChannel(const MorphChannel& a_channel, float a_heelElevation) -> float
{
    if (a_channel.points.empty()) {
        return 0.0F;
    }
    if (a_heelElevation <= a_channel.points.front().heelElevation) {
        return std::clamp(a_channel.points.front().value, a_channel.min, a_channel.max);
    }
    for (std::size_t index = 1; index < a_channel.points.size(); ++index) {
        const auto& right = a_channel.points[index];
        const auto& left = a_channel.points[index - 1];
        if (a_heelElevation <= right.heelElevation) {
            const auto span = right.heelElevation - left.heelElevation;
            const auto alpha = span > 0.00001F ? (a_heelElevation - left.heelElevation) / span : 0.0F;
            return std::clamp(std::lerp(left.value, right.value, alpha), a_channel.min, a_channel.max);
        }
    }
    const auto value = a_channel.points.back().value;
    return value < a_channel.min ? a_channel.min : (value > a_channel.max ? a_channel.max : value);
}

auto HasAnyToken(std::string_view a_haystack, const std::vector<std::string>& a_needles) -> bool
{
    const auto haystack = CaseFoldAscii(a_haystack);
    return std::ranges::any_of(a_needles, [&](const auto& needle) {
        return !needle.empty() && haystack.contains(CaseFoldAscii(needle));
    });
}

auto EqualsAnyFold(std::string_view a_value, const std::vector<std::string>& a_expected) -> bool
{
    const auto value = CaseFoldAscii(a_value);
    return std::ranges::any_of(a_expected, [&](const auto& expected) {
        return !expected.empty() && CaseFoldAscii(expected) == value;
    });
}

auto ParseSlot(std::string_view a_name) -> std::optional<RE::BGSBipedObjectForm::BipedObjectSlot>
{
    using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
    static constexpr std::array kSlots{
        std::pair{"kHead"sv, Slot::kHead},
        std::pair{"kHair"sv, Slot::kHair},
        std::pair{"kBody"sv, Slot::kBody},
        std::pair{"kHands"sv, Slot::kHands},
        std::pair{"kForearms"sv, Slot::kForearms},
        std::pair{"kAmulet"sv, Slot::kAmulet},
        std::pair{"kRing"sv, Slot::kRing},
        std::pair{"kFeet"sv, Slot::kFeet},
        std::pair{"kCalves"sv, Slot::kCalves},
        std::pair{"kShield"sv, Slot::kShield},
        std::pair{"kTail"sv, Slot::kTail},
        std::pair{"kLongHair"sv, Slot::kLongHair},
        std::pair{"kCirclet"sv, Slot::kCirclet},
        std::pair{"kEars"sv, Slot::kEars},
        std::pair{"kModMouth"sv, Slot::kModMouth},
        std::pair{"kModNeck"sv, Slot::kModNeck},
        std::pair{"kModChest"sv, Slot::kModChestPrimary},
        std::pair{"kModChestPrimary"sv, Slot::kModChestPrimary},
        std::pair{"kModChestSecondary"sv, Slot::kModChestSecondary},
        std::pair{"kModBack"sv, Slot::kModBack},
        std::pair{"kModMisc"sv, Slot::kModMisc1},
        std::pair{"kModMisc1"sv, Slot::kModMisc1},
        std::pair{"kModMisc2"sv, Slot::kModMisc2},
        std::pair{"kModPelvis"sv, Slot::kModPelvisPrimary},
        std::pair{"kModPelvisPrimary"sv, Slot::kModPelvisPrimary},
        std::pair{"kModPelvisSecondary"sv, Slot::kModPelvisSecondary},
        std::pair{"kModLegRight"sv, Slot::kModLegRight},
        std::pair{"kModLegLeft"sv, Slot::kModLegLeft},
        std::pair{"kModShoulder"sv, Slot::kModShoulder},
        std::pair{"kModArmLeft"sv, Slot::kModArmLeft},
        std::pair{"kModArmRight"sv, Slot::kModArmRight},
    };
    for (const auto& [name, slot] : kSlots) {
        if (CaseFoldAscii(a_name) == CaseFoldAscii(name)) {
            return slot;
        }
    }
    return std::nullopt;
}

auto WornArmorForSlot(RE::Actor& a_actor, std::string_view a_slotName) -> RE::TESObjectARMO*
{
    const auto parsed = ParseSlot(a_slotName);
    return parsed.has_value() ? a_actor.GetWornArmor(*parsed) : nullptr;
}

auto ProfileMatches(const StockingProfile& a_profile,
                    std::string_view a_stockingKey,
                    std::string_view a_editorId,
                    const std::vector<std::string>& a_assetKeys) -> bool
{
    if (!a_profile.enabled) {
        return false;
    }
    if (a_profile.matchAll) {
        return true;
    }

    const auto normalizedKey = NormalizeFormKey(a_stockingKey);
    if (!normalizedKey.empty()) {
        for (const auto& key : a_profile.stockingKeys) {
            if (NormalizeFormKey(key) == normalizedKey) {
                return true;
            }
        }
    }
    if (!a_editorId.empty() && EqualsAnyFold(a_editorId, a_profile.stockingEditorIds)) {
        return true;
    }
    for (const auto& assetKey : a_assetKeys) {
        for (const auto& expected : a_profile.stockingAssetKeys) {
            if (CaseFoldAscii(assetKey) == CaseFoldAscii(expected)) {
                return true;
            }
        }
    }
    return false;
}

auto ProfileSpecificity(const StockingProfile& a_profile,
                        std::string_view a_stockingKey,
                        std::string_view a_editorId,
                        const std::vector<std::string>& a_assetKeys) -> int
{
    const auto normalizedKey = NormalizeFormKey(a_stockingKey);
    for (const auto& key : a_profile.stockingKeys) {
        if (!normalizedKey.empty() && NormalizeFormKey(key) == normalizedKey) {
            return 4;
        }
    }
    if (!a_editorId.empty() && EqualsAnyFold(a_editorId, a_profile.stockingEditorIds)) {
        return 3;
    }
    for (const auto& assetKey : a_assetKeys) {
        for (const auto& expected : a_profile.stockingAssetKeys) {
            if (CaseFoldAscii(assetKey) == CaseFoldAscii(expected)) {
                return 2;
            }
        }
    }
    return a_profile.matchAll ? 1 : 0;
}

struct ResolvedCurrentProfile {
    const StockingProfile* profile = nullptr;
    std::optional<ArmorIdentity> matchedStocking;
    bool preferredFallback = false;
    bool ambiguous = false;
};

auto MakeArmorIdentity(RE::TESObjectARMO* a_armor) -> ArmorIdentity;

auto ResolveCurrentProfile(RE::Actor& a_actor,
                           const std::vector<StockingProfile>& a_profiles,
                           const CosAdaptive::Settings& a_settings)
    -> ResolvedCurrentProfile
{
    std::vector<CosAdaptive::ProfileSelection::Candidate> candidates;
    std::vector<std::optional<ArmorIdentity>> matchedStockings;
    candidates.reserve(a_profiles.size());
    matchedStockings.reserve(a_profiles.size());

    for (const auto& profile : a_profiles) {
        std::optional<ArmorIdentity> matchedStocking;
        if (!profile.builtIn || a_settings.builtInData) {
            for (const auto& slotName : profile.slots) {
                auto* armor = WornArmorForSlot(a_actor, slotName);
                if (armor == nullptr) {
                    continue;
                }
                auto identity = MakeArmorIdentity(armor);
                if (ProfileMatches(profile,
                                   identity.normalizedKey,
                                   identity.editorId,
                                   identity.assetKeys)) {
                    matchedStocking = std::move(identity);
                    break;
                }
            }
        }

        std::vector<std::string_view> channelNames;
        channelNames.reserve(profile.channels.size());
        for (const auto& channel : profile.channels) {
            channelNames.push_back(channel.name);
        }

        candidates.push_back(CosAdaptive::ProfileSelection::Candidate{
            profile.id,
            matchedStocking.has_value(),
            matchedStocking.has_value()
                ? ProfileSpecificity(profile,
                                     matchedStocking->normalizedKey,
                                     matchedStocking->editorId,
                                     matchedStocking->assetKeys)
                : 0,
            profile.priority,
            std::move(channelNames),
        });
        matchedStockings.push_back(std::move(matchedStocking));
    }

    const auto selection =
        CosAdaptive::ProfileSelection::Select(candidates, a_settings.preferredProfile);

    ResolvedCurrentProfile result;
    result.preferredFallback = selection.preferredFallback;
    if (selection.status == CosAdaptive::ProfileSelection::Status::kSelected) {
        result.profile = &a_profiles[selection.index];
        result.matchedStocking = std::move(matchedStockings[selection.index]);
    } else if (selection.status ==
               CosAdaptive::ProfileSelection::Status::kAmbiguous) {
        result.ambiguous = true;
    }
    return result;
}

auto ReadJson(const fs::path& a_path, json& a_out) -> bool
{
    std::string content;
    std::string error;
    if (!CosAdaptive::JsonSupport::ReadTextFile(a_path, content, error)) {
        return false;
    }

    auto parsed = CosAdaptive::JsonSupport::Parse(content, error);
    if (!parsed.has_value()) {
        logger::error("JSON parse failed for '{}': {}", a_path.string(), error);
        return false;
    }
    a_out = std::move(*parsed);
    return true;
}

auto WriteTextAtomic(const fs::path& a_path, std::string_view a_content, bool a_makeBackup) -> bool
{
    std::error_code ec;
    fs::create_directories(a_path.parent_path(), ec);
    if (ec) {
        logger::error("Could not create config directory '{}': {}", a_path.parent_path().string(), ec.message());
        return false;
    }

    const auto tempPath = fs::path{a_path.string() + ".tmp"};
    {
        std::ofstream output{tempPath, std::ios::binary | std::ios::trunc};
        if (!output) {
            logger::error("Could not open temporary file '{}'", tempPath.string());
            return false;
        }
        output.write(a_content.data(), static_cast<std::streamsize>(a_content.size()));
        output.flush();
        if (!output) {
            logger::error("Could not fully write temporary file '{}'", tempPath.string());
            fs::remove(tempPath, ec);
            return false;
        }
    }

    if (a_makeBackup && fs::exists(a_path, ec) && !ec) {
        const auto backupPath = fs::path{a_path.string() + ".bak"};
        if (!::CopyFileW(a_path.c_str(), backupPath.c_str(), FALSE)) {
            logger::warn("Could not create backup '{}'; continuing without replacing it", backupPath.string());
        }
    }

    if (!::MoveFileExW(tempPath.c_str(), a_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const auto error = ::GetLastError();
        logger::error("Atomic replace failed for '{}' (Win32={})", a_path.string(), error);
        fs::remove(tempPath, ec);
        return false;
    }

    return true;
}

auto CollectArmorModels(RE::TESObjectARMO* a_armor) -> std::vector<std::string>
{
    std::vector<std::string> models;
    if (a_armor == nullptr) {
        return models;
    }

    std::unordered_set<std::string> seen;
    for (auto* addon : a_armor->armorAddons) {
        if (addon == nullptr) {
            continue;
        }

        for (const auto sex : {RE::SEXES::kMale, RE::SEXES::kFemale}) {
            const char* model = addon->bipedModels[sex].GetModel();
            if (model == nullptr || model[0] == '\0') {
                continue;
            }

            auto normalized = NormalizeModelPath(model);
            if (seen.insert(normalized).second) {
                models.emplace_back(std::move(normalized));
            }
        }
    }
    return models;
}

auto MakeArmorIdentity(RE::TESObjectARMO* a_armor) -> ArmorIdentity
{
    ArmorIdentity identity;
    if (a_armor == nullptr) {
        return identity;
    }

    identity.armor = a_armor;
    auto* file = a_armor->GetFile(0);
    if (file == nullptr) {
        file = a_armor->GetFile(-1);
    }

    if (file == nullptr || file->GetFilename().empty()) {
        return identity;
    }

    identity.plugin = file->GetFilename();
    identity.localFormId = std::format("{:06X}", a_armor->GetLocalFormID() & 0xFFFFFF);
    identity.key = std::format("{}|{}", identity.plugin, identity.localFormId);
    identity.normalizedKey = NormalizeFormKey(identity.key);

    if (const char* editorId = a_armor->GetFormEditorID(); editorId != nullptr) {
        identity.editorId = editorId;
    }
    if (const char* name = a_armor->GetName(); name != nullptr) {
        identity.name = name;
    }
    identity.models = CollectArmorModels(a_armor);
    std::unordered_set<std::string> seenAssetKeys;
    for (const auto& model : identity.models) {
        const auto assetKey = AssetKeyForModel(identity.plugin, model);
        if (seenAssetKeys.insert(assetKey).second) {
            identity.assetKeys.emplace_back(assetKey);
        }
    }
    return identity;
}

auto IsFlat(float a_value) -> bool
{
    return std::abs(a_value) < 0.00001F;
}

}  // namespace

namespace CosAdaptive {

auto Manager::GetSingleton() -> Manager&
{
    static Manager s_singleton;
    return s_singleton;
}

void Manager::ConfigureRuntimePolicy(RuntimePolicy::Decision a_decision)
{
    {
        std::scoped_lock lock{m_mutex};
        m_runtimePolicy = a_decision;
    }
    logger::info(
        "Manager runtime write policy: tier={} normalMorphWrites={} safeCleanup={}",
        RuntimePolicy::TierName(a_decision.tier),
        MorphWritePolicy::Allows(a_decision, MorphWritePolicy::Intent::kNormal),
        MorphWritePolicy::Allows(a_decision, MorphWritePolicy::Intent::kSafeCleanup));
}

auto Manager::ConfigDirectory() const -> fs::path
{
    HMODULE module = ::GetModuleHandleW(L"CosAdaptivePantyhose.dll");
    if (module != nullptr) {
        std::wstring modulePath(32768, L'\0');
        const auto length = ::GetModuleFileNameW(module, modulePath.data(), static_cast<DWORD>(modulePath.size()));
        if (length > 0 && length < modulePath.size()) {
            modulePath.resize(length);
            return fs::path{modulePath}.parent_path() / "CosAdaptivePantyhose";
        }
    }
    return fs::path{kDataRoot};
}

void Manager::Load()
{
    if (m_loaded.exchange(true)) {
        return;
    }

    logger::info("Plugin version: {}", kPluginVersion);
    logger::info("Configuration directory: {}", ConfigDirectory().string());

    LoadSettings();
    LoadClippingTuning();
    LoadShapeFitTuning();
    LoadBarefootAngle();
    LoadAppliedChannelLedger();
    LoadAssetMorphIndex();
    LoadProfileVerification();
    LoadBaseline();
    LoadProfiles();
    if (m_dataValid) {
        LoadOverrides();
    }

    if (const auto provider = FindLoadedMorphProvider(); provider.has_value()) {
        m_conflictProvider = *provider;
        m_legacyConflict = true;
    }
    if (m_legacyConflict) {
        logger::error(
            "Known morph provider '{}' is loaded. Automatic morph writes are paused to prevent "
            "two providers from fighting over the same morph.",
            m_conflictProvider);
    }

    {
        std::scoped_lock lock{m_mutex};
        const auto skee = SKEEIntegration::GetSingleton().IsAvailable();
        m_snapshot.dataLoaded = true;
        m_snapshot.dataValid = m_dataValid;
        m_snapshot.skeeAvailable = skee;
        m_snapshot.legacyConflict = m_legacyConflict;
        m_snapshot.conflictProvider = m_conflictProvider;
        m_snapshot.lastAction = Localization::Tr("reason.initialize");
        if (m_settings.safeUninstallMode) {
            m_snapshot.status = Localization::Tr("status.load.safe");
        } else if (!m_dataValid) {
            m_snapshot.status = Localization::Tr("status.load.baseline_invalid");
        } else if (m_legacyConflict) {
            m_snapshot.status = Localization::Tr("status.load.provider_conflict");
        } else if (!skee) {
            m_snapshot.status = Localization::Tr("status.load.skee_unavailable");
        } else {
            m_snapshot.status = Localization::Tr("status.load.waiting_game");
        }
        if (m_profileErrorCount > 0) {
            m_snapshot.status += Localization::Format(
                "status.load.profile_errors",
                m_profileErrorCount);
        }
    }

    AppendActivity(Localization::Format(
        "activity.init_complete",
        m_activeStockings.size(),
        m_baselineShoes.size(),
        m_profiles.size(),
        m_overrides.size()));
    logger::info("Runtime data: activeStockings={} shoes={} profiles={} overrides={} configDir={}",
                 m_activeStockings.size(),
                 m_baselineShoes.size(),
                 m_profiles.size(),
                 m_overrides.size(),
                 ConfigDirectory().string());
    {
        std::scoped_lock lock{m_mutex};
        if (m_appliedChannelLedgerDirty && !SaveAppliedChannelLedgerLocked()) {
            logger::error("Could not persist the initial applied-channel ledger");
        }
        m_snapshot.appliedChannelLedgerCount = m_appliedChannelLedger.size();
    }
}

void Manager::LoadSettings()
{
    Settings settings{};
    CSimpleIniA ini;
    ini.SetUnicode();

    const auto path = ConfigPath(kSettingsFile);
    const bool settingsLoaded = ini.LoadFile(path.string().c_str()) >= 0;
    if (settingsLoaded) {
        settings.realTimePreview = ini.GetBoolValue("General", "EnableRealTimePreview", true);
        settings.userOverrides = ini.GetBoolValue("General", "EnableUserOverrides", true);
        settings.builtInData = ini.GetBoolValue("General", "EnableBuiltInData", true);
        settings.debugLogging = ini.GetBoolValue("General", "DebugLogging", true);
        settings.safeUninstallMode = ini.GetBoolValue("General", "SafeUninstallPending", false);
        settings.shapeFitExperiment =
            ini.GetBoolValue(
                "Experimental",
                "EnableFootTargetBindingFit",
                false);
        settings.clippingExperiment =
            ini.GetBoolValue(
                "Experimental",
                "EnableUnknownShoeClipping",
                true);
        settings.clippingSurfaceStrength = ClampClippingStrength(
            static_cast<int>(ini.GetLongValue(
                "Experimental",
                "UnknownShoeClippingSurfaceStrength",
                CosAdaptive::kUnknownShoeClippingSurfaceStrengthDefault)));
        settings.clippingToeStrength = ClampClippingStrength(
            static_cast<int>(ini.GetLongValue(
                "Experimental",
                "UnknownShoeClippingToeStrength",
                CosAdaptive::kUnknownShoeClippingToeStrengthDefault)));
        settings.clippingSurfaceCurveVersion =
            static_cast<std::uint32_t>(std::clamp<long>(
                ini.GetLongValue(
                    "Experimental",
                    "UnknownShoeClippingSurfaceCurveVersion",
                    1),
                1,
                static_cast<long>(
                    CosAdaptive::kUnknownShoeClippingSurfaceCurveVersion)));
        settings.clippingIslandCleanup =
            ini.GetBoolValue("Experimental", "CleanUnknownShoeIslands", false);
        settings.clippingShapeFit =
            ini.GetBoolValue("Experimental", "FitUnknownShoeShape", true);
        settings.clippingShapeFitStrength = ClampShapeFitStrength(
            static_cast<int>(ini.GetLongValue(
                "Experimental",
                "UnknownShoeShapeFitStrength",
                CosAdaptive::kUnknownShoeShapeFitStrengthDefault)));
        if (const char* language = ini.GetValue("General", "Language", "en");
            language != nullptr && language[0] != '\0') {
            settings.language = language;
        }
        if (const char* preferred = ini.GetValue("General", "PreferredProfile", "");
            preferred != nullptr) {
            settings.preferredProfile = preferred;
        }
        if (const char* strategy = ini.GetValue("General", "UnknownShoeStrategy", "manual_required");
            strategy != nullptr) {
            settings.unknownShoeStrategy = ParseUnknownShoeStrategy(strategy);
        }
    } else {
        settings.clippingSurfaceCurveVersion =
            CosAdaptive::kUnknownShoeClippingSurfaceCurveVersion;
        logger::warn("settings.ini missing or unreadable; defaults are active");
    }

    Localization::Initialize(ConfigDirectory() / "localization", settings.language);

    {
        std::scoped_lock lock{m_mutex};
        m_settings = settings;
    }

    if (auto loggerPtr = spdlog::default_logger(); loggerPtr) {
        loggerPtr->set_level(settings.debugLogging ? spdlog::level::debug : spdlog::level::info);
    }
}

void Manager::LoadClippingTuning()
{
    std::unordered_map<std::string, ClippingTuning> loaded;
    std::unordered_map<std::string, ShapeFitTuning> legacyShapeFit;
    const auto path = ConfigPath(kClippingTuningFile);
    std::error_code ec;
    if (fs::exists(path, ec) && !ec) {
        json root;
        if (!ReadJson(path, root) || !root.is_object()) {
            logger::warn("shoe clipping tuning is unreadable; defaults remain active");
        } else {
            const auto fileCurveVersion =
                static_cast<std::uint32_t>(std::clamp(
                    JsonInt(
                        root,
                        "surfaceCurveVersion",
                        1),
                    1,
                    static_cast<int>(
                        CosAdaptive::kUnknownShoeClippingSurfaceCurveVersion)));
            const auto shoes = root.find("shoes");
            if (shoes != root.end() && shoes->is_object()) {
                Settings defaults;
                {
                    std::scoped_lock lock{m_mutex};
                    defaults = m_settings;
                }
                for (auto iter = shoes->begin(); iter != shoes->end(); ++iter) {
                    if (!iter.value().is_object()) {
                        continue;
                    }
                    const auto key = CaseFoldAscii(NormalizeFormKey(iter.key()));
                    if (key.empty()) {
                        continue;
                    }
                    const auto fitShape = JsonBool(
                        iter.value(),
                        "fitShape",
                        defaults.clippingShapeFit);
                    const auto fitStrength = ClampShapeFitStrength(JsonInt(
                        iter.value(),
                        "fitStrength",
                        defaults.clippingShapeFitStrength));
                    const auto surfaceCurveVersion =
                        static_cast<std::uint32_t>(std::clamp(
                            JsonInt(
                                iter.value(),
                                "surfaceCurveVersion",
                                static_cast<int>(fileCurveVersion)),
                            1,
                            static_cast<int>(
                                CosAdaptive::
                                    kUnknownShoeClippingSurfaceCurveVersion)));
                    loaded[key] = ClippingTuning{
                        ClampClippingStrength(JsonInt(
                            iter.value(),
                            "surfaceStrength",
                            defaults.clippingSurfaceStrength)),
                        ClampClippingStrength(JsonInt(
                            iter.value(),
                            "toeStrength",
                            defaults.clippingToeStrength)),
                        JsonBool(
                            iter.value(),
                            "islandCleanup",
                            defaults.clippingIslandCleanup),
                        fitShape,
                        fitStrength,
                        surfaceCurveVersion
                    };
                    legacyShapeFit[key] = ShapeFitTuning{
                        fitShape,
                        fitStrength
                    };
                }
            }
        }
    }

    std::size_t count = 0;
    {
        std::scoped_lock lock{m_mutex};
        m_clippingTuning = std::move(loaded);
        m_shapeFitTuning = std::move(legacyShapeFit);
        count = m_clippingTuning.size();
    }
    logger::info(
        "Per-shoe clipping tuning ready: {} shoe records",
        count);
}

void Manager::LoadShapeFitTuning()
{
    std::unordered_map<std::string, ShapeFitTuning> loaded;
    const auto path = ConfigPath(kShapeFitTuningFile);
    std::error_code ec;
    if (fs::exists(path, ec) && !ec) {
        json root;
        if (!ReadJson(path, root) || !root.is_object()) {
            logger::warn(
                "shape-fit tuning is unreadable; legacy or default values remain active");
        } else if (const auto schemaVersion =
                       JsonInt(root, "schemaVersion", 1);
                   schemaVersion < 1 || schemaVersion > 2) {
            logger::warn(
                "shape-fit tuning schema {} is unsupported; default values remain active",
                schemaVersion);
        } else if (const auto shoes = root.find("shoes");
                   shoes != root.end() && shoes->is_object()) {
            Settings defaults;
            {
                std::scoped_lock lock{m_mutex};
                defaults = m_settings;
            }
            for (auto iter = shoes->begin(); iter != shoes->end(); ++iter) {
                if (!iter.value().is_object()) {
                    continue;
                }
                const auto key =
                    CaseFoldAscii(NormalizeFormKey(iter.key()));
                if (key.empty()) {
                    continue;
                }
                const auto strength = ClampShapeFitStrength(
                    JsonInt(
                        iter.value(),
                        "strength",
                        defaults.clippingShapeFitStrength));
                loaded[key] = ShapeFitTuning{
                    JsonBool(
                        iter.value(),
                        "enabled",
                        defaults.clippingShapeFit) &&
                        strength > 0,
                    strength
                };
            }
        }
    }

    std::size_t count = 0;
    {
        std::scoped_lock lock{m_mutex};
        for (const auto& [key, tuning] : loaded) {
            m_shapeFitTuning[key] = tuning;
        }
        count = loaded.size();
    }
    logger::info(
        "Per-shoe shape-fit tuning ready: {} shoe records",
        count);
}

void Manager::LoadBarefootAngle()
{
    std::unordered_map<std::string, BarefootAngle> loaded;
    const auto path = ConfigPath(kBarefootAngleFile);
    std::error_code ec;
    if (fs::exists(path, ec) && !ec) {
        json root;
        if (!ReadJson(path, root) || !root.is_object()) {
            logger::warn("barefoot stocking angle is unreadable; profile defaults remain active");
        } else {
            const auto stockings = root.find("stockings");
            if (stockings != root.end() && stockings->is_array()) {
                for (const auto& node : *stockings) {
                    if (!node.is_object()) {
                        continue;
                    }
                    BarefootAngle record{
                        JsonString(node, "profileId"),
                        JsonString(node, "stockingKey"),
                        {}
                    };
                    if (record.profileId.empty() || record.stockingKey.empty()) {
                        continue;
                    }
                    if (const auto channels = node.find("channels");
                        channels != node.end() && channels->is_object()) {
                        for (auto iter = channels->begin(); iter != channels->end(); ++iter) {
                            if (!iter.value().is_number()) {
                                continue;
                            }
                            const auto value = iter.value().get<float>();
                            if (std::isfinite(value)) {
                                record.channels[iter.key()] = value;
                            }
                        }
                    }
                    if (!record.channels.empty()) {
                        loaded[BarefootAngleRecordKey(
                            record.profileId,
                            record.stockingKey)] = std::move(record);
                    }
                }
            }
        }
    }
    std::size_t count = 0;
    {
        std::scoped_lock lock{m_mutex};
        m_barefootAngles = std::move(loaded);
        count = m_barefootAngles.size();
    }
    logger::info("Per-stocking barefoot angle ready: {} records", count);
}

void Manager::LoadBaseline()
{
    json root;
    const auto path = ConfigPath(kBaselineFile);
    if (!ReadJson(path, root)) {
        logger::critical("Required baseline file is missing or invalid: '{}'", path.string());
        m_dataValid = false;
        return;
    }

    if (!root.is_object()) {
        logger::critical("baseline.json root is not an object");
        m_dataValid = false;
        return;
    }

    const auto schemaVersion = JsonInt(root, "schemaVersion", 0);
    if (schemaVersion != 1) {
        logger::critical("Unsupported baseline schemaVersion {} in '{}'", schemaVersion, path.string());
        m_dataValid = false;
        return;
    }

    float defaultNoheel = 1.0F;
    if (const auto defaultsIter = root.find("defaults");
        defaultsIter != root.end() && defaultsIter->is_object()) {
        const auto parsedDefault = JsonFloat(*defaultsIter, "noheel", defaultNoheel);
        if (std::isfinite(parsedDefault)) {
            defaultNoheel = parsedDefault;
        } else {
            logger::warn("baseline defaults.noheel is not finite; using 1.000");
        }
    } else {
        logger::warn("baseline defaults.noheel is missing; using 1.000 for barefoot adaptation");
    }

    std::unordered_map<std::string, std::string> shoeAssets;
    if (const auto assetsIter = root.find("shoeAssets"); assetsIter != root.end() && assetsIter->is_array()) {
        for (const auto& asset : *assetsIter) {
            if (!asset.is_object()) {
                continue;
            }
            const auto assetKey = JsonString(asset, "assetKey");
            const auto nif = JsonString(asset, "nif");
            if (!assetKey.empty() && !nif.empty()) {
                shoeAssets.emplace(CaseFoldAscii(assetKey), nif);
            }
        }
    }

    std::unordered_map<std::string, std::string> stockings;
    if (const auto stockingsIter = root.find("stockings"); stockingsIter != root.end() && stockingsIter->is_array()) {
        for (const auto& stocking : *stockingsIter) {
            if (!stocking.is_object() || !JsonBool(stocking, "enabled", false)) {
                continue;
            }
            const auto key = JsonString(stocking, "key");
            if (!key.empty()) {
                stockings.emplace(NormalizeFormKey(key), key);
            }
        }
    }

    std::unordered_map<std::string, ShoeRecord> shoes;
    if (const auto shoesIter = root.find("shoes"); shoesIter != root.end() && shoesIter->is_array()) {
        for (const auto& shoe : *shoesIter) {
            if (!shoe.is_object()) {
                continue;
            }

            ShoeRecord record;
            record.key = JsonString(shoe, "key");
            record.plugin = JsonString(shoe, "plugin");
            record.localFormId = JsonString(shoe, "localFormId");
            record.editorId = JsonString(shoe, "editorId");
            record.name = JsonString(shoe, "name");
            record.category = JsonString(shoe, "category");
            record.noheel = JsonFloat(shoe, "noheel", 1.0F);
            record.heelElevation = record.category == "high_heel" ? 1.0F : 0.0F;
            record.confidence = 1.0F;
            record.source = "baseline-formkey";
            if (record.key.empty() || record.plugin.empty() || record.localFormId.empty()) {
                logger::warn("Skipping malformed baseline shoe record");
                continue;
            }
            record.normalizedKey = NormalizeFormKey(record.key);

            const auto assetKey = CaseFoldAscii(JsonString(shoe, "assetKey"));
            if (const auto assetIter = shoeAssets.find(assetKey); assetIter != shoeAssets.end()) {
                record.baselineModel = assetIter->second;
            }
            shoes.emplace(record.normalizedKey, std::move(record));
        }
    }

    if (stockings.empty() || shoes.empty()) {
        logger::critical("baseline.json did not contain active stockings and shoes");
        m_dataValid = false;
        return;
    }

    m_activeStockings = std::move(stockings);
    m_baselineShoes = std::move(shoes);
    m_defaultNoheel = defaultNoheel;
    m_dataValid = true;
    logger::info("Baseline ready: schema={} activeStockings={} shoes={} barefootNoHeel={:.3f}",
                 schemaVersion,
                 m_activeStockings.size(),
                 m_baselineShoes.size(),
                 m_defaultNoheel);
}

void Manager::LoadLegacyCosProfile()
{
    if (!m_dataValid) {
        return;
    }

    StockingProfile profile;
    profile.id = std::string{kLegacyCosProfileId};
    profile.name = "Cos × Caenarvon 精确适配（v1 baseline）";
    profile.enabled = true;
    profile.builtIn = true;
    profile.priority = 100;
    profile.slots.emplace_back("kCalves");
    profile.stockingKeys.reserve(m_activeStockings.size());
    for (const auto& [_, key] : m_activeStockings) {
        profile.stockingKeys.emplace_back(key);
    }

    MorphChannel channel;
    channel.name = std::string{kNoHeelMorph};
    channel.min = -3.0F;
    channel.max = 2.0F;
    channel.points.push_back(MorphPoint{0.0F, m_defaultNoheel});
    channel.points.push_back(MorphPoint{1.0F, 0.0F});
    profile.channels.emplace_back(std::move(channel));

    profile.shoeRules.reserve(m_baselineShoes.size());
    for (const auto& [_, shoe] : m_baselineShoes) {
        ProfileShoeRule rule;
        rule.key = shoe.key;
        rule.normalizedKey = shoe.normalizedKey;
        rule.category = shoe.category;
        rule.heelElevation = shoe.heelElevation;
        rule.confidence = 1.0F;
        rule.source = "formkey";
        profile.shoeRules.emplace_back(std::move(rule));
    }

    m_profiles[CaseFoldAscii(profile.id)] = std::move(profile);
    logger::info("Legacy baseline converted to in-memory profile '{}'", kLegacyCosProfileId);
}

auto Manager::LoadProfileFile(const fs::path& a_path, StockingProfile& a_out) const -> bool
{
    json root;
    if (!ReadJson(a_path, root) || !root.is_object()) {
        logger::error("Profile is not a readable JSON object: '{}'", a_path.string());
        return false;
    }
    if (JsonInt(root, "schemaVersion", 0) != 2) {
        logger::error("Profile schemaVersion must be 2: '{}'", a_path.string());
        return false;
    }
    if (JsonString(root, "kind", "stockingProfile") != "stockingProfile") {
        logger::error("Unsupported profile kind in '{}'", a_path.string());
        return false;
    }

    StockingProfile profile;
    profile.id = JsonString(root, "id");
    profile.name = JsonString(root, "name", profile.id);
    profile.enabled = JsonBool(root, "enabled", true);
    profile.builtIn = JsonBool(root, "builtIn", false);
    profile.priority = JsonInt(root, "priority", 0);
    profile.sourcePath = a_path.string();
    if (profile.id.empty()) {
        logger::error("Profile id is empty: '{}'", a_path.string());
        return false;
    }

    if (const auto selector = root.find("selector"); selector != root.end() && selector->is_object()) {
        profile.matchAll = JsonBool(*selector, "matchAll", false);
        const auto readStrings = [&](std::string_view a_key, std::vector<std::string>& a_target) {
            if (const auto iter = selector->find(a_key); iter != selector->end() && iter->is_array()) {
                for (const auto& item : *iter) {
                    if (item.is_string() && !item.get_ref<const std::string&>().empty()) {
                        a_target.emplace_back(item.get<std::string>());
                    }
                }
            }
        };
        readStrings("stockingKeys", profile.stockingKeys);
        readStrings("stockingEditorIds", profile.stockingEditorIds);
        readStrings("stockingAssetKeys", profile.stockingAssetKeys);
        readStrings("slots", profile.slots);
    }
    if (profile.slots.empty()) {
        profile.slots.emplace_back("kCalves");
    }

    const auto channelsIter = root.find("channels");
    if (channelsIter == root.end() || !channelsIter->is_array() || channelsIter->empty()) {
        logger::error("Profile has no morph channels: '{}'", a_path.string());
        return false;
    }
    std::unordered_set<std::string> seenChannelNames;
    for (const auto& channelNode : *channelsIter) {
        if (!channelNode.is_object()) {
            logger::error("Profile has a non-object channel: '{}'", a_path.string());
            return false;
        }

        MorphChannel channel;
        channel.name = JsonString(channelNode, "name");
        channel.min = JsonFloat(channelNode, "min", -3.0F);
        channel.max = JsonFloat(channelNode, "max", 2.0F);
        if (channel.name.empty() || !std::isfinite(channel.min) || !std::isfinite(channel.max) ||
            channel.min >= channel.max) {
            logger::error("Invalid morph channel in '{}'", a_path.string());
            return false;
        }
        if (!seenChannelNames.insert(CaseFoldAscii(channel.name)).second) {
            logger::error("Duplicate morph channel '{}' in '{}'", channel.name, a_path.string());
            return false;
        }

        if (const auto pointsIter = channelNode.find("points");
            pointsIter != channelNode.end() && pointsIter->is_array()) {
            for (const auto& pointNode : *pointsIter) {
                if (!pointNode.is_object()) {
                    continue;
                }
                const auto elevation = JsonFloat(pointNode, "heelElevation", JsonFloat(pointNode, "x", NAN));
                const auto value = JsonFloat(pointNode, "value", JsonFloat(pointNode, "y", NAN));
                if (std::isfinite(elevation) && std::isfinite(value)) {
                    channel.points.push_back(MorphPoint{elevation, value});
                }
            }
        } else if (const auto statesIter = channelNode.find("states");
                   statesIter != channelNode.end() && statesIter->is_object()) {
            static constexpr std::array kStateOrder{
                std::pair{"barefoot"sv, 0.0F},
                std::pair{"flat"sv, 0.0F},
                std::pair{"low"sv, 0.25F},
                std::pair{"mid"sv, 0.5F},
                std::pair{"high"sv, 1.0F},
            };
            for (const auto& [name, elevation] : kStateOrder) {
                if (const auto iter = statesIter->find(name); iter != statesIter->end() && iter->is_number()) {
                    const auto value = JsonSupport::FloatOr(*statesIter, name, NAN);
                    if (std::isfinite(value)) {
                        channel.points.push_back(MorphPoint{elevation, value});
                    }
                }
            }
        }

        if (channel.points.empty()) {
            logger::error("Morph channel '{}' has no finite points in '{}'", channel.name, a_path.string());
            return false;
        }
        std::ranges::stable_sort(channel.points, {}, &MorphPoint::heelElevation);
        profile.channels.emplace_back(std::move(channel));
    }

    if (const auto shoeRules = root.find("shoeRules"); shoeRules != root.end() && shoeRules->is_array()) {
        for (const auto& ruleNode : *shoeRules) {
            if (!ruleNode.is_object()) {
                continue;
            }
            ProfileShoeRule rule;
            rule.key = JsonString(ruleNode, "key");
            rule.normalizedKey = NormalizeFormKey(rule.key);
            rule.category = JsonString(ruleNode, "category", "custom");
            rule.heelElevation = std::clamp(JsonFloat(ruleNode, "heelElevation", 0.0F), -1.0F, 2.0F);
            rule.confidence = std::clamp(JsonFloat(ruleNode, "confidence", 1.0F), 0.0F, 1.0F);
            rule.source = JsonString(ruleNode, "source", "formkey");
            if (const auto modelsIter = ruleNode.find("assetModels");
                modelsIter != ruleNode.end() && modelsIter->is_array()) {
                for (const auto& model : *modelsIter) {
                    if (model.is_string()) {
                        rule.assetModels.push_back(CaseFoldAscii(model.get<std::string>()));
                    }
                }
            }
            if (!rule.key.empty() || !rule.assetModels.empty()) {
                profile.shoeRules.emplace_back(std::move(rule));
            }
        }
    }

    if (const auto keywordRules = root.find("keywordRules");
        keywordRules != root.end() && keywordRules->is_array()) {
        for (const auto& ruleNode : *keywordRules) {
            if (!ruleNode.is_object()) {
                continue;
            }
            ProfileKeywordRule rule;
            rule.contains = JsonString(ruleNode, "contains");
            rule.category = JsonString(ruleNode, "category", "keyword");
            rule.heelElevation = std::clamp(JsonFloat(ruleNode, "heelElevation", 0.0F), -1.0F, 2.0F);
            rule.confidence = std::clamp(JsonFloat(ruleNode, "confidence", 0.5F), 0.0F, 1.0F);
            if (!rule.contains.empty()) {
                profile.keywordRules.emplace_back(std::move(rule));
            }
        }
    }

    a_out = std::move(profile);
    return true;
}

void Manager::LoadProfiles()
{
    m_profiles.clear();
    m_profileErrorCount = 0;
    LoadLegacyCosProfile();

    const auto directory = ConfigDirectory() / kProfilesDirectory;
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (ec) {
        logger::warn("Could not create profile directory '{}': {}", directory.string(), ec.message());
        return;
    }

    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator{directory, fs::directory_options::skip_permission_denied, ec}) {
        if (!ec && entry.is_regular_file(ec) && CaseFoldAscii(entry.path().extension().string()) == ".json") {
            files.emplace_back(entry.path());
        }
    }
    std::ranges::sort(files);
    for (const auto& path : files) {
        try {
            StockingProfile profile;
            if (!LoadProfileFile(path, profile)) {
                ++m_profileErrorCount;
                continue;
            }
            ApplyProfileVerification(profile);
            const auto key = CaseFoldAscii(profile.id);
            if (m_profiles.contains(key)) {
                logger::warn("Profile '{}' replaces an earlier profile with the same id", profile.id);
            }
            m_profiles[key] = std::move(profile);
        } catch (const std::exception& e) {
            ++m_profileErrorCount;
            logger::error("Profile load failed for '{}': {}", path.string(), e.what());
        }
    }
    logger::info("Profiles ready: {} loaded, {} invalid", m_profiles.size(), m_profileErrorCount);
}

void Manager::RecoverCorruptOverridesLocked(std::string_view a_reason)
{
    const auto path = ConfigPath(kOverridesFile);
    const auto backupPath = fs::path{path.string() + ".bak"};
    std::error_code ec;

    if (!fs::exists(path, ec) || ec) {
        return;
    }

    auto stamp = NowUtc();
    std::erase(stamp, ':');
    const auto corruptPath = fs::path{path.string() + ".corrupt-" + stamp};
    fs::copy_file(path, corruptPath, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        logger::warn("Could not preserve corrupt overrides copy: {}", ec.message());
    }

    if (fs::exists(backupPath, ec) && !ec) {
        if (::CopyFileW(backupPath.c_str(), path.c_str(), FALSE)) {
            logger::warn("overrides.json was invalid ({}); restored from .bak", a_reason);
        } else {
            logger::error("overrides.json was invalid ({}), and .bak restore failed (Win32={})",
                          a_reason,
                          ::GetLastError());
        }
    } else {
        logger::error("overrides.json was invalid ({}), and no .bak was available", a_reason);
    }
}

void Manager::LoadOverrides()
{
    m_overrides.clear();
    m_legacyOverrides.clear();
    m_quarantinedOverrides.clear();
    const auto path = ConfigPath(kOverridesFile);
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        logger::info("overrides.json does not exist yet; starting with an empty override set");
        return;
    }

    json root;
    if (!ReadJson(path, root)) {
        {
            std::scoped_lock lock{m_mutex};
            RecoverCorruptOverridesLocked("JSON parse failure");
        }
        if (!ReadJson(path, root)) {
            return;
        }
    }

    if (!root.is_object()) {
        {
            std::scoped_lock lock{m_mutex};
            RecoverCorruptOverridesLocked("root is not an object");
        }
        if (!ReadJson(path, root) || !root.is_object()) {
            return;
        }
    }

    const auto schemaVersion = JsonInt(root, "schemaVersion", 0);
    if (schemaVersion != 1 && schemaVersion != 2) {
        {
            std::scoped_lock lock{m_mutex};
            RecoverCorruptOverridesLocked("unsupported schemaVersion");
        }
        if (!ReadJson(path, root)) {
            return;
        }
        const auto recoveredVersion = JsonInt(root, "schemaVersion", 0);
        if (recoveredVersion != 1 && recoveredVersion != 2) {
            return;
        }
    }

    const auto recoveredVersion = JsonInt(root, "schemaVersion", 0);
    if (recoveredVersion == 1) {
        const auto legacyBackup = fs::path{path.string() + ".v1.json"};
        if (!fs::exists(legacyBackup, ec)) {
            fs::copy_file(path, legacyBackup, fs::copy_options::none, ec);
            if (ec) {
                logger::warn("Could not preserve v1 overrides at '{}': {}", legacyBackup.string(), ec.message());
                ec.clear();
            } else {
                logger::info("Preserved v1 overrides at '{}'", legacyBackup.string());
            }
        }
    }

    const auto shoesIter = root.find("shoes");
    if (shoesIter == root.end() || !shoesIter->is_array()) {
        {
            std::scoped_lock lock{m_mutex};
            RecoverCorruptOverridesLocked("missing shoes array");
        }
        if (!ReadJson(path, root)) {
            return;
        }
    }

    const auto recoveredShoes = root.find("shoes");
    if (recoveredShoes == root.end() || !recoveredShoes->is_array()) {
        return;
    }

    for (const auto& shoe : *recoveredShoes) {
        if (!shoe.is_object()) {
            continue;
        }

        ShoeOverride record;
        record.key = JsonString(shoe, "key");
        record.plugin = JsonString(shoe, "plugin");
        record.localFormId = JsonString(shoe, "localFormId");
        record.editorId = JsonString(shoe, "editorId");
        record.name = JsonString(shoe, "name");
        record.mode = JsonString(shoe, "mode", "manual_override");
        record.profileId = JsonString(shoe, "profileId");
        record.legacy = JsonBool(shoe, "legacy", false);
        record.legacyReason = JsonString(shoe, "legacyReason");
        record.updatedAt = JsonString(shoe, "updatedAt");
        record.noheel = JsonFloat(shoe, "noheel", 0.0F);
        if (!std::isfinite(record.noheel)) {
            record.noheel = 0.0F;
        }
        record.enabled = JsonBool(shoe, "enabled", true);

        if (record.key.empty() || record.plugin.empty() || record.localFormId.empty()) {
            json quarantined = shoe;
            quarantined["legacy"] = true;
            quarantined["legacyReason"] = "malformed-override-entry";
            logger::warn(
                "Preserving malformed override entry as legacy/quarantined data "
                "without applying it");
            m_quarantinedOverrides.emplace_back(std::move(quarantined));
            continue;
        }

        if (const auto modelsIter = shoe.find("armaModels"); modelsIter != shoe.end() && modelsIter->is_array()) {
            for (const auto& model : *modelsIter) {
                if (model.is_string()) {
                    record.armaModels.emplace_back(model.get<std::string>());
                }
            }
        }
        if (const auto channelsIter = shoe.find("channels");
            channelsIter != shoe.end() && channelsIter->is_object()) {
            for (auto iter = channelsIter->begin(); iter != channelsIter->end(); ++iter) {
                if (iter.value().is_number()) {
                    const auto value =
                        JsonSupport::FloatOr(*channelsIter, iter.key(), 0.0F);
                    if (std::isfinite(value)) {
                        record.channels[iter.key()] = value;
                    }
                }
            }
        }
        if (const auto elevationIter = shoe.find("heelElevation");
            elevationIter != shoe.end() && elevationIter->is_number()) {
            const auto value = JsonSupport::FloatOr(shoe, "heelElevation", 0.0F);
            if (std::isfinite(value)) {
                record.heelElevation = value;
            }
        }
        if (record.channels.empty()) {
            record.channels[std::string{kNoHeelMorph}] = record.noheel;
        } else if (const auto noheelIter = record.channels.find(std::string{kNoHeelMorph});
                   noheelIter != record.channels.end()) {
            record.noheel = noheelIter->second;
        }

        record.normalizedKey = NormalizeFormKey(record.key);
        if (!OverrideScope::IsValidProfileId(record.profileId)) {
            record.legacy = true;
            if (record.legacyReason.empty()) {
                record.legacyReason = "missing-or-invalid-profile-id";
            }
        }
        if (record.legacy) {
            if (record.legacyReason.empty()) {
                record.legacyReason = "explicit-legacy-record";
            }
            logger::warn(
                "Preserving legacy override for shoe '{}' without applying it: {}",
                record.key,
                record.legacyReason);
            m_legacyOverrides.emplace_back(std::move(record));
            continue;
        }

        auto scopedKey = OverrideScope::MakeScopedKey(record.profileId, record.normalizedKey);
        if (!scopedKey.has_value()) {
            record.legacy = true;
            record.legacyReason = "invalid-override-scope";
            m_legacyOverrides.emplace_back(std::move(record));
            continue;
        }
        if (m_overrides.contains(*scopedKey)) {
            logger::warn(
                "Duplicate override scope profile='{}' shoe='{}'; preserving the later "
                "record as legacy instead of applying it",
                record.profileId,
                record.key);
            record.legacy = true;
            record.legacyReason = "duplicate-profile-shoe-scope";
            m_legacyOverrides.emplace_back(std::move(record));
            continue;
        }
        m_overrides.emplace(std::move(*scopedKey), std::move(record));
    }

    logger::info(
        "Loaded {} scoped player shoe override(s) and preserved {} legacy record(s) "
        "and {} quarantined record(s) from schema v{}",
        m_overrides.size(),
        m_legacyOverrides.size(),
        m_quarantinedOverrides.size(),
        recoveredVersion);
}

void Manager::LoadAppliedChannelLedger()
{
    m_appliedChannelLedger.clear();
    m_appliedChannelLedgerDirty = false;
    m_appliedChannelLedgerRestoredFromBackup = false;

    const auto path = ConfigPath(kStateFile);
    const auto backupPath = fs::path{path.string() + ".bak"};
    auto file = JsonSupport::LoadFileWithBackup(path, backupPath);
    bool loaded = file.status != JsonSupport::FileLoadResult::Status::kFailed;
    fs::path loadedPath = path;
    if (file.status == JsonSupport::FileLoadResult::Status::kBackupLoaded) {
        loadedPath = backupPath;
        m_appliedChannelLedgerDirty = true;
        m_appliedChannelLedgerRestoredFromBackup = true;
        logger::warn(
            "state.json was invalid or missing; restored channel history from '{}' "
            "(primary error: {})",
            backupPath.string(),
            file.primaryError);
    } else if (file.status == JsonSupport::FileLoadResult::Status::kFailed) {
        logger::error(
            "state.json and its .bak are both unavailable or invalid; "
            "primary='{}' backup='{}'",
            file.primaryError,
            file.backupError);
    }

    json root = loaded ? std::move(file.value) : json{};
    const auto hasValidStateShape = [](const json& a_root) {
        if (!a_root.is_object() || JsonInt(a_root, "schemaVersion", 0) != 1) {
            return false;
        }
        const auto channels = a_root.find("channels");
        return channels != a_root.end() && channels->is_array();
    };
    if (loaded && !hasValidStateShape(root)) {
        logger::error("state.json has an unsupported or malformed schema in '{}'",
                      loadedPath.string());
        json backupRoot;
        if (ReadJson(backupPath, backupRoot) && hasValidStateShape(backupRoot)) {
            root = std::move(backupRoot);
            loadedPath = backupPath;
            m_appliedChannelLedgerDirty = true;
            m_appliedChannelLedgerRestoredFromBackup = true;
            logger::warn(
                "state.json schema was invalid; restored valid channel history from '{}'",
                backupPath.string());
        } else {
            loaded = false;
            logger::error(
                "state.json and its .bak are both invalid or unsupported; "
                "no history was applied");
        }
    }

    if (loaded) {
        const auto channelsIter = root.find("channels");
        for (const auto& item : *channelsIter) {
            if (!item.is_object()) {
                continue;
            }
            const auto name = JsonString(item, "name");
            if (name.empty()) {
                continue;
            }

            const auto now = NowUtc();
            AppliedChannelLedgerEntry entry;
            entry.name = name;
            entry.firstUsedAt = JsonString(item, "firstUsedAt", now);
            entry.lastUsedAt = JsonString(item, "lastUsedAt", entry.firstUsedAt);
            m_appliedChannelLedger[CaseFoldAscii(name)] = std::move(entry);
        }
    }

    const auto now = NowUtc();
    const auto noheelKey = CaseFoldAscii(kNoHeelMorph);
    if (!m_appliedChannelLedger.contains(noheelKey)) {
        m_appliedChannelLedger.emplace(
            noheelKey,
            AppliedChannelLedgerEntry{
                std::string{kNoHeelMorph},
                now,
                now,
            });
        m_appliedChannelLedgerDirty = true;
    }

    if (!loaded) {
        logger::warn(
            "Applied-channel ledger is unavailable; seeded the known legacy NoHeel channel and "
            "will persist it before morph writes");
    }
    logger::info("Applied-channel ledger ready: {} historical channel(s), source='{}'",
                 m_appliedChannelLedger.size(),
                 loaded ? loadedPath.string() : "seeded");
}

void Manager::LoadAssetMorphIndex()
{
    m_shoeMorphAssetCounts.clear();
    const auto path = ConfigPath(kAssetMorphIndexFile);
    json root;
    if (!ReadJson(path, root) || !root.is_object()) {
        logger::warn(
            "Shoe morph index is missing or invalid: '{}'; menu collision warnings are disabled",
            path.string());
        return;
    }
    const auto byMorphIter = root.find("byMorph");
    if (byMorphIter == root.end() || !byMorphIter->is_object()) {
        logger::warn("Shoe morph index has no byMorph object: '{}'", path.string());
        return;
    }
    for (auto iter = byMorphIter->begin(); iter != byMorphIter->end(); ++iter) {
        if (iter.value().is_array() && !iter.value().empty()) {
            m_shoeMorphAssetCounts[CaseFoldAscii(iter.key())] = iter.value().size();
        }
    }
    const auto countsIter = root.find("counts");
    const auto uniqueAssets =
        countsIter != root.end() && countsIter->is_object()
            ? JsonInt(*countsIter, "uniqueAssets", 0)
            : 0;
    logger::info("Shoe morph index ready: {} morph name(s), {} asset(s)",
                 m_shoeMorphAssetCounts.size(),
                 uniqueAssets);
}

void Manager::LoadProfileVerification()
{
    m_profileVerifications.clear();
    const auto path = ConfigPath(kProfileVerificationFile);
    json root;
    if (!ReadJson(path, root) || !root.is_object()) {
        logger::warn(
            "Profile verification index is missing or invalid: '{}'; "
            "profiles will remain diagnostic-only",
            path.string());
        return;
    }
    if (JsonInt(root, "schemaVersion", 0) != 1 ||
        JsonString(root, "kind") != "profileVerificationIndex") {
        logger::warn("Profile verification index has an unsupported schema or kind: '{}'",
                     path.string());
        return;
    }

    const auto profiles = root.find("profiles");
    if (profiles == root.end() || !profiles->is_array()) {
        logger::warn("Profile verification index has no profiles array: '{}'", path.string());
        return;
    }
    for (const auto& node : *profiles) {
        if (!node.is_object()) {
            continue;
        }
        const auto id = JsonString(node, "id");
        const auto status = JsonString(node, "status");
        const auto hash = JsonString(node, "profileSha256");
        if (id.empty() || status.empty() || hash.empty()) {
            continue;
        }
        ProfileVerificationEntry entry;
        entry.status = status;
        entry.profileSha256 = hash;
        if (const auto reasons = node.find("reasons");
            reasons != node.end() && reasons->is_array()) {
            for (const auto& reason : *reasons) {
                if (reason.is_string() && !reason.get_ref<const std::string&>().empty()) {
                    entry.reasons.emplace_back(reason.get<std::string>());
                }
            }
        }
        m_profileVerifications[CaseFoldAscii(id)] = std::move(entry);
    }
    logger::info("Profile verification index ready: {} profile(s)", m_profileVerifications.size());
}

void Manager::ApplyProfileVerification(StockingProfile& a_profile) const
{
    const auto iter = m_profileVerifications.find(CaseFoldAscii(a_profile.id));
    if (iter == m_profileVerifications.end()) {
        a_profile.verificationStatus = "unverified";
        a_profile.verificationReasons.emplace_back(
            Localization::Tr("verification.reason.no_asset_validation"));
        return;
    }

    const auto actualHash = Sha256File(a_profile.sourcePath);
    if (!actualHash.has_value() || CaseFoldAscii(*actualHash) != CaseFoldAscii(iter->second.profileSha256)) {
        a_profile.verificationStatus = "unverified";
        a_profile.verificationReasons.emplace_back(
            Localization::Tr("verification.reason.hash_mismatch"));
        return;
    }

    a_profile.profileSha256 = *actualHash;
    a_profile.verificationStatus = iter->second.status;
    a_profile.verificationReasons = iter->second.reasons;
    if (a_profile.verificationStatus != "verified" &&
        a_profile.verificationReasons.empty()) {
        a_profile.verificationReasons.emplace_back(
            Localization::Format(
                "verification.reason.status",
                a_profile.verificationStatus));
    }
}

auto Manager::SaveOverridesLocked() -> bool
{
    json root;
    root["schemaVersion"] = 2;
    root["shoes"] = json::array();

    std::vector<const ShoeOverride*> records;
    records.reserve(m_overrides.size());
    for (const auto& [_, record] : m_overrides) {
        records.push_back(&record);
    }
    std::ranges::sort(records, [](const auto* a_lhs, const auto* a_rhs) {
        const auto leftProfile = CaseFoldAscii(a_lhs->profileId);
        const auto rightProfile = CaseFoldAscii(a_rhs->profileId);
        return leftProfile == rightProfile
                   ? a_lhs->normalizedKey < a_rhs->normalizedKey
                   : leftProfile < rightProfile;
    });

    const auto appendRecord = [&root](const ShoeOverride& a_record, bool a_forceLegacy) {
        json item;
        item["key"] = a_record.key;
        item["plugin"] = a_record.plugin;
        item["localFormId"] = a_record.localFormId;
        item["editorId"] = a_record.editorId;
        item["name"] = a_record.name;
        item["mode"] = a_record.mode;
        if (!a_record.profileId.empty()) {
            item["profileId"] = a_record.profileId;
        }
        item["noheel"] = a_record.noheel;
        item["channels"] = a_record.channels;
        if (a_record.heelElevation.has_value()) {
            item["heelElevation"] = *a_record.heelElevation;
        }
        item["armaModels"] = a_record.armaModels;
        item["enabled"] = a_record.enabled;
        item["updatedAt"] = a_record.updatedAt;
        const bool legacy = a_forceLegacy || a_record.legacy;
        if (legacy) {
            item["legacy"] = true;
            item["legacyReason"] = a_record.legacyReason.empty()
                                       ? "unscoped-legacy-record"
                                       : a_record.legacyReason;
        }
        root["shoes"].push_back(std::move(item));
    };

    for (const auto* record : records) {
        appendRecord(*record, false);
    }

    auto legacyRecords = m_legacyOverrides;
    std::ranges::sort(legacyRecords, [](const auto& a_lhs, const auto& a_rhs) {
        if (a_lhs.normalizedKey != a_rhs.normalizedKey) {
            return a_lhs.normalizedKey < a_rhs.normalizedKey;
        }
        return a_lhs.updatedAt < a_rhs.updatedAt;
    });
    for (const auto& record : legacyRecords) {
        appendRecord(record, true);
    }
    for (const auto& record : m_quarantinedOverrides) {
        json item = record;
        item["legacy"] = true;
        item["legacyReason"] =
            JsonString(item, "legacyReason", "malformed-or-unscoped-override-entry");
        root["shoes"].push_back(std::move(item));
    }

    return WriteTextAtomic(
        ConfigPath(kOverridesFile),
        root.dump(2, ' ', false, json::error_handler_t::replace) + "\n",
        true);
}

auto Manager::SaveAppliedChannelLedgerLocked() -> bool
{
    json root;
    root["schemaVersion"] = 1;
    root["channels"] = json::array();

    std::vector<const AppliedChannelLedgerEntry*> entries;
    entries.reserve(m_appliedChannelLedger.size());
    for (const auto& [_, entry] : m_appliedChannelLedger) {
        entries.push_back(&entry);
    }
    std::ranges::sort(entries, [](const auto* a_lhs, const auto* a_rhs) {
        return CaseFoldAscii(a_lhs->name) < CaseFoldAscii(a_rhs->name);
    });

    for (const auto* entry : entries) {
        json item;
        item["name"] = entry->name;
        item["firstUsedAt"] = entry->firstUsedAt;
        item["lastUsedAt"] = entry->lastUsedAt;
        root["channels"].push_back(std::move(item));
    }

    const bool makeBackup = !m_appliedChannelLedgerRestoredFromBackup;
    const auto saved = WriteTextAtomic(
        ConfigPath(kStateFile),
        root.dump(2, ' ', false, json::error_handler_t::replace) + "\n",
        makeBackup);
    if (saved) {
        m_appliedChannelLedgerDirty = false;
        m_appliedChannelLedgerRestoredFromBackup = false;
    }
    return saved;
}

auto Manager::RecordAppliedChannelsLocked(const std::unordered_set<std::string>& a_names) -> bool
{
    const auto now = NowUtc();
    bool changed = false;
    for (const auto& name : a_names) {
        if (name.empty()) {
            continue;
        }

        const auto key = CaseFoldAscii(name);
        const auto iter = m_appliedChannelLedger.find(key);
        if (iter == m_appliedChannelLedger.end()) {
            m_appliedChannelLedger.emplace(
                key,
                AppliedChannelLedgerEntry{name, now, now});
            changed = true;
        } else {
            iter->second.lastUsedAt = now;
            changed = true;
        }
    }

    if (!changed) {
        return true;
    }
    m_appliedChannelLedgerDirty = true;
    return SaveAppliedChannelLedgerLocked();
}

auto Manager::SaveSettingsLocked() -> bool
{
    CSimpleIniA ini;
    ini.SetUnicode();
    ini.SetBoolValue("General", "EnableRealTimePreview", m_settings.realTimePreview);
    ini.SetBoolValue("General", "EnableUserOverrides", m_settings.userOverrides);
    ini.SetBoolValue("General", "EnableBuiltInData", m_settings.builtInData);
    ini.SetBoolValue("General", "DebugLogging", m_settings.debugLogging);
    ini.SetBoolValue("General", "SafeUninstallPending", m_settings.safeUninstallMode);
    ini.SetBoolValue(
        "Experimental",
        "EnableUnknownShoeClipping",
        m_settings.clippingExperiment);
    ini.SetBoolValue(
        "Experimental",
        "EnableFootTargetBindingFit",
        m_settings.shapeFitExperiment);
    ini.SetBoolValue(
        "Experimental",
        "EnableUnknownShoeShapeFit",
        m_settings.shapeFitExperiment);
    ini.SetLongValue(
        "Experimental",
        "UnknownShoeClippingSurfaceStrength",
        m_settings.clippingSurfaceStrength);
    ini.SetLongValue(
        "Experimental",
        "UnknownShoeClippingToeStrength",
        m_settings.clippingToeStrength);
    ini.SetLongValue(
        "Experimental",
        "UnknownShoeClippingSurfaceCurveVersion",
        m_settings.clippingSurfaceCurveVersion);
    ini.SetBoolValue(
        "Experimental",
        "CleanUnknownShoeIslands",
        m_settings.clippingIslandCleanup);
    ini.SetBoolValue(
        "Experimental",
        "FitUnknownShoeShape",
        m_settings.clippingShapeFit);
    ini.SetLongValue(
        "Experimental",
        "UnknownShoeShapeFitStrength",
        m_settings.clippingShapeFitStrength);
    ini.SetValue("General", "Language", m_settings.language.c_str());
    ini.SetValue("General", "PreferredProfile", m_settings.preferredProfile.c_str());
    ini.SetValue("General", "UnknownShoeStrategy",
                 std::string{UnknownShoeStrategyName(m_settings.unknownShoeStrategy)}.c_str());

    std::string output;
    ini.Save(output);
    return WriteTextAtomic(ConfigPath(kSettingsFile), output, true);
}

auto Manager::SaveClippingTuningLocked() -> bool
{
    json shoes = json::object();
    for (const auto& [key, tuning] : m_clippingTuning) {
        const auto shapeFit = m_shapeFitTuning.find(key);
        const auto fitShape =
            shapeFit != m_shapeFitTuning.end() ?
            shapeFit->second.enabled :
            tuning.fitShape;
        const auto fitStrength =
            shapeFit != m_shapeFitTuning.end() ?
            shapeFit->second.strength :
            tuning.fitStrength;
        shoes[key] = {
            { "surfaceStrength", tuning.surfaceStrength },
            { "toeStrength", tuning.toeStrength },
            { "islandCleanup", tuning.islandCleanup },
            { "surfaceCurveVersion", tuning.surfaceCurveVersion },
            // Kept as compatibility data. The authoritative separate record
            // lives in shape-fit-tuning.json and overrides these values.
            { "fitShape", fitShape },
            { "fitStrength", fitStrength }
        };
    }
    const json root{
        { "schemaVersion", 2 },
        { "surfaceCurveVersion", CosAdaptive::kUnknownShoeClippingSurfaceCurveVersion },
        { "shoes", std::move(shoes) }
    };
    std::string output = root.dump(2);
    output += '\n';
    return WriteTextAtomic(ConfigPath(kClippingTuningFile), output, true);
}

auto Manager::SaveShapeFitTuningLocked() -> bool
{
    json shoes = json::object();
    for (const auto& [key, tuning] : m_shapeFitTuning) {
        shoes[key] = {
            { "enabled", tuning.enabled },
            { "strength", tuning.strength }
        };
    }
    const json root{
        { "schemaVersion", 2 },
        { "algorithm", "exact_reference_shape_transfer_v2" },
        { "shoes", std::move(shoes) }
    };
    std::string output = root.dump(2);
    output += '\n';
    return WriteTextAtomic(ConfigPath(kShapeFitTuningFile), output, true);
}

auto Manager::SaveBarefootAngleLocked() -> bool
{
    json stockings = json::array();
    for (const auto& [_, record] : m_barefootAngles) {
        json channels = json::object();
        for (const auto& [name, value] : record.channels) {
            channels[name] = value;
        }
        stockings.push_back({
            { "profileId", record.profileId },
            { "stockingKey", record.stockingKey },
            { "channels", std::move(channels) }
        });
    }
    const json root{
        { "schemaVersion", 1 },
        { "stockings", std::move(stockings) }
    };
    std::string output = root.dump(2);
    output += '\n';
    return WriteTextAtomic(ConfigPath(kBarefootAngleFile), output, true);
}

auto Manager::GetSnapshot() const -> Snapshot
{
    std::scoped_lock lock{m_mutex};
    return m_snapshot;
}

auto Manager::GetSettings() const -> Settings
{
    std::scoped_lock lock{m_mutex};
    return m_settings;
}

auto Manager::CanWriteNormalMorphs() const -> bool
{
    return NormalMorphWritesAllowed();
}

auto Manager::IsDataReady() const -> bool
{
    std::scoped_lock lock{m_mutex};
    return m_snapshot.dataLoaded && m_snapshot.dataValid;
}

void Manager::QueueTask(std::function<void()> a_task)
{
    auto* taskInterface = SKSE::GetTaskInterface();
    if (taskInterface == nullptr) {
        logger::error("SKSE TaskInterface is unavailable");
        return;
    }
    taskInterface->AddTask(std::move(a_task));
}

void Manager::RequestApply(
    std::string_view a_reason,
    const bool a_suppressRuntimeEvaluation,
    const bool a_reapplySavedShapeFitAfterMorph)
{
    if (!m_loaded.load()) {
        return;
    }
    if (m_applyPending.exchange(true)) {
        return;
    }

    std::string reason{Localization::Tr(a_reason)};
    QueueTask([this,
               reason = std::move(reason),
               a_suppressRuntimeEvaluation,
               a_reapplySavedShapeFitAfterMorph]() {
        m_applyPending.store(false);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (player == nullptr) {
            return;
        }
        EvaluatePlayer(
            *player,
            reason,
            a_suppressRuntimeEvaluation,
            a_reapplySavedShapeFitAfterMorph);
    });
}

void Manager::OnPostLoadGame(bool a_success)
{
    std::uint64_t discardedTransaction = 0;
    {
        std::scoped_lock lock{m_mutex};
        discardedTransaction =
            DiscardPendingCalibrationHeightLocked();
        ClearPreviewLocked();
    }
    CancelDeferredCalibrationGeometry(
        discardedTransaction,
        "post_load_pending_calibration");
    if (!a_success) {
        AppendActivity(Localization::Tr("activity.load_failed"));
        return;
    }
    RequestApply("reason.load_complete");
}

void Manager::OnNewGame()
{
    std::uint64_t discardedTransaction = 0;
    {
        std::scoped_lock lock{m_mutex};
        discardedTransaction =
            DiscardPendingCalibrationHeightLocked();
        ClearPreviewLocked();
    }
    CancelDeferredCalibrationGeometry(
        discardedTransaction,
        "new_game_pending_calibration");
    RequestApply("reason.new_game");
}

void Manager::OnEquip(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_equipped)
{
    if (a_actor == nullptr || !a_actor->IsPlayerRef()) {
        return;
    }
    if (a_armor == nullptr) {
        std::uint64_t discardedTransaction = 0;
        {
            std::scoped_lock lock{m_mutex};
            discardedTransaction =
                DiscardPendingCalibrationHeightLocked();
            MarkPreviewSnapshotStaleLocked();
        }
        CancelDeferredCalibrationGeometry(
            discardedTransaction,
            "equip_changed_pending_calibration");
        RequestApply("reason.equip_changed");
        return;
    }
    bool tracked = a_armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kFeet) ||
                   a_armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kCalves);
    if (!tracked) {
        std::scoped_lock lock{m_mutex};
        for (const auto& [_, profile] : m_profiles) {
            for (const auto& slotName : profile.slots) {
                if (const auto slot = ParseSlot(slotName);
                    slot.has_value() && a_armor->HasPartOf(*slot)) {
                    tracked = true;
                    break;
                }
            }
            if (tracked) {
                break;
            }
        }
    }
    if (!tracked) {
        return;
    }

    std::uint64_t discardedTransaction = 0;
    {
        std::scoped_lock lock{m_mutex};
        discardedTransaction =
            DiscardPendingCalibrationHeightLocked();
        MarkPreviewSnapshotStaleLocked();
    }
    CancelDeferredCalibrationGeometry(
        discardedTransaction,
        "equip_pending_calibration");

    const auto sequence = m_equipSequence.fetch_add(1, std::memory_order_relaxed) + 1;
    const auto* name = a_armor->GetName();
    logger::info(
        "[Lifecycle] EquipEvent #{} state={} armor='{}' form={:08X}",
        sequence,
        a_equipped ? "equipped" : "unequipped",
        name != nullptr ? name : "<unnamed>",
        a_armor->GetFormID());
    RequestApply(a_equipped ? "reason.equip_or_swap_stocking"
                            : "reason.unequip_shoes");
}

auto Manager::ApplyChannels(
    RE::Actor& a_player,
    const std::vector<MorphValue>& a_channels,
    bool a_mustUpdate,
    MorphWritePolicy::Intent a_intent,
    const bool a_requestRuntimeEvaluation,
    const bool a_reapplySavedShapeFitAfterMorph) -> bool
{
    std::unordered_map<std::string, float> targets;
    for (const auto& channel : a_channels) {
        if (channel.managed) {
            targets[channel.name] = channel.value;
        }
    }

    std::unordered_set<std::string> names;
    for (const auto& [name, _] : targets) {
        names.insert(name);
    }
    for (const auto& [name, _] : m_lastApplied) {
        names.insert(name);
    }

    bool changed = false;
    for (const auto& name : names) {
        const auto targetIter = targets.find(name);
        const auto previousIter = m_lastApplied.find(name);
        const float target = targetIter != targets.end() ? targetIter->second : 0.0F;
        const float previous = previousIter != m_lastApplied.end() ? previousIter->second : 0.0F;
        if ((targetIter != targets.end()) != (previousIter != m_lastApplied.end()) ||
            !IsFlat(target - previous)) {
            changed = true;
        }
    }
    if (!a_mustUpdate && !changed) {
        return true;
    }

    auto& skee = SKEEIntegration::GetSingleton();
    if (!skee.IsAvailable()) {
        return false;
    }

    RuntimePolicy::Decision runtimePolicy;
    {
        std::scoped_lock lock{m_mutex};
        runtimePolicy = m_runtimePolicy;
    }

    const auto outcome = MorphWritePolicy::ExecuteChannelCommit(
        runtimePolicy,
        a_intent,
        [&]() {
            {
                std::scoped_lock lock{m_mutex};
                if (!RecordAppliedChannelsLocked(names)) {
                    logger::error(
                        "Applied-channel ledger could not be persisted; morph writes were aborted");
                    m_snapshot.status = Localization::Tr("status.ledger_write_failed");
                    return false;
                }
                m_snapshot.appliedChannelLedgerCount = m_appliedChannelLedger.size();
            }
            return true;
        },
        [&]() {
            logger::info("[Lifecycle] ChannelCommit names={} changed={} mustUpdate={}",
                         names.size(),
                         changed,
                         a_mustUpdate);
            for (const auto& name : names) {
                const auto targetIter = targets.find(name);
                const auto previousIter = m_lastApplied.find(name);
                logger::debug("[Lifecycle] Channel {} previous={} target={}",
                              name,
                              previousIter != m_lastApplied.end() ? previousIter->second : 0.0F,
                              targetIter != targets.end() ? targetIter->second : 0.0F);
                skee.SetAbsolute(
                    a_player,
                    name,
                    targetIter != targets.end() ? targetIter->second : 0.0F);
            }
            if (!names.empty()) {
                const bool requestRuntimeAfterMorph =
                    a_requestRuntimeEvaluation ||
                    a_reapplySavedShapeFitAfterMorph;
                if (!skee.QueueModelUpdate(
                        a_player,
                        true,
                        requestRuntimeAfterMorph,
                        0,
                        a_reapplySavedShapeFitAfterMorph)) {
                    logger::error(
                        "[Lifecycle] Morph model update could not be queued names={}",
                        names.size());
                }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
                if (a_requestRuntimeEvaluation) {
                    Clipping::Runtime::GetSingleton().RequestEvaluation(
                        "morph_update");
                } else if (!a_reapplySavedShapeFitAfterMorph) {
                    logger::debug(
                        "[Lifecycle] height-only morph runtime request suppressed names={}",
                        names.size());
                } else {
                    logger::debug(
                        "[Lifecycle] saved Shape Fit will reapply after Morph completion names={}",
                        names.size());
                }
#endif
                logger::info("[Lifecycle] ChannelCommit complete names={}", names.size());
            }
            m_lastApplied = std::move(targets);
        });
    if (outcome == MorphWritePolicy::CommitOutcome::kBlocked) {
        logger::debug(
            "[RuntimePolicy] Morph write blocked tier={} intent={} names={}",
            RuntimePolicy::TierName(runtimePolicy.tier),
            a_intent == MorphWritePolicy::Intent::kSafeCleanup ? "safe-cleanup" : "normal",
            names.size());
        return false;
    }
    return outcome ==
           MorphWritePolicy::CommitOutcome::kCommitted;
}

auto Manager::ResolvePathChanged(const ShoeRecord& a_baseline,
                                 const ShoeOverride* a_override,
                                 const std::vector<std::string>& a_currentModels) const -> bool
{
    if (a_currentModels.empty()) {
        return false;
    }

    std::vector<std::string> expected;
    if (a_override != nullptr && !a_override->armaModels.empty()) {
        expected = a_override->armaModels;
    } else if (!a_baseline.baselineModel.empty()) {
        expected.emplace_back(a_baseline.baselineModel);
    }

    if (expected.empty()) {
        return false;
    }

    for (const auto& expectedPath : expected) {
        const auto normalizedExpected = NormalizeModelPath(expectedPath);
        if (std::ranges::find(a_currentModels, normalizedExpected) != a_currentModels.end()) {
            return false;
        }
    }
    return true;
}

auto Manager::BuildRows(const Snapshot& a_snapshot) const -> std::vector<ShoeRow>
{
    std::scoped_lock lock{m_mutex};
    std::vector<ShoeRow> rows;
    rows.reserve(
        m_baselineShoes.size() + m_overrides.size());

    std::unordered_set<std::string> seen;
    const auto currentKey = NormalizeFormKey(a_snapshot.shoeKey);
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    std::unordered_map<std::string, Clipping::PersistedShapeFitShoe>
        shapeFitCacheRows;
    std::unordered_map<std::string, Clipping::PersistedMaskShoe>
        clippingMaskRows;
    if (!a_snapshot.profileId.empty()) {
        auto& runtime =
            Clipping::Runtime::GetSingleton();
        for (auto shoe :
             runtime.GetPersistedShapeFitShoes()) {
            if (CaseFoldAscii(shoe.profileId) !=
                CaseFoldAscii(a_snapshot.profileId)) {
                continue;
            }
            const auto normalizedKey =
                NormalizeFormKey(shoe.shoeKey);
            if (!normalizedKey.empty()) {
                shapeFitCacheRows[normalizedKey] =
                    std::move(shoe);
            }
        }
        for (auto mask :
             runtime.GetPersistedMaskShoes()) {
            if (CaseFoldAscii(mask.profileId) !=
                CaseFoldAscii(a_snapshot.profileId)) {
                continue;
            }
            const auto normalizedKey =
                NormalizeFormKey(mask.shoeKey);
            if (!normalizedKey.empty()) {
                clippingMaskRows[normalizedKey] =
                    std::move(mask);
            }
        }
    }
#endif
    const auto attachShapeFitCache =
        [&](ShoeRow& a_row, const std::string& a_normalizedKey) {
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
            const auto iter =
                shapeFitCacheRows.find(a_normalizedKey);
            if (iter != shapeFitCacheRows.end()) {
                a_row.hasShapeFitCache = true;
                a_row.shapeFitStrength =
                    iter->second.strength;
                a_row.shapeFitMovedVertices =
                    iter->second.movedVertices;
            }
            const auto maskIter =
                clippingMaskRows.find(a_normalizedKey);
            if (maskIter != clippingMaskRows.end()) {
                a_row.hasClippingMasks = true;
                a_row.clippingMaskRecords =
                    maskIter->second.recordCount;
                a_row.clippingMaskHiddenTriangles =
                    maskIter->second
                        .hiddenTriangles;
            }
#else
            (void)a_row;
            (void)a_normalizedKey;
#endif
            a_row.hasShapeFitTuning =
                m_shapeFitTuning.contains(
                    a_normalizedKey);
            a_row.hasClippingTuning =
                m_clippingTuning.contains(
                    a_normalizedKey);
        };

    for (const auto& [key, baseline] : m_baselineShoes) {
        ShoeRow row;
        row.key = baseline.key;
        row.name = baseline.name;
        row.category = baseline.category;
        row.source = "内置数据";
        row.noheel = baseline.noheel;
        row.heelElevation = baseline.heelElevation;
        row.confidence = baseline.confidence;
        row.hasNoheel = true;
        row.enabled = true;
        row.current = key == currentKey;
        row.builtIn = true;

        const auto* override =
            OverrideScope::Find(m_overrides, a_snapshot.profileId, key);
        if (override != nullptr) {
            row.updatedAt = override->updatedAt;
            row.noheel = override->enabled ? override->noheel : baseline.noheel;
            row.heelElevation = override->heelElevation.value_or(baseline.heelElevation);
            row.confidence = override->enabled ? 1.0F : baseline.confidence;
            row.hasNoheel = true;
            row.enabled = override->enabled;
            row.source = override->enabled ? "玩家覆盖" : "内置数据（覆盖停用）";
            row.hasOverride = true;
        }

        if (row.current) {
            row.pathChanged = ResolvePathChanged(baseline, override, a_snapshot.shoeModels);
        }
        attachShapeFitCache(row, key);

        seen.insert(key);
        rows.emplace_back(std::move(row));
    }

    for (const auto& [_, override] : m_overrides) {
        if (a_snapshot.profileId.empty() ||
            CaseFoldAscii(override.profileId) != CaseFoldAscii(a_snapshot.profileId)) {
            continue;
        }
        const auto& key = override.normalizedKey;
        if (seen.contains(key)) {
            continue;
        }

        ShoeRow row;
        row.key = override.key;
        row.name = override.name;
        row.source = override.mode == "registered_external" ? "外部注册" : "玩家覆盖";
        row.updatedAt = override.updatedAt;
        row.noheel = override.noheel;
        row.heelElevation = override.heelElevation.value_or(0.0F);
        row.confidence = 1.0F;
        row.hasNoheel = override.enabled;
        row.enabled = override.enabled;
        row.current = key == currentKey;
        row.hasOverride = true;
        attachShapeFitCache(row, key);
        rows.emplace_back(std::move(row));
    }

    std::unordered_set<std::string> savedShoeKeys;
    for (const auto& [key, _] : m_shapeFitTuning) {
        savedShoeKeys.insert(key);
    }
    for (const auto& [key, _] : m_clippingTuning) {
        savedShoeKeys.insert(key);
    }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    for (const auto& [key, _] : shapeFitCacheRows) {
        savedShoeKeys.insert(key);
    }
    for (const auto& [key, _] : clippingMaskRows) {
        savedShoeKeys.insert(key);
    }
#endif
    for (const auto& key : savedShoeKeys) {
        if (seen.contains(key)) {
            continue;
        }
        ShoeRow row;
        row.key = key;
        row.name = key;
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        if (const auto cached =
                shapeFitCacheRows.find(key);
            cached != shapeFitCacheRows.end()) {
            row.key = cached->second.shoeKey;
            row.name =
                cached->second.shoeName.empty() ?
                    cached->second.shoeKey :
                    cached->second.shoeName;
            row.updatedAt = cached->second.updatedAt;
        }
#endif
        row.source = "玩家鞋履数据";
        row.category = "player_shoe_data";
        row.enabled = true;
        row.current = key == currentKey;
        row.builtIn = m_baselineShoes.contains(key);
        attachShapeFitCache(row, key);
        seen.insert(key);
        rows.emplace_back(std::move(row));
    }

    std::ranges::sort(rows, [](const auto& a_lhs, const auto& a_rhs) {
        return CaseFoldAscii(a_lhs.name) < CaseFoldAscii(a_rhs.name);
    });
    return rows;
}

auto Manager::BuildProfileRows(std::string_view a_selected,
                               std::string_view a_stockingKey,
                               std::string_view a_stockingEditorId,
                               const std::vector<std::string>& a_stockingAssetKeys) const
    -> std::vector<ProfileRow>
{
    std::vector<ProfileRow> rows;
    const auto selected = CaseFoldAscii(a_selected);
    {
        std::scoped_lock lock{m_mutex};
        rows.reserve(m_profiles.size());
        for (const auto& [_, profile] : m_profiles) {
            ProfileRow row;
            row.id = profile.id;
            row.name = profile.name;
            row.sourcePath = profile.sourcePath;
            row.priority = profile.priority;
            row.enabled = profile.enabled;
            row.builtIn = profile.builtIn;
            row.selected = !selected.empty() && CaseFoldAscii(profile.id) == selected;
            row.matchesCurrent = ProfileMatches(profile,
                                                a_stockingKey,
                                                a_stockingEditorId,
                                                a_stockingAssetKeys);
            row.verified = profile.verificationStatus == "verified";
            row.verificationStatus = profile.verificationStatus;
            row.channelCount = profile.channels.size();
            rows.emplace_back(std::move(row));
        }
    }
    std::ranges::sort(rows, [](const auto& a_lhs, const auto& a_rhs) {
        if (a_lhs.priority != a_rhs.priority) {
            return a_lhs.priority > a_rhs.priority;
        }
        return CaseFoldAscii(a_lhs.name) < CaseFoldAscii(a_rhs.name);
    });
    return rows;
}


void Manager::EvaluatePlayer(
    RE::Actor& a_player,
    std::string_view a_reason,
    const bool a_suppressRuntimeEvaluation,
    const bool a_reapplySavedShapeFitAfterMorph)
{
    const auto primaryStockingIdentity = MakeArmorIdentity(
        a_player.GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kCalves));
    const auto shoeIdentity = MakeArmorIdentity(
        a_player.GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kFeet));
    const std::string scopeShoeKey =
        shoeIdentity.normalizedKey.empty() ?
        std::string{kBarefootScopeKey} :
        shoeIdentity.normalizedKey;

    Settings settings;
    RuntimePolicy::Decision runtimePolicy;
    std::vector<StockingProfile> profiles;
    std::optional<PreviewScope::State> preview;
    std::optional<ShoeOverride> shoeOverride;
    std::optional<ShoeRecord> baseline;
    float priorElevation = 0.0F;
    std::size_t appliedChannelLedgerCount = 0;
    std::unordered_map<std::string, std::size_t> shoeMorphAssetCounts;
    std::unordered_set<std::string> safeCleanupNames;
    {
        std::scoped_lock lock{m_mutex};
        settings = m_settings;
        runtimePolicy = m_runtimePolicy;
        profiles.reserve(m_profiles.size());
        for (const auto& [_, profile] : m_profiles) {
            profiles.emplace_back(profile);
        }
        priorElevation = m_snapshot.heelElevation;
        appliedChannelLedgerCount = m_appliedChannelLedger.size();
        shoeMorphAssetCounts = m_shoeMorphAssetCounts;
        if (settings.safeUninstallMode) {
            safeCleanupNames.insert(std::string{kNoHeelMorph});
            for (const auto& [name, _] : m_lastApplied) {
                safeCleanupNames.insert(name);
            }
            for (const auto& [_, entry] : m_appliedChannelLedger) {
                safeCleanupNames.insert(entry.name);
            }
            for (const auto& channel : m_snapshot.channels) {
                if (channel.managed) {
                    safeCleanupNames.insert(channel.name);
                }
            }
        }

        if (!shoeIdentity.normalizedKey.empty()) {
            if (settings.builtInData) {
                if (const auto iter = m_baselineShoes.find(shoeIdentity.normalizedKey);
                    iter != m_baselineShoes.end()) {
                    baseline = iter->second;
                }
            }
        }
    }

    std::vector<MorphValue> safeCleanupChannels;
    if (settings.safeUninstallMode) {
        safeCleanupChannels.reserve(safeCleanupNames.size());
        for (const auto& name : safeCleanupNames) {
            safeCleanupChannels.push_back(MorphValue{name, -10.0F, 10.0F, 0.0F, true});
        }
        profiles.clear();
        preview.reset();
    }

    std::vector<std::string> runtimeWarnings;
    const auto currentProfile = ResolveCurrentProfile(a_player, profiles, settings);
    const auto* selectedProfile = currentProfile.profile;
    auto matchedStocking = currentProfile.matchedStocking;
    if (currentProfile.preferredFallback) {
        runtimeWarnings.emplace_back(
            Localization::Tr("warning.preferred_profile_fallback"));
    }
    if (currentProfile.ambiguous) {
        runtimeWarnings.emplace_back(
            Localization::Tr("warning.ambiguous_profile"));
    }

    {
        std::scoped_lock lock{m_mutex};
        const auto* matchingPreview =
            selectedProfile != nullptr
                ? m_preview.ResolveForEvaluation(
                      selectedProfile->id,
                      scopeShoeKey)
                : nullptr;
        if (matchingPreview != nullptr) {
            preview = *matchingPreview;
        } else {
            ClearPreviewLocked();
        }
    }

    if (selectedProfile != nullptr && settings.userOverrides &&
        !shoeIdentity.normalizedKey.empty()) {
        std::scoped_lock lock{m_mutex};
        if (const auto* scoped = OverrideScope::Find(
                m_overrides, selectedProfile->id, shoeIdentity.normalizedKey);
            scoped != nullptr && scoped->enabled) {
            shoeOverride = *scoped;
        }
    }

    const auto stockingIdentity = matchedStocking.value_or(primaryStockingIdentity);
    std::optional<std::unordered_map<std::string, float>> barefootChannels;
    bool barefootTuningSaved = false;
    if (selectedProfile != nullptr && settings.userOverrides &&
        shoeIdentity.normalizedKey.empty() && !stockingIdentity.key.empty()) {
        std::scoped_lock lock{m_mutex};
        if (const auto iter = m_barefootAngles.find(BarefootAngleRecordKey(
                selectedProfile->id,
                stockingIdentity.key));
            iter != m_barefootAngles.end()) {
            barefootChannels = iter->second.channels;
            barefootTuningSaved = true;
        }
    }
    ShoeResolution resolution;
    resolution.source = "unresolved";
    resolution.detail = Localization::Tr("resolution.detail.no_parser");
    resolution.reason = Localization::Tr("resolution.reason.low_confidence");

    if (baseline.has_value()) {
        resolution.heelElevation = baseline->heelElevation;
        resolution.category = baseline->category;
        resolution.source = "formkey";
        resolution.detail = Localization::Tr("resolution.detail.cos_builtin_formkey");
        resolution.reason = Localization::Tr("resolution.reason.baseline_formkey");
        resolution.confidence = 1.0F;
    }
    if (resolution.source == "unresolved" && selectedProfile != nullptr && !shoeIdentity.key.empty()) {
        for (const auto& rule : selectedProfile->shoeRules) {
            if (!rule.normalizedKey.empty() && rule.normalizedKey == shoeIdentity.normalizedKey) {
                resolution.heelElevation = rule.heelElevation;
                resolution.category = rule.category;
                resolution.source = rule.source.empty() ? "formkey" : rule.source;
                resolution.detail = Localization::Format(
                    "resolution.detail.profile_formkey",
                    selectedProfile->id);
                resolution.reason = Localization::Tr("resolution.reason.profile_formkey");
                resolution.confidence = rule.confidence;
                break;
            }
        }
    }
    if (resolution.source == "unresolved" && selectedProfile != nullptr && !shoeIdentity.assetKeys.empty()) {
        for (const auto& rule : selectedProfile->shoeRules) {
            const bool matches = std::ranges::any_of(shoeIdentity.assetKeys, [&](const auto& currentAsset) {
                return std::ranges::any_of(rule.assetModels, [&](const auto& expectedAsset) {
                    return CaseFoldAscii(currentAsset) == CaseFoldAscii(expectedAsset);
                });
            });
            if (matches) {
                resolution.heelElevation = rule.heelElevation;
                resolution.category = rule.category;
                resolution.source = rule.source.empty() ? "asset" : rule.source;
                resolution.detail = Localization::Format(
                    "resolution.detail.profile_asset",
                    selectedProfile->id);
                resolution.reason = Localization::Tr("resolution.reason.profile_asset");
                resolution.confidence = rule.confidence;
                break;
            }
        }
    }
    if (resolution.source == "unresolved" && selectedProfile != nullptr &&
        (!shoeIdentity.editorId.empty() || !shoeIdentity.name.empty())) {
        const auto searchText = std::format("{} {}", shoeIdentity.editorId, shoeIdentity.name);
        for (const auto& rule : selectedProfile->keywordRules) {
            if (HasAnyToken(searchText, {rule.contains})) {
                resolution.heelElevation = rule.heelElevation;
                resolution.category = rule.category;
                resolution.source = "keyword";
                resolution.detail = Localization::Format(
                    "resolution.detail.keyword",
                    rule.contains);
                resolution.reason = Localization::Tr("resolution.reason.keyword");
                resolution.confidence = rule.confidence;
                break;
            }
        }
    }
    if (resolution.source == "unresolved" && !shoeIdentity.key.empty()) {
        switch (settings.unknownShoeStrategy) {
            case UnknownShoeStrategy::kManualRequired:
                resolution.source = "manual_required";
                resolution.detail = Localization::Tr("resolution.detail.waiting_player");
                resolution.reason = Localization::Tr("resolution.reason.manual_required");
                break;
            case UnknownShoeStrategy::kTreatAsFlat:
                resolution.heelElevation = 0.0F;
                resolution.category = "flat_fallback";
                resolution.source = "fallback";
                resolution.detail = Localization::Tr("resolution.detail.user_fallback");
                resolution.reason = Localization::Tr("resolution.reason.flat");
                resolution.confidence = 0.25F;
                break;
            case UnknownShoeStrategy::kTreatAsHigh:
                resolution.heelElevation = 1.0F;
                resolution.category = "high_fallback";
                resolution.source = "fallback";
                resolution.detail = Localization::Tr("resolution.detail.user_fallback");
                resolution.reason = Localization::Tr("resolution.reason.high");
                resolution.confidence = 0.25F;
                break;
            case UnknownShoeStrategy::kPreserveLast:
                resolution.heelElevation = priorElevation;
                resolution.category = "preserve_last";
                resolution.source = "fallback";
                resolution.detail = Localization::Tr("resolution.detail.preserve");
                resolution.reason = Localization::Tr("resolution.reason.preserve");
                resolution.confidence = 0.1F;
                break;
            default:
                break;
        }
    }
    if (shoeIdentity.key.empty() && selectedProfile != nullptr) {
        resolution.heelElevation = 0.0F;
        resolution.category = "barefoot";
        resolution.source = "barefoot";
        resolution.detail = Localization::Tr("resolution.detail.no_feet");
        resolution.reason = Localization::Tr("resolution.reason.barefoot");
        resolution.confidence = 1.0F;
    }
    const auto defaultHeelElevation = resolution.heelElevation;

    if (shoeOverride.has_value() &&
        (!shoeOverride->channels.empty() || shoeOverride->heelElevation.has_value())) {
        resolution.heelElevation = shoeOverride->heelElevation;
        resolution.learnedChannels = shoeOverride->channels;
        resolution.category =
            shoeOverride->mode == "registered_external" ? "external" : "manual_override";
        resolution.source = "manual";
        resolution.detail =
            Localization::Tr(
                shoeOverride->mode == "registered_external"
                    ? "shoes.filter.external"
                    : "shoes.filter.player");
        resolution.reason = Localization::Tr("resolution.reason.player_saved");
        resolution.confidence = 1.0F;
    }
    if (preview.has_value() && preview->heelElevation.has_value()) {
        resolution.heelElevation = preview->heelElevation;
        resolution.source = "preview";
        resolution.detail = Localization::Tr("resolution.detail.preview");
        resolution.reason = Localization::Tr("resolution.reason.preview");
    }

    ClippingTuning clippingTuning{
        ClampClippingStrength(settings.clippingSurfaceStrength),
        ClampClippingStrength(settings.clippingToeStrength),
        settings.clippingIslandCleanup,
        settings.clippingShapeFit,
        ClampShapeFitStrength(settings.clippingShapeFitStrength),
        settings.clippingSurfaceCurveVersion
    };
    bool clippingTuningSaved = false;
    ShapeFitTuning shapeFitTuning{
        clippingTuning.fitShape,
        clippingTuning.fitStrength
    };
    bool shapeFitTuningSaved = false;
    if (!shoeIdentity.normalizedKey.empty()) {
        std::scoped_lock lock{m_mutex};
        if (const auto iter = m_clippingTuning.find(shoeIdentity.normalizedKey);
            iter != m_clippingTuning.end()) {
            clippingTuning = iter->second;
            clippingTuningSaved = true;
        }
        if (const auto iter =
                m_shapeFitTuning.find(shoeIdentity.normalizedKey);
            iter != m_shapeFitTuning.end()) {
            shapeFitTuning = iter->second;
            shapeFitTuningSaved = true;
        }
    }

    Snapshot snapshot;
    snapshot.appliedChannelLedgerCount = appliedChannelLedgerCount;
    snapshot.dataLoaded = true;
    snapshot.dataValid = m_dataValid;
    snapshot.skeeAvailable = SKEEIntegration::GetSingleton().IsAvailable();
    snapshot.legacyConflict = m_legacyConflict;
    snapshot.conflictProvider = m_conflictProvider;
    snapshot.stockingKey = stockingIdentity.key;
    snapshot.stockingName = stockingIdentity.name;
    snapshot.stockingEditorId = stockingIdentity.editorId;
    snapshot.stockingAssetKeys = stockingIdentity.assetKeys;
    snapshot.stockingApplicable = selectedProfile != nullptr;
    snapshot.shoeKey = shoeIdentity.key;
    snapshot.shoeName = shoeIdentity.name;
    snapshot.shoePlugin = shoeIdentity.plugin;
    snapshot.shoeEditorId = shoeIdentity.editorId;
    snapshot.shoeModels = shoeIdentity.models;
    snapshot.lastAction = std::string{a_reason};
    snapshot.heelElevation = resolution.heelElevation.value_or(priorElevation);
    snapshot.confidence = resolution.confidence;
    snapshot.clippingSurfaceStrength = clippingTuning.surfaceStrength;
    snapshot.clippingToeStrength = clippingTuning.toeStrength;
    snapshot.clippingIslandCleanup = clippingTuning.islandCleanup;
    snapshot.clippingSurfaceCurveVersion =
        clippingTuning.surfaceCurveVersion;
    snapshot.clippingShapeFit = shapeFitTuning.enabled;
    snapshot.clippingShapeFitStrength = shapeFitTuning.strength;
    snapshot.clippingTuningSaved = clippingTuningSaved;
    snapshot.shapeFitTuningSaved = shapeFitTuningSaved;
    snapshot.barefootTuningSaved = barefootTuningSaved;
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    Clipping::Runtime::GetSingleton().SetTuning(
        clippingTuning.surfaceStrength,
        clippingTuning.toeStrength,
        clippingTuning.islandCleanup,
        clippingTuning.surfaceCurveVersion);
    Clipping::Runtime::GetSingleton().SetShapeFitTuning(
        shapeFitTuning.enabled,
        shapeFitTuning.strength,
        false);
#endif
    snapshot.source = resolution.source;
    snapshot.sourceDetail = resolution.detail;
    snapshot.reason = resolution.reason;
    snapshot.fallbackStrategy = std::string{UnknownShoeStrategyName(settings.unknownShoeStrategy)};
    snapshot.shoeCategory = resolution.category;
    if (selectedProfile != nullptr) {
        snapshot.profileId = selectedProfile->id;
        snapshot.profileName = selectedProfile->name;
        snapshot.profileVerified = selectedProfile->verificationStatus == "verified";
        snapshot.profileVerificationStatus = selectedProfile->verificationStatus;
        snapshot.profileVerificationReasons = selectedProfile->verificationReasons;
    }

    const bool hasResolvedChannelSource =
        resolution.heelElevation.has_value() || !resolution.learnedChannels.empty();
    const bool manualCalibrationRequired =
        selectedProfile != nullptr &&
        selectedProfile->verificationStatus == "verified" &&
        !shoeIdentity.key.empty() &&
        !hasResolvedChannelSource &&
        (resolution.source == "manual_required" || resolution.source == "unresolved");
    snapshot.manualCalibrationRequired = manualCalibrationRequired;
    bool manualCalibrationReadUnavailable = false;

    if (selectedProfile != nullptr &&
        selectedProfile->verificationStatus == "verified" &&
        (hasResolvedChannelSource || manualCalibrationRequired)) {
        const auto& skee = SKEEIntegration::GetSingleton();
        for (const auto& channel : selectedProfile->channels) {
            const auto learned = resolution.learnedChannels.find(channel.name);
            float value = 0.0F;
            if (learned != resolution.learnedChannels.end()) {
                value = learned->second;
            } else if (barefootChannels.has_value()) {
                if (const auto saved = barefootChannels->find(channel.name);
                    saved != barefootChannels->end()) {
                    value = saved->second;
                } else {
                    value = EvaluateChannel(channel, resolution.heelElevation.value_or(0.0F));
                }
            } else if (manualCalibrationRequired) {
                if (const auto current = skee.GetNamespacedMorphValue(a_player, channel.name);
                    current.has_value()) {
                    value = *current;
                } else {
                    manualCalibrationReadUnavailable = true;
                    value = 0.0F;
                }
            } else {
                value = EvaluateChannel(channel, resolution.heelElevation.value_or(0.0F));
            }
            snapshot.channels.push_back(MorphValue{
                channel.name,
                channel.min,
                channel.max,
                std::clamp(value, channel.min, channel.max),
                true,
            });
        }
        for (const auto& [name, value] : resolution.learnedChannels) {
            const bool present = std::ranges::any_of(snapshot.channels, [&](const auto& channel) {
                return CaseFoldAscii(channel.name) == CaseFoldAscii(name);
            });
            if (!present) {
                snapshot.channels.push_back(MorphValue{name, -10.0F, 10.0F, value, true});
            }
        }
    }
    snapshot.manualCalibrationReadUnavailable = manualCalibrationReadUnavailable;
    if (selectedProfile != nullptr &&
        snapshot.profileVerified &&
        defaultHeelElevation.has_value()) {
        snapshot.defaultChannelSource = "profile";
        snapshot.defaultChannels.reserve(selectedProfile->channels.size());
        for (const auto& channel : selectedProfile->channels) {
            const auto value = EvaluateChannel(
                channel,
                defaultHeelElevation.value_or(0.0F));
            snapshot.defaultChannels.push_back(MorphValue{
                channel.name,
                channel.min,
                channel.max,
                std::clamp(value, channel.min, channel.max),
                true,
            });
        }
    }
    if (preview.has_value()) {
        for (const auto& [name, value] : preview->channels) {
            auto iter = std::ranges::find_if(snapshot.channels, [&](const auto& channel) {
                return CaseFoldAscii(channel.name) == CaseFoldAscii(name);
            });
            if (iter != snapshot.channels.end()) {
                iter->value = std::clamp(value, iter->min, iter->max);
                iter->managed = true;
            } else {
                snapshot.channels.push_back(MorphValue{name, -10.0F, 10.0F, value, true});
            }
        }
        snapshot.previewActive = true;
        if (!snapshot.channels.empty()) {
            snapshot.previewValue = snapshot.channels.front().value;
        }
    }

    if (settings.safeUninstallMode) {
        snapshot.channels.clear();
        snapshot.previewActive = false;
        snapshot.source = "safe-uninstall";
        snapshot.sourceDetail = Localization::Tr("common.paused");
        snapshot.reason = Localization::Tr("status.load.safe");
        snapshot.status = Localization::Tr("status.apply.safe");
    } else if (!m_dataValid) {
        snapshot.channels.clear();
        snapshot.source = "error";
        snapshot.status = Localization::Tr("status.apply.baseline_unavailable");
    } else if (m_legacyConflict) {
        snapshot.channels.clear();
        snapshot.source = "conflict";
        snapshot.status = Localization::Tr("status.apply.provider_conflict");
    } else if (selectedProfile == nullptr) {
        snapshot.channels.clear();
        snapshot.source = "not_applicable";
        snapshot.status = stockingIdentity.key.empty()
                              ? Localization::Tr("status.apply.no_matching_outfit")
                              : Localization::Tr("status.apply.no_matching_profile");
    } else if (!snapshot.profileVerified) {
        snapshot.channels.clear();
        snapshot.source = "profile-blocked";
        snapshot.sourceDetail = snapshot.profileVerificationStatus;
        snapshot.reason = snapshot.profileVerificationReasons.empty()
                              ? Localization::Tr("resolution.reason.profile_unverified")
                              : snapshot.profileVerificationReasons.front();
        snapshot.status = Localization::Format(
            "status.apply.profile_blocked",
            snapshot.profileVerificationStatus);
    } else if (snapshot.manualCalibrationReadUnavailable) {
        snapshot.channels.clear();
        snapshot.source = "manual-read-unavailable";
        snapshot.sourceDetail =
            Localization::Tr("status.apply.manual_read_unavailable");
        snapshot.reason = snapshot.sourceDetail;
        snapshot.status = snapshot.sourceDetail;
    } else if (snapshot.previewActive) {
        snapshot.status = Localization::Tr("status.apply.preview");
    } else if (snapshot.manualCalibrationRequired) {
        snapshot.status = Localization::Tr("status.apply.manual_ready");
    } else if (resolution.source == "unresolved" ||
               resolution.source == "manual_required") {
        snapshot.status = Localization::Format(
            "status.apply.reason_with_strategy",
            resolution.reason,
            UnknownShoeStrategyDisplay(settings.unknownShoeStrategy));
    } else {
        snapshot.status = Localization::Format(
            "status.apply.confidence",
            resolution.reason,
            resolution.confidence);
    }
    if (!settings.safeUninstallMode &&
        runtimePolicy.tier == RuntimePolicy::SupportTier::kCandidateInitOnly) {
        snapshot.status += Localization::Tr("status.append.candidate_runtime");
    } else if (!settings.safeUninstallMode &&
               runtimePolicy.tier == RuntimePolicy::SupportTier::kStaticCompatible) {
        snapshot.status += Localization::Tr("status.append.static_compatible_runtime");
    }

    bool autoCalibrationBaselineActive = false;
    {
        std::scoped_lock lock{m_mutex};
        autoCalibrationBaselineActive =
            m_pendingCalibrationHeight.has_value() &&
            m_pendingCalibrationHeight->transactionId != 0 &&
            CaseFoldAscii(
                m_pendingCalibrationHeight->profileId) ==
                CaseFoldAscii(snapshot.profileId) &&
            CaseFoldAscii(
                m_pendingCalibrationHeight->shoeKey) ==
                CaseFoldAscii(
                    NormalizeFormKey(snapshot.shoeKey));
    }
    if (autoCalibrationBaselineActive)
    {
        for (auto& channel : snapshot.channels)
        {
            if (channel.managed)
            {
                channel.value = 0.0F;
            }
        }
        snapshot.previewStateStale = false;
        snapshot.status = Localization::Tr(
            "status.auto_calibrate_preparing");
    }

    const auto noheelIter = std::ranges::find_if(snapshot.channels, [](const auto& channel) {
        return CaseFoldAscii(channel.name) == "noheel";
    });
    snapshot.currentHasNoheel = noheelIter != snapshot.channels.end() && noheelIter->managed;
    if (snapshot.currentHasNoheel) {
        snapshot.currentNoheel = noheelIter->value;
    }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    Clipping::Runtime::GetSingleton().SetFootReferenceState(
        snapshot.currentHasNoheel &&
            !snapshot.previewActive &&
            !settings.safeUninstallMode,
        snapshot.currentNoheel);
#endif

    if (selectedProfile != nullptr && !shoeIdentity.normalizedKey.empty()) {
        std::scoped_lock lock{m_mutex};
        if (const auto baselineIter = m_baselineShoes.find(shoeIdentity.normalizedKey);
            baselineIter != m_baselineShoes.end()) {
            const auto* overridePtr =
                OverrideScope::Find(m_overrides, selectedProfile->id, shoeIdentity.normalizedKey);
            snapshot.currentPathChanged =
                ResolvePathChanged(baselineIter->second, overridePtr, shoeIdentity.models);
            if (snapshot.currentPathChanged) {
                snapshot.status += Localization::Tr("status.append.model_path_changed");
            }
        }
    }
    if (!runtimeWarnings.empty()) {
        snapshot.reason += "；" + runtimeWarnings.front();
    }
    if (!settings.safeUninstallMode && selectedProfile != nullptr) {
        const auto elevation = resolution.heelElevation.value_or(0.0F);
        for (const auto& channel : selectedProfile->channels) {
            const auto countIter = shoeMorphAssetCounts.find(CaseFoldAscii(channel.name));
            if (countIter == shoeMorphAssetCounts.end() || countIter->second == 0) {
                continue;
            }
            snapshot.sharedMorphWarnings.emplace_back(Localization::Format(
                "warning.shared_morph",
                channel.name,
                countIter->second,
                EvaluateChannel(channel, elevation)));
        }
    }

    const bool shouldUpdate = selectedProfile != nullptr || !m_lastApplied.empty();
    if (settings.safeUninstallMode) {
        ApplyChannels(
            a_player,
            safeCleanupChannels,
            false,
            MorphWritePolicy::Intent::kSafeCleanup);
    } else if (!m_dataValid || m_legacyConflict) {
        if (!m_lastApplied.empty()) {
            ApplyChannels(
                a_player,
                {},
                true,
                MorphWritePolicy::Intent::kNormal);
        }
    } else if (shouldUpdate) {
        if (autoCalibrationBaselineActive)
        {
            logger::debug(
                "[Apply] Automatic calibration baseline is active for '{}'; keeping the temporary zero-height snapshot",
                shoeIdentity.key);
        } else if (snapshot.manualCalibrationReadUnavailable) {
            logger::warn(
                "[Apply] Manual calibration is blocked for '{}'; the exact SKEE "
                "namespace value could not be read",
                shoeIdentity.key);
        } else if (snapshot.manualCalibrationRequired && !snapshot.previewActive) {
            logger::debug(
                "[Apply] Manual calibration is ready for '{}'; keeping current morphs until the user adjusts or saves",
                shoeIdentity.key);
        } else {
            ApplyChannels(
                a_player,
                snapshot.channels,
                false,
                MorphWritePolicy::Intent::kNormal,
                !a_suppressRuntimeEvaluation,
                a_reapplySavedShapeFitAfterMorph);
        }
    }

    snapshot.rows = BuildRows(snapshot);
    for (const auto& row : snapshot.rows) {
        if (row.current) {
            snapshot.currentPathChanged = row.pathChanged;
        }
    }
    snapshot.profiles = BuildProfileRows(snapshot.profileId,
                                         snapshot.stockingKey,
                                         snapshot.stockingEditorId,
                                         snapshot.stockingAssetKeys);
    snapshot.previewStateStale = false;

    {
        std::scoped_lock lock{m_mutex};
        snapshot.activity = m_activity;
        m_preview.MarkSnapshotFresh();
        m_snapshot = std::move(snapshot);
    }
    const auto finalSnapshot = GetSnapshot();
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    if (shoeIdentity.normalizedKey.empty())
    {
        // A barefoot snapshot is an authoritative state boundary. Restore the
        // base stocking partition immediately instead of leaving shoe-scoped
        // foot-fit geometry active until the next debounced evaluation.
        Clipping::Runtime::GetSingleton().OnBarefootSnapshot(
            "barefoot_snapshot");
        Clipping::Runtime::GetSingleton().RequestEvaluation(
            "barefoot_snapshot_reapply");
    }
#endif
    if (settings.debugLogging) {
        logger::debug(
            "[Apply] reason='{}' stocking='{}' profile='{}' applicable={} shoe='{}' "
            "source='{}' confidence={:.2f} elevation={:.3f} channels={} manual={}",
            a_reason,
            stockingIdentity.key,
            finalSnapshot.profileId,
            selectedProfile != nullptr,
            shoeIdentity.key,
            finalSnapshot.source,
            finalSnapshot.confidence,
            finalSnapshot.heelElevation,
            finalSnapshot.channels.size(),
            finalSnapshot.manualCalibrationRequired);
    }
    AppendActivity(Localization::Format(
        "activity.apply",
        a_reason,
        stockingIdentity.name.empty()
            ? Localization::Tr("common.no_stockings")
            : stockingIdentity.name,
        shoeIdentity.name.empty()
            ? Localization::Tr("common.no_shoes")
            : shoeIdentity.name,
        finalSnapshot.profileId.empty()
            ? Localization::Tr("common.none")
            : finalSnapshot.profileId,
        ResolutionSourceDisplay(finalSnapshot.source),
        finalSnapshot.heelElevation,
        finalSnapshot.channels.size()));
}

void Manager::AppendActivity(std::string a_message)
{
    auto line = std::format("[{}] {}", NowUtc(), a_message);
    {
        std::scoped_lock lock{m_mutex};
        m_activity.push_back(line);
        if (m_activity.size() > 100) {
            m_activity.erase(m_activity.begin(), m_activity.begin() + static_cast<std::ptrdiff_t>(m_activity.size() - 100));
        }
        m_snapshot.activity = m_activity;
        m_snapshot.lastAction = std::move(a_message);
    }
    logger::info("{}", line);
}

auto Manager::NormalMorphWritesAllowed() const -> bool
{
    std::scoped_lock lock{m_mutex};
    return MorphWritePolicy::Allows(
        m_runtimePolicy,
        MorphWritePolicy::Intent::kNormal);
}

void Manager::ClearPreviewStateLocked()
{
    m_preview.Clear();
    m_snapshot.previewActive = false;
    m_snapshot.previewValue = 0.0F;
}

void Manager::ClearPreviewLocked()
{
    ClearPreviewStateLocked();
    m_snapshot.previewStateStale = true;
}

auto Manager::DiscardPendingCalibrationHeightLocked()
    -> std::uint64_t
{
    if (!m_pendingCalibrationHeight.has_value())
    {
        return 0;
    }
    const auto& pending = *m_pendingCalibrationHeight;
    const auto transactionId = pending.transactionId;
    if (pending.previousOverride.has_value())
    {
        const auto scopedKey =
            OverrideScope::MakeScopedKey(
                pending.profileId,
                pending.shoeKey);
        if (scopedKey.has_value() &&
            !m_overrides.contains(*scopedKey))
        {
            m_overrides[*scopedKey] =
                *pending.previousOverride;
        }
    }
    m_pendingCalibrationHeight.reset();
    return transactionId;
}

void Manager::CancelDeferredCalibrationGeometry(
    const std::uint64_t a_transactionId,
    const std::string_view a_reason)
{
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    if (a_transactionId == 0)
    {
        return;
    }
    QueueTask([a_transactionId,
               reason = std::string{a_reason}]() {
        if (!Clipping::Runtime::GetSingleton()
                 .RollbackDeferredStockingMeshBase(
                     a_transactionId,
                     reason))
        {
            logger::error(
                "Cancelled calibration could not restore its pre-refresh stocking geometry transaction={} reason={}",
                a_transactionId,
                reason);
        }
    });
#else
    (void)a_transactionId;
    (void)a_reason;
#endif
}

auto Manager::RollbackPendingCalibrationBeforeMeshRefresh() -> bool
{
    std::vector<MorphValue> restoreChannels;
    bool restoreAppliedState = false;
    bool settingsRestored = true;
    bool hasNoHeel = false;
    float noheel = 0.0F;
    std::uint64_t transactionId = 0;
    {
        std::scoped_lock lock{m_mutex};
        if (!m_pendingCalibrationHeight.has_value()) {
            return false;
        }
        transactionId =
            m_pendingCalibrationHeight->transactionId;
    }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    if (transactionId != 0 &&
        !Clipping::Runtime::GetSingleton()
             .RollbackDeferredStockingMeshBase(
                 transactionId,
                 "pending_calibration_rollback")) {
        logger::error(
            "Pending calibration rollback could not restore the pre-refresh stocking geometry transaction={}",
            transactionId);
        {
            std::scoped_lock lock{m_mutex};
            m_snapshot.status =
                Localization::Tr(
                    "status.auto_calibrate_rollback_failed");
        }
        return false;
    }
#endif
    {
        std::scoped_lock lock{m_mutex};
        if (!m_pendingCalibrationHeight.has_value() ||
            m_pendingCalibrationHeight->transactionId !=
                transactionId) {
            return false;
        }
        auto pending = std::move(*m_pendingCalibrationHeight);
        m_pendingCalibrationHeight.reset();
        if (pending.previousOverride.has_value()) {
            if (const auto scopedKey = OverrideScope::MakeScopedKey(
                    pending.profileId,
                    pending.shoeKey);
                scopedKey.has_value()) {
                m_overrides[*scopedKey] = *pending.previousOverride;
            }
        }
        if (pending.restoreShapeFitSettings) {
            m_settings.shapeFitExperiment =
                pending.previousShapeFitExperiment;
            m_settings.clippingShapeFit =
                pending.previousClippingShapeFit;
            m_snapshot.clippingShapeFit =
                pending.previousClippingShapeFit;
            if (pending.hadPreviousShapeFitTuning &&
                pending.previousShapeFitTuning.has_value()) {
                m_shapeFitTuning[pending.shoeKey] =
                    *pending.previousShapeFitTuning;
                m_snapshot.clippingShapeFitStrength =
                    pending.previousShapeFitTuning
                        ->strength;
                m_snapshot.shapeFitTuningSaved = true;
            } else {
                m_shapeFitTuning.erase(pending.shoeKey);
                m_snapshot.shapeFitTuningSaved = false;
            }
            settingsRestored =
                SaveSettingsLocked() &&
                SaveShapeFitTuningLocked();
        }

        restoreAppliedState =
            CaseFoldAscii(m_snapshot.profileId) ==
                CaseFoldAscii(pending.profileId) &&
            CaseFoldAscii(m_snapshot.shoeKey) ==
                CaseFoldAscii(pending.shoeKey);
        ClearPreviewStateLocked();
        restoreChannels = std::move(pending.previousAppliedChannels);
        std::unordered_map<std::string, float> restoreValues;
        restoreValues.reserve(restoreChannels.size());
        for (const auto& channel : restoreChannels) {
            restoreValues[channel.name] = channel.value;
        }
        for (auto& channel : m_snapshot.channels) {
            if (!channel.managed) {
                continue;
            }
            if (const auto iter = restoreValues.find(channel.name);
                iter != restoreValues.end()) {
                channel.value = iter->second;
            }
        }
        if (m_snapshot.currentHasNoheel) {
            constexpr auto noheelName =
                std::string_view{kNoHeelMorph};
            for (const auto& channel : restoreChannels) {
                if (CaseFoldAscii(channel.name) ==
                    CaseFoldAscii(noheelName)) {
                    hasNoHeel = true;
                    noheel = channel.value;
                    break;
                }
            }
            m_snapshot.currentNoheel = noheel;
        }
        m_snapshot.previewStateStale = false;
    }

    if (!restoreAppliedState) {
        return true;
    }
    bool restored = false;
    if (auto* player = RE::PlayerCharacter::GetSingleton();
        player != nullptr) {
        restored = ApplyChannels(
            *player,
            restoreChannels,
            false,
            MorphWritePolicy::Intent::kNormal,
            false);
    }
    Clipping::Runtime::GetSingleton().SetFootReferenceState(
        hasNoHeel,
        noheel);
    return restored && settingsRestored;
}

void Manager::MarkPreviewSnapshotStaleLocked()
{
    m_preview.MarkSnapshotStale();
    m_snapshot.previewStateStale = true;
}

void Manager::PreviewChannel(std::string_view a_channel, float a_value)
{
    bool previewEnabled = false;
    {
        std::scoped_lock lock{m_mutex};
        if (m_snapshot.profileId.empty() || m_snapshot.stockingKey.empty()) {
            return;
        }
        const std::string scopeShoeKey =
            m_snapshot.shoeKey.empty() ?
            std::string{kBarefootScopeKey} :
            NormalizeFormKey(m_snapshot.shoeKey);
        const auto identity = PreviewScope::MakeIdentity(
            m_snapshot.profileId,
            scopeShoeKey);
        if (!identity.has_value()) {
            return;
        }
        if (!m_preview.SnapshotFresh()) {
            return;
        }
        auto* currentPreview = m_preview.GetMutable();
        if (currentPreview == nullptr ||
            !currentPreview->Matches(identity->profileId, identity->normalizedShoeKey)) {
            PreviewScope::State initial{*identity, {}, std::nullopt, {}};
            for (const auto& channel : m_snapshot.channels) {
                if (channel.managed) {
                    initial.restoreChannels[channel.name] = channel.value;
                }
            }
            m_preview.Set(std::move(initial));
            currentPreview = m_preview.GetMutable();
        }
        if (currentPreview == nullptr) {
            return;
        }
        currentPreview->channels[std::string{a_channel}] = a_value;

        auto iter = std::ranges::find_if(m_snapshot.channels, [&](const auto& item) {
            return CaseFoldAscii(item.name) == CaseFoldAscii(a_channel);
        });
        if (iter != m_snapshot.channels.end()) {
            iter->value = std::clamp(a_value, iter->min, iter->max);
            iter->managed = true;
        } else {
            m_snapshot.channels.push_back(MorphValue{std::string{a_channel}, -10.0F, 10.0F, a_value, true});
        }
        m_snapshot.previewActive = true;
        m_snapshot.previewValue = a_value;
        if (CaseFoldAscii(a_channel) == "noheel") {
            m_snapshot.currentHasNoheel = true;
            m_snapshot.currentNoheel = a_value;
        }
        previewEnabled = m_settings.realTimePreview;
    }
    if (previewEnabled) {
        RequestApply("reason.live_preview", false);
    }
}

void Manager::PreviewDefaultChannels()
{
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    bool hadPendingCalibration = false;
    {
        std::scoped_lock lock{m_mutex};
        hadPendingCalibration =
            m_pendingCalibrationHeight.has_value();
    }
    if (hadPendingCalibration &&
        !RollbackPendingCalibrationBeforeMeshRefresh()) {
        AppendActivity(Localization::Tr(
            "activity.auto_calibrate_rollback_failed"));
        return;
    }
    if (hadPendingCalibration) {
        Clipping::Runtime::GetSingleton()
            .ResetShapeFitSession();
    }
#endif
    bool previewEnabled = false;
    bool previewChanged = false;
    std::string defaultSource;
    std::size_t defaultCount = 0;
    {
        std::scoped_lock lock{m_mutex};
        if (m_snapshot.profileId.empty() ||
            m_snapshot.stockingKey.empty() ||
            m_snapshot.channels.empty()) {
            return;
        }
        std::vector<MorphValue> restoreChannels;
        restoreChannels.reserve(m_snapshot.channels.size());
        for (const auto& channel : m_snapshot.channels) {
            restoreChannels.push_back(MorphValue{
                channel.name,
                channel.min,
                channel.max,
                0.0F,
                true
            });
        }
        const std::string scopeShoeKey =
            m_snapshot.shoeKey.empty() ?
                std::string{kBarefootScopeKey} :
                NormalizeFormKey(m_snapshot.shoeKey);
        const auto identity = PreviewScope::MakeIdentity(
            m_snapshot.profileId,
            scopeShoeKey);
        if (!identity.has_value() ||
            !m_preview.SnapshotFresh()) {
            return;
        }
        auto* currentPreview = m_preview.GetMutable();
        if (currentPreview == nullptr ||
            !currentPreview->Matches(
                identity->profileId,
                identity->normalizedShoeKey)) {
            PreviewScope::State initial{
                *identity,
                {},
                std::nullopt,
                {}
            };
            for (const auto& channel : m_snapshot.channels) {
                if (channel.managed) {
                    initial.restoreChannels[channel.name] = channel.value;
                }
            }
            m_preview.Set(std::move(initial));
            currentPreview = m_preview.GetMutable();
        }
        if (currentPreview == nullptr) {
            return;
        }
        previewChanged = !m_snapshot.previewActive;
        for (const auto& defaultChannel : restoreChannels) {
            const auto previewIter =
                currentPreview->channels.find(defaultChannel.name);
            if (previewIter == currentPreview->channels.end() ||
                std::abs(previewIter->second -
                         defaultChannel.value) > 0.0005F) {
                previewChanged = true;
            }
            currentPreview->channels[defaultChannel.name] =
                defaultChannel.value;
            auto iter = std::ranges::find_if(
                m_snapshot.channels,
                [&](const auto& item) {
                    return CaseFoldAscii(item.name) ==
                           CaseFoldAscii(defaultChannel.name);
                });
            if (iter != m_snapshot.channels.end()) {
                iter->value = std::clamp(
                    defaultChannel.value,
                    iter->min,
                    iter->max);
                iter->managed = true;
            } else {
                m_snapshot.channels.push_back(defaultChannel);
            }
            if (CaseFoldAscii(defaultChannel.name) == "noheel") {
                m_snapshot.currentHasNoheel = true;
                m_snapshot.currentNoheel = defaultChannel.value;
            }
        }
        m_snapshot.previewActive = true;
        m_snapshot.previewValue =
            restoreChannels.front().value;
        defaultSource = "zero";
        defaultCount = restoreChannels.size();
        previewEnabled =
            previewChanged && m_settings.realTimePreview;
    }
    logger::debug(
        "[DefaultBaseline] source={} channels={} runtime_recompute=0",
        defaultSource.empty() ? "unknown" : defaultSource,
        defaultCount);
    if (previewEnabled) {
        RequestApply("reason.restore_default_preview", false);
    }
}

void Manager::CancelPreview()
{
    bool hadPreview = false;
    std::vector<MorphValue> restoreChannels;
    {
        std::scoped_lock lock{m_mutex};
        hadPreview = m_preview.HasState();
        if (hadPreview) {
            if (const auto* state = m_preview.Get(); state != nullptr) {
                for (const auto& [name, value] : state->restoreChannels) {
                    const auto iter = std::ranges::find_if(
                        m_snapshot.channels,
                        [&](const auto& channel) {
                            return CaseFoldAscii(channel.name) ==
                                   CaseFoldAscii(name);
                        });
                    const float minimum =
                        iter != m_snapshot.channels.end() ? iter->min : -10.0F;
                    const float maximum =
                        iter != m_snapshot.channels.end() ? iter->max : 10.0F;
                    restoreChannels.push_back(MorphValue{
                        name,
                        minimum,
                        maximum,
                        std::clamp(value, minimum, maximum),
                        true
                    });
                }
            }
            ClearPreviewLocked();
        }
    }
    if (hadPreview) {
        bool restoreQueued = false;
        if (!restoreChannels.empty()) {
            restoreQueued = true;
            QueueTask([this,
                       restoreChannels = std::move(restoreChannels)]() {
                if (auto* player = RE::PlayerCharacter::GetSingleton();
                    player != nullptr) {
                    ApplyChannels(
                        *player,
                        restoreChannels,
                        true,
                        MorphWritePolicy::Intent::kNormal,
                        false);
                }
                RequestApply("reason.cancel_preview", false);
            });
        }
        AppendActivity(Localization::Tr("activity.preview_cancelled"));
        if (!restoreQueued) {
            RequestApply("reason.cancel_preview", false);
        }
    }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    // IsItemActivated arms the freeze before a slider produces an edited
    // value. Closing the menu in that state creates no Preview state, so the
    // freeze must be disarmed even when hadPreview was false.
    Clipping::Runtime::GetSingleton().SetMorphPreviewActive(false);
#endif
}


void Manager::RegisterCurrent()
{
    Snapshot snapshot = GetSnapshot();
    if (snapshot.shoeKey.empty()) {
        AppendActivity(Localization::Tr("activity.register_failed.no_shoes"));
        return;
    }
    if (!snapshot.profileVerified || !snapshot.stockingApplicable) {
        AppendActivity(Localization::Tr("activity.register_failed.profile_unverified"));
        return;
    }
    if (snapshot.profileId.empty()) {
        AppendActivity(Localization::Tr("activity.save_failed.profile_missing"));
        return;
    }
    if (snapshot.previewStateStale) {
        AppendActivity(Localization::Tr("activity.preview_state_stale"));
        return;
    }

    bool previewEnabled = false;
    bool hasChannels = false;
    {
        std::scoped_lock lock{m_mutex};
        if (!m_preview.SnapshotFresh()) {
            return;
        }
        std::unordered_map<std::string, float> values;
        for (const auto& channel : m_snapshot.channels) {
            if (channel.managed) {
                values[channel.name] = channel.value;
            }
        }
        if (!values.empty()) {
            const auto identity = PreviewScope::MakeIdentity(
                m_snapshot.profileId,
                NormalizeFormKey(m_snapshot.shoeKey));
            if (!identity.has_value()) {
                return;
            }
            std::optional<float> heelElevation;
            if (m_snapshot.stockingApplicable) {
                heelElevation = m_snapshot.heelElevation;
            }
            auto restoreValues = values;
            m_preview.Set(PreviewScope::State{
                *identity,
                std::move(values),
                heelElevation,
                std::move(restoreValues),
            });
            m_snapshot.previewActive = true;
            previewEnabled = m_settings.realTimePreview;
            hasChannels = true;
        }
    }
    if (!hasChannels) {
        AppendActivity(Localization::Tr("activity.register_failed.no_channels"));
        return;
    }
    AppendActivity(Localization::Tr("activity.register_created"));
    if (previewEnabled) {
        RequestApply("reason.establish_calibration", true);
    }
}

void Manager::AutoFitCurrent(const int a_strength)
{
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    const auto strength = ClampShapeFitStrength(a_strength);
    QueueTask([this, strength]() {
        bool valid = false;
        bool saved = false;
        {
            std::scoped_lock lock{m_mutex};
            valid =
                m_snapshot.dataValid &&
                !m_snapshot.legacyConflict &&
                m_snapshot.profileVerified &&
                !m_snapshot.previewStateStale &&
                !m_snapshot.shoeKey.empty() &&
                !m_settings.safeUninstallMode &&
                strength > 0;
            if (valid) {
                const auto previousSettings = m_settings;
                const auto shoeKey =
                    CaseFoldAscii(NormalizeFormKey(m_snapshot.shoeKey));
                std::optional<ShapeFitTuning> previousTuning;
                if (const auto iter = m_shapeFitTuning.find(shoeKey);
                    iter != m_shapeFitTuning.end()) {
                    previousTuning = iter->second;
                }
                m_settings.shapeFitExperiment = true;
                m_settings.clippingShapeFit = true;
                m_shapeFitTuning[shoeKey] = ShapeFitTuning{
                    true,
                    strength
                };
                const auto tuningSaved = SaveShapeFitTuningLocked();
                const auto settingsSaved =
                    tuningSaved && SaveSettingsLocked();
                saved = tuningSaved && settingsSaved;
                if (saved) {
                    m_snapshot.clippingShapeFit = true;
                    m_snapshot.clippingShapeFitStrength = strength;
                    m_snapshot.shapeFitTuningSaved = true;
                } else {
                    m_settings = previousSettings;
                    if (previousTuning.has_value()) {
                        m_shapeFitTuning[shoeKey] = *previousTuning;
                    } else {
                        m_shapeFitTuning.erase(shoeKey);
                    }
                    (void)SaveSettingsLocked();
                    if (tuningSaved) {
                        (void)SaveShapeFitTuningLocked();
                    }
                }
            }
        }
        if (!valid) {
            AppendActivity(Localization::Tr("activity.auto_fit_unavailable"));
            return;
        }
        if (!saved) {
            AppendActivity(Localization::Tr(
                "activity.auto_fit_requested_save_failed"));
            return;
        }
        auto& runtime = Clipping::Runtime::GetSingleton();
        runtime.SetShapeFitTuning(true, strength);
        runtime.RequestShapeFitCalibration("auto_fit_requested");
        AppendActivity(
            Localization::Tr("activity.auto_fit_requested"));
    });
#else
    (void)a_strength;
    RegisterCurrent();
#endif
}

void Manager::AutoCalibrateCurrent()
{
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    constexpr auto strength = kUnknownShoeShapeFitStrengthDefault;
    QueueTask([this]() {
        const bool normalMorphWritesAllowed =
            NormalMorphWritesAllowed();
        auto& skee = SKEEIntegration::GetSingleton();
        const bool skeeAvailable = skee.IsAvailable();
        auto& runtime =
            Clipping::Runtime::GetSingleton();
        if (runtime.GetStatus().shapeFitState ==
            Clipping::ShapeFitState::pending) {
            AppendActivity(Localization::Tr(
                "activity.auto_calibrate_in_progress"));
            return;
        }
        std::uint64_t managerPendingTransaction = 0;
        {
            std::scoped_lock lock{m_mutex};
            if (m_pendingCalibrationHeight.has_value()) {
                managerPendingTransaction =
                    m_pendingCalibrationHeight->transactionId;
            }
        }
        const auto runtimePendingTransaction =
            runtime.PendingDeferredStockingMeshBaseTransaction();
        if (runtimePendingTransaction != 0 ||
            managerPendingTransaction != 0) {
            logger::warn(
                "Auto calibration found an unresolved transaction before start manager_transaction={} runtime_transaction={}",
                managerPendingTransaction,
                runtimePendingTransaction);
            bool restored = false;
            if (runtimePendingTransaction != 0 &&
                runtimePendingTransaction ==
                    managerPendingTransaction) {
                restored =
                    RollbackPendingCalibrationBeforeMeshRefresh();
            } else if (runtimePendingTransaction != 0 &&
                       managerPendingTransaction == 0) {
                restored =
                    runtime.RollbackDeferredStockingMeshBase(
                        runtimePendingTransaction,
                        "auto_calibrate_recover_runtime_transaction");
            }
            if (!restored) {
                {
                    std::scoped_lock lock{m_mutex};
                    m_snapshot.status = Localization::Tr(
                        "status.auto_calibrate_rollback_failed");
                }
                AppendActivity(Localization::Tr(
                    "activity.auto_calibrate_rollback_failed"));
                return;
            }
            runtime.ResetShapeFitSession();
        }
        bool hadPendingCalibration = false;
        {
            std::scoped_lock lock{m_mutex};
            hadPendingCalibration =
                m_pendingCalibrationHeight.has_value();
        }
        const auto rejectCalibrationPreflight =
            [&](const std::string_view a_activityKey) {
                if (!hadPendingCalibration)
                {
                    AppendActivity(
                        Localization::Tr(a_activityKey));
                    return;
                }
                runtime.RestoreActiveNow(
                    "auto_calibrate_preflight_failed");
                const auto restored =
                    RollbackPendingCalibrationBeforeMeshRefresh();
                runtime.ResetShapeFitSession();
                AppendActivity(Localization::Tr(
                    restored ?
                        a_activityKey :
                        "activity.auto_calibrate_rollback_failed"));
            };
        const auto preflightSnapshot =
            GetSnapshot();
        const auto preflightSettings =
            GetSettings();
        const auto preflightShoeKey =
            CaseFoldAscii(
                NormalizeFormKey(
                    preflightSnapshot.shoeKey));
        const auto preflightScopedKey =
            OverrideScope::MakeScopedKey(
                preflightSnapshot.profileId,
                preflightShoeKey);
        const bool preflightValid =
            preflightSnapshot.dataValid &&
            !preflightSnapshot.legacyConflict &&
            preflightSnapshot.stockingApplicable &&
            preflightSnapshot.profileVerified &&
            !preflightSnapshot.previewStateStale &&
            !preflightSnapshot.shoeKey.empty() &&
            preflightScopedKey.has_value() &&
            !preflightSettings.safeUninstallMode &&
            normalMorphWritesAllowed &&
            skeeAvailable;
        if (!preflightValid)
        {
            rejectCalibrationPreflight(
                "activity.auto_calibrate_unavailable");
            return;
        }
        auto baselineValidation =
            runtime.ValidateShapeFitBaseline(
                "auto_calibrate_preflight");
        if (!baselineValidation.hasUsableShapes)
        {
            logger::info(
                "Auto calibration preflight found no trusted Shape Fit baseline; attempting one controlled pristine recovery profile='{}' shoe='{}' shapes={} trusted={}",
                preflightSnapshot.profileId,
                preflightSnapshot.shoeKey,
                baselineValidation.shapes.size(),
                baselineValidation.trustedShapes);
            const auto recovery =
                runtime.RefreshCurrentStockingMesh(
                    "auto_calibrate_pristine_recovery",
                    Clipping::StockingMeshBaseCommitMode::immediate,
                    0,
                    true);
            if (recovery.complete)
            {
                baselineValidation =
                    runtime.ValidateShapeFitBaseline(
                        "auto_calibrate_preflight_after_pristine");
            }
            if (!baselineValidation.hasUsableShapes)
            {
                logger::warn(
                    "Auto calibration blocked before Morph/Override changes: no usable trusted Shape Fit baseline after controlled pristine recovery profile='{}' shoe='{}' shapes={} trusted={} recovery={}",
                    preflightSnapshot.profileId,
                    preflightSnapshot.shoeKey,
                    baselineValidation.shapes.size(),
                    baselineValidation.trustedShapes,
                    recovery.complete ?
                        "complete" :
                        "failed");
                rejectCalibrationPreflight(
                    "activity.auto_calibrate_clean_base_failed");
                return;
            }
        }
        bool valid = false;
        bool saved = false;
        std::string displayName;
        std::vector<MorphValue> clearedChannels;
        std::uint64_t autoCalibrationTransaction = 0;
        bool hasNoHeelBaseline = false;
        {
            std::scoped_lock lock{m_mutex};
            const auto normalizedShoeKey =
                CaseFoldAscii(NormalizeFormKey(m_snapshot.shoeKey));
            const auto scopedKey =
                OverrideScope::MakeScopedKey(
                    m_snapshot.profileId,
                    normalizedShoeKey);
            valid =
                m_snapshot.dataValid &&
                !m_snapshot.legacyConflict &&
                m_snapshot.stockingApplicable &&
                m_snapshot.profileVerified &&
                !m_snapshot.previewStateStale &&
                !m_snapshot.shoeKey.empty() &&
                scopedKey.has_value() &&
                !m_settings.safeUninstallMode &&
                normalMorphWritesAllowed &&
                skeeAvailable;
            if (valid)
            {
                displayName =
                    m_snapshot.shoeName.empty() ?
                        m_snapshot.shoeKey :
                        m_snapshot.shoeName;
                std::unordered_set<std::string> channelNames{
                    std::string{kNoHeelMorph}
                };
                for (const auto& [name, _] : m_lastApplied)
                    channelNames.insert(name);
                for (const auto& channel : m_snapshot.channels)
                {
                    if (channel.managed)
                        channelNames.insert(channel.name);
                }
                clearedChannels.reserve(channelNames.size());
                for (const auto& name : channelNames)
                {
                    clearedChannels.push_back(
                        MorphValue{
                            name,
                            0.0F,
                            0.0F,
                            0.0F,
                            true
                        });
                }
                std::vector<MorphValue> previousAppliedChannels;
                previousAppliedChannels.reserve(m_lastApplied.size());
                for (const auto& [name, value] : m_lastApplied)
                {
                    if (!std::isfinite(value))
                    {
                        continue;
                    }
                    previousAppliedChannels.push_back(
                        MorphValue{
                            name,
                            0.0F,
                            0.0F,
                            value,
                            true
                        });
                }

                const auto previousSettings = m_settings;
                std::optional<ShapeFitTuning> previousTuning;
                if (const auto iter =
                        m_shapeFitTuning.find(normalizedShoeKey);
                    iter != m_shapeFitTuning.end())
                {
                    previousTuning = iter->second;
                }

                PendingCalibrationHeight pending;
                pending.profileId = m_snapshot.profileId;
                pending.shoeKey = normalizedShoeKey;
                const auto existingPending =
                    m_pendingCalibrationHeight.has_value() &&
                    CaseFoldAscii(
                        m_pendingCalibrationHeight->profileId) ==
                        CaseFoldAscii(m_snapshot.profileId) &&
                    CaseFoldAscii(
                        m_pendingCalibrationHeight->shoeKey) ==
                        CaseFoldAscii(normalizedShoeKey);
                if (existingPending)
                {
                    pending = *m_pendingCalibrationHeight;
                }
                else
                {
                    if (const auto iter =
                            m_overrides.find(*scopedKey);
                        iter != m_overrides.end())
                    {
                        pending.previousOverride =
                            iter->second;
                    }

                    const auto identity =
                        PreviewScope::MakeIdentity(
                            m_snapshot.profileId,
                            normalizedShoeKey);
                    const auto* currentPreview =
                        m_preview.Get();
                    if (identity.has_value() &&
                        currentPreview != nullptr &&
                        currentPreview->Matches(
                            identity->profileId,
                            identity->normalizedShoeKey) &&
                        !currentPreview->channels.empty())
                    {
                        pending.channels =
                            currentPreview->channels;
                        pending.heelElevation =
                            currentPreview->heelElevation;
                    }
                    else if (
                        pending.previousOverride.has_value() &&
                        !pending.previousOverride
                             ->channels.empty())
                    {
                        pending.channels =
                            pending.previousOverride
                                ->channels;
                        pending.heelElevation =
                            pending.previousOverride
                                ->heelElevation;
                    }
                    else
                    {
                        for (const auto& channel :
                             m_snapshot.channels)
                        {
                            if (channel.managed &&
                                std::isfinite(
                                    channel.value))
                            {
                                pending.channels[
                                    channel.name] =
                                    channel.value;
                            }
                        }
                        if (m_snapshot.stockingApplicable)
                        {
                            pending.heelElevation =
                                m_snapshot.heelElevation;
                        }
                    }
                }
                if (!existingPending)
                {
                    pending.previousAppliedChannels =
                        std::move(previousAppliedChannels);
                    pending.restoreShapeFitSettings = true;
                    pending.previousShapeFitExperiment =
                        previousSettings.shapeFitExperiment;
                    pending.previousClippingShapeFit =
                        previousSettings.clippingShapeFit;
                    pending.hadPreviousShapeFitTuning =
                        previousTuning.has_value();
                    pending.previousShapeFitTuning =
                        previousTuning;
                }
                pending.transactionId =
                    ++m_autoCalibrationTransactionSequence;
                autoCalibrationTransaction =
                    pending.transactionId;

                const auto identity =
                    PreviewScope::MakeIdentity(
                        m_snapshot.profileId,
                        normalizedShoeKey);
                const auto* currentPreview =
                    m_preview.Get();
                if (identity.has_value() &&
                    currentPreview != nullptr &&
                    currentPreview->Matches(
                        identity->profileId,
                        identity->normalizedShoeKey) &&
                    !currentPreview->channels.empty())
                {
                    pending.channels =
                        currentPreview->channels;
                    pending.heelElevation =
                        currentPreview->heelElevation;
                }

                m_settings.shapeFitExperiment = true;
                m_settings.clippingShapeFit = true;
                m_shapeFitTuning[normalizedShoeKey] =
                    ShapeFitTuning{ true, strength };

                const auto tuningSaved = SaveShapeFitTuningLocked();
                const auto settingsSaved =
                    tuningSaved && SaveSettingsLocked();
                saved = tuningSaved && settingsSaved;
                if (saved)
                {
                    m_snapshot.clippingShapeFit = true;
                    m_snapshot.clippingShapeFitStrength = strength;
                    m_snapshot.shapeFitTuningSaved = true;
                    m_pendingCalibrationHeight =
                        std::move(pending);
                    m_overrides.erase(*scopedKey);
                    ClearPreviewStateLocked();
                    for (auto& channel :
                         m_snapshot.channels)
                    {
                        if (channel.managed &&
                            channelNames.contains(channel.name))
                        {
                            channel.value = 0.0F;
                        }
                    }
                    if (m_snapshot.currentHasNoheel)
                    {
                        m_snapshot.currentNoheel = 0.0F;
                    }
                    m_snapshot.previewStateStale = false;
                    m_snapshot.status = Localization::Tr(
                        "status.auto_calibrate_preparing");
                    hasNoHeelBaseline =
                        m_snapshot.currentHasNoheel;
                }
                else
                {
                    m_settings = previousSettings;
                    if (previousTuning.has_value())
                    {
                        m_shapeFitTuning[normalizedShoeKey] =
                            *previousTuning;
                    }
                    else
                    {
                        m_shapeFitTuning.erase(normalizedShoeKey);
                    }
                    (void)SaveSettingsLocked();
                    if (tuningSaved)
                    {
                        (void)SaveShapeFitTuningLocked();
                    }
                }
            }
        }

        if (!valid)
        {
            rejectCalibrationPreflight(
                "activity.auto_calibrate_unavailable");
            return;
        }
        if (!saved)
        {
            rejectCalibrationPreflight(
                "activity.auto_fit_requested_save_failed");
            return;
        }

        const auto refreshResult =
            runtime.RefreshCurrentStockingMesh(
                "auto_calibrate_clean_base",
                Clipping::StockingMeshBaseCommitMode::deferred,
                autoCalibrationTransaction);
        if (!refreshResult.complete)
        {
            const auto restored =
                RollbackPendingCalibrationBeforeMeshRefresh();
            runtime.ResetShapeFitSession();
            AppendActivity(Localization::Tr(
                restored ?
                    "activity.auto_calibrate_clean_base_failed" :
                    "activity.auto_calibrate_rollback_failed"));
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (player != nullptr)
        {
            const auto cleared =
                ApplyChannels(
                *player,
                clearedChannels,
                false,
                MorphWritePolicy::Intent::kNormal,
                false);
            if (!cleared) {
                const auto restored =
                    RollbackPendingCalibrationBeforeMeshRefresh();
                runtime.ResetShapeFitSession();
                AppendActivity(Localization::Tr(
                    restored ?
                        "activity.auto_calibrate_morph_clear_failed" :
                        "activity.auto_calibrate_rollback_failed"));
                return;
            }
        } else {
            const auto restored =
                RollbackPendingCalibrationBeforeMeshRefresh();
            runtime.ResetShapeFitSession();
            AppendActivity(Localization::Tr(
                restored ?
                    "activity.auto_calibrate_morph_clear_failed" :
                    "activity.auto_calibrate_rollback_failed"));
            return;
        }
        runtime.SetFootReferenceState(
            hasNoHeelBaseline,
            0.0F);
        runtime.SetShapeFitTuning(true, strength, false);
        if (!skee.QueueModelUpdate(
                *player,
                true,
                false,
                autoCalibrationTransaction)) {
            const auto restored =
                RollbackPendingCalibrationBeforeMeshRefresh();
            runtime.ResetShapeFitSession();
            AppendActivity(Localization::Tr(
                restored ?
                    "activity.auto_calibrate_clean_base_failed" :
                    "activity.auto_calibrate_rollback_failed"));
            return;
        }
        AppendActivity(Localization::Format(
            "activity.auto_calibrate_requested",
            displayName));
    });
#else
    RegisterCurrent();
#endif
}

void Manager::OnAutoCalibrationResolved(
    const std::uint64_t a_transactionId,
    const bool a_succeeded,
    const std::string_view a_reason)
{
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    std::vector<MorphValue> restoreChannels;
    bool hasNoHeel = false;
    float noheel = 0.0F;
    bool settingsRestored = true;
    auto& runtime =
        Clipping::Runtime::GetSingleton();
    std::string failureReason{a_reason};
    {
        std::scoped_lock lock{m_mutex};
        if (!m_pendingCalibrationHeight.has_value() ||
            m_pendingCalibrationHeight->transactionId !=
                a_transactionId)
        {
            return;
        }
    }
    if (a_succeeded)
    {
        if (runtime.CommitDeferredStockingMeshBase(
                a_transactionId,
                "auto_calibrate_completed"))
        {
            std::scoped_lock lock{m_mutex};
            if (m_pendingCalibrationHeight.has_value() &&
                m_pendingCalibrationHeight->transactionId ==
                    a_transactionId)
            {
                m_pendingCalibrationHeight->transactionId = 0;
            }
            return;
        }
        failureReason =
            "geometry_baseline_commit_failed";
        if (!runtime.RollbackDeferredStockingMeshBase(
                a_transactionId,
                "auto_calibrate_commit_failed"))
        {
            {
                std::scoped_lock lock{m_mutex};
                if (m_pendingCalibrationHeight.has_value() &&
                    m_pendingCalibrationHeight->transactionId ==
                        a_transactionId)
                {
                    m_snapshot.status =
                        Localization::Tr(
                            "status.auto_calibrate_rollback_failed");
                }
            }
            AppendActivity(Localization::Tr(
                "activity.auto_calibrate_rollback_failed"));
            return;
        }
    } else if (!runtime.RollbackDeferredStockingMeshBase(
                   a_transactionId,
                   "auto_calibrate_failed"))
    {
        {
            std::scoped_lock lock{m_mutex};
            if (m_pendingCalibrationHeight.has_value() &&
                m_pendingCalibrationHeight->transactionId ==
                    a_transactionId)
            {
                m_snapshot.status =
                    Localization::Tr(
                        "status.auto_calibrate_rollback_failed");
            }
        }
        AppendActivity(Localization::Tr(
            "activity.auto_calibrate_rollback_failed"));
        return;
    }
    {
        std::scoped_lock lock{m_mutex};
        if (!m_pendingCalibrationHeight.has_value() ||
            m_pendingCalibrationHeight->transactionId !=
                a_transactionId)
        {
            return;
        }

        auto pending =
            std::move(*m_pendingCalibrationHeight);
        m_pendingCalibrationHeight.reset();
        if (pending.previousOverride.has_value())
        {
            if (const auto scopedKey =
                    OverrideScope::MakeScopedKey(
                        pending.profileId,
                        pending.shoeKey);
                scopedKey.has_value())
            {
                m_overrides[*scopedKey] =
                    *pending.previousOverride;
            }
        }
        if (pending.restoreShapeFitSettings)
        {
            m_settings.shapeFitExperiment =
                pending.previousShapeFitExperiment;
            m_settings.clippingShapeFit =
                pending.previousClippingShapeFit;
            m_snapshot.clippingShapeFit =
                pending.previousClippingShapeFit;
            if (pending.hadPreviousShapeFitTuning &&
                pending.previousShapeFitTuning.has_value())
            {
                m_shapeFitTuning[pending.shoeKey] =
                    *pending.previousShapeFitTuning;
                m_snapshot.clippingShapeFitStrength =
                    pending.previousShapeFitTuning
                        ->strength;
                m_snapshot.shapeFitTuningSaved = true;
            }
            else
            {
                m_shapeFitTuning.erase(
                    pending.shoeKey);
                m_snapshot.shapeFitTuningSaved = false;
            }
            settingsRestored =
                SaveSettingsLocked() &&
                SaveShapeFitTuningLocked();
        }

        ClearPreviewStateLocked();
        restoreChannels =
            std::move(pending.previousAppliedChannels);
        std::unordered_map<std::string, float> restoreValues;
        restoreValues.reserve(restoreChannels.size());
        for (const auto& channel : restoreChannels)
        {
            restoreValues[channel.name] =
                channel.value;
        }
        for (auto& channel : m_snapshot.channels)
        {
            if (!channel.managed)
            {
                continue;
            }
            if (const auto iter =
                    restoreValues.find(channel.name);
                iter != restoreValues.end())
            {
                channel.value = iter->second;
            }
        }
        if (m_snapshot.currentHasNoheel)
        {
            constexpr auto noheelName =
                std::string_view{kNoHeelMorph};
            for (const auto& channel :
                 restoreChannels)
            {
                if (CaseFoldAscii(channel.name) ==
                    CaseFoldAscii(noheelName))
                {
                    hasNoHeel = true;
                    noheel = channel.value;
                    break;
                }
            }
            m_snapshot.currentNoheel = noheel;
        }
        m_snapshot.previewStateStale = false;
        m_snapshot.status = Localization::Tr(
            "status.auto_calibrate_failed_restored");
    }

    bool morphRestored = false;
    if (auto* player =
            RE::PlayerCharacter::GetSingleton();
        player != nullptr)
    {
        morphRestored = ApplyChannels(
            *player,
            restoreChannels,
            false,
            MorphWritePolicy::Intent::kNormal,
            false);
    }
    const bool rollbackSucceeded =
        morphRestored && settingsRestored;
    if (!rollbackSucceeded) {
        std::scoped_lock lock{m_mutex};
        m_snapshot.status =
            Localization::Tr(
                "status.auto_calibrate_rollback_failed");
    }
    runtime.SetFootReferenceState(
        hasNoHeel,
        noheel);
    runtime.RequestEvaluation(
        "auto_calibrate_rollback");
    AppendActivity(Localization::Format(
        rollbackSucceeded ?
            "activity.auto_calibrate_failed_restored" :
            "activity.auto_calibrate_rollback_failed",
        failureReason));
#else
    (void)a_transactionId;
    (void)a_succeeded;
    (void)a_reason;
#endif
}

auto Manager::SaveCurrent(
    const std::optional<int> a_shapeFitStrength) -> std::uint64_t
{
    const auto requestId = m_saveRequestSequence.fetch_add(1U) + 1U;
    if (SKSE::GetTaskInterface() == nullptr) {
        m_saveSucceeded.store(false, std::memory_order_release);
        m_saveCompletedSequence.store(
            requestId,
            std::memory_order_release);
        return requestId;
    }
    const auto requestedShapeFitStrength =
        a_shapeFitStrength.has_value() ?
            std::optional<int>{ClampShapeFitStrength(
                *a_shapeFitStrength)} :
            std::nullopt;
    QueueTask([this, requestId, requestedShapeFitStrength]() {
        bool succeeded = false;
        [&]() {
        if (!NormalMorphWritesAllowed()) {
            AppendActivity(Localization::Tr("activity.feature_blocked.candidate_runtime"));
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (player == nullptr) {
            AppendActivity(Localization::Tr("activity.save_failed.player_missing"));
            return;
        }

        auto* shoes = player->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kFeet);
        const auto identity = MakeArmorIdentity(shoes);
        const auto stockingIdentity = MakeArmorIdentity(
            player->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kCalves));
        const bool barefoot = identity.normalizedKey.empty();

        CosAdaptive::Settings settings;
        std::vector<StockingProfile> profiles;
        {
            std::scoped_lock lock{m_mutex};
            settings = m_settings;
            profiles.reserve(m_profiles.size());
            for (const auto& [_, profile] : m_profiles) {
                profiles.push_back(profile);
            }
        }

        const auto currentProfile =
            ResolveCurrentProfile(*player, profiles, settings);
        if (settings.safeUninstallMode ||
            currentProfile.profile == nullptr ||
            currentProfile.ambiguous ||
            currentProfile.profile->verificationStatus != "verified") {
            AppendActivity(Localization::Tr("activity.save_failed.profile_unconfirmed"));
            return;
        }
        const auto currentProfileId = currentProfile.profile->id;
        const auto currentStockingIdentity =
            currentProfile.matchedStocking.value_or(stockingIdentity);

        const Snapshot snapshot = GetSnapshot();
        if (snapshot.profileId.empty()) {
            AppendActivity(Localization::Tr("activity.save_failed.profile_missing"));
            return;
        }
        if (snapshot.previewStateStale) {
            AppendActivity(Localization::Tr("activity.preview_state_stale"));
            return;
        }
        if (CaseFoldAscii(snapshot.profileId) != CaseFoldAscii(currentProfileId)) {
            AppendActivity(Localization::Tr("activity.save_failed.preview_scope_changed"));
            return;
        }
        if (barefoot) {
            if (!snapshot.shoeKey.empty() ||
                snapshot.stockingKey.empty() ||
                currentStockingIdentity.normalizedKey.empty() ||
                NormalizeFormKey(snapshot.stockingKey) !=
                    currentStockingIdentity.normalizedKey ||
                !snapshot.profileVerified) {
                AppendActivity(Localization::Tr("activity.save_failed.preview_scope_changed"));
                return;
            }

            std::unordered_map<std::string, float> channels;
            bool previewMatches = false;
            {
                std::scoped_lock lock{m_mutex};
                const auto* matchingPreview = m_preview.ResolveForSave(
                    currentProfileId,
                    kBarefootScopeKey,
                    snapshot.profileId,
                    kBarefootScopeKey);
                if (matchingPreview != nullptr) {
                    channels = matchingPreview->channels;
                    previewMatches = true;
                }
            }
            if (!previewMatches) {
                AppendActivity(Localization::Tr("activity.save_failed.preview_scope_changed"));
                return;
            }
            if (channels.empty()) {
                AppendActivity(Localization::Tr("activity.save_failed.no_channels"));
                return;
            }

            BarefootAngle record{
                currentProfileId,
                currentStockingIdentity.key,
                channels
            };
            const auto recordKey = BarefootAngleRecordKey(
                record.profileId,
                record.stockingKey);
            bool saved = false;
            {
                std::scoped_lock lock{m_mutex};
                std::optional<BarefootAngle> previous;
                if (const auto iter = m_barefootAngles.find(recordKey);
                    iter != m_barefootAngles.end()) {
                    previous = iter->second;
                }
                m_barefootAngles[recordKey] = record;
                saved = SaveBarefootAngleLocked();
                if (saved) {
                    m_snapshot.barefootTuningSaved = true;
                    ClearPreviewLocked();
                } else if (previous.has_value()) {
                    m_barefootAngles[recordKey] = std::move(*previous);
                } else {
                    m_barefootAngles.erase(recordKey);
                }
            }
            AppendActivity(saved ?
                Localization::Format(
                    "activity.saved_barefoot_angle",
                    currentStockingIdentity.name.empty() ?
                        currentStockingIdentity.key :
                        currentStockingIdentity.name,
                    record.profileId,
                    record.channels.size()) :
                Localization::Tr("activity.save_barefoot_angle_failed"));
            if (saved) {
                succeeded = true;
                RequestApply("reason.apply_after_save", true);
            }
            return;
        }
        if (NormalizeFormKey(snapshot.shoeKey) != identity.normalizedKey) {
            AppendActivity(Localization::Tr("activity.save_failed.preview_scope_changed"));
            return;
        }

        std::optional<ShapeFitTuning> previousShapeFit;
        bool shapeFitSaved = !requestedShapeFitStrength.has_value();
        if (requestedShapeFitStrength.has_value()) {
            std::scoped_lock lock{m_mutex};
            if (const auto iter =
                    m_shapeFitTuning.find(identity.normalizedKey);
                iter != m_shapeFitTuning.end()) {
                previousShapeFit = iter->second;
            }
            const auto enabled = *requestedShapeFitStrength > 0;
            m_shapeFitTuning[identity.normalizedKey] = ShapeFitTuning{
                enabled,
                *requestedShapeFitStrength
            };
            shapeFitSaved = SaveShapeFitTuningLocked();
            if (shapeFitSaved) {
                m_snapshot.clippingShapeFit = enabled;
                m_snapshot.clippingShapeFitStrength =
                    *requestedShapeFitStrength;
                m_snapshot.shapeFitTuningSaved = true;
            } else if (previousShapeFit.has_value()) {
                m_shapeFitTuning[identity.normalizedKey] =
                    *previousShapeFit;
            } else {
                m_shapeFitTuning.erase(identity.normalizedKey);
            }
        }
        if (!shapeFitSaved) {
            AppendActivity(Localization::Format(
                "activity.shape_fit_tuning_save_failed",
                Localization::Tr(
                    *requestedShapeFitStrength > 0 ?
                        "common.yes" :
                        "common.no"),
                *requestedShapeFitStrength));
            return;
        }
        if (requestedShapeFitStrength.has_value()) {
            AppendActivity(Localization::Format(
                "activity.shape_fit_tuning_changed",
                Localization::Tr(
                    *requestedShapeFitStrength > 0 ?
                        "common.yes" :
                        "common.no"),
                *requestedShapeFitStrength));
        }

        std::unordered_map<std::string, float> channels;
        std::optional<float> heelElevation;
        bool previewMatches = false;
        {
            std::scoped_lock lock{m_mutex};
            const auto* matchingPreview = m_preview.ResolveForSave(
                currentProfileId,
                identity.normalizedKey,
                snapshot.profileId,
                snapshot.shoeKey);
            if (matchingPreview != nullptr) {
                channels = matchingPreview->channels;
                heelElevation = matchingPreview->heelElevation;
                previewMatches = true;
            }
            else if (
                m_pendingCalibrationHeight.has_value() &&
                CaseFoldAscii(
                    m_pendingCalibrationHeight->profileId) ==
                    CaseFoldAscii(currentProfileId) &&
                CaseFoldAscii(
                    m_pendingCalibrationHeight->shoeKey) ==
                    CaseFoldAscii(identity.normalizedKey))
            {
                channels =
                    m_pendingCalibrationHeight->channels;
                heelElevation =
                    m_pendingCalibrationHeight->heelElevation;
                previewMatches = !channels.empty();
            }
        }
        const bool morphRequested =
            previewMatches && !channels.empty();
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        const auto shapeFitRuntimeStatus =
            Clipping::Runtime::GetSingleton()
                .GetStatus();
        const bool shapeFitSavePending =
            shapeFitRuntimeStatus.shapeFitSavePending;
        const bool pendingShapeFitMatchesRequest =
            shapeFitSavePending &&
            (!requestedShapeFitStrength.has_value() ||
             shapeFitRuntimeStatus
                     .shapeFitSavePendingStrength ==
                 *requestedShapeFitStrength);
#endif
        if (!morphRequested) {
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
            if (pendingShapeFitMatchesRequest) {
                succeeded =
                    Clipping::Runtime::GetSingleton()
                        .CommitPendingShapeFitResult(
                            currentProfileId,
                            currentStockingIdentity
                                .normalizedKey,
                            identity.normalizedKey);
                AppendActivity(Localization::Format(
                    succeeded ?
                        "activity.shape_fit_result_saved" :
                        "activity.shape_fit_result_save_failed",
                    identity.name.empty() ?
                        identity.editorId :
                        identity.name));
                if (succeeded) {
                    {
                        std::scoped_lock lock{m_mutex};
                        if (m_pendingCalibrationHeight.has_value() &&
                            CaseFoldAscii(
                                m_pendingCalibrationHeight
                                    ->profileId) ==
                                CaseFoldAscii(currentProfileId) &&
                            CaseFoldAscii(
                                m_pendingCalibrationHeight
                                    ->shoeKey) ==
                                CaseFoldAscii(
                                    identity.normalizedKey)) {
                            m_pendingCalibrationHeight.reset();
                        }
                    }
                }
                return;
            }
#endif
            if (requestedShapeFitStrength.has_value()) {
                succeeded = true;
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
                auto& runtime =
                    Clipping::Runtime::GetSingleton();
                runtime.SetShapeFitTuning(
                    *requestedShapeFitStrength > 0,
                    *requestedShapeFitStrength);
                runtime.RequestShapeFitCalibration(
                    "unified_save");
#endif
                return;
            }
            AppendActivity(Localization::Tr(
                previewMatches ?
                    "activity.save_failed.no_channels" :
                    "activity.save_failed.preview_scope_changed"));
            return;
        }

        ShoeOverride record;
        record.key = identity.key;
        record.normalizedKey = identity.normalizedKey;
        record.plugin = identity.plugin;
        record.localFormId = identity.localFormId;
        record.editorId = identity.editorId;
        record.name = identity.name.empty() ? identity.editorId : identity.name;
        {
            std::scoped_lock lock{m_mutex};
            record.mode = m_baselineShoes.contains(identity.normalizedKey)
                              ? "manual_override"
                              : "registered_external";
        }
        record.profileId = currentProfileId;
        record.channels = channels;
        if (const auto noheel = channels.find(std::string{kNoHeelMorph}); noheel != channels.end()) {
            record.noheel = noheel->second;
        }
        record.heelElevation = heelElevation;
        record.armaModels = identity.models;
        record.enabled = true;
        record.updatedAt = NowUtc();
        const auto scopedKey =
            OverrideScope::MakeScopedKey(record.profileId, record.normalizedKey);
        if (!scopedKey.has_value()) {
            AppendActivity(Localization::Tr("activity.save_failed.profile_missing"));
            return;
        }

        bool saved = false;
        {
            std::scoped_lock lock{m_mutex};
            std::optional<ShoeOverride> previous;
            if (const auto iter = m_overrides.find(*scopedKey); iter != m_overrides.end()) {
                previous = iter->second;
            }
            m_overrides[*scopedKey] = record;
            saved = SaveOverridesLocked();
            if (saved) {
                ClearPreviewLocked();
                if (m_pendingCalibrationHeight.has_value() &&
                    CaseFoldAscii(
                        m_pendingCalibrationHeight->profileId) ==
                        CaseFoldAscii(currentProfileId) &&
                    CaseFoldAscii(
                        m_pendingCalibrationHeight->shoeKey) ==
                        CaseFoldAscii(identity.normalizedKey)) {
                    m_pendingCalibrationHeight.reset();
                }
            } else if (previous.has_value()) {
                m_overrides[*scopedKey] = std::move(*previous);
            } else {
                m_overrides.erase(*scopedKey);
            }
        }

        if (!saved && requestedShapeFitStrength.has_value()) {
            std::scoped_lock lock{m_mutex};
            if (previousShapeFit.has_value()) {
                m_shapeFitTuning[identity.normalizedKey] =
                    *previousShapeFit;
            } else {
                m_shapeFitTuning.erase(identity.normalizedKey);
            }
            const auto rollbackSaved = SaveShapeFitTuningLocked();
            m_snapshot.clippingShapeFit = snapshot.clippingShapeFit;
            m_snapshot.clippingShapeFitStrength =
                snapshot.clippingShapeFitStrength;
            if (!rollbackSaved) {
                logger::warn(
                    "shape-fit tuning rollback failed after morph save failure");
            }
        }

        if (saved) {
            AppendActivity(Localization::Format(
                "activity.saved_override",
                record.name,
                record.profileId.empty()
                    ? Localization::Tr("common.auto")
                    : record.profileId,
                record.heelElevation.value_or(0.0F),
                record.channels.size()));
        } else {
            AppendActivity(Localization::Tr("activity.save_override_failed"));
        }
        if (saved) {
            bool shapeFitCommitted = false;
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
            if (pendingShapeFitMatchesRequest) {
                if (!Clipping::Runtime::GetSingleton()
                         .CommitPendingShapeFitResult(
                             currentProfileId,
                             currentStockingIdentity
                                 .normalizedKey,
                             identity.normalizedKey))
                {
                    AppendActivity(Localization::Tr(
                        "activity.shape_fit_result_save_failed"));
                    return;
                }
                AppendActivity(Localization::Format(
                    "activity.shape_fit_result_saved",
                    identity.name.empty() ?
                        identity.editorId :
                        identity.name));
                shapeFitCommitted = true;
            }
            else if (requestedShapeFitStrength.has_value()) {
                auto& runtime =
                    Clipping::Runtime::GetSingleton();
                runtime.SetShapeFitTuning(
                    *requestedShapeFitStrength > 0,
                    *requestedShapeFitStrength);
                runtime.RequestShapeFitCalibration(
                    "unified_save");
            }
#endif
            succeeded = true;
            if (!shapeFitCommitted) {
                RequestApply("reason.apply_after_save", true);
            }
        }
        }();
        m_saveSucceeded.store(succeeded, std::memory_order_release);
        m_saveCompletedSequence.store(
            requestId,
            std::memory_order_release);
    });
    return requestId;
}

auto Manager::GetSaveResult(
    const std::uint64_t a_requestId,
    bool& a_succeeded) const -> bool
{
    if (a_requestId == 0) {
        a_succeeded = false;
        return false;
    }
    const auto completed =
        m_saveCompletedSequence.load(std::memory_order_acquire);
    if (completed < a_requestId) {
        a_succeeded = false;
        return false;
    }
    a_succeeded =
        m_saveSucceeded.load(std::memory_order_acquire);
    return true;
}

void Manager::RestoreBuiltin()
{
    const auto snapshot = GetSnapshot();
    if (snapshot.shoeKey.empty()) {
        AppendActivity(Localization::Tr("activity.restore_failed.no_shoes"));
        return;
    }
    RestoreOverride(snapshot.shoeKey);
}

void Manager::RestoreOverride(std::string_view a_key)
{
    if (!NormalMorphWritesAllowed()) {
        AppendActivity(Localization::Tr("activity.feature_blocked.candidate_runtime"));
        return;
    }
    const auto normalizedKey = NormalizeFormKey(a_key);
    if (normalizedKey.empty()) {
        AppendActivity(Localization::Tr("activity.restore_failed.formkey_empty"));
        return;
    }
    const auto profileId = GetSnapshot().profileId;
    if (profileId.empty()) {
        AppendActivity(Localization::Tr("activity.save_failed.profile_missing"));
        return;
    }
    const auto scopedKey = OverrideScope::MakeScopedKey(profileId, normalizedKey);
    if (!scopedKey.has_value()) {
        AppendActivity(Localization::Tr("activity.restore_failed.formkey_empty"));
        return;
    }

    QueueTask([this,
               profileId,
               normalizedKey,
               scopedKey = *scopedKey,
               displayKey = std::string{a_key}]() {
        bool changed = false;
        bool saved = true;
        bool builtIn = false;
        std::string displayName = displayKey;
        {
            std::scoped_lock lock{m_mutex};
            builtIn = m_baselineShoes.contains(normalizedKey);
            std::optional<ShoeOverride> previousOverride;
            std::optional<PendingCalibrationHeight>
                previousPending;
            if (m_pendingCalibrationHeight.has_value() &&
                CaseFoldAscii(
                    m_pendingCalibrationHeight->profileId) ==
                    CaseFoldAscii(profileId) &&
                CaseFoldAscii(
                    m_pendingCalibrationHeight->shoeKey) ==
                    CaseFoldAscii(normalizedKey)) {
                previousPending =
                    std::move(*m_pendingCalibrationHeight);
                m_pendingCalibrationHeight.reset();
                changed = true;
            }
            if (const auto iter = m_overrides.find(scopedKey); iter != m_overrides.end()) {
                previousOverride = iter->second;
                displayName =
                    previousOverride->name.empty() ?
                        displayKey :
                        previousOverride->name;
                m_overrides.erase(iter);
                changed = true;
            }
            if (changed) {
                saved = SaveOverridesLocked();
                if (!saved) {
                    if (previousOverride.has_value()) {
                        m_overrides[scopedKey] =
                            std::move(*previousOverride);
                    }
                    if (previousPending.has_value()) {
                        m_pendingCalibrationHeight =
                            std::move(*previousPending);
                    }
                }
            }
            const auto* currentPreview = m_preview.Get();
            if (currentPreview != nullptr &&
                currentPreview->Matches(profileId, normalizedKey)) {
                ClearPreviewLocked();
            }
        }

        if (!saved) {
            AppendActivity(Localization::Format(
                "activity.restore_write_failed",
                displayName));
        } else if (builtIn) {
            AppendActivity(Localization::Format(
                changed ? "activity.restored_builtin" : "activity.no_override_builtin",
                displayName));
        } else if (changed) {
            AppendActivity(Localization::Format("activity.deleted_external", displayName));
        } else {
            AppendActivity(Localization::Format("activity.no_player_data", displayName));
        }
        RequestApply("reason.restore_or_delete_override", true);
    });
}

void Manager::DeleteOverride()
{
    RestoreBuiltin();
}

void Manager::DeleteShoeData(std::string_view a_key)
{
    const auto profileId = GetSnapshot().profileId;
    const auto normalizedKey = NormalizeFormKey(a_key);
    const auto scopedKey =
        OverrideScope::MakeScopedKey(profileId, normalizedKey);
    if (profileId.empty() ||
        normalizedKey.empty() ||
        !scopedKey.has_value()) {
        AppendActivity(Localization::Tr(
            "activity.shoe_data_delete_failed"));
        return;
    }
    QueueTask([this,
               profileId,
               normalizedKey,
               scopedKey = *scopedKey,
               displayKey = std::string{a_key}]() {
        std::optional<ShoeOverride> previousOverride;
        std::optional<ShapeFitTuning> previousShapeFit;
        std::optional<ClippingTuning> previousClipping;
        std::optional<PendingCalibrationHeight>
            previousPendingCalibration;
        bool overrideTouched = false;
        bool shapeFitTouched = false;
        bool clippingTouched = false;
        bool pendingCalibrationTouched = false;
        bool managerChanged = false;
        bool saved = true;
        std::string displayName = displayKey;
        {
            std::scoped_lock lock{m_mutex};
            if (const auto iter = m_overrides.find(scopedKey);
                iter != m_overrides.end()) {
                previousOverride = iter->second;
                if (!previousOverride->name.empty()) {
                    displayName = previousOverride->name;
                }
            }
            if (const auto iter =
                    m_shapeFitTuning.find(normalizedKey);
                iter != m_shapeFitTuning.end()) {
                previousShapeFit = iter->second;
            }
            if (const auto iter =
                    m_clippingTuning.find(normalizedKey);
                iter != m_clippingTuning.end()) {
                previousClipping = iter->second;
            }
            if (m_pendingCalibrationHeight.has_value() &&
                CaseFoldAscii(
                    m_pendingCalibrationHeight->profileId) ==
                    CaseFoldAscii(profileId) &&
                CaseFoldAscii(
                    m_pendingCalibrationHeight->shoeKey) ==
                    CaseFoldAscii(normalizedKey)) {
                previousPendingCalibration =
                    *m_pendingCalibrationHeight;
                m_pendingCalibrationHeight.reset();
                pendingCalibrationTouched = true;
                managerChanged = true;
            }
            managerChanged =
                managerChanged ||
                previousOverride.has_value() ||
                previousShapeFit.has_value() ||
                previousClipping.has_value();
            if (managerChanged) {
                overrideTouched =
                    m_overrides.erase(scopedKey) != 0;
                shapeFitTouched =
                    m_shapeFitTuning.erase(normalizedKey) != 0;
                clippingTouched =
                    m_clippingTuning.erase(normalizedKey) != 0;
                const auto overridesSaved =
                    !overrideTouched ||
                    SaveOverridesLocked();
                const auto shapeFitSaved =
                    !shapeFitTouched ||
                    SaveShapeFitTuningLocked();
                const auto clippingSaved =
                    !clippingTouched ||
                    SaveClippingTuningLocked();
                saved =
                    overridesSaved &&
                    shapeFitSaved &&
                    clippingSaved;
                if (!saved) {
                    if (previousOverride.has_value()) {
                        m_overrides[scopedKey] =
                            *previousOverride;
                    } else {
                        m_overrides.erase(scopedKey);
                    }
                    if (previousShapeFit.has_value()) {
                        m_shapeFitTuning[normalizedKey] =
                            *previousShapeFit;
                    } else {
                        m_shapeFitTuning.erase(normalizedKey);
                    }
                    if (previousClipping.has_value()) {
                        m_clippingTuning[normalizedKey] =
                            *previousClipping;
                    } else {
                        m_clippingTuning.erase(normalizedKey);
                    }
                    if (pendingCalibrationTouched &&
                        previousPendingCalibration.has_value()) {
                        m_pendingCalibrationHeight =
                            previousPendingCalibration;
                    }
                }
            }
        }
        auto restoreManagerState = [&]() {
            bool rollbackSaved = true;
            {
                std::scoped_lock lock{m_mutex};
                if (previousOverride.has_value()) {
                    m_overrides[scopedKey] =
                        *previousOverride;
                } else {
                    m_overrides.erase(scopedKey);
                }
                if (previousShapeFit.has_value()) {
                    m_shapeFitTuning[normalizedKey] =
                        *previousShapeFit;
                } else {
                    m_shapeFitTuning.erase(normalizedKey);
                }
                if (previousClipping.has_value()) {
                    m_clippingTuning[normalizedKey] =
                        *previousClipping;
                } else {
                    m_clippingTuning.erase(normalizedKey);
                }
                if (pendingCalibrationTouched &&
                    previousPendingCalibration.has_value()) {
                    m_pendingCalibrationHeight =
                        previousPendingCalibration;
                } else if (pendingCalibrationTouched) {
                    m_pendingCalibrationHeight.reset();
                }
                if (overrideTouched) {
                    rollbackSaved =
                        SaveOverridesLocked() &&
                        rollbackSaved;
                }
                if (shapeFitTouched) {
                    rollbackSaved =
                        SaveShapeFitTuningLocked() &&
                        rollbackSaved;
                }
                if (clippingTouched) {
                    rollbackSaved =
                        SaveClippingTuningLocked() &&
                        rollbackSaved;
                }
            }
            return rollbackSaved;
        };
        if (!saved) {
            const auto rollbackSaved =
                restoreManagerState();
            if (!rollbackSaved) {
                logger::error(
                    "shoe-data delete persistence rollback was incomplete profile='{}' shoe='{}'",
                    profileId,
                    normalizedKey);
            }
        }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        if (saved) {
            const auto runtimeDelete =
                Clipping::Runtime::GetSingleton()
                    .DeletePersistedShoeData(
                        profileId,
                        normalizedKey);
            if (!runtimeDelete.succeeded) {
                logger::error(
                    "unified shoe delete failed in the experiment store profile='{}' shoe='{}': {}",
                    profileId,
                    normalizedKey,
                    runtimeDelete.message);
                if (managerChanged &&
                    !restoreManagerState()) {
                    logger::error(
                        "manager data rollback after experiment-store failure was incomplete profile='{}' shoe='{}'",
                        profileId,
                        normalizedKey);
                }
                saved = false;
            } else {
                managerChanged =
                    managerChanged ||
                    runtimeDelete.changed;
            }
        }
#endif
        if (saved && managerChanged) {
            const auto* preview = m_preview.Get();
            if (preview != nullptr &&
                preview->Matches(profileId, normalizedKey)) {
                ClearPreviewLocked();
            }
        }
        if (managerChanged && saved) {
            RequestApply(
                "reason.shoe_data_deleted",
                true);
        }
        AppendActivity(Localization::Format(
            !saved ?
                "activity.shoe_data_delete_failed" :
                (managerChanged ?
                     "activity.shoe_data_deleted" :
                     "activity.shoe_data_not_found"),
            displayName));
    });
}

void Manager::ForceApply()
{
    RequestApply("reason.refresh_foot_angle", true);
}

void Manager::RefreshStockingMesh()
{
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
    QueueTask([this]() {
        bool hadPendingCalibration = false;
        {
            std::scoped_lock lock{m_mutex};
            hadPendingCalibration =
                m_pendingCalibrationHeight.has_value();
        }
        if (hadPendingCalibration &&
            !RollbackPendingCalibrationBeforeMeshRefresh()) {
            AppendActivity(Localization::Tr(
                "activity.auto_calibrate_rollback_failed"));
            return;
        }
        if (hadPendingCalibration) {
            Clipping::Runtime::GetSingleton()
                .ResetShapeFitSession();
        }
        const auto refreshResult =
            Clipping::Runtime::GetSingleton()
                .RefreshCurrentStockingMesh(
                    "manual_refresh",
                    Clipping::StockingMeshBaseCommitMode::immediate,
                    0,
                    true);
        const auto refreshActivity =
            !refreshResult.complete ?
                "activity.stocking_mesh_refresh_failed" :
                (refreshResult.restoredPristineShapes != 0 ?
                     "activity.stocking_mesh_pristine_restored" :
                     "activity.stocking_mesh_refreshed");
        AppendActivity(Localization::Tr(refreshActivity));
        RequestApply(
            "reason.stocking_mesh_refreshed",
            false);
    });
#endif
}

void Manager::SetSetting(SettingId a_setting, bool a_value)
{
    QueueTask([this, a_setting, a_value]() {
        Settings previousSettings;
        bool saved = false;
        {
            std::scoped_lock lock{m_mutex};
            previousSettings = m_settings;
            switch (a_setting) {
                case SettingId::kRealTimePreview:
                    m_settings.realTimePreview = a_value;
                    break;
                case SettingId::kUserOverrides:
                    m_settings.userOverrides = a_value;
                    break;
                case SettingId::kBuiltInData:
                    m_settings.builtInData = a_value;
                    break;
                case SettingId::kDebugLogging:
                    m_settings.debugLogging = a_value;
                    if (auto loggerPtr = spdlog::default_logger(); loggerPtr) {
                        loggerPtr->set_level(a_value ? spdlog::level::debug : spdlog::level::info);
                    }
                    break;
                case SettingId::kShapeFitExperiment:
                    m_settings.shapeFitExperiment = a_value;
                    break;
                case SettingId::kClippingExperiment:
                    m_settings.clippingExperiment = a_value;
                    break;
                case SettingId::kLanguage:
                case SettingId::kPreferredProfile:
                case SettingId::kUnknownShoeStrategy:
                    break;
            }
            saved = SaveSettingsLocked();
            if (!saved) {
                m_settings = previousSettings;
                if (a_setting == SettingId::kDebugLogging) {
                    if (auto loggerPtr = spdlog::default_logger(); loggerPtr) {
                        loggerPtr->set_level(
                            previousSettings.debugLogging ?
                                spdlog::level::debug :
                                spdlog::level::info);
                    }
                }
            }
        }
        AppendActivity(Localization::Tr(
            saved ? "activity.settings_saved"
                  : "activity.settings_save_failed"));
        if (!saved) {
            return;
        }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        if (a_setting == SettingId::kShapeFitExperiment &&
            !a_value) {
            auto& runtime =
                Clipping::Runtime::GetSingleton();
            bool hadPendingCalibration = false;
            {
                std::scoped_lock lock{m_mutex};
                hadPendingCalibration =
                    m_pendingCalibrationHeight.has_value();
            }
            if (hadPendingCalibration &&
                !RollbackPendingCalibrationBeforeMeshRefresh()) {
                AppendActivity(Localization::Tr(
                    "activity.auto_calibrate_rollback_failed"));
                return;
            }
            runtime.ResetShapeFitSession();
        }
#endif
        RequestApply("reason.settings_changed");
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        if (a_setting == SettingId::kShapeFitExperiment ||
            a_setting == SettingId::kClippingExperiment) {
            Clipping::Runtime::GetSingleton().RequestEvaluation(
                a_value ? "feature_enabled_in_menu" : "feature_disabled_in_menu");
        } else {
            Clipping::Runtime::GetSingleton().RequestEvaluation("settings_changed");
        }
#endif
    });
}

void Manager::SetClippingTuning(
    const std::string_view a_shoeKey,
    const int a_surfaceStrength,
    const int a_toeStrength,
    const bool a_islandCleanup)
{
    const auto shoeKey = CaseFoldAscii(NormalizeFormKey(a_shoeKey));
    if (shoeKey.empty()) {
        return;
    }
    const auto surfaceStrength = ClampClippingStrength(a_surfaceStrength);
    const auto toeStrength = ClampClippingStrength(a_toeStrength);
    QueueTask([this,
               shoeKey,
               surfaceStrength,
               toeStrength,
               a_islandCleanup]() {
        bool saved = false;
        bool currentShoe = false;
        {
            std::scoped_lock lock{m_mutex};
            std::optional<ClippingTuning> previous;
            if (const auto iter = m_clippingTuning.find(shoeKey);
                iter != m_clippingTuning.end()) {
                previous = iter->second;
            }
            ClippingTuning tuning{
                surfaceStrength,
                toeStrength,
                a_islandCleanup,
                m_snapshot.clippingShapeFit,
                m_snapshot.clippingShapeFitStrength,
                kUnknownShoeClippingSurfaceCurveVersion
            };
            if (const auto iter = m_clippingTuning.find(shoeKey);
                iter != m_clippingTuning.end()) {
                tuning.fitShape = iter->second.fitShape;
                tuning.fitStrength = iter->second.fitStrength;
            }
            m_clippingTuning[shoeKey] = tuning;
            saved = SaveClippingTuningLocked();
            if (saved &&
                CaseFoldAscii(NormalizeFormKey(m_snapshot.shoeKey)) == shoeKey) {
                m_snapshot.clippingSurfaceStrength = surfaceStrength;
                m_snapshot.clippingToeStrength = toeStrength;
                m_snapshot.clippingIslandCleanup = a_islandCleanup;
                m_snapshot.clippingSurfaceCurveVersion =
                    kUnknownShoeClippingSurfaceCurveVersion;
                m_snapshot.clippingTuningSaved = true;
                currentShoe = true;
            } else if (!saved) {
                if (previous.has_value()) {
                    m_clippingTuning[shoeKey] = std::move(*previous);
                } else {
                    m_clippingTuning.erase(shoeKey);
                }
            }
        }
        const auto islandCleanupLabel = Localization::Tr(
            a_islandCleanup ? "common.yes" : "common.no");
        AppendActivity(Localization::Format(
            saved ? "activity.clipping_tuning_changed"
                  : "activity.clipping_tuning_save_failed",
            surfaceStrength,
            toeStrength,
            islandCleanupLabel));
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        if (currentShoe &&
            CanWriteNormalMorphs()) {
            auto& runtime = Clipping::Runtime::GetSingleton();
            runtime.SetTuning(
                surfaceStrength,
                toeStrength,
                a_islandCleanup,
                kUnknownShoeClippingSurfaceCurveVersion);
            runtime.RequestEvaluation("clipping_tuning_changed");
        }
#endif
    });
}

void Manager::SetShapeFitTuning(
    const std::string_view a_shoeKey,
    const bool a_enabled,
    const int a_strength)
{
    const auto shoeKey = CaseFoldAscii(NormalizeFormKey(a_shoeKey));
    if (shoeKey.empty()) {
        return;
    }
    const auto strength = ClampShapeFitStrength(a_strength);
    const bool effectiveEnabled = a_enabled && strength > 0;
    QueueTask([this, shoeKey, effectiveEnabled, strength]() {
        bool saved = false;
        bool currentShoe = false;
        {
            std::scoped_lock lock{m_mutex};
            std::optional<ShapeFitTuning> previous;
            if (const auto iter = m_shapeFitTuning.find(shoeKey);
                iter != m_shapeFitTuning.end()) {
                previous = iter->second;
            }
            m_shapeFitTuning[shoeKey] = ShapeFitTuning{
                effectiveEnabled,
                strength
            };
            saved = SaveShapeFitTuningLocked();
            if (saved &&
                CaseFoldAscii(NormalizeFormKey(m_snapshot.shoeKey)) == shoeKey) {
                m_snapshot.clippingShapeFit = effectiveEnabled;
                m_snapshot.clippingShapeFitStrength = strength;
                m_snapshot.shapeFitTuningSaved = true;
                currentShoe = true;
            } else if (!saved) {
                if (previous.has_value()) {
                    m_shapeFitTuning[shoeKey] = std::move(*previous);
                } else {
                    m_shapeFitTuning.erase(shoeKey);
                }
            }
        }
        const auto enabledLabel = Localization::Tr(
            effectiveEnabled ? "common.yes" : "common.no");
        AppendActivity(Localization::Format(
            saved ? "activity.shape_fit_tuning_changed"
                  : "activity.shape_fit_tuning_save_failed",
            enabledLabel,
            strength));
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        if (currentShoe &&
            CanWriteNormalMorphs()) {
            auto& runtime = Clipping::Runtime::GetSingleton();
            runtime.SetShapeFitTuning(effectiveEnabled, strength);
            runtime.RequestShapeFitCalibration(
                "shape_fit_tuning_changed");
        }
#endif
    });
}

void Manager::SetLanguage(std::string_view a_language)
{
    const std::string language{a_language};
    QueueTask([this, language]() {
        bool saved = false;
        {
            std::scoped_lock lock{m_mutex};
            m_settings.language = language;
            saved = SaveSettingsLocked();
        }
        AppendActivity(Localization::Format(
            saved ? "activity.language_changed" : "activity.language_changed_save_failed",
            language));
    });
}

void Manager::SetPreferredProfile(std::string_view a_profileId)
{
    const std::string preferred{a_profileId};
    QueueTask([this, preferred]() {
        Settings previousSettings;
        bool saved = false;
        {
            std::scoped_lock lock{m_mutex};
            previousSettings = m_settings;
            m_settings.preferredProfile = preferred;
            saved = SaveSettingsLocked();
            if (!saved) {
                m_settings = previousSettings;
            } else {
                ClearPreviewLocked();
            }
        }
        const auto selection = preferred.empty() ? Localization::Tr("common.auto")
                                                 : std::format("{}", preferred);
        AppendActivity(Localization::Format(
            saved ? "activity.profile_changed"
                  : "activity.profile_changed_save_failed",
            selection));
        if (!saved) {
            return;
        }
        RequestApply("reason.profile_changed");
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        Clipping::Runtime::GetSingleton().RequestEvaluation("profile_changed");
#endif
    });
}

void Manager::SetUnknownShoeStrategy(UnknownShoeStrategy a_strategy)
{
    QueueTask([this, a_strategy]() {
        Settings previousSettings;
        bool saved = false;
        {
            std::scoped_lock lock{m_mutex};
            previousSettings = m_settings;
            m_settings.unknownShoeStrategy = a_strategy;
            saved = SaveSettingsLocked();
            if (!saved) {
                m_settings = previousSettings;
            }
        }
        AppendActivity(Localization::Format(
            saved ? "activity.strategy_changed"
                  : "activity.strategy_changed_save_failed",
            UnknownShoeStrategyDisplay(a_strategy)));
        if (!saved) {
            return;
        }
        RequestApply("reason.strategy_changed");
    });
}

void Manager::ReloadProfiles()
{
    QueueTask([this]() {
        {
            std::scoped_lock lock{m_mutex};
            LoadProfiles();
        }
        AppendActivity(Localization::Format(
            "activity.profiles_reloaded",
            m_profiles.size(),
            m_profileErrorCount));
        RequestApply("reason.profiles_reloaded");
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        Clipping::Runtime::GetSingleton().RequestEvaluation("profiles_reloaded");
#endif
    });
}

void Manager::SafeUninstall()
{
    QueueTask([this]() {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (player == nullptr) {
            AppendActivity(Localization::Tr("activity.safe_uninstall_failed_player"));
            return;
        }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        auto& runtime =
            Clipping::Runtime::GetSingleton();
        (void)RollbackPendingCalibrationBeforeMeshRefresh();
        runtime.ResetShapeFitSession();
        runtime.RestoreNow("safe_uninstall");
#endif

        std::unordered_set<std::string> morphNames{std::string{kNoHeelMorph}};
        RuntimePolicy::Decision runtimePolicy;
        {
            std::scoped_lock lock{m_mutex};
            runtimePolicy = m_runtimePolicy;
            for (const auto& [name, _] : m_lastApplied) {
                morphNames.insert(name);
            }
            for (const auto& [_, entry] : m_appliedChannelLedger) {
                morphNames.insert(entry.name);
            }
            for (const auto& channel : m_snapshot.channels) {
                if (channel.managed) {
                    morphNames.insert(channel.name);
                }
            }
        }

        auto& skee = SKEEIntegration::GetSingleton();
        const bool skeeAvailable = skee.IsAvailable();
        bool persistentCleanupSucceeded = false;
        const auto cleanupOutcome = MorphWritePolicy::ExecuteSafeCleanup(
            runtimePolicy,
            [&]() {
                std::scoped_lock lock{m_mutex};
                m_settings.safeUninstallMode = true;
                ClearPreviewLocked();
                return SaveSettingsLocked();
            },
            [&]() {
                const auto cleanup =
                    runtime.ClearPersistedExperimentData();
                persistentCleanupSucceeded =
                    cleanup.succeeded;
                if (!cleanup.succeeded)
                {
                    logger::error(
                        "Safe uninstall stopped before morph cleanup because plugin-owned experiment data could not be cleared: {}",
                        cleanup.message);
                    return;
                }
                runtime.CloseMaskPainter();
                if (!skeeAvailable) {
                    return;
                }
                for (const auto& name : morphNames) {
                    skee.SetAbsolute(*player, name, 0.0F);
                }
                if (!skee.QueueModelUpdate(*player)) {
                    logger::error(
                        "Safe uninstall could not queue the final Morph model update");
                }
            });

        if (cleanupOutcome != MorphWritePolicy::SafeCleanupOutcome::kExecuted) {
            if (cleanupOutcome ==
                MorphWritePolicy::SafeCleanupOutcome::kPersistenceFailed) {
                logger::error(
                    "Safe uninstall aborted before morph cleanup because settings.ini could not be persisted");
            } else {
                logger::error(
                    "Safe uninstall morph cleanup was blocked by the runtime policy");
            }
            AppendActivity(Localization::Tr("activity.safe_uninstall_aborted"));
            return;
        }
        if (!persistentCleanupSucceeded)
        {
            {
                std::scoped_lock lock{m_mutex};
                m_snapshot.status =
                    Localization::Tr(
                        "status.safe_uninstall.persistence_failed");
                m_snapshot.reason =
                    Localization::Tr(
                        "resolution.reason.safe_cleanup_failed");
            }
            AppendActivity(Localization::Tr(
                "activity.safe_uninstall_cleanup_failed"));
            return;
        }

        {
            std::scoped_lock lock{m_mutex};
            m_lastApplied.clear();
            m_snapshot.previewActive = false;
            m_snapshot.currentHasNoheel = false;
            m_snapshot.currentNoheel = 0.0F;
            m_snapshot.channels.clear();
            m_snapshot.stockingApplicable = false;
            m_snapshot.profileId.clear();
            m_snapshot.profileName.clear();
            m_preview.MarkSnapshotFresh();
            m_snapshot.previewStateStale = false;
            m_snapshot.source = "safe-uninstall";
            m_snapshot.sourceDetail = Localization::Tr("common.paused");
            m_snapshot.reason = Localization::Tr("resolution.reason.safe_cleaned");
            m_snapshot.appliedChannelLedgerCount = m_appliedChannelLedger.size();
            m_snapshot.status =
                skeeAvailable
                    ? Localization::Tr("status.safe_uninstall.complete")
                    : Localization::Tr("status.safe_uninstall.skee_unavailable");
        }

        AppendActivity(Localization::Format(
            "activity.safe_uninstall_result",
            morphNames.size(),
            Localization::Tr(
                skeeAvailable ? "common.available" : "common.unavailable"),
            Localization::Tr("common.saved")));
    });
}

void Manager::ResumeAutomaticAdaptation()
{
    QueueTask([this]() {
        Settings previousSettings;
        bool settingsSaved = false;
        {
            std::scoped_lock lock{m_mutex};
            previousSettings = m_settings;
            m_settings.safeUninstallMode = false;
            settingsSaved = SaveSettingsLocked();
            if (!settingsSaved) {
                m_settings = previousSettings;
            }
        }
        AppendActivity(Localization::Tr(
            settingsSaved ? "activity.resume_auto"
                          : "activity.resume_auto_save_failed"));
        if (!settingsSaved) {
            return;
        }
        RequestApply("reason.resume_auto");
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        Clipping::Runtime::GetSingleton().RequestEvaluation("resume_auto");
#endif
    });
}

void Manager::OpenConfigDirectory() const
{
    std::error_code ec;
    const auto absolute = fs::absolute(ConfigDirectory(), ec);
    if (ec) {
        logger::error("Could not resolve config directory: {}", ec.message());
        return;
    }

    fs::create_directories(absolute, ec);
    if (ec) {
        logger::error(
            "Could not create config directory '{}': {}",
            absolute.string(),
            ec.message());
        return;
    }
    const auto physical = ResolvePhysicalDirectoryPath(absolute);
    const auto launchPath =
        physical.empty() ? absolute : physical;
    if (!fs::is_directory(launchPath, ec) || ec) {
        logger::error(
            "Config directory '{}' is not a physical directory (virtual '{}', error '{}')",
            launchPath.string(),
            absolute.string(),
            ec ? ec.message() : "not a directory");
        return;
    }
    logger::info(
        "Opening config directory virtual='{}' physical='{}'",
        absolute.string(),
        launchPath.string());
    const auto result = reinterpret_cast<std::intptr_t>(
        ::ShellExecuteW(nullptr, L"open", launchPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (result <= 32) {
        logger::error("ShellExecuteW failed to open '{}' (code {})", launchPath.string(), result);
    }
}

}  // namespace CosAdaptive
