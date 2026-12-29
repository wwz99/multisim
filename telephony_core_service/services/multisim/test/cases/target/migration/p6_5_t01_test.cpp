/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
 * Target characterization and migration tests for P6.5-T01 (SIM-058: FFRT/Binder
 * original wait and effect receipt). Exercises SimRuntimeOperationStore,
 * SimCompletionCell, SimLegacyCompletion, and SimResourceRadioRuntime for
 * submission rejection, wait-timeout separation from business terminal state,
 * early delivery, late reconciliation without waking subsequent commands,
 * duplicate/wrong-step/cross-epoch/cross-owner rejection, Stop admission sealing,
 * RetireAfterEvidenceRetention, and TSan-clean concurrent completion.
 */
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../../shared/pin_unlock_stop_compatibility_scenario.h"
#include "../../shared/pin_unlock_wait_compatibility_scenario.h"
#include "../../shared/request_wait_receipt_compatibility_scenario.h"
#include "../account/discovery/topology_test_ports.h"
#include "../blackbox_learning/two_card_discovery_test_ports.h"
#include "card/security/pin_requests.h"
#include "card/security/pin_unlock_runtime.h"
#include "device/resource/resource_barrier.h"
#include "device/resource/resource_radio_runtime.h"
#include "infrastructure/assembly/sim_module.h"
#include "infrastructure/compatibility/events/completion_cell.h"
#include "infrastructure/compatibility/events/legacy_completion.h"
#include "infrastructure/request/request_context.h"
#include "infrastructure/request/request_ref.h"
#include "infrastructure/request/runtime_operation_store.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch DEFAULT_RUNTIME_EPOCH {18, 1};
constexpr SimRuntimeEpoch NEXT_RUNTIME_EPOCH {18, 2};
constexpr SimRuntimeEpoch FOREIGN_INSTANCE_EPOCH {19, 1};
constexpr uint64_t WAIT_BUDGET_THREE_SECONDS_MS = 3000;
constexpr uint64_t WAIT_BUDGET_TWENTY_SECONDS_MS = 20000;
constexpr int32_t EARLY_WAITER_PAYLOAD = 2;
constexpr int32_t RESULT_SUCCESS = 0;
constexpr int32_t RESULT_FAILURE = -1;

const SimRadioSendQualification ALLOW_RADIO_QUALIFICATION = [](const SimRadioPermissionRegistration &permit) {
    const std::atomic<bool> ownerStopping {false};
    return permit(ownerStopping);
};

/**
 * @brief Builds a module-role synchronous completion plan for a retained waiter.
 * @param[in] waiter Retained module-role waiter identity.
 * @param[in] notifyOnWholeSuccess Whether whole success publishes an account-changed event.
 * @return Populated SimCompletionPlan targeting @p waiter.
 */
SimCompletionPlan MakeRoleWaiterPlan(SimSynchronousWaitRef waiter, bool notifyOnWholeSuccess = false)
{
    return {SimSynchronousCompletionRoute {waiter}, notifyOnWholeSuccess};
}

/**
 * @brief Records a sent device step without leaving a second definition of the header-inline production method.
 *
 * This file is compiled without execution counters. A definition emitted here could replace the counted one at
 * link time, and the execution audit would then report that production never records a sent step.
 * @param[in,out] store Operation store under test.
 * @param[in] step Current step and attempt that was just sent.
 * @param[in] session Original card session of the step.
 * @return Result of SimRuntimeOperationStore::RecordSent.
 */
bool RecordSentStep(SimRuntimeOperationStore &store, SimStepRef step, const SimSessionRef &session)
{
    [[clang::always_inline]] return store.RecordSent(step, session);
}

/**
 * @brief Records legacy integer fallback completions for non-waiter completion routes.
 */
class RecordingFallbackIntCompletionPort final : public SimLegacyIntCompletionPort {
public:
    /**
     * @brief Stores one fallback integer completion delivered outside module-role waiters.
     * @param[in] plan Original completion plan.
     * @param[in] legacyResult Delivered legacy integer result.
     */
    void CompleteLegacyInt(const SimCompletionPlan &plan, int32_t legacyResult) override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simDeliveries_.emplace_back(plan, legacyResult);
    }

    /** @return Total fallback completions observed. */
    size_t DeliveryCount() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simDeliveries_.size();
    }

private:
    mutable std::mutex simMutex_;
    std::vector<std::pair<SimCompletionPlan, int32_t>> simDeliveries_;
};

/**
 * @brief Minimal primary host port counting whole-success account notifications.
 */
class RecordingPrimaryHostPort final : public SimLegacyPrimaryHostPort {
public:
    /** @return True for any caller in these request-receipt tests. */
    bool IsSystemCaller(SimLegacyCallerRef) override { return true; }
    /** @return True for any caller in these request-receipt tests. */
    bool CanSetTelephonyState(SimLegacyCallerRef) override { return true; }
    /** @return True for any slot in these request-receipt tests. */
    bool SupportsPrimarySlot(SimSlotId) override { return true; }
    /** @return Deterministic error code mapped from @p error. */
    int32_t PrimaryError(SimLegacyPrimaryError error) const override { return -static_cast<int32_t>(error) - 1; }
    /** @brief Records one account-changed notification emitted before waking the caller. */
    void NotifyOriginalAccountChanged() override
    {
        simNotifications_.fetch_add(1, std::memory_order_relaxed);
    }

    /** @return Total account-changed notifications recorded. */
    size_t NotificationCount() const { return simNotifications_.load(std::memory_order_relaxed); }

private:
    std::atomic<size_t> simNotifications_ {0};
};

/**
 * @brief Controllable host wait port implementing real per-waiter condition-variable blocking.
 *
 * Keeps each waiter's wake state isolated by waiter token so waking waiter A
 * can never unblock waiter B, and records every observed budget in milliseconds.
 */
class FakeControllablePrimaryWaitPort final : public SimLegacyPrimaryWaitPort {
public:
    /**
     * @brief Waits for @p ready to become true on @p waiter, or returns false on simulated timeout.
     * @param[in] waiter Retained module-role waiter identity.
     * @param[in] budgetMilliseconds Wait budget in milliseconds, or no value for unbounded wait.
     * @param[in] ready Predicate observing SimLegacyCompletion's protected ready flag.
     * @return True when @p ready became true before timeout; false on simulated or real timeout.
     */
    bool AwaitPrimaryResult(SimSynchronousWaitRef waiter, std::optional<uint64_t> budgetMilliseconds,
        const std::function<bool()> &ready) override
    {
        {
            std::lock_guard<std::mutex> guard(simMutex_);
            simObservedBudgets_.emplace_back(waiter.simValue_, budgetMilliseconds);
            simWaitEnteredTokens_.push_back(waiter.simValue_);
            if (simForceTimeout_) {
                simCv_.notify_all();
                return false;
            }
        }
        simCv_.notify_all();

        std::unique_lock<std::mutex> lock(simMutex_);
        if (ready()) {
            return true;
        }
        const auto timeout = std::chrono::milliseconds(simHostWaitTimeoutMs_);
        return simCv_.wait_for(lock, timeout, [&] { return ready(); });
    }

    /**
     * @brief Records wake notification for @p waiter and notifies condition waiters.
     * @param[in] waiter Waiter whose completion cell just became ready.
     */
    void NotifyPrimaryResult(SimSynchronousWaitRef waiter) override
    {
        {
            std::lock_guard<std::mutex> guard(simMutex_);
            simNotifiedTokens_.push_back(waiter.simValue_);
        }
        simCv_.notify_all();
    }

    /**
     * @brief Waits until the specified waiter token has entered AwaitPrimaryResult.
     * @param[in] waiterToken Expected waiter token value.
     * @return True if the waiter entered within 2 seconds.
     */
    bool WaitUntilEntered(uint64_t waiterToken)
    {
        std::unique_lock<std::mutex> lock(simMutex_);
        return simCv_.wait_for(lock, std::chrono::seconds(2), [&] {
            for (const uint64_t entered : simWaitEnteredTokens_) {
                if (entered == waiterToken) {
                    return true;
                }
            }
            return false;
        });
    }

    /** @return Snapshot of recorded (waiterToken, budgetMilliseconds) pairs. */
    std::vector<std::pair<uint64_t, std::optional<uint64_t>>> ObservedBudgets() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simObservedBudgets_;
    }

    /** @return Snapshot of waiter tokens woken via NotifyPrimaryResult. */
    std::vector<uint64_t> NotifiedTokens() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simNotifiedTokens_;
    }

    /** @brief Forces AwaitPrimaryResult to return false immediately for deterministic timeout tests. */
    void SetForceTimeout(bool forceTimeout)
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simForceTimeout_ = forceTimeout;
    }

    /** @brief Sets real host wait timeout in milliseconds for non-forced waits. */
    void SetHostWaitTimeoutMs(uint64_t timeoutMs)
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simHostWaitTimeoutMs_ = timeoutMs;
    }

private:
    mutable std::mutex simMutex_;
    std::condition_variable simCv_;
    bool simForceTimeout_ {false};
    uint64_t simHostWaitTimeoutMs_ {2000};
    std::vector<std::pair<uint64_t, std::optional<uint64_t>>> simObservedBudgets_;
    std::vector<uint64_t> simWaitEnteredTokens_;
    std::vector<uint64_t> simNotifiedTokens_;
};

/**
 * @brief Captures radio platform submissions for Stop admission tests.
 */
class FakeStopRadioPlatformPort final : public SimRadioPlatformPort {
public:
    /** @return Fixed verified radio observation for Stop tests. */
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    {
        return {slot, 0, false, false, 1u, true, std::nullopt};
    }

    /** @brief Accepts handoff when @p permit allows it and records the transport token. */
    SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &, uint64_t transportToken,
        const SimRadioSendPermit &permit) override
    {
        if (!permit || !permit()) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        simSubmittedTokens_.push_back(transportToken);
        return {SimRadioSubmitDisposition::HandoffAccepted, static_cast<int32_t>(transportToken)};
    }

    /** @brief No-op sense-switch cleanup for Stop tests. */
    void EndLegacySenseSwitch(const SimStepRef &, const SimRadioDomainId &) override {}

    /** @return Total commands submitted to the platform. */
    size_t SubmittedCount() const { return simSubmittedTokens_.size(); }

    /** @return Token assigned to the @p index submission. */
    uint64_t TokenAt(size_t index) const { return simSubmittedTokens_[index]; }

private:
    std::string simDomainName_ {"p65-t01-stop-domain"};
    std::vector<uint64_t> simSubmittedTokens_;
};

/**
 * @brief Inline radio owner dispatch port for deterministic Stop/Drain checks.
 */
class FakeInlineStopOwnerDispatchPort final : public SimRadioOwnerDispatchPort {
public:
    /** @brief Executes posted radio owner tasks synchronously. */
    SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
    {
        if (task) {
            task();
        }
        return {SimRadioOwnerTaskDisposition::Queued};
    }

    /** @return Always reports an idle inline dispatcher. */
    std::optional<bool> RadioOwnerCallbacksDrained() const override { return true; }
};

/**
 * @brief Records radio step completions delivered to the Owner sink.
 */
class RecordingStopRadioResultSink final : public SimRadioResultSink {
public:
    /** @brief Records one normal step completion. */
    void AcceptRadioStep(const SimRadioSwitchResult &result) override { simDelivered_.push_back(result); }
    /** @brief Records one late reconciliation completion. */
    void AcceptLateRadioEvidence(const SimRadioSwitchResult &result) override { simLateDelivered_.push_back(result); }

    /** @return Number of normal deliveries observed. */
    size_t NormalCount() const { return simDelivered_.size(); }

private:
    std::vector<SimRadioSwitchResult> simDelivered_;
    std::vector<SimRadioSwitchResult> simLateDelivered_;
};

/**
 * @brief Adapts real Target request, completion, and radio-runtime components to the shared scenario.
 */
class RequestWaitReceiptTargetTestFixture final : public SimGuard::RequestWaitReceiptScenarioDriver {
public:
    /**
     * @brief Initializes real Target operation stores, completion adapter, and radio runtime.
     */
    RequestWaitReceiptTargetTestFixture()
        : simStoreEpochOne_(DEFAULT_RUNTIME_EPOCH, SimRequestOwner::LocalCard),
          simStoreEpochTwo_(NEXT_RUNTIME_EPOCH, SimRequestOwner::LocalCard),
          simCompletion_(simFallback_, &simPrimaryHost_, nullptr, nullptr, &simWaitPort_),
          simBarrier_(NEXT_RUNTIME_EPOCH),
          simRadioRuntime_(simBarrier_, simPlatform_, {simResourceKey_}, SimResourceRadioRuntime::Mode::Execute)
    {
        EXPECT_TRUE(simBarrier_.RegisterForInitialCheck(simResourceKey_));
        EXPECT_TRUE(simRadioRuntime_.Initialize(simResourceKey_, {NEXT_RUNTIME_EPOCH, true, true}));
        simRadioRuntime_.BindResultSink(simSink_);
        simRadioRuntime_.BindOwnerDispatch(simDispatch_);
    }

    /** @brief The request store serves a generic integer waiter, which carries no PIN outcome label. */
    bool ModelsPinOutcomeLabel() const override
    {
        return false;
    }

    /** @brief Exercises early delivery before AwaitPrimaryResult and verifies single delivery. */
    SimGuard::RequestSyncDeliveryObservation DeliverEarlyOrSyncReply() override
    {
        const auto waiter = simCompletion_.RetainRoleWaiter();
        if (!waiter) {
            return {};
        }
        const auto plan = MakeRoleWaiterPlan(*waiter, false);
        const SimRequestId request = simStoreEpochOne_.Begin(SimSlotTarget {{1}}, plan);
        const SimStepRef step {request, 1, 0};
        const bool advanced = simStoreEpochOne_.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt);
        const bool recorded = RecordSentStep(simStoreEpochOne_, step, SimSessionRef {NEXT_RUNTIME_EPOCH, {1}, 1});
        const auto admitted = simStoreEpochOne_.AcceptResult(step, SimEffectKnowledge::ConfirmedApplied);
        const bool terminal = simStoreEpochOne_.TryMarkTerminal(request, SimTerminalState::Succeeded);
        const bool claimed = simStoreEpochOne_.ClaimCompletion(request);
        if (claimed) {
            simCompletion_.CompleteLegacyInt(plan, EARLY_WAITER_PAYLOAD);
        }
        // Early reply arrived before AwaitPrimaryResult: waiter must return immediately with stored payload.
        const bool awaited = simCompletion_.AwaitPrimaryResult(*waiter, WAIT_BUDGET_THREE_SECONDS_MS);
        const auto taken = simCompletion_.TakeRoleResult(*waiter);
        simStoreEpochOne_.RetireAfterEvidenceRetention(request);
        const bool delivered = advanced && recorded &&
            admitted == SimRuntimeOperationStore::ResultAdmission::Accepted && terminal && claimed &&
            awaited && taken.has_value();
        return {delivered, {}, taken.value_or(-1)};
    }

    /** @brief Exercises stale-epoch reply rejection in SimRuntimeOperationStore. */
    SimGuard::RequestStaleEpochObservation DeliverStaleEpochReply() override
    {
        const auto waiter = simCompletion_.RetainRoleWaiter();
        if (!waiter) {
            return {};
        }
        const auto plan = MakeRoleWaiterPlan(*waiter, false);
        const SimRequestId activeRequest = simStoreEpochTwo_.Begin(SimSlotTarget {{1}}, plan);
        EXPECT_TRUE(simStoreEpochTwo_.AdvanceStep({activeRequest, 0, 0}, 1, 0, std::nullopt));
        EXPECT_TRUE(RecordSentStep(
            simStoreEpochTwo_, {activeRequest, 1, 0}, SimSessionRef {NEXT_RUNTIME_EPOCH, {1}, 2}));

        // Construct a reply carrying the same request value and owner, but the previous runtime epoch.
        const SimRequestId staleRequest {activeRequest.simValue_, DEFAULT_RUNTIME_EPOCH, SimRequestOwner::LocalCard};
        const auto staleAdmission = simStoreEpochTwo_.AcceptResult(
            {staleRequest, 1, 0}, SimEffectKnowledge::ConfirmedApplied);
        const auto snapshot = simStoreEpochTwo_.Read(activeRequest);
        const bool rejected = staleAdmission == SimRuntimeOperationStore::ResultAdmission::UnknownRequest;
        const bool intact = snapshot.has_value() && snapshot->simTerminal_ == SimTerminalState::Open &&
            snapshot->simDeviceEffect_ == SimEffectKnowledge::NotSent;
        (void)simCompletion_.TakeRoleResult(*waiter);
        return {rejected, intact};
    }

    /** @brief Exercises wait timeout separation from business terminal state with explicit seconds budget. */
    SimGuard::RequestWaitTimeoutObservation RunWaitTimeout() override
    {
        const auto waiter = simCompletion_.RetainRoleWaiter();
        if (!waiter) {
            return {};
        }
        const auto plan = MakeRoleWaiterPlan(*waiter, false);
        simTimedOutRequest_ = simStoreEpochTwo_.Begin(SimSlotTarget {{1}}, plan);
        simTimedOutStep_ = SimStepRef {simTimedOutRequest_, 1, 0};
        EXPECT_TRUE(simStoreEpochTwo_.AdvanceStep({simTimedOutRequest_, 0, 0}, 1, 0, std::nullopt));
        EXPECT_TRUE(RecordSentStep(simStoreEpochTwo_, simTimedOutStep_, SimSessionRef {NEXT_RUNTIME_EPOCH, {1}, 3}));

        simWaitPort_.SetForceTimeout(true);
        const bool waited = simCompletion_.AwaitPrimaryResult(*waiter, WAIT_BUDGET_THREE_SECONDS_MS);
        simWaitPort_.SetForceTimeout(false);
        simStoreEpochTwo_.EndWait(simTimedOutRequest_, SimWaitState::TimedOut);

        const auto afterTimeout = simStoreEpochTwo_.Read(simTimedOutRequest_);
        const bool openAfterWaitEnd = afterTimeout.has_value() &&
            afterTimeout->simWait_ == SimWaitState::TimedOut &&
            afterTimeout->simTerminal_ == SimTerminalState::Open;

        // Caller returns timed-out while external effect stays Unknown and enters NeedsReconciliation.
        EXPECT_EQ(simStoreEpochTwo_.AcceptResult(simTimedOutStep_, SimEffectKnowledge::Unknown),
            SimRuntimeOperationStore::ResultAdmission::Accepted);
        EXPECT_TRUE(simStoreEpochTwo_.TryMarkTerminal(simTimedOutRequest_, SimTerminalState::NeedsReconciliation));
        EXPECT_TRUE(simStoreEpochTwo_.ClaimCompletion(simTimedOutRequest_));
        simStoreEpochTwo_.RetireAfterEvidenceRetention(simTimedOutRequest_, false);
        const bool retainedForLate = simStoreEpochTwo_.Read(simTimedOutRequest_).has_value();

        const auto budgets = simWaitPort_.ObservedBudgets();
        const bool budgetIsThreeSeconds = !budgets.empty() &&
            budgets.back().second == std::optional<uint64_t> {WAIT_BUDGET_THREE_SECONDS_MS};
        (void)simCompletion_.TakeRoleResult(*waiter);
        return {!waited && openAfterWaitEnd && retainedForLate, budgetIsThreeSeconds};
    }

    /** @brief Exercises duplicate rejection and late-evidence isolation without waking a subsequent waiter. */
    SimGuard::RequestDuplicateAndLateObservation DeliverDuplicateAndLateReplies() override
    {
        // Part A: Duplicate primary result on an open step is refused.
        const auto nextWaiter = simCompletion_.RetainRoleWaiter();
        if (!nextWaiter) {
            return {};
        }
        const auto nextPlan = MakeRoleWaiterPlan(*nextWaiter, false);
        const SimRequestId secondRequest = simStoreEpochTwo_.Begin(SimSlotTarget {{1}}, nextPlan);
        const SimStepRef secondStep {secondRequest, 1, 0};
        EXPECT_TRUE(simStoreEpochTwo_.AdvanceStep({secondRequest, 0, 0}, 1, 0, std::nullopt));
        EXPECT_TRUE(RecordSentStep(simStoreEpochTwo_, secondStep, SimSessionRef {NEXT_RUNTIME_EPOCH, {1}, 4}));

        const auto firstAccept = simStoreEpochTwo_.AcceptResult(secondStep, SimEffectKnowledge::ConfirmedApplied);
        const auto dupAccept = simStoreEpochTwo_.AcceptResult(secondStep, SimEffectKnowledge::ConfirmedNotApplied);
        const bool duplicateRejected = firstAccept == SimRuntimeOperationStore::ResultAdmission::Accepted &&
            dupAccept == SimRuntimeOperationStore::ResultAdmission::Duplicate;

        // Part B: Late evidence for the timed-out request rejects Unknown, accepts conclusive evidence once,
        // rejects duplicate late evidence, and leaves an unrelated subsequent waiter untouched.
        const auto thirdWaiter = simCompletion_.RetainRoleWaiter();
        if (!thirdWaiter) {
            return {};
        }
        const SimRequestId thirdRequest = simStoreEpochTwo_.Begin(
            SimSlotTarget {{1}}, MakeRoleWaiterPlan(*thirdWaiter, false));
        const bool unknownLateRejected = !simStoreEpochTwo_.AcceptLateEvidence(
            simTimedOutStep_, SimEffectKnowledge::Unknown);
        const bool conclusiveLateAccepted = simStoreEpochTwo_.AcceptLateEvidence(
            simTimedOutStep_, SimEffectKnowledge::ConfirmedNotApplied);
        const bool duplicateLateRejected = !simStoreEpochTwo_.AcceptLateEvidence(
            simTimedOutStep_, SimEffectKnowledge::ConfirmedApplied);
        simStoreEpochTwo_.RetireAfterEvidenceRetention(simTimedOutRequest_, false);
        const bool retiredAfterLate = !simStoreEpochTwo_.Read(simTimedOutRequest_).has_value();
        const auto thirdSnapshot = simStoreEpochTwo_.Read(thirdRequest);
        const bool nextUntouched = thirdSnapshot.has_value() &&
            thirdSnapshot->simWait_ == SimWaitState::Waiting &&
            thirdSnapshot->simTerminal_ == SimTerminalState::Open &&
            !simCompletion_.TakeRoleResult(*thirdWaiter).has_value();
        (void)simCompletion_.TakeRoleResult(*nextWaiter);
        return {duplicateRejected,
            unknownLateRejected && conclusiveLateAccepted && duplicateLateRejected && retiredAfterLate &&
                nextUntouched};
    }

    /** @brief Exercises Stop draining cleanly and rejecting subsequent submissions. */
    SimGuard::RequestStopAdmissionObservation StopAndRejectNewAdmission() override
    {
        const SimStepRef preStopStep {{101, NEXT_RUNTIME_EPOCH, SimRequestOwner::Assignment}, 1, 0};
        const SimRadioSwitchRequest preStopRequest {
            preStopStep, SimSlotId {1}, {"p65-t01-stop-domain"}, SimPrimarySwitchMode::WithoutModemRestart,
            std::nullopt, 1u, 0u, 1u};
        EXPECT_EQ(simRadioRuntime_.SwitchPrimaryRadio(preStopRequest, ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
        EXPECT_EQ(simRadioRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {false});

        const SimStepRef postStopStep {{102, NEXT_RUNTIME_EPOCH, SimRequestOwner::Assignment}, 1, 0};
        const SimRadioSwitchRequest postStopRequest {
            postStopStep, SimSlotId {1}, {"p65-t01-stop-domain"}, SimPrimarySwitchMode::WithoutModemRestart,
            std::nullopt, 1u, 0u, 1u};
        const bool postStopRejected =
            simRadioRuntime_.SwitchPrimaryRadio(postStopRequest, ALLOW_RADIO_QUALIFICATION) ==
            SimRadioSubmitDisposition::ConfirmedNotSent;

        // Complete the pre-Stop in-flight request so the close gate opens cleanly.
        const uint64_t token = simPlatform_.TokenAt(0);
        const SimRadioSwitchResult stepResult {
            preStopStep, SimSlotId {1}, std::nullopt, 1u, 0u, false, SimEffectKnowledge::ConfirmedApplied, 0};
        const SimRadioDeviceResult deviceEnd {token, stepResult, true, true, true, static_cast<int32_t>(token)};
        EXPECT_TRUE(simRadioRuntime_.AcceptDeviceResult(deviceEnd));
        const bool drained = simRadioRuntime_.StopAcceptingAndObserveCloseGate() == std::optional<bool> {true};
        return {drained, postStopRejected && simPlatform_.SubmittedCount() == 1u};
    }

private:
    SimRuntimeOperationStore simStoreEpochOne_;
    SimRuntimeOperationStore simStoreEpochTwo_;
    RecordingFallbackIntCompletionPort simFallback_;
    RecordingPrimaryHostPort simPrimaryHost_;
    FakeControllablePrimaryWaitPort simWaitPort_;
    SimLegacyCompletion simCompletion_;
    SimResourceKey simResourceKey_ {"p65-t01-stop-domain"};
    SimResourceBarrier simBarrier_;
    FakeStopRadioPlatformPort simPlatform_;
    std::shared_ptr<FakeInlineStopOwnerDispatchPort> simDispatch_ {
        std::make_shared<FakeInlineStopOwnerDispatchPort>()};
    std::shared_ptr<RecordingStopRadioResultSink> simSink_ {std::make_shared<RecordingStopRadioResultSink>()};
    SimResourceRadioRuntime simRadioRuntime_;
    SimRequestId simTimedOutRequest_ {0, NEXT_RUNTIME_EPOCH, SimRequestOwner::LocalCard};
    SimStepRef simTimedOutStep_ {simTimedOutRequest_, 0, 0};
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PreservesCharacterizedBehavior
// business: P6.5-T01 Target 请求存储与等待机制刻画（早回交付、跨代次拒绝、秒级超时、重复/晚回隔离、Stop 封口）
// preconditions: 使用受控 WaitPort、RadioPlatformPort 和共享 BehaviorTrace 场景驱动真实 Target 生产组件
// level: component_integration
// entry_type: direct_component
// production_entry: SimRuntimeOperationStore::AcceptResult
// production_source: infrastructure/request/runtime_operation_store.cpp
// call_chain: SimRuntimeOperationStore::AcceptResult → SimRuntimeOperationStore::AcceptLateEvidence → SimRuntimeOperationStore::EndWait → SimRuntimeOperationStore::RetireAfterEvidenceRetention → SimLegacyCompletion::AwaitPrimaryResult → SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate
// test_doubles: RequestWaitReceiptTargetTestFixture → RequestWaitReceiptScenarioDriver；FakeControllablePrimaryWaitPort → SimLegacyPrimaryWaitPort；RecordingPrimaryHostPort → SimLegacyPrimaryHostPort；FakeStopRadioPlatformPort → SimRadioPlatformPort
// assertions: 10 行 Target 观测覆盖早回交付、跨 epoch 拒绝、秒级等待预算、重复/晚回隔离与 Stop 封口
// breakpoints: infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::AcceptResult | infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::AcceptLateEvidence | infrastructure/compatibility/events/legacy_completion.cpp#SimLegacyCompletion::AwaitPrimaryResult
// coverage_boundary: 只验证请求存储与等待机制，未比较 Legacy PIN 业务。真实 FFRT/Binder 与硬件回调归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PreservesCharacterizedBehavior)
{
    RequestWaitReceiptTargetTestFixture driver;
    SimGuard::ExerciseRequestWaitReceiptCompatibility(SimGuard::BehaviorSide::Target, driver);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.SubmissionRejectionAndWaitTimeoutSeparateFromTerminalState
// business: P6.5-T01 投递拒绝与等待超时 EndWait 和业务终态严格分离
// preconditions: 初始化 SimRuntimeOperationStore、SimCompletionCell和 SimLegacyCompletion
// level: component_integration
// entry_type: direct_component
// production_entry: SimRuntimeOperationStore::EndWait
// production_source: infrastructure/request/runtime_operation_store.cpp
// call_chain: SimRuntimeOperationStore::EndWait → SimRuntimeOperationStore::Begin → SimRuntimeOperationStore::AcceptResult → SimRuntimeOperationStore::TryMarkTerminal → SimCompletionCell::EndWait → SimLegacyCompletion::AwaitPrimaryResult
// test_doubles: FakeControllablePrimaryWaitPort → SimLegacyPrimaryWaitPort；RecordingFallbackIntCompletionPort → SimLegacyIntCompletionPort
// assertions: 投递拒绝后以 NotSent+Failed 单次完成并退休；EndWait(TimedOut/CancelledWait/CallerDied) 仅改等待态不改变 Open/NeedsReconciliation 业务终态；SimCompletionCell 拒绝非法原因与超时后交付
// breakpoints: infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::EndWait | infrastructure/compatibility/events/completion_cell.h#SimCompletionCell::EndWait | infrastructure/compatibility/events/legacy_completion.cpp#SimLegacyCompletion::AwaitPrimaryResult
// coverage_boundary: 独立请求收据与完成槽组件验证；调度拒绝由 AF2Primary.FormalC1RejectedRetryLeavesConfirmedOriginalRoundDrained 经生产入口覆盖；真实 FFRT/Binder 归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, SubmissionRejectionAndWaitTimeoutSeparateFromTerminalState)
{
    // 1. Submission rejection: NotSent effect closes as Failed, claims completion once, and retires immediately.
    SimRuntimeOperationStore store(DEFAULT_RUNTIME_EPOCH, SimRequestOwner::LocalCard);
    const SimCompletionPlan rejectPlan {SimCallbackCompletionRoute {{7}}, false};
    const SimRequestId rejectedRequest = store.Begin(SimSlotTarget {{0}}, rejectPlan);
    ASSERT_TRUE(store.AdvanceStep({rejectedRequest, 0, 0}, 1, 0, std::nullopt));
    EXPECT_EQ(store.AcceptResult({rejectedRequest, 1, 0}, SimEffectKnowledge::NotSent),
        SimRuntimeOperationStore::ResultAdmission::Accepted);
    EXPECT_TRUE(store.TryMarkTerminal(rejectedRequest, SimTerminalState::Failed));
    EXPECT_TRUE(store.ClaimCompletion(rejectedRequest));
    EXPECT_FALSE(store.ClaimCompletion(rejectedRequest));
    store.RetireAfterEvidenceRetention(rejectedRequest, false);
    EXPECT_FALSE(store.Read(rejectedRequest).has_value());

    // 2. EndWait separates wait lifecycle (TimedOut / CancelledWait / CallerDied) from business terminal state.
    for (const SimWaitState reason : {SimWaitState::TimedOut, SimWaitState::CancelledWait, SimWaitState::CallerDied}) {
        const SimRequestId request = store.Begin(SimSlotTarget {{1}}, rejectPlan);
        ASSERT_TRUE(store.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt));
        store.EndWait(request, reason);
        const auto afterWaitEnd = store.Read(request);
        ASSERT_TRUE(afterWaitEnd.has_value());
        EXPECT_EQ(afterWaitEnd->simWait_, reason);
        EXPECT_EQ(afterWaitEnd->simTerminal_, SimTerminalState::Open);
        EXPECT_EQ(afterWaitEnd->simDeviceEffect_, SimEffectKnowledge::NotSent);
        // Open operation cannot retire even after wait ended.
        store.RetireAfterEvidenceRetention(request, true);
        EXPECT_TRUE(store.Read(request).has_value());

        // SimCompletionCell enforces one-way wait termination and refuses late Deliver.
        SimCompletionCell cell;
        EXPECT_FALSE(cell.EndWait(SimWaitState::Waiting));
        EXPECT_FALSE(cell.EndWait(SimWaitState::Delivered));
        EXPECT_EQ(cell.State(), SimWaitState::Waiting);
        EXPECT_TRUE(cell.EndWait(reason));
        EXPECT_EQ(cell.State(), reason);
        EXPECT_FALSE(cell.EndWait(SimWaitState::TimedOut));
        EXPECT_FALSE(cell.Deliver(RESULT_SUCCESS));
        EXPECT_FALSE(cell.Result().has_value());
    }

    // 3. SimLegacyCompletion AwaitPrimaryResult checks origin, missing wait port, and preserves millisecond budgets.
    RecordingFallbackIntCompletionPort fallback;
    SimLegacyCompletion completionWithoutWaitPort(fallback, nullptr, nullptr, nullptr, nullptr);
    const auto unawaitedToken = completionWithoutWaitPort.RetainRoleWaiter();
    ASSERT_TRUE(unawaitedToken.has_value());
    EXPECT_FALSE(completionWithoutWaitPort.AwaitPrimaryResult(*unawaitedToken, WAIT_BUDGET_THREE_SECONDS_MS));
    EXPECT_FALSE(completionWithoutWaitPort.AwaitPrimaryResult(
        SimSynchronousWaitRef {unawaitedToken->simValue_, SimSynchronousWaitRef::Origin::Host},
        WAIT_BUDGET_THREE_SECONDS_MS));
    EXPECT_FALSE(completionWithoutWaitPort.TakeRoleResult(
        SimSynchronousWaitRef {unawaitedToken->simValue_, SimSynchronousWaitRef::Origin::Host}).has_value());
    EXPECT_FALSE(completionWithoutWaitPort.TakeRoleResult(*unawaitedToken).has_value());

    RecordingPrimaryHostPort host;
    FakeControllablePrimaryWaitPort waitPort;
    waitPort.SetForceTimeout(true);
    SimLegacyCompletion completion(fallback, &host, nullptr, nullptr, &waitPort);
    const auto waiterThreeSec = completion.RetainRoleWaiter();
    const auto waiterTwentySec = completion.RetainRoleWaiter();
    ASSERT_TRUE(waiterThreeSec.has_value());
    ASSERT_TRUE(waiterTwentySec.has_value());
    EXPECT_FALSE(completion.AwaitPrimaryResult(*waiterThreeSec, WAIT_BUDGET_THREE_SECONDS_MS));
    EXPECT_FALSE(completion.AwaitPrimaryResult(*waiterTwentySec, WAIT_BUDGET_TWENTY_SECONDS_MS));
    const auto budgets = waitPort.ObservedBudgets();
    ASSERT_EQ(budgets.size(), 2u);
    EXPECT_EQ(budgets[0].second, std::optional<uint64_t> {WAIT_BUDGET_THREE_SECONDS_MS});
    EXPECT_EQ(budgets[1].second, std::optional<uint64_t> {WAIT_BUDGET_TWENTY_SECONDS_MS});
    EXPECT_FALSE(completion.TakeRoleResult(*waiterThreeSec).has_value());
    EXPECT_FALSE(completion.TakeRoleResult(*waiterTwentySec).has_value());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.EarlyDeliveryAndLateEvidenceSettleOriginalTicketWithoutWakingNextCommand
// business: P6.5-T01 早回保留结果与晚回仅结算原票不唤醒后一命令（LD-20 Target 契约）
// preconditions: 使用两个独立 SimLegacyCompletion 等待槽与 SimRuntimeOperationStore 构造超时后继请求交错
// level: component_integration
// entry_type: direct_component
// production_entry: SimRuntimeOperationStore::AcceptLateEvidence
// production_source: infrastructure/request/runtime_operation_store.cpp
// call_chain: SimRuntimeOperationStore::AcceptLateEvidence → SimRuntimeOperationStore::AdvanceReconciliationStep → SimRuntimeOperationStore::ReadLateEvidence → SimRuntimeOperationStore::RetireAfterEvidenceRetention → SimLegacyCompletion::CompleteLegacyInt → SimLegacyCompletion::TakeRoleResult
// test_doubles: FakeControllablePrimaryWaitPort → SimLegacyPrimaryWaitPort；RecordingPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingFallbackIntCompletionPort → SimLegacyIntCompletionPort
// assertions: 早回在 AwaitPrimaryResult 前交付仍可取回且不丢通知；命令 1 超时后的晚回仅结算原票与 AdvanceReconciliationStep，绝不唤醒阻塞中的命令 2
// breakpoints: infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::AcceptLateEvidence | infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::AdvanceReconciliationStep | infrastructure/compatibility/events/legacy_completion.cpp#SimLegacyCompletion::CompleteLegacyInt
// coverage_boundary: 受控 Host WaitPort 多线程验证 LD-20 晚回隔离；真实 Binder 回调归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, EarlyDeliveryAndLateEvidenceSettleOriginalTicketWithoutWakingNextCommand)
{
    RecordingFallbackIntCompletionPort fallback;
    RecordingPrimaryHostPort host;
    FakeControllablePrimaryWaitPort waitPort;
    SimLegacyCompletion completion(fallback, &host, nullptr, nullptr, &waitPort);
    SimRuntimeOperationStore store(DEFAULT_RUNTIME_EPOCH, SimRequestOwner::Assignment);

    // 1. Early delivery before AwaitPrimaryResult: stored in SimCompletionCell, notifies once, never blocks.
    const auto earlyWaiter = completion.RetainRoleWaiter();
    ASSERT_TRUE(earlyWaiter.has_value());
    const auto earlyPlan = MakeRoleWaiterPlan(*earlyWaiter, true);
    completion.CompleteLegacyInt(earlyPlan, RESULT_SUCCESS);
    // Duplicate delivery for the same waiter is ignored and does not double-notify.
    completion.CompleteLegacyInt(earlyPlan, RESULT_FAILURE);
    EXPECT_EQ(host.NotificationCount(), 1u);
    EXPECT_TRUE(completion.AwaitPrimaryResult(*earlyWaiter, WAIT_BUDGET_THREE_SECONDS_MS));
    EXPECT_TRUE(waitPort.ObservedBudgets().empty());
    EXPECT_EQ(completion.TakeRoleResult(*earlyWaiter), std::optional<int32_t> {RESULT_SUCCESS});
    EXPECT_FALSE(completion.TakeRoleResult(*earlyWaiter).has_value());

    // 2. Command 1 times out with Unknown effect and enters NeedsReconciliation; Command 2 starts waiting.
    const auto firstWaiter = completion.RetainRoleWaiter();
    const auto secondWaiter = completion.RetainRoleWaiter();
    ASSERT_TRUE(firstWaiter.has_value());
    ASSERT_TRUE(secondWaiter.has_value());

    const auto firstPlan = MakeRoleWaiterPlan(*firstWaiter, false);
    const SimRequestId firstRequest = store.Begin(SimSlotTarget {{1}}, firstPlan);
    const SimStepRef firstStep {firstRequest, 1, 0};
    ASSERT_TRUE(store.AdvanceStep({firstRequest, 0, 0}, 1, 0, std::nullopt));
    ASSERT_TRUE(store.RecordRadioStep(firstStep));

    waitPort.SetForceTimeout(true);
    EXPECT_FALSE(completion.AwaitPrimaryResult(*firstWaiter, WAIT_BUDGET_THREE_SECONDS_MS));
    waitPort.SetForceTimeout(false);
    EXPECT_FALSE(completion.TakeRoleResult(*firstWaiter).has_value());
    store.EndWait(firstRequest, SimWaitState::TimedOut);
    EXPECT_EQ(store.AcceptResult(firstStep, SimEffectKnowledge::Unknown),
        SimRuntimeOperationStore::ResultAdmission::Accepted);
    ASSERT_TRUE(store.TryMarkTerminal(firstRequest, SimTerminalState::NeedsReconciliation));
    EXPECT_TRUE(store.ClaimCompletion(firstRequest));
    // Unresolved Unknown effect must remain retained.
    store.RetireAfterEvidenceRetention(firstRequest, false);
    ASSERT_TRUE(store.Read(firstRequest).has_value());

    // Command 2 blocks waiting on its own waiter token.
    const auto secondPlan = MakeRoleWaiterPlan(*secondWaiter, false);
    const SimRequestId secondRequest = store.Begin(SimSlotTarget {{1}}, secondPlan);
    const SimStepRef secondStep {secondRequest, 1, 0};
    ASSERT_TRUE(store.AdvanceStep({secondRequest, 0, 0}, 1, 0, std::nullopt));
    ASSERT_TRUE(store.RecordRadioStep(secondStep));

    auto secondCaller = std::async(std::launch::async, [&] {
        const bool ready = completion.AwaitPrimaryResult(*secondWaiter, WAIT_BUDGET_THREE_SECONDS_MS);
        return std::make_pair(ready, completion.TakeRoleResult(*secondWaiter));
    });
    ASSERT_TRUE(waitPort.WaitUntilEntered(secondWaiter->simValue_));

    // Late evidence for Command 1 arrives: Unknown rejected, conclusive accepted once, duplicate rejected.
    EXPECT_FALSE(store.AcceptLateEvidence(firstStep, SimEffectKnowledge::Unknown));
    EXPECT_TRUE(store.AcceptLateEvidence(firstStep, SimEffectKnowledge::ConfirmedApplied));
    EXPECT_EQ(store.ReadLateEvidence(firstRequest), std::optional<SimEffectKnowledge> {
        SimEffectKnowledge::ConfirmedApplied});
    EXPECT_FALSE(store.AcceptLateEvidence(firstStep, SimEffectKnowledge::ConfirmedNotApplied));
    // Attempting to complete Command 1's already-consumed waiter is a no-op and must not wake Command 2.
    completion.CompleteLegacyInt(firstPlan, RESULT_FAILURE);
    EXPECT_EQ(secondCaller.wait_for(std::chrono::milliseconds(30)), std::future_status::timeout);
    const auto secondMid = store.Read(secondRequest);
    ASSERT_TRUE(secondMid.has_value());
    EXPECT_EQ(secondMid->simWait_, SimWaitState::Waiting);
    EXPECT_EQ(secondMid->simTerminal_, SimTerminalState::Open);

    // Command 1 retires cleanly after conclusive late evidence.
    store.RetireAfterEvidenceRetention(firstRequest, false);
    EXPECT_FALSE(store.Read(firstRequest).has_value());

    // Command 2 now receives its own step reply and wakes with its own payload.
    EXPECT_EQ(store.AcceptResult(secondStep, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::Accepted);
    ASSERT_TRUE(store.TryMarkTerminal(secondRequest, SimTerminalState::Succeeded));
    EXPECT_TRUE(store.ClaimCompletion(secondRequest));
    completion.CompleteLegacyInt(secondPlan, EARLY_WAITER_PAYLOAD);
    const auto [secondReady, secondResult] = secondCaller.get();
    EXPECT_TRUE(secondReady);
    EXPECT_EQ(secondResult, std::optional<int32_t> {EARLY_WAITER_PAYLOAD});
    const auto notified = waitPort.NotifiedTokens();
    ASSERT_EQ(notified.size(), 1u);
    EXPECT_EQ(notified.front(), secondWaiter->simValue_);

    // 3. AdvanceReconciliationStep allows a follow-up reconciliation step only from NeedsReconciliation.
    const SimRequestId reconRequest = store.Begin(SimSlotTarget {{0}}, MakeRoleWaiterPlan(*secondWaiter, false));
    ASSERT_TRUE(store.AdvanceStep({reconRequest, 0, 0}, 1, 2, std::nullopt));
    EXPECT_FALSE(store.AdvanceReconciliationStep({reconRequest, 1, 2}, 2));
    EXPECT_EQ(store.AcceptResult({reconRequest, 1, 2}, SimEffectKnowledge::Unknown),
        SimRuntimeOperationStore::ResultAdmission::Accepted);
    ASSERT_TRUE(store.TryMarkTerminal(reconRequest, SimTerminalState::NeedsReconciliation));
    EXPECT_FALSE(store.AdvanceReconciliationStep({reconRequest, 1, 2}, 1));
    ASSERT_TRUE(store.AdvanceReconciliationStep({reconRequest, 1, 2}, 2));
    // Old step 1 is rejected; reconciliation step 2 preserves attempt=2 and settles once.
    EXPECT_FALSE(store.AcceptLateEvidence({reconRequest, 1, 2}, SimEffectKnowledge::ConfirmedNotApplied));
    EXPECT_TRUE(store.AcceptLateEvidence({reconRequest, 2, 2}, SimEffectKnowledge::ConfirmedNotApplied));
    EXPECT_EQ(store.ReadLateEvidence(reconRequest), std::optional<SimEffectKnowledge> {
        SimEffectKnowledge::ConfirmedNotApplied});
    store.RetireAfterEvidenceRetention(reconRequest, false);
    EXPECT_FALSE(store.Read(reconRequest).has_value());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.RejectsDuplicateWrongStepCrossEpochAndCrossOwnerReplies
// business: P6.5-T01 拒绝重复、错步、错重试次数、跨 epoch 与跨 Owner 回包及非法状态跃迁
// preconditions: 构造同代次不同 Owner 及跨代次的 SimRuntimeOperationStore 实例
// level: component_integration
// entry_type: direct_component
// production_entry: SimRuntimeOperationStore::Begin
// production_source: infrastructure/request/runtime_operation_store.cpp
// call_chain: SimRuntimeOperationStore::Begin → SimRuntimeOperationStore::AdvanceStep → SimRuntimeOperationStore::RecordSent → SimRuntimeOperationStore::AcceptResult → SimRuntimeOperationStore::ClaimEarlyCompletion → SimRuntimeOperationStore::TryMarkTerminal
// test_doubles: 无
// assertions: 错步/错 attempt 返回 WrongStep；跨 epoch/跨 Owner 返回 UnknownRequest 且不影响本 Owner 记录；重复回包返回 Duplicate；终态后返回 AlreadyTerminal；ClaimEarlyCompletion 与 ClaimCompletion 全局仅允许一次认领
// breakpoints: infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::Begin | infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::AdvanceStep | infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::AcceptResult
// coverage_boundary: 纯请求状态存储机制边界验证；不含具体业务 Owner 策略
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, RejectsDuplicateWrongStepCrossEpochAndCrossOwnerReplies)
{
    SimRuntimeOperationStore assignmentStore(DEFAULT_RUNTIME_EPOCH, SimRequestOwner::Assignment);
    SimRuntimeOperationStore cardStore(DEFAULT_RUNTIME_EPOCH, SimRequestOwner::LocalCard);
    EXPECT_EQ(assignmentStore.ReadRuntimeEpoch(), DEFAULT_RUNTIME_EPOCH);

    const SimCompletionPlan plan {SimInternalCompletionRoute {{42}}, false};
    const SimRequestId parentRequest = assignmentStore.Begin(SimSlotTarget {{0}}, plan);
    const SimStepRef parentStep {parentRequest, 1, 0};
    ASSERT_TRUE(assignmentStore.AdvanceStep({parentRequest, 0, 0}, 1, 0, std::nullopt));
    ASSERT_TRUE(assignmentStore.RecordRadioStep(parentStep));
    // Duplicate device-step registration on the same step is rejected.
    EXPECT_FALSE(assignmentStore.RecordRadioStep(parentStep));

    // Same numeric request value (1) in another Owner namespace must stay completely isolated.
    const SimRequestId cardRequest = cardStore.Begin(SimSlotTarget {{0}}, plan, parentStep);
    EXPECT_EQ(cardRequest.simValue_, parentRequest.simValue_);
    ASSERT_TRUE(cardStore.AdvanceStep({cardRequest, 0, 0}, 1, 1, std::nullopt));
    ASSERT_TRUE(RecordSentStep(cardStore, {cardRequest, 1, 1}, SimSessionRef {DEFAULT_RUNTIME_EPOCH, {0}, 5}));
    const auto cardSnapshot = cardStore.Read(cardRequest);
    ASSERT_TRUE(cardSnapshot.has_value());
    EXPECT_EQ(cardSnapshot->simContext_.simParent_, std::optional<SimStepRef> {parentStep});

    // Cross-Owner reads, waits, results, and retirement are rejected without touching the other Owner.
    EXPECT_FALSE(assignmentStore.Read(cardRequest).has_value());
    EXPECT_FALSE(assignmentStore.ReadLateEvidence(cardRequest).has_value());
    EXPECT_EQ(assignmentStore.AcceptResult({cardRequest, 1, 0}, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::UnknownRequest);
    assignmentStore.EndWait(cardRequest, SimWaitState::CallerDied);
    EXPECT_EQ(cardStore.Read(cardRequest)->simWait_, SimWaitState::Waiting);

    // Cross-epoch replies (different generation or different instance) are rejected as UnknownRequest.
    const SimStepRef nextEpochStep {{parentRequest.simValue_, NEXT_RUNTIME_EPOCH, SimRequestOwner::Assignment}, 1, 0};
    const SimStepRef foreignInstanceStep {
        {parentRequest.simValue_, FOREIGN_INSTANCE_EPOCH, SimRequestOwner::Assignment}, 1, 0};
    EXPECT_EQ(assignmentStore.AcceptResult(nextEpochStep, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::UnknownRequest);
    EXPECT_EQ(assignmentStore.AcceptResult(foreignInstanceStep, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::UnknownRequest);

    // Wrong step index and wrong attempt index return WrongStep without consuming the step.
    EXPECT_EQ(assignmentStore.AcceptResult({parentRequest, 0, 0}, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::WrongStep);
    EXPECT_EQ(assignmentStore.AcceptResult({parentRequest, 2, 0}, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::WrongStep);
    EXPECT_EQ(assignmentStore.AcceptResult({parentRequest, 1, 1}, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::WrongStep);
    // AdvanceStep rejects non-increasing step numbers.
    EXPECT_FALSE(assignmentStore.AdvanceStep(parentStep, 1, 1, std::nullopt));

    // Exact step accepts once, then rejects duplicate, and rejects after advancing to retry attempt.
    EXPECT_EQ(assignmentStore.AcceptResult(parentStep, SimEffectKnowledge::Rejected),
        SimRuntimeOperationStore::ResultAdmission::Accepted);
    EXPECT_EQ(assignmentStore.AcceptResult(parentStep, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::Duplicate);

    // Advance to step 2 attempt 1; old step 1 reply is now WrongStep, new step 2 attempt 1 is Accepted.
    const SimStepRef retryStep {parentRequest, 2, 1};
    ASSERT_TRUE(assignmentStore.AdvanceStep(parentStep, 2, 1, std::nullopt));
    EXPECT_EQ(assignmentStore.AcceptResult(parentStep, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::WrongStep);
    EXPECT_EQ(assignmentStore.AcceptResult({parentRequest, 2, 0}, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::WrongStep);

    // ClaimEarlyCompletion succeeds once while Open and blocks later ClaimCompletion after terminal.
    EXPECT_TRUE(assignmentStore.ClaimEarlyCompletion(parentRequest));
    EXPECT_FALSE(assignmentStore.ClaimEarlyCompletion(parentRequest));
    EXPECT_EQ(assignmentStore.AcceptResult(retryStep, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::Accepted);
    EXPECT_TRUE(assignmentStore.TryMarkTerminal(parentRequest, SimTerminalState::Succeeded));
    EXPECT_TRUE(assignmentStore.TryMarkTerminal(parentRequest, SimTerminalState::Succeeded));
    EXPECT_FALSE(assignmentStore.TryMarkTerminal(parentRequest, SimTerminalState::Failed));
    EXPECT_FALSE(assignmentStore.ClaimEarlyCompletion(parentRequest));
    EXPECT_FALSE(assignmentStore.ClaimCompletion(parentRequest));
    EXPECT_EQ(assignmentStore.AcceptResult(retryStep, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::AlreadyTerminal);
    EXPECT_FALSE(assignmentStore.AdvanceStep(retryStep, 3, 2, std::nullopt));

    // Card store record remained completely undisturbed throughout Assignment transitions.
    const auto cardAfter = cardStore.Read(cardRequest);
    ASSERT_TRUE(cardAfter.has_value());
    EXPECT_EQ(cardAfter->simTerminal_, SimTerminalState::Open);
    EXPECT_EQ(cardAfter->simDeviceEffect_, SimEffectKnowledge::NotSent);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.StopSealsAdmissionRetainsUnknownEvidenceAndStaysRaceFree
// business: P6.5-T01 RetireAfterEvidenceRetention 保留策略、Stop 封口及多线程 TSan 并发交付安全
// preconditions: 在受控互斥域与 SimLegacyCompletion 上并发执行等待、交付、晚回结算与退休
// level: component_integration
// entry_type: direct_component
// production_entry: SimRuntimeOperationStore::RetireAfterEvidenceRetention
// production_source: infrastructure/request/runtime_operation_store.cpp
// call_chain: SimRuntimeOperationStore::RetireAfterEvidenceRetention → SimRuntimeOperationStore::AcceptLateEvidence → SimLegacyCompletion::RetainRoleWaiter → SimLegacyCompletion::CompleteLegacyInt → SimLegacyCompletion::AwaitPrimaryResult → SimLegacyCompletion::TakeRoleResult；SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate
// test_doubles: FakeControllablePrimaryWaitPort → SimLegacyPrimaryWaitPort；RecordingPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingFallbackIntCompletionPort → SimLegacyIntCompletionPort；FakeStopRadioPlatformPort → SimRadioPlatformPort
// assertions: Radio Stop 拒绝新命令且原命令结束后排空；Open 与未证实 Unknown 保留记录；已验证结束或晚回结清后退休；并发交付只唤醒原等待者
// breakpoints: infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::RetireAfterEvidenceRetention | infrastructure/compatibility/events/legacy_completion.cpp#SimLegacyCompletion::RetainRoleWaiter | infrastructure/compatibility/events/legacy_completion.cpp#SimLegacyCompletion::TakeRoleResult
// coverage_boundary: 受控 Host 多线程 TSan 并发压力验证；真实 FFRT/Binder 与设备退出先后归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, StopSealsAdmissionRetainsUnknownEvidenceAndStaysRaceFree)
{
    RequestWaitReceiptTargetTestFixture stopDriver;
    const auto stop = stopDriver.StopAndRejectNewAdmission();
    EXPECT_TRUE(stop.simStoppedDrained_);
    EXPECT_TRUE(stop.simPostStopRejected_);

    // 1. RetireAfterEvidenceRetention matrix across Open, Unknown(unverified), verifiedTransportEnd, and LateSettled.
    SimRuntimeOperationStore store(DEFAULT_RUNTIME_EPOCH, SimRequestOwner::ShowNumber);
    const SimCompletionPlan plan {SimCallbackCompletionRoute {{9}}, false};

    const SimRequestId openRequest = store.Begin(SimSlotTarget {{0}}, plan);
    store.RetireAfterEvidenceRetention(openRequest, false);
    store.RetireAfterEvidenceRetention(openRequest, true);
    EXPECT_TRUE(store.Read(openRequest).has_value());

    const SimRequestId verifiedEndRequest = store.Begin(SimSlotTarget {{0}}, plan);
    ASSERT_TRUE(store.AdvanceStep({verifiedEndRequest, 0, 0}, 1, 0, std::nullopt));
    EXPECT_EQ(store.AcceptResult({verifiedEndRequest, 1, 0}, SimEffectKnowledge::Unknown),
        SimRuntimeOperationStore::ResultAdmission::Accepted);
    ASSERT_TRUE(store.TryMarkTerminal(verifiedEndRequest, SimTerminalState::NeedsReconciliation));
    store.RetireAfterEvidenceRetention(verifiedEndRequest, false);
    EXPECT_TRUE(store.Read(verifiedEndRequest).has_value());
    // Transport-verified end retires even without late evidence.
    store.RetireAfterEvidenceRetention(verifiedEndRequest, true);
    EXPECT_FALSE(store.Read(verifiedEndRequest).has_value());
    EXPECT_FALSE(store.TryMarkTerminal(verifiedEndRequest, SimTerminalState::NeedsReconciliation));

    const SimRequestId lateSettledRequest = store.Begin(SimSlotTarget {{1}}, plan);
    ASSERT_TRUE(store.AdvanceStep({lateSettledRequest, 0, 0}, 1, 0, std::nullopt));
    EXPECT_EQ(store.AcceptResult({lateSettledRequest, 1, 0}, SimEffectKnowledge::Unknown),
        SimRuntimeOperationStore::ResultAdmission::Accepted);
    ASSERT_TRUE(store.TryMarkTerminal(lateSettledRequest, SimTerminalState::NeedsReconciliation));
    store.RetireAfterEvidenceRetention(lateSettledRequest, false);
    ASSERT_TRUE(store.Read(lateSettledRequest).has_value());
    ASSERT_TRUE(store.AcceptLateEvidence({lateSettledRequest, 1, 0}, SimEffectKnowledge::ConfirmedNotApplied));
    store.RetireAfterEvidenceRetention(lateSettledRequest, false);
    EXPECT_FALSE(store.Read(lateSettledRequest).has_value());
    EXPECT_FALSE(store.ReadLateEvidence(lateSettledRequest).has_value());

    // 2. Concurrent multi-thread TSan stress: independent waiters and mutex-guarded store race across rounds.
    constexpr uint32_t kRounds = 12;
    for (uint32_t round = 0; round < kRounds; ++round) {
        RecordingFallbackIntCompletionPort fallback;
        RecordingPrimaryHostPort host;
        FakeControllablePrimaryWaitPort waitPort;
        SimLegacyCompletion completion(fallback, &host, nullptr, nullptr, &waitPort);
        std::mutex storeMutex;
        SimRuntimeOperationStore concurrentStore(DEFAULT_RUNTIME_EPOCH, SimRequestOwner::Assignment);

        const auto waiterA = completion.RetainRoleWaiter();
        const auto waiterB = completion.RetainRoleWaiter();
        ASSERT_TRUE(waiterA.has_value());
        ASSERT_TRUE(waiterB.has_value());
        const auto planA = MakeRoleWaiterPlan(*waiterA, true);
        const auto planB = MakeRoleWaiterPlan(*waiterB, false);

        SimRequestId reqA {0, DEFAULT_RUNTIME_EPOCH, SimRequestOwner::Assignment};
        SimRequestId reqB {0, DEFAULT_RUNTIME_EPOCH, SimRequestOwner::Assignment};
        {
            std::lock_guard<std::mutex> guard(storeMutex);
            reqA = concurrentStore.Begin(SimSlotTarget {{0}}, planA);
            reqB = concurrentStore.Begin(SimSlotTarget {{1}}, planB);
            ASSERT_TRUE(concurrentStore.AdvanceStep({reqA, 0, 0}, 1, 0, std::nullopt));
            ASSERT_TRUE(concurrentStore.AdvanceStep({reqB, 0, 0}, 1, 0, std::nullopt));
        }

        std::promise<void> startGate;
        std::shared_future<void> begin = startGate.get_future().share();
        std::atomic<uint32_t> claimedA {0};
        std::atomic<uint32_t> claimedB {0};

        auto waiterThreadA = std::async(std::launch::async, [&] {
            begin.wait();
            const bool ready = completion.AwaitPrimaryResult(*waiterA, WAIT_BUDGET_THREE_SECONDS_MS);
            return std::make_pair(ready, completion.TakeRoleResult(*waiterA));
        });
        auto waiterThreadB = std::async(std::launch::async, [&] {
            begin.wait();
            const bool ready = completion.AwaitPrimaryResult(*waiterB, WAIT_BUDGET_THREE_SECONDS_MS);
            return std::make_pair(ready, completion.TakeRoleResult(*waiterB));
        });
        auto deliverA1 = std::async(std::launch::async, [&] {
            begin.wait();
            bool shouldComplete = false;
            {
                std::lock_guard<std::mutex> guard(storeMutex);
                if (concurrentStore.AcceptResult({reqA, 1, 0}, SimEffectKnowledge::ConfirmedApplied) ==
                    SimRuntimeOperationStore::ResultAdmission::Accepted) {
                    (void)concurrentStore.TryMarkTerminal(reqA, SimTerminalState::Succeeded);
                    shouldComplete = concurrentStore.ClaimCompletion(reqA);
                }
            }
            if (shouldComplete) {
                claimedA.fetch_add(1, std::memory_order_relaxed);
                completion.CompleteLegacyInt(planA, 100 + static_cast<int32_t>(round));
            }
        });
        auto deliverA2 = std::async(std::launch::async, [&] {
            begin.wait();
            bool shouldComplete = false;
            {
                std::lock_guard<std::mutex> guard(storeMutex);
                if (concurrentStore.AcceptResult({reqA, 1, 0}, SimEffectKnowledge::ConfirmedApplied) ==
                    SimRuntimeOperationStore::ResultAdmission::Accepted) {
                    (void)concurrentStore.TryMarkTerminal(reqA, SimTerminalState::Succeeded);
                    shouldComplete = concurrentStore.ClaimCompletion(reqA);
                }
            }
            if (shouldComplete) {
                claimedA.fetch_add(1, std::memory_order_relaxed);
                completion.CompleteLegacyInt(planA, 100 + static_cast<int32_t>(round));
            }
        });
        auto deliverB = std::async(std::launch::async, [&] {
            begin.wait();
            bool shouldComplete = false;
            {
                std::lock_guard<std::mutex> guard(storeMutex);
                if (concurrentStore.AcceptResult({reqB, 1, 0}, SimEffectKnowledge::ConfirmedApplied) ==
                    SimRuntimeOperationStore::ResultAdmission::Accepted) {
                    (void)concurrentStore.TryMarkTerminal(reqB, SimTerminalState::Succeeded);
                    shouldComplete = concurrentStore.ClaimCompletion(reqB);
                }
            }
            if (shouldComplete) {
                claimedB.fetch_add(1, std::memory_order_relaxed);
                completion.CompleteLegacyInt(planB, 200 + static_cast<int32_t>(round));
            }
        });

        startGate.set_value();
        deliverA1.get();
        deliverA2.get();
        deliverB.get();
        const auto [readyA, resA] = waiterThreadA.get();
        const auto [readyB, resB] = waiterThreadB.get();
        EXPECT_TRUE(readyA);
        EXPECT_TRUE(readyB);
        EXPECT_EQ(resA, std::optional<int32_t> {100 + static_cast<int32_t>(round)});
        EXPECT_EQ(resB, std::optional<int32_t> {200 + static_cast<int32_t>(round)});
        EXPECT_EQ(claimedA.load(), 1u);
        EXPECT_EQ(claimedB.load(), 1u);
        EXPECT_EQ(host.NotificationCount(), 0u);
        {
            std::lock_guard<std::mutex> guard(storeMutex);
            concurrentStore.RetireAfterEvidenceRetention(reqA);
            concurrentStore.RetireAfterEvidenceRetention(reqB);
            EXPECT_FALSE(concurrentStore.Read(reqA).has_value());
            EXPECT_FALSE(concurrentStore.Read(reqB).has_value());
        }
    }
}

/** @brief Deterministic PIN device for the real PIN entry: records every command and never answers by itself. */
class RecordingPinIoPort final : public SimPinIoPort {
public:
    /** @brief Declares both card domains whose initial evidence the factory must observe. @see SimPinIoPort::InitialResources */
    std::vector<SimResourceKey> InitialResources() const override
    {
        return {{"primary-shared"}, {"other-card-ef"}};
    }

    /** @brief Routes slot 0 to the primary shared domain and slot 1 to the independent second card domain. */
    SimPinRouteResult ResolvePinRoute(SimSlotId slot) override
    {
        const SimResourceKey resource = slot == SimSlotId {1} ? SimResourceKey {"other-card-ef"} :
            SimResourceKey {"primary-shared"};
        return SimPinIoRoute {{slot, "USIM"}, {resource}};
    }

    /** @brief Records the accepted ticket and credential without answering. @return True: the device took the command. */
    bool SubmitUnlockPin(const SimCardCommandTicket &ticket, const std::u16string &pin) override
    {
        simCommands_.emplace_back(ticket, pin);
        if (const auto hook = std::exchange(simDuringSubmit_, nullptr)) {
            hook();
        }
        return true;
    }

    /** @brief Records the accepted ticket and the replacement PIN without answering. @return True. */
    bool SubmitUnlockPuk(const SimCardCommandTicket &ticket, const std::u16string &,
        const std::u16string &newPin) override
    {
        simCommands_.emplace_back(ticket, newPin);
        return true;
    }

    /**
     * @brief Builds device evidence for one recorded command with its exact original ticket.
     * @param[in] index Index into the recorded commands.
     * @param[in] status Device reply status.
     * @param[in] remaining Remaining attempts reported by the device.
     * @return Evidence that ends the command and releases its resources unless the device timed out.
     */
    SimCardCommandEvidence Reply(size_t index, SimPinReplyStatus status, int32_t remaining) const
    {
        const SimEffectKnowledge effect = status == SimPinReplyStatus::Unlocked ? SimEffectKnowledge::ConfirmedApplied :
            status == SimPinReplyStatus::TimedOut ? SimEffectKnowledge::Unknown : SimEffectKnowledge::ConfirmedNotApplied;
        const bool ended = status != SimPinReplyStatus::TimedOut;
        return {simCommands_.at(index).first, effect, ended, ended, ended, false, SimPinReply {status, remaining}};
    }

    /**
     * @brief Builds late evidence, for which the platform has also verified the current state of the card.
     * @param[in] index Index into the recorded commands.
     * @param[in] status Device reply status.
     * @return Evidence that may settle a command whose caller already has a result.
     */
    SimCardCommandEvidence VerifiedReply(size_t index, SimPinReplyStatus status) const
    {
        auto evidence = Reply(index, status, 3);
        evidence.simCurrentStateVerified_ = true;
        return evidence;
    }

    /** Recorded commands in submission order with their credential. */
    std::vector<std::pair<SimCardCommandTicket, std::u16string>> simCommands_;
    /** Runs once while the platform still takes the next PIN command, before the submission returns. */
    std::function<void()> simDuringSubmit_;
};

/** @brief Host retry queue with a clock that only the test moves. */
class FakePinWaitSchedulerPort final : public SimRetrySchedulerPort {
public:
    /** @brief Keeps the event until the clock reaches its time, unless the queue refuses. */
    std::optional<uint64_t> ScheduleRetry(const SimScheduledRetryEvent &event, uint64_t delayMilliseconds,
        const std::weak_ptr<SimScheduledRetrySink> &sink) override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        if (simRefuse_ || !simAudit_.simAccepting_) {
            ++simAudit_.simRejected_;
            return std::nullopt;
        }
        simLast_ = {++simLastTask_, simClock_ + delayMilliseconds, event, sink};
        simTasks_.push_back(simLast_);
        ++simAudit_.simScheduled_;
        return simLastTask_;
    }

    /** @brief Removes one event that has not started. */
    bool CancelRetry(uint64_t schedulerTask) override
    {
        return Remove([schedulerTask](const Task &task) { return task.simId_ == schedulerTask; }) == 1;
    }

    /** @brief Removes the waiting events of one Owner. */
    bool CancelAllForOwner(SimRuntimeEpoch epoch, SimRequestOwner owner) override
    {
        Remove([&](const Task &task) {
            return task.simEvent_.simRequest_.simEpoch_ == epoch && task.simEvent_.simRequest_.simOwner_ == owner;
        });
        return true;
    }

    /** @brief Refuses new events and removes the waiting ones. */
    bool StopAcceptingAndCancel() override
    {
        {
            std::lock_guard<std::mutex> guard(simMutex_);
            simAudit_.simAccepting_ = false;
        }
        Remove([](const Task &) { return true; });
        return true;
    }

    /** @return Counters with the events that still wait. */
    SimRetrySchedulerAudit Audit() const override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        auto audit = simAudit_;
        audit.simPending_ = simTasks_.size();
        return audit;
    }

    /** @brief Makes the queue refuse new events, as a host without capacity does. */
    void Refuse(bool refuse)
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simRefuse_ = refuse;
    }

    /** @return The event that was kept last. */
    SimScheduledRetryEvent LastEvent() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simLast_.simEvent_;
    }

    /** @brief Reports the last event once more, as a host does that starts it before it sees the cancellation.
     * @return Whether the receiver still used it. */
    bool RepeatLast() const
    {
        std::unique_lock<std::mutex> guard(simMutex_);
        const auto task = simLast_;
        guard.unlock();
        const auto sink = task.simSink_.lock();
        return sink && sink->AcceptScheduledProtocolRetry(task.simEvent_);
    }

    /** @brief Moves the clock and reports every event that is due, without holding the lock of the queue.
     * @return Number of events that the receiver used. */
    size_t Advance(uint64_t milliseconds)
    {
        size_t used = 0;
        std::unique_lock<std::mutex> guard(simMutex_);
        simClock_ += milliseconds;
        while (true) {
            const auto due = std::find_if(simTasks_.begin(), simTasks_.end(),
                [this](const Task &task) { return task.simDue_ <= simClock_; });
            if (due == simTasks_.end()) {
                return used;
            }
            const auto task = *due;
            simTasks_.erase(due);
            ++simAudit_.simRunning_;
            guard.unlock();
            if (const auto sink = task.simSink_.lock()) {
                used += sink->AcceptScheduledProtocolRetry(task.simEvent_) ? 1 : 0;
            }
            guard.lock();
            --simAudit_.simRunning_;
            ++simAudit_.simDelivered_;
        }
    }

private:
    /** @brief One event and the time at which it is due. */
    struct Task {
        uint64_t simId_;
        uint64_t simDue_;
        SimScheduledRetryEvent simEvent_;
        std::weak_ptr<SimScheduledRetrySink> simSink_;
    };

    /** @brief Removes the matching events and counts them as cancelled. @return Number of removed events. */
    size_t Remove(const std::function<bool(const Task &)> &matches)
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        const auto kept = std::remove_if(simTasks_.begin(), simTasks_.end(), matches);
        const auto removed = static_cast<size_t>(simTasks_.end() - kept);
        simTasks_.erase(kept, simTasks_.end());
        simAudit_.simCancelled_ += removed;
        return removed;
    }

    mutable std::mutex simMutex_;
    std::vector<Task> simTasks_;
    Task simLast_ {};
    uint64_t simClock_ {0};
    uint64_t simLastTask_ {0};
    bool simRefuse_ {false};
    SimRetrySchedulerAudit simAudit_;
};

/** @brief Records legacy PIN host deliveries and queues PIN entry tasks for stepwise execution. */
class RecordingPinEntryHostPort final : public SimLegacyPinHostPort {
public:
    /** One original-API PIN result. */
    struct Result {
        uint64_t simCallback_;
        int32_t simStatus_;
        std::optional<int32_t> simUnlockResult_;
        int32_t simRemaining_;
    };

    /** @brief Retains every non-null callback token. */
    std::optional<SimCompletionId> RetainPinCallback(SimLegacyCallbackRef callback) override
    {
        if (callback.simToken_ == 0) {
            return std::nullopt;
        }
        return SimCompletionId {{callback.simToken_}};
    }

    /** @brief Counts callback releases. */
    void ReleasePinCallback(SimCompletionId) override
    {
        ++simReleased_;
    }

    /** @brief Queues the task instead of running it so every device step is observable. */
    bool PostPinTask(std::function<void()> task) override
    {
        simTasks_.push_back(std::move(task));
        return true;
    }

    /** @return Distinct negative code per PIN error; the exact telephony code is a product mapping. */
    int32_t PinError(SimLegacyPinError error) const override
    {
        return -static_cast<int32_t>(error) - 1;
    }

    /** @brief Records one original-API PIN result. */
    void TransferOriginalPinResult(SimCompletionId callback, int32_t status, std::optional<int32_t> unlockResult,
        int32_t remaining) override
    {
        std::lock_guard<std::mutex> guard(simResultMutex_);
        simResults_.push_back({callback.simValue_, status, unlockResult, remaining});
    }

    /** @brief Records one republished successful credential. */
    void CacheSuccessfulPinCredential(const SimSessionRef &session, SimPinCredentialKind kind,
        const std::u16string &credential) override
    {
        simCredentials_.emplace_back(session, kind, credential);
    }

    /** @brief Records one PIN state change notification. */
    void NotifyPinStateChanged(const SimSessionRef &session) override
    {
        simChanged_.push_back(session);
    }

    /** @brief Runs the oldest queued task on the test thread. */
    void RunNext()
    {
        ASSERT_FALSE(simTasks_.empty());
        auto task = std::move(simTasks_.front());
        simTasks_.pop_front();
        task();
    }

    /** @return Snapshot of the recorded results in delivery order. */
    std::vector<Result> Results() const
    {
        std::lock_guard<std::mutex> guard(simResultMutex_);
        return simResults_;
    }

    /** @return Number of results delivered for @p callback token. */
    size_t ResultCountFor(uint64_t callback) const
    {
        std::lock_guard<std::mutex> guard(simResultMutex_);
        return static_cast<size_t>(std::count_if(simResults_.begin(), simResults_.end(),
            [callback](const Result &result) { return result.simCallback_ == callback; }));
    }

    /** @return Number of credentials republished after unlock. */
    size_t CredentialCount() const
    {
        return simCredentials_.size();
    }

    /** @return Number of PIN state change notifications. */
    size_t ChangedCount() const
    {
        return simChanged_.size();
    }

private:
    std::deque<std::function<void()>> simTasks_;
    /** The end of a wait and a device reply can come from different threads. */
    mutable std::mutex simResultMutex_;
    std::vector<Result> simResults_;
    std::vector<std::tuple<SimSessionRef, SimPinCredentialKind, std::u16string>> simCredentials_;
    std::vector<SimSessionRef> simChanged_;
    size_t simReleased_ {0};
};

/** @brief Keeps the borrowed platform ports alive for the production Assignment Store adapter. */
struct PinEntryAssignmentTestPorts {
    FakeBlackBoxParameterPort simParameters_;
    FakeBlackBoxRoleProviderPort simProvider_;
    SimAssignmentStoreAdapter simAdapter_ {simParameters_, &simProvider_};
};

/** @brief Supplies the real module graph with the PIN device fake and the recording PIN host port. */
struct PinEntryModuleTestPorts {
    const std::shared_ptr<FakeBlackBoxAccountStore> simAccount_ = std::make_shared<FakeBlackBoxAccountStore>();
    const std::shared_ptr<PinEntryAssignmentTestPorts> simAssignment_ = std::make_shared<PinEntryAssignmentTestPorts>();
    const std::shared_ptr<FakeBlackBoxRadioPlatformPort> simRadio_ = std::make_shared<FakeBlackBoxRadioPlatformPort>();
    const std::shared_ptr<RecordingBlackBoxOutputPort> simOutput_ = std::make_shared<RecordingBlackBoxOutputPort>();
    const std::shared_ptr<RecordingBlackBoxCompletionPort> simCompletion_ =
        std::make_shared<RecordingBlackBoxCompletionPort>();
    const std::shared_ptr<FakeBlackBoxScheduler> simDispatch_ = std::make_shared<FakeBlackBoxScheduler>();
    const std::shared_ptr<FakePinWaitSchedulerPort> simScheduler_ = std::make_shared<FakePinWaitSchedulerPort>();
    const std::shared_ptr<RecordingPrimaryHostPort> simPrimaryHost_ = std::make_shared<RecordingPrimaryHostPort>();
    const std::shared_ptr<RecordingPinEntryHostPort> simPinHost_ = std::make_shared<RecordingPinEntryHostPort>();
    const std::shared_ptr<RecordingPinIoPort> simPinIo_ = std::make_shared<RecordingPinIoPort>();

    /** @return Factory ports whose two card domains start verified and available. */
    SimCoreModulePorts MakePorts() const
    {
        SimCoreModulePorts ports;
        ports.simPrimaryResources_ = {{"primary-shared"}, {"other-card-ef"}};
        ports.simAccountStore_ = simAccount_;
        ports.simAssignmentStore_ = std::shared_ptr<SimAssignmentStore>(simAssignment_, &simAssignment_->simAdapter_);
        ports.simOutput_ = simOutput_;
        ports.simCompletion_ = simCompletion_;
        ports.simRadio_ = simRadio_;
        ports.simScheduler_ = simScheduler_;
        ports.simOwnerDispatch_ = simDispatch_;
        ports.simPrimaryHost_ = simPrimaryHost_;
        ports.simPinHost_ = simPinHost_;
        ports.simPinIo_ = simPinIo_;
        ports.simInitialEvidence_ = [](const SimResourceKey &, SimRuntimeEpoch epoch) ->
            std::optional<SimInitialRecoveryEvidence> {
            return SimInitialRecoveryEvidence {epoch, true, true};
        };
        return ports;
    }

    /** @return Two-slot catalog matching the two card domains. */
    static std::shared_ptr<const SimSlotCatalog> MakeCatalog()
    {
        return std::make_shared<SimSlotCatalog>(MakeTwoCardTestSlots(), SimLegacyCapacityMeasures {2, 2, 2, 2, 2});
    }
};

/** @brief Pins the Target PIN entry's wait unit, late-reply isolation, duplicate-reply rejection and Stop sealing. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryWaitUnitLateReplyAndDuplicateReplyThroughRealEntry
// business: P6.5-T01 真实 PIN 入口的等待单位、晚回与重复回包隔离（SIM-058.REQUEST-WAIT-RECEIPT-ISOLATION，LD-20）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令、由测试显式投递回执；PIN 宿主替身把入口任务排队后逐步执行
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimCardCommandTransport::Submit → SimResourceBarrier::Acquire → SimCardCommandTransport::AcceptEvidence → SimPinUnlockRuntime::AcceptReply → SimLegacyCompletion::CompletePin → SimLegacyPinHostPort::TransferOriginalPinResult
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；RecordingPrimaryHostPort → SimLegacyPrimaryHostPort；FakeBlackBoxScheduler、FakeBlackBoxRadioPlatformPort、FakeBlackBoxAccountStore、RecordingBlackBoxOutputPort、RecordingBlackBoxCompletionPort
// assertions: 未答命令 19,999 ms 内不交付，满 20 s 时原调用者得到一次超时失败，卡保持 Locked；同卡域第二条命令被资源准入拒绝、设备不收第二条；晚回只结清自身票据并交付 {0,-1,7}，另一卡域等待命令不被唤醒；重复回包被拒；释放的卡域接纳带独立票据的新命令；独立票据分别结清 {0,0,3}；Stop 后新提交被拒且无设备命令与回调
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::UnlockCard | card/runtime/card_command_transport.cpp#SimCardCommandTransport::Submit | card/runtime/card_command_transport.cpp#SimCardCommandTransport::AcceptEvidence | infrastructure/compatibility/events/legacy_completion.cpp#SimLegacyCompletion::CompletePin
// coverage_boundary: 只验证 Target 真实 PIN 入口的请求与回执隔离；Legacy 侧对照由 RealSimPrimary.MigrationP65T01* 承担；真实 FFRT/Binder 与设备结束先后归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryWaitUnitLateReplyAndDuplicateReplyThroughRealEntry)
{
    PinEntryModuleTestPorts host;
    auto creation = CreateCoreSimModule(host.MakePorts(), PinEntryModuleTestPorts::MakeCatalog(), {});
    ASSERT_TRUE(std::holds_alternative<SimCoreModuleHandle>(creation));
    auto module = std::get<SimCoreModuleHandle>(std::move(creation));
    ASSERT_NE(module, nullptr);
    const SimCardApplicationTarget primaryApplication {{0}, "USIM"};
    const SimCardApplicationTarget secondaryApplication {{1}, "USIM"};
    const auto primary = module->ObserveCardApplication(primaryApplication, 1);
    const auto secondary = module->ObserveCardApplication(secondaryApplication, 1);
    ASSERT_TRUE(primary.has_value());
    ASSERT_TRUE(secondary.has_value());
    ASSERT_TRUE(module->ObservePinLocked(*primary));
    ASSERT_TRUE(module->ObservePinLocked(*secondary));
    ASSERT_EQ(module->ReadLockState(*primary), SimCardLockState::Locked);
    const SimLegacyCallbackRef firstCallback {31};
    const SimLegacyCallbackRef secondCallback {32};
    const SimLegacyCallbackRef thirdCallback {33};
    const SimLegacyCallbackRef fourthCallback {34};
    const SimLegacyCallbackRef refusedCallback {35};

    // 1. Wait unit: the PIN owner ends the wait of the caller after the 20 seconds of Legacy, once and as a
    //    failure. The command itself stays unanswered and still holds its card domain.
    EXPECT_EQ(module->UnlockPin(0, u"1111", CALLER, firstCallback), 0);
    host.simPinHost_->RunNext();
    ASSERT_EQ(host.simPinIo_->simCommands_.size(), 1u);
    host.simScheduler_->Advance(WAIT_BUDGET_TWENTY_SECONDS_MS - 1);
    EXPECT_TRUE(host.simPinHost_->Results().empty());
    host.simScheduler_->Advance(1);
    ASSERT_EQ(host.simPinHost_->Results().size(), 1u);
    {
        const auto expired = host.simPinHost_->Results().front();
        EXPECT_EQ(expired.simCallback_, firstCallback.simToken_);
        EXPECT_EQ(expired.simStatus_, host.simPinHost_->PinError(SimLegacyPinError::WaitExpired));
        EXPECT_FALSE(expired.simUnlockResult_.has_value());
    }
    EXPECT_EQ(module->ReadLockState(*primary), SimCardLockState::Locked);
    RecordProperty("target_pin_entry_wait_producer", "PIN_OWNER");

    // 2. Late reply: a second command on the in-flight card domain is refused at resource admission, so the
    //    device never sees it and the first command's late reply can only settle its own ticket. A command
    //    waiting on the independent second domain is not woken by that reply either.
    EXPECT_EQ(module->UnlockPin(0, u"2222", CALLER, secondCallback), 0);
    host.simPinHost_->RunNext();
    ASSERT_EQ(host.simPinIo_->simCommands_.size(), 1u);
    ASSERT_EQ(host.simPinHost_->ResultCountFor(secondCallback.simToken_), 1u);
    {
        const auto refused = host.simPinHost_->Results().back();
        EXPECT_NE(refused.simStatus_, 0);
        EXPECT_FALSE(refused.simUnlockResult_.has_value());
    }
    EXPECT_EQ(module->UnlockPin(1, u"2222", CALLER, thirdCallback), 0);
    host.simPinHost_->RunNext();
    ASSERT_EQ(host.simPinIo_->simCommands_.size(), 2u);
    EXPECT_EQ(host.simPinHost_->ResultCountFor(thirdCallback.simToken_), 0u);
    // A late reply without a verified card state proves nothing about the next command, so it settles nothing.
    EXPECT_FALSE(module->AcceptPinIoEvidence(host.simPinIo_->Reply(0, SimPinReplyStatus::Incorrect, 7)));
    EXPECT_TRUE(module->AcceptPinIoEvidence(host.simPinIo_->VerifiedReply(0, SimPinReplyStatus::Incorrect)));
    EXPECT_EQ(host.simPinHost_->ResultCountFor(firstCallback.simToken_), 1u);
    EXPECT_EQ(host.simPinHost_->ResultCountFor(thirdCallback.simToken_), 0u);
    EXPECT_EQ(host.simPinHost_->Results().size(), 2u);
    EXPECT_EQ(module->ReadLockState(*primary), SimCardLockState::Locked);
    EXPECT_EQ(module->ReadLockState(*secondary), SimCardLockState::Locked);
    RecordProperty("target_late_wakeup_observed", "false");

    // 3. Duplicate reply: replaying the first command's reply is rejected and settles nothing else, while the
    //    domain it released admits a new command carrying its own ticket. The third command keeps waiting.
    EXPECT_FALSE(module->AcceptPinIoEvidence(host.simPinIo_->VerifiedReply(0, SimPinReplyStatus::Incorrect)));
    EXPECT_EQ(host.simPinHost_->Results().size(), 2u);
    EXPECT_EQ(host.simPinHost_->ResultCountFor(thirdCallback.simToken_), 0u);
    RecordProperty("target_duplicate_wakeup_observed", "false");
    EXPECT_EQ(module->UnlockPin(0, u"3333", CALLER, fourthCallback), 0);
    host.simPinHost_->RunNext();
    ASSERT_EQ(host.simPinIo_->simCommands_.size(), 3u);
    EXPECT_EQ(host.simPinHost_->ResultCountFor(fourthCallback.simToken_), 0u);

    // Each remaining command settles only from evidence that carries its own ticket.
    EXPECT_TRUE(module->AcceptPinIoEvidence(host.simPinIo_->Reply(1, SimPinReplyStatus::Unlocked, 3)));
    ASSERT_EQ(host.simPinHost_->ResultCountFor(thirdCallback.simToken_), 1u);
    {
        const auto settled = host.simPinHost_->Results().at(2);
        EXPECT_EQ(settled.simCallback_, thirdCallback.simToken_);
        EXPECT_EQ(settled.simStatus_, 0);
        EXPECT_EQ(settled.simUnlockResult_, std::optional<int32_t> {0});
        EXPECT_EQ(settled.simRemaining_, 3);
    }
    EXPECT_EQ(module->ReadLockState(*secondary), SimCardLockState::NotReady);
    EXPECT_TRUE(module->AcceptPinIoEvidence(host.simPinIo_->Reply(2, SimPinReplyStatus::Unlocked, 3)));
    ASSERT_EQ(host.simPinHost_->ResultCountFor(fourthCallback.simToken_), 1u);
    EXPECT_EQ(host.simPinHost_->CredentialCount(), 2u);
    EXPECT_EQ(host.simPinHost_->ChangedCount(), 2u);

    // 4. Stop seals the PIN entry: a later submission is refused without a device command or a callback result.
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_NE(module->UnlockPin(0, u"4444", CALLER, refusedCallback), 0);
    EXPECT_EQ(host.simPinIo_->simCommands_.size(), 3u);
    EXPECT_EQ(host.simPinHost_->Results().size(), 4u);
}

/** @brief Creates the module with one locked card and drives the PIN entry with a clock that the test moves. */
class PinEntryWaitTestFixture final {
public:
    /** @brief Creates the module graph and publishes the locked card of slot 0. */
    void Start()
    {
        auto creation = CreateCoreSimModule(simHost_.MakePorts(), PinEntryModuleTestPorts::MakeCatalog(), {});
        ASSERT_TRUE(std::holds_alternative<SimCoreModuleHandle>(creation));
        simModule_ = std::get<SimCoreModuleHandle>(std::move(creation));
        simSession_ = simModule_->ObserveCardApplication({{0}, "USIM"}, 1);
        ASSERT_TRUE(simSession_ && simModule_->ObservePinLocked(*simSession_));
    }

    /** @brief Unlocks one slot through the real entry and runs the queued task. */
    void Unlock(uint64_t callback, int32_t slot = 0)
    {
        ASSERT_EQ(simModule_->UnlockPin(slot, u"1111", CALLER, {callback}), 0);
        simHost_.simPinHost_->RunNext();
    }

    /** @brief Delivers the reply of the device to one recorded command. @return Whether its command took it. */
    bool Reply(size_t index, SimPinReplyStatus status, int32_t remaining)
    {
        return simModule_->AcceptPinIoEvidence(simHost_.simPinIo_->Reply(index, status, remaining));
    }

    /** @brief Delivers evidence with a verified card state. @return Whether it settled its command. */
    bool LateReply(size_t index, SimPinReplyStatus status)
    {
        return simModule_->AcceptPinIoEvidence(simHost_.simPinIo_->VerifiedReply(index, status));
    }

    /** @return Whether the last result is a timeout for @p callback, and the only result of that caller. */
    bool OnlyTimedOut(uint64_t callback) const
    {
        const auto results = simHost_.simPinHost_->Results();
        return simHost_.simPinHost_->ResultCountFor(callback) == 1 && results.back().simCallback_ == callback &&
            results.back().simStatus_ == simHost_.simPinHost_->PinError(SimLegacyPinError::WaitExpired) &&
            !results.back().simUnlockResult_;
    }

    PinEntryModuleTestPorts simHost_;
    SimCoreModuleHandle simModule_;
    /** Session of the locked card in slot 0 at the start of the test. */
    std::optional<SimSessionRef> simSession_;
};

/** @brief A reply in the last millisecond of the wait keeps its payload, and the wait then ends without a result. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryReplyBeforeTheEndReachesTheCallerOnce
// business: P6.5-T01 真实 PIN 入口的等待期限 / Reply Before The End Reaches The Caller Once（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 到期事件带原请求和尝试号；19,999 ms 时的应答原样交付（incorrect、remain=7）；等待随之取消，取消后仍到达的到期事件不被采用，满 20 s 后没有第二个结果；同卡域可再次解锁
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::CancelWait
// coverage_boundary: 虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryReplyBeforeTheEndReachesTheCallerOnce)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    fixture.Unlock(51);
    const auto event = fixture.simHost_.simScheduler_->LastEvent();
    const auto step = fixture.simHost_.simPinIo_->simCommands_.at(0).first.simStep_;
    EXPECT_EQ(event.simRequest_, step.simRequest_);
    EXPECT_EQ(event.simAttempt_, step.simAttempt_);
    EXPECT_EQ(event.simScheduleGeneration_, 1u);
    EXPECT_EQ(event.simPurpose_, SimScheduledRetryEvent::Purpose::ProtocolDeadline);
    fixture.simHost_.simScheduler_->Advance(WAIT_BUDGET_TWENTY_SECONDS_MS - 1);
    ASSERT_TRUE(fixture.Reply(0, SimPinReplyStatus::Incorrect, 7));
    ASSERT_EQ(fixture.simHost_.simPinHost_->Results().size(), 1u);
    const auto reply = fixture.simHost_.simPinHost_->Results().front();
    EXPECT_EQ(reply.simCallback_, 51u);
    EXPECT_EQ(reply.simStatus_, 0);
    EXPECT_EQ(reply.simUnlockResult_, std::optional<int32_t> {-1});
    EXPECT_EQ(reply.simRemaining_, 7);
    EXPECT_EQ(fixture.simHost_.simScheduler_->Audit().simPending_, 0u);
    EXPECT_EQ(fixture.simHost_.simScheduler_->Audit().simCancelled_, 1u);
    EXPECT_FALSE(fixture.simHost_.simScheduler_->RepeatLast());
    fixture.simHost_.simScheduler_->Advance(WAIT_BUDGET_TWENTY_SECONDS_MS);
    EXPECT_EQ(fixture.simHost_.simPinHost_->Results().size(), 1u);
    fixture.Unlock(52);
    ASSERT_EQ(fixture.simHost_.simPinIo_->simCommands_.size(), 2u);
    EXPECT_TRUE(fixture.Reply(1, SimPinReplyStatus::Incorrect, 6));
    EXPECT_EQ(fixture.simHost_.simPinHost_->ResultCountFor(52), 1u);
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

/** @brief UnlockPuk has the same 20 seconds, and a late success settles the command without unlocking the card. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryPukWaitsAsLongAsPin
// business: P6.5-T01 真实 PIN 入口的等待期限 / Puk Waits As Long As Pin（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPuk
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPuk → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: PUK 解锁在 19,999 ms 时没有结果，满 20 s 时原调用者得到一次超时失败；带核实状态的晚回只结清命令，不通知、不缓存 PIN
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPuk | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::ExpireWait
// coverage_boundary: 虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryPukWaitsAsLongAsPin)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    ASSERT_EQ(fixture.simModule_->UnlockPuk(0, u"2468", u"12345678", CALLER, {53}), 0);
    fixture.simHost_.simPinHost_->RunNext();
    fixture.simHost_.simScheduler_->Advance(WAIT_BUDGET_TWENTY_SECONDS_MS - 1);
    EXPECT_TRUE(fixture.simHost_.simPinHost_->Results().empty());
    EXPECT_EQ(fixture.simHost_.simScheduler_->Advance(1), 1u);
    EXPECT_FALSE(fixture.simHost_.simScheduler_->RepeatLast());
    EXPECT_TRUE(fixture.OnlyTimedOut(53));
    EXPECT_TRUE(fixture.LateReply(0, SimPinReplyStatus::Unlocked));
    EXPECT_TRUE(fixture.OnlyTimedOut(53));
    EXPECT_EQ(fixture.simModule_->ReadLockState(*fixture.simSession_), SimCardLockState::Locked);
    EXPECT_EQ(fixture.simHost_.simPinHost_->ChangedCount(), 0u);
    EXPECT_EQ(fixture.simHost_.simPinHost_->CredentialCount(), 0u);
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

/** @brief The wait belongs to the caller: it ends after the card was replaced and leaves the new card alone. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryReplacedCardKeepsItsOwnState
// business: P6.5-T01 真实 PIN 入口的等待期限 / Replaced Card Keeps Its Own State（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；等待期间换卡
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 换卡后原调用者仍在满 20 s 时得到一次超时失败；旧票据的晚回只结清原命令，新卡保持 Locked
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::AcceptScheduledProtocolRetry
// coverage_boundary: 虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryReplacedCardKeepsItsOwnState)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    fixture.Unlock(54);
    ASSERT_TRUE(fixture.simModule_->InvalidateVerifiedCard(*fixture.simSession_));
    const auto replacement = fixture.simModule_->ObserveCardApplication({{0}, "USIM"}, 2);
    ASSERT_TRUE(replacement && fixture.simModule_->ObservePinLocked(*replacement));
    fixture.simHost_.simScheduler_->Advance(WAIT_BUDGET_TWENTY_SECONDS_MS);
    EXPECT_TRUE(fixture.OnlyTimedOut(54));
    EXPECT_TRUE(fixture.LateReply(0, SimPinReplyStatus::Unlocked));
    EXPECT_TRUE(fixture.OnlyTimedOut(54));
    EXPECT_EQ(fixture.simModule_->ReadLockState(*replacement), SimCardLockState::Locked);
    EXPECT_EQ(fixture.simHost_.simPinHost_->ChangedCount(), 0u);
}

/** @brief A stop leaves the wait of an accepted caller alone, and the original reply still reaches that caller. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryStopKeepsTheWaitAndTheReply
// business: P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Keeps The Wait And The Reply（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；停止时命令未应答
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 首次停止报告 DeviceEffectsUnresolved，等待仍在；原设备应答原样交付一次并取消等待；下一次停止才封闭调度并 Drained
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain | infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::SealGates
// coverage_boundary: 虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryStopKeepsTheWaitAndTheReply)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    fixture.Unlock(55);
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    EXPECT_EQ(fixture.simHost_.simScheduler_->Audit().simPending_, 1u);
    EXPECT_TRUE(fixture.simHost_.simPinHost_->Results().empty());
    EXPECT_TRUE(fixture.Reply(0, SimPinReplyStatus::Unlocked, 3));
    ASSERT_EQ(fixture.simHost_.simPinHost_->Results().size(), 1u);
    EXPECT_EQ(fixture.simHost_.simPinHost_->Results().front().simUnlockResult_, std::optional<int32_t> {0});
    EXPECT_EQ(fixture.simHost_.simScheduler_->Audit().simPending_, 0u);
    EXPECT_TRUE(fixture.simHost_.simScheduler_->Audit().simAccepting_);
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_FALSE(fixture.simHost_.simScheduler_->Audit().simAccepting_);
}

/** @brief Repeated stops neither shorten nor extend the wait. Only verified evidence then ends the command. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryStopEndsTheWaitAfterTwentySeconds
// business: P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Ends The Wait After Twenty Seconds（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；停止后设备一直不应答，每次推进时钟后宿主都再次请求停止
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 满 20 s 前没有结果；满 20 s 时原调用者得到一次超时失败；此后停止封闭调度，仍报告 DeviceEffectsUnresolved；未核实的晚回被拒，核实的收据结清命令后 Drained，没有第二个结果
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain | infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::SealGates | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::AcceptScheduledProtocolRetry
// coverage_boundary: 虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryStopEndsTheWaitAfterTwentySeconds)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    auto &scheduler = *fixture.simHost_.simScheduler_;
    fixture.Unlock(56);
    const auto stop = [&fixture] { return fixture.simModule_->StopAcceptingAndDrain(); };
    EXPECT_EQ(stop(), SimModule::DrainResult::DeviceEffectsUnresolved);
    constexpr uint64_t HALF_MS = WAIT_BUDGET_TWENTY_SECONDS_MS / 2;
    for (const uint64_t step : {uint64_t {1}, HALF_MS, HALF_MS - 2}) {
        scheduler.Advance(step);
        EXPECT_EQ(stop(), SimModule::DrainResult::DeviceEffectsUnresolved);
        EXPECT_TRUE(fixture.simHost_.simPinHost_->Results().empty());
        EXPECT_EQ(scheduler.Audit().simPending_, 1u);
    }
    EXPECT_EQ(scheduler.Advance(1), 1u);
    EXPECT_TRUE(fixture.OnlyTimedOut(56));
    EXPECT_TRUE(scheduler.Audit().simAccepting_);
    EXPECT_EQ(stop(), SimModule::DrainResult::DeviceEffectsUnresolved);
    EXPECT_FALSE(scheduler.Audit().simAccepting_);
    EXPECT_FALSE(fixture.Reply(0, SimPinReplyStatus::Unlocked, 3));
    EXPECT_TRUE(fixture.LateReply(0, SimPinReplyStatus::Unlocked));
    EXPECT_TRUE(fixture.OnlyTimedOut(56));
    EXPECT_EQ(stop(), SimModule::DrainResult::Drained);
}

/** @brief A stop also leaves the wait of an UnlockPuk caller alone when no UnlockPin caller waits. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryStopKeepsTheWaitOfPukAlone
// business: P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Keeps The Wait Of Puk Alone（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；停止时只有一个 UnlockPuk 调用者在等待，设备一直不应答
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 首次停止报告 DeviceEffectsUnresolved，等待和调度都保留；19,999 ms 时没有结果，满 20 s 时原调用者得到一次超时失败；核实的收据结清命令后 Drained，没有第二个结果
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::HasWaitingCaller
// coverage_boundary: 虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryStopKeepsTheWaitOfPukAlone)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    auto &scheduler = *fixture.simHost_.simScheduler_;
    ASSERT_EQ(fixture.simModule_->UnlockPuk(0, u"2468", u"12345678", CALLER, {63}), 0);
    fixture.simHost_.simPinHost_->RunNext();
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    EXPECT_EQ(scheduler.Audit().simPending_, 1u);
    EXPECT_TRUE(scheduler.Audit().simAccepting_);
    scheduler.Advance(WAIT_BUDGET_TWENTY_SECONDS_MS - 1);
    EXPECT_TRUE(fixture.simHost_.simPinHost_->Results().empty());
    EXPECT_EQ(scheduler.Advance(1), 1u);
    EXPECT_TRUE(fixture.OnlyTimedOut(63));
    EXPECT_TRUE(fixture.LateReply(0, SimPinReplyStatus::Unlocked));
    EXPECT_TRUE(fixture.OnlyTimedOut(63));
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_FALSE(scheduler.Audit().simAccepting_);
}

/** @brief The scheduler closes only when the last accepted caller has its result, and new calls are refused before. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryStopSealsTheSchedulerAfterTheLastCaller
// business: P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Seals The Scheduler After The Last Caller（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；两张卡各有一条命令，先后相差 1 s；停止后又有新调用
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 停止后新的 UnlockPin 和 UnlockPuk 被拒，设备没有收到命令；第一个调用者到期后调度仍开放，第二个调用者按自己的期限到期；之后调度封闭
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain | infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::SealGates
// coverage_boundary: 虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryStopSealsTheSchedulerAfterTheLastCaller)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    const auto second = fixture.simModule_->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(second && fixture.simModule_->ObservePinLocked(*second));
    constexpr uint64_t LATER_MS = 1000;
    auto &scheduler = *fixture.simHost_.simScheduler_;
    fixture.Unlock(57, 0);
    scheduler.Advance(LATER_MS);
    fixture.Unlock(58, 1);
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    EXPECT_NE(fixture.simModule_->UnlockPin(0, u"1111", CALLER, {59}), 0);
    EXPECT_NE(fixture.simModule_->UnlockPuk(1, u"1111", u"12345678", CALLER, {59}), 0);
    EXPECT_EQ(fixture.simHost_.simPinIo_->simCommands_.size(), 2u);
    scheduler.Advance(WAIT_BUDGET_TWENTY_SECONDS_MS - LATER_MS);
    EXPECT_TRUE(fixture.OnlyTimedOut(57));
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    EXPECT_TRUE(scheduler.Audit().simAccepting_);
    scheduler.Advance(LATER_MS - 1);
    EXPECT_EQ(fixture.simHost_.simPinHost_->ResultCountFor(58), 0u);
    scheduler.Advance(1);
    EXPECT_TRUE(fixture.OnlyTimedOut(58));
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    EXPECT_FALSE(scheduler.Audit().simAccepting_);
    EXPECT_EQ(fixture.simHost_.simPinHost_->ResultCountFor(59), 0u);
    EXPECT_TRUE(fixture.LateReply(0, SimPinReplyStatus::Unlocked));
    EXPECT_TRUE(fixture.LateReply(1, SimPinReplyStatus::Unlocked));
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

/** @brief While a caller waits, a stop cancels the scheduled work of Assignment and nothing else. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryStopCancelsAssignmentWorkOnly
// business: P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Cancels Assignment Work Only（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身中另有一项属于 Assignment 的到期任务，由测试登记
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::PostOwnerSeal → SimPrimaryHostLifecycle::SealOnOwnerThread → SimAssignmentService::StopAcceptingAndObserveScheduledRetries
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 首次停止取消 Assignment 的任务，PIN 等待仍在；PIN 调用者之后按期得到超时；命令结清后 Drained
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain | infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::SealOnOwnerThread
// coverage_boundary: Assignment 的任务由测试直接登记，只证明取消按 Owner 区分；真实主卡切换的重试与期限由各自用例覆盖
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryStopCancelsAssignmentWorkOnly)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    auto &scheduler = *fixture.simHost_.simScheduler_;
    fixture.Unlock(62);
    auto assignmentWork = scheduler.LastEvent();
    assignmentWork.simRequest_.simOwner_ = SimRequestOwner::Assignment;
    ASSERT_TRUE(scheduler.ScheduleRetry(assignmentWork, WAIT_BUDGET_TWENTY_SECONDS_MS, {}));
    ASSERT_EQ(scheduler.Audit().simPending_, 2u);
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    EXPECT_EQ(scheduler.Audit().simPending_, 1u);
    EXPECT_EQ(scheduler.Audit().simCancelled_, 1u);
    EXPECT_EQ(scheduler.Advance(WAIT_BUDGET_TWENTY_SECONDS_MS), 1u);
    EXPECT_TRUE(fixture.OnlyTimedOut(62));
    EXPECT_TRUE(fixture.LateReply(0, SimPinReplyStatus::Unlocked));
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

/** @brief Without a waiting caller the first stop still seals the scheduler at once. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryStopWithoutCallerSealsAtOnce
// business: P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Without Caller Seals At Once（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；停止时没有调用者等待：一次没有命令，一次命令已超时但设备仍未应答
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 两种情形下首次停止都立即封闭调度；没有命令时 Drained，命令未结清时 DeviceEffectsUnresolved
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain | infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::SealGates
// coverage_boundary: 虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryStopWithoutCallerSealsAtOnce)
{
    PinEntryWaitTestFixture idle;
    ASSERT_NO_FATAL_FAILURE(idle.Start());
    EXPECT_EQ(idle.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_FALSE(idle.simHost_.simScheduler_->Audit().simAccepting_);

    PinEntryWaitTestFixture expired;
    ASSERT_NO_FATAL_FAILURE(expired.Start());
    expired.Unlock(60);
    expired.simHost_.simScheduler_->Advance(WAIT_BUDGET_TWENTY_SECONDS_MS);
    EXPECT_TRUE(expired.OnlyTimedOut(60));
    EXPECT_EQ(expired.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    EXPECT_FALSE(expired.simHost_.simScheduler_->Audit().simAccepting_);
    EXPECT_TRUE(expired.LateReply(0, SimPinReplyStatus::Unlocked));
    EXPECT_EQ(expired.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

/** @brief The caller gets exactly one timeout when the host stops the module while the wait ends on another thread. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryStopAndEndOnTwoThreadsGiveOneResult
// business: P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop And End On Two Threads Give One Result（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；停止线程与到期线程同时运行，重复 200 轮
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 每轮原调用者恰好得到一次超时失败；命令结清后停止能够 Drained
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::HasWaitingCaller
// coverage_boundary: 虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryStopAndEndOnTwoThreadsGiveOneResult)
{
    constexpr size_t ROUNDS = 200;
    for (size_t round = 0; round < ROUNDS; ++round) {
        PinEntryWaitTestFixture fixture;
        ASSERT_NO_FATAL_FAILURE(fixture.Start());
        fixture.Unlock(61);
        ASSERT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
        std::atomic<bool> start {false};
        std::thread host([&] {
            while (!start.load()) {
                std::this_thread::yield();
            }
            EXPECT_NE(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
        });
        start.store(true);
        fixture.simHost_.simScheduler_->Advance(WAIT_BUDGET_TWENTY_SECONDS_MS);
        host.join();
        ASSERT_TRUE(fixture.OnlyTimedOut(61));
        EXPECT_TRUE(fixture.LateReply(0, SimPinReplyStatus::Unlocked));
        ASSERT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    }
}

/** @brief A command whose wait cannot be limited is not sent, and the card is free for the next attempt. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryRefusedWaitSendsNoCommand
// business: P6.5-T01 真实 PIN 入口的等待期限 / Refused Wait Sends No Command（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；调度替身拒绝登记
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 调度拒绝时设备收不到命令，原调用者得到一次失败；卡域没有占用，恢复后可再次解锁
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::StartWait
// coverage_boundary: 虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryRefusedWaitSendsNoCommand)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    fixture.simHost_.simScheduler_->Refuse(true);
    fixture.Unlock(56);
    EXPECT_TRUE(fixture.simHost_.simPinIo_->simCommands_.empty());
    ASSERT_EQ(fixture.simHost_.simPinHost_->Results().size(), 1u);
    EXPECT_EQ(fixture.simHost_.simPinHost_->Results().front().simStatus_,
        fixture.simHost_.simPinHost_->PinError(SimLegacyPinError::RilFailure));
    EXPECT_FALSE(fixture.simHost_.simPinHost_->Results().front().simUnlockResult_);
    fixture.simHost_.simScheduler_->Refuse(false);
    fixture.Unlock(57);
    ASSERT_EQ(fixture.simHost_.simPinIo_->simCommands_.size(), 1u);
    EXPECT_EQ(fixture.simHost_.simPinHost_->ResultCountFor(57), 0u);
    EXPECT_TRUE(fixture.Reply(0, SimPinReplyStatus::Incorrect, 7));
    EXPECT_EQ(fixture.simHost_.simPinHost_->ResultCountFor(57), 1u);
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

/** @brief A runtime without a receiver for the end of a wait sends nothing, so no caller can wait forever. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryUnboundWaitSendsNoCommand
// business: P6.5-T01 真实 PIN 入口的等待期限 / Unbound Wait Sends No Command（SIM-058，LD-35）
// preconditions: 独立装配 SimPinUnlockRuntime，未调用 BindWaitSink；卡应用已观察，卡域可用
// level: component_integration
// entry_type: direct_component
// production_entry: SimPinUnlockRuntime::Unlock
// production_source: card/security/pin_unlock_runtime.cpp
// call_chain: SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait ⇢ 未下发：SimCardCommandTransport::Submit → SimLegacyCompletion::CompletePin
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 设备收不到命令，调度器没有等待，原调用者得到一次失败，运输层没有遗留命令
// breakpoints: card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::Unlock | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::StartWait
// coverage_boundary: 虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryUnboundWaitSendsNoCommand)
{
    TopologyDiscoveryTestFixture topology;
    constexpr SimRuntimeEpoch epoch {5, 9};
    constexpr SimSlotId slot {1};
    SimSessionRegistry sessions(epoch);
    SimCardObservationRuntime card(topology.simCatalog_, sessions, topology.simTopology_, epoch);
    RecordingPinIoPort io;
    RecordingPinEntryHostPort host;
    SimLegacyCompletion completion(topology.simCompletion_, nullptr, nullptr, &host);
    SimResourceBarrier resources(epoch);
    for (const auto &resource : io.InitialResources()) {
        ASSERT_TRUE(resources.RegisterForInitialCheck(resource));
        ASSERT_TRUE(resources.AcceptInitialRecoveryEvidence(resource, {epoch, true, true}));
    }
    SimCardCommandTransport transport(card, resources, epoch);
    FakePinWaitSchedulerPort scheduler;
    SimPinUnlockRuntime pin(card, transport, io, completion, scheduler);
    ASSERT_TRUE(card.ObserveCardApplication({slot, "USIM"}, 1));
    pin.Unlock(slot, u"1111", {71});
    EXPECT_TRUE(io.simCommands_.empty());
    EXPECT_EQ(scheduler.Audit().simScheduled_, 0u);
    ASSERT_EQ(host.Results().size(), 1u);
    EXPECT_EQ(host.Results().front().simStatus_, host.PinError(SimLegacyPinError::RilFailure));
    EXPECT_FALSE(transport.HasPending());
}

/** @brief Two cards wait at the same time; a reply or an end for one card leaves the wait of the other alone. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryWaitsOfTwoCardsEndSeparately
// business: P6.5-T01 真实 PIN 入口的等待期限 / Waits Of Two Cards End Separately（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录，两张卡都为 PIN 锁定；PIN 设备替身只记录命令；调度替身的时钟由测试推进
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 两张卡先后相差 10 s 解锁，各自满 20 s 时得到自己的一次超时；一张卡得到应答后，它迟到的到期事件不结束另一张卡的等待，另一张卡仍按期超时；一张卡在下发期间到期，不影响另一张卡的等待
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::AcceptScheduledProtocolRetry
// coverage_boundary: 虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryWaitsOfTwoCardsEndSeparately)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    const auto second = fixture.simModule_->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(second && fixture.simModule_->ObservePinLocked(*second));
    auto &scheduler = *fixture.simHost_.simScheduler_;
    const auto &host = *fixture.simHost_.simPinHost_;
    fixture.Unlock(61);
    EXPECT_EQ(scheduler.Advance(WAIT_BUDGET_TWENTY_SECONDS_MS / 2), 0u);
    fixture.Unlock(62, 1);
    EXPECT_EQ(scheduler.Advance(WAIT_BUDGET_TWENTY_SECONDS_MS / 2), 1u);
    EXPECT_TRUE(fixture.OnlyTimedOut(61));
    EXPECT_EQ(host.ResultCountFor(62), 0u);
    EXPECT_EQ(scheduler.Advance(WAIT_BUDGET_TWENTY_SECONDS_MS / 2), 1u);
    EXPECT_TRUE(fixture.OnlyTimedOut(62));
    ASSERT_TRUE(fixture.LateReply(0, SimPinReplyStatus::Incorrect));
    ASSERT_TRUE(fixture.LateReply(1, SimPinReplyStatus::Incorrect));

    fixture.Unlock(63);
    fixture.Unlock(64, 1);
    ASSERT_TRUE(fixture.Reply(3, SimPinReplyStatus::Incorrect, 7));
    EXPECT_EQ(host.ResultCountFor(64), 1u);
    EXPECT_FALSE(scheduler.RepeatLast());
    EXPECT_EQ(host.ResultCountFor(63), 0u);
    EXPECT_EQ(scheduler.Advance(WAIT_BUDGET_TWENTY_SECONDS_MS), 1u);
    EXPECT_TRUE(fixture.OnlyTimedOut(63));
    ASSERT_TRUE(fixture.LateReply(2, SimPinReplyStatus::Incorrect));

    // The first card starts to wait after the wait of the second one has ended inside its handoff.
    fixture.simHost_.simPinIo_->simDuringSubmit_ = [&fixture, &scheduler] {
        EXPECT_EQ(scheduler.Advance(WAIT_BUDGET_TWENTY_SECONDS_MS), 1u);
        fixture.Unlock(65);
    };
    fixture.Unlock(66, 1);
    EXPECT_TRUE(fixture.OnlyTimedOut(66));
    EXPECT_EQ(scheduler.Advance(WAIT_BUDGET_TWENTY_SECONDS_MS), 1u);
    EXPECT_TRUE(fixture.OnlyTimedOut(65));
    EXPECT_TRUE(fixture.LateReply(4, SimPinReplyStatus::Incorrect));
    EXPECT_TRUE(fixture.LateReply(5, SimPinReplyStatus::Incorrect));
    EXPECT_EQ(host.Results().size(), 6u);
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

/** @brief A wait that ends while the platform still takes the command yields to a reply from the same time. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryEndDuringTheHandoffWaitsForItsReturn
// business: P6.5-T01 真实 PIN 入口的等待期限 / End During The Handoff Waits For Its Return（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；平台接收命令期间等待到期
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 接收命令期间到期时，返回后交付一次超时；同时已有设备应答时只交付该应答
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::FinishSubmission
// coverage_boundary: 虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryEndDuringTheHandoffWaitsForItsReturn)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    fixture.simHost_.simPinIo_->simDuringSubmit_ = [&fixture] {
        fixture.simHost_.simScheduler_->Advance(WAIT_BUDGET_TWENTY_SECONDS_MS);
        EXPECT_TRUE(fixture.simHost_.simPinHost_->Results().empty());
    };
    fixture.Unlock(58);
    EXPECT_TRUE(fixture.OnlyTimedOut(58));
    ASSERT_TRUE(fixture.LateReply(0, SimPinReplyStatus::Incorrect));

    fixture.simHost_.simPinIo_->simDuringSubmit_ = [&fixture] {
        fixture.simHost_.simScheduler_->Advance(WAIT_BUDGET_TWENTY_SECONDS_MS);
        EXPECT_TRUE(fixture.Reply(1, SimPinReplyStatus::Unlocked, 3));
    };
    fixture.Unlock(59);
    EXPECT_EQ(fixture.simHost_.simPinHost_->ResultCountFor(59), 1u);
    EXPECT_EQ(fixture.simHost_.simPinHost_->Results().back().simUnlockResult_, std::optional<int32_t> {0});
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

/** @brief A reply and the end of the wait race; every caller gets exactly one result and every command is settled. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryReplyAndEndOnTwoThreadsGiveOneResult
// business: P6.5-T01 真实 PIN 入口的等待期限 / Reply And End On Two Threads Give One Result（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；应答与到期来自两个线程
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 200 轮中应答与到期同时发生，每个调用者恰好得到一个结果，命令都能结清，最后 Drained
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::AcceptScheduledProtocolRetry
// coverage_boundary: 虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryReplyAndEndOnTwoThreadsGiveOneResult)
{
    PinEntryWaitTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.Start());
    constexpr uint64_t FIRST_CALLBACK = 1000;
    constexpr size_t ROUNDS = 200;
    for (size_t round = 0; round < ROUNDS; ++round) {
        fixture.Unlock(FIRST_CALLBACK + round);
        ASSERT_EQ(fixture.simHost_.simPinIo_->simCommands_.size(), round + 1);
        const auto reply = fixture.simHost_.simPinIo_->VerifiedReply(round, SimPinReplyStatus::Incorrect);
        std::atomic<bool> start {false};
        std::thread device([&] {
            while (!start.load()) {
                std::this_thread::yield();
            }
            EXPECT_TRUE(fixture.simModule_->AcceptPinIoEvidence(reply));
        });
        start.store(true);
        fixture.simHost_.simScheduler_->Advance(WAIT_BUDGET_TWENTY_SECONDS_MS);
        device.join();
        ASSERT_EQ(fixture.simHost_.simPinHost_->ResultCountFor(FIRST_CALLBACK + round), 1u);
    }
    EXPECT_EQ(fixture.simHost_.simScheduler_->Audit().simPending_, 0u);
    EXPECT_EQ(fixture.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

/** @brief Adapts the real Target PIN and PUK entries to the shared wait scenario (SIM-058 / P6.5-T01, LD-35). */
class TargetPinUnlockWaitTestFixture final : public SimGuard::PinUnlockWaitScenarioDriver {
public:
    /** @brief Creates the module with two locked cards. */
    void Start()
    {
        simFixture_.Start();
        if (!testing::Test::HasFatalFailure()) {
            simSecond_ = simFixture_.simModule_->ObserveCardApplication({{1}, "USIM"}, 1);
            ASSERT_TRUE(simSecond_ && simFixture_.simModule_->ObservePinLocked(*simSecond_));
        }
    }

    /** @brief Moves the clock in steps of 100 milliseconds until both callers have a result, for at most 30 seconds. */
    SimGuard::PinUnlockWaitPairObservation RunUnansweredUnlocks() override
    {
        const auto &host = *simFixture_.simHost_.simPinHost_;
        simFixture_.Unlock(PIN_CALLBACK, 1);
        EXPECT_EQ(simFixture_.simModule_->UnlockPuk(0, u"1234", u"12345678", CALLER, {PUK_CALLBACK}), 0);
        simFixture_.simHost_.simPinHost_->RunNext();
        SimGuard::PinUnlockWaitPairObservation waits;
        for (int64_t elapsed = STEP_MS; elapsed <= LIMIT_MS; elapsed += STEP_MS) {
            simFixture_.simHost_.simScheduler_->Advance(STEP_MS);
            if (waits.simPin_.simElapsedMs_ == 0 && host.ResultCountFor(PIN_CALLBACK) > 0) {
                waits.simPin_ = {HasTimedOut(PIN_CALLBACK), elapsed};
            }
            if (waits.simPuk_.simElapsedMs_ == 0 && host.ResultCountFor(PUK_CALLBACK) > 0) {
                waits.simPuk_ = {HasTimedOut(PUK_CALLBACK), elapsed};
            }
        }
        return waits;
    }

    /** @brief Settles both commands with a late success, then unlocks the card of the PIN command again. */
    SimGuard::PinUnlockLateReplyObservation ReplyLateAndUnlockAgain() override
    {
        EXPECT_TRUE(simFixture_.LateReply(0, SimPinReplyStatus::Unlocked));
        EXPECT_TRUE(simFixture_.LateReply(1, SimPinReplyStatus::Unlocked));
        const bool locked = simFixture_.simModule_->ReadLockState(*simSecond_) == SimCardLockState::Locked;
        simFixture_.Unlock(NEXT_CALLBACK, 1);
        if (simFixture_.simHost_.simPinIo_->simCommands_.size() != 3) {
            return {locked, "refused"};
        }
        EXPECT_TRUE(simFixture_.Reply(2, SimPinReplyStatus::Incorrect, 2));
        const auto results = simFixture_.simHost_.simPinHost_->Results();
        const bool own = results.size() == 3 && results.back().simCallback_ == NEXT_CALLBACK &&
            results.back().simStatus_ == 0 && results.back().simUnlockResult_ == std::optional<int32_t> {-1};
        return {locked, std::string(own ? "incorrect" : "other") + " remain=" +
            std::to_string(results.back().simRemaining_)};
    }

private:
    static constexpr uint64_t PIN_CALLBACK = 71;
    static constexpr uint64_t PUK_CALLBACK = 72;
    static constexpr uint64_t NEXT_CALLBACK = 73;
    static constexpr int64_t STEP_MS = 100;
    static constexpr int64_t LIMIT_MS = 30000;

    /** @return Whether the caller got the timeout error, without an unlock result. */
    bool HasTimedOut(uint64_t callback) const
    {
        const auto &host = *simFixture_.simHost_.simPinHost_;
        const auto results = host.Results();
        return std::any_of(results.begin(), results.end(), [&](const auto &result) {
            return result.simCallback_ == callback && !result.simUnlockResult_ &&
                result.simStatus_ == host.PinError(SimLegacyPinError::WaitExpired);
        });
    }

    PinEntryWaitTestFixture simFixture_;
    std::optional<SimSessionRef> simSecond_;
};

/** @brief Compares the time and the end of the PIN and PUK waits with Legacy through the shared scenario. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinAndPukUnlockWaitTwentySeconds
// business: P6.5-T01 真实 PIN 和 PUK 入口的等待期限与 Legacy 一致（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录，两张卡都为 PIN 锁定；PIN 设备替身只记录命令；调度替身的时钟由测试每次推进 100 ms
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 一张卡的 UnlockPin 和另一张卡的 UnlockPuk 都在 20 s 时得到超时失败；两条命令晚到的成功应答不解锁卡，也不成为下一条命令的结果；下一条命令得到自己的 incorrect、remain=2
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::ExpireWait
// coverage_boundary: 六行全部双端断言，Target 用虚拟时钟；Legacy 侧由 RealSimPrimary.MigrationP65T01PinAndPukUnlockWaitTwentySeconds 按真实时间测得；原生 IPC 与真机 Modem 另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinAndPukUnlockWaitTwentySeconds)
{
    TargetPinUnlockWaitTestFixture driver;
    ASSERT_NO_FATAL_FAILURE(driver.Start());
    SimGuard::ExercisePinUnlockWaitCompatibility(SimGuard::BehaviorSide::Target, driver);
}

/** @brief Adapts the real Target entries and the module stop to the shared stop scenario (SIM-058 / P6.5-T01). */
class TargetPinUnlockStopTestFixture final : public SimGuard::PinUnlockStopScenarioDriver {
public:
    /** @brief Creates the module with two locked cards. */
    void Start()
    {
        simFixture_.Start();
        if (!testing::Test::HasFatalFailure()) {
            const auto second = simFixture_.simModule_->ObserveCardApplication({{1}, "USIM"}, 1);
            ASSERT_TRUE(second && simFixture_.simModule_->ObservePinLocked(*second));
        }
    }

    /** @brief Sends both commands, then requests the stop for the first time. */
    void StopWhileBothWait() override
    {
        simFixture_.Unlock(PIN_CALLBACK, 1);
        EXPECT_EQ(simFixture_.simModule_->UnlockPuk(0, u"1234", u"12345678", CALLER, {PUK_CALLBACK}), 0);
        simFixture_.simHost_.simPinHost_->RunNext();
        EXPECT_FALSE(HasStopFinished());
    }

    /** @brief Answers the PUK command. */
    std::string ReplyToPuk() override
    {
        EXPECT_TRUE(simFixture_.Reply(1, SimPinReplyStatus::Incorrect, 2));
        const auto results = simFixture_.simHost_.simPinHost_->Results();
        const bool own = results.size() == 1 && results.back().simCallback_ == PUK_CALLBACK &&
            results.back().simStatus_ == 0 && results.back().simUnlockResult_ == std::optional<int32_t> {-1};
        return std::string(own ? "incorrect" : "other") + " remain=" +
            std::to_string(results.empty() ? -1 : results.back().simRemaining_);
    }

    /** @brief Requests the stop again. */
    bool HasStopFinished() override
    {
        return simFixture_.simModule_->StopAcceptingAndDrain() == SimModule::DrainResult::Drained;
    }

    /** @brief Calls UnlockPin for slot 0, whose PUK command has ended. */
    std::string UnlockAgain() override
    {
        const bool refused = simFixture_.simModule_->UnlockPin(0, u"1234", CALLER, {NEW_CALLBACK}) != 0;
        if (!refused) {
            simFixture_.simHost_.simPinHost_->RunNext();
        }
        return std::string(refused ? "refused" : "accepted") + " commands=" +
            std::to_string(simFixture_.simHost_.simPinIo_->simCommands_.size() - 2);
    }

    /** @brief Moves the clock in steps of 100 milliseconds and requests the stop after each, for at most 30 seconds. */
    SimGuard::PinUnlockWaitObservation EndPinWait() override
    {
        const auto &host = *simFixture_.simHost_.simPinHost_;
        int64_t elapsed = 0;
        while (elapsed < LIMIT_MS && host.ResultCountFor(PIN_CALLBACK) == 0) {
            elapsed += STEP_MS;
            simFixture_.simHost_.simScheduler_->Advance(STEP_MS);
            EXPECT_FALSE(HasStopFinished());
        }
        return {simFixture_.OnlyTimedOut(PIN_CALLBACK), elapsed};
    }

    /** @return Whether the stop finishes after verified evidence for the unanswered command. */
    bool FinishStop()
    {
        return simFixture_.LateReply(0, SimPinReplyStatus::Unlocked) && HasStopFinished();
    }

private:
    static constexpr uint64_t PIN_CALLBACK = 81;
    static constexpr uint64_t PUK_CALLBACK = 82;
    static constexpr uint64_t NEW_CALLBACK = 83;
    static constexpr int64_t STEP_MS = 100;
    static constexpr int64_t LIMIT_MS = 30000;

    PinEntryWaitTestFixture simFixture_;
};

/** @brief Compares what a stop leaves to the accepted PIN and PUK callers with Legacy through the shared scenario. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.StopWaitsForPinAndPukCallers
// business: P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Waits For Pin And Puk Callers（SIM-058，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；PIN 命令一直没有应答，PUK 命令在停止期间应答；时钟每次推进 100 ms，之后再次请求停止
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
// assertions: 与 Legacy 共用 5 行：PUK 调用者得到自己的应答，停止未完成，新调用被拒且没有设备命令，PIN 调用者在 20 s 时得到超时；另核对命令结清后停止完成
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain | infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::SealGates
// coverage_boundary: 虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, StopWaitsForPinAndPukCallers)
{
    TargetPinUnlockStopTestFixture driver;
    ASSERT_NO_FATAL_FAILURE(driver.Start());
    SimGuard::ExercisePinUnlockStopCompatibility(SimGuard::BehaviorSide::Target, driver);
    EXPECT_TRUE(driver.FinishStop());
}

/** @brief Adapts the real Target PIN entry to the shared wait and receipt scenario (SIM-058 / P6.5-T01). */
class TargetPinEntryWaitReceiptTestFixture final : public SimGuard::RequestWaitReceiptScenarioDriver {
public:
    /** @brief Keeps the module graph uncreated until Start() so assertion failures stay inside the test body. */
    TargetPinEntryWaitReceiptTestFixture() = default;

    /** @brief Creates the real module graph and publishes both locked card sessions. */
    void Start()
    {
        auto creation = CreateCoreSimModule(simPorts_.MakePorts(), PinEntryModuleTestPorts::MakeCatalog(), {});
        ASSERT_TRUE(std::holds_alternative<SimCoreModuleHandle>(creation));
        simModule_ = std::get<SimCoreModuleHandle>(std::move(creation));
        ASSERT_NE(simModule_, nullptr);
        simPrimary_ = simModule_->ObserveCardApplication(simPrimaryApplication_, 1);
        ASSERT_TRUE(simPrimary_.has_value());
        ASSERT_TRUE(simModule_->ObservePinLocked(*simPrimary_));
        const auto secondary = simModule_->ObserveCardApplication(simSecondaryApplication_, 1);
        ASSERT_TRUE(secondary.has_value());
        ASSERT_TRUE(simModule_->ObservePinLocked(*secondary));
        EXPECT_EQ(simModule_->ReadLockState(*simPrimary_), std::optional<SimCardLockState> {SimCardLockState::Locked});
    }

    /** @return True when Start() created the module graph and the primary session. */
    bool Ready() const
    {
        return simModule_ != nullptr && simPrimary_.has_value();
    }

    /** @brief Submits one PIN unlock through the real entry and lets the device take the command. */
    void SubmitUnlockPin(int32_t slot, const char16_t *pin, SimLegacyCallbackRef callback)
    {
        EXPECT_EQ(simModule_->UnlockPin(slot, pin, CALLER, callback), 0);
        simPorts_.simPinHost_->RunNext();
    }

    /** @brief Delivers the device reply for an earlier command through the real evidence entry.
     * @return True when the transport consumed the reply for its own ticket. */
    bool DeliverReply(size_t commandIndex, SimPinReplyStatus status, int32_t remaining)
    {
        return simModule_->AcceptPinIoEvidence(simPorts_.simPinIo_->Reply(commandIndex, status, remaining));
    }

    /** @brief Delivers late evidence for which the platform has verified the state of the card.
     * @return True when the transport settled the original command with it. */
    bool DeliverVerifiedReply(size_t commandIndex, SimPinReplyStatus status)
    {
        return simModule_->AcceptPinIoEvidence(simPorts_.simPinIo_->VerifiedReply(commandIndex, status));
    }

    /** @brief Reads the lock state of the current primary session. */
    std::optional<SimCardLockState> PrimaryLockState() const
    {
        return simModule_->ReadLockState(*simPrimary_);
    }

    /** @brief Delivers a synchronous device reply and checks the original caller receives it once. */
    SimGuard::RequestSyncDeliveryObservation DeliverEarlyOrSyncReply() override
    {
        SubmitUnlockPin(0, u"1111", simFirstCallback_);
        EXPECT_EQ(simPorts_.simPinIo_->simCommands_.size(), 1u);
        if (simPorts_.simPinIo_->simCommands_.size() != 1u) {
            return {false, "", -1};
        }
        EXPECT_TRUE(DeliverReply(0, SimPinReplyStatus::Incorrect, 2));
        const auto results = simPorts_.simPinHost_->Results();
        const bool delivered = results.size() == 1u && results.front().simCallback_ == simFirstCallback_.simToken_ &&
            results.front().simStatus_ == 0;
        int32_t remaining = -1;
        std::string label;
        if (delivered) {
            // The host port transfers the Legacy outcome as a result code (0 unlocked, -1 incorrect) plus the retry
            // count, so the label is derived the same way the Legacy driver derives it from LockStatus.
            const auto outcome = results.front().simUnlockResult_;
            EXPECT_TRUE(outcome.has_value());
            if (outcome.has_value()) {
                label = *outcome == 0 ? "unlocked" : *outcome == -1 ? "incorrect" : "failed";
            }
            remaining = results.front().simRemaining_;
        }
        EXPECT_EQ(simPorts_.simPinHost_->ResultCountFor(simFirstCallback_.simToken_), 1u);
        return {delivered, label, remaining};
    }

    /** @brief Retires the current card session while a command is in flight, then delivers the stale reply. */
    SimGuard::RequestStaleEpochObservation DeliverStaleEpochReply() override
    {
        SubmitUnlockPin(0, u"2222", simSecondCallback_);
        EXPECT_EQ(simPorts_.simPinIo_->simCommands_.size(), 2u);
        if (simPorts_.simPinIo_->simCommands_.size() != 2u || !Ready()) {
            return {false, false};
        }
        EXPECT_TRUE(simModule_->InvalidateVerifiedCard(*simPrimary_));
        simPrimary_ = simModule_->ObserveCardApplication(simPrimaryApplication_, 2);
        EXPECT_TRUE(simPrimary_.has_value());
        EXPECT_TRUE(simPrimary_ && simModule_->ObservePinLocked(*simPrimary_));
        // The reply still carries the retired session's ticket and claims success. The transport consumes the
        // genuine device reply of its own ticket (settles the original command only); the retired session must
        // refuse the unlock, so the original caller receives a failure and the current session stays Locked.
        const bool consumed = DeliverReply(1, SimPinReplyStatus::Unlocked, 3);
        EXPECT_TRUE(consumed);
        const auto settled = simPorts_.simPinHost_->Results();
        const size_t settledCount = simPorts_.simPinHost_->ResultCountFor(simSecondCallback_.simToken_);
        testing::Test::RecordProperty("target_stale_reply_settled_caller", std::to_string(settledCount));
        const auto *own = settledCount == 1 ? &settled.back() : nullptr;
        const bool acceptedAsSuccess = own && own->simCallback_ == simSecondCallback_.simToken_ &&
            own->simUnlockResult_.has_value() && *own->simUnlockResult_ == 0;
        return {!acceptedAsSuccess, PrimaryLockState() == std::optional<SimCardLockState> {SimCardLockState::Locked}};
    }

    /** @brief Leaves one command unanswered and reports whether the caller got one timeout, not before 20 seconds. */
    SimGuard::RequestWaitTimeoutObservation RunWaitTimeout() override
    {
        const size_t commandsBefore = simPorts_.simPinIo_->simCommands_.size();
        SubmitUnlockPin(1, u"3333", simThirdCallback_);
        EXPECT_EQ(simPorts_.simPinIo_->simCommands_.size(), commandsBefore + 1);
        if (simPorts_.simPinIo_->simCommands_.size() != commandsBefore + 1) {
            return {false, false};
        }
        const auto &host = *simPorts_.simPinHost_;
        simPorts_.simScheduler_->Advance(WAIT_BUDGET_TWENTY_SECONDS_MS - 1);
        const bool early = host.ResultCountFor(simThirdCallback_.simToken_) > 0;
        simPorts_.simScheduler_->Advance(1);
        const auto results = host.Results();
        const bool ended = host.ResultCountFor(simThirdCallback_.simToken_) == 1 &&
            results.back().simCallback_ == simThirdCallback_.simToken_ && !results.back().simUnlockResult_ &&
            results.back().simStatus_ == host.PinError(SimLegacyPinError::WaitExpired);
        testing::Test::RecordProperty("target_pin_entry_wait_ended_by_pin_owner", ended ? "true" : "false");
        return {ended, ended && !early};
    }

    /** @brief Replays a settled command's reply twice and checks the unanswered command gets nothing from it. */
    SimGuard::RequestDuplicateAndLateObservation DeliverDuplicateAndLateReplies() override
    {
        const size_t resultsBefore = simPorts_.simPinHost_->Results().size();
        const size_t commandsBefore = simPorts_.simPinIo_->simCommands_.size();
        const size_t thirdBefore = simPorts_.simPinHost_->ResultCountFor(simThirdCallback_.simToken_);
        const bool duplicateAccepted = DeliverReply(0, SimPinReplyStatus::Incorrect, 5);
        EXPECT_FALSE(duplicateAccepted);
        const bool lateAccepted = DeliverReply(0, SimPinReplyStatus::Unlocked, 5);
        EXPECT_FALSE(lateAccepted);
        EXPECT_EQ(simModule_->ReadLockState(*simPrimary_),
            std::optional<SimCardLockState> {SimCardLockState::Locked});
        const bool lateIsolated = !lateAccepted &&
            simPorts_.simPinHost_->ResultCountFor(simThirdCallback_.simToken_) == thirdBefore &&
            simPorts_.simPinHost_->Results().size() == resultsBefore &&
            simPorts_.simPinIo_->simCommands_.size() == commandsBefore;
        return {!duplicateAccepted, lateIsolated};
    }

    /** @brief Settles the timed-out command with late evidence, then Stops and submits again. */
    SimGuard::RequestStopAdmissionObservation StopAndRejectNewAdmission() override
    {
        // The caller of the third command has its timeout, but the command still holds the second card domain. Only
        // evidence with its own ticket and a verified card state settles it, and the caller gets no second result.
        EXPECT_FALSE(DeliverReply(2, SimPinReplyStatus::Unlocked, 3));
        EXPECT_TRUE(DeliverVerifiedReply(2, SimPinReplyStatus::Unlocked));
        EXPECT_EQ(simPorts_.simPinHost_->ResultCountFor(simThirdCallback_.simToken_), 1u);
        const auto drained = simModule_->StopAcceptingAndDrain();
        testing::Test::RecordProperty("target_stop_drain_result", std::to_string(static_cast<int32_t>(drained)));
        const int32_t postStop = simModule_->UnlockPin(1, u"4444", CALLER, simRefusedCallback_);
        EXPECT_NE(postStop, 0);
        return {drained == SimModule::DrainResult::Drained, postStop != 0};
    }

private:
    PinEntryModuleTestPorts simPorts_;
    SimCoreModuleHandle simModule_ {nullptr};
    const SimCardApplicationTarget simPrimaryApplication_ {{0}, "USIM"};
    const SimCardApplicationTarget simSecondaryApplication_ {{1}, "USIM"};
    std::optional<SimSessionRef> simPrimary_;
    const SimLegacyCallbackRef simFirstCallback_ {41};
    const SimLegacyCallbackRef simSecondCallback_ {42};
    const SimLegacyCallbackRef simThirdCallback_ {43};
    const SimLegacyCallbackRef simRefusedCallback_ {44};
};

/** @brief Compares the real Target PIN entry with the Legacy PIN wait and receipt flow through the shared scenario. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP65T01.PinEntryRequestWaitReceiptIsolation
// business: P6.5-T01 真实 PIN 入口的等待、晚回与重复回包隔离（SIM-058.REQUEST-WAIT-RECEIPT-ISOLATION，LD-35）
// preconditions: 真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令、由测试显式投递回执；PIN 宿主替身把入口任务排队后逐步执行
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimCardCommandTransport::Submit → SimResourceBarrier::Acquire → SimCardCommandTransport::AcceptEvidence → SimPinUnlockRuntime::AcceptReply → SimLegacyCompletion::CompletePin → SimLegacyPinHostPort::TransferOriginalPinResult
// test_doubles: RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；RecordingPrimaryHostPort → SimLegacyPrimaryHostPort；FakeBlackBox* 平台端口
// assertions: 同步回包只交付原调用者一次且标签 incorrect、remain=2；会话作废后旧票据回包只结清原命令、原调用者得到失败且当前卡保持 Locked；未答命令满 20 s 时原调用者得到一次超时失败，此前没有结果；重复与晚回包被拒且不唤醒在途命令；Stop 排空后新命令被拒
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin | card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::AcceptReply | card/runtime/card_command_transport.cpp#SimCardCommandTransport::AcceptEvidence
// coverage_boundary: 十行全部双端断言，Target 用虚拟时钟观察期限；Legacy 侧对照由 RealSimPrimary.RequestWaitAndReceiptIsolation 承担
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP65T01, PinEntryRequestWaitReceiptIsolation)
{
    TargetPinEntryWaitReceiptTestFixture driver;
    driver.Start();
    ASSERT_TRUE(driver.Ready());
    SimGuard::ExerciseRequestWaitReceiptCompatibility(SimGuard::BehaviorSide::Target, driver);
    RecordProperty("target_pin_entry_request_wait_receipt_isolation", "PASS");
}

} // namespace OHOS::Telephony::MultiSim::Test
