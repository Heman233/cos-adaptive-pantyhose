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

#include "NpcSupport.h"

#include "CosAdaptive.h"
#include "Localization.h"
#include "MenuFrameworkCompatibility.h"
#include "SKEEIntegration.h"

#include <array>
#include <condition_variable>
#include <memory>
#include <thread>

namespace CosAdaptive::NpcAdaptation {

namespace {

using Clock = std::chrono::steady_clock;

constexpr auto kDebounce = std::chrono::milliseconds(1500);
constexpr auto kVerifyDelay = std::chrono::milliseconds(1000);
constexpr auto kPeriodicScan = std::chrono::milliseconds(5000);
constexpr auto kRevisionCheck = std::chrono::milliseconds(1000);
constexpr auto kSessionCheck = std::chrono::milliseconds(400);
constexpr auto kRetryStep = std::chrono::milliseconds(1000);
constexpr std::uint32_t kMaxAttempts = 3;
constexpr float kAutoRange = 3000.0F;
constexpr float kMorphEpsilon = 0.005F;

[[nodiscard]] auto Now() -> Clock::time_point
{
    return Clock::now();
}

[[nodiscard]] auto GetActorTypeNpcKeyword() -> RE::BGSKeyword*
{
    static RE::BGSKeyword* keyword = []() -> RE::BGSKeyword* {
        auto* data = RE::TESDataHandler::GetSingleton();
        return data != nullptr
                   ? data->LookupForm<RE::BGSKeyword>(
                         0x00013794, "Skyrim.esm"sv)
                   : nullptr;
    }();
    return keyword;
}

[[nodiscard]] auto FindActor(const RE::FormID a_formId) -> RE::Actor*
{
    return a_formId != 0
               ? RE::TESForm::LookupByID<RE::Actor>(a_formId)
               : nullptr;
}

[[nodiscard]] auto IsHumanoidFemaleNpc(RE::Actor& a_actor,
                                      const bool a_require3D,
                                      const bool a_requireAlive) -> bool
{
    if (a_actor.IsPlayerRef() || a_actor.IsChild()) {
        return false;
    }
    if (a_requireAlive && a_actor.IsDead()) {
        return false;
    }
    auto* base = a_actor.GetActorBase();
    if (base == nullptr || base->GetSex() != RE::SEX::kFemale) {
        return false;
    }
    auto* race = a_actor.GetRace();
    auto* actorTypeNpc = GetActorTypeNpcKeyword();
    if (race == nullptr || actorTypeNpc == nullptr ||
        !race->HasKeyword(actorTypeNpc)) {
        return false;
    }
    if (a_require3D && !a_actor.Is3DLoaded()) {
        return false;
    }
    return true;
}

[[nodiscard]] auto IsWithinAutoRange(RE::Actor& a_actor) -> bool
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (player == nullptr) {
        return false;
    }
    return a_actor.GetPosition().GetDistance(player->GetPosition()) <=
           kAutoRange;
}

[[nodiscard]] auto GameplayInputAvailable() -> bool
{
    auto* ui = RE::UI::GetSingleton();
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (ui == nullptr || player == nullptr ||
        RE::ConsoleLog::IsConsoleMode()) {
        return false;
    }
    if (ui->IsMenuOpen("MainMenu") || ui->IsMenuOpen("LoadingMenu") ||
        ui->IsMenuOpen("RaceSex Menu") || ui->IsMenuOpen("InventoryMenu") ||
        ui->IsMenuOpen("ContainerMenu") || ui->IsMenuOpen("BarterMenu") ||
        ui->IsMenuOpen("MapMenu") || ui->IsMenuOpen("Journal Menu") ||
        ui->IsMenuOpen("MagicMenu") || ui->IsMenuOpen("Crafting Menu")) {
        return false;
    }
    return ui->numPausesGame == 0;
}

void EmitNotice(std::string_view a_message)
{
    logger::info("[NPC] {}", a_message);
    if (auto* console = RE::ConsoleLog::GetSingleton(); console != nullptr) {
        console->Print("%s", std::string{a_message}.c_str());
    }
}

[[nodiscard]] auto CollectActorIds() -> std::vector<RE::FormID>
{
    std::vector<RE::FormID> ids;
    std::unordered_set<RE::FormID> seen;
    auto* lists = RE::ProcessLists::GetSingleton();
    if (lists == nullptr) {
        return ids;
    }
    const std::array<RE::BSTArray<RE::ActorHandle>*, 4> arrays{
        &lists->highActorHandles,
        &lists->middleHighActorHandles,
        &lists->middleLowActorHandles,
        &lists->lowActorHandles,
    };
    for (auto* handles : arrays) {
        if (handles == nullptr) {
            continue;
        }
        for (const auto& handle : *handles) {
            auto pointer = handle.get();
            auto* actor = pointer.get();
            if (actor == nullptr) {
                continue;
            }
            const auto formId = actor->GetFormID();
            if (formId != 0 && seen.insert(formId).second) {
                ids.push_back(formId);
            }
        }
    }
    return ids;
}

[[nodiscard]] auto CollectCandidateActorIds() -> std::vector<RE::FormID>
{
    std::vector<RE::FormID> result;
    for (const auto formId : CollectActorIds()) {
        auto* actor = FindActor(formId);
        if (actor != nullptr && IsHumanoidFemaleNpc(*actor, true, true) &&
            IsWithinAutoRange(*actor)) {
            result.push_back(formId);
        }
    }
    return result;
}

void CloseMainWindowIfOpen()
{
    if (auto* window = MenuFrameworkCompatibility::GetMainWindow();
        window != nullptr && window->IsOpen.load()) {
        window->IsOpen.store(false);
    }
}

}  // namespace

struct Service::Impl {
    struct RuntimeState {
        std::unordered_map<std::string, float> lastApplied;
        std::uint64_t generation = 0;
        Clock::time_point due{};
        bool pending = false;
        bool verify = false;
        bool cleanupOnly = false;
        bool forceModelUpdate = false;
        std::uint32_t retries = 0;
        std::string lastProfileId;
        std::string lastShoeKey;
    };

    struct Session {
        bool active = false;
        std::uint64_t token = 0;
        RE::FormID actorId = 0;
        std::string actorName;
        NpcMorphPlan plan;
        std::vector<std::pair<std::string, float>> channelOrder;
        std::unordered_map<std::string, float> previewValues;
        std::unordered_map<std::string, float> baseline;
        bool previewDirty = false;
        bool savePending = false;
        bool saveFailed = false;
        std::string message;
        std::string lastStatus;
    };

    mutable std::mutex mutex;
    std::unordered_map<RE::FormID, RuntimeState> states;
    Session session;
    std::uint64_t sessionSequence = 0;
    bool captureHotkey = false;
    RE::FormID lastCrosshairActor = 0;
    bool cleanupRequested = false;
    bool rescanRequested = false;
    bool lastEnabled = false;
    std::uint64_t lastRevision = ~0ULL;
    Clock::time_point nextRevisionCheck{};
    Clock::time_point nextPeriodicScan{};
    Clock::time_point lastSessionValidation{};
    Clock::time_point suppressPlayerUiUntil{};

    std::thread worker;
    std::mutex workerMutex;
    std::condition_variable workerCv;
    Clock::time_point nextWake{};
    std::uint64_t workerWakeVersion = 0;
    bool workerStarted = false;
    bool workerStopping = false;
    std::atomic_bool mainTaskQueued{ false };

    ~Impl();

    void StartWorker();
    void WorkerLoop();
    void SetNextWake(Clock::time_point a_wake);
    void RequestWake(Clock::time_point a_wake);
    [[nodiscard]] auto ComputeNextWake() const -> Clock::time_point;
    void ProcessOnMain();
    void ScheduleState(RE::FormID a_formId,
                       std::chrono::milliseconds a_delay,
                       bool a_resetDue,
                       bool a_forceModelUpdate = false,
                       bool a_cleanupOnly = false);
    void ScheduleAllCandidates(std::chrono::milliseconds a_delay);
    void ProcessState(RE::FormID a_formId, std::uint64_t a_generation);
    auto ApplyToActor(RE::Actor& a_actor,
                      const std::unordered_map<std::string, float>& a_desired,
                      bool& a_changed,
                      std::string_view a_reason,
                      bool a_forceModelUpdate = false) -> bool;
    void CleanupAll(std::string_view a_reason);
    void ValidateSessionOnMain(bool a_forceEquipmentCheck);
    void EndSessionOnMain(std::string_view a_reason, bool a_closeWindow);
    void HandleHotkeyOnMain();
    auto StartSession(RE::Actor& a_actor, const NpcMorphPlan& a_plan) -> bool;
    void ResetPreviewOnMain();
    void PreviewChannelOnMain(std::string_view a_channel, float a_value);
    void RequestSaveOnMain();
    [[nodiscard]] auto IsSessionActor(RE::FormID a_formId) const -> bool;
};

Service::Impl::~Impl()
{
    {
        std::scoped_lock lock{ workerMutex };
        workerStopping = true;
    }
    workerCv.notify_all();
    if (worker.joinable()) {
        worker.join();
    }
}

void Service::Impl::StartWorker()
{
    std::scoped_lock lock{ workerMutex };
    if (workerStarted) {
        return;
    }
    workerStarted = true;
    workerStopping = false;
    const auto now = Now();
    const auto settings = Manager::GetSingleton().GetSettings();
    {
        std::scoped_lock stateLock{ mutex };
        nextRevisionCheck = now + kRevisionCheck;
        nextPeriodicScan = now + kPeriodicScan;
        lastRevision = Manager::GetSingleton().GetSharedDataRevision();
        lastEnabled =
            settings.npcAdaptation && !settings.safeUninstallMode;
        rescanRequested = lastEnabled;
    }
    nextWake = now + kRevisionCheck;
    worker = std::thread([this]() { WorkerLoop(); });
    logger::info(
        "[NPC] scheduler started (debounce=1500ms periodic=5000ms revisionCheck=1000ms)");
}

void Service::Impl::SetNextWake(const Clock::time_point a_wake)
{
    {
        std::scoped_lock lock{ workerMutex };
        nextWake = std::max(a_wake, Now() + std::chrono::milliseconds(1));
        ++workerWakeVersion;
    }
    workerCv.notify_all();
}

void Service::Impl::RequestWake(const Clock::time_point a_wake)
{
    {
        std::scoped_lock lock{ workerMutex };
        if (nextWake.time_since_epoch().count() == 0 ||
            a_wake < nextWake) {
            nextWake = a_wake;
        }
        ++workerWakeVersion;
    }
    workerCv.notify_all();
}

auto Service::Impl::ComputeNextWake() const -> Clock::time_point
{
    std::scoped_lock lock{ mutex };
    auto next = Now() + kRevisionCheck;
    if (nextRevisionCheck.time_since_epoch().count() != 0 &&
        nextRevisionCheck < next) {
        next = nextRevisionCheck;
    }
    if (lastEnabled && nextPeriodicScan.time_since_epoch().count() != 0 &&
        nextPeriodicScan < next) {
        next = nextPeriodicScan;
    }
    for (const auto& [_, state] : states) {
        if ((state.pending || state.verify) && state.due < next) {
            next = state.due;
        }
    }
    if (session.active) {
        const auto sessionDue = lastSessionValidation + kSessionCheck;
        if (sessionDue < next) {
            next = sessionDue;
        }
    }
    return next;
}

void Service::Impl::WorkerLoop()
{
    std::unique_lock lock{ workerMutex };
    while (!workerStopping) {
        if (nextWake.time_since_epoch().count() == 0) {
            nextWake = Now() + kRevisionCheck;
        }
        const auto seenVersion = workerWakeVersion;
        workerCv.wait_until(lock, nextWake, [&]() {
            return workerStopping || workerWakeVersion != seenVersion;
        });
        if (workerStopping) {
            break;
        }
        if (Now() < nextWake) {
            continue;
        }
        lock.unlock();
        if (!mainTaskQueued.exchange(true)) {
            if (auto* tasks = SKSE::GetTaskInterface(); tasks != nullptr) {
                tasks->AddTask([this]() {
                    mainTaskQueued.store(false);
                    ProcessOnMain();
                });
            } else {
                mainTaskQueued.store(false);
            }
        }
        lock.lock();
        const auto guard = Now() + std::chrono::milliseconds(1000);
        if (nextWake < guard) {
            nextWake = guard;
        }
    }
}

void Service::Impl::ProcessOnMain()
{
    auto& manager = Manager::GetSingleton();
    const auto settings = manager.GetSettings();
    const bool enabled =
        settings.npcAdaptation && !settings.safeUninstallMode;
    const auto now = Now();
    const auto revision = manager.GetSharedDataRevision();
    bool doCleanup = false;
    bool doRescan = false;
    std::vector<std::pair<RE::FormID, std::uint64_t>> due;
    {
        std::scoped_lock lock{ mutex };
        if (cleanupRequested) {
            cleanupRequested = false;
            doCleanup = true;
        }
        if (rescanRequested) {
            rescanRequested = false;
            if (enabled) {
                doRescan = true;
            }
        }
        if (!enabled && lastEnabled) {
            doCleanup = true;
        }
        lastEnabled = enabled;
        if (revision != lastRevision) {
            lastRevision = revision;
            if (enabled) {
                doRescan = true;
            }
        }
        if (now >= nextRevisionCheck) {
            nextRevisionCheck = now + kRevisionCheck;
        }
        if (enabled && now >= nextPeriodicScan) {
            nextPeriodicScan = now + kPeriodicScan;
            doRescan = true;
        }
        for (const auto& [id, state] : states) {
            if ((state.pending || state.verify) && state.due <= now) {
                due.emplace_back(id, state.generation);
            }
        }
    }

    if (doCleanup) {
        CleanupAll("npc_disabled_or_safe_uninstall");
    }
    if (doRescan && enabled) {
        ScheduleAllCandidates(kDebounce);
    }
    ValidateSessionOnMain(false);
    for (const auto& [id, generation] : due) {
        ProcessState(id, generation);
    }
    SetNextWake(ComputeNextWake());
}

void Service::Impl::ScheduleState(
    const RE::FormID a_formId,
    const std::chrono::milliseconds a_delay,
    const bool a_resetDue,
    const bool a_forceModelUpdate,
    const bool a_cleanupOnly)
{
    if (a_formId == 0) {
        return;
    }
    const auto due = Now() + a_delay;
    {
        std::scoped_lock lock{ mutex };
        auto& state = states[a_formId];
        state.pending = true;
        state.verify = false;
        state.cleanupOnly = a_cleanupOnly;
        state.forceModelUpdate =
            state.forceModelUpdate || a_forceModelUpdate;
        ++state.generation;
        state.retries = 0;
        if (a_resetDue ||
            state.due.time_since_epoch().count() == 0 ||
            due < state.due) {
            state.due = due;
        }
    }
    RequestWake(due);
}

void Service::Impl::ScheduleAllCandidates(
    const std::chrono::milliseconds a_delay)
{
    const auto candidates = CollectCandidateActorIds();
    const auto due = Now() + a_delay;
    std::unordered_set<RE::FormID> candidateSet{
        candidates.begin(), candidates.end()
    };
    {
        std::scoped_lock lock{ mutex };
        for (const auto formId : candidates) {
            const auto [iter, inserted] = states.try_emplace(formId);
            auto& state = iter->second;
            if (!inserted && (state.pending || state.verify)) {
                continue;
            }
            state.pending = true;
            state.verify = false;
            state.cleanupOnly = false;
            ++state.generation;
            state.retries = 0;
            state.due = due;
        }
        for (auto& [formId, state] : states) {
            if (candidateSet.contains(formId) ||
                state.pending || state.verify) {
                continue;
            }
            state.pending = true;
            state.verify = false;
            state.cleanupOnly = false;
            ++state.generation;
            state.retries = 0;
            state.due = due;
        }
    }
    RequestWake(due);
}

auto Service::Impl::ApplyToActor(
    RE::Actor& a_actor,
    const std::unordered_map<std::string, float>& a_desired,
    bool& a_changed,
    const std::string_view a_reason,
    const bool a_forceModelUpdate) -> bool
{
    a_changed = false;
    auto& skee = SKEEIntegration::GetSingleton();
    if (!skee.IsAvailable()) {
        logger::warn(
            "[NPC] Morph write skipped: SKEE BodyMorph unavailable actor={:08X} reason={}",
            a_actor.GetFormID(),
            a_reason);
        return false;
    }

    const auto formId = a_actor.GetFormID();
    std::unordered_map<std::string, float> previous;
    {
        std::scoped_lock lock{ mutex };
        if (const auto iter = states.find(formId); iter != states.end()) {
            previous = iter->second.lastApplied;
        }
    }

    std::unordered_set<std::string> names;
    for (const auto& [name, value] : a_desired) {
        if (std::isfinite(value)) {
            names.insert(name);
        }
    }
    for (const auto& [name, _] : previous) {
        names.insert(name);
    }

    bool changed = false;
    for (const auto& name : names) {
        const auto targetIter = a_desired.find(name);
        const auto previousIter = previous.find(name);
        const bool targetPresent = targetIter != a_desired.end() &&
                                   std::isfinite(targetIter->second);
        const bool previousPresent = previousIter != previous.end();
        const float target = targetPresent ? targetIter->second : 0.0F;
        const float old = previousPresent ? previousIter->second : 0.0F;
        if (targetPresent == previousPresent &&
            (!targetPresent || std::abs(target - old) <= 0.0005F)) {
            continue;
        }
        skee.SetAbsolute(a_actor, name, target);
        changed = true;
    }

    bool queuedModelUpdate = true;
    if (changed || a_forceModelUpdate) {
        queuedModelUpdate = skee.QueueNpcModelUpdate(a_actor);
        if (!queuedModelUpdate) {
            logger::warn(
                "[NPC] Model update could not be queued actor={:08X} reason={}",
                formId,
                a_reason);
        }
    }

    {
        std::scoped_lock lock{ mutex };
        states[formId].lastApplied = a_desired;
    }
    a_changed = changed;
    if (changed) {
        logger::debug(
            "[NPC] Channels applied actor={:08X} reason={} channels={} force={}",
            formId,
            a_reason,
            a_desired.size(),
            a_forceModelUpdate);
    }
    return queuedModelUpdate;
}

void Service::Impl::CleanupAll(const std::string_view a_reason)
{
    const auto managedNames =
        Manager::GetSingleton().GetManagedMorphNames();
    std::unordered_set<std::string> cleanupNames(
        managedNames.begin(), managedNames.end());
    std::vector<RE::FormID> trackedIds;
    bool hadSession = false;
    {
        std::scoped_lock lock{ mutex };
        hadSession = session.active;
        for (const auto& [formId, state] : states) {
            trackedIds.push_back(formId);
            for (const auto& [name, _] : state.lastApplied) {
                cleanupNames.insert(name);
            }
        }
        states.clear();
        session = Session{};
        captureHotkey = false;
        cleanupRequested = false;
        rescanRequested = false;
        lastEnabled = false;
        nextPeriodicScan = {};
        if (hadSession) {
            suppressPlayerUiUntil = Now() + std::chrono::milliseconds(500);
        }
    }
    if (hadSession) {
        CloseMainWindowIfOpen();
    }

    auto& skee = SKEEIntegration::GetSingleton();
    if (!skee.IsAvailable()) {
        logger::error(
            "[NPC] Cleanup could not run because SKEE BodyMorph is unavailable reason={}",
            a_reason);
        return;
    }

    const std::vector<std::string> names(
        cleanupNames.begin(), cleanupNames.end());
    std::unordered_set<RE::FormID> processed;
    std::size_t cleanedActors = 0;
    std::size_t availableActors = 0;
    const auto clearActor = [&](RE::Actor& a_actor) {
        if (a_actor.IsPlayerRef()) {
            return;
        }
        const auto formId = a_actor.GetFormID();
        if (!processed.insert(formId).second) {
            return;
        }
        if (!IsHumanoidFemaleNpc(a_actor, false, false)) {
            return;
        }
        ++availableActors;
        bool touched = false;
        for (const auto& name : names) {
            if (skee.GetNamespacedMorphValue(a_actor, name).has_value()) {
                skee.ClearOwnNamespace(a_actor, name);
                touched = true;
            }
        }
        if (touched) {
            skee.QueueNpcModelUpdate(a_actor);
            ++cleanedActors;
        }
    };

    for (const auto formId : CollectActorIds()) {
        if (auto* actor = FindActor(formId); actor != nullptr) {
            clearActor(*actor);
        }
    }
    for (const auto formId : trackedIds) {
        if (auto* actor = FindActor(formId); actor != nullptr) {
            clearActor(*actor);
        }
    }
    logger::info(
        "[NPC] Cleanup reason={} eligibleActors={} cleanedActors={} channels={} (own namespace only; unloaded actors are not reachable)",
        a_reason,
        availableActors,
        cleanedActors,
        names.size());
}

void Service::Impl::ProcessState(
    const RE::FormID a_formId,
    const std::uint64_t a_generation)
{
    const auto now = Now();
    bool isVerify = false;
    bool cleanupOnly = false;
    bool forceModelUpdate = false;
    {
        std::scoped_lock lock{ mutex };
        const auto iter = states.find(a_formId);
        if (iter == states.end() ||
            iter->second.generation != a_generation) {
            return;
        }
        auto& state = iter->second;
        if (!state.pending && !state.verify) {
            return;
        }
        if (state.due > now) {
            return;
        }
        if (session.active && session.actorId == a_formId) {
            state.due = now + std::chrono::milliseconds(500);
            return;
        }
        isVerify = state.verify && !state.pending;
        cleanupOnly = state.cleanupOnly;
        forceModelUpdate = state.forceModelUpdate;
        state.pending = false;
        state.verify = false;
        state.cleanupOnly = false;
        state.forceModelUpdate = false;
    }

    auto& manager = Manager::GetSingleton();
    const auto settings = manager.GetSettings();
    const bool enabled =
        settings.npcAdaptation && !settings.safeUninstallMode;
    auto* actor = FindActor(a_formId);

    const auto requeue = [&](const bool a_pending,
                             const bool a_verify,
                             const std::chrono::milliseconds a_delay,
                             const bool a_forceModelUpdate = false) {
        std::scoped_lock lock{ mutex };
        const auto iter = states.find(a_formId);
        if (iter != states.end() &&
            iter->second.generation == a_generation) {
            iter->second.pending = a_pending;
            iter->second.verify = a_verify;
            iter->second.forceModelUpdate =
                iter->second.forceModelUpdate || a_forceModelUpdate;
            iter->second.due = Now() + a_delay;
        }
    };
    const auto eraseState = [&]() {
        std::scoped_lock lock{ mutex };
        const auto iter = states.find(a_formId);
        if (iter != states.end() &&
            iter->second.generation == a_generation) {
            states.erase(iter);
        }
    };
    const auto getRetries = [&]() -> std::uint32_t {
        std::scoped_lock lock{ mutex };
        const auto iter = states.find(a_formId);
        return iter != states.end() &&
                       iter->second.generation == a_generation
                   ? iter->second.retries
                   : 0;
    };
    const auto setRetries = [&](const std::uint32_t a_retries) {
        std::scoped_lock lock{ mutex };
        const auto iter = states.find(a_formId);
        if (iter != states.end() &&
            iter->second.generation == a_generation) {
            iter->second.retries = a_retries;
        }
    };
    const auto hasApplied = [&]() -> bool {
        std::scoped_lock lock{ mutex };
        const auto iter = states.find(a_formId);
        return iter != states.end() &&
               iter->second.generation == a_generation &&
               !iter->second.lastApplied.empty();
    };
    const auto copyApplied =
        [&]() -> std::unordered_map<std::string, float> {
        std::scoped_lock lock{ mutex };
        const auto iter = states.find(a_formId);
        return iter != states.end() &&
                       iter->second.generation == a_generation
                   ? iter->second.lastApplied
                   : std::unordered_map<std::string, float>{};
    };

    const auto cleanupPrevious = [&]() {
        if (actor == nullptr || actor->IsPlayerRef()) {
            eraseState();
            return;
        }
        bool changed = false;
        if (ApplyToActor(*actor, {}, changed, "cleanup", true)) {
            eraseState();
            return;
        }
        const auto retries = getRetries();
        if (retries + 1 < 5) {
            setRetries(retries + 1);
            requeue(
                true, false, std::chrono::milliseconds(2000), true);
            return;
        }
        logger::warn(
            "[NPC] Cleanup abandoned actor={:08X}; prior channels could not be verified",
            a_formId);
        eraseState();
    };

    if (actor == nullptr) {
        if (!hasApplied()) {
            eraseState();
            return;
        }
        const auto retries = getRetries();
        if (retries < 5) {
            setRetries(retries + 1);
            requeue(true, false, std::chrono::milliseconds(5000));
            logger::debug(
                "[NPC] Cleanup retry actor={:08X} attempt={} reason=actor_unavailable",
                a_formId,
                retries + 1);
            return;
        }
        logger::warn(
            "[NPC] Cleanup abandoned actor={:08X}; actor remained unavailable",
            a_formId);
        eraseState();
        return;
    }
    if (actor->IsPlayerRef()) {
        eraseState();
        return;
    }

    if (!enabled || cleanupOnly) {
        cleanupPrevious();
        return;
    }
    if (!IsHumanoidFemaleNpc(*actor, false, false) ||
        actor->IsDead() || !actor->Is3DLoaded() ||
        !IsWithinAutoRange(*actor)) {
        cleanupPrevious();
        return;
    }

    if (isVerify) {
        auto& skee = SKEEIntegration::GetSingleton();
        if (!skee.IsAvailable()) {
            requeue(false, true, kRetryStep);
            return;
        }
        const auto target = copyApplied();
        if (target.empty()) {
            eraseState();
            return;
        }
        bool mismatch = false;
        for (const auto& [name, value] : target) {
            const auto read =
                skee.GetNamespacedMorphValue(*actor, name);
            if (!read.has_value() ||
                std::abs(*read - value) > kMorphEpsilon) {
                mismatch = true;
                logger::warn(
                    "[NPC] Morph read-back mismatch actor={:08X} channel='{}' expected={} actual={} loaded={}",
                    a_formId,
                    name,
                    value,
                    read.has_value() ? *read : -9999.0F,
                    actor->Is3DLoaded());
                break;
            }
        }
        if (!mismatch) {
            setRetries(0);
            logger::debug(
                "[NPC] Morph read-back ok actor={:08X} channels={}",
                a_formId,
                target.size());
            return;
        }
        const auto retries = getRetries();
        if (retries < kMaxAttempts) {
            skee.QueueNpcModelUpdate(*actor);
            setRetries(retries + 1);
            requeue(
                false,
                true,
                kRetryStep * (1u << std::min<std::uint32_t>(retries, 2U)));
            logger::warn(
                "[NPC] Morph read-back retry actor={:08X} attempt={}",
                a_formId,
                retries + 1);
        } else {
            logger::warn(
                "[NPC] Morph read-back failed actor={:08X}; giving up after {} attempts",
                a_formId,
                retries);
            setRetries(0);
        }
        return;
    }

    const auto plan = manager.BuildNpcMorphPlan(*actor);
    if (plan.keepExisting && !plan.applyChannels) {
        {
            std::scoped_lock lock{ mutex };
            const auto iter = states.find(a_formId);
            if (iter != states.end() &&
                iter->second.generation == a_generation) {
                iter->second.pending = false;
                iter->second.verify = false;
                iter->second.retries = 0;
                iter->second.lastProfileId = plan.profileId;
                iter->second.lastShoeKey = plan.shoeKey;
                iter->second.due = now + std::chrono::seconds(60);
            }
        }
        logger::debug(
            "[NPC] Keeping existing channels actor={:08X} profile='{}' shoe='{}' source='{}'",
            a_formId,
            plan.profileId,
            plan.shoeKey,
            plan.source);
        return;
    }

    std::unordered_map<std::string, float> desired;
    if (plan.applyChannels) {
        for (const auto& channel : plan.channels) {
            if (std::isfinite(channel.value)) {
                desired[channel.name] = channel.value;
            }
        }
    }
    bool changed = false;
    if (!ApplyToActor(*actor, desired, changed, "auto", forceModelUpdate)) {
        const auto retries = getRetries();
        if (retries < 5) {
            setRetries(retries + 1);
            requeue(
                true,
                false,
                std::chrono::milliseconds(
                    1000 * (1u << std::min<std::uint32_t>(retries, 2U))),
                true);
        } else {
            logger::warn(
                "[NPC] Automatic apply failed actor={:08X}; giving up after {} attempts",
                a_formId,
                retries);
            eraseState();
        }
        return;
    }

    {
        std::scoped_lock lock{ mutex };
        const auto iter = states.find(a_formId);
        if (iter != states.end() &&
            iter->second.generation == a_generation) {
            iter->second.retries = 0;
            iter->second.lastProfileId = plan.profileId;
            iter->second.lastShoeKey = plan.shoeKey;
            iter->second.pending = false;
            iter->second.verify = false;
            iter->second.due = now + std::chrono::seconds(60);
        }
    }
    if ((changed ||
         (plan.applyChannels && forceModelUpdate && !desired.empty())) &&
        !desired.empty()) {
        requeue(false, true, kVerifyDelay);
    }
    if (changed) {
        logger::info(
            "[NPC] Auto adapt actor={:08X} profile='{}' shoe='{}' source='{}' channels={}",
            a_formId,
            plan.profileId,
            plan.shoeKey,
            plan.source,
            desired.size());
    } else {
        logger::debug(
            "[NPC] Auto adapt unchanged actor={:08X} profile='{}' shoe='{}' source='{}'",
            a_formId,
            plan.profileId,
            plan.shoeKey,
            plan.source);
    }
}

void Service::Impl::EndSessionOnMain(
    const std::string_view a_reason,
    const bool a_closeWindow)
{
    RE::FormID actorId = 0;
    bool previewDirty = false;
    std::unordered_map<std::string, float> baseline;
    std::uint64_t token = 0;
    {
        std::scoped_lock lock{ mutex };
        if (!session.active) {
            if (a_closeWindow) {
                CloseMainWindowIfOpen();
            }
            return;
        }
        actorId = session.actorId;
        previewDirty = session.previewDirty;
        baseline = session.baseline;
        token = session.token;
        session = Session{};
        lastSessionValidation = {};
        if (a_closeWindow) {
            suppressPlayerUiUntil =
                Now() + std::chrono::milliseconds(500);
        }
    }

    if (actorId != 0) {
        if (previewDirty) {
            if (auto* actor = FindActor(actorId);
                actor != nullptr && !actor->IsPlayerRef()) {
                bool changed = false;
                if (!ApplyToActor(
                        *actor, baseline, changed, "session_restore", true)) {
                    {
                        std::scoped_lock lock{ mutex };
                        auto& state = states[actorId];
                        state.forceModelUpdate = true;
                    }
                    logger::warn(
                        "[NPC] Session preview could not be fully restored actor={:08X}",
                        actorId);
                }
            } else {
                logger::warn(
                    "[NPC] Session preview cannot be restored because actor={:08X} is unavailable",
                    actorId);
            }
        }
        ScheduleState(
            actorId, std::chrono::milliseconds(50), true);
    }
    if (a_closeWindow) {
        CloseMainWindowIfOpen();
    }
    logger::info(
        "[NPC] Session {} ended reason={} previewRestored={}",
        token,
        a_reason,
        previewDirty);
}

void Service::Impl::ValidateSessionOnMain(const bool a_forceEquipmentCheck)
{
    bool checkTarget = false;
    bool windowClosed = false;
    RE::FormID actorId = 0;
    std::string profileId;
    std::string shoeKey;
    std::string stockingKey;
    {
        std::scoped_lock lock{ mutex };
        if (!session.active) {
            return;
        }
        auto* window = MenuFrameworkCompatibility::GetMainWindow();
        if (window == nullptr || !window->IsOpen.load()) {
            windowClosed = true;
        } else {
            const auto now = Now();
            if (a_forceEquipmentCheck ||
                now - lastSessionValidation >= kSessionCheck) {
                lastSessionValidation = now;
                checkTarget = true;
            }
        }
        if (checkTarget) {
            actorId = session.actorId;
            profileId = session.plan.profileId;
            shoeKey = session.plan.shoeKey;
            stockingKey = session.plan.stockingKey;
        }
    }
    if (windowClosed) {
        EndSessionOnMain("window_closed", false);
        return;
    }
    if (!checkTarget) {
        return;
    }

    const auto settings = Manager::GetSingleton().GetSettings();
    if (!settings.npcAdaptation || settings.safeUninstallMode) {
        EndSessionOnMain("npc_disabled", true);
        return;
    }
    auto* actor = FindActor(actorId);
    if (actor == nullptr ||
        !IsHumanoidFemaleNpc(*actor, true, true)) {
        EndSessionOnMain("target_invalid", true);
        return;
    }
    const auto plan = Manager::GetSingleton().BuildNpcMorphPlan(*actor);
    if (plan.profileId != profileId ||
        plan.shoeKey != shoeKey ||
        plan.stockingKey != stockingKey) {
        EndSessionOnMain("target_changed", true);
        return;
    }
}

auto Service::Impl::StartSession(
    RE::Actor& a_actor,
    const NpcMorphPlan& a_plan) -> bool
{
    auto* window = MenuFrameworkCompatibility::GetMainWindow();
    const auto actorId = a_actor.GetFormID();
    if (window == nullptr || actorId == 0) {
        logger::warn(
            "[NPC] Cannot open workbench: no framework window or actor FormID");
        return false;
    }

    Session next;
    next.active = true;
    next.actorId = actorId;
    const auto* displayName = a_actor.GetDisplayFullName();
    next.actorName = displayName != nullptr ? displayName : "";
    if (next.actorName.empty()) {
        next.actorName = std::format("{:08X}", actorId);
    }
    next.plan = a_plan;

    {
        std::scoped_lock lock{ mutex };
        next.token = ++sessionSequence;
        auto& state = states[actorId];
        if (a_plan.applyChannels) {
            for (const auto& channel : a_plan.channels) {
                if (std::isfinite(channel.value)) {
                    next.baseline[channel.name] = channel.value;
                }
            }
        } else {
            next.baseline = state.lastApplied;
            if (next.baseline.empty()) {
                for (const auto& channel : a_plan.profileChannels) {
                    if (std::abs(channel.value) > 0.0005F) {
                        next.baseline[channel.name] = channel.value;
                    }
                }
            }
        }
        for (const auto& channel : a_plan.profileChannels) {
            const auto iter = next.baseline.find(channel.name);
            next.previewValues[channel.name] =
                iter != next.baseline.end()
                    ? std::clamp(iter->second, channel.min, channel.max)
                    : 0.0F;
            next.channelOrder.emplace_back(channel.name, channel.value);
        }
        state.pending = false;
        state.verify = false;
        state.cleanupOnly = false;
        state.forceModelUpdate = false;
        state.due = {};
        ++state.generation;
        session = std::move(next);
        lastSessionValidation = Now();
    }
    window->BlockUserInput.store(true);
    window->IsOpen.store(true);
    logger::info(
        "[NPC] Session opened actor={:08X} name='{}' profile='{}' shoe='{}' source='{}' channels={} (plugin sets IsOpen=true; framework open path still requires in-game verification)",
        actorId,
        a_actor.GetDisplayFullName() != nullptr
            ? a_actor.GetDisplayFullName()
            : "",
        a_plan.profileId,
        a_plan.shoeKey,
        a_plan.source,
        a_plan.profileChannels.size());
    return true;
}

void Service::Impl::ResetPreviewOnMain()
{
    RE::FormID actorId = 0;
    std::uint64_t token = 0;
    std::unordered_map<std::string, float> baseline;
    {
        std::scoped_lock lock{ mutex };
        if (!session.active) {
            return;
        }
        actorId = session.actorId;
        token = session.token;
        baseline = session.baseline;
    }

    auto* actor = FindActor(actorId);
    bool restored = false;
    if (actor != nullptr && IsHumanoidFemaleNpc(*actor, true, true)) {
        bool changed = false;
        restored = ApplyToActor(
            *actor, baseline, changed, "preview_reset");
    }

    {
        std::scoped_lock lock{ mutex };
        if (!session.active || session.token != token) {
            return;
        }
        if (!restored) {
            session.message =
                Localization::Tr("npc.msg.preview_reset_failed");
            session.saveFailed = false;
            return;
        }
        for (const auto& channel : session.plan.profileChannels) {
            const auto iter = baseline.find(channel.name);
            session.previewValues[channel.name] =
                iter != baseline.end()
                    ? std::clamp(iter->second, channel.min, channel.max)
                    : 0.0F;
        }
        session.previewDirty = false;
        session.saveFailed = false;
        session.message = Localization::Tr("npc.msg.preview_reset");
    }
}

void Service::Impl::PreviewChannelOnMain(
    const std::string_view a_channel,
    const float a_value)
{
    RE::FormID actorId = 0;
    std::uint64_t token = 0;
    std::unordered_map<std::string, float> desired;
    {
        std::scoped_lock lock{ mutex };
        if (!session.active || session.savePending) {
            return;
        }
        const auto channel = std::ranges::find_if(
            session.plan.profileChannels, [&](const auto& entry) {
                return entry.name == a_channel;
            });
        if (channel == session.plan.profileChannels.end()) {
            return;
        }
        if (!std::isfinite(a_value)) {
            return;
        }
        session.previewValues[channel->name] =
            std::clamp(a_value, channel->min, channel->max);
        session.previewDirty = true;
        session.saveFailed = false;
        session.message.clear();
        actorId = session.actorId;
        token = session.token;
        desired = session.previewValues;
    }

    auto* actor = FindActor(actorId);
    if (actor == nullptr || !IsHumanoidFemaleNpc(*actor, true, true)) {
        ValidateSessionOnMain(true);
        return;
    }
    bool stillActive = false;
    {
        std::scoped_lock lock{ mutex };
        stillActive = session.active && session.token == token;
    }
    if (!stillActive) {
        return;
    }
    bool changed = false;
    ApplyToActor(*actor, desired, changed, "preview");
}

void Service::Impl::RequestSaveOnMain()
{
    RE::FormID actorId = 0;
    std::uint64_t token = 0;
    NpcMorphPlan plan;
    std::unordered_map<std::string, float> channels;
    {
        std::scoped_lock lock{ mutex };
        if (!session.active || session.savePending) {
            return;
        }
        if (!session.plan.profileVerified ||
            session.plan.profileChannels.empty()) {
            session.saveFailed = true;
            session.message = Localization::Tr("npc.msg.save_unavailable");
            return;
        }
        session.savePending = true;
        session.saveFailed = false;
        session.message = Localization::Tr("npc.msg.saving");
        actorId = session.actorId;
        token = session.token;
        plan = session.plan;
        channels = session.previewValues;
    }

    auto* tasks = SKSE::GetTaskInterface();
    if (tasks == nullptr) {
        std::scoped_lock lock{ mutex };
        if (session.active && session.token == token) {
            session.savePending = false;
            session.saveFailed = true;
            session.message = Localization::Tr("npc.msg.save_failed");
        }
        return;
    }
    tasks->AddTask([this, actorId, token, plan, channels]() {
        bool canSave = false;
        {
            std::scoped_lock lock{ mutex };
            canSave = session.active && session.token == token;
        }
        bool saved = false;
        std::string errorKey = "npc.error.cancelled";
        auto* actor = canSave ? FindActor(actorId) : nullptr;
        if (canSave) {
            if (actor != nullptr &&
                IsHumanoidFemaleNpc(*actor, true, true)) {
                saved = Manager::GetSingleton().SaveNpcSharedOverride(
                    *actor, plan, channels, errorKey);
            } else {
                errorKey = "npc.error.target_unavailable";
            }
        }

        if (saved) {
            if (actor != nullptr) {
                const auto newPlan =
                    Manager::GetSingleton().BuildNpcMorphPlan(*actor);
                std::scoped_lock lock{ mutex };
                if (session.active && session.token == token) {
                    session.plan = newPlan;
                    session.channelOrder.clear();
                    session.baseline.clear();
                    session.previewValues.clear();
                    if (newPlan.applyChannels) {
                        for (const auto& channel : newPlan.channels) {
                            if (std::isfinite(channel.value)) {
                                session.baseline[channel.name] = channel.value;
                            }
                        }
                    } else {
                        for (const auto& channel : newPlan.profileChannels) {
                            if (std::abs(channel.value) > 0.0005F) {
                                session.baseline[channel.name] = channel.value;
                            }
                        }
                    }
                    for (const auto& channel : newPlan.profileChannels) {
                        const auto iter =
                            session.baseline.find(channel.name);
                        session.previewValues[channel.name] =
                            iter != session.baseline.end()
                                ? std::clamp(iter->second, channel.min,
                                             channel.max)
                                : 0.0F;
                        session.channelOrder.emplace_back(
                            channel.name, channel.value);
                    }
                    session.previewDirty = false;
                    session.savePending = false;
                    session.saveFailed = false;
                    session.message = Localization::Tr("npc.msg.saved");
                }
            }
        }

        {
            std::scoped_lock lock{ mutex };
            if (session.active && session.token == token) {
                session.savePending = false;
                if (!saved) {
                    session.saveFailed = true;
                    session.message = Localization::Tr(
                        errorKey.empty() ? "npc.error.save_failed" : errorKey);
                }
            }
        }
        if (saved) {
            Service::GetSingleton().OnSettingsChanged();
        }
    });
}

void Service::Impl::HandleHotkeyOnMain()
{
    auto& manager = Manager::GetSingleton();
    const auto settings = manager.GetSettings();
    if (!settings.npcAdaptation || settings.npcWorkbenchHotkey == 0) {
        return;
    }
    {
        std::scoped_lock lock{ mutex };
        if (session.active) {
            return;
        }
    }
    if (auto* window = MenuFrameworkCompatibility::GetMainWindow();
        window != nullptr && window->IsOpen.load()) {
        return;
    }
    if (!GameplayInputAvailable()) {
        return;
    }

    RE::Actor* actor = nullptr;
    if (auto* pick = RE::CrosshairPickData::GetSingleton();
        pick != nullptr) {
        auto handle = pick->GetActiveTarget();
        auto pointer = handle.get();
        auto* reference = pointer.get();
        if (reference != nullptr) {
            actor = reference->As<RE::Actor>();
        }
    }
    if (actor == nullptr || !IsHumanoidFemaleNpc(*actor, true, true)) {
        EmitNotice(Localization::Tr("npc.hud.no_target"));
        return;
    }

    const auto plan = manager.BuildNpcMorphPlan(*actor);
    if (!StartSession(*actor, plan)) {
        EmitNotice(Localization::Tr("npc.hud.open_failed"));
    }
}

auto Service::Impl::IsSessionActor(const RE::FormID a_formId) const -> bool
{
    std::scoped_lock lock{ mutex };
    return session.active && session.actorId == a_formId;
}

// ---------------------------------------------------------------------------
// Service facade
// ---------------------------------------------------------------------------

Service::Service()
    : m_impl(std::make_unique<Impl>())
{
}

Service::~Service() = default;

auto Service::GetSingleton() -> Service&
{
    static Service instance;
    return instance;
}

void Service::Start()
{
    m_impl->StartWorker();
}

auto Service::IsCapturingHotkey() const -> bool
{
    std::scoped_lock lock{ m_impl->mutex };
    return m_impl->captureHotkey;
}

void Service::BeginHotkeyCapture()
{
    {
        std::scoped_lock lock{ m_impl->mutex };
        m_impl->captureHotkey = true;
    }
    logger::info(
        "[NPC] Waiting for a new workbench hotkey (Escape or closing the menu cancels)");
}

void Service::CancelHotkeyCapture()
{
    {
        std::scoped_lock lock{ m_impl->mutex };
        m_impl->captureHotkey = false;
    }
    logger::info("[NPC] Hotkey capture cancelled");
}

auto Service::HasActiveSession() const -> bool
{
    std::scoped_lock lock{ m_impl->mutex };
    return m_impl->session.active;
}

auto Service::GetWorkbenchView() -> WorkbenchView
{
    m_impl->ValidateSessionOnMain(false);
    WorkbenchView view;
    std::scoped_lock lock{ m_impl->mutex };
    if (!m_impl->session.active) {
        view.playerUiSuppressed =
            Now() < m_impl->suppressPlayerUiUntil;
        return view;
    }
    const auto& session = m_impl->session;
    view.valid = true;
    view.actorId = session.actorId;
    view.actorName = session.actorName;
    view.sessionToken = session.token;
    view.profileId = session.plan.profileId;
    view.profileName = session.plan.profileName;
    view.stockingName = session.plan.stockingName;
    view.shoeName = session.plan.shoeName;
    view.source = session.plan.source;
    view.status =
        session.message.empty() ? session.plan.status : session.message;
    view.reason = session.plan.reason;
    view.message = session.message;
    view.profileVerified = session.plan.profileVerified;
    view.manualRequired = session.plan.manualRequired;
    view.hasShoe = session.plan.hasShoe;
    view.previewDirty = session.previewDirty;
    view.previewActive = session.previewDirty;
    view.savePending = session.savePending;
    view.saveFailed = session.saveFailed;
    view.heelElevation = session.plan.heelElevation;
    for (const auto& [name, _] : session.channelOrder) {
        const auto channel = std::ranges::find_if(
            session.plan.profileChannels, [&](const auto& entry) {
                return entry.name == name;
            });
        if (channel == session.plan.profileChannels.end()) {
            continue;
        }
        const auto value = session.previewValues.find(name);
        view.channels.push_back(WorkbenchChannel{
            name,
            value != session.previewValues.end() ? value->second
                                                 : channel->value,
            channel->min,
            channel->max,
        });
    }
    return view;
}

void Service::PreviewChannel(
    const std::string_view a_channel,
    const float a_value)
{
    m_impl->PreviewChannelOnMain(a_channel, a_value);
}

void Service::ResetPreview()
{
    m_impl->ResetPreviewOnMain();
}

void Service::RequestSave()
{
    m_impl->RequestSaveOnMain();
}

void Service::RequestClose()
{
    m_impl->EndSessionOnMain("user_close", true);
}

void Service::OnMenuOpened()
{
    // A hotkey-opened workbench must retain its actor across the framework's
    // open event. Normal opens start with no session because closing one ends it.
}

void Service::OnMenuClosed()
{
    {
        std::scoped_lock lock{ m_impl->mutex };
        m_impl->captureHotkey = false;
    }
    m_impl->EndSessionOnMain("menu_closed", false);
}

void Service::OnSettingsChanged()
{
    const auto settings = Manager::GetSingleton().GetSettings();
    const bool enabled =
        settings.npcAdaptation && !settings.safeUninstallMode;
    {
        std::scoped_lock lock{ m_impl->mutex };
        if (enabled) {
            m_impl->rescanRequested = true;
        } else {
            m_impl->cleanupRequested = true;
        }
    }
    m_impl->RequestWake(
        Now() + std::chrono::milliseconds(20));
}

void Service::OnSafeUninstall()
{
    OnSettingsChanged();
}

void Service::OnPostLoadGame(const bool a_success)
{
    bool hadSession = false;
    std::vector<std::pair<RE::FormID, std::vector<std::string>>> tracked;
    {
        std::scoped_lock lock{ m_impl->mutex };
        hadSession = m_impl->session.active;
        for (const auto& [formId, state] : m_impl->states) {
            if (state.lastApplied.empty()) {
                continue;
            }
            std::vector<std::string> names;
            names.reserve(state.lastApplied.size());
            for (const auto& [name, _] : state.lastApplied) {
                names.push_back(name);
            }
            tracked.emplace_back(formId, std::move(names));
        }
        m_impl->states.clear();
        m_impl->session = Impl::Session{};
        m_impl->captureHotkey = false;
        m_impl->cleanupRequested = false;
        m_impl->rescanRequested = a_success;
        m_impl->lastEnabled = false;
        m_impl->lastRevision =
            Manager::GetSingleton().GetSharedDataRevision();
        m_impl->nextRevisionCheck = Now() + kRevisionCheck;
        m_impl->nextPeriodicScan = Now() + kPeriodicScan;
        m_impl->lastSessionValidation = {};
        if (hadSession) {
            m_impl->suppressPlayerUiUntil =
                Now() + std::chrono::milliseconds(500);
        }
    }
    if (hadSession) {
        CloseMainWindowIfOpen();
    }

    auto& skee = SKEEIntegration::GetSingleton();
    if (!tracked.empty() && skee.IsAvailable()) {
        std::size_t cleaned = 0;
        for (const auto& [formId, names] : tracked) {
            auto* actor = FindActor(formId);
            if (actor == nullptr || actor->IsPlayerRef()) {
                continue;
            }
            bool touched = false;
            for (const auto& name : names) {
                if (skee.GetNamespacedMorphValue(*actor, name).has_value()) {
                    skee.ClearOwnNamespace(*actor, name);
                    touched = true;
                }
            }
            if (touched) {
                skee.QueueNpcModelUpdate(*actor);
                ++cleaned;
            }
        }
        logger::info(
            "[NPC] Load-time cleanup of previous in-memory states: tracked={} cleaned={}",
            tracked.size(),
            cleaned);
    }

    if (a_success) {
        m_impl->RequestWake(Now() + std::chrono::milliseconds(500));
    }
}

void Service::OnNewGame()
{
    OnPostLoadGame(true);
}

void Service::OnEquip(RE::Actor* a_actor, const bool a_equipped)
{
    if (a_actor == nullptr || a_actor->IsPlayerRef()) {
        return;
    }
    (void)a_equipped;
    const auto formId = a_actor->GetFormID();
    const auto settings = Manager::GetSingleton().GetSettings();
    bool hasState = false;
    {
        std::scoped_lock lock{ m_impl->mutex };
        hasState = m_impl->states.contains(formId);
    }
    if (!settings.npcAdaptation && !hasState) {
        return;
    }
    m_impl->ScheduleState(formId, kDebounce, true, true);
}

void Service::OnObjectLoaded(
    const RE::FormID a_formId,
    const bool a_loaded)
{
    if (a_formId == 0) {
        return;
    }
    auto& impl = *m_impl;
    bool hasState = false;
    {
        std::scoped_lock lock{ impl.mutex };
        hasState = impl.states.contains(a_formId);
    }
    if (!a_loaded) {
        if (hasState) {
            impl.ScheduleState(
                a_formId, std::chrono::milliseconds(0), true, false, true);
        }
        return;
    }
    if (!Manager::GetSingleton().GetSettings().npcAdaptation && !hasState) {
        return;
    }
    auto* actor = FindActor(a_formId);
    if (actor == nullptr || actor->IsPlayerRef()) {
        if (hasState) {
            impl.ScheduleState(
                a_formId, std::chrono::milliseconds(0), true, false, true);
        }
        return;
    }
    if (!IsHumanoidFemaleNpc(*actor, false, false)) {
        if (hasState) {
            impl.ScheduleState(
                a_formId, std::chrono::milliseconds(0), true, false, true);
        }
        return;
    }
    impl.ScheduleState(a_formId, kDebounce, true, true);
}

void Service::OnInitScript(RE::TESObjectREFR* a_ref)
{
    if (a_ref == nullptr) {
        return;
    }
    auto* actor = a_ref->As<RE::Actor>();
    if (actor == nullptr || actor->IsPlayerRef()) {
        return;
    }
    if (!Manager::GetSingleton().GetSettings().npcAdaptation) {
        return;
    }
    if (!IsHumanoidFemaleNpc(*actor, false, false)) {
        return;
    }
    m_impl->ScheduleState(
        actor->GetFormID(), kDebounce, true, true);
}

void Service::OnNiNodeUpdate(RE::TESObjectREFR* a_ref)
{
    if (a_ref == nullptr) {
        return;
    }
    auto* actor = a_ref->As<RE::Actor>();
    if (actor == nullptr || actor->IsPlayerRef()) {
        return;
    }
    if (!Manager::GetSingleton().GetSettings().npcAdaptation) {
        return;
    }
    if (!IsHumanoidFemaleNpc(*actor, false, false)) {
        return;
    }
    m_impl->ScheduleState(
        actor->GetFormID(), kDebounce, true, true);
}

void Service::OnMenuOpenClose(
    const std::string_view a_menuName,
    const bool a_opening)
{
    if (a_opening) {
        return;
    }
    static constexpr std::array<std::string_view, 9> kEquipmentMenus{
        "InventoryMenu",
        "ContainerMenu",
        "BarterMenu",
        "GiftMenu",
        "Crafting Menu",
        "RaceSex Menu",
        "FavoritesMenu",
        "MagicMenu",
        "MainMenu",
    };
    if (std::ranges::find(kEquipmentMenus, a_menuName) ==
        kEquipmentMenus.end()) {
        return;
    }
    const auto settings = Manager::GetSingleton().GetSettings();
    if (!settings.npcAdaptation) {
        return;
    }
    {
        std::scoped_lock lock{ m_impl->mutex };
        m_impl->rescanRequested = true;
    }
    m_impl->RequestWake(Now() + std::chrono::milliseconds(50));
}

void Service::OnCrosshairRef(RE::TESObjectREFR* a_ref)
{
    RE::FormID formId = 0;
    if (a_ref != nullptr) {
        if (auto* actor = a_ref->As<RE::Actor>(); actor != nullptr) {
            formId = actor->GetFormID();
        }
    }
    std::scoped_lock lock{ m_impl->mutex };
    m_impl->lastCrosshairActor = formId;
}

auto Service::OnInputEvent(RE::InputEvent* const* a_events) -> bool
{
    if (a_events == nullptr) {
        return false;
    }
    auto& impl = *m_impl;

    bool capturing = false;
    {
        std::scoped_lock lock{ impl.mutex };
        capturing = impl.captureHotkey;
    }

    for (auto* event = *a_events; event != nullptr; event = event->next) {
        if (event->GetDevice() != RE::INPUT_DEVICES::kKeyboard) {
            continue;
        }
        auto* button = event->AsButtonEvent();
        if (button == nullptr || !button->IsDown()) {
            continue;
        }
        const auto keyCode = button->GetIDCode();
        if (capturing) {
            (void)HandleHotkeyCaptureInput(event);
            return true;
        }

        const auto settings = Manager::GetSingleton().GetSettings();
        if (!settings.npcAdaptation || settings.npcWorkbenchHotkey == 0 ||
            keyCode != settings.npcWorkbenchHotkey) {
            continue;
        }
        if (auto* window = MenuFrameworkCompatibility::GetMainWindow();
            window != nullptr && window->IsOpen.load()) {
            return false;
        }
        {
            std::scoped_lock lock{ impl.mutex };
            if (impl.session.active) {
                return false;
            }
        }
        if (!GameplayInputAvailable()) {
            return false;
        }
        impl.HandleHotkeyOnMain();
        return true;
    }
    return false;
}

auto Service::OnMenuInputEvent(RE::InputEvent* a_event) -> bool
{
    return HandleHotkeyCaptureInput(a_event);
}

auto Service::HandleHotkeyCaptureInput(RE::InputEvent* a_event) -> bool
{
    if (a_event == nullptr ||
        a_event->GetDevice() != RE::INPUT_DEVICES::kKeyboard) {
        return false;
    }
    auto* button = a_event->AsButtonEvent();
    if (button == nullptr || !button->IsDown()) {
        return false;
    }
    {
        std::scoped_lock lock{ m_impl->mutex };
        if (!m_impl->captureHotkey) {
            return false;
        }
    }

    const auto keyCode = button->GetIDCode();
    if (keyCode == 0) {
        return true;
    }
    if (keyCode == 0x01) {
        CancelHotkeyCapture();
        return true;
    }
    Manager::GetSingleton().SetNpcWorkbenchHotkey(keyCode);
    {
        std::scoped_lock lock{ m_impl->mutex };
        m_impl->captureHotkey = false;
    }
    logger::info("[NPC] Captured workbench hotkey code={}", keyCode);
    return true;
}

namespace {

class NpcEquipSink final : public RE::BSTEventSink<RE::TESEquipEvent> {
public:
    auto ProcessEvent(const RE::TESEquipEvent* a_event,
                      RE::BSTEventSource<RE::TESEquipEvent>*) -> RE::BSEventNotifyControl override
    {
        if (a_event != nullptr && a_event->actor != nullptr) {
            if (auto* actor = a_event->actor->As<RE::Actor>();
                actor != nullptr && !actor->IsPlayerRef()) {
                Service::GetSingleton().OnEquip(actor, a_event->equipped);
            }
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};

class NpcObjectLoadedSink final : public RE::BSTEventSink<RE::TESObjectLoadedEvent> {
public:
    auto ProcessEvent(const RE::TESObjectLoadedEvent* a_event,
                      RE::BSTEventSource<RE::TESObjectLoadedEvent>*) -> RE::BSEventNotifyControl override
    {
        if (a_event != nullptr) {
            Service::GetSingleton().OnObjectLoaded(
                a_event->formID, a_event->loaded);
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};

class NpcInitScriptSink final : public RE::BSTEventSink<RE::TESInitScriptEvent> {
public:
    auto ProcessEvent(const RE::TESInitScriptEvent* a_event,
                      RE::BSTEventSource<RE::TESInitScriptEvent>*) -> RE::BSEventNotifyControl override
    {
        if (a_event != nullptr) {
            Service::GetSingleton().OnInitScript(
                a_event->objectInitialized.get());
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};

class NpcMenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    auto ProcessEvent(const RE::MenuOpenCloseEvent* a_event,
                      RE::BSTEventSource<RE::MenuOpenCloseEvent>*) -> RE::BSEventNotifyControl override
    {
        if (a_event != nullptr) {
            Service::GetSingleton().OnMenuOpenClose(
                a_event->menuName.c_str(), a_event->opening);
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};

class NpcCrosshairSink final : public RE::BSTEventSink<SKSE::CrosshairRefEvent> {
public:
    auto ProcessEvent(const SKSE::CrosshairRefEvent* a_event,
                      RE::BSTEventSource<SKSE::CrosshairRefEvent>*) -> RE::BSEventNotifyControl override
    {
        if (a_event != nullptr) {
            Service::GetSingleton().OnCrosshairRef(
                a_event->crosshairRef.get());
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};

class NpcNiNodeSink final : public RE::BSTEventSink<SKSE::NiNodeUpdateEvent> {
public:
    auto ProcessEvent(const SKSE::NiNodeUpdateEvent* a_event,
                      RE::BSTEventSource<SKSE::NiNodeUpdateEvent>*) -> RE::BSEventNotifyControl override
    {
        if (a_event != nullptr) {
            Service::GetSingleton().OnNiNodeUpdate(a_event->reference);
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};

class NpcInputSink final : public RE::BSTEventSink<RE::InputEvent*> {
public:
    auto ProcessEvent(RE::InputEvent* const* a_event,
                      RE::BSTEventSource<RE::InputEvent*>*) -> RE::BSEventNotifyControl override
    {
        return Service::GetSingleton().OnInputEvent(a_event)
                   ? RE::BSEventNotifyControl::kStop
                   : RE::BSEventNotifyControl::kContinue;
    }
};

bool __stdcall OnMenuFrameworkInput(RE::InputEvent* a_event)
{
    return Service::GetSingleton().OnMenuInputEvent(a_event);
}

NpcEquipSink g_equipSink;
NpcObjectLoadedSink g_objectLoadedSink;
NpcInitScriptSink g_initScriptSink;
NpcMenuSink g_menuSink;
NpcCrosshairSink g_crosshairSink;
NpcNiNodeSink g_niNodeSink;
NpcInputSink g_inputSink;

}  // namespace

void Register()
{
    static bool registered = false;
    if (registered) {
        return;
    }
    registered = true;

    if (auto* scripts = RE::ScriptEventSourceHolder::GetSingleton();
        scripts != nullptr) {
        scripts->AddEventSink<RE::TESEquipEvent>(&g_equipSink);
        scripts->AddEventSink<RE::TESObjectLoadedEvent>(&g_objectLoadedSink);
        scripts->AddEventSink<RE::TESInitScriptEvent>(&g_initScriptSink);
    } else {
        logger::warn("[NPC] ScriptEventSourceHolder unavailable");
    }
    if (auto* ui = RE::UI::GetSingleton(); ui != nullptr) {
        ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_menuSink);
    }
    if (auto* crosshair = SKSE::GetCrosshairRefEventSource();
        crosshair != nullptr) {
        crosshair->AddEventSink<SKSE::CrosshairRefEvent>(&g_crosshairSink);
    }
    if (auto* niNode = SKSE::GetNiNodeUpdateEventSource();
        niNode != nullptr) {
        niNode->AddEventSink<SKSE::NiNodeUpdateEvent>(&g_niNodeSink);
    }
    if (auto* input = RE::BSInputDeviceManager::GetSingleton();
        input != nullptr) {
        input->AddEventSink<RE::InputEvent*>(&g_inputSink);
    } else {
        logger::warn("[NPC] Input device manager unavailable; hotkey disabled");
    }
    if (MenuFrameworkCompatibility::RegisterInputEvent(
            &OnMenuFrameworkInput)) {
        logger::info(
            "[NPC] Menu framework input-event capture hook registered");
    } else {
        logger::info(
            "[NPC] Menu framework input-event capture hook unavailable; using global input sink");
    }
    Service::GetSingleton().Start();
    logger::info("[NPC] Event sinks registered");
}

}  // namespace CosAdaptive::NpcAdaptation
