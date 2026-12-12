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

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace CosAdaptive::ProfileSelection {

enum class Status {
    kNone,
    kSelected,
    kAmbiguous,
};

struct Candidate {
    std::string_view id;
    bool matches = false;
    int specificity = 0;
    int priority = 0;
    std::vector<std::string_view> channelNames;
};

struct Result {
    Status status = Status::kNone;
    std::size_t index = 0;
    bool preferredFallback = false;
};

[[nodiscard]] inline auto ChannelsOverlap(const Candidate& a_lhs,
                                          const Candidate& a_rhs) -> bool
{
    for (const auto left : a_lhs.channelNames) {
        for (const auto right : a_rhs.channelNames) {
            if (OverrideScope::FoldAscii(left) == OverrideScope::FoldAscii(right)) {
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] auto Select(std::span<const Candidate> a_candidates,
                          std::string_view a_preferredProfileId) -> Result
{
    Result result;
    if (!a_preferredProfileId.empty()) {
        result.preferredFallback = true;
        const auto preferred = OverrideScope::FoldAscii(a_preferredProfileId);
        for (std::size_t index = 0; index < a_candidates.size(); ++index) {
            const auto& candidate = a_candidates[index];
            if (OverrideScope::FoldAscii(candidate.id) != preferred) {
                continue;
            }
            if (candidate.matches) {
                result.preferredFallback = false;
                result.status = Status::kSelected;
                result.index = index;
                return result;
            }
            break;
        }
    }

    std::optional<std::size_t> selectedIndex;
    for (std::size_t index = 0; index < a_candidates.size(); ++index) {
        const auto& candidate = a_candidates[index];
        if (!candidate.matches) {
            continue;
        }
        if (!selectedIndex.has_value()) {
            selectedIndex = index;
            continue;
        }

        const auto& selected = a_candidates[*selectedIndex];
        const bool better =
            candidate.specificity > selected.specificity ||
            (candidate.specificity == selected.specificity &&
             candidate.priority > selected.priority) ||
            (candidate.specificity == selected.specificity &&
             candidate.priority == selected.priority &&
             OverrideScope::FoldAscii(candidate.id) <
                 OverrideScope::FoldAscii(selected.id));
        if (better) {
            selectedIndex = index;
        }
    }

    if (!selectedIndex.has_value()) {
        return result;
    }
    result.index = *selectedIndex;
    result.status = Status::kSelected;

    if (!a_preferredProfileId.empty()) {
        return result;
    }

    const auto& selected = a_candidates[*selectedIndex];
    for (std::size_t index = 0; index < a_candidates.size(); ++index) {
        if (index == *selectedIndex) {
            continue;
        }
        const auto& candidate = a_candidates[index];
        if (!candidate.matches ||
            candidate.priority != selected.priority ||
            candidate.specificity != selected.specificity) {
            continue;
        }
        if (ChannelsOverlap(selected, candidate)) {
            result.status = Status::kAmbiguous;
            return result;
        }
    }
    return result;
}

}  // namespace CosAdaptive::ProfileSelection
