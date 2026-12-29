/*
 * Adjustable Pantyhose
 * Copyright (C) 2026 Cos Adaptive Pantyhose contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#pragma once

#include "OverrideScope.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace CosAdaptive::PendingCalibrationRestore {

constexpr std::uint64_t kCalibrationOwnerBit =
    std::uint64_t{1} << 63;
constexpr float kOwnershipTolerance = 0.00001F;

enum class ChannelRestoreAction {
    kNotOwned,
    kRestore,
    kUnreadable,
};

enum class FlatReferenceCaptureAction {
    kCapture,
    kManagedChannelMissing,
    kOwnerMismatch,
    kValueUnreadable,
    kValueMismatch,
};

struct ChannelRestoreDecision {
    ChannelRestoreAction action{
        ChannelRestoreAction::kNotOwned};
    float target = 0.0F;
};

struct PendingPersistenceRetention {
    bool retainOverride{true};
    bool retainChannels{true};
    bool retainShapeFitTuning{true};
};

struct SnapshotPlan {
    bool restoreSnapshot{};
    std::unordered_map<std::string, float> channelValues;
    std::optional<float> noheel;
};

[[nodiscard]] constexpr auto OwnerTokenForSession(
    const std::uint64_t a_sessionId) noexcept
    -> std::uint64_t
{
    return a_sessionId == 0 ?
               0 :
               kCalibrationOwnerBit | a_sessionId;
}

[[nodiscard]] constexpr auto ShouldRollbackPendingGeometry(
    const std::uint64_t a_transactionId,
    const bool a_deferredGeometryRolledBack) noexcept -> bool
{
    return a_transactionId != 0 &&
           !a_deferredGeometryRolledBack;
}

[[nodiscard]] constexpr auto CanApplyProfileTargetChange(
    const bool a_hadPending,
    const bool a_pendingSettlementSucceeded) noexcept -> bool
{
    return !a_hadPending ||
           a_pendingSettlementSucceeded;
}

[[nodiscard]] constexpr auto RetainAfterExplicitPersistence(
    const bool a_overridePersisted,
    const bool a_shapeFitTuningPersisted) noexcept
    -> PendingPersistenceRetention
{
    return {
        .retainOverride = !a_overridePersisted,
        .retainChannels = !a_overridePersisted,
        .retainShapeFitTuning =
            !a_shapeFitTuningPersisted
    };
}

template <class Value>
[[nodiscard]] constexpr auto PersistedValueForRollback(
    const std::optional<Value>& a_memoryValue,
    const std::optional<Value>& a_pendingValue)
    -> std::optional<Value>
{
    return a_memoryValue.has_value() ?
               a_memoryValue :
               a_pendingValue;
}

[[nodiscard]] inline auto EquipmentIdentityMatches(
    const std::string_view a_currentProfile,
    const std::string_view a_currentShoe,
    const std::string_view a_currentStocking,
    const std::string_view a_pendingProfile,
    const std::string_view a_pendingShoe,
    const std::string_view a_pendingStocking) noexcept -> bool
{
    if (a_currentProfile.empty() ||
        a_currentShoe.empty() ||
        a_currentStocking.empty() ||
        a_pendingProfile.empty() ||
        a_pendingShoe.empty() ||
        a_pendingStocking.empty()) {
        return false;
    }
    return OverrideScope::FoldAscii(a_currentProfile) ==
               OverrideScope::FoldAscii(a_pendingProfile) &&
           OverrideScope::FoldAscii(a_currentShoe) ==
               OverrideScope::FoldAscii(a_pendingShoe) &&
           OverrideScope::FoldAscii(a_currentStocking) ==
               OverrideScope::FoldAscii(a_pendingStocking);
}

[[nodiscard]] inline auto TransactionIdentityMatches(
    const std::string_view a_currentProfile,
    const std::string_view a_currentShoe,
    const std::string_view a_currentStocking,
    const std::uint64_t a_currentSessionId,
    const std::uint64_t a_currentTransactionId,
    const std::uint64_t a_currentCaptureRequest,
    const std::string_view a_pendingProfile,
    const std::string_view a_pendingShoe,
    const std::string_view a_pendingStocking,
    const std::uint64_t a_pendingSessionId,
    const std::uint64_t a_pendingTransactionId,
    const std::uint64_t a_pendingCaptureRequest) noexcept
    -> bool
{
    return a_currentSessionId != 0 &&
           a_currentSessionId == a_pendingSessionId &&
           a_currentTransactionId ==
               a_pendingTransactionId &&
           a_currentCaptureRequest ==
               a_pendingCaptureRequest &&
           EquipmentIdentityMatches(
               a_currentProfile,
               a_currentShoe,
               a_currentStocking,
               a_pendingProfile,
               a_pendingShoe,
               a_pendingStocking);
}

[[nodiscard]] inline auto DecideChannelRestore(
    const std::uint64_t a_currentOwner,
    const std::uint64_t a_transactionOwner,
    const float a_temporaryValue,
    const std::optional<float> a_previousValue,
    const std::optional<float> a_currentValue) noexcept
    -> ChannelRestoreDecision
{
    if (a_transactionOwner == 0 ||
        a_currentOwner != a_transactionOwner) {
        return {};
    }
    if (!a_currentValue.has_value() ||
        !std::isfinite(*a_currentValue)) {
        return {
            ChannelRestoreAction::kUnreadable,
            0.0F
        };
    }

    const float restoreTarget =
        a_previousValue.value_or(0.0F);
    if (std::abs(*a_currentValue -
                 a_temporaryValue) <
            kOwnershipTolerance ||
        std::abs(*a_currentValue -
                 restoreTarget) <
            kOwnershipTolerance) {
        return {
            ChannelRestoreAction::kRestore,
            restoreTarget
        };
    }
    return {};
}

[[nodiscard]] inline auto DecideFlatReferenceCapture(
    const bool a_hasManagedChannel,
    const std::uint64_t a_currentOwner,
    const std::uint64_t a_expectedOwner,
    const float a_targetValue,
    const std::optional<float> a_currentValue) noexcept
    -> FlatReferenceCaptureAction
{
    if (!a_hasManagedChannel) {
        return FlatReferenceCaptureAction::
            kManagedChannelMissing;
    }
    if (a_expectedOwner == 0 ||
        a_currentOwner != a_expectedOwner) {
        return FlatReferenceCaptureAction::
            kOwnerMismatch;
    }
    if (!a_currentValue.has_value() ||
        !std::isfinite(*a_currentValue) ||
        !std::isfinite(a_targetValue)) {
        return FlatReferenceCaptureAction::
            kValueUnreadable;
    }
    if (std::abs(*a_currentValue -
                 a_targetValue) >
        kOwnershipTolerance) {
        return FlatReferenceCaptureAction::
            kValueMismatch;
    }
    return FlatReferenceCaptureAction::kCapture;
}

template <class Value>
[[nodiscard]] constexpr auto CanRestoreOwnedValue(
    const Value& a_current,
    const Value& a_applied,
    const Value& a_previous) noexcept -> bool
{
    return a_current == a_applied &&
           a_current != a_previous;
}

template <class Map, class Key>
[[nodiscard]] constexpr auto CanRestoreMissingEntry(
    const Map& a_current,
    const Key& a_key) noexcept -> bool
{
    return !a_current.contains(a_key);
}

template <class ChannelRange>
[[nodiscard]] auto BuildSnapshotPlan(
    const std::string_view a_currentProfile,
    const std::string_view a_currentShoe,
    const std::string_view a_currentStocking,
    const std::string_view a_pendingProfile,
    const std::string_view a_pendingShoe,
    const std::string_view a_pendingStocking,
    const ChannelRange& a_previousChannels) -> SnapshotPlan
{
    SnapshotPlan plan;
    plan.restoreSnapshot = EquipmentIdentityMatches(
        a_currentProfile,
        a_currentShoe,
        a_currentStocking,
        a_pendingProfile,
        a_pendingShoe,
        a_pendingStocking);
    if (!plan.restoreSnapshot) {
        return plan;
    }

    for (const auto& channel : a_previousChannels) {
        plan.channelValues[channel.name] = channel.value;
        if (OverrideScope::FoldAscii(channel.name) ==
            OverrideScope::FoldAscii("NoHeel")) {
            plan.noheel = channel.value;
        }
    }
    return plan;
}

[[nodiscard]] inline auto CanCommitPendingRestore(
    const SnapshotPlan& a_plan,
    const bool a_modelUpdateQueued,
    const bool a_settingsRestored,
    const bool a_transactionStillCurrent) noexcept
    -> bool
{
    return a_transactionStillCurrent &&
           a_settingsRestored &&
           (!a_plan.restoreSnapshot || a_modelUpdateQueued);
}

}  // namespace CosAdaptive::PendingCalibrationRestore
