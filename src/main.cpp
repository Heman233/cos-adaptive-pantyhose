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

#include "CosAdaptive.h"
#include "Menu.h"
#include "NpcSupport.h"
#include "RuntimePolicy.h"
#include "SKEEIntegration.h"
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
#include "UnknownShoeClipping/ClippingRuntime.h"
#endif

namespace {

constexpr auto kPluginDisplayName = "Adjustable Pantyhose"sv;
constexpr auto kPluginLogName = "CosAdaptivePantyhose"sv;

[[nodiscard]] auto EvaluateRuntimePolicy(const REL::Version& a_version) noexcept
    -> CosAdaptive::RuntimePolicy::Decision
{
    return CosAdaptive::RuntimePolicy::Classify({
        a_version.major(),
        a_version.minor(),
        a_version.patch(),
        a_version.build(),
    });
}

void InitializeLog()
{
    auto path = logger::log_directory();
    if (!path) {
        SKSE::stl::report_and_fail("Failed to find the SKSE log directory"sv);
    }

    *path /= std::format("{}.log", kPluginLogName);
    auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
    auto log = std::make_shared<spdlog::logger>("global log"s, std::move(sink));
    log->set_level(spdlog::level::debug);
    log->flush_on(spdlog::level::info);
    spdlog::set_default_logger(std::move(log));
    spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v"s);
}

class EquipSink final : public RE::BSTEventSink<RE::TESEquipEvent> {
public:
    static auto GetSingleton() -> EquipSink&
    {
        static EquipSink s_singleton;
        return s_singleton;
    }

    auto ProcessEvent(const RE::TESEquipEvent* a_event,
                      RE::BSTEventSource<RE::TESEquipEvent>*) -> RE::BSEventNotifyControl override
    {
        if (a_event == nullptr) {
            return RE::BSEventNotifyControl::kContinue;
        }

        auto* actor = a_event->actor != nullptr ? a_event->actor->As<RE::Actor>() : nullptr;
        if (actor == nullptr || !actor->IsPlayerRef()) {
            return RE::BSEventNotifyControl::kContinue;
        }

        auto* armor = a_event->baseObject != 0
                          ? RE::TESForm::LookupByID<RE::TESObjectARMO>(a_event->baseObject)
                          : nullptr;
        CosAdaptive::Manager::GetSingleton().OnEquip(actor, armor, a_event->equipped);
        return RE::BSEventNotifyControl::kContinue;
    }
};

void RegisterGameplayEvents()
{
    auto* holder = RE::ScriptEventSourceHolder::GetSingleton();
    if (holder == nullptr) {
        logger::error("ScriptEventSourceHolder is unavailable; equip events were not registered");
        return;
    }

    holder->AddEventSink<RE::TESEquipEvent>(&EquipSink::GetSingleton());
    logger::info("TESEquipEvent sink registered");
    CosAdaptive::NpcAdaptation::Register();
}

void OnMessage(SKSE::MessagingInterface::Message* a_message)
{
    if (a_message == nullptr) {
        logger::warn("Received a null SKSE message");
        return;
    }

    auto& manager = CosAdaptive::Manager::GetSingleton();
    switch (a_message->type) {
        case SKSE::MessagingInterface::kPostLoad:
            logger::info("PostLoad: probing SKSE Menu Framework compatibility");
            CosAdaptive::Menu::ProbeFramework();
            break;

        case SKSE::MessagingInterface::kDataLoaded:
            logger::info("DataLoaded: initializing SKEE, data, events and menu");
            CosAdaptive::SKEEIntegration::GetSingleton().Initialize();
            manager.Load();
            RegisterGameplayEvents();
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
            CosAdaptive::Clipping::Runtime::GetSingleton().Register();
#endif
            CosAdaptive::Menu::Register();
            break;

        case SKSE::MessagingInterface::kPostLoadGame: {
            const bool success = a_message->data != nullptr;
            logger::info("PostLoadGame: success={}", success);
            manager.OnPostLoadGame(success);
            CosAdaptive::NpcAdaptation::Service::GetSingleton()
                .OnPostLoadGame(success);
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
            if (success) {
                CosAdaptive::Clipping::Runtime::GetSingleton()
                    .RequestPostLoadRecovery();
            }
#endif
            CosAdaptive::Menu::Register();
            break;
        }

        case SKSE::MessagingInterface::kNewGame:
            logger::info("NewGame: scheduling profile evaluation");
            manager.OnNewGame();
            CosAdaptive::NpcAdaptation::Service::GetSingleton()
                .OnNewGame();
#ifdef COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT
            CosAdaptive::Clipping::Runtime::GetSingleton().RequestEvaluation("new_game");
#endif
            CosAdaptive::Menu::Register();
            break;

        default:
            break;
    }
}

}  // namespace

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    InitializeLog();

    if (a_skse == nullptr) {
        logger::critical("LoadInterface is null");
        return false;
    }
    if (a_skse->IsEditor()) {
        logger::critical("Creation Kit is not supported");
        return false;
    }
    const auto runtimeDecision = EvaluateRuntimePolicy(a_skse->RuntimeVersion());
    if (!runtimeDecision.allowLoad) {
        logger::critical(
            "Runtime {} is unsupported by the explicit policy: {} ({})",
            a_skse->RuntimeVersion(),
            CosAdaptive::RuntimePolicy::TierName(runtimeDecision.tier),
            runtimeDecision.reason);
        return false;
    }

    SKSE::Init(a_skse, false);
    CosAdaptive::Manager::GetSingleton().ConfigureRuntimePolicy(runtimeDecision);
    logger::info("{} v{} loading", kPluginDisplayName, CosAdaptive::kPluginVersion);
    logger::info("{}", CosAdaptive::kPluginVersionMarker);
    logger::info("{}", CosAdaptive::kPluginRuntimeMarker);
    logger::info("Runtime family: {}", CosAdaptive::kPluginRuntimeFamily);
    logger::info("Game version: {}", a_skse->RuntimeVersion());
    logger::info("Runtime policy: tier={} reason={}",
                 CosAdaptive::RuntimePolicy::TierName(runtimeDecision.tier),
                 runtimeDecision.reason);
    logger::info("SKSE version: {}", a_skse->SKSEVersion());

    auto* messaging = SKSE::GetMessagingInterface();
    if (messaging == nullptr || !messaging->RegisterListener("SKSE", OnMessage)) {
        logger::critical("Failed to register the SKSE messaging listener");
        return false;
    }

    logger::info("Load complete; waiting for DataLoaded");
    return true;
}

