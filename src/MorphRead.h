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

#include <cmath>
#include <optional>
#include <string>
#include <string_view>

namespace CosAdaptive::MorphRead {

template <class MorphInterface, class Actor>
[[nodiscard]] auto ReadNamespacedValue(MorphInterface* a_interface,
                                       Actor* a_actor,
                                       std::string_view a_morphName,
                                       std::string_view a_namespaceKey) noexcept
    -> std::optional<float>
{
    if (a_interface == nullptr || a_actor == nullptr ||
        a_morphName.empty() || a_namespaceKey.empty()) {
        return std::nullopt;
    }

    try {
        const std::string morphName{a_morphName};
        const std::string namespaceKey{a_namespaceKey};
        const float value = a_interface->GetMorph(
            a_actor, morphName.c_str(), namespaceKey.c_str());
        if (!std::isfinite(value)) {
            return std::nullopt;
        }
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

}  // namespace CosAdaptive::MorphRead
