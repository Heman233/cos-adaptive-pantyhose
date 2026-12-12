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

#include <array>
#include <cstdint>
#include <string_view>

namespace CosAdaptive::RuntimePolicy {

struct Version {
    std::uint16_t major = 0;
    std::uint16_t minor = 0;
    std::uint16_t patch = 0;
    std::uint16_t build = 0;

    [[nodiscard]] friend constexpr bool operator==(const Version&, const Version&) = default;
};

enum class SupportTier {
    kVerifiedMorph,
    kStaticCompatible,
    kCandidateInitOnly,
    kBlockedMissingSkeeEvidence,
    kRejectedEpic,
    kRejectedUnlisted,
};

struct Decision {
    bool allowLoad = false;
    SupportTier tier = SupportTier::kRejectedUnlisted;
    std::string_view reason;
};

struct Entry {
    Version version;
    Decision decision;
};

inline constexpr Version kSE_1_5_97{1, 5, 97, 0};
inline constexpr Version kAE_1_6_317{1, 6, 317, 0};
inline constexpr Version kAE_1_6_318{1, 6, 318, 0};
inline constexpr Version kAE_1_6_323{1, 6, 323, 0};
inline constexpr Version kAE_1_6_342{1, 6, 342, 0};
inline constexpr Version kAE_1_6_353{1, 6, 353, 0};
inline constexpr Version kAE_1_6_629{1, 6, 629, 0};
inline constexpr Version kAE_1_6_640{1, 6, 640, 0};
inline constexpr Version kAE_1_6_659{1, 6, 659, 0};
inline constexpr Version kEpic_1_6_678{1, 6, 678, 0};
inline constexpr Version kAE_1_6_1130{1, 6, 1130, 0};
inline constexpr Version kAE_1_6_1170{1, 6, 1170, 0};
inline constexpr Version kAE_1_6_1179{1, 6, 1179, 0};
inline constexpr Version kAE_1_7_99{1, 7, 99, 0};
inline constexpr Version kAE_1_7_104{1, 7, 104, 0};

inline constexpr Decision kAEVerifiedDecision{
    true,
    SupportTier::kVerifiedMorph,
    "existing 2.5.1 AE user-verified compatible baseline with 2.5.2 static "
    "compatibility validation",
};

inline constexpr Decision kAEStaticCompatibleDecision{
    true,
    SupportTier::kStaticCompatible,
    "built and statically validated; full path enabled, in-game behavior remains "
    "unverified",
};

inline constexpr std::array kEntries{
    Entry{
        kSE_1_5_97,
        Decision{
            true,
            SupportTier::kVerifiedMorph,
            "existing verified Skyrim SE runtime baseline",
        },
    },
    Entry{kAE_1_6_317, kAEVerifiedDecision},
    Entry{kAE_1_6_318, kAEVerifiedDecision},
    Entry{kAE_1_6_323, kAEVerifiedDecision},
    Entry{kAE_1_6_342, kAEVerifiedDecision},
    Entry{kAE_1_6_353, kAEVerifiedDecision},
    Entry{kAE_1_6_629, kAEVerifiedDecision},
    Entry{kAE_1_6_640, kAEVerifiedDecision},
    Entry{kAE_1_6_659, kAEVerifiedDecision},
    Entry{
        kEpic_1_6_678,
        Decision{
            false,
            SupportTier::kRejectedEpic,
            "Epic/Windows Store runtime is outside the supported plugin policy",
        },
    },
    Entry{kAE_1_6_1130, kAEVerifiedDecision},
    Entry{kAE_1_6_1170, kAEVerifiedDecision},
    Entry{kAE_1_6_1179, kAEVerifiedDecision},
    Entry{
        kAE_1_7_99,
        Decision{
            false,
            SupportTier::kBlockedMissingSkeeEvidence,
            "no matching public RaceMenu/SKEE evidence exists for 1.7.99",
        },
    },
    Entry{
        kAE_1_7_104,
        kAEStaticCompatibleDecision,
    },
};

[[nodiscard]] constexpr auto Classify(const Version& a_version) noexcept -> Decision
{
    for (const auto& entry : kEntries) {
        if (entry.version == a_version) {
            return entry.decision;
        }
    }
    return Decision{
        false,
        SupportTier::kRejectedUnlisted,
        "runtime is not present in the explicit compatibility policy",
    };
}

[[nodiscard]] constexpr auto TierName(SupportTier a_tier) noexcept -> std::string_view
{
    switch (a_tier) {
        case SupportTier::kVerifiedMorph:
            return "verified-morph";
        case SupportTier::kStaticCompatible:
            return "static-compatible";
        case SupportTier::kCandidateInitOnly:
            return "candidate-init-only";
        case SupportTier::kBlockedMissingSkeeEvidence:
            return "blocked-missing-skee-evidence";
        case SupportTier::kRejectedEpic:
            return "rejected-epic";
        case SupportTier::kRejectedUnlisted:
            return "rejected-unlisted";
    }
    return "rejected-unlisted";
}

}  // namespace CosAdaptive::RuntimePolicy
