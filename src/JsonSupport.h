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

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace CosAdaptive::JsonSupport {

using Json = nlohmann::json;

[[nodiscard]] inline auto Parse(std::string_view a_content, std::string& a_error)
    -> std::optional<Json>
{
    try {
        return Json::parse(a_content.begin(), a_content.end());
    } catch (const std::exception& e) {
        a_error = e.what();
        return std::nullopt;
    } catch (...) {
        a_error = "unknown JSON parse failure";
        return std::nullopt;
    }
}

[[nodiscard]] inline auto ReadTextFile(const std::filesystem::path& a_path,
                                       std::string& a_content,
                                       std::string& a_error) -> bool
{
    std::ifstream input{a_path, std::ios::binary};
    if (!input) {
        a_error = "could not open file";
        return false;
    }
    a_content.assign(std::istreambuf_iterator<char>{input},
                     std::istreambuf_iterator<char>{});
    if (input.bad()) {
        a_error = "could not fully read file";
        return false;
    }
    return true;
}

struct FileLoadResult {
    enum class Status {
        kPrimaryLoaded,
        kBackupLoaded,
        kFailed,
    };

    Status status = Status::kFailed;
    Json value;
    std::string primaryError;
    std::string backupError;
};

[[nodiscard]] inline auto LoadFileWithBackup(const std::filesystem::path& a_primary,
                                             const std::filesystem::path& a_backup)
    -> FileLoadResult
{
    FileLoadResult result;
    std::string content;
    if (ReadTextFile(a_primary, content, result.primaryError)) {
        if (auto parsed = Parse(content, result.primaryError); parsed.has_value()) {
            result.status = FileLoadResult::Status::kPrimaryLoaded;
            result.value = std::move(*parsed);
            return result;
        }
    }

    content.clear();
    if (ReadTextFile(a_backup, content, result.backupError)) {
        if (auto parsed = Parse(content, result.backupError); parsed.has_value()) {
            result.status = FileLoadResult::Status::kBackupLoaded;
            result.value = std::move(*parsed);
            return result;
        }
    }

    result.status = FileLoadResult::Status::kFailed;
    return result;
}

[[nodiscard]] inline auto StringOr(const Json& a_node,
                                   std::string_view a_key,
                                   std::string a_default = {}) -> std::string
{
    const auto iter = a_node.find(a_key);
    if (iter == a_node.end() || !iter->is_string()) {
        return a_default;
    }
    try {
        return iter->get<std::string>();
    } catch (...) {
        return a_default;
    }
}

[[nodiscard]] inline auto BoolOr(const Json& a_node,
                                 std::string_view a_key,
                                 bool a_default) -> bool
{
    const auto iter = a_node.find(a_key);
    if (iter == a_node.end() || !iter->is_boolean()) {
        return a_default;
    }
    try {
        return iter->get<bool>();
    } catch (...) {
        return a_default;
    }
}

[[nodiscard]] inline auto FloatOr(const Json& a_node,
                                  std::string_view a_key,
                                  float a_default) -> float
{
    const auto iter = a_node.find(a_key);
    if (iter == a_node.end() || !iter->is_number()) {
        return a_default;
    }
    try {
        return iter->get<float>();
    } catch (...) {
        return a_default;
    }
}

[[nodiscard]] inline auto IntOr(const Json& a_node,
                                std::string_view a_key,
                                int a_default) -> int
{
    const auto iter = a_node.find(a_key);
    if (iter == a_node.end() || !iter->is_number_integer()) {
        return a_default;
    }
    try {
        return iter->get<int>();
    } catch (...) {
        return a_default;
    }
}

}  // namespace CosAdaptive::JsonSupport
