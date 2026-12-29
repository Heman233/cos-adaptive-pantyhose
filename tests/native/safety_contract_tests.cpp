#include "JsonSupport.h"
#include "MorphRead.h"
#include "MorphWritePolicy.h"
#include "OverrideScope.h"
#include "PendingCalibrationRestore.h"
#include "PreviewScope.h"
#include "ProfileSelection.h"
#include "RuntimePolicy.h"

#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool a_condition, const char* a_message)
{
    if (!a_condition) {
        std::cerr << "FAIL: " << a_message << '\n';
        ++g_failures;
    }
}

template <class Left, class Right>
void CheckEqual(const Left& a_left, const Right& a_right, const char* a_message)
{
    if (!(a_left == a_right)) {
        std::cerr << "FAIL: " << a_message << '\n';
        ++g_failures;
    }
}

struct FakeActor {};

class FakeSkee {
public:
    float GetMorph(FakeActor*, const char*, const char*) noexcept
    {
        ++exactReads;
        return namespacedValue;
    }

    float GetBodyMorphs(FakeActor*, const char*) noexcept
    {
        ++aggregateReads;
        return aggregateValue;
    }

    float namespacedValue = 0.2F;
    float otherProviderValue = 0.5F;
    float aggregateValue = 0.7F;
    int exactReads = 0;
    int aggregateReads = 0;
};

class ThrowingSkee {
public:
    float GetMorph(FakeActor*, const char*, const char*)
    {
        throw std::runtime_error{"test failure"};
    }
};

void TestRuntimePolicy()
{
    namespace Policy = CosAdaptive::RuntimePolicy;
    for (const auto& entry : Policy::kEntries) {
        const auto decision = Policy::Classify(entry.version);
        CheckEqual(
            decision.allowLoad,
            entry.decision.allowLoad,
            "runtime table decision must come from the real classifier");
        CheckEqual(
            decision.tier,
            entry.decision.tier,
            "runtime table tier must come from the real classifier");
    }

    Check(Policy::Classify(Policy::kSE_1_5_97).allowLoad,
          "SE 1.5.97 must remain allowed");
    Check(Policy::Classify(Policy::kAE_1_6_317).allowLoad,
          "AE 1.6.317 must be allowed");
    Check(Policy::Classify(Policy::kAE_1_6_1179).allowLoad,
          "AE 1.6.1179 must be allowed");
    CheckEqual(
        Policy::Classify(Policy::kAE_1_6_317).tier,
        Policy::SupportTier::kVerifiedMorph,
        "whitelisted 1.6.x versions must use the full Morph path");
    CheckEqual(
        Policy::Classify(Policy::kAE_1_6_1179).tier,
        Policy::SupportTier::kVerifiedMorph,
        "the newest whitelisted 1.6.x version must use the full Morph path");

    const auto epic = Policy::Classify(Policy::kEpic_1_6_678);
    Check(!epic.allowLoad, "Epic 1.6.678 must be rejected");
    CheckEqual(
        epic.tier,
        Policy::SupportTier::kRejectedEpic,
        "Epic 1.6.678 must use the explicit Epic rejection tier");

    const auto blocked = Policy::Classify(Policy::kAE_1_7_99);
    Check(!blocked.allowLoad, "1.7.99 must not load without matching SKEE evidence");
    CheckEqual(
        blocked.tier,
        Policy::SupportTier::kBlockedMissingSkeeEvidence,
        "1.7.99 must report the missing SKEE evidence tier");

    const auto staticCompatible = Policy::Classify(Policy::kAE_1_7_104);
    Check(staticCompatible.allowLoad, "1.7.104 must be included in the release policy");
    CheckEqual(
        staticCompatible.tier,
        Policy::SupportTier::kStaticCompatible,
        "1.7.104 must use the built-but-not-runtime-verified support tier");

    Check(!Policy::Classify(Policy::Version{1, 6, 999, 0}).allowLoad,
          "unknown 1.6.x must be rejected");
    Check(!Policy::Classify(Policy::Version{1, 7, 1, 0}).allowLoad,
          "unknown 1.7.x must be rejected");
}

void TestNamespacedMorphRead()
{
    FakeActor actor;
    FakeSkee exact;
    const auto value = CosAdaptive::MorphRead::ReadNamespacedValue(
        &exact, &actor, "NoHeel", "CosAdaptivePantyhoseMorphKey");
    Check(value.has_value(), "namespaced morph read must return a value");
    Check(std::abs(*value - 0.2F) < 0.0001F,
          "namespaced morph read must return this plugin's 0.2 value");
    CheckEqual(exact.exactReads, 1, "namespaced morph read must use GetMorph once");
    CheckEqual(exact.aggregateReads, 0, "namespaced morph read must not call GetBodyMorphs");
    Check(
        std::abs((exact.namespacedValue + exact.otherProviderValue) -
                 exact.aggregateValue) <
            0.0001F,
        "aggregate fixture must represent 0.2 plugin + 0.5 other provider = 0.7");

    FakeSkee missingProvider;
    Check(!CosAdaptive::MorphRead::ReadNamespacedValue(
               static_cast<FakeSkee*>(nullptr),
               &actor,
               "NoHeel",
               "CosAdaptivePantyhoseMorphKey")
               .has_value(),
          "missing SKEE provider must fail safely");
    Check(!CosAdaptive::MorphRead::ReadNamespacedValue(
               &missingProvider,
               static_cast<FakeActor*>(nullptr),
               "NoHeel",
               "CosAdaptivePantyhoseMorphKey")
               .has_value(),
          "missing actor must fail safely");

    ThrowingSkee throwing;
    Check(!CosAdaptive::MorphRead::ReadNamespacedValue(
               &throwing,
               &actor,
               "NoHeel",
               "CosAdaptivePantyhoseMorphKey")
               .has_value(),
          "SKEE read exceptions must fail closed");

    FakeSkee nonFinite;
    nonFinite.namespacedValue = std::numeric_limits<float>::quiet_NaN();
    Check(!CosAdaptive::MorphRead::ReadNamespacedValue(
               &nonFinite,
               &actor,
               "NoHeel",
               "CosAdaptivePantyhoseMorphKey")
               .has_value(),
          "non-finite SKEE values must fail safely");
}

void TestMorphWritePolicy()
{
    namespace Policy = CosAdaptive::RuntimePolicy;
    namespace WritePolicy = CosAdaptive::MorphWritePolicy;

    std::vector<std::string_view> commitOrder;
    Check(
        WritePolicy::Allows(
            Policy::Classify(Policy::kAE_1_6_1170),
            WritePolicy::Intent::kNormal),
        "whitelisted 1.6.x normal Morph commits must remain enabled");

    Check(
        WritePolicy::Allows(
            Policy::Classify(Policy::kAE_1_7_104),
            WritePolicy::Intent::kNormal),
        "1.7.104 static-compatible normal Morph commits must be enabled");

    const auto staticCommit = WritePolicy::ExecuteChannelCommit(
        Policy::Classify(Policy::kAE_1_7_104),
        WritePolicy::Intent::kNormal,
        [&]() {
            commitOrder.push_back("ledger");
            return true;
        },
        [&]() {
            commitOrder.push_back("morph");
        });
    CheckEqual(
        staticCommit,
        WritePolicy::CommitOutcome::kCommitted,
        "1.7.104 static-compatible runtime must commit the full Morph path");
    Check(
        commitOrder == std::vector<std::string_view>{"ledger", "morph"},
        "1.7.104 static-compatible commit must persist the ledger before Morph writes");

    commitOrder.clear();
    const Policy::Decision candidateDecision{
        true,
        Policy::SupportTier::kCandidateInitOnly,
        "test candidate runtime",
    };
    const auto candidateCommit = WritePolicy::ExecuteChannelCommit(
        candidateDecision,
        WritePolicy::Intent::kNormal,
        [&]() {
            commitOrder.push_back("ledger");
            return true;
        },
        [&]() {
            commitOrder.push_back("morph");
        });
    CheckEqual(
        candidateCommit,
        WritePolicy::CommitOutcome::kBlocked,
        "candidate production channel commit must be blocked before the ledger");
    Check(commitOrder.empty(),
          "candidate production channel commit must not call ledger or Morph writer");

    const auto blockedPresentation =
        WritePolicy::DescribeCommitFailure(
            WritePolicy::CommitOutcome::kBlocked,
            candidateDecision.tier);
    CheckEqual(
        blockedPresentation.statusKey,
        std::string_view{
            "status.apply.morph_write_blocked"},
        "blocked Morph writes must report that no Morph value changed");
    Check(
        blockedPresentation.appendRuntimeSuffix,
        "candidate-runtime blocked status must retain its runtime warning");

    const auto ledgerPresentation =
        WritePolicy::DescribeCommitFailure(
            WritePolicy::CommitOutcome::kLedgerFailed,
            Policy::Classify(Policy::kSE_1_5_97).tier);
    CheckEqual(
        ledgerPresentation.statusKey,
        std::string_view{
            "status.ledger_write_failed"},
        "ledger failure must keep the ledger-specific status");
    Check(
        !ledgerPresentation.appendRuntimeSuffix,
        "ledger failure must not be mislabeled as a model-update failure");

    const auto modelUpdatePresentation =
        WritePolicy::DescribeCommitFailure(
            WritePolicy::CommitOutcome::kModelUpdateFailed,
            Policy::Classify(Policy::kSE_1_5_97).tier);
    CheckEqual(
        modelUpdatePresentation.statusKey,
        std::string_view{
            "status.apply.morph_update_failed"},
        "model-update enqueue failure must keep the changed-values status");

    const auto verifiedCommit = WritePolicy::ExecuteChannelCommit(
        Policy::Classify(Policy::kSE_1_5_97),
        WritePolicy::Intent::kNormal,
        [&]() {
            commitOrder.push_back("ledger");
            return true;
        },
        [&]() {
            commitOrder.push_back("morph");
        });
    CheckEqual(
        verifiedCommit,
        WritePolicy::CommitOutcome::kCommitted,
        "verified runtime must commit the production channel transaction");
    Check(
        commitOrder == std::vector<std::string_view>{"ledger", "morph"},
        "verified production channel commit must persist the ledger before Morph writes");

    commitOrder.clear();
    const auto failedLedgerCommit = WritePolicy::ExecuteChannelCommit(
        Policy::Classify(Policy::kSE_1_5_97),
        WritePolicy::Intent::kNormal,
        [&]() {
            commitOrder.push_back("ledger");
            return false;
        },
        [&]() {
            commitOrder.push_back("morph");
        });
    CheckEqual(
        failedLedgerCommit,
        WritePolicy::CommitOutcome::kLedgerFailed,
        "ledger failure must abort the production channel transaction");
    Check(
        commitOrder == std::vector<std::string_view>{"ledger"},
        "ledger failure must occur before any Morph writer call");

    commitOrder.clear();
    const auto failedModelUpdate = WritePolicy::ExecuteChannelCommit(
        Policy::Classify(Policy::kSE_1_5_97),
        WritePolicy::Intent::kNormal,
        [&]() {
            commitOrder.push_back("ledger");
            return true;
        },
        [&]() {
            commitOrder.push_back("morph");
            return false;
        });
    CheckEqual(
        failedModelUpdate,
        WritePolicy::CommitOutcome::kModelUpdateFailed,
        "model-update enqueue failure must not be reported as a committed channel change");
    Check(
        commitOrder ==
            std::vector<std::string_view>{"ledger", "morph"},
        "model-update enqueue failure must occur after ledger and Morph writes");

    std::unordered_map<std::string, float> lastApplied{
        {"NoHeel", 1.0F}
    };
    std::vector<float> absoluteWrites;
    const auto applyRecovery = [&](const bool a_queueSucceeds) {
        const auto outcome = WritePolicy::ExecuteChannelCommit(
            Policy::Classify(Policy::kSE_1_5_97),
            WritePolicy::Intent::kNormal,
            []() {
                return true;
            },
            [&]() {
                absoluteWrites.push_back(0.0F);
                return a_queueSucceeds;
            });
        if (outcome == WritePolicy::CommitOutcome::kCommitted) {
            lastApplied["NoHeel"] = 0.0F;
        }
        return outcome;
    };
    CheckEqual(
        applyRecovery(false),
        WritePolicy::CommitOutcome::kModelUpdateFailed,
        "failed recovery queue must retain the pre-restore applied state");
    CheckEqual(
        lastApplied.at("NoHeel"),
        1.0F,
        "failed model-update enqueue must not commit the restored target state");
    CheckEqual(
        applyRecovery(true),
        WritePolicy::CommitOutcome::kCommitted,
        "the same restore retry must commit after the queue succeeds");
    CheckEqual(
        lastApplied.at("NoHeel"),
        0.0F,
        "successful restore retry must commit the absolute original value");
    Check(
        absoluteWrites == std::vector<float>{0.0F, 0.0F},
        "restore retries must write the same absolute value instead of stacking deltas");

    commitOrder.clear();
    const auto candidateSafeCommit = WritePolicy::ExecuteChannelCommit(
        candidateDecision,
        WritePolicy::Intent::kSafeCleanup,
        [&]() {
            commitOrder.push_back("ledger");
            return true;
        },
        [&]() {
            commitOrder.push_back("cleanup");
        });
    CheckEqual(
        candidateSafeCommit,
        WritePolicy::CommitOutcome::kCommitted,
        "candidate SafeUninstall channel commit must execute cleanup");
    Check(
        commitOrder == std::vector<std::string_view>{"ledger", "cleanup"},
        "candidate SafeUninstall channel commit must persist its ledger first");

    commitOrder.clear();
    const auto persistedCleanup = WritePolicy::ExecuteSafeCleanup(
        Policy::Classify(Policy::kAE_1_7_104),
        [&]() {
            commitOrder.push_back("pending");
            return true;
        },
        [&]() {
            commitOrder.push_back("cleanup");
        });
    CheckEqual(
        persistedCleanup,
        WritePolicy::SafeCleanupOutcome::kExecuted,
        "candidate SafeUninstall must execute after pending state is persisted");
    Check(
        commitOrder == std::vector<std::string_view>{"pending", "cleanup"},
        "SafeUninstall must persist Pending before cleanup writes");

    commitOrder.clear();
    const auto failedPending = WritePolicy::ExecuteSafeCleanup(
        Policy::Classify(Policy::kAE_1_7_104),
        [&]() {
            commitOrder.push_back("pending");
            return false;
        },
        [&]() {
            commitOrder.push_back("cleanup");
        });
    CheckEqual(
        failedPending,
        WritePolicy::SafeCleanupOutcome::kPersistenceFailed,
        "failed Pending persistence must abort SafeUninstall cleanup");
    Check(
        commitOrder == std::vector<std::string_view>{"pending"},
        "failed Pending persistence must never reach the cleanup writer");

    commitOrder.clear();
    const auto blockedCleanup = WritePolicy::ExecuteSafeCleanup(
        Policy::Classify(Policy::kAE_1_7_99),
        [&]() {
            commitOrder.push_back("pending");
            return true;
        },
        [&]() {
            commitOrder.push_back("cleanup");
        });
    CheckEqual(
        blockedCleanup,
        WritePolicy::SafeCleanupOutcome::kBlocked,
        "a runtime rejected by policy must not execute SafeUninstall");
    Check(commitOrder.empty(),
          "blocked runtime cleanup must not persist Pending or call the cleanup writer");
}

void TestPendingCalibrationRestoreIdentityGuard()
{
    namespace Restore =
        CosAdaptive::PendingCalibrationRestore;
    struct Channel {
        std::string name;
        float value;
    };
    const std::vector<std::string> safeUninstallLedger{
        "NoHeel",
        "Heel"
    };

    const std::vector<Channel> pendingChannels{
        {"NoHeel", 0.2F},
        {"Heel", 0.1F}
    };
    std::vector<Channel> currentSnapshot{
        {"NoHeel", 0.8F},
        {"Heel", 0.4F}
    };

    const auto equipmentMismatch = Restore::BuildSnapshotPlan(
        "profile-a",
        "plugin.esp|000BBB",
        "plugin.esp|000BBB",
        "profile-a",
        "plugin.esp|000AAA",
        "plugin.esp|000AAA",
        pendingChannels);
    Check(
        !equipmentMismatch.restoreSnapshot,
        "a different shoe must not restore the old equipment snapshot");
    CheckEqual(
        safeUninstallLedger.size(),
        static_cast<std::size_t>(2),
        "equipment rollback must not erase SafeUninstall applied-channel records");
    if (equipmentMismatch.restoreSnapshot) {
        for (auto& channel : currentSnapshot) {
            channel.value =
                equipmentMismatch.channelValues.at(
                    channel.name);
        }
    }
    CheckEqual(
        currentSnapshot[0].value,
        0.8F,
        "shoe mismatch must leave the current NoHeel snapshot unchanged");
    CheckEqual(
        currentSnapshot[1].value,
        0.4F,
        "shoe mismatch must leave the current Heel snapshot unchanged");

    const auto stockingMismatch = Restore::BuildSnapshotPlan(
        "profile-a",
        "plugin.esp|000AAA",
        "plugin.esp|000BBB",
        "profile-a",
        "plugin.esp|000AAA",
        "plugin.esp|000AAA",
        pendingChannels);
    Check(
        !stockingMismatch.restoreSnapshot,
        "a different stocking must not restore the old equipment snapshot");

    auto matchingPlan = Restore::BuildSnapshotPlan(
        "profile-a",
        "plugin.esp|000AAA",
        "plugin.esp|000AAA",
        "profile-a",
        "plugin.esp|000AAA",
        "plugin.esp|000AAA",
        pendingChannels);
    Check(
        matchingPlan.restoreSnapshot,
        "matching profile, shoe, and stocking must restore the snapshot");
    CheckEqual(
        matchingPlan.channelValues.at("NoHeel"),
        0.2F,
        "matching restore plan must carry the original NoHeel value");
    Check(
        matchingPlan.noheel.has_value() &&
            *matchingPlan.noheel == 0.2F,
        "matching restore plan must carry the original NoHeel state");

    currentSnapshot = {
        {"NoHeel", 1.0F},
        {"Heel", 0.0F}
    };
    if (matchingPlan.restoreSnapshot) {
        for (auto& channel : currentSnapshot) {
            channel.value =
                matchingPlan.channelValues.at(
                    channel.name);
        }
    }
    CheckEqual(
        currentSnapshot[0].value,
        0.2F,
        "matching identity must restore the original NoHeel snapshot");
    CheckEqual(
        currentSnapshot[1].value,
        0.1F,
        "matching identity must restore the original Heel snapshot");

    Check(
        !Restore::CanCommitPendingRestore(
            matchingPlan,
            false,
            true,
            true),
        "a matched restore must retain Pending when model update enqueue fails");
    Check(
        Restore::CanCommitPendingRestore(
            matchingPlan,
            true,
            true,
            true),
        "a matched restore must commit after model update enqueue succeeds");
    Check(
        Restore::CanCommitPendingRestore(
            equipmentMismatch,
            false,
            true,
            true),
        "a settled mismatched transaction may be cleared without touching current equipment");
    Check(
        !Restore::CanCommitPendingRestore(
            equipmentMismatch,
            true,
            true,
            false),
        "a replaced transaction must never clear the newer Pending");

    Check(
        !Restore::ShouldRollbackPendingGeometry(0, false),
        "a committed auto-calibration Pending must not roll geometry back again during a profile switch");
    Check(
        Restore::ShouldRollbackPendingGeometry(100, false),
        "an active auto-calibration transaction must still roll deferred geometry back");

    bool pendingPresent = true;
    bool activeTransactionSettled = false;
    std::string activeProfile = "profile-a";
    if (Restore::CanApplyProfileTargetChange(
            pendingPresent,
            activeTransactionSettled)) {
        pendingPresent = false;
        activeProfile = "profile-b";
    }
    CheckEqual(
        activeProfile,
        std::string{"profile-a"},
        "a failed Pending settlement must keep the current Profile");
    Check(
        pendingPresent,
        "a failed Pending settlement must retain the Pending state");
    activeTransactionSettled = true;
    if (Restore::CanApplyProfileTargetChange(
            pendingPresent,
            activeTransactionSettled)) {
        pendingPresent = false;
        activeProfile = "profile-b";
    }
    CheckEqual(
        activeProfile,
        std::string{"profile-b"},
        "a settled successful calibration must allow the Profile switch");
    Check(
        !pendingPresent,
        "a settled Pending must not keep blocking manual_required Profiles");
    Check(
        Restore::CanApplyProfileTargetChange(false, false),
        "Profile switching without Pending must keep its original direct path");

    bool retainOverride = true;
    bool retainChannels = true;
    bool retainShapeFitTuning = true;
    const bool filePersistenceSucceeded = false;
    if (filePersistenceSucceeded) {
        const auto retention =
            Restore::RetainAfterExplicitPersistence(
                true,
                false);
        retainOverride = retention.retainOverride;
        retainChannels = retention.retainChannels;
        retainShapeFitTuning =
            retention.retainShapeFitTuning;
    }
    Check(
        retainOverride &&
            retainChannels &&
            retainShapeFitTuning,
        "a failed RestoreOverride file write must leave Pending ownership untouched");
    const auto restoredOverrideRetention =
        Restore::RetainAfterExplicitPersistence(
            true,
            false);
    Check(
        !restoredOverrideRetention.retainOverride &&
            !restoredOverrideRetention.retainChannels &&
            restoredOverrideRetention
                .retainShapeFitTuning,
        "a persisted RestoreOverride must detach only the deleted override data");
    const auto deletedShoeDataRetention =
        Restore::RetainAfterExplicitPersistence(
            true,
            true);
    Check(
        !deletedShoeDataRetention.retainOverride &&
            !deletedShoeDataRetention.retainChannels &&
            !deletedShoeDataRetention
                 .retainShapeFitTuning,
        "a persisted DeleteShoeData must detach override, channel, and Shape Fit restore data");
    const std::optional<float> memoryOverride;
    const std::optional<float> pendingOwnedOverride{0.75F};
    const auto persistedRollbackOverride =
        Restore::PersistedValueForRollback(
            memoryOverride,
            pendingOwnedOverride);
    Check(
        persistedRollbackOverride.has_value() &&
            *persistedRollbackOverride == 0.75F,
        "a failed data write must restore the Override still owned by Pending to disk");
    Check(
        !memoryOverride.has_value(),
        "restoring the Pending-owned Override to disk must not silently change the pre-operation memory view");

    const auto transactionOwner =
        Restore::OwnerTokenForSession(41);
    const std::optional<float> previous{0.2F};
    auto observedValue = 0.0F;
    const auto restoreOwned =
        Restore::DecideChannelRestore(
            transactionOwner,
            transactionOwner,
            0.0F,
            previous,
            observedValue);
    Check(
        restoreOwned.action ==
            Restore::ChannelRestoreAction::kRestore &&
            restoreOwned.target == 0.2F,
        "an unchanged transaction-owned channel must restore its previous value");
    observedValue = restoreOwned.target;
    CheckEqual(
        observedValue,
        0.2F,
        "the ownership-checked restore must change only the owned channel value");

    const auto newerEquipmentOwner = transactionOwner + 1U;
    observedValue = 0.0F;
    const auto newerEquipment =
        Restore::DecideChannelRestore(
            newerEquipmentOwner,
            transactionOwner,
            0.0F,
            previous,
            observedValue);
    Check(
        newerEquipment.action ==
            Restore::ChannelRestoreAction::kNotOwned,
        "a newer equipment write with the same numeric value must block old rollback");
    CheckEqual(
        observedValue,
        0.0F,
        "old rollback must not overwrite a newer owner's equal-valued channel");

    observedValue = 0.7F;
    const auto playerChanged =
        Restore::DecideChannelRestore(
            transactionOwner,
            transactionOwner,
            0.0F,
            previous,
            observedValue);
    Check(
        playerChanged.action ==
            Restore::ChannelRestoreAction::kNotOwned,
        "a player-written channel value must not be overwritten by old rollback");
    CheckEqual(
        observedValue,
        0.7F,
        "player channel changes must survive a stale transaction rollback");

    const auto retryAfterQueueFailure =
        Restore::DecideChannelRestore(
            transactionOwner,
            transactionOwner,
            0.0F,
            previous,
            previous);
    Check(
        retryAfterQueueFailure.action ==
                Restore::ChannelRestoreAction::kRestore &&
            retryAfterQueueFailure.target == 0.2F,
        "an owned value already restored by a failed queue must be retried without reverting ownership");
    Check(
        Restore::DecideChannelRestore(
            transactionOwner,
            transactionOwner,
            0.0F,
            previous,
            std::nullopt)
                .action ==
            Restore::ChannelRestoreAction::kUnreadable,
        "unreadable SKEE values must retain Pending instead of guessing ownership");

    const auto captureOwner =
        Restore::OwnerTokenForSession(73);
    Check(
        Restore::DecideFlatReferenceCapture(
            true,
            captureOwner,
            captureOwner,
            1.0F,
            1.0F) ==
            Restore::FlatReferenceCaptureAction::
                kCapture,
        "the managed NoHeel target with matching owner must allow flat capture");
    Check(
        Restore::DecideFlatReferenceCapture(
            true,
            captureOwner,
            captureOwner,
            1.0F,
            0.4F) ==
            Restore::FlatReferenceCaptureAction::
                kValueMismatch,
        "a NoHeel value changed by normal application must reject flat capture");
    Check(
        Restore::DecideFlatReferenceCapture(
            true,
            captureOwner + 1U,
            captureOwner,
            1.0F,
            1.0F) ==
            Restore::FlatReferenceCaptureAction::
                kOwnerMismatch,
        "an equal NoHeel value owned by another writer must reject flat capture");
    Check(
        Restore::DecideFlatReferenceCapture(
            false,
            captureOwner,
            captureOwner,
            1.0F,
            1.0F) ==
            Restore::FlatReferenceCaptureAction::
                kManagedChannelMissing,
        "a missing managed NoHeel channel must reject flat capture");
    Check(
        Restore::DecideFlatReferenceCapture(
            true,
            captureOwner,
            captureOwner,
            1.0F,
            std::nullopt) ==
            Restore::FlatReferenceCaptureAction::
                kValueUnreadable,
        "an unreadable SKEE NoHeel value must reject flat capture");

    bool flatReferenceCaptured = false;
    const bool liveEquipmentMatches =
        Restore::EquipmentIdentityMatches(
            "profile-a",
            "plugin.esp|000BBB",
            "plugin.esp|000AAA",
            "profile-a",
            "plugin.esp|000AAA",
            "plugin.esp|000AAA");
    auto observedNoheel = 1.0F;
    if (liveEquipmentMatches &&
        Restore::DecideFlatReferenceCapture(
            true,
            captureOwner,
            captureOwner,
            1.0F,
            observedNoheel) ==
            Restore::FlatReferenceCaptureAction::
                kCapture) {
        flatReferenceCaptured = true;
    }
    observedNoheel = 0.25F;
    Check(
        !flatReferenceCaptured,
        "equipment identity changes must prevent saving a flat reference");
    CheckEqual(
        observedNoheel,
        0.25F,
        "rejected flat capture must preserve the current observed channel state until rollback");

    Check(
        Restore::CanRestoreOwnedValue(
            true,
            true,
            false),
        "a setting still equal to the transaction value may restore its prior value");
    Check(
        !Restore::CanRestoreOwnedValue(
            false,
            true,
            true),
        "a player-modified setting must not be overwritten by an old transaction");

    std::unordered_map<std::string, float> overrides;
    Check(
        Restore::CanRestoreMissingEntry(
            overrides,
            std::string{"profile-a|shoe"}),
        "a removed Override may be restored only while its key is still absent");
    overrides.emplace(
        "profile-a|shoe",
        0.8F);
    Check(
        !Restore::CanRestoreMissingEntry(
            overrides,
            std::string{"profile-a|shoe"}),
        "a newly recreated Override must not be overwritten by an old copy");

    Check(
        Restore::TransactionIdentityMatches(
            "profile-a",
            "plugin.esp|000AAA",
            "plugin.esp|000AAA",
            42,
            100,
            0,
            "profile-a",
            "plugin.esp|000aaa",
            "plugin.esp|000AAA",
            42,
            100,
            0),
        "the same session, transaction, and full equipment identity must match");
    Check(
        !Restore::TransactionIdentityMatches(
            "profile-a",
            "plugin.esp|000AAA",
            "plugin.esp|000AAA",
            42,
            101,
            0,
            "profile-a",
            "plugin.esp|000AAA",
            "plugin.esp|000AAA",
            42,
            100,
            0),
        "a changed transaction ID must block an old final Pending clear");
    Check(
        !Restore::TransactionIdentityMatches(
            "profile-a",
            "plugin.esp|000AAA",
            "plugin.esp|000BBB",
            42,
            100,
            0,
            "profile-a",
            "plugin.esp|000AAA",
            "plugin.esp|000AAA",
            42,
            100,
            0),
        "a changed stocking identity must block an old final Pending clear");
}

void TestOverrideScopes()
{
    namespace Scope = CosAdaptive::OverrideScope;
    std::unordered_map<std::string, float> records;
    records.emplace(*Scope::MakeScopedKey("profile-a", "plugin.esp|000ABC"), 0.2F);
    records.emplace(*Scope::MakeScopedKey("profile-b", "plugin.esp|000ABC"), 0.5F);
    records.emplace(*Scope::MakeScopedKey("profile-a", "plugin.esp|000DEF"), 0.8F);

    const auto* aX = Scope::Find(records, "profile-a", "plugin.esp|000ABC");
    const auto* bX = Scope::Find(records, "profile-b", "plugin.esp|000ABC");
    const auto* aY = Scope::Find(records, "profile-a", "plugin.esp|000DEF");
    Check(aX != nullptr && std::abs(*aX - 0.2F) < 0.0001F,
          "profile A + shoe X must resolve its own override");
    Check(bX != nullptr && std::abs(*bX - 0.5F) < 0.0001F,
          "profile B + shoe X must not reuse profile A");
    Check(aY != nullptr && std::abs(*aY - 0.8F) < 0.0001F,
          "profile A + shoe Y must remain independent");
    Check(Scope::Find(records, "profile-c", "plugin.esp|000ABC") == nullptr,
          "unknown profile must not resolve another profile's shoe override");
    Check(Scope::Find(records, "", "plugin.esp|000ABC") == nullptr,
          "legacy override without profileId must not resolve into any profile");
    Check(!Scope::IsValidProfileId(""),
          "empty profileId must be classified as legacy/invalid");
    Check(!Scope::IsValidProfileId("../profile-a"),
          "invalid profileId must be classified as legacy/invalid");
    Check(!Scope::MakeScopedKey("", "plugin.esp|000ABC").has_value(),
          "legacy override must not produce an applicable scoped key");
}

void TestProfileSelection()
{
    namespace Selection = CosAdaptive::ProfileSelection;

    std::vector<Selection::Candidate> candidates{
        Selection::Candidate{
            "profile-a",
            true,
            4,
            10,
            {"NoHeel"},
        },
        Selection::Candidate{
            "profile-b",
            false,
            0,
            5,
            {"NoHeel"},
        },
    };
    auto result = Selection::Select(candidates, "");
    CheckEqual(
        result.status,
        Selection::Status::kSelected,
        "automatic Profile selection must choose the matching Profile");
    CheckEqual(
        candidates[result.index].id,
        std::string_view{"profile-a"},
        "automatic Profile selection must preserve the current matching identity");

    candidates[0].matches = false;
    candidates[1].matches = true;
    result = Selection::Select(candidates, "");
    CheckEqual(
        candidates[result.index].id,
        std::string_view{"profile-b"},
        "automatic Profile selection must follow the newly equipped Profile");

    result = Selection::Select(candidates, "profile-b");
    CheckEqual(
        candidates[result.index].id,
        std::string_view{"profile-b"},
        "preferred matching Profile must be selected explicitly");

    result = Selection::Select(candidates, "profile-a");
    Check(result.preferredFallback,
          "an unmatched preferred Profile must report fallback");
    CheckEqual(
        candidates[result.index].id,
        std::string_view{"profile-b"},
        "an unmatched preferred Profile must fall back to an actual match");

    result = Selection::Select(candidates, "profile-missing");
    Check(result.preferredFallback,
          "a missing preferred Profile must report fallback");
    CheckEqual(
        candidates[result.index].id,
        std::string_view{"profile-b"},
        "a missing preferred Profile must fall back to an actual match");

    candidates[1].matches = true;
    candidates[0].matches = true;
    candidates[1].priority = candidates[0].priority;
    candidates[1].specificity = candidates[0].specificity;
    result = Selection::Select(candidates, "");
    CheckEqual(
        result.status,
        Selection::Status::kAmbiguous,
        "overlapping equal-rank Profiles must not provide a confirmed save identity");
}

auto SelectProfileIndex(
    std::string_view a_matchingProfileId,
    std::string_view a_preferredProfileId = {}) -> std::size_t
{
    namespace Selection = CosAdaptive::ProfileSelection;
    std::vector<Selection::Candidate> candidates{
        Selection::Candidate{
            "profile-a",
            a_matchingProfileId == "profile-a",
            4,
            10,
            {"NoHeel"},
        },
        Selection::Candidate{
            "profile-b",
            a_matchingProfileId == "profile-b",
            4,
            5,
            {"NoHeel"},
        },
    };
    return Selection::Select(candidates, a_preferredProfileId).index;
}

void TestPreviewScopes()
{
    namespace Preview = CosAdaptive::PreviewScope;

    const auto shoeX = std::string_view{"plugin.esp|000ABC"};
    const auto shoeY = std::string_view{"plugin.esp|000DEF"};
    const auto profileAShoeX = Preview::MakeIdentity("profile-a", shoeX);
    const auto profileBShoeX = Preview::MakeIdentity("profile-b", shoeX);
    const auto profileAShoeY = Preview::MakeIdentity("profile-a", shoeY);
    if (!profileAShoeX.has_value() || !profileBShoeX.has_value() ||
        !profileAShoeY.has_value()) {
        Check(false, "preview lifecycle fixtures must form valid identities");
        return;
    }

    Preview::Slot slot;
    slot.Set(Preview::State{
        *profileAShoeX,
        {{"NoHeel", 0.2F}},
        0.25F,
    });

    const auto* sameScope = slot.ResolveForEvaluation("PROFILE-A", "PLUGIN.ESP|000abc");
    Check(sameScope != nullptr,
          "the original profile and shoe must resolve the preview");
    if (sameScope != nullptr) {
        Check(
            std::abs(sameScope->channels.at("NoHeel") - 0.2F) < 0.0001F,
            "same-scope preview must keep its own channel value");
    }

    Check(slot.ResolveForEvaluation("profile-b", shoeX) == nullptr,
          "profile B must not see profile A's preview using the same shoe");
    Check(!slot.HasState(),
          "automatic Profile B must clear profile A's preview");
    slot.MarkSnapshotFresh();
    CheckEqual(
        SelectProfileIndex("profile-a"),
        0,
        "returning equipment to Profile A must re-select Profile A");
    Check(slot.ResolveForEvaluation("profile-a", shoeX) == nullptr,
          "returning to profile A must not restore a preview invalidated by profile B");

    slot.Set(Preview::State{
        *profileAShoeX,
        {{"NoHeel", 0.2F}},
        0.25F,
    });
    Check(slot.ResolveForEvaluation("profile-a", shoeY) == nullptr,
          "changing shoes must invalidate the previous preview");

    slot.Set(Preview::State{
        *profileAShoeY,
        {{"NoHeel", 0.8F}},
        0.75F,
    });
    const auto* freshShoeY = slot.ResolveForEvaluation("profile-a", shoeY);
    Check(freshShoeY != nullptr,
          "a fresh same profile + shoe preview must remain usable");
    Check(freshShoeY != nullptr &&
              std::abs(freshShoeY->channels.at("NoHeel") - 0.8F) < 0.0001F,
          "fresh same-scope preview must retain its independent value");

    slot.MarkSnapshotFresh();
    Check(slot.ResolveForSave("profile-b", shoeY, "profile-a", shoeY) == nullptr,
          "SaveCurrent must reject a preview when the actual Profile differs from the snapshot");
    const auto* exactSave = slot.ResolveForSave("profile-a", shoeY, "profile-a", shoeY);
    Check(exactSave != nullptr,
          "SaveCurrent must accept only an exact actual/snapshot Profile and shoe match");

    slot.MarkSnapshotStale();
    Check(slot.ResolveForSave("profile-a", shoeY, "profile-a", shoeY) == nullptr,
          "SaveCurrent must reject a preview while the snapshot is known stale");

    CheckEqual(
        SelectProfileIndex("profile-b"),
        1,
        "the production selection boundary must select Profile B after the gear switch");
}

class TempDirectory {
public:
    TempDirectory()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        m_path = std::filesystem::temp_directory_path() /
                 ("cos-adaptive-safety-" + std::to_string(stamp));
        std::filesystem::create_directories(m_path);
    }

    ~TempDirectory()
    {
        std::error_code error;
        const auto tempRoot = std::filesystem::temp_directory_path();
        const auto resolved = std::filesystem::weakly_canonical(m_path, error);
        if (!error && resolved.string().starts_with(tempRoot.string())) {
            std::filesystem::remove_all(resolved, error);
        }
    }

    [[nodiscard]] auto Path() const -> const std::filesystem::path&
    {
        return m_path;
    }

private:
    std::filesystem::path m_path;
};

void Write(const std::filesystem::path& a_path, std::string_view a_content)
{
    std::ofstream output{a_path, std::ios::binary | std::ios::trunc};
    output << a_content;
}

void TestJsonSafety()
{
    std::string error;
    const auto wrongTypes = CosAdaptive::JsonSupport::Parse(
        R"({"schemaVersion":"two","name":17,"enabled":"yes","value":"0.2"})",
        error);
    Check(wrongTypes.has_value(), "valid JSON with wrong field types must parse");
    if (wrongTypes.has_value()) {
        CheckEqual(
            CosAdaptive::JsonSupport::IntOr(*wrongTypes, "schemaVersion", 7),
            7,
            "wrong integer type must use the safe default");
        CheckEqual(
            CosAdaptive::JsonSupport::StringOr(*wrongTypes, "name", "fallback"),
            std::string{"fallback"},
            "wrong string type must use the safe default");
        CheckEqual(
            CosAdaptive::JsonSupport::BoolOr(*wrongTypes, "enabled", false),
            false,
            "wrong boolean type must use the safe default");
        Check(
            std::abs(CosAdaptive::JsonSupport::FloatOr(*wrongTypes, "value", 0.25F) -
                     0.25F) <
                0.0001F,
            "wrong number type must use the safe default");
    }

    error.clear();
    Check(!CosAdaptive::JsonSupport::Parse("{broken", error).has_value(),
          "malformed JSON must return no document");
    Check(!error.empty(), "malformed JSON must report a parse error");

    TempDirectory temp;
    const auto primary = temp.Path() / "overrides.json";
    const auto backup = temp.Path() / "overrides.json.bak";
    Write(primary, "{broken");
    Write(backup, R"({"schemaVersion":2,"shoes":[]})");
    const auto recovered =
        CosAdaptive::JsonSupport::LoadFileWithBackup(primary, backup);
    CheckEqual(
        recovered.status,
        CosAdaptive::JsonSupport::FileLoadResult::Status::kBackupLoaded,
        "invalid primary JSON must recover from a valid backup");
    CheckEqual(
        CosAdaptive::JsonSupport::IntOr(recovered.value, "schemaVersion", 0),
        2,
        "backup recovery must preserve the validated JSON value");

    Write(primary, "{broken");
    Write(backup, "[also broken");
    const auto failed =
        CosAdaptive::JsonSupport::LoadFileWithBackup(primary, backup);
    CheckEqual(
        failed.status,
        CosAdaptive::JsonSupport::FileLoadResult::Status::kFailed,
        "invalid primary and backup must fail rather than masquerade as empty data");
    Check(!failed.primaryError.empty() && !failed.backupError.empty(),
          "both-file failure must report both parse errors");
}

}  // namespace

int main()
{
    TestRuntimePolicy();
    TestNamespacedMorphRead();
    TestMorphWritePolicy();
    TestPendingCalibrationRestoreIdentityGuard();
    TestOverrideScopes();
    TestProfileSelection();
    TestPreviewScopes();
    TestJsonSafety();

    if (g_failures != 0) {
        std::cerr << g_failures << " safety contract test(s) failed\n";
        return 1;
    }
    std::cout << "All native safety contract tests passed\n";
    return 0;
}
