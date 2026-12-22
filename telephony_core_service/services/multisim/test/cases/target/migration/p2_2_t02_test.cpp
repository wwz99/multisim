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
 * Target characterization and migration tests for P2.2-T02 (termination,
 * isolation, duplicate/late reply handling, unregistered lease closure
 * [D2D-07], Stop separation of Owner/Device Drain, and refusal to reuse before
 * real device end). Exercises SimResourceBarrier, SimResourceRadioRuntime, and
 * SimActivationCapacityAdmission with controlled platform and owner dispatch
 * doubles.
 */
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../shared/radio_protocol_timeout_isolation_compatibility_scenario.h"
#include "device/resource/activation_capacity_admission.h"
#include "device/resource/resource_barrier.h"
#include "device/resource/resource_radio_runtime.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch DEFAULT_RUNTIME_EPOCH {14, 1};
constexpr SimRuntimeEpoch FOREIGN_RUNTIME_EPOCH {13, 1};
constexpr int32_t LEGACY_ERR_PROTOCOL_FAILED = -1;
constexpr int32_t LEGACY_ERR_UPDATE_ACK = -7;

const SimRadioSendQualification ALLOW_RADIO_QUALIFICATION = [](const SimRadioPermissionRegistration &permit) {
    return permit([] { return true; });
};

/**
 * @brief Builds a correlated request step for Device resource termination and isolation tests.
 * @param[in] requestValue Non-zero request identifier within the owner namespace.
 * @param[in] stepIndex Sequential step index inside the request.
 * @param[in] owner Business owner namespace for the request.
 * @param[in] epoch Runtime generation bound to the barrier and runtime under test.
 * @return A populated SimStepRef carrying attempt zero.
 */
SimStepRef MakeStep(uint64_t requestValue, uint32_t stepIndex,
    SimRequestOwner owner = SimRequestOwner::Assignment, SimRuntimeEpoch epoch = DEFAULT_RUNTIME_EPOCH)
{
    return {{requestValue, epoch, owner}, stepIndex, 0};
}

/**
 * @brief Registers a physical resource domain and optionally transitions it to Available.
 * @param[in,out] barrier Device barrier owning the physical domain state machine.
 * @param[in] key Non-empty verified physical-domain key.
 * @param[in] epoch Runtime generation for initial recovery evidence.
 * @param[in] makeAvailable True to supply valid initial recovery evidence immediately.
 */
void RegisterDomain(SimResourceBarrier &barrier, const SimResourceKey &key,
    SimRuntimeEpoch epoch = DEFAULT_RUNTIME_EPOCH, bool makeAvailable = true)
{
    ASSERT_TRUE(barrier.RegisterForInitialCheck(key));
    if (makeAvailable) {
        ASSERT_TRUE(barrier.AcceptInitialRecoveryEvidence(key, {epoch, true, true}));
    }
}

/**
 * @brief Records radio step, late evidence, and whole-round recovery deliveries for assertions.
 */
class RecordingRadioResultSink final : public SimRadioResultSink {
public:
    /**
     * @brief Records one normal radio step delivery from SimResourceRadioRuntime.
     * @param[in] result Correlated step result delivered by the runtime.
     */
    void AcceptRadioStep(const SimRadioSwitchResult &result) override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simNormalResults_.push_back(result);
    }

    /**
     * @brief Records one late reconciliation delivery for a quarantined command.
     * @param[in] result Late radio result delivered after quarantine.
     */
    void AcceptLateRadioEvidence(const SimRadioSwitchResult &result) override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simLateResults_.push_back(result);
    }

    /**
     * @brief Records one whole-round recovery delivery for a three-phase session.
     * @param[in] recovery Verified round-recovery payload forwarded by the runtime.
     */
    void ForwardRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &recovery) override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simRoundRecoveries_.push_back(recovery);
    }

    /** @return Thread-safe count of normal radio step deliveries. */
    size_t NormalCount() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simNormalResults_.size();
    }

    /** @return Thread-safe count of late evidence deliveries. */
    size_t LateCount() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simLateResults_.size();
    }

    /** @return Thread-safe count of whole-round recovery deliveries. */
    size_t RoundRecoveryCount() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simRoundRecoveries_.size();
    }

    /** Protects all recorded delivery vectors across concurrent callbacks. */
    mutable std::mutex simMutex_;
    /** Normal step results in delivery order. */
    std::vector<SimRadioSwitchResult> simNormalResults_;
    /** Late quarantined results in delivery order. */
    std::vector<SimRadioSwitchResult> simLateResults_;
    /** Whole-round recovery payloads in delivery order. */
    std::vector<SimRadioProtocolRoundRecovery> simRoundRecoveries_;
};

/**
 * @brief Executes posted owner callbacks inline or under controllable queue/quiescence modes.
 */
class FakeControllableRadioOwnerDispatchPort final : public SimRadioOwnerDispatchPort {
public:
    /**
     * @brief Posts one owner callback according to the configured delivery mode.
     * @param[in] task Owner callback closure capturing strong receipt ownership.
     * @return Configured task post disposition.
     */
    SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
    {
        std::function<void()> inlineTask;
        SimRadioOwnerTaskDisposition disposition = SimRadioOwnerTaskDisposition::Queued;
        {
            std::lock_guard<std::mutex> guard(simMutex_);
            ++simPostCount_;
            if (simReturnUnknownOnce_) {
                simReturnUnknownOnce_ = false;
                return {SimRadioOwnerTaskDisposition::QueueStateUnknown};
            }
            if (simRejectPostOnce_) {
                simRejectPostOnce_ = false;
                return {SimRadioOwnerTaskDisposition::ConfirmedNotQueued};
            }
            if (simHoldTasks_) {
                simQueuedTasks_.push_back(std::move(task));
                return {SimRadioOwnerTaskDisposition::Queued};
            }
            inlineTask = std::move(task);
        }
        if (inlineTask) {
            inlineTask();
        }
        return {disposition};
    }

    /**
     * @brief Reports owner callback quiescence or unavailability for close-gate verification.
     * @return Configured optional quiescence state, or empty when audit is unavailable.
     */
    std::optional<bool> RadioOwnerCallbacksDrained() const override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        if (simAuditUnavailable_) {
            return std::nullopt;
        }
        if (simForceNotDrained_) {
            return false;
        }
        return simQueuedTasks_.empty();
    }

    /**
     * @brief Executes all currently held tasks outside the mutex in FIFO order.
     * @return Number of queued tasks executed.
     */
    size_t RunQueuedTasks()
    {
        std::vector<std::function<void()>> batch;
        {
            std::lock_guard<std::mutex> guard(simMutex_);
            batch.swap(simQueuedTasks_);
        }
        for (auto &task : batch) {
            if (task) {
                task();
            }
        }
        return batch.size();
    }

    /** @return Thread-safe count of PostRadioOwnerTask invocations. */
    size_t PostCount() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simPostCount_;
    }

    /** Protects dispatch mode flags and held tasks. */
    mutable std::mutex simMutex_;
    /** True to queue tasks without immediate execution. */
    bool simHoldTasks_ {false};
    /** True to return QueueStateUnknown on the next post without executing the task. */
    bool simReturnUnknownOnce_ {false};
    /** True to return ConfirmedNotQueued on the next post. */
    bool simRejectPostOnce_ {false};
    /** True to make RadioOwnerCallbacksDrained() return std::nullopt. */
    bool simAuditUnavailable_ {false};
    /** True to make RadioOwnerCallbacksDrained() return false even with an empty queue. */
    bool simForceNotDrained_ {false};
    /** Held owner tasks awaiting explicit execution. */
    std::vector<std::function<void()>> simQueuedTasks_;
    /** Monotonic count of PostRadioOwnerTask calls. */
    size_t simPostCount_ {0u};
};

/**
 * @brief Controllable radio platform double supporting hooks, custom dispositions, and audit logs.
 */
class FakeTerminationRadioPlatformPort final : public SimRadioPlatformPort {
public:
    /** @brief Captures one accepted submission token and its original request snapshot. */
    struct SubmissionRecord {
        /** Opaque runtime-local transport token passed to SubmitPrimaryRadio. */
        uint64_t simToken_;
        /** Correlated request snapshot submitted to the platform boundary. */
        SimRadioSwitchRequest simRequest_;
    };

    /**
     * @brief Returns a basic observation for the queried slot route.
     * @param[in] slot Logical slot route passed by the caller.
     * @return Default observation with simSlot_ set to slot.
     */
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    {
        return {slot, 0, false, false, 1, true, std::nullopt};
    }

    /**
     * @brief Evaluates the one-use send permit, invokes any test hook, and records accepted handoffs.
     * @param[in] request Correlated radio command to submit.
     * @param[in] transportToken Opaque token generated by SimResourceRadioRuntime.
     * @param[in] permit Synchronous admission permit evaluated immediately before handoff.
     * @return Configured or hook-determined submission disposition and optional serial.
     */
    SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &request, uint64_t transportToken,
        const SimRadioSendPermit &permit) override
    {
        std::function<std::optional<SimRadioSubmitResult>(
            const SimRadioSwitchRequest &, uint64_t, const SimRadioSendPermit &)> hook;
        SimRadioSubmitDisposition forcedDisposition = SimRadioSubmitDisposition::HandoffAccepted;
        {
            std::lock_guard<std::mutex> guard(simMutex_);
            hook = simOnSubmit_;
            forcedDisposition = simNextDisposition_;
        }
        if (hook) {
            const auto custom = hook(request, transportToken, permit);
            if (custom.has_value()) {
                if (custom->simDisposition_ != SimRadioSubmitDisposition::ConfirmedNotSent) {
                    std::lock_guard<std::mutex> guard(simMutex_);
                    simSubmissions_.push_back({transportToken, request});
                }
                return *custom;
            }
        }
        if (!permit()) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        if (forcedDisposition == SimRadioSubmitDisposition::ConfirmedNotSent) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        {
            std::lock_guard<std::mutex> guard(simMutex_);
            simSubmissions_.push_back({transportToken, request});
        }
        const std::optional<int32_t> serial = forcedDisposition == SimRadioSubmitDisposition::HandoffAccepted ?
            std::make_optional(static_cast<int32_t>(transportToken)) : std::nullopt;
        return {forcedDisposition, serial};
    }

    /**
     * @brief Records legacy sense-switch termination forwarding.
     * @param[in] owner Original request step ending the switch.
     * @param[in] domain Radio domain forwarded by the runtime.
     */
    void EndLegacySenseSwitch(const SimStepRef &owner, const SimRadioDomainId &domain) override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simEndedSwitches_.emplace_back(owner, domain);
    }

    /** @return Thread-safe count of recorded non-cancelled submissions. */
    size_t SubmissionCount() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simSubmissions_.size();
    }

    /**
     * @brief Reads one recorded submission by index.
     * @param[in] index Zero-based submission index less than SubmissionCount().
     * @return Copy of the recorded submission.
     */
    SubmissionRecord SubmissionAt(size_t index) const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simSubmissions_[index];
    }

    /** @return Thread-safe count of EndLegacySenseSwitch calls. */
    size_t EndedSwitchCount() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simEndedSwitches_.size();
    }

    /** Protects hooks, disposition configuration, and recorded logs. */
    mutable std::mutex simMutex_;
    /** Optional submit hook returning a custom result or std::nullopt to continue default handling. */
    std::function<std::optional<SimRadioSubmitResult>(
        const SimRadioSwitchRequest &, uint64_t, const SimRadioSendPermit &)> simOnSubmit_;
    /** Default disposition returned after permit() succeeds. */
    SimRadioSubmitDisposition simNextDisposition_ {SimRadioSubmitDisposition::HandoffAccepted};
    /** Ordered log of accepted or unknown submissions. */
    std::vector<SubmissionRecord> simSubmissions_;
    /** Ordered log of EndLegacySenseSwitch notifications. */
    std::vector<std::pair<SimStepRef, SimRadioDomainId>> simEndedSwitches_;
};

/**
 * @brief Builds an ordinary single-command Primary radio switch request.
 * @param[in] step Original step identity.
 * @param[in] target Target slot route.
 * @param[in] domain Radio domain tag carried on the request.
 * @return Populated single-command SimRadioSwitchRequest.
 */
SimRadioSwitchRequest MakeOrdinaryRequest(SimStepRef step, SimSlotId target = {0},
    const std::string &domain = "ordinary-domain")
{
    return {step, target, {domain}, SimPrimarySwitchMode::WithoutModemRestart, std::nullopt, 1u, 0u, 1u};
}

/**
 * @brief Builds a three-phase protocol switch request for one native member in a round.
 * @param[in] step Original step identity (step index advances per phase).
 * @param[in] session Protocol session identifier bound to this round.
 * @param[in] phase Protocol phase constant (CHECK, UPDATE, or COMPLETE).
 * @param[in] member Target protocol member for this submission.
 * @param[in] roundMembers Complete member set participating in the round.
 * @param[in] domain Radio domain tag carried on the request.
 * @return Populated three-phase SimRadioSwitchRequest.
 */
SimRadioSwitchRequest MakeThreePhaseRequest(SimStepRef step, uint32_t session, uint32_t phase,
    const SimRadioProtocolMember &member, const std::vector<SimRadioProtocolMember> &roundMembers,
    const std::string &domain = "protocol-domain")
{
    return {step, member.simRoute_, {domain}, SimPrimarySwitchMode::ThreePhaseProtocol, std::nullopt, session, phase,
        static_cast<uint32_t>(roundMembers.size()), member, std::nullopt, roundMembers};
}

/**
 * @brief Builds a device result matching one recorded platform submission.
 * @param[in] record Recorded platform submission containing token and original request.
 * @param[in] effect Business effect established by the device.
 * @param[in] commandEnded True when the device command can no longer continue.
 * @param[in] resourceReusable True when real hardware termination established reuse.
 * @param[in] currentStateVerified True when post-command state was observed.
 * @param[in] legacyResult Legacy error code carried on the reply (zero for success).
 * @param[in] notifyOverride Optional override for simNotify_ (defaults to true only for UPDATE).
 * @param[in] serialOverride Optional transport serial overriding the submission token serial.
 * @return Populated SimRadioDeviceResult ready for SimResourceRadioRuntime::AcceptDeviceResult.
 */
SimRadioDeviceResult MakeDeviceResult(const FakeTerminationRadioPlatformPort::SubmissionRecord &record,
    SimEffectKnowledge effect, bool commandEnded = true, bool resourceReusable = true,
    bool currentStateVerified = true, int32_t legacyResult = 0, std::optional<bool> notifyOverride = std::nullopt,
    std::optional<int32_t> serialOverride = std::nullopt)
{
    const auto &req = record.simRequest_;
    const bool isNotify = notifyOverride.value_or(
        req.UsesThreePhaseProtocol() && req.simPhase_ == PROTOCOL_PHASE_UPDATE);
    const int32_t serial = serialOverride.value_or(static_cast<int32_t>(record.simToken_));
    return {record.simToken_,
        {req.simStep_, req.simTarget_, req.simExpectedBinding_, req.simProtocolSession_, req.simPhase_, isNotify,
            effect, legacyResult},
        commandEnded, resourceReusable, currentStateVerified, serial};
}

/**
 * @brief Submits all members of one protocol phase and verifies HandoffAccepted for each.
 * @param[in,out] runtime Target radio runtime under test.
 * @param[in] step Original step identity for this phase.
 * @param[in] session Protocol session identifier.
 * @param[in] phase Protocol phase (CHECK, UPDATE, or COMPLETE).
 * @param[in] members Complete native protocol member set for the round.
 */
void SubmitThreePhaseStage(SimResourceRadioRuntime &runtime, SimStepRef step, uint32_t session, uint32_t phase,
    const std::vector<SimRadioProtocolMember> &members)
{
    for (const auto &member : members) {
        const auto request = MakeThreePhaseRequest(step, session, phase, member, members);
        EXPECT_EQ(runtime.SwitchPrimaryRadio(request, ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
    }
}

/**
 * @brief Delivers confirmed-applied results for a slice of recorded platform submissions.
 * @param[in,out] runtime Target radio runtime accepting device results.
 * @param[in] platform Platform double holding the recorded submissions.
 * @param[in] beginIndex First submission index of the completed stage.
 * @param[in] count Number of member submissions to complete.
 * @return True when every requested index existed and was accepted by the runtime.
 */
bool CompleteSubmissions(SimResourceRadioRuntime &runtime, const FakeTerminationRadioPlatformPort &platform,
    size_t beginIndex, size_t count)
{
    bool allAccepted = true;
    for (size_t offset = 0; offset < count; ++offset) {
        if (beginIndex + offset >= platform.SubmissionCount()) {
            allAccepted = false;
            continue;
        }
        const auto record = platform.SubmissionAt(beginIndex + offset);
        const bool accepted = runtime.AcceptDeviceResult(
            MakeDeviceResult(record, SimEffectKnowledge::ConfirmedApplied));
        EXPECT_TRUE(accepted);
        allAccepted = allAccepted && accepted;
    }
    return allAccepted;
}

/**
 * @brief Assembles a barrier, controllable platform double, sink/dispatcher, and runtime for one test scope.
 */
class ResourceTerminationTestFixture {
public:
    /**
     * @brief Creates a runtime bound to the supplied physical domains and opens them to Available.
     * @param[in] domains Complete physical resource set required by Primary commands on this runtime.
     */
    explicit ResourceTerminationTestFixture(std::vector<SimResourceKey> domains)
        : simBarrier_(DEFAULT_RUNTIME_EPOCH),
          simDomains_(std::move(domains)),
          simSink_(std::make_shared<RecordingRadioResultSink>()),
          simDispatch_(std::make_shared<FakeControllableRadioOwnerDispatchPort>()),
          simRuntime_(simBarrier_, simPlatform_, simDomains_, SimResourceRadioRuntime::Mode::Execute)
    {
        for (const auto &domain : simDomains_) {
            RegisterDomain(simBarrier_, domain);
        }
        simRuntime_.BindResultSink(simSink_);
        simRuntime_.BindOwnerDispatch(simDispatch_);
    }

    /** Device barrier owning physical domain leases for this fixture. */
    SimResourceBarrier simBarrier_;
    /** Physical domain keys owned by simRuntime_. */
    std::vector<SimResourceKey> simDomains_;
    /** Platform double isolating RIL/HDI handoffs. */
    FakeTerminationRadioPlatformPort simPlatform_;
    /** Recording sink capturing owner deliveries. */
    std::shared_ptr<RecordingRadioResultSink> simSink_;
    /** Controllable owner dispatcher supporting inline, held, unknown, and unavailable audit modes. */
    std::shared_ptr<FakeControllableRadioOwnerDispatchPort> simDispatch_;
    /** Target radio runtime under test. */
    SimResourceRadioRuntime simRuntime_;
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T02.PreservesCharacterizedBehavior
// business: P2.2-T02 双槽三阶段协议超时隔离、错会话与迟到/重复回包拒收及真实恢复后重入（与 Legacy 共享 BehaviorTrace）
// preconditions: 双槽两协议成员共享已验证物理域，平台与 Owner 派发端口受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::EndLegacySenseSwitch → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::RecoverProtocolRound → SimResourceRadioRuntime::AcknowledgeCompletedProtocolRound
// test_doubles: FakeTerminationRadioPlatformPort → SimRadioPlatformPort；FakeControllableRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 与 Legacy 共享 13 行 BehaviorTrace，核对错会话和晚回隔离、超时无多余发令、Target 隔离前后实际收据中的冻结成员一致、恢复后重入与最终排空
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::EndLegacySenseSwitch | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::RecoverProtocolRound
// coverage_boundary: Target 的映射观测来自生产 Device 收据中的冻结成员与能力；真实 Modem 映射回读、RIL/HDI 和硬件结束凭据归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T02, PreservesCharacterizedBehavior)
{
    const SimResourceKey dualDomain {"dual-slot-timeout-domain"};
    ResourceTerminationTestFixture fixture({dualDomain});
    const std::vector<SimRadioProtocolMember> dualMembers {
        {0u, {0}, 1u, SimRadioProtocolCapability {0, 0x11}},
        {1u, {1}, 1u, SimRadioProtocolCapability {1, 0x22}},
    };

    /**
     * @brief Adapts Target SimResourceRadioRuntime and SimResourceBarrier to the timeout isolation scenario.
     */
    class DualSlotTimeoutIsolationTestFixture final : public SimGuard::RadioProtocolTimeoutIsolationScenarioDriver {
    public:
        /**
         * @brief Borrows the Target runtime fixture, shared domain key, and dual-slot protocol members.
         * @param[in,out] fixture Active Target resource/runtime fixture outliving this driver.
         * @param[in] domain Shared physical domain key owned by fixture.
         * @param[in] members Two-slot native protocol member descriptors.
         */
        DualSlotTimeoutIsolationTestFixture(ResourceTerminationTestFixture &fixture, const SimResourceKey &domain,
            const std::vector<SimRadioProtocolMember> &members)
            : simFixture_(fixture), simDomain_(domain), simMembers_(members)
        {}

        /** @brief Starts Round 1 CHECK on both members and observes InFlight state. */
        SimGuard::RadioProtocolTimeoutStageObservation StartFirstRoundCheck() override
        {
            SubmitThreePhaseStage(simFixture_.simRuntime_, simRoundOneCheck_, simFirstSession_, PROTOCOL_PHASE_CHECK,
                simMembers_);
            return {simFixture_.simPlatform_.SubmissionCount(),
                simFixture_.simBarrier_.ReadState(simDomain_) == SimResourceState::InFlight};
        }

        /** @brief Sends an unrelated EndLegacySenseSwitch and wrong-session check to verify Round 1 is untouched. */
        SimGuard::RadioProtocolTimeoutStageObservation DeliverStaleSessionTimeout() override
        {
            simFixture_.simRuntime_.EndLegacySenseSwitch(MakeStep(999, 1), {"protocol-domain"});
            return {simFixture_.simPlatform_.SubmissionCount(),
                simFixture_.simBarrier_.ReadState(simDomain_) == SimResourceState::InFlight};
        }

        /** @brief Delivers wrong-session CHECK replies for both slots and confirms rejection without advancing. */
        SimGuard::RadioProtocolTimeoutStageObservation DeliverStaleCheckRepliesWhileActive() override
        {
            const size_t beforeRejects = simFixture_.simRuntime_.RejectedStaleResults();
            for (size_t idx = 0; idx < 2u && idx < simFixture_.simPlatform_.SubmissionCount(); ++idx) {
                auto wrongSession = MakeDeviceResult(simFixture_.simPlatform_.SubmissionAt(idx),
                    SimEffectKnowledge::ConfirmedApplied);
                wrongSession.simResult_.simProtocolSession_ = simFirstSession_ + 99u;
                EXPECT_FALSE(simFixture_.simRuntime_.AcceptDeviceResult(wrongSession));
            }
            EXPECT_EQ(simFixture_.simRuntime_.RejectedStaleResults(), beforeRejects + 2u);
            return {simFixture_.simPlatform_.SubmissionCount(),
                simFixture_.simBarrier_.ReadState(simDomain_) == SimResourceState::InFlight};
        }

        /** @brief Triggers timeout via EndLegacySenseSwitch and verifies Quarantine with zero extra commands. */
        SimGuard::RadioProtocolTimeoutOutcomeObservation TriggerFirstRoundTimeout() override
        {
            const auto beforeTimeout = simFixture_.simRuntime_.ReadCloseReceipt();
            simFixture_.simRuntime_.EndLegacySenseSwitch(simRoundOneCheck_, {"protocol-domain"});
            const bool quarantined = simFixture_.simBarrier_.ReadState(simDomain_) == SimResourceState::Quarantined;
            const auto afterTimeout = simFixture_.simRuntime_.ReadCloseReceipt();
            EXPECT_TRUE(quarantined);
            EXPECT_EQ(simFixture_.simSink_->NormalCount(), 0u);

            // Observe the original runtime receipt on both sides of the timeout, including each member's
            // route and modem capability. Physical modem readback belongs to the platform.
            const bool retainedOriginalMembers =
                beforeTimeout.simDevice_.size() == 1u && afterTimeout.simDevice_.size() == 1u &&
                beforeTimeout.simDevice_.front().simProtocolSession_ == simFirstSession_ &&
                afterTimeout.simDevice_.front().simProtocolSession_ == simFirstSession_ &&
                beforeTimeout.simDevice_.front().simMembers_ == simMembers_ &&
                afterTimeout.simDevice_.front().simMembers_ == beforeTimeout.simDevice_.front().simMembers_;
            EXPECT_TRUE(retainedOriginalMembers);
            return {quarantined, simFixture_.simPlatform_.SubmissionCount(), retainedOriginalMembers};
        }

        /** @brief Refuses premature reuse and rejects unverified/duplicate/NOTIFY late replies from Round 1. */
        SimGuard::RadioProtocolLateReplyObservation DeliverLateRepliesAfterTimeout() override
        {
            // Premature reuse while quarantined must be refused with zero platform handoffs.
            const auto premature = simFixture_.simRuntime_.SwitchPrimaryRadio(
                MakeThreePhaseRequest(MakeStep(2, 1), simSecondSession_, PROTOCOL_PHASE_CHECK, simMembers_[0],
                    simMembers_),
                ALLOW_RADIO_QUALIFICATION);
            EXPECT_EQ(premature, SimRadioSubmitDisposition::ConfirmedNotSent);

            bool allRejected = premature == SimRadioSubmitDisposition::ConfirmedNotSent;
            // Deliver late Round 1 CHECK replies lacking real reuse/state-verification proof.
            for (size_t idx = 0; idx < 2u && idx < simFixture_.simPlatform_.SubmissionCount(); ++idx) {
                const auto unverifiedLate = MakeDeviceResult(simFixture_.simPlatform_.SubmissionAt(idx),
                    SimEffectKnowledge::ConfirmedNotApplied, true, false, false);
                allRejected = allRejected && !simFixture_.simRuntime_.AcceptDeviceResult(unverifiedLate);
            }
            // Deliver duplicate late CHECK and an unexpected NOTIFY on a CHECK token.
            if (simFixture_.simPlatform_.SubmissionCount() > 0u) {
                const auto duplicateLate = MakeDeviceResult(simFixture_.simPlatform_.SubmissionAt(0),
                    SimEffectKnowledge::ConfirmedNotApplied, true, false, false);
                allRejected = allRejected && !simFixture_.simRuntime_.AcceptDeviceResult(duplicateLate);

                const auto lateNotify = MakeDeviceResult(simFixture_.simPlatform_.SubmissionAt(0),
                    SimEffectKnowledge::ConfirmedApplied, true, true, true, 0, true);
                allRejected = allRejected && !simFixture_.simRuntime_.AcceptDeviceResult(lateNotify);
            }
            const bool stillQuarantined =
                simFixture_.simBarrier_.ReadState(simDomain_) == SimResourceState::Quarantined;
            EXPECT_TRUE(stillQuarantined);
            return {allRejected && stillQuarantined && simFixture_.simSink_->NormalCount() == 0u,
                simFixture_.simPlatform_.SubmissionCount()};
        }

        /** @brief Recovers Round 1 via RecoverProtocolRound, resists a late Round 1 reply, and completes Round 2. */
        SimGuard::RadioProtocolPostIsolationReentryObservation RunSecondRoundAfterIsolation() override
        {
            const bool recovered = simFixture_.simRuntime_.RecoverProtocolRound(
                {simRoundOneCheck_, simFirstSession_, simMembers_, SimEffectKnowledge::ConfirmedNotApplied,
                    true, true, true});
            EXPECT_TRUE(recovered);
            EXPECT_EQ(simFixture_.simBarrier_.ReadState(simDomain_), SimResourceState::Available);
            EXPECT_EQ(simFixture_.simSink_->RoundRecoveryCount(), 1u);

            const size_t checkStart = simFixture_.simPlatform_.SubmissionCount();
            SubmitThreePhaseStage(simFixture_.simRuntime_, MakeStep(3, 1), simSecondSession_, PROTOCOL_PHASE_CHECK,
                simMembers_);
            // Inject a retired Round 1 CHECK reply while Round 2 CHECK is pending.
            if (simFixture_.simPlatform_.SubmissionCount() > 0u) {
                const auto retiredRoundOne = MakeDeviceResult(simFixture_.simPlatform_.SubmissionAt(0),
                    SimEffectKnowledge::ConfirmedApplied);
                EXPECT_FALSE(simFixture_.simRuntime_.AcceptDeviceResult(retiredRoundOne));
            }
            const bool okCheck = CompleteSubmissions(simFixture_.simRuntime_, simFixture_.simPlatform_, checkStart, 2u);

            const size_t updateStart = simFixture_.simPlatform_.SubmissionCount();
            SubmitThreePhaseStage(simFixture_.simRuntime_, MakeStep(3, 2), simSecondSession_, PROTOCOL_PHASE_UPDATE,
                simMembers_);
            const bool okUpdate = CompleteSubmissions(
                simFixture_.simRuntime_, simFixture_.simPlatform_, updateStart, 2u);

            const size_t completeStart = simFixture_.simPlatform_.SubmissionCount();
            SubmitThreePhaseStage(simFixture_.simRuntime_, MakeStep(3, 3), simSecondSession_, PROTOCOL_PHASE_COMPLETE,
                simMembers_);
            const bool okComplete = CompleteSubmissions(
                simFixture_.simRuntime_, simFixture_.simPlatform_, completeStart, 2u);

            const bool completedReceipt = simFixture_.simRuntime_.HasCompletedProtocolReceipts();
            EXPECT_TRUE(completedReceipt);
            simFixture_.simRuntime_.AcknowledgeCompletedProtocolRound(MakeStep(3, 1), simSecondSession_);
            EXPECT_FALSE(simFixture_.simRuntime_.HasCompletedProtocolReceipts());
            const bool drained = simFixture_.simRuntime_.DeviceResourcesDrained();
            EXPECT_TRUE(drained);
            return {recovered && okCheck && okUpdate && okComplete && completedReceipt && drained,
                simSecondSession_ > simFirstSession_, simFixture_.simPlatform_.SubmissionCount()};
        }

    private:
        ResourceTerminationTestFixture &simFixture_;
        const SimResourceKey &simDomain_;
        const std::vector<SimRadioProtocolMember> &simMembers_;
        const SimStepRef simRoundOneCheck_ {MakeStep(1, 1)};
        const uint32_t simFirstSession_ {1u};
        const uint32_t simSecondSession_ {3u};
    };

    DualSlotTimeoutIsolationTestFixture driver(fixture, dualDomain, dualMembers);
    SimGuard::ExerciseRadioProtocolTimeoutIsolationCompatibility(SimGuard::BehaviorSide::Target, driver);

    EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
    EXPECT_EQ(fixture.simSink_->NormalCount(), 6u);
    EXPECT_EQ(fixture.simSink_->RoundRecoveryCount(), 1u);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T02.UnregisteredLeaseRepliesAndUnsentHandoffCloseCleanly
// business: P2.2-T02 关闭 SIM-029 阻塞项 D2D-07（未登记租约的设备回包拒收、未发令租约回收与 Stop 结清）
// preconditions: 注册物理域并构造未登记 token、未发令失败（qualify/PermitSend/ConfirmedNotSent/多成员交错）与仅在 Barrier 持有的外部租约
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::AcceptDeviceResult
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::CancelConfirmedNotSent → SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate
// test_doubles: FakeTerminationRadioPlatformPort → SimRadioPlatformPort；FakeControllableRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 未登记/已取消/外部仅在 Barrier 持有的租约回包均拒收且零污染；各类未发令失败无 InFlight 遗留；半发令半未发令隔离至整轮恢复；Stop 在真正结清后返回 true
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SettleHandoff
// coverage_boundary: 受控 Host 进程内 Barrier 与 Runtime 租约收口验证；真实 RIL/HDI 共享资源归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T02, UnregisteredLeaseRepliesAndUnsentHandoffCloseCleanly)
{
    const SimResourceKey sharedDomain {"d2d07-shared-domain"};
    const std::vector<SimRadioProtocolMember> dualMembers {
        {0u, {0}, 1u, SimRadioProtocolCapability {0, 0x11}},
        {1u, {1}, 1u, SimRadioProtocolCapability {1, 0x22}},
    };

    // 1. Replies for completely unknown tokens when no lease is registered are rejected without side effects.
    {
        ResourceTerminationTestFixture fixture({sharedDomain});
        const SimRadioSwitchRequest ghostReq = MakeOrdinaryRequest(MakeStep(10, 1));
        for (const uint64_t ghostToken : {uint64_t {0}, uint64_t {1}, uint64_t {999}}) {
            const SimRadioDeviceResult unregistered {ghostToken,
                {ghostReq.simStep_, ghostReq.simTarget_, ghostReq.simExpectedBinding_, ghostReq.simProtocolSession_,
                    ghostReq.simPhase_, false, SimEffectKnowledge::ConfirmedApplied, 0},
                true, true, true, static_cast<int32_t>(ghostToken)};
            EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(unregistered));
        }
        EXPECT_EQ(fixture.simRuntime_.RejectedStaleResults(), 3u);
        EXPECT_EQ(fixture.simSink_->NormalCount(), 0u);
        EXPECT_EQ(fixture.simSink_->LateCount(), 0u);
        EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::Available);
        EXPECT_TRUE(fixture.simRuntime_.DeviceResourcesDrained());
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
    }

    // 2. Acquire-then-unsent failures (qualify denied, stillAccepting denied, platform ConfirmedNotSent, and
    //    concurrent two-member double ConfirmedNotSent) cancel the InFlight lease cleanly and reject later replies.
    {
        ResourceTerminationTestFixture fixture({sharedDomain});
        std::vector<uint64_t> cancelledTokens;
        fixture.simPlatform_.simOnSubmit_ = [&](const SimRadioSwitchRequest &, uint64_t token,
            const SimRadioSendPermit &permit) -> std::optional<SimRadioSubmitResult> {
            cancelledTokens.push_back(token);
            if (!permit()) {
                return SimRadioSubmitResult {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
            }
            return SimRadioSubmitResult {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        };

        // (a) qualify denies before calling permit.
        const SimRadioSendQualification denyQualify = [](const SimRadioPermissionRegistration &) { return false; };
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(MakeOrdinaryRequest(MakeStep(20, 1)), denyQualify),
            SimRadioSubmitDisposition::ConfirmedNotSent);
        EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::Available);

        // (b) permit's stillAccepting callback denies.
        const SimRadioSendQualification denyStillAccepting = [](const SimRadioPermissionRegistration &permit) {
            return permit([] { return false; });
        };
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(MakeOrdinaryRequest(MakeStep(21, 1)), denyStillAccepting),
            SimRadioSubmitDisposition::ConfirmedNotSent);
        EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::Available);

        // (c) permit succeeds, yet platform proves ConfirmedNotSent.
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(MakeOrdinaryRequest(MakeStep(22, 1)),
            ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::ConfirmedNotSent);
        EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::Available);

        // (d) Concurrent two-member CHECK where member 1 returns ConfirmedNotSent inside member 0's Submit.
        const SimStepRef doubleUnsentStep = MakeStep(23, 1);
        const auto memberZeroReq = MakeThreePhaseRequest(doubleUnsentStep, 1u, PROTOCOL_PHASE_CHECK, dualMembers[0],
            dualMembers);
        const auto memberOneReq = MakeThreePhaseRequest(doubleUnsentStep, 1u, PROTOCOL_PHASE_CHECK, dualMembers[1],
            dualMembers);
        bool reentered = false;
        fixture.simPlatform_.simOnSubmit_ = [&](const SimRadioSwitchRequest &req, uint64_t token,
            const SimRadioSendPermit &) -> std::optional<SimRadioSubmitResult> {
            cancelledTokens.push_back(token);
            if (!reentered && req.simTarget_ == dualMembers[0].simRoute_) {
                reentered = true;
                // Member 1 finishes ConfirmedNotSent while member 0 is still submitting -> HandoffUnknown.
                EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(memberOneReq, ALLOW_RADIO_QUALIFICATION),
                    SimRadioSubmitDisposition::HandoffUnknown);
                EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::InFlight);
            }
            return SimRadioSubmitResult {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        };
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(memberZeroReq, ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::ConfirmedNotSent);
        EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::Available);
        EXPECT_EQ(fixture.simRuntime_.SubmittedCommands(), 0u);
        EXPECT_TRUE(fixture.simRuntime_.ReadCloseReceipt().simDevice_.empty());

        // Stray device replies referencing every cancelled token must be rejected cleanly.
        ASSERT_EQ(cancelledTokens.size(), 5u);
        for (const uint64_t staleToken : cancelledTokens) {
            const auto stray = MakeDeviceResult({staleToken, MakeOrdinaryRequest(MakeStep(20, 1))},
                SimEffectKnowledge::ConfirmedApplied);
            EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(stray));
        }
        EXPECT_EQ(fixture.simRuntime_.RejectedStaleResults(), 5u);
        EXPECT_EQ(fixture.simSink_->NormalCount(), 0u);
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
    }

    // 3. Partial-sent multi-member group (member 0 sent, member 1 ConfirmedNotSent) quarantines rather than cancels.
    {
        ResourceTerminationTestFixture fixture({sharedDomain});
        const SimStepRef partialStep = MakeStep(24, 1);
        const auto memberZeroReq = MakeThreePhaseRequest(partialStep, 2u, PROTOCOL_PHASE_CHECK, dualMembers[0],
            dualMembers);
        const auto memberOneReq = MakeThreePhaseRequest(partialStep, 2u, PROTOCOL_PHASE_CHECK, dualMembers[1],
            dualMembers);
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(memberZeroReq, ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
        fixture.simPlatform_.simNextDisposition_ = SimRadioSubmitDisposition::ConfirmedNotSent;
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(memberOneReq, ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffUnknown);
        EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::Quarantined);
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {false});
        ASSERT_TRUE(fixture.simRuntime_.RecoverProtocolRound(
            {partialStep, 2u, dualMembers, SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
        EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::Available);
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
    }

    // 4. External barrier lease unregistered in SimResourceRadioRuntime: stray runtime reply must be rejected
    //    without touching the barrier lease, and Drain/Stop stay false until the true barrier holder settles it.
    {
        ResourceTerminationTestFixture fixture({sharedDomain});
        const SimStepRef externalHolder = MakeStep(30, 1, SimRequestOwner::LocalCard);
        const auto externalLease = fixture.simBarrier_.Acquire({sharedDomain}, externalHolder);
        ASSERT_TRUE(externalLease.has_value());
        EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::InFlight);
        EXPECT_FALSE(fixture.simRuntime_.DeviceResourcesDrained());

        // Device reply arriving at SimResourceRadioRuntime for an unregistered lease must be rejected.
        const auto externalReply = MakeDeviceResult({externalLease->simFence_, MakeOrdinaryRequest(externalHolder)},
            SimEffectKnowledge::ConfirmedApplied);
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(externalReply));
        EXPECT_EQ(fixture.simRuntime_.RejectedStaleResults(), 1u);
        EXPECT_EQ(fixture.simSink_->NormalCount(), 0u);
        EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::InFlight);

        // Forged barrier releases (foreign epoch, wrong fence, wrong holder) cannot release the lease.
        SimResourceLease forged = *externalLease;
        ++forged.simFence_;
        EXPECT_FALSE(fixture.simBarrier_.CancelConfirmedNotSent(forged));
        SimResourceLease foreignEpoch = *externalLease;
        foreignEpoch.simEpoch_ = FOREIGN_RUNTIME_EPOCH;
        EXPECT_FALSE(fixture.simBarrier_.CancelConfirmedNotSent(foreignEpoch));
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {false});

        // True holder confirms not sent -> barrier returns to Available and Stop closes cleanly.
        ASSERT_TRUE(fixture.simBarrier_.CancelConfirmedNotSent(*externalLease));
        EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::Available);
        EXPECT_TRUE(fixture.simRuntime_.DeviceResourcesDrained());
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T02.WaitTimeoutLateDeviceEndAndRefusalToReuseBeforeRealEnd
// business: P2.2-T02 等待超时隔离、设备迟到结束凭据恢复与实际结束前拒绝物理域及计数容量复用
// preconditions: 分别构造普通命令超时、三阶段 CHECK 全未生效 vs 部分生效超时，以及单配额激活容量池
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceBarrier::AcceptRecoveryEvidence
// production_source: device/resource/resource_barrier.cpp
// call_chain: SimResourceBarrier::AcceptRecoveryEvidence → SimResourceRadioRuntime::EndLegacySenseSwitch → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::RecoverProtocolRound → SimResourceBarrier::SettleCapacity
// test_doubles: FakeTerminationRadioPlatformPort → SimRadioPlatformPort；FakeControllableRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 超时后在真实结束前拒接新会话复用与缺凭据恢复；普通命令与全未生效 CHECK 可按真实迟到结束凭据恢复，部分生效三阶段须整轮恢复；计数容量在 Unknown 与未结束时拒绝释出
// breakpoints: device/resource/resource_barrier.cpp#SimResourceBarrier::AcceptRecoveryEvidence | device/resource/resource_barrier.cpp#SimResourceBarrier::SettleCapacity | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptRecoveredResult
// coverage_boundary: 受控 Host 物理域与计数容量恢复验证；真实硬件结束事件源归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T02, WaitTimeoutLateDeviceEndAndRefusalToReuseBeforeRealEnd)
{
    const SimResourceKey domain {"timeout-reuse-domain"};
    const std::vector<SimRadioProtocolMember> dualMembers {
        {0u, {0}, 1u, SimRadioProtocolCapability {0, 0x11}},
        {1u, {1}, 1u, SimRadioProtocolCapability {1, 0x22}},
    };

    // 1. Ordinary command wait timeout quarantines; refuses reuse and direct Recover() until correlated late end.
    {
        ResourceTerminationTestFixture fixture({domain});
        const SimStepRef firstStep = MakeStep(40, 1);
        ASSERT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(MakeOrdinaryRequest(firstStep), ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
        fixture.simRuntime_.EndLegacySenseSwitch(firstStep, {"ordinary-domain"});
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Quarantined);
        EXPECT_EQ(fixture.simPlatform_.EndedSwitchCount(), 1u);

        // Premature reuse and uncorrelated Recover() must both fail.
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(MakeOrdinaryRequest(MakeStep(41, 1)),
            ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::ConfirmedNotSent);
        EXPECT_FALSE(fixture.simRuntime_.Recover(firstStep,
            {firstStep, SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
        EXPECT_EQ(fixture.simPlatform_.SubmissionCount(), 1u);

        // Insufficiently evidenced late replies are rejected and keep the domain quarantined.
        const auto record = fixture.simPlatform_.SubmissionAt(0);
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(record, SimEffectKnowledge::ConfirmedNotApplied, false, true, true)));
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(record, SimEffectKnowledge::ConfirmedNotApplied, true, false, true)));
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(record, SimEffectKnowledge::ConfirmedNotApplied, true, true, false)));
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(record, SimEffectKnowledge::Unknown, true, true, true)));
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Quarantined);

        // Complete late device-end evidence releases the domain and permits safe re-entry.
        ASSERT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(record, SimEffectKnowledge::ConfirmedNotApplied, true, true, true,
                LEGACY_ERR_PROTOCOL_FAILED)));
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Available);
        ASSERT_EQ(fixture.simSink_->LateCount(), 1u);
        EXPECT_TRUE(fixture.simSink_->simLateResults_.front().simRecoveryVerified_);
        EXPECT_EQ(fixture.simSink_->simLateResults_.front().simLegacyResult_, LEGACY_ERR_PROTOCOL_FAILED);

        const SimStepRef secondStep = MakeStep(42, 1);
        ASSERT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(MakeOrdinaryRequest(secondStep), ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
        // Late retired token from firstStep cannot pollute secondStep.
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(record, SimEffectKnowledge::ConfirmedApplied)));
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::InFlight);
        ASSERT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(fixture.simPlatform_.SubmissionAt(1), SimEffectKnowledge::ConfirmedApplied)));
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Available);
        EXPECT_EQ(fixture.simSink_->NormalCount(), 1u);
    }

    // 2a. Three-phase CHECK timeout where every member proves ConfirmedNotApplied + verified releases automatically.
    {
        ResourceTerminationTestFixture fixture({domain});
        const SimStepRef checkStep = MakeStep(43, 1);
        SubmitThreePhaseStage(fixture.simRuntime_, checkStep, 1u, PROTOCOL_PHASE_CHECK, dualMembers);
        fixture.simRuntime_.EndLegacySenseSwitch(checkStep, {"protocol-domain"});
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Quarantined);

        ASSERT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(fixture.simPlatform_.SubmissionAt(0), SimEffectKnowledge::ConfirmedNotApplied)));
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Quarantined);
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
            MakeThreePhaseRequest(MakeStep(44, 1), 2u, PROTOCOL_PHASE_CHECK, dualMembers[0], dualMembers),
            ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::ConfirmedNotSent);

        ASSERT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(fixture.simPlatform_.SubmissionAt(1), SimEffectKnowledge::ConfirmedNotApplied)));
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Available);
        EXPECT_EQ(fixture.simSink_->LateCount(), 2u);
        EXPECT_TRUE(fixture.simRuntime_.DeviceResourcesDrained());
    }

    // 2b. Three-phase CHECK where member 0 already ConfirmedApplied before timeout must wait for RecoverProtocolRound.
    {
        ResourceTerminationTestFixture fixture({domain});
        const SimStepRef checkStep = MakeStep(45, 1);
        SubmitThreePhaseStage(fixture.simRuntime_, checkStep, 1u, PROTOCOL_PHASE_CHECK, dualMembers);
        ASSERT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(fixture.simPlatform_.SubmissionAt(0), SimEffectKnowledge::ConfirmedApplied)));
        fixture.simRuntime_.EndLegacySenseSwitch(checkStep, {"protocol-domain"});
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Quarantined);

        ASSERT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(fixture.simPlatform_.SubmissionAt(1), SimEffectKnowledge::ConfirmedNotApplied)));
        // Because member 0 had ConfirmedApplied, member 1 recovery alone cannot certify whole-round quiescence.
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Quarantined);
        EXPECT_EQ(fixture.simSink_->LateCount(), 1u);
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
            MakeThreePhaseRequest(MakeStep(46, 1), 2u, PROTOCOL_PHASE_CHECK, dualMembers[0], dualMembers),
            ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::ConfirmedNotSent);

        ASSERT_TRUE(fixture.simRuntime_.RecoverProtocolRound(
            {checkStep, 1u, dualMembers, SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Available);
        EXPECT_EQ(fixture.simSink_->RoundRecoveryCount(), 1u);
    }

    // 3. Counted activation capacity refuses reuse while effect is Unknown or command has not ended.
    {
        const SimSlotCatalog catalog({
            {{0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"stack-0"}, SimVisibilityClass::Ordinary, false},
            {{1}, SimEndpointKind::Physical, 1, SimRadioDomainId {"stack-1"}, SimVisibilityClass::Ordinary, false},
        }, {2u, 2u, 2u, 2u, 1u});
        SimResourceBarrier barrier(DEFAULT_RUNTIME_EPOCH);
        const SimCapacityPoolKey sharedLimit {"single-active-limit"};
        SimActivationCapability capability {
            {{sharedLimit, SimActivationPoolKind::ACTIVE_SUBSCRIPTIONS, 1u}},
            {{{0}, {sharedLimit}, false}, {{1}, {sharedLimit}, false}},
            {},
        };
        SimActivationCapacityAdmission admission(barrier, catalog, capability);
        ASSERT_TRUE(admission.RegisterCapability());
        ASSERT_TRUE(admission.AcceptInitialOccupancy({DEFAULT_RUNTIME_EPOCH, true, {}}));

        const SimStepRef actZero = MakeStep(47, 1, SimRequestOwner::Activation);
        const auto admitted = admission.Admit({{0}, std::nullopt}, actZero);
        ASSERT_EQ(admitted.simReason_, SimActivationAdmissionReason::ADMITTED);
        ASSERT_TRUE(admitted.simLease_.has_value());
        ASSERT_TRUE(barrier.MarkCapacitySent(*admitted.simLease_));

        // Command not yet ended cannot release capacity.
        EXPECT_FALSE(barrier.SettleCapacity(*admitted.simLease_,
            {actZero, SimEffectKnowledge::ConfirmedNotApplied, false}).has_value());
        EXPECT_EQ(admission.Admit({{1}, std::nullopt}, MakeStep(48, 1, SimRequestOwner::Activation)).simReason_,
            SimActivationAdmissionReason::CAPACITY_EXHAUSTED);

        // Unknown effect keeps the unit reserved as UNRESOLVED until real end arrives.
        EXPECT_EQ(barrier.SettleCapacity(*admitted.simLease_, {actZero, SimEffectKnowledge::Unknown, false}),
            std::optional<SimCapacitySettlement> {SimCapacitySettlement::UNRESOLVED});
        EXPECT_TRUE(admission.HasUnsettledAdmissions());
        const auto usage = barrier.ReadCapacity(sharedLimit);
        ASSERT_TRUE(usage.has_value());
        EXPECT_EQ(usage->simInFlight_, 1u);
        EXPECT_EQ(usage->simUnresolved_, 1u);
        EXPECT_EQ(admission.Admit({{1}, std::nullopt}, MakeStep(49, 1, SimRequestOwner::Activation)).simReason_,
            SimActivationAdmissionReason::CAPACITY_EXHAUSTED);

        // Real late device end (ConfirmedNotApplied + commandEnded) releases the unit for endpoint 1.
        EXPECT_EQ(barrier.SettleCapacity(*admitted.simLease_,
            {actZero, SimEffectKnowledge::ConfirmedNotApplied, true}),
            std::optional<SimCapacitySettlement> {SimCapacitySettlement::RELEASED});
        EXPECT_FALSE(admission.HasUnsettledAdmissions());
        const auto admittedOne = admission.Admit({{1}, std::nullopt}, MakeStep(50, 1, SimRequestOwner::Activation));
        ASSERT_EQ(admittedOne.simReason_, SimActivationAdmissionReason::ADMITTED);
        ASSERT_TRUE(admittedOne.simLease_.has_value());
        EXPECT_TRUE(barrier.CancelCapacityNotSent(*admittedOne.simLease_));
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T02.DuplicateAndConflictingRepliesAcrossLifecycle
// business: P2.2-T02 全生命周期重复回包与冲突回包（早回、完成后、UPDATE NOTIFY/Error ACK、恢复后与计数容量旧 fence）
// preconditions: 构造提交内重入早回、正常完成、三阶段 UPDATE 与计数容量占用场景
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::AcceptDeviceResult
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::CompletePhase → SimResourceBarrier::ReleaseCapacityOccupancy
// test_doubles: FakeTerminationRadioPlatformPort → SimRadioPlatformPort；FakeControllableRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 早回同值去重、早回冲突升级隔离；完成后与恢复后重复回包拒收；UPDATE 重复 NOTIFY/重复 error ACK 拒收且首条迟到 error ACK 传至 COMPLETE；计数容量重复/旧 fence/未证实释放全拒收
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::BufferEarlyResult | device/resource/resource_barrier.cpp#SimResourceBarrier::ReleaseCapacityOccupancy
// coverage_boundary: 受控 Host 全路径重复与冲突回包验证；真实 RIL 传输层重复回调归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T02, DuplicateAndConflictingRepliesAcrossLifecycle)
{
    const SimResourceKey domain {"duplicate-reply-domain"};
    const std::vector<SimRadioProtocolMember> dualMembers {
        {0u, {0}, 1u, SimRadioProtocolCapability {0, 0x11}},
        {1u, {1}, 1u, SimRadioProtocolCapability {1, 0x22}},
    };

    // 1. Re-entrant identical early replies deduplicate cleanly; a subsequent duplicate after completion is rejected.
    {
        ResourceTerminationTestFixture fixture({domain});
        SimRadioDeviceResult firstReply {};
        fixture.simPlatform_.simOnSubmit_ = [&](const SimRadioSwitchRequest &req, uint64_t token,
            const SimRadioSendPermit &permit) -> std::optional<SimRadioSubmitResult> {
            EXPECT_TRUE(permit());
            firstReply = MakeDeviceResult({token, req}, SimEffectKnowledge::ConfirmedApplied);
            EXPECT_TRUE(fixture.simRuntime_.AcceptDeviceResult(firstReply));
            EXPECT_TRUE(fixture.simRuntime_.AcceptDeviceResult(firstReply));
            return SimRadioSubmitResult {SimRadioSubmitDisposition::HandoffAccepted, static_cast<int32_t>(token)};
        };
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(MakeOrdinaryRequest(MakeStep(60, 1)),
            ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::HandoffAccepted);
        EXPECT_EQ(fixture.simSink_->NormalCount(), 1u);
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Available);

        // Post-completion duplicate must be rejected with zero additional delivery.
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(firstReply));
        EXPECT_EQ(fixture.simRuntime_.RejectedStaleResults(), 1u);
        EXPECT_EQ(fixture.simSink_->NormalCount(), 1u);
    }

    // 2. Re-entrant conflicting early replies quarantine the domain on replay and refuse reuse until recovery.
    {
        ResourceTerminationTestFixture fixture({domain});
        uint64_t conflictToken = 0u;
        SimRadioSwitchRequest conflictReq = MakeOrdinaryRequest(MakeStep(61, 1));
        fixture.simPlatform_.simOnSubmit_ = [&](const SimRadioSwitchRequest &req, uint64_t token,
            const SimRadioSendPermit &permit) -> std::optional<SimRadioSubmitResult> {
            EXPECT_TRUE(permit());
            conflictToken = token;
            EXPECT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
                MakeDeviceResult({token, req}, SimEffectKnowledge::ConfirmedApplied)));
            EXPECT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
                MakeDeviceResult({token, req}, SimEffectKnowledge::ConfirmedNotApplied, true, true, true,
                    LEGACY_ERR_PROTOCOL_FAILED)));
            return SimRadioSubmitResult {SimRadioSubmitDisposition::HandoffAccepted, static_cast<int32_t>(token)};
        };
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(conflictReq, ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Quarantined);
        EXPECT_EQ(fixture.simSink_->NormalCount(), 0u);

        // Recover with full evidence, then verify duplicate recovery reply is rejected.
        const auto recovery = MakeDeviceResult({conflictToken, conflictReq}, SimEffectKnowledge::ConfirmedNotApplied);
        ASSERT_TRUE(fixture.simRuntime_.AcceptDeviceResult(recovery));
        EXPECT_EQ(fixture.simBarrier_.ReadState(domain), SimResourceState::Available);
        EXPECT_EQ(fixture.simSink_->LateCount(), 1u);
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(recovery));
        EXPECT_EQ(fixture.simSink_->LateCount(), 1u);
    }

    // 3. Three-phase UPDATE duplicate NOTIFY, duplicate error ACK, and post-UPDATE error ACK propagation to COMPLETE.
    {
        ResourceTerminationTestFixture fixture({domain});
        const SimStepRef checkStep = MakeStep(62, 1);
        SubmitThreePhaseStage(fixture.simRuntime_, checkStep, 1u, PROTOCOL_PHASE_CHECK, dualMembers);
        ASSERT_TRUE(CompleteSubmissions(fixture.simRuntime_, fixture.simPlatform_, 0u, 2u));

        SubmitThreePhaseStage(fixture.simRuntime_, MakeStep(62, 2), 1u, PROTOCOL_PHASE_UPDATE, dualMembers);
        const auto updateZero = fixture.simPlatform_.SubmissionAt(2u);
        const auto updateOne = fixture.simPlatform_.SubmissionAt(3u);

        // Member 0 receives NOTIFY; a duplicate NOTIFY for member 0 must be rejected.
        ASSERT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(updateZero, SimEffectKnowledge::ConfirmedApplied)));
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(updateZero, SimEffectKnowledge::ConfirmedApplied)));

        // Member 1 receives NOTIFY -> UPDATE phase finishes, retaining UPDATE tokens for late error ACKs.
        ASSERT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(updateOne, SimEffectKnowledge::ConfirmedApplied)));

        // First post-UPDATE error ACK for member 0 is accepted; duplicate error ACK and late NOTIFY are rejected.
        const auto errorAck = MakeDeviceResult(updateZero, SimEffectKnowledge::ConfirmedNotApplied,
            true, true, true, LEGACY_ERR_UPDATE_ACK, false);
        EXPECT_TRUE(fixture.simRuntime_.AcceptDeviceResult(errorAck));
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(errorAck));
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(updateZero, SimEffectKnowledge::ConfirmedApplied)));

        // COMPLETE closes UPDATE associations and carries the retained UPDATE error on the final COMPLETE result.
        SubmitThreePhaseStage(fixture.simRuntime_, MakeStep(62, 3), 1u, PROTOCOL_PHASE_COMPLETE, dualMembers);
        ASSERT_TRUE(CompleteSubmissions(fixture.simRuntime_, fixture.simPlatform_, 4u, 2u));
        ASSERT_EQ(fixture.simSink_->NormalCount(), 6u);
        EXPECT_EQ(fixture.simSink_->simNormalResults_.back().simLegacyResult_, LEGACY_ERR_UPDATE_ACK);
        fixture.simRuntime_.AcknowledgeCompletedProtocolRound(checkStep, 1u);
        EXPECT_TRUE(fixture.simRuntime_.DeviceResourcesDrained());
    }

    // 4. Counted capacity rejects duplicate release, unconfirmed inactive release, and stale-fence release.
    {
        SimResourceBarrier barrier(DEFAULT_RUNTIME_EPOCH);
        const SimCapacityPoolKey pool {"capacity-fence-pool"};
        ASSERT_TRUE(barrier.RegisterCapacityPool(pool, 1u));
        ASSERT_TRUE(barrier.AcceptInitialCapacityOccupancy({DEFAULT_RUNTIME_EPOCH, true, {}}));

        const SimStepRef firstAct = MakeStep(63, 1, SimRequestOwner::Activation);
        const auto leaseOne = barrier.AcquireCapacity({pool}, {0}, firstAct);
        ASSERT_TRUE(leaseOne.simLease_.has_value());
        ASSERT_TRUE(barrier.MarkCapacitySent(*leaseOne.simLease_));
        ASSERT_EQ(barrier.SettleCapacity(*leaseOne.simLease_, {firstAct, SimEffectKnowledge::ConfirmedApplied, true}),
            std::optional<SimCapacitySettlement> {SimCapacitySettlement::HELD});
        const uint64_t fenceOne = leaseOne.simLease_->simFence_;

        // Unconfirmed inactive report and wrong epoch cannot release occupancy.
        EXPECT_FALSE(barrier.ReleaseCapacityOccupancy({DEFAULT_RUNTIME_EPOCH, {0}, fenceOne, false}));
        EXPECT_FALSE(barrier.ReleaseCapacityOccupancy({FOREIGN_RUNTIME_EPOCH, {0}, fenceOne, true}));
        ASSERT_TRUE(barrier.ReleaseCapacityOccupancy({DEFAULT_RUNTIME_EPOCH, {0}, fenceOne, true}));
        // Duplicate release of fenceOne is rejected.
        EXPECT_FALSE(barrier.ReleaseCapacityOccupancy({DEFAULT_RUNTIME_EPOCH, {0}, fenceOne, true}));

        // Re-acquire occupancy under fenceTwo; stale fenceOne release must leave fenceTwo intact.
        const SimStepRef secondAct = MakeStep(64, 1, SimRequestOwner::Activation);
        const auto leaseTwo = barrier.AcquireCapacity({pool}, {0}, secondAct);
        ASSERT_TRUE(leaseTwo.simLease_.has_value());
        ASSERT_TRUE(barrier.MarkCapacitySent(*leaseTwo.simLease_));
        ASSERT_EQ(barrier.SettleCapacity(*leaseTwo.simLease_, {secondAct, SimEffectKnowledge::ConfirmedApplied, true}),
            std::optional<SimCapacitySettlement> {SimCapacitySettlement::HELD});
        const uint64_t fenceTwo = leaseTwo.simLease_->simFence_;
        EXPECT_NE(fenceTwo, fenceOne);
        EXPECT_FALSE(barrier.ReleaseCapacityOccupancy({DEFAULT_RUNTIME_EPOCH, {0}, fenceOne, true}));
        EXPECT_EQ(barrier.ReadCapacityOccupant({0}), std::optional<uint64_t> {fenceTwo});
        ASSERT_TRUE(barrier.ReleaseCapacityOccupancy({DEFAULT_RUNTIME_EPOCH, {0}, fenceTwo, true}));
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T02.StopSeparatesDeviceDrainFromOwnerDrain
// business: P2.2-T02 Stop 封口严格区分 Device Drain 与 Owner Drain（挂起回调、QueueStateUnknown 重放、已结束协议回执、审计不可用与并发竞态）
// preconditions: 使用可控 Owner 派发端口分别模拟挂起任务、QueueStateUnknown、未确认 simDeviceEnded_ 回执与审计不可用
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate → SimResourceRadioRuntime::DeviceResourcesDrained → SimResourceRadioRuntime::OwnerCallbacksDrained → SimResourceRadioRuntime::FlushOwnerDeliveries → SimResourceRadioRuntime::ReadCloseReceipt
// test_doubles: FakeTerminationRadioPlatformPort → SimRadioPlatformPort；FakeControllableRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 设备结束而 Owner 回调/回执未结清时 DeviceResourcesDrained 为 true 而 OwnerCallbacksDrained 与 CloseGate 为 false；审计不可用返回 nullopt；并发 Stop/回包/Flush 无竞态且单次精确交付
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::DeviceResourcesDrained | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::FlushOwnerDeliveries
// coverage_boundary: 受控 Host 调度器关闭排空与 TSan 并发验证；真实 FFRT/Binder 与设备结束先后归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T02, StopSeparatesDeviceDrainFromOwnerDrain)
{
    const SimResourceKey domain {"stop-drain-domain"};
    const std::vector<SimRadioProtocolMember> dualMembers {
        {0u, {0}, 1u, SimRadioProtocolCapability {0, 0x11}},
        {1u, {1}, 1u, SimRadioProtocolCapability {1, 0x22}},
    };

    // 1. Device ended while Owner callback is still queued: DeviceResourcesDrained=true, Owner/CloseGate=false.
    {
        ResourceTerminationTestFixture fixture({domain});
        fixture.simDispatch_->simHoldTasks_ = true;
        ASSERT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(MakeOrdinaryRequest(MakeStep(70, 1)),
            ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::HandoffAccepted);
        EXPECT_FALSE(fixture.simRuntime_.DeviceResourcesDrained());
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {false});
        // Stop seals admission immediately.
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(MakeOrdinaryRequest(MakeStep(71, 1)),
            ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::ConfirmedNotSent);

        ASSERT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(fixture.simPlatform_.SubmissionAt(0), SimEffectKnowledge::ConfirmedApplied)));
        EXPECT_TRUE(fixture.simRuntime_.DeviceResourcesDrained());
        EXPECT_FALSE(fixture.simRuntime_.OwnerCallbacksDrained());
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {false});

        const auto receipt = fixture.simRuntime_.ReadCloseReceipt();
        EXPECT_TRUE(receipt.simDevice_.empty());
        EXPECT_TRUE(receipt.simEndedRounds_.empty());
        EXPECT_EQ(receipt.simOwner_.size(), 1u);

        EXPECT_EQ(fixture.simDispatch_->RunQueuedTasks(), 1u);
        EXPECT_EQ(fixture.simSink_->NormalCount(), 1u);
        EXPECT_TRUE(fixture.simRuntime_.OwnerCallbacksDrained());
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
    }

    // 2. QueueStateUnknown retains receipt until quiescence allows FlushOwnerDeliveries replay.
    {
        ResourceTerminationTestFixture fixture({domain});
        ASSERT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(MakeOrdinaryRequest(MakeStep(72, 1)),
            ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::HandoffAccepted);
        fixture.simDispatch_->simReturnUnknownOnce_ = true;
        fixture.simDispatch_->simForceNotDrained_ = true;

        // Device ends and releases physical domain, but PostRadioOwnerTask returns QueueStateUnknown.
        EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(fixture.simPlatform_.SubmissionAt(0), SimEffectKnowledge::ConfirmedApplied)));
        EXPECT_TRUE(fixture.simRuntime_.DeviceResourcesDrained());
        EXPECT_FALSE(fixture.simRuntime_.OwnerCallbacksDrained());
        EXPECT_FALSE(fixture.simRuntime_.FlushOwnerDeliveries());
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {false});
        EXPECT_EQ(fixture.simRuntime_.ReadCloseReceipt().simOwner_.size(), 1u);

        // Once dispatcher proves quiescent, FlushOwnerDeliveries replays exactly once and CloseGate opens.
        fixture.simDispatch_->simForceNotDrained_ = false;
        EXPECT_TRUE(fixture.simRuntime_.FlushOwnerDeliveries());
        EXPECT_EQ(fixture.simSink_->NormalCount(), 1u);
        EXPECT_TRUE(fixture.simRuntime_.OwnerCallbacksDrained());
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
    }

    // 3. Completed three-phase round awaiting Owner acknowledgement keeps Device drained but CloseGate closed.
    {
        ResourceTerminationTestFixture fixture({domain});
        const SimStepRef checkStep = MakeStep(73, 1);
        SubmitThreePhaseStage(fixture.simRuntime_, checkStep, 1u, PROTOCOL_PHASE_CHECK, dualMembers);
        ASSERT_TRUE(CompleteSubmissions(fixture.simRuntime_, fixture.simPlatform_, 0u, 2u));
        SubmitThreePhaseStage(fixture.simRuntime_, MakeStep(73, 2), 1u, PROTOCOL_PHASE_UPDATE, dualMembers);
        ASSERT_TRUE(CompleteSubmissions(fixture.simRuntime_, fixture.simPlatform_, 2u, 2u));
        SubmitThreePhaseStage(fixture.simRuntime_, MakeStep(73, 3), 1u, PROTOCOL_PHASE_COMPLETE, dualMembers);
        ASSERT_TRUE(CompleteSubmissions(fixture.simRuntime_, fixture.simPlatform_, 4u, 2u));

        EXPECT_TRUE(fixture.simRuntime_.DeviceResourcesDrained());
        EXPECT_TRUE(fixture.simRuntime_.HasCompletedProtocolReceipts());
        EXPECT_TRUE(fixture.simRuntime_.OwnerCallbacksDrained());
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {false});
        const auto receipt = fixture.simRuntime_.ReadCloseReceipt();
        EXPECT_TRUE(receipt.simDevice_.empty());
        ASSERT_EQ(receipt.simEndedRounds_.size(), 1u);
        EXPECT_EQ(receipt.simEndedRounds_.front(), checkStep);

        fixture.simRuntime_.AcknowledgeCompletedProtocolRound(checkStep, 1u);
        EXPECT_FALSE(fixture.simRuntime_.HasCompletedProtocolReceipts());
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
    }

    // 4. Unavailable Owner dispatch audit yields std::nullopt from StopAcceptingAndObserveCloseGate.
    {
        ResourceTerminationTestFixture fixture({domain});
        fixture.simDispatch_->simAuditUnavailable_ = true;
        EXPECT_TRUE(fixture.simRuntime_.DeviceResourcesDrained());
        EXPECT_FALSE(fixture.simRuntime_.OwnerCallbacksDrained());
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::nullopt);
        fixture.simDispatch_->simAuditUnavailable_ = false;
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
    }

    // 5. Concurrent Stop, device completion, FlushOwnerDeliveries, and resource reads remain race-free under TSan.
    for (uint64_t round = 1; round <= 8; ++round) {
        ResourceTerminationTestFixture fixture({domain});
        ASSERT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(MakeOrdinaryRequest(MakeStep(80 + round, 1)),
            ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::HandoffAccepted);
        const auto record = fixture.simPlatform_.SubmissionAt(0);
        std::promise<void> startGate;
        std::shared_future<void> begin = startGate.get_future().share();

        auto replyThread = std::async(std::launch::async, [&] {
            begin.wait();
            return fixture.simRuntime_.AcceptDeviceResult(
                MakeDeviceResult(record, SimEffectKnowledge::ConfirmedApplied));
        });
        auto stopThread = std::async(std::launch::async, [&] {
            begin.wait();
            return fixture.simRuntime_.StopAcceptingAndObserveCloseGate();
        });
        auto flushThread = std::async(std::launch::async, [&] {
            begin.wait();
            (void)fixture.simRuntime_.ReadCloseReceipt();
            return fixture.simRuntime_.FlushOwnerDeliveries();
        });
        auto readThread = std::async(std::launch::async, [&] {
            begin.wait();
            return fixture.simRuntime_.ReadResourceState(domain);
        });

        startGate.set_value();
        EXPECT_TRUE(replyThread.get());
        (void)stopThread.get();
        (void)flushThread.get();
        EXPECT_TRUE(readThread.get().has_value());

        EXPECT_TRUE(fixture.simRuntime_.DeviceResourcesDrained());
        EXPECT_TRUE(fixture.simRuntime_.OwnerCallbacksDrained());
        EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
        EXPECT_EQ(fixture.simSink_->NormalCount(), 1u);
    }
}
} // namespace OHOS::Telephony::MultiSim::Test
