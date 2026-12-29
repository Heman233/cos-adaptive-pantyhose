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

#include "RuntimePolicy.h"

#include <string_view>
#include <type_traits>
#include <utility>

namespace CosAdaptive::MorphWritePolicy {

enum class Intent {
    kNormal,
    kSafeCleanup,
};

enum class CommitOutcome {
    kBlocked,
    kLedgerFailed,
    kModelUpdateFailed,
    kCommitted,
};

struct CommitFailurePresentation {
    std::string_view statusKey;
    bool appendRuntimeSuffix{};
};

[[nodiscard]] constexpr auto DescribeCommitFailure(
    const CommitOutcome a_outcome,
    const RuntimePolicy::SupportTier a_tier) noexcept
    -> CommitFailurePresentation
{
    const bool appendRuntimeSuffix =
        a_tier == RuntimePolicy::SupportTier::
                      kCandidateInitOnly;
    switch (a_outcome) {
    case CommitOutcome::kBlocked:
        return {
            "status.apply.morph_write_blocked",
            appendRuntimeSuffix
        };
    case CommitOutcome::kLedgerFailed:
        return {
            "status.ledger_write_failed",
            false
        };
    case CommitOutcome::kModelUpdateFailed:
        return {
            "status.apply.morph_update_failed",
            false
        };
    case CommitOutcome::kCommitted:
        return {};
    }
    return {};
}

enum class SafeCleanupOutcome {
    kBlocked,
    kPersistenceFailed,
    kExecuted,
};

[[nodiscard]] constexpr auto Allows(const RuntimePolicy::Decision& a_decision,
                                    Intent a_intent) noexcept -> bool
{
    if (!a_decision.allowLoad) {
        return false;
    }
    if (a_decision.tier == RuntimePolicy::SupportTier::kVerifiedMorph ||
        a_decision.tier == RuntimePolicy::SupportTier::kStaticCompatible) {
        return true;
    }
    return a_intent == Intent::kSafeCleanup &&
           a_decision.tier == RuntimePolicy::SupportTier::kCandidateInitOnly;
}

template <class LedgerWriter, class MorphWriter>
auto ExecuteChannelCommit(const RuntimePolicy::Decision& a_decision,
                          Intent a_intent,
                          LedgerWriter&& a_ledgerWriter,
                          MorphWriter&& a_morphWriter) -> CommitOutcome
{
    if (!Allows(a_decision, a_intent)) {
        return CommitOutcome::kBlocked;
    }
    if (!std::forward<LedgerWriter>(a_ledgerWriter)()) {
        return CommitOutcome::kLedgerFailed;
    }
    if constexpr (std::is_same_v<
                      std::remove_cvref_t<
                          decltype(std::forward<MorphWriter>(
                              a_morphWriter)())>,
                      bool>) {
        return std::forward<MorphWriter>(a_morphWriter)() ?
                   CommitOutcome::kCommitted :
                   CommitOutcome::kModelUpdateFailed;
    } else {
        std::forward<MorphWriter>(a_morphWriter)();
        return CommitOutcome::kCommitted;
    }
}

template <class PendingWriter, class CleanupWriter>
auto ExecuteSafeCleanup(const RuntimePolicy::Decision& a_decision,
                        PendingWriter&& a_pendingWriter,
                        CleanupWriter&& a_cleanupWriter) -> SafeCleanupOutcome
{
    if (!Allows(a_decision, Intent::kSafeCleanup)) {
        return SafeCleanupOutcome::kBlocked;
    }
    if (!std::forward<PendingWriter>(a_pendingWriter)()) {
        return SafeCleanupOutcome::kPersistenceFailed;
    }
    std::forward<CleanupWriter>(a_cleanupWriter)();
    return SafeCleanupOutcome::kExecuted;
}

}  // namespace CosAdaptive::MorphWritePolicy
