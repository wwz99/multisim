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
 * Target characterization and migration tests for P2.2-T01 (hardware resource
 * keys, atomic group acquisition, four-endpoint dual-stack shared vs.
 * independent routes, refusal of forged exclusivity without evidence, and
 * quarantine/Stop-Drain boundaries). Exercises SimResourceBarrier,
 * SimResourceRadioRuntime, and SimActivationCapacityAdmission directly with
 * controlled platform and owner dispatch doubles.
 */
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../shared/radio_protocol_mutex_compatibility_scenario.h"
#include "device/resource/activation_capacity_admission.h"
#include "device/resource/resource_barrier.h"
#include "device/resource/resource_radio_runtime.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch DEFAULT_RUNTIME_EPOCH {12, 1};
constexpr SimRuntimeEpoch FOREIGN_RUNTIME_EPOCH {11, 1};

const SimRadioSendQualification ALLOW_RADIO_QUALIFICATION = [](const SimRadioPermissionRegistration &permit) {
    const std::atomic<bool> ownerStopping {false};
    return permit(ownerStopping);
};

/**
 * @brief Builds a correlated request step for Device resource and runtime admission tests.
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
 * @brief Registers a physical resource key and optionally transitions it to Available.
 * @param[in,out] barrier Device barrier owning the resource state machine.
 * @param[in] key Non-empty verified physical-domain key.
 * @param[in] epoch Runtime generation for startup recovery evidence.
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
 * @brief Executes posted owner callbacks synchronously while reporting drained quiescence.
 */
class FakeInlineRadioOwnerDispatchPort final : public SimRadioOwnerDispatchPort {
public:
    /**
     * @brief Runs the posted task inline and reports proven queue admission.
     * @param[in] task Owner callback closure capturing strong receipt ownership.
     * @return Queued disposition after inline completion.
     */
    SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
    {
        if (task) {
            task();
        }
        return {SimRadioOwnerTaskDisposition::Queued};
    }

    /**
     * @brief Reports owner callback quiescence for close-gate verification.
     * @return Always true because tasks run inline before PostRadioOwnerTask returns.
     */
    std::optional<bool> RadioOwnerCallbacksDrained() const override
    {
        return true;
    }
};

/**
 * @brief Controllable radio platform double recording handoffs and supplying synthetic observations.
 *
 * It isolates SimResourceRadioRuntime from real RIL/HDI IPC while preserving the
 * synchronous send-permit contract and transport serial assignment.
 */
class FakeProtocolRadioPlatformPort final : public SimRadioPlatformPort {
public:
    /** @brief Captures one accepted submission token and its original request snapshot. */
    struct SubmissionRecord {
        /** Opaque runtime-local transport token passed to SubmitPrimaryRadio. */
        uint64_t simToken_;
        /** Correlated request snapshot submitted to the platform boundary. */
        SimRadioSwitchRequest simRequest_;
    };

    /**
     * @brief Returns the configured observation for the queried slot route.
     * @param[in] slot Logical slot route passed by the caller.
     * @return Configured observation snapshot with simSlot_ updated to slot.
     */
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        SimPrimaryRadioObservation observed = simObservation_;
        observed.simSlot_ = slot;
        return observed;
    }

    /**
     * @brief Evaluates the one-use send permit and records accepted handoffs.
     * @param[in] request Correlated radio command to submit.
     * @param[in] transportToken Opaque token generated by SimResourceRadioRuntime.
     * @param[in] permit Synchronous admission permit evaluated immediately before handoff.
     * @return ConfirmedNotSent when permit denies, otherwise HandoffAccepted with a deterministic serial.
     */
    SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &request, uint64_t transportToken,
        const SimRadioSendPermit &permit) override
    {
        if (!permit()) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        std::lock_guard<std::mutex> guard(simMutex_);
        simSubmissions_.push_back({transportToken, request});
        return {SimRadioSubmitDisposition::HandoffAccepted, static_cast<int32_t>(transportToken)};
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

    /**
     * @brief Returns a thread-safe count of accepted platform submissions.
     * @return Total number of permitted SubmitPrimaryRadio handoffs recorded.
     */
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

    /** Protects observation, submissions, and ended-switch logs. */
    mutable std::mutex simMutex_;
    /** Observation returned by ReadPrimaryRadioObservation before runtime validation. */
    SimPrimaryRadioObservation simObservation_ {{0}, 0, false, false, 1, true, std::nullopt};
    /** Ordered log of permitted submissions. */
    std::vector<SubmissionRecord> simSubmissions_;
    /** Ordered log of EndLegacySenseSwitch notifications. */
    std::vector<std::pair<SimStepRef, SimRadioDomainId>> simEndedSwitches_;
};

/**
 * @brief Builds a three-phase protocol switch request for one native member in a round.
 * @param[in] step Original step identity (step index advances per phase).
 * @param[in] session Protocol session identifier bound to this round.
 * @param[in] phase Protocol phase constant (CHECK, UPDATE, or COMPLETE).
 * @param[in] member Target protocol member for this submission.
 * @param[in] roundMembers Complete member set participating in the round.
 * @param[in] domain Radio domain tag carried on the request.
 * @return Fully populated three-phase SimRadioSwitchRequest.
 */
SimRadioSwitchRequest MakeThreePhaseRequest(SimStepRef step, uint32_t session, uint32_t phase,
    const SimRadioProtocolMember &member, const std::vector<SimRadioProtocolMember> &roundMembers,
    const std::string &domain = "protocol-domain")
{
    return {step, member.simRoute_, {domain}, SimPrimarySwitchMode::ThreePhaseProtocol, std::nullopt, session, phase,
        static_cast<uint32_t>(roundMembers.size()), member, std::nullopt, roundMembers};
}

/**
 * @brief Builds a verified device result matching one recorded platform submission.
 * @param[in] record Recorded platform submission containing token and original request.
 * @param[in] effect Business effect established by the device.
 * @param[in] commandEnded True when the device command can no longer continue.
 * @param[in] resourceReusable True when real hardware termination established reuse.
 * @param[in] currentStateVerified True when post-command state was observed.
 * @param[in] serialOverride Optional transport serial overriding the submission token serial.
 * @return Populated SimRadioDeviceResult ready for SimResourceRadioRuntime::AcceptDeviceResult.
 */
SimRadioDeviceResult MakeDeviceResult(const FakeProtocolRadioPlatformPort::SubmissionRecord &record,
    SimEffectKnowledge effect, bool commandEnded = true, bool resourceReusable = true,
    bool currentStateVerified = true, std::optional<int32_t> serialOverride = std::nullopt)
{
    const auto &req = record.simRequest_;
    const bool isNotify = req.UsesThreePhaseProtocol() && req.simPhase_ == PROTOCOL_PHASE_UPDATE;
    const int32_t serial = serialOverride.value_or(static_cast<int32_t>(record.simToken_));
    return {record.simToken_,
        {req.simStep_, req.simTarget_, req.simExpectedBinding_, req.simProtocolSession_, req.simPhase_, isNotify,
            effect, 0},
        commandEnded, resourceReusable, currentStateVerified, serial};
}

/**
 * @brief Builds an ordinary Primary command that involves only the card in one slot.
 * @param[in] step Original request step that owns the command.
 * @param[in] target Slot whose card port the command needs.
 * @return A single-member request without protocol phases.
 */
SimRadioSwitchRequest MakeSingleCardRequest(SimStepRef step, SimSlotId target)
{
    return {step, target, {"single-card-domain"}, SimPrimarySwitchMode::WithoutModemRestart, std::nullopt, 1u, 0u, 1u};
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
bool CompleteSubmissions(SimResourceRadioRuntime &runtime, const FakeProtocolRadioPlatformPort &platform,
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
 * @brief Assembles a barrier, platform double, owner sink/dispatcher, and runtime for one test scope.
 */
class ResourceDomainTestFixture {
public:
    /**
     * @brief Creates a runtime bound to the supplied physical domains and transitions them to Available.
     * @param[in] domains Complete physical resource set required by Primary commands on this runtime.
     * @param[in] cardPorts Physical domain of each slot. Empty makes every command reserve all domains.
     */
    explicit ResourceDomainTestFixture(std::vector<SimResourceKey> domains,
        std::map<SimSlotId, SimResourceKey> cardPorts = {})
        : simBarrier_(DEFAULT_RUNTIME_EPOCH),
          simDomains_(std::move(domains)),
          simSink_(std::make_shared<RecordingRadioResultSink>()),
          simDispatch_(std::make_shared<FakeInlineRadioOwnerDispatchPort>()),
          simRuntime_(simBarrier_, simPlatform_, simDomains_, SimResourceRadioRuntime::Mode::Execute,
              std::move(cardPorts))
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
    /** Platform double isolating RIL/HDI submission and observation. */
    FakeProtocolRadioPlatformPort simPlatform_;
    /** Recording sink capturing owner deliveries. */
    std::shared_ptr<RecordingRadioResultSink> simSink_;
    /** Inline owner dispatcher reporting deterministic quiescence. */
    std::shared_ptr<FakeInlineRadioOwnerDispatchPort> simDispatch_;
    /** Target radio runtime under test. */
    SimResourceRadioRuntime simRuntime_;
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T01.PreservesCharacterizedBehavior
// business: P2.2-T01 纯双卡共享物理域三阶段协议互斥、错包拒绝与释放重入（与 Legacy 共享 BehaviorTrace 同步骤对照）
// preconditions: 双槽两协议成员共享同一已验证物理域；初始恢复证据已接纳，平台与 Owner 派发端口受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::Acquire → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceBarrier::Complete → SimResourceRadioRuntime::AcknowledgeCompletedProtocolRound
// test_doubles: FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 与 Legacy 共享 12 行 BehaviorTrace（CHECK 与 COMPLETE 在途互斥零额外发令、释放后第二轮 session 递增并完成），并额外核对错 serial/session 拒收与 Drain
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult
// coverage_boundary: 仅覆盖受控双槽物理域的 Host 组件互斥行为；真实 RIL/HDI 共享域与路由归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T01, PreservesCharacterizedBehavior)
{
    const SimResourceKey dualDomain {"dual-slot-protocol-domain"};
    ResourceDomainTestFixture fixture({dualDomain});
    const std::vector<SimRadioProtocolMember> dualMembers {
        {0u, {0}, 1u, SimRadioProtocolCapability {0, 0x11}},
        {1u, {1}, 1u, SimRadioProtocolCapability {1, 0x22}},
    };

    /**
     * @brief Adapts Target SimResourceRadioRuntime and SimResourceBarrier to the shared mutex scenario.
     */
    class DualSlotProtocolMutexTestFixture final : public SimGuard::RadioProtocolMutexScenarioDriver {
    public:
        /**
         * @brief Borrows the runtime fixture, shared domain key, and two-slot protocol members.
         * @param[in,out] fixture Active Target resource/runtime fixture outliving this driver.
         * @param[in] domain Shared physical domain key owned by fixture.
         * @param[in] members Two-slot native protocol member descriptors.
         */
        DualSlotProtocolMutexTestFixture(ResourceDomainTestFixture &fixture, const SimResourceKey &domain,
            const std::vector<SimRadioProtocolMember> &members)
            : simFixture_(fixture), simDomain_(domain), simMembers_(members)
        {}

        /** @brief Submits Round 1 CHECK on both members and observes InFlight exclusivity. */
        SimGuard::RadioProtocolStageObservation StartFirstRoundCheck() override
        {
            simRoundOneCheckStart_ = simFixture_.simPlatform_.SubmissionCount();
            SubmitThreePhaseStage(simFixture_.simRuntime_, simRoundOneCheck_, simFirstSession_, PROTOCOL_PHASE_CHECK,
                simMembers_);
            return {simFixture_.simPlatform_.SubmissionCount(),
                simFixture_.simBarrier_.ReadState(simDomain_) == SimResourceState::InFlight};
        }

        /** @brief Submits a competing Round 2 CHECK while Round 1 CHECK is held. */
        SimGuard::RadioProtocolContentionObservation AttemptCompetingDuringCheck() override
        {
            const auto disposition = simFixture_.simRuntime_.SwitchPrimaryRadio(
                MakeThreePhaseRequest(MakeStep(2, 1), simSecondSession_, PROTOCOL_PHASE_CHECK, simMembers_[0],
                    simMembers_),
                ALLOW_RADIO_QUALIFICATION);
            return {disposition == SimRadioSubmitDisposition::ConfirmedNotSent,
                simFixture_.simPlatform_.SubmissionCount(),
                simFixture_.simBarrier_.ReadState(simDomain_) == SimResourceState::InFlight};
        }

        /**
         * @brief Observes stale-reply rejection before advancing through CHECK and UPDATE to COMPLETE.
         * @return The platform command count and whether the original round is still in flight.
         */
        SimGuard::RadioProtocolStageObservation AdvanceFirstRoundToComplete() override
        {
            const size_t commandCount = simFixture_.simPlatform_.SubmissionCount();
            EXPECT_LT(simRoundOneCheckStart_, commandCount);
            if (simRoundOneCheckStart_ >= commandCount) {
                return {commandCount, false};
            }
            const auto check = simFixture_.simPlatform_.SubmissionAt(simRoundOneCheckStart_);
            const auto wrongSerial = MakeDeviceResult(check, SimEffectKnowledge::ConfirmedApplied, true, true, true, 999);
            EXPECT_FALSE(simFixture_.simRuntime_.AcceptDeviceResult(wrongSerial));
            auto wrongSession = MakeDeviceResult(check, SimEffectKnowledge::ConfirmedApplied);
            wrongSession.simResult_.simProtocolSession_ = 99u;
            EXPECT_FALSE(simFixture_.simRuntime_.AcceptDeviceResult(wrongSession));
            EXPECT_EQ(simFixture_.simRuntime_.RejectedStaleResults(), 2u);
            EXPECT_TRUE(CompleteSubmissions(simFixture_.simRuntime_, simFixture_.simPlatform_, simRoundOneCheckStart_,
                2u));
            EXPECT_EQ(simFixture_.simBarrier_.ReadState(simDomain_), SimResourceState::InFlight);

            const size_t updateStart = simFixture_.simPlatform_.SubmissionCount();
            SubmitThreePhaseStage(simFixture_.simRuntime_, MakeStep(1, 2), simFirstSession_, PROTOCOL_PHASE_UPDATE,
                simMembers_);
            EXPECT_TRUE(CompleteSubmissions(simFixture_.simRuntime_, simFixture_.simPlatform_, updateStart, 2u));
            EXPECT_EQ(simFixture_.simBarrier_.ReadState(simDomain_), SimResourceState::InFlight);

            simRoundOneCompleteStart_ = simFixture_.simPlatform_.SubmissionCount();
            SubmitThreePhaseStage(simFixture_.simRuntime_, MakeStep(1, 3), simFirstSession_, PROTOCOL_PHASE_COMPLETE,
                simMembers_);
            return {simFixture_.simPlatform_.SubmissionCount(),
                simFixture_.simBarrier_.ReadState(simDomain_) == SimResourceState::InFlight};
        }

        /** @brief Submits a competing opposite-route CHECK while Round 1 COMPLETE is held. */
        SimGuard::RadioProtocolContentionObservation AttemptCompetingDuringComplete() override
        {
            const auto disposition = simFixture_.simRuntime_.SwitchPrimaryRadio(
                MakeThreePhaseRequest(MakeStep(20, 1), simSecondSession_, PROTOCOL_PHASE_CHECK, simMembers_[1],
                    simMembers_),
                ALLOW_RADIO_QUALIFICATION);
            return {disposition == SimRadioSubmitDisposition::ConfirmedNotSent,
                simFixture_.simPlatform_.SubmissionCount(),
                simFixture_.simBarrier_.ReadState(simDomain_) == SimResourceState::InFlight};
        }

        /** @brief Completes Round 1 COMPLETE, acknowledges receipt, and verifies Drain. */
        SimGuard::RadioProtocolFinishObservation FinishFirstRound() override
        {
            const bool completed = CompleteSubmissions(simFixture_.simRuntime_, simFixture_.simPlatform_,
                simRoundOneCompleteStart_, 2u);
            const bool available = simFixture_.simBarrier_.ReadState(simDomain_) == SimResourceState::Available;
            EXPECT_TRUE(available);
            EXPECT_TRUE(simFixture_.simRuntime_.HasCompletedProtocolReceipts());
            simFixture_.simRuntime_.AcknowledgeCompletedProtocolRound(simRoundOneCheck_, simFirstSession_);
            const bool drained = simFixture_.simRuntime_.DeviceResourcesDrained();
            EXPECT_TRUE(drained);
            return {completed && available && drained, simFixture_.simPlatform_.SubmissionCount()};
        }

        /** @brief Runs a complete Round 2 on the next session after Round 1 released exclusivity. */
        SimGuard::RadioProtocolReentryObservation RunSecondRoundAfterRelease() override
        {
            const size_t checkStart = simFixture_.simPlatform_.SubmissionCount();
            SubmitThreePhaseStage(simFixture_.simRuntime_, MakeStep(3, 1), simSecondSession_, PROTOCOL_PHASE_CHECK,
                simMembers_);
            const bool okCheck = CompleteSubmissions(simFixture_.simRuntime_, simFixture_.simPlatform_, checkStart, 2u);
            const size_t updateStart = simFixture_.simPlatform_.SubmissionCount();
            SubmitThreePhaseStage(simFixture_.simRuntime_, MakeStep(3, 2), simSecondSession_, PROTOCOL_PHASE_UPDATE,
                simMembers_);
            const bool okUpdate = CompleteSubmissions(simFixture_.simRuntime_, simFixture_.simPlatform_,
                updateStart, 2u);
            const size_t completeStart = simFixture_.simPlatform_.SubmissionCount();
            SubmitThreePhaseStage(simFixture_.simRuntime_, MakeStep(3, 3), simSecondSession_, PROTOCOL_PHASE_COMPLETE,
                simMembers_);
            const bool okComplete = CompleteSubmissions(simFixture_.simRuntime_, simFixture_.simPlatform_,
                completeStart, 2u);
            EXPECT_TRUE(simFixture_.simRuntime_.HasCompletedProtocolReceipts());
            simFixture_.simRuntime_.AcknowledgeCompletedProtocolRound(MakeStep(3, 1), simSecondSession_);
            const bool drained = simFixture_.simRuntime_.DeviceResourcesDrained();
            EXPECT_TRUE(drained);
            return {okCheck && okUpdate && okComplete && drained, simSecondSession_ == simFirstSession_ + 1u,
                simFixture_.simPlatform_.SubmissionCount()};
        }

        /** @return Original CHECK step reference for Round 1 completion audit. */
        SimStepRef RoundOneCheckStep() const { return simRoundOneCheck_; }

    private:
        ResourceDomainTestFixture &simFixture_;
        const SimResourceKey &simDomain_;
        const std::vector<SimRadioProtocolMember> &simMembers_;
        const SimStepRef simRoundOneCheck_ {MakeStep(1, 1)};
        const uint32_t simFirstSession_ {1u};
        const uint32_t simSecondSession_ {2u};
        size_t simRoundOneCheckStart_ {0u};
        size_t simRoundOneCompleteStart_ {0u};
    };

    DualSlotProtocolMutexTestFixture driver(fixture, dualDomain, dualMembers);
    SimGuard::ExerciseDualSlotRadioProtocolMutexCompatibility(SimGuard::BehaviorSide::Target, driver);

    EXPECT_EQ(fixture.simRuntime_.SubmittedCommands(), 12u);
    ASSERT_EQ(fixture.simSink_->simNormalResults_.size(), 12u);
    constexpr size_t firstRoundCompletionIndex = 5u;
    const auto &receipt = fixture.simSink_->simNormalResults_[firstRoundCompletionIndex].simCompletedProtocolCheck_;
    EXPECT_EQ(receipt, std::optional<SimStepRef> {driver.RoundOneCheckStep()});
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T01.AtomicGroupAcquirePreventsPartialLockAndDeadlock
// business: P2.2-T01 多硬件资源键原子组申请（全成功或全失败）与乱序并发无死锁互斥
// preconditions: 屏障内注册多物理域（含 Available、Checking、InFlight、Quarantined 混合状态）
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceBarrier::Acquire
// production_source: device/resource/resource_barrier.cpp
// call_chain: SimResourceBarrier::Acquire → SimResourceBarrier::Quarantine → SimResourceBarrier::AcceptRecoveryEvidence → SimResourceBarrier::CancelConfirmedNotSent
// test_doubles: 无；直测 SimResourceBarrier 生产实现
// assertions: 验证空键/重复键/未知键/跨代/Checking/InFlight/Quarantined 均原子拒绝且不部分锁住邻域；逆序多键并发申请不死锁且仅一方获得规范排序的同 fence 租约
// breakpoints: device/resource/resource_barrier.cpp#SimResourceBarrier::Acquire
// coverage_boundary: 进程内单 SimResourceBarrier 实例的原子组准入；跨进程与真实 RIL 共享域归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T01, AtomicGroupAcquirePreventsPartialLockAndDeadlock)
{
    SimResourceBarrier barrier(DEFAULT_RUNTIME_EPOCH);
    const SimResourceKey stackA {"modem-stack-a"};
    const SimResourceKey stackB {"modem-stack-b"};
    const SimResourceKey euiccBus {"euicc-bus-shared"};
    const SimResourceKey checkingDomain {"modem-stack-checking"};
    RegisterDomain(barrier, stackA);
    RegisterDomain(barrier, stackB);
    RegisterDomain(barrier, euiccBus);
    RegisterDomain(barrier, checkingDomain, DEFAULT_RUNTIME_EPOCH, false);

    const SimStepRef requester = MakeStep(10, 1);
    EXPECT_FALSE(barrier.Acquire({}, requester).has_value());
    EXPECT_FALSE(barrier.Acquire({stackA, stackA}, requester).has_value());
    EXPECT_FALSE(barrier.Acquire({stackA, {"unregistered-domain"}}, requester).has_value());
    EXPECT_FALSE(barrier.Acquire({stackA, checkingDomain}, requester).has_value());
    EXPECT_FALSE(barrier.Acquire({stackA}, MakeStep(10, 1, SimRequestOwner::Assignment, FOREIGN_RUNTIME_EPOCH))
        .has_value());
    EXPECT_FALSE(barrier.Acquire({stackA}, MakeStep(0, 1)).has_value());
    EXPECT_FALSE(barrier.Acquire({stackA}, MakeStep(10, 1, SimRequestOwner::Unspecified)).has_value());
    EXPECT_EQ(barrier.ReadState(stackA), SimResourceState::Available);

    // Holding stackB InFlight or Quarantined must reject {stackA, stackB} without locking stackA.
    const auto heldB = barrier.Acquire({stackB}, MakeStep(11, 1));
    ASSERT_TRUE(heldB.has_value());
    EXPECT_FALSE(barrier.Acquire({stackA, stackB}, requester).has_value());
    EXPECT_EQ(barrier.ReadState(stackA), SimResourceState::Available);

    ASSERT_TRUE(barrier.Quarantine(*heldB));
    EXPECT_FALSE(barrier.Acquire({stackA, stackB}, requester).has_value());
    EXPECT_EQ(barrier.ReadState(stackA), SimResourceState::Available);
    ASSERT_TRUE(barrier.AcceptRecoveryEvidence(*heldB,
        {MakeStep(11, 1), SimEffectKnowledge::NotSent, true, true, true}));
    EXPECT_EQ(barrier.ReadState(stackB), SimResourceState::Available);

    // Opposite key orderings across concurrent threads sort canonically so exactly one thread acquires all keys.
    for (uint64_t round = 1; round <= 8; ++round) {
        std::promise<void> startGate;
        std::shared_future<void> begin = startGate.get_future().share();
        const SimStepRef ownerOne = MakeStep(100 + round * 2, 1, SimRequestOwner::Assignment);
        const SimStepRef ownerTwo = MakeStep(101 + round * 2, 1, SimRequestOwner::LocalCard);
        auto workerOne = std::async(std::launch::async, [&] {
            begin.wait();
            return barrier.Acquire({stackA, stackB, euiccBus}, ownerOne);
        });
        auto workerTwo = std::async(std::launch::async, [&] {
            begin.wait();
            return barrier.Acquire({euiccBus, stackB, stackA}, ownerTwo);
        });
        startGate.set_value();
        const auto leaseOne = workerOne.get();
        const auto leaseTwo = workerTwo.get();
        ASSERT_NE(leaseOne.has_value(), leaseTwo.has_value());
        const auto &winner = leaseOne.has_value() ? *leaseOne : *leaseTwo;
        EXPECT_EQ(winner.simResources_, (std::vector<SimResourceKey> {euiccBus, stackA, stackB}));
        EXPECT_EQ(barrier.ReadState(stackA), SimResourceState::InFlight);
        EXPECT_EQ(barrier.ReadState(stackB), SimResourceState::InFlight);
        EXPECT_EQ(barrier.ReadState(euiccBus), SimResourceState::InFlight);
        ASSERT_TRUE(barrier.CancelConfirmedNotSent(winner));
        EXPECT_EQ(barrier.ReadState(stackA), SimResourceState::Available);
        EXPECT_EQ(barrier.ReadState(stackB), SimResourceState::Available);
        EXPECT_EQ(barrier.ReadState(euiccBus), SimResourceState::Available);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T01.FourEndpointDualStackSharedAndIndependentRoutes
// business: P2.2-T01 四端点双栈（含稀疏槽号）、共享物理资源互斥与不同路由独立并发
// preconditions: 槽目录声明稀疏四端点（2 Physical + 2 EuiccCapable）、双栈物理域、共享 eUICC 总线与双待容量池
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivationCapacityAdmission::Admit
// production_source: device/resource/activation_capacity_admission.cpp
// call_chain: SimActivationCapacityAdmission::Admit → SimResourceBarrier::Acquire → SimResourceRadioRuntime::SwitchPrimaryRadio
// test_doubles: FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 验证共享 eUICC 总线跨 Owner 互斥、不同物理栈路由可并发执行、四端点双栈协议按 2 个稀疏路由原生成员发 6 条命令而非 12 条、共享硬件开关池与双待池按真实需求准入
// breakpoints: device/resource/activation_capacity_admission.cpp#SimActivationCapacityAdmission::Admit | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::ReadPrimaryRadioObservation
// coverage_boundary: 受控四端点双栈拓扑与计数容量准入；真实 RIL/HDI 物理域与 eUICC Port 归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T01, FourEndpointDualStackSharedAndIndependentRoutes)
{
    // Four sparse endpoints: two physical cards (0, 2) and two eUICC-capable endpoints (5, 9).
    const SimSlotCatalog catalog({
        {{0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"stack-0"}, SimVisibilityClass::Ordinary, false},
        {{2}, SimEndpointKind::Physical, 1, SimRadioDomainId {"stack-1"}, SimVisibilityClass::Ordinary, false},
        {{5}, SimEndpointKind::EuiccCapable, 0, SimRadioDomainId {"stack-0"}, SimVisibilityClass::Ordinary, true},
        {{9}, SimEndpointKind::EuiccCapable, 1, SimRadioDomainId {"stack-1"}, SimVisibilityClass::Ordinary, true},
    }, {4u, 4u, 4u, 4u, 2u});

    SimResourceBarrier barrier(DEFAULT_RUNTIME_EPOCH);
    const SimResourceKey stackZero {"stack-0-rf"};
    const SimResourceKey stackOne {"stack-1-rf"};
    const SimResourceKey sharedEuiccBus {"euicc-bus-shared"};
    RegisterDomain(barrier, stackZero);
    RegisterDomain(barrier, stackOne);
    RegisterDomain(barrier, sharedEuiccBus);

    // 1. Different owners sharing the same physical eUICC bus are mutually exclusive, while independent stacks proceed.
    const auto euiccOrdinary = barrier.Acquire({sharedEuiccBus}, MakeStep(20, 1, SimRequestOwner::LocalCard));
    ASSERT_TRUE(euiccOrdinary.has_value());
    EXPECT_FALSE(barrier.Acquire({sharedEuiccBus}, MakeStep(21, 1, SimRequestOwner::ShowNumber)).has_value());

    const auto independentStackZero = barrier.Acquire({stackZero}, MakeStep(22, 1, SimRequestOwner::Assignment));
    const auto independentStackOne = barrier.Acquire({stackOne}, MakeStep(23, 1, SimRequestOwner::Assignment));
    ASSERT_TRUE(independentStackZero.has_value());
    ASSERT_TRUE(independentStackOne.has_value());
    EXPECT_TRUE(barrier.CancelConfirmedNotSent(*independentStackZero));
    EXPECT_TRUE(barrier.CancelConfirmedNotSent(*independentStackOne));
    EXPECT_TRUE(barrier.CancelConfirmedNotSent(*euiccOrdinary));

    // 2. Dual-stack radio protocol across sparse routes {2, 9} submits 2x3=6 commands despite 4 catalog endpoints.
    FakeProtocolRadioPlatformPort platform;
    auto sink = std::make_shared<RecordingRadioResultSink>();
    auto dispatch = std::make_shared<FakeInlineRadioOwnerDispatchPort>();
    SimResourceRadioRuntime runtime(barrier, platform, {stackZero, stackOne}, SimResourceRadioRuntime::Mode::Execute);
    runtime.BindResultSink(sink);
    runtime.BindOwnerDispatch(dispatch);

    const std::vector<SimRadioProtocolMember> sparseDualMembers {
        {10u, {2}, 3u, SimRadioProtocolCapability {0, 0x33}},
        {20u, {9}, 5u, SimRadioProtocolCapability {1, 0x44}},
    };
    platform.simObservation_.simRouting_ = SimPrimaryProtocolRouting {20u, sparseDualMembers};
    const auto observed = runtime.ReadPrimaryRadioObservation({9});
    ASSERT_TRUE(observed.simRouting_.has_value());
    EXPECT_EQ(observed.simRouting_->simMembers_, sparseDualMembers);

    SubmitThreePhaseStage(runtime, MakeStep(30, 1), 1u, PROTOCOL_PHASE_CHECK, sparseDualMembers);
    EXPECT_EQ(barrier.ReadState(stackZero), SimResourceState::InFlight);
    EXPECT_EQ(barrier.ReadState(stackOne), SimResourceState::InFlight);
    ASSERT_TRUE(CompleteSubmissions(runtime, platform, 0u, 2u));
    SubmitThreePhaseStage(runtime, MakeStep(30, 2), 1u, PROTOCOL_PHASE_UPDATE, sparseDualMembers);
    ASSERT_TRUE(CompleteSubmissions(runtime, platform, 2u, 2u));
    SubmitThreePhaseStage(runtime, MakeStep(30, 3), 1u, PROTOCOL_PHASE_COMPLETE, sparseDualMembers);
    ASSERT_TRUE(CompleteSubmissions(runtime, platform, 4u, 2u));
    runtime.AcknowledgeCompletedProtocolRound(MakeStep(30, 1), 1u);
    EXPECT_EQ(platform.SubmissionCount(), 6u);
    EXPECT_EQ(barrier.ReadState(stackZero), SimResourceState::Available);
    EXPECT_EQ(barrier.ReadState(stackOne), SimResourceState::Available);

    // 3. Activation capacity enforces shared hardware interface exclusivity (2 vs 5) and dual-stack total limit (2).
    const SimCapacityPoolKey activePool {"active-subscriptions"};
    const SimCapacityPoolKey sharedSwitchPool {"shared-card-switch"};
    const SimCapacityPoolKey portZeroPool {"euicc-port-0"};
    const SimCapacityPoolKey portOnePool {"euicc-port-1"};
    SimActivationCapability capability {
        {{activePool, SimActivationPoolKind::ACTIVE_SUBSCRIPTIONS, 2u},
            {sharedSwitchPool, SimActivationPoolKind::SHARED_INTERFACE, 1u},
            {portZeroPool, SimActivationPoolKind::EUICC_PORT, 1u},
            {portOnePool, SimActivationPoolKind::EUICC_PORT, 1u}},
        {{{0}, {activePool}, false}, {{2}, {activePool, sharedSwitchPool}, false},
            {{5}, {activePool, sharedSwitchPool}, true}, {{9}, {activePool}, true}},
        {{"euicc-chip-0", 0, 11u, {{5}}, {portZeroPool}}, {"euicc-chip-0", 1, 12u, {{9}}, {portOnePool}}},
    };
    SimActivationCapacityAdmission admission(barrier, catalog, capability);
    ASSERT_TRUE(admission.RegisterCapability());
    ASSERT_TRUE(admission.AcceptInitialOccupancy({DEFAULT_RUNTIME_EPOCH, true, {}}));

    const auto admitTwo = admission.Admit({{2}, std::nullopt}, MakeStep(40, 1, SimRequestOwner::Activation));
    ASSERT_EQ(admitTwo.simReason_, SimActivationAdmissionReason::ADMITTED);
    ASSERT_TRUE(admitTwo.simLease_.has_value());

    const auto blockedFive = admission.Admit({{5}, SimVerifiedPortRoute {"euicc-chip-0", 0, 11u}},
        MakeStep(41, 1, SimRequestOwner::Activation));
    EXPECT_EQ(blockedFive.simReason_, SimActivationAdmissionReason::CAPACITY_EXHAUSTED);
    EXPECT_EQ(blockedFive.simLimitingPool_, sharedSwitchPool);

    const auto admitNine = admission.Admit({{9}, SimVerifiedPortRoute {"euicc-chip-0", 1, 12u}},
        MakeStep(42, 1, SimRequestOwner::Activation));
    ASSERT_EQ(admitNine.simReason_, SimActivationAdmissionReason::ADMITTED);
    ASSERT_TRUE(admitNine.simLease_.has_value());

    const auto blockedZero = admission.Admit({{0}, std::nullopt}, MakeStep(43, 1, SimRequestOwner::Activation));
    EXPECT_EQ(blockedZero.simReason_, SimActivationAdmissionReason::CAPACITY_EXHAUSTED);
    EXPECT_EQ(blockedZero.simLimitingPool_, activePool);

    EXPECT_TRUE(barrier.CancelCapacityNotSent(*admitTwo.simLease_));
    EXPECT_TRUE(barrier.CancelCapacityNotSent(*admitNine.simLease_));
    EXPECT_FALSE(admission.HasUnsettledAdmissions());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T01.RejectsForgedExclusivityWithoutEvidence
// business: P2.2-T01 无初始恢复证据、矛盾路由观测与伪造释放证据的严格拒绝
// preconditions: 构造未完成初始检查的物理域、各类矛盾路由观测与不完整/伪造租约释放证据
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceBarrier::AcceptInitialRecoveryEvidence
// production_source: device/resource/resource_barrier.cpp
// call_chain: SimResourceBarrier::AcceptInitialRecoveryEvidence → SimResourceBarrier::Complete → SimResourceBarrier::AcceptRecoveryEvidence → SimResourceRadioRuntime::ReadPrimaryRadioObservation → SimResourceRadioRuntime::SwitchPrimaryRadio
// test_doubles: FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 验证缺少有效初始恢复证据拒绝开放、矛盾路由清空 simRouting_、不匹配路由/成员集拒绝发令、子集键/错 fence/未结束/未复用/已发令取消等伪造释放全部返回 false
// breakpoints: device/resource/resource_barrier.cpp#SimResourceBarrier::AcceptInitialRecoveryEvidence | device/resource/resource_barrier.cpp#SimResourceBarrier::Complete | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::ReadPrimaryRadioObservation
// coverage_boundary: 受控 Host 负控边界验证；真实 RIL/HDI 硬件终止凭据来源归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T01, RejectsForgedExclusivityWithoutEvidence)
{
    SimResourceBarrier barrier(DEFAULT_RUNTIME_EPOCH);
    const SimResourceKey domainA {"domain-a"};
    const SimResourceKey domainB {"domain-b"};
    EXPECT_FALSE(barrier.RegisterForInitialCheck({""}));
    ASSERT_TRUE(barrier.RegisterForInitialCheck(domainA));
    EXPECT_FALSE(barrier.RegisterForInitialCheck(domainA));
    ASSERT_TRUE(barrier.RegisterForInitialCheck(domainB));

    // Startup recovery evidence requires matching epoch, no prior execution, and real resource reuse.
    EXPECT_FALSE(barrier.AcceptInitialRecoveryEvidence(domainA, {FOREIGN_RUNTIME_EPOCH, true, true}));
    EXPECT_FALSE(barrier.AcceptInitialRecoveryEvidence(domainA, {DEFAULT_RUNTIME_EPOCH, false, true}));
    EXPECT_FALSE(barrier.AcceptInitialRecoveryEvidence(domainA, {DEFAULT_RUNTIME_EPOCH, true, false}));
    EXPECT_FALSE(barrier.AcceptInitialRecoveryEvidence({"unknown-domain"}, {DEFAULT_RUNTIME_EPOCH, true, true}));
    EXPECT_EQ(barrier.ReadState(domainA), SimResourceState::Checking);
    EXPECT_FALSE(barrier.Acquire({domainA}, MakeStep(50, 1)).has_value());

    ASSERT_TRUE(barrier.AcceptInitialRecoveryEvidence(domainA, {DEFAULT_RUNTIME_EPOCH, true, true}));
    ASSERT_TRUE(barrier.AcceptInitialRecoveryEvidence(domainB, {DEFAULT_RUNTIME_EPOCH, true, true}));

    // Forged releases (pre-send complete, post-send cancel, subset keys, wrong fence/holder, missing proof) must fail.
    const SimStepRef holder = MakeStep(51, 1);
    const auto groupLease = barrier.Acquire({domainA, domainB}, holder, SimEffectRequirement::VerifyWriteEffect);
    ASSERT_TRUE(groupLease.has_value());
    EXPECT_FALSE(barrier.Complete(*groupLease, {holder, SimEffectKnowledge::ConfirmedApplied, true, true}));

    ASSERT_TRUE(barrier.MarkSent(*groupLease));
    EXPECT_FALSE(barrier.MarkSent(*groupLease));
    EXPECT_FALSE(barrier.CancelConfirmedNotSent(*groupLease));

    SimResourceLease subsetLease = *groupLease;
    subsetLease.simResources_ = {domainA};
    EXPECT_FALSE(barrier.Complete(subsetLease, {holder, SimEffectKnowledge::ConfirmedApplied, true, true}));

    SimResourceLease forgedFence = *groupLease;
    ++forgedFence.simFence_;
    EXPECT_FALSE(barrier.Complete(forgedFence, {holder, SimEffectKnowledge::ConfirmedApplied, true, true}));
    EXPECT_FALSE(barrier.Complete(*groupLease, {MakeStep(52, 1), SimEffectKnowledge::ConfirmedApplied, true, true}));
    EXPECT_FALSE(barrier.Complete(*groupLease, {holder, SimEffectKnowledge::NotSent, true, true}));
    EXPECT_FALSE(barrier.Complete(*groupLease, {holder, SimEffectKnowledge::Unknown, true, true}));
    EXPECT_FALSE(barrier.Complete(*groupLease, {holder, SimEffectKnowledge::ConfirmedApplied, false, true}));
    EXPECT_FALSE(barrier.Complete(*groupLease, {holder, SimEffectKnowledge::ConfirmedApplied, true, false}));
    EXPECT_EQ(barrier.ReadState(domainA), SimResourceState::InFlight);
    EXPECT_EQ(barrier.ReadState(domainB), SimResourceState::InFlight);

    ASSERT_TRUE(barrier.Quarantine(*groupLease));
    EXPECT_FALSE(barrier.AcceptRecoveryEvidence(*groupLease,
        {holder, SimEffectKnowledge::NotSent, true, true, true}));
    EXPECT_FALSE(barrier.AcceptRecoveryEvidence(*groupLease,
        {holder, SimEffectKnowledge::ConfirmedNotApplied, false, true, true}));
    EXPECT_FALSE(barrier.AcceptRecoveryEvidence(*groupLease,
        {holder, SimEffectKnowledge::ConfirmedNotApplied, true, false, true}));
    EXPECT_FALSE(barrier.AcceptRecoveryEvidence(*groupLease,
        {holder, SimEffectKnowledge::ConfirmedNotApplied, true, true, false}));
    ASSERT_TRUE(barrier.AcceptRecoveryEvidence(*groupLease,
        {holder, SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_EQ(barrier.ReadState(domainA), SimResourceState::Available);
    EXPECT_EQ(barrier.ReadState(domainB), SimResourceState::Available);

    // NoBusinessWrite still requires both command-end and reuse evidence even when payload knowledge is Unknown.
    const auto readLease = barrier.Acquire({domainA}, MakeStep(53, 1), SimEffectRequirement::NoBusinessWrite);
    ASSERT_TRUE(readLease.has_value());
    ASSERT_TRUE(barrier.MarkSent(*readLease));
    EXPECT_FALSE(barrier.Complete(*readLease, {MakeStep(53, 1), SimEffectKnowledge::Unknown, true, false}));
    EXPECT_TRUE(barrier.Complete(*readLease, {MakeStep(53, 1), SimEffectKnowledge::Unknown, true, true}));

    // Contradictory platform routing observations must be stripped rather than trusted for exclusive execution.
    FakeProtocolRadioPlatformPort platform;
    auto sink = std::make_shared<RecordingRadioResultSink>();
    auto dispatch = std::make_shared<FakeInlineRadioOwnerDispatchPort>();
    SimResourceRadioRuntime runtime(barrier, platform, {domainA, domainB}, SimResourceRadioRuntime::Mode::Execute);
    runtime.BindResultSink(sink);
    runtime.BindOwnerDispatch(dispatch);

    const std::vector<SimPrimaryProtocolRouting> invalidRoutings {
        {1u, {{1u, {0}, 0u}}},                                         // Zero route revision.
        {1u, {{1u, {-1}, 1u}}},                                        // Negative legacy slot route.
        {1u, {{1u, {0}, 1u}, {1u, {2}, 1u}}},                          // Conflicting native member.
        {1u, {{1u, {0}, 1u}, {2u, {0}, 1u}}},                          // Two native members claiming same route.
        {9u, {{1u, {0}, 1u}, {2u, {2}, 1u}}},                          // Target member missing from member list.
    };
    for (const auto &routing : invalidRoutings) {
        platform.simObservation_.simRouting_ = routing;
        EXPECT_FALSE(runtime.ReadPrimaryRadioObservation({0}).simRouting_.has_value());
    }

    // Mismatched member/target or duplicate member routes are rejected with zero platform handoffs.
    const SimRadioProtocolMember memberZero {1u, {0}, 1u};
    const SimRadioProtocolMember memberTwo {2u, {2}, 1u};
    SimRadioSwitchRequest mismatchedTarget = MakeThreePhaseRequest(MakeStep(54, 1), 1u, PROTOCOL_PHASE_CHECK,
        memberZero, {memberZero, memberTwo});
    mismatchedTarget.simTarget_ = {2};
    EXPECT_EQ(runtime.SwitchPrimaryRadio(mismatchedTarget, ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::ConfirmedNotSent);

    const SimRadioSwitchRequest duplicateRoute = MakeThreePhaseRequest(MakeStep(55, 1), 1u, PROTOCOL_PHASE_CHECK,
        memberZero, {memberZero, {2u, {0}, 1u}});
    EXPECT_EQ(runtime.SwitchPrimaryRadio(duplicateRoute, ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::ConfirmedNotSent);
    EXPECT_EQ(platform.SubmissionCount(), 0u);
    EXPECT_EQ(barrier.ReadState(domainA), SimResourceState::Available);
    EXPECT_EQ(barrier.ReadState(domainB), SimResourceState::Available);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T01.QuarantineAndStopDrainRequireRealTermination
// business: P2.2-T01 多物理域三阶段协议隔离、Stop 封口与完整整轮恢复后 Drain
// preconditions: 四端点稀疏路由的双栈三阶段协议已发出 CHECK，随后收到缺少结束/复用证据的结果并触发 Stop
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate → SimResourceRadioRuntime::RecoverProtocolRound
// test_doubles: FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 验证未证明结束的结果隔离全部物理域并向 Owner 报告 Unknown、Stop 后保持未 Drained 并拒接新请求、残缺恢复被拒、完整整轮恢复释放全部物理域并使 CloseGate 返回 true
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::RecoverProtocolRound
// coverage_boundary: 受控 Host 隔离与排空闭环；真实 RIL/HDI 设备终止事件源归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T01, QuarantineAndStopDrainRequireRealTermination)
{
    const SimResourceKey stackZero {"stack-0-rf"};
    const SimResourceKey stackOne {"stack-1-rf"};
    ResourceDomainTestFixture fixture({stackZero, stackOne});
    const std::vector<SimRadioProtocolMember> sparseMembers {
        {10u, {5}, 2u, SimRadioProtocolCapability {0, 0x11}},
        {20u, {9}, 4u, SimRadioProtocolCapability {1, 0x22}},
    };
    const SimStepRef checkStep = MakeStep(60, 1);

    SubmitThreePhaseStage(fixture.simRuntime_, checkStep, 7u, PROTOCOL_PHASE_CHECK, sparseMembers);
    ASSERT_EQ(fixture.simPlatform_.SubmissionCount(), 2u);

    // An unended result quarantines the whole multi-domain lease and reports Unknown to the Owner.
    const auto unendedResult = MakeDeviceResult(fixture.simPlatform_.SubmissionAt(0),
        SimEffectKnowledge::ConfirmedApplied, false, false, false);
    EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(unendedResult));
    EXPECT_EQ(fixture.simBarrier_.ReadState(stackZero), SimResourceState::Quarantined);
    EXPECT_EQ(fixture.simBarrier_.ReadState(stackOne), SimResourceState::Quarantined);
    ASSERT_EQ(fixture.simSink_->simNormalResults_.size(), 1u);
    EXPECT_EQ(fixture.simSink_->simNormalResults_.front().simEffect_, SimEffectKnowledge::Unknown);

    // Stop seals new admission while keeping the close gate closed until whole-round recovery settles the lease.
    EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {false});
    EXPECT_FALSE(fixture.simRuntime_.DeviceResourcesDrained());
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
        MakeThreePhaseRequest(MakeStep(61, 1), 8u, PROTOCOL_PHASE_CHECK, sparseMembers[0], sparseMembers),
        ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::ConfirmedNotSent);
    EXPECT_EQ(fixture.simPlatform_.SubmissionCount(), 2u);

    const auto closeReceipt = fixture.simRuntime_.ReadCloseReceipt();
    ASSERT_EQ(closeReceipt.simDevice_.size(), 1u);
    EXPECT_TRUE(closeReceipt.simDevice_.front().simQuarantined_);

    // Incomplete or insufficiently evidenced recovery is rejected.
    EXPECT_FALSE(fixture.simRuntime_.RecoverProtocolRound(
        {checkStep, 7u, {sparseMembers[0]}, SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_FALSE(fixture.simRuntime_.RecoverProtocolRound(
        {checkStep, 7u, sparseMembers, SimEffectKnowledge::ConfirmedNotApplied, true, true, false}));
    EXPECT_EQ(fixture.simBarrier_.ReadState(stackZero), SimResourceState::Quarantined);
    EXPECT_EQ(fixture.simBarrier_.ReadState(stackOne), SimResourceState::Quarantined);

    // Complete whole-round recovery (order-independent member permutation) releases all domains and closes Drain.
    const std::vector<SimRadioProtocolMember> permutedMembers {sparseMembers[1], sparseMembers[0]};
    ASSERT_TRUE(fixture.simRuntime_.RecoverProtocolRound(
        {checkStep, 7u, permutedMembers, SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_EQ(fixture.simBarrier_.ReadState(stackZero), SimResourceState::Available);
    EXPECT_EQ(fixture.simBarrier_.ReadState(stackOne), SimResourceState::Available);
    EXPECT_TRUE(fixture.simRuntime_.DeviceResourcesDrained());
    EXPECT_EQ(fixture.simRuntime_.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
    ASSERT_EQ(fixture.simSink_->simRoundRecoveries_.size(), 1u);
    EXPECT_EQ(fixture.simSink_->simRoundRecoveries_.front().simOriginalCheck_, checkStep);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T01.MembersSharingOneCardPortRunOneRoundBesideOtherCards
// business: P2.2-T01 两个槽共用一个物理域时，同一轮协议只占用该域一次，其他卡可同时执行命令
// preconditions: 稀疏四槽 0、2、5、9 各有端口，5 和 9 映射到同一 eUICC 物理域，全部物理域已完成初始检查
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::Acquire → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceBarrier::Complete
// test_doubles: FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 两成员 CHECK 都发出，共用域在三阶段全部成员结束前保持 InFlight，期间同域单卡命令零发令被拒、独立卡命令完成，整轮结束后同域命令可再次发出
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_barrier.cpp#SimResourceBarrier::Acquire
// coverage_boundary: 受控 Host 端口映射。真实 eUICC 端口共享关系与 RIL/HDI 路由归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T01, MembersSharingOneCardPortRunOneRoundBesideOtherCards)
{
    const SimResourceKey cardZero {"card-0"};
    const SimResourceKey cardTwo {"card-2"};
    const SimResourceKey sharedEuicc {"euicc-shared"};
    ResourceDomainTestFixture fixture({cardZero, cardTwo, sharedEuicc},
        {{{0}, cardZero}, {{2}, cardTwo}, {{5}, sharedEuicc}, {{9}, sharedEuicc}});
    auto &runtime = fixture.simRuntime_;
    const auto &platform = fixture.simPlatform_;
    const std::vector<SimRadioProtocolMember> sharedMembers {
        {10u, {5}, 2u, SimRadioProtocolCapability {0, 0x11}},
        {20u, {9}, 4u, SimRadioProtocolCapability {1, 0x22}},
    };

    SubmitThreePhaseStage(runtime, MakeStep(70, 1), 3u, PROTOCOL_PHASE_CHECK, sharedMembers);
    ASSERT_EQ(platform.SubmissionCount(), 2u);
    EXPECT_EQ(fixture.simBarrier_.ReadState(sharedEuicc), SimResourceState::InFlight);
    EXPECT_EQ(fixture.simBarrier_.ReadState(cardZero), SimResourceState::Available);
    EXPECT_EQ(fixture.simBarrier_.ReadState(cardTwo), SimResourceState::Available);

    // Either slot of the shared eUICC is busy, while a card with its own port still completes a command.
    for (const SimSlotId sharedSlot : {SimSlotId {5}, SimSlotId {9}}) {
        EXPECT_EQ(runtime.SwitchPrimaryRadio(MakeSingleCardRequest(MakeStep(71, 1), sharedSlot),
            ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::ConfirmedNotSent);
    }
    EXPECT_EQ(platform.SubmissionCount(), 2u);
    ASSERT_EQ(runtime.SwitchPrimaryRadio(MakeSingleCardRequest(MakeStep(72, 1), {2}), ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::HandoffAccepted);
    EXPECT_EQ(fixture.simBarrier_.ReadState(cardTwo), SimResourceState::InFlight);
    ASSERT_TRUE(CompleteSubmissions(runtime, platform, 2u, 1u));
    EXPECT_EQ(fixture.simBarrier_.ReadState(cardTwo), SimResourceState::Available);

    // The first finished member must not free the domain that the second member still uses, in any phase.
    ASSERT_TRUE(CompleteSubmissions(runtime, platform, 0u, 1u));
    EXPECT_EQ(fixture.simBarrier_.ReadState(sharedEuicc), SimResourceState::InFlight);
    ASSERT_TRUE(CompleteSubmissions(runtime, platform, 1u, 1u));
    SubmitThreePhaseStage(runtime, MakeStep(70, 2), 3u, PROTOCOL_PHASE_UPDATE, sharedMembers);
    ASSERT_TRUE(CompleteSubmissions(runtime, platform, 3u, 2u));
    SubmitThreePhaseStage(runtime, MakeStep(70, 3), 3u, PROTOCOL_PHASE_COMPLETE, sharedMembers);
    ASSERT_TRUE(CompleteSubmissions(runtime, platform, 5u, 1u));
    EXPECT_EQ(fixture.simBarrier_.ReadState(sharedEuicc), SimResourceState::InFlight);
    ASSERT_TRUE(CompleteSubmissions(runtime, platform, 6u, 1u));
    EXPECT_EQ(fixture.simBarrier_.ReadState(sharedEuicc), SimResourceState::Available);
    runtime.AcknowledgeCompletedProtocolRound(MakeStep(70, 1), 3u);

    ASSERT_EQ(runtime.SwitchPrimaryRadio(MakeSingleCardRequest(MakeStep(73, 1), {9}), ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::HandoffAccepted);
    ASSERT_TRUE(CompleteSubmissions(runtime, platform, 7u, 1u));
    EXPECT_EQ(platform.SubmissionCount(), 8u);
    EXPECT_TRUE(runtime.DeviceResourcesDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T01.SharedAndSeparatePortsAreGrantedOrRefusedTogether
// business: P2.2-T01 一轮同时涉及共用域和独立域时整组接纳或整组拒绝，隔离后只由整轮恢复释放
// preconditions: 槽 0、2 各有独立物理域，5 和 9 共用一个物理域，槽 7 没有端口
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::Acquire → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate → SimResourceRadioRuntime::RecoverProtocolRound
// test_doubles: FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 任一域被占用或任一成员无端口时零发令且其他域仍可用，全部可用时三成员占用两个域，结束证据不足时两域同时隔离而槽 2 不受影响，残缺成员恢复被拒、整轮恢复后关闭门控为 true
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::RecoverProtocolRound
// coverage_boundary: 受控 Host 端口映射与合成设备证据。真实设备结束信号归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T01, SharedAndSeparatePortsAreGrantedOrRefusedTogether)
{
    const SimResourceKey cardZero {"card-0"};
    const SimResourceKey cardTwo {"card-2"};
    const SimResourceKey sharedEuicc {"euicc-shared"};
    ResourceDomainTestFixture fixture({cardZero, cardTwo, sharedEuicc},
        {{{0}, cardZero}, {{2}, cardTwo}, {{5}, sharedEuicc}, {{9}, sharedEuicc}});
    auto &runtime = fixture.simRuntime_;
    auto &barrier = fixture.simBarrier_;
    const std::vector<SimRadioProtocolMember> members {{1u, {0}, 1u}, {10u, {5}, 2u}, {20u, {9}, 4u}};
    const auto check = [&members](uint64_t request) {
        return MakeThreePhaseRequest(MakeStep(request, 1), 5u, PROTOCOL_PHASE_CHECK, members[0], members);
    };

    // Whichever domain is held, the round sends nothing and leaves the other domain free.
    for (const auto &[held, other] : {std::pair {sharedEuicc, cardZero}, std::pair {cardZero, sharedEuicc}}) {
        SCOPED_TRACE(held.simVerifiedPhysicalDomain_);
        const auto lease = barrier.Acquire({held}, MakeStep(80, 1, SimRequestOwner::LocalCard));
        ASSERT_TRUE(lease.has_value());
        EXPECT_EQ(runtime.SwitchPrimaryRadio(check(81), ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::ConfirmedNotSent);
        EXPECT_EQ(barrier.ReadState(other), SimResourceState::Available);
        ASSERT_TRUE(barrier.CancelConfirmedNotSent(*lease));
    }
    const std::vector<SimRadioProtocolMember> withoutPort {members[1], members[2], {30u, {7}, 1u}};
    EXPECT_EQ(runtime.SwitchPrimaryRadio(MakeThreePhaseRequest(MakeStep(82, 1), 5u, PROTOCOL_PHASE_CHECK,
        withoutPort[0], withoutPort), ALLOW_RADIO_QUALIFICATION), SimRadioSubmitDisposition::ConfirmedNotSent);
    EXPECT_EQ(barrier.ReadState(sharedEuicc), SimResourceState::Available);
    EXPECT_EQ(fixture.simPlatform_.SubmissionCount(), 0u);

    SubmitThreePhaseStage(runtime, MakeStep(83, 1), 5u, PROTOCOL_PHASE_CHECK, members);
    ASSERT_EQ(fixture.simPlatform_.SubmissionCount(), 3u);
    const auto pending = runtime.ReadCloseReceipt();
    ASSERT_EQ(pending.simDevice_.size(), 1u);
    EXPECT_EQ(pending.simDevice_.front().simLease_.simResources_,
        (std::vector<SimResourceKey> {cardZero, sharedEuicc}));

    // One unended member isolates every domain of the round and nothing else.
    EXPECT_FALSE(runtime.AcceptDeviceResult(MakeDeviceResult(fixture.simPlatform_.SubmissionAt(1),
        SimEffectKnowledge::ConfirmedApplied, false, false, false)));
    EXPECT_EQ(barrier.ReadState(cardZero), SimResourceState::Quarantined);
    EXPECT_EQ(barrier.ReadState(sharedEuicc), SimResourceState::Quarantined);
    EXPECT_EQ(barrier.ReadState(cardTwo), SimResourceState::Available);
    EXPECT_EQ(runtime.StopAcceptingAndObserveCloseGate(), std::optional<bool> {false});

    EXPECT_FALSE(runtime.RecoverProtocolRound({MakeStep(83, 1), 5u, {members[0], members[1]},
        SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_EQ(barrier.ReadState(sharedEuicc), SimResourceState::Quarantined);
    ASSERT_TRUE(runtime.RecoverProtocolRound({MakeStep(83, 1), 5u, members,
        SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_EQ(barrier.ReadState(cardZero), SimResourceState::Available);
    EXPECT_EQ(barrier.ReadState(sharedEuicc), SimResourceState::Available);
    EXPECT_EQ(runtime.StopAcceptingAndObserveCloseGate(), std::optional<bool> {true});
}
} // namespace OHOS::Telephony::MultiSim::Test
