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

#include "Localization.h"
#include "LocalizationDefaults.h"

namespace {

struct LanguageData {
    std::string displayName;
    std::unordered_map<std::string, std::string> strings;
};

std::mutex g_mutex;
std::unordered_map<std::string, LanguageData> g_languages;
std::string g_currentLanguage = "en";

auto LowerAscii(std::string_view a_value) -> std::string
{
    std::string result{a_value};
    std::ranges::transform(result, result.begin(), [](unsigned char a_char) {
        return static_cast<char>(std::tolower(a_char));
    });
    return result;
}

auto CanonicalLanguage(std::string_view a_value) -> std::string
{
    const auto lower = LowerAscii(a_value);
    if (lower.empty()) {
        return "en";
    }
    if (lower == "zh" || lower == "zh-cn" || lower.starts_with("zh-")) {
        return "zh-CN";
    }
    if (lower == "en" || lower == "en-us" || lower == "en-gb" || lower.starts_with("en-")) {
        return "en";
    }
    return std::string{a_value};
}

auto LoadLanguageJson(std::string_view a_jsonText,
                      std::string_view a_source,
                      bool a_replaceBuiltIn) -> bool
{
    try {
        const auto root = json::parse(a_jsonText);
        if (!root.is_object()) {
            logger::error("Localization '{}' root must be an object", a_source);
            return false;
        }

        const auto code = CanonicalLanguage(root.value("languageCode", ""));
        const auto displayName = root.value("displayName", code);
        const auto stringsIter = root.find("strings");
        if (code.empty() || displayName.empty() || stringsIter == root.end() ||
            !stringsIter->is_object()) {
            logger::error(
                "Localization '{}' requires languageCode, displayName and strings",
                a_source);
            return false;
        }

        LanguageData parsed;
        parsed.displayName = displayName;
        for (const auto& [key, value] : stringsIter->items()) {
            if (key.empty() || !value.is_string()) {
                continue;
            }
            parsed.strings.emplace(key, value.get<std::string>());
        }
        if (parsed.strings.empty()) {
            logger::error("Localization '{}' contains no usable strings", a_source);
            return false;
        }

        auto& target = g_languages[code];
        if (a_replaceBuiltIn) {
            target = std::move(parsed);
        } else {
            for (auto& [key, value] : parsed.strings) {
                target.strings.insert_or_assign(std::move(key), std::move(value));
            }
            target.displayName = std::move(parsed.displayName);
        }
        return true;
    } catch (const std::exception& exception) {
        logger::error("Could not parse localization '{}': {}", a_source, exception.what());
        return false;
    }
}

void LoadExternalDirectory(const fs::path& a_directory)
{
    std::error_code error;
    if (!fs::is_directory(a_directory, error)) {
        return;
    }

    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator{a_directory, error}) {
        if (error) {
            break;
        }
        if (!entry.is_regular_file(error) || entry.path().extension() != ".json") {
            continue;
        }
        files.push_back(entry.path());
    }
    std::ranges::sort(files);

    for (const auto& path : files) {
        std::ifstream stream{path, std::ios::binary};
        if (!stream) {
            logger::warn("Could not read localization override '{}'", path.string());
            continue;
        }
        const std::string content{
            std::istreambuf_iterator<char>{stream},
            std::istreambuf_iterator<char>{}};
        LoadLanguageJson(content, path.string(), false);
    }
}

}  // namespace

namespace CosAdaptive::Localization {

void Initialize(const fs::path& a_directory, std::string_view a_requestedLanguage)
{
    std::scoped_lock lock{g_mutex};
    g_languages.clear();
    LoadLanguageJson(Defaults::ChineseJson(), "built-in zh-CN", true);
    LoadLanguageJson(Defaults::EnglishJson(), "built-in en", true);
    LoadExternalDirectory(a_directory);

    const auto requested = CanonicalLanguage(a_requestedLanguage);
    if (g_languages.contains(requested)) {
        g_currentLanguage = requested;
    } else if (g_languages.contains("en")) {
        logger::warn(
            "Requested localization '{}' is unavailable; falling back to en",
            requested);
        g_currentLanguage = "en";
    } else if (g_languages.contains("zh-CN")) {
        logger::warn(
            "Requested localization '{}' is unavailable; falling back to zh-CN",
            requested);
        g_currentLanguage = "zh-CN";
    } else if (!g_languages.empty()) {
        g_currentLanguage = g_languages.begin()->first;
    } else {
        g_currentLanguage.clear();
    }
    logger::info(
        "Localization ready: language={} files={}",
        g_currentLanguage,
        a_directory.string());
}

auto SetLanguage(std::string_view a_language) -> bool
{
    std::scoped_lock lock{g_mutex};
    const auto canonical = CanonicalLanguage(a_language);
    if (g_languages.contains(canonical)) {
        g_currentLanguage = canonical;
        return true;
    }
    const auto lower = LowerAscii(canonical);
    for (const auto& [code, _] : g_languages) {
        if (LowerAscii(code) == lower) {
            g_currentLanguage = code;
            return true;
        }
    }
    return false;
}

auto CurrentLanguage() -> std::string
{
    std::scoped_lock lock{g_mutex};
    return g_currentLanguage;
}

auto AvailableLanguages() -> std::vector<LanguageInfo>
{
    std::scoped_lock lock{g_mutex};
    std::vector<LanguageInfo> result;
    result.reserve(g_languages.size());
    for (const auto& [code, data] : g_languages) {
        result.push_back(LanguageInfo{code, data.displayName});
    }
    std::ranges::sort(result, [](const auto& a_lhs, const auto& a_rhs) {
        const auto rank = [](std::string_view a_code) {
            if (a_code == "en") {
                return 0;
            }
            if (a_code == "zh-CN") {
                return 1;
            }
            return 2;
        };
        const auto lhsRank = rank(a_lhs.code);
        const auto rhsRank = rank(a_rhs.code);
        return lhsRank == rhsRank
                   ? LowerAscii(a_lhs.code) < LowerAscii(a_rhs.code)
                   : lhsRank < rhsRank;
    });
    return result;
}

auto Tr(std::string_view a_key) -> std::string
{
    std::scoped_lock lock{g_mutex};
    if (const auto current = g_languages.find(g_currentLanguage);
        current != g_languages.end()) {
        if (const auto found = current->second.strings.find(std::string{a_key});
            found != current->second.strings.end()) {
            return found->second;
        }
    }
    if (const auto english = g_languages.find("en"); english != g_languages.end()) {
        if (const auto found = english->second.strings.find(std::string{a_key});
            found != english->second.strings.end()) {
            return found->second;
        }
    }
    if (const auto chinese = g_languages.find("zh-CN"); chinese != g_languages.end()) {
        if (const auto found = chinese->second.strings.find(std::string{a_key});
            found != chinese->second.strings.end()) {
            return found->second;
        }
    }
    return std::string{a_key};
}

}  // namespace CosAdaptive::Localization
