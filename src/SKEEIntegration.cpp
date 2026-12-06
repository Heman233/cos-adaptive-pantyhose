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

#include "SKEEIntegration.h"

#include <IPluginInterface.h>

#include <unordered_set>

namespace {

constexpr const char* kSKEEPluginName = "SKEE";
constexpr const char* kBodyMorphInterfaceName = "BodyMorph";
constexpr skee_u32 kBodyMorphMinVersion = 4;
constexpr const char* kNamespaceKey = "CosAdaptivePantyhoseMorphKey";

std::unordered_set<RE::FormID> g_pendingModelUpdates;

}  // namespace

namespace CosAdaptive {

auto SKEEIntegration::GetSingleton() -> SKEEIntegration&
{
    static SKEEIntegration s_singleton;
    return s_singleton;
}

void SKEEIntegration::Initialize()
{
    const auto* messaging = SKSE::GetMessagingInterface();
    if (messaging == nullptr) {
        logger::warn("SKEE: GetMessagingInterface returned nullptr");
        return;
    }

    InterfaceExchangeMessage exchange{};
    messaging->Dispatch(
        static_cast<std::uint32_t>(InterfaceExchangeMessage::kMessage_ExchangeInterface),
        &exchange,
        sizeof(exchange),
        kSKEEPluginName);

    if (exchange.interfaceMap == nullptr) {
        logger::warn("SKEE: interface exchange failed; morph application disabled");
        return;
    }

    auto* bodyMorph = static_cast<IBodyMorphInterface*>(
        exchange.interfaceMap->QueryInterface(kBodyMorphInterfaceName));
    if (bodyMorph == nullptr) {
        logger::warn("SKEE: BodyMorph interface not found");
        return;
    }

    const auto version = bodyMorph->GetVersion();
    if (version < kBodyMorphMinVersion) {
        logger::warn("SKEE: BodyMorph {} is too old (need >= {})", version, kBodyMorphMinVersion);
        return;
    }

    m_bodyMorph = bodyMorph;
    logger::info("SKEE: BodyMorph v{} ready; ActorUpdateManager is intentionally unused", version);
}

auto SKEEIntegration::IsAvailable() const noexcept -> bool
{
    return m_bodyMorph != nullptr;
}

void SKEEIntegration::SetAbsolute(RE::Actor& a_actor, std::string_view a_morphName, float a_value)
{
    if (m_bodyMorph == nullptr) {
        return;
    }

    const std::string morphName{a_morphName};
    m_bodyMorph->ClearMorph(&a_actor, morphName.c_str(), kNamespaceKey);
    if (a_value != 0.0F) {
        m_bodyMorph->SetMorph(&a_actor, morphName.c_str(), kNamespaceKey, a_value);
    }
}

auto SKEEIntegration::GetBodyMorphValue(RE::Actor& a_actor,
                                        std::string_view a_morphName) const
    -> std::optional<float>
{
    if (m_bodyMorph == nullptr) {
        return std::nullopt;
    }
    const std::string morphName{a_morphName};
    const auto value = m_bodyMorph->GetBodyMorphs(&a_actor, morphName.c_str());
    return std::isfinite(value) ? std::optional<float>{value} : std::nullopt;
}

void SKEEIntegration::QueueModelUpdate(RE::Actor& a_actor)
{
    if (m_bodyMorph == nullptr) {
        return;
    }

    const auto actorID = a_actor.GetFormID();
    if (!g_pendingModelUpdates.emplace(actorID).second) {
        return;
    }

    auto* taskInterface = SKSE::GetTaskInterface();
    if (taskInterface == nullptr) {
        g_pendingModelUpdates.erase(actorID);
        logger::warn("SKEE: TaskInterface unavailable for actor {:08X}", actorID);
        return;
    }

    taskInterface->AddTask([actorID]() {
        g_pendingModelUpdates.erase(actorID);

        auto* actor = RE::TESForm::LookupByID<RE::Actor>(actorID);
        if (actor == nullptr || SKEEIntegration::GetSingleton().m_bodyMorph == nullptr) {
            return;
        }

        SKEEIntegration::GetSingleton().m_bodyMorph->UpdateModelWeight(actor);
    });
}

}  // namespace CosAdaptive
