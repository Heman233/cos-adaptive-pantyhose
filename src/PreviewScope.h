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

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace CosAdaptive::PreviewScope {

struct Identity {
    std::string profileId;
    std::string normalizedShoeKey;

    [[nodiscard]] auto Matches(std::string_view a_profileId,
                               std::string_view a_shoeKey) const -> bool
    {
        if (profileId.empty() || normalizedShoeKey.empty() ||
            a_profileId.empty() || a_shoeKey.empty()) {
            return false;
        }
        return OverrideScope::FoldAscii(profileId) ==
                   OverrideScope::FoldAscii(a_profileId) &&
               OverrideScope::FoldAscii(normalizedShoeKey) ==
                   OverrideScope::FoldAscii(a_shoeKey);
    }
};

[[nodiscard]] inline auto MakeIdentity(std::string_view a_profileId,
                                       std::string_view a_shoeKey)
    -> std::optional<Identity>
{
    if (!OverrideScope::IsValidProfileId(a_profileId) || a_shoeKey.empty()) {
        return std::nullopt;
    }
    return Identity{
        std::string{a_profileId},
        OverrideScope::FoldAscii(a_shoeKey),
    };
}

struct State {
    Identity identity;
    std::unordered_map<std::string, float> channels;
    std::optional<float> heelElevation;
    std::unordered_map<std::string, float> restoreChannels;

    [[nodiscard]] auto Matches(std::string_view a_profileId,
                               std::string_view a_shoeKey) const -> bool
    {
        return identity.Matches(a_profileId, a_shoeKey);
    }
};

class Slot {
public:
    void Set(State a_state)
    {
        state_ = std::move(a_state);
        snapshotFresh_ = true;
    }

    void Clear()
    {
        state_.reset();
        snapshotFresh_ = false;
    }

    void MarkSnapshotStale() noexcept
    {
        snapshotFresh_ = false;
    }

    void MarkSnapshotFresh() noexcept
    {
        snapshotFresh_ = true;
    }

    [[nodiscard]] auto HasState() const noexcept -> bool
    {
        return state_.has_value();
    }

    [[nodiscard]] auto SnapshotFresh() const noexcept -> bool
    {
        return snapshotFresh_;
    }

    [[nodiscard]] auto Get() const -> const State*
    {
        return state_.has_value() ? &*state_ : nullptr;
    }

    [[nodiscard]] auto GetMutable() -> State*
    {
        return state_.has_value() ? &*state_ : nullptr;
    }

    [[nodiscard]] auto ResolveForEvaluation(std::string_view a_profileId,
                                            std::string_view a_shoeKey) -> const State*
    {
        if (state_.has_value() && state_->Matches(a_profileId, a_shoeKey)) {
            return &*state_;
        }
        Clear();
        return nullptr;
    }

    [[nodiscard]] auto ResolveForSave(std::string_view a_actualProfileId,
                                      std::string_view a_actualShoeKey,
                                      std::string_view a_snapshotProfileId,
                                      std::string_view a_snapshotShoeKey) const -> const State*
    {
        if (!snapshotFresh_ ||
            a_actualProfileId.empty() ||
            a_actualShoeKey.empty() ||
            a_snapshotProfileId.empty() ||
            a_snapshotShoeKey.empty() ||
            OverrideScope::FoldAscii(a_actualProfileId) !=
                OverrideScope::FoldAscii(a_snapshotProfileId) ||
            OverrideScope::FoldAscii(a_actualShoeKey) !=
                OverrideScope::FoldAscii(a_snapshotShoeKey)) {
            return nullptr;
        }
        if (state_.has_value() &&
            state_->Matches(a_actualProfileId, a_actualShoeKey)) {
            return &*state_;
        }
        return nullptr;
    }

private:
    std::optional<State> state_;
    bool snapshotFresh_ = false;
};

}  // namespace CosAdaptive::PreviewScope
