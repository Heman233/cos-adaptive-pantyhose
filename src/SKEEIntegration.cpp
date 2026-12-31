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
#include "SKEEModelUpdateBatch.h"
#include "SKEEIntegration.h"

#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
#include "AutoFitDiagnostics.h"
#endif

#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
#include "CosAdaptive.h"
#include "UnknownShoeClipping/ClippingRuntime.h"
#endif

#include <IPluginInterface.h>

#include <mutex>
#include <string_view>
#include <unordered_map>

namespace {

constexpr const char* kSKEEPluginName = "SKEE";
constexpr const char* kBodyMorphInterfaceName = "BodyMorph";
constexpr skee_u32 kBodyMorphMinVersion = 4;
constexpr const char* kNamespaceKey = "CosAdaptivePantyhoseMorphKey";
constexpr const char* kLegacyNamespaceKeys[] = {
    "AdeptivePantyhoseMorphKey",
    "CH_AdeptivePantyhoseMorphKey",
};

std::mutex g_pendingModelUpdatesMutex;
std::unordered_map<RE::FormID, CosAdaptive::SKEEPendingModelUpdate>
    g_pendingModelUpdates;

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

void SKEEIntegration::ClearOwnNamespace(
    RE::Actor& a_actor, const std::string_view a_morphName)
{
    if (m_bodyMorph == nullptr || a_morphName.empty()) {
        return;
    }
    const std::string morphName{a_morphName};
    m_bodyMorph->ClearMorph(&a_actor, morphName.c_str(), kNamespaceKey);
}

auto SKEEIntegration::GetNamespacedMorphValue(RE::Actor& a_actor,
                                              std::string_view a_morphName) const
    -> std::optional<float>
{
    return MorphRead::ReadNamespacedValue(
        m_bodyMorph, &a_actor, a_morphName, kNamespaceKey);
}

auto SKEEIntegration::QueueModelUpdate(
    RE::Actor& a_actor,
    const bool a_refreshCanvasAfterMorph,
    const bool a_requestRuntimeAfterMorph,
    const std::uint64_t a_autoCalibrationTransaction,
    const bool a_reapplySavedShapeFitAfterMorph,
    const std::uint64_t a_autoCalibrationFlatCaptureRequest) -> bool
{
    if (m_bodyMorph == nullptr) {
        return false;
    }

    const auto actorID = a_actor.GetFormID();
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
    CosAdaptive::AutoFitDiagnostics::Event(
        CosAdaptive::AutoFitDiagnostics::PluginEvent::morphUpdate,
        std::format("actor={:08X} model_update_requested", actorID));
#endif
    bool enqueue = false;
    {
        std::scoped_lock lock{g_pendingModelUpdatesMutex};
        auto [iter, inserted] =
            g_pendingModelUpdates.try_emplace(actorID);
        enqueue = inserted;
        iter->second.Merge(
            a_refreshCanvasAfterMorph,
            a_requestRuntimeAfterMorph,
            a_autoCalibrationTransaction,
            a_reapplySavedShapeFitAfterMorph,
            a_autoCalibrationFlatCaptureRequest);
    }
    if (!enqueue) {
        return true;
    }

    auto* taskInterface = SKSE::GetTaskInterface();
    if (taskInterface == nullptr) {
        {
            std::scoped_lock lock{g_pendingModelUpdatesMutex};
            g_pendingModelUpdates.erase(actorID);
        }
        logger::warn("SKEE: TaskInterface unavailable for actor {:08X}", actorID);
        return false;
    }

#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
    CosAdaptive::AutoFitDiagnostics::Event(
        CosAdaptive::AutoFitDiagnostics::PluginEvent::skeemodelUpdateQueued,
        std::format("actor={:08X}", actorID));
#endif

    taskInterface->AddTask([actorID]() {
        SKEEPendingModelUpdate pending;
        {
            std::scoped_lock lock{g_pendingModelUpdatesMutex};
            const auto iter = g_pendingModelUpdates.find(actorID);
            if (iter == g_pendingModelUpdates.end()) {
                return;
            }
            pending = iter->second;
            g_pendingModelUpdates.erase(iter);
        }

        auto* actor = RE::TESForm::LookupByID<RE::Actor>(actorID);
        const bool playerActor = actor != nullptr && actor->IsPlayerRef();
        if (actor == nullptr || SKEEIntegration::GetSingleton().m_bodyMorph == nullptr) {
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
            CosAdaptive::AutoFitDiagnostics::Event(
                CosAdaptive::AutoFitDiagnostics::PluginEvent::skeemodelUpdateExecuted,
                actor == nullptr ? "actor_unavailable" : "skee_unavailable");
#endif
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
            const std::string_view reason =
                actor == nullptr ?
                    "morph_update_actor_unavailable" :
                    "morph_update_skee_unavailable";
            if (actor == nullptr || playerActor) {
            VisitPendingModelUpdateActions(
                pending,
                [&](const SKEEPendingModelUpdateAction a_action) {
                    if (a_action ==
                        SKEEPendingModelUpdateAction::
                            kCaptureFlatReference) {
                        Manager::GetSingleton()
                            .OnAutoCalibrationFlatReferenceCaptured(
                                pending
                                    .autoCalibrationFlatCaptureRequest,
                                false,
                                reason);
                    } else if (a_action ==
                               SKEEPendingModelUpdateAction::
                                   kContinueAutoCalibration) {
                        Manager::GetSingleton()
                            .OnAutoCalibrationResolved(
                                pending
                                    .autoCalibrationTransaction,
                                false,
                                reason);
                    }
                });
            }
#endif
            return;
        }

        auto* bodyMorph = SKEEIntegration::GetSingleton().m_bodyMorph;
        bodyMorph->UpdateModelWeight(actor);
        bool modelUpdated = false;
        if (actor->Is3DLoaded()) {
            modelUpdated = true;
            // UpdateModelWeight is not sufficient for keyed RaceMenu morphs in
            // this load order. Re-apply the vertex diffs directly after the
            // original event/task has unwound.
            bodyMorph->ApplyBodyMorphs(actor, false);
            logger::debug("[SKEE] ApplyBodyMorphs actor={:08X}", actorID);
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
            if (playerActor) {
                CosAdaptive::Clipping::Runtime::GetSingleton()
                    .NotifyKnownMorphModelUpdateCompleted(
                        pending.reapplySavedShapeFitAfterMorph);
            }
#endif
        }
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
        if (playerActor) {
        VisitPendingModelUpdateActions(
            pending,
            [&](const SKEEPendingModelUpdateAction a_action) {
                switch (a_action) {
                case SKEEPendingModelUpdateAction::
                    kCaptureFlatReference:
                    if (modelUpdated) {
                        Manager::GetSingleton()
                            .OnAutoCalibrationFlatReferenceCaptured(
                                pending
                                    .autoCalibrationFlatCaptureRequest);
                    } else {
                        Manager::GetSingleton()
                            .OnAutoCalibrationFlatReferenceCaptured(
                                pending
                                    .autoCalibrationFlatCaptureRequest,
                                false,
                                "morph_update_not_3d_loaded");
                    }
                    break;
                case SKEEPendingModelUpdateAction::kRefreshCanvas:
                    CosAdaptive::Clipping::Runtime::GetSingleton()
                        .RefreshMaskPainterAfterMorphUpdate();
                    break;
                case SKEEPendingModelUpdateAction::
                    kContinueAutoCalibration:
                    CosAdaptive::Clipping::Runtime::GetSingleton()
                        .ContinueDeferredStockingMeshBaseForAutoCalibration(
                            pending.autoCalibrationTransaction);
                    break;
                case SKEEPendingModelUpdateAction::
                    kRequestRuntimeEvaluation:
                    CosAdaptive::Clipping::Runtime::GetSingleton()
                        .RequestEvaluation("morph_update_complete");
                    break;
                }
            });
        }
#endif
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
        CosAdaptive::AutoFitDiagnostics::Event(
            CosAdaptive::AutoFitDiagnostics::PluginEvent::skeemodelUpdateExecuted,
            std::format("actor={:08X} modelUpdated={}", actorID, modelUpdated));
#endif
    });
    return true;
}

auto SKEEIntegration::QueueNpcModelUpdate(RE::Actor& a_actor) -> bool
{
    return QueueModelUpdate(a_actor, false, false, 0, false, 0);
}

}  // namespace CosAdaptive

#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
#include "AutoFitDiagnosticsSKEE.inl"
#endif
