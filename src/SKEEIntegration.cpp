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

#include "MorphRead.h"
#include "SKEEIntegration.h"

#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
#include "UnknownShoeClipping/ClippingRuntime.h"
#endif

#include <IPluginInterface.h>

#include <unordered_set>

namespace {

constexpr const char* kSKEEPluginName = "SKEE";
constexpr const char* kBodyMorphInterfaceName = "BodyMorph";
constexpr skee_u32 kBodyMorphMinVersion = 4;
constexpr const char* kNamespaceKey = "CosAdaptivePantyhoseMorphKey";
constexpr const char* kLegacyNamespaceKeys[] = {
    "AdeptivePantyhoseMorphKey",
    "CH_AdeptivePantyhoseMorphKey",
};

std::unordered_set<RE::FormID> g_pendingModelUpdates;

void ClearKnownMorphKeys(IBodyMorphInterface* a_bodyMorph,
                         RE::Actor& a_actor,
                         const std::string& a_morphName)
{
    const std::string originalPluginKey = a_morphName + "Key";
    a_bodyMorph->ClearMorph(&a_actor, a_morphName.c_str(), originalPluginKey.c_str());
    for (const auto* legacyKey : kLegacyNamespaceKeys) {
        a_bodyMorph->ClearMorph(&a_actor, a_morphName.c_str(), legacyKey);
    }
    a_bodyMorph->ClearMorph(&a_actor, a_morphName.c_str(), kNamespaceKey);
}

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
    // Owned morph values replace known legacy providers. NoHeel also cleans
    // the hidden Heel cleanup channel left by AutomaticStockingHeel or older
    // experimental profiles.
    ClearKnownMorphKeys(m_bodyMorph, a_actor, morphName);
    if (morphName == "NoHeel") {
        ClearKnownMorphKeys(m_bodyMorph, a_actor, "Heel");
    }
    if (a_value != 0.0F) {
        m_bodyMorph->SetMorph(&a_actor, morphName.c_str(), kNamespaceKey, a_value);
    }
    logger::debug(
        "[SKEE] Morph '{}' target={} legacyKeysCleared={}",
        morphName,
        a_value,
        (std::size(kLegacyNamespaceKeys) + 2U) *
            (morphName == "NoHeel" ? 2U : 1U));
}

auto SKEEIntegration::GetNamespacedMorphValue(RE::Actor& a_actor,
                                              std::string_view a_morphName) const
    -> std::optional<float>
{
    return MorphRead::ReadNamespacedValue(
        m_bodyMorph, &a_actor, a_morphName, kNamespaceKey);
}

void SKEEIntegration::QueueModelUpdate(
    RE::Actor& a_actor,
    const bool a_refreshCanvasAfterMorph,
    const bool a_requestRuntimeAfterMorph)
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

    taskInterface->AddTask([
        actorID,
        a_refreshCanvasAfterMorph,
        a_requestRuntimeAfterMorph]() {
        g_pendingModelUpdates.erase(actorID);

        auto* actor = RE::TESForm::LookupByID<RE::Actor>(actorID);
        if (actor == nullptr || SKEEIntegration::GetSingleton().m_bodyMorph == nullptr) {
            return;
        }

        auto* bodyMorph = SKEEIntegration::GetSingleton().m_bodyMorph;
        bodyMorph->UpdateModelWeight(actor);
        if (actor->Is3DLoaded()) {
            // UpdateModelWeight is not sufficient for keyed RaceMenu morphs in
            // this load order. Re-apply the vertex diffs directly after the
            // original event/task has unwound.
            bodyMorph->ApplyBodyMorphs(actor, false);
            logger::debug("[SKEE] ApplyBodyMorphs actor={:08X}", actorID);
        }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        if (a_refreshCanvasAfterMorph) {
            CosAdaptive::Clipping::Runtime::GetSingleton()
                .RefreshMaskPainterAfterMorphUpdate();
        }
        if (a_requestRuntimeAfterMorph) {
            CosAdaptive::Clipping::Runtime::GetSingleton()
                .RequestEvaluation("morph_update_complete");
        }
#endif
    });
}

}  // namespace CosAdaptive
