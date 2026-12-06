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

#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace CosAdaptive::Localization {

struct LanguageInfo {
    std::string code;
    std::string displayName;
};

void Initialize(const fs::path& a_directory, std::string_view a_requestedLanguage);
[[nodiscard]] auto SetLanguage(std::string_view a_language) -> bool;
[[nodiscard]] auto CurrentLanguage() -> std::string;
[[nodiscard]] auto AvailableLanguages() -> std::vector<LanguageInfo>;
[[nodiscard]] auto Tr(std::string_view a_key) -> std::string;

template <class... Args>
auto Format(std::string_view a_key, Args&&... a_args) -> std::string
{
    try {
        return std::vformat(Tr(a_key), std::make_format_args(a_args...));
    } catch (const std::format_error&) {
        return Tr(a_key);
    }
}

}  // namespace CosAdaptive::Localization
