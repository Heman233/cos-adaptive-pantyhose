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

#include <cctype>
#include <optional>
#include <string>
#include <string_view>

namespace CosAdaptive::OverrideScope {

[[nodiscard]] inline auto FoldAscii(std::string_view a_value) -> std::string
{
    std::string result{a_value};
    for (auto& character : result) {
        character = static_cast<char>(
            std::tolower(static_cast<unsigned char>(character)));
    }
    return result;
}

[[nodiscard]] inline auto IsValidProfileId(std::string_view a_profileId) -> bool
{
    if (a_profileId.empty()) {
        return false;
    }
    const auto isFirstValid = [](unsigned char a_character) {
        return std::isalnum(a_character) != 0;
    };
    const auto isRestValid = [](unsigned char a_character) {
        return std::isalnum(a_character) != 0 ||
               a_character == '.' || a_character == '_' || a_character == '-';
    };
    if (!isFirstValid(static_cast<unsigned char>(a_profileId.front()))) {
        return false;
    }
    for (const auto character : a_profileId.substr(1)) {
        if (!isRestValid(static_cast<unsigned char>(character))) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline auto MakeScopedKey(std::string_view a_profileId,
                                        std::string_view a_shoeKey)
    -> std::optional<std::string>
{
    if (!IsValidProfileId(a_profileId) || a_shoeKey.empty()) {
        return std::nullopt;
    }
    const auto profile = FoldAscii(a_profileId);
    const auto shoe = FoldAscii(a_shoeKey);
    return std::to_string(profile.size()) + ":" + profile + "|" + shoe;
}

template <class Map>
[[nodiscard]] auto Find(const Map& a_records,
                        std::string_view a_profileId,
                        std::string_view a_shoeKey)
    -> const typename Map::mapped_type*
{
    const auto key = MakeScopedKey(a_profileId, a_shoeKey);
    if (!key.has_value()) {
        return nullptr;
    }
    const auto iter = a_records.find(*key);
    return iter == a_records.end() ? nullptr : &iter->second;
}

}  // namespace CosAdaptive::OverrideScope
