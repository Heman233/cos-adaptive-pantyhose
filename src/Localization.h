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
