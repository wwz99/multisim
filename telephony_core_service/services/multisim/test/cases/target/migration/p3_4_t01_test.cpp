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
 * Target characterization and migration tests for P3.4-T01 (native member and
 * route freezing, per-member request/route/session recording, protocol member
 * count matching, contradictory route rejection, and LD-20 late activation /
 * radio reply isolation). Exercises SimResourceRadioRuntime, SimResourceBarrier,
 * SimActivationCapacityAdmission, and SimActivationProgress directly with
 * controlled platform and owner dispatch doubles.
 */
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../shared/radio_protocol_member_route_freeze_compatibility_scenario.h"
#include "../account/discovery/topology_test_ports.h"
#include "account/activation/activation_progress.h"
#include "device/resource/activation_capacity_admission.h"
#include "device/resource/resource_barrier.h"
#include "device/resource/resource_radio_runtime.h"
#include "role_assignment/assignment_service.h"
#include "role_assignment/assignment_store_adapter.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch DEFAULT_RUNTIME_EPOCH {16, 1};
constexpr int32_t SERIAL_BASE_OFFSET = 100;

const SimRadioSendQualification ALLOW_RADIO_QUALIFICATION = [](const SimRadioPermissionRegistration &permit) {
    const std::atomic<bool> ownerStopping {false};
    return permit(ownerStopping);
};

/**
 * @brief Builds a correlated request step for Device native member and route freeze tests.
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
 * @brief Registers a physical resource domain and transitions it to Available.
 * @param[in,out] barrier Device barrier owning the physical domain state machine.
 * @param[in] key Non-empty verified physical-domain key.
 * @param[in] epoch Runtime generation for initial recovery evidence.
 */
void RegisterDomain(SimResourceBarrier &barrier, const SimResourceKey &key,
    SimRuntimeEpoch epoch = DEFAULT_RUNTIME_EPOCH)
{
    ASSERT_TRUE(barrier.RegisterForInitialCheck(key));
    ASSERT_TRUE(barrier.AcceptInitialRecoveryEvidence(key, {epoch, true, true}));
}

/**
 * @brief Records radio step, late evidence, and whole-round recovery deliveries for assertions.
 */
class RecordingRadioResultSink final : public SimRadioResultSink {
public:
    /** @brief Records one normal radio step delivery from SimResourceRadioRuntime. */
    void AcceptRadioStep(const SimRadioSwitchResult &result) override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simNormalResults_.push_back(result);
    }

    /** @brief Records one late reconciliation delivery for a quarantined command. */
    void AcceptLateRadioEvidence(const SimRadioSwitchResult &result) override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simLateResults_.push_back(result);
    }

    /** @brief Records one whole-round recovery delivery for a three-phase session. */
    void ForwardRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &recovery) override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simRoundRecoveries_.push_back(recovery);
    }

    /** @return Thread-safe count of normal step deliveries. */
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
 * @brief Executes posted owner callbacks synchronously while reporting drained quiescence.
 */
class FakeInlineRadioOwnerDispatchPort final : public SimRadioOwnerDispatchPort {
public:
    /** @brief Runs the posted task inline and reports proven queue admission. */
    SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
    {
        if (task) {
            task();
        }
        return {SimRadioOwnerTaskDisposition::Queued};
    }

    /** @brief Reports owner callback quiescence for close-gate verification. */
    std::optional<bool> RadioOwnerCallbacksDrained() const override
    {
        return true;
    }
};

/**
 * @brief Controllable radio platform double recording handoffs and supplying synthetic observations.
 */
class FakeMemberRouteRadioPlatformPort final : public SimRadioPlatformPort {
public:
    /** @brief Captures one accepted submission token, transport serial, and request snapshot. */
    struct SubmissionRecord {
        /** Opaque runtime-local transport token passed to SubmitPrimaryRadio. */
        uint64_t simToken_;
        /** Deterministic platform transport serial assigned to this handoff. */
        int32_t simSerial_;
        /** Correlated request snapshot submitted to the platform boundary. */
        SimRadioSwitchRequest simRequest_;
    };

    /** @brief Returns the configured observation with simSlot_ set to the queried route. */
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        SimPrimaryRadioObservation observed = simObservation_;
        observed.simSlot_ = slot;
        return observed;
    }

    /** @brief Evaluates the one-use send permit and records accepted handoffs with unique serials. */
    SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &request, uint64_t transportToken,
        const SimRadioSendPermit &permit) override
    {
        if (!permit()) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        std::lock_guard<std::mutex> guard(simMutex_);
        const int32_t serial = SERIAL_BASE_OFFSET + static_cast<int32_t>(transportToken);
        simSubmissions_.push_back({transportToken, serial, request});
        return {SimRadioSubmitDisposition::HandoffAccepted, serial};
    }

    /** @brief Records legacy sense-switch termination forwarding. */
    void EndLegacySenseSwitch(const SimStepRef &owner, const SimRadioDomainId &domain) override
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simEndedSwitches_.emplace_back(owner, domain);
    }

    /** @return Thread-safe count of accepted platform submissions. */
    size_t SubmissionCount() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simSubmissions_.size();
    }

    /** @return Copy of one recorded submission by zero-based index. */
    SubmissionRecord SubmissionAt(size_t index) const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simSubmissions_.at(index);
    }

    /** @brief Replaces the raw observation returned to ReadPrimaryRadioObservation. */
    void SetObservation(const SimPrimaryRadioObservation &observation)
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        simObservation_ = observation;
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
 * @param[in] roundMembers Complete frozen member set participating in the round.
 * @param[in] expectedBinding Optional binding revision bound to this command.
 * @param[in] domain Radio domain tag carried on the request.
 * @return A fully populated SimRadioSwitchRequest for ThreePhaseProtocol mode.
 */
SimRadioSwitchRequest MakeThreePhaseRequest(const SimStepRef &step, uint32_t session, uint32_t phase,
    const SimRadioProtocolMember &member, const std::vector<SimRadioProtocolMember> &roundMembers,
    std::optional<SimBindingRef> expectedBinding = std::nullopt,
    const SimRadioDomainId &domain = {"protocol-domain"})
{
    SimRadioSwitchRequest request {
        step,
        member.simRoute_,
        domain,
        SimPrimarySwitchMode::ThreePhaseProtocol,
        expectedBinding,
        session,
        phase,
        static_cast<uint32_t>(roundMembers.size()),
        member,
        std::nullopt,
        roundMembers,
    };
    if (member.simCapability_) {
        const auto status = phase == PROTOCOL_PHASE_COMPLETE ?
            SimRadioProtocolStatus::Success : SimRadioProtocolStatus::None;
        request.simPayload_ = SimRadioProtocolPayload {*member.simCapability_, status};
    }
    return request;
}

/**
 * @brief Builds a dedicated (non-three-phase) Primary radio command request.
 * @param[in] step Original step identity.
 * @param[in] target Target slot route.
 * @param[in] session Session identifier bound to the request.
 * @param[in] expectedBinding Optional binding revision bound to the request.
 * @return A populated SimRadioSwitchRequest for WithoutModemRestart mode.
 */
SimRadioSwitchRequest MakeDedicatedRequest(const SimStepRef &step, SimSlotId target, uint32_t session,
    std::optional<SimBindingRef> expectedBinding = std::nullopt)
{
    return {step, target, SimRadioDomainId {"dedicated-domain"}, SimPrimarySwitchMode::WithoutModemRestart,
        expectedBinding, session, 0u, 1u, std::nullopt, std::nullopt, {}};
}

/**
 * @brief Builds a correlated device result for one recorded platform submission.
 * @param[in] submission Recorded platform handoff supplying token, serial, and original request.
 * @param[in] effect Observed device effect knowledge.
 * @param[in] commandEnded True when the command has ended on the device.
 * @param[in] reusable True when physical resource reuse is proved.
 * @param[in] stateVerified True when current device state has been verified.
 * @param[in] legacyResult Legacy result code carried by the reply.
 * @param[in] isNotify True for UPDATE NOTIFY shape; defaults to true iff submission phase is UPDATE.
 * @return A correlated SimRadioDeviceResult ready for AcceptDeviceResult.
 */
SimRadioDeviceResult MakeDeviceResult(const FakeMemberRouteRadioPlatformPort::SubmissionRecord &submission,
    SimEffectKnowledge effect, bool commandEnded = true, bool reusable = true, bool stateVerified = true,
    int32_t legacyResult = 0, std::optional<bool> isNotify = std::nullopt)
{
    const auto &req = submission.simRequest_;
    const bool notify = isNotify.value_or(req.UsesThreePhaseProtocol() && req.simPhase_ == PROTOCOL_PHASE_UPDATE);
    return {
        submission.simToken_,
        {
            req.simStep_,
            req.simTarget_,
            req.simExpectedBinding_,
            req.simProtocolSession_,
            req.simPhase_,
            notify,
            effect,
            legacyResult,
        },
        commandEnded,
        reusable,
        stateVerified,
        notify ? std::nullopt : std::optional<int32_t>(submission.simSerial_),
    };
}

/**
 * @brief Owns a SimResourceBarrier, SimResourceRadioRuntime, and controlled ports for one test.
 */
class MemberRouteFreezeTestFixture final {
public:
    /**
     * @brief Creates a runtime bound to the supplied physical domains and opens them to Available.
     * @param[in] domains Complete physical resource set required by Primary commands on this runtime.
     */
    explicit MemberRouteFreezeTestFixture(std::vector<SimResourceKey> domains)
        : simBarrier_(DEFAULT_RUNTIME_EPOCH),
          simDomains_(std::move(domains)),
          simSink_(std::make_shared<RecordingRadioResultSink>()),
          simDispatch_(std::make_shared<FakeInlineRadioOwnerDispatchPort>()),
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
    FakeMemberRouteRadioPlatformPort simPlatform_;
    /** Recording sink capturing owner deliveries. */
    std::shared_ptr<RecordingRadioResultSink> simSink_;
    /** Inline owner dispatcher reporting drained quiescence. */
    std::shared_ptr<FakeInlineRadioOwnerDispatchPort> simDispatch_;
    /** Target radio runtime under test. */
    SimResourceRadioRuntime simRuntime_;
};
/**
 * @brief Verifies the runtime still rejects a changed member list between CHECK and UPDATE.
 * @param[in] domain Physical domain shared by both members.
 * @param[in] members Original member and capability snapshots.
 */
void ExpectChangedMembersRejected(const SimResourceKey &domain, const std::vector<SimRadioProtocolMember> &members)
{
    MemberRouteFreezeTestFixture probe({domain});
    const auto check = MakeStep(1u, 1u);
    constexpr uint32_t session = 1u;
    for (const auto &member : members) {
        ASSERT_EQ(probe.simRuntime_.SwitchPrimaryRadio(
            MakeThreePhaseRequest(check, session, PROTOCOL_PHASE_CHECK, member, members), ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
    }
    ASSERT_EQ(probe.simPlatform_.SubmissionCount(), members.size());
    for (size_t index = 0; index < members.size(); ++index) {
        ASSERT_TRUE(probe.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(probe.simPlatform_.SubmissionAt(index), SimEffectKnowledge::ConfirmedApplied)));
    }

    auto changed = members;
    ++changed.back().simRouteRevision_;
    EXPECT_EQ(probe.simRuntime_.SwitchPrimaryRadio(
        MakeThreePhaseRequest(MakeStep(1u, 2u), session, PROTOCOL_PHASE_UPDATE, changed.front(), changed),
        ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::HandoffUnknown) << "FROZEN_MEMBER_MUTATION_ADMITTED";
    EXPECT_EQ(probe.simPlatform_.SubmissionCount(), members.size());

    probe.simRuntime_.EndLegacySenseSwitch(check, {"protocol-domain"});
    EXPECT_TRUE(probe.simRuntime_.RecoverProtocolRound(
        {check, session, members, SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_TRUE(probe.simRuntime_.StopAcceptingAndObserveDrained());
}

/** @brief Observes Device deliveries and forwards them unchanged to the real Assignment owner. */
class RecordingAssignmentRadioResultSink final : public SimRadioResultSink {
public:
    /** @brief Borrows the live recorder and Assignment owner for the duration of the switch. */
    RecordingAssignmentRadioResultSink(RecordingRadioResultSink &recorded, SimAssignmentService &assignment)
        : simRecorded_(recorded), simAssignment_(assignment) {}

    /** @brief Records the Device delivery before handing it to Assignment. */
    void AcceptRadioStep(const SimRadioSwitchResult &result) override
    {
        simRecorded_.AcceptRadioStep(result);
        simAssignment_.AcceptRadioStep(result);
    }

    /** @brief Records and forwards a late Device result without changing its correlation. */
    void AcceptLateRadioEvidence(const SimRadioSwitchResult &result) override
    {
        simRecorded_.AcceptLateRadioEvidence(result);
        simAssignment_.AcceptLateRadioEvidence(result);
    }

    /** @brief Records and forwards the original whole-round recovery evidence. */
    void ForwardRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &recovery) override
    {
        simRecorded_.ForwardRadioProtocolRoundRecovery(recovery);
        simAssignment_.ForwardRadioProtocolRoundRecovery(recovery);
    }

private:
    RecordingRadioResultSink &simRecorded_;
    SimAssignmentService &simAssignment_;
};

/**
 * @brief Drives a real Assignment switch and observes the commands emitted through Device.
 *
 * Delivers one platform reply per step. The Assignment owner advances phases and builds every payload.
 */
class DualSlotAssignmentTestFixture final : public SimGuard::RadioProtocolMemberRouteFreezeScenarioDriver {
public:
    /** @brief Borrows a live Host fixture, its Assignment owner, completion recorder, and original routing. */
    DualSlotAssignmentTestFixture(MemberRouteFreezeTestFixture &fixture, SimAssignmentService &assignment,
        const RecordingLegacyIntCompletionPort &completion, SimBindingRef target,
        const std::vector<SimRadioProtocolMember> &members)
        : simFixture_(fixture), simAssignment_(assignment), simCompletion_(completion),
          simTarget_(target), simMembers_(members)
    {}

    /** @brief Starts the switch and takes the session from its actual CHECK submissions. */
    SimGuard::RadioProtocolMemberPhaseObservation StartRoundCheck() override
    {
        simAssignment_.StartPrimarySwitch(Command(simTarget_));
        const auto receipt = simFixture_.simRuntime_.ReadCloseReceipt();
        EXPECT_EQ(receipt.simDevice_.size(), 1u);
        if (receipt.simDevice_.size() == 1u) {
            EXPECT_EQ(receipt.simDevice_.front().simMembers_, simMembers_);
            EXPECT_EQ(receipt.simDevice_.front().simTransmissions_.size(), simMembers_.size());
            simSession_ = receipt.simDevice_.front().simProtocolSession_;
        }
        return ObserveStage(0u, PROTOCOL_PHASE_CHECK);
    }

    /** @brief Delivers one CHECK reply and observes whether UPDATE was withheld. */
    SimGuard::RadioProtocolPartialMemberObservation DeliverPartialCheckMemberReply() override
    {
        return DeliverPartial(0u, 2u);
    }

    /** @brief Delivers the remaining CHECK reply and observes the owner-issued UPDATE. */
    SimGuard::RadioProtocolMemberPhaseObservation DeliverFinalCheckMemberReply() override
    {
        DeliverReply(1u);
        return ObserveStage(2u, PROTOCOL_PHASE_UPDATE);
    }

    /** @brief Delivers one UPDATE notification and observes whether COMPLETE was withheld. */
    SimGuard::RadioProtocolPartialMemberObservation DeliverPartialUpdateMemberNotify() override
    {
        return DeliverPartial(2u, 4u);
    }

    /** @brief Delivers the remaining UPDATE notification and observes the owner-issued COMPLETE. */
    SimGuard::RadioProtocolMemberPhaseObservation DeliverFinalUpdateMemberNotify() override
    {
        DeliverReply(3u);
        return ObserveStage(4u, PROTOCOL_PHASE_COMPLETE);
    }

    /** @brief Delivers one COMPLETE reply and checks that the original round remains in flight. */
    SimGuard::RadioProtocolPartialMemberObservation DeliverPartialCompleteMemberReply() override
    {
        return DeliverPartial(4u, 6u);
    }

    /** @brief Reads the production COMPLETE payload and checks that a late duplicate adds no effects. */
    SimGuard::RadioProtocolMemberFreezeFinishObservation DeliverFinalCompleteAndLateDuplicate() override
    {
        DeliverReply(5u);
        const bool succeeded = simCompletion_.simResults_ == std::vector<int32_t> {0} &&
            simFixture_.simBarrier_.ReadState(simFixture_.simDomains_.front()) == SimResourceState::Available &&
            !simFixture_.simRuntime_.HasCompletedProtocolReceipts();
        const bool swapRequested = CompletePayloadsSwapCapabilities();
        const size_t rejectsBefore = simFixture_.simRuntime_.RejectedStaleResults();
        if (simFixture_.simPlatform_.SubmissionCount() < 6u) {
            return {succeeded, swapRequested, false, simFixture_.simPlatform_.SubmissionCount()};
        }
        const bool duplicateAccepted = simFixture_.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(simFixture_.simPlatform_.SubmissionAt(4u), SimEffectKnowledge::ConfirmedApplied));
        const bool isolated = !duplicateAccepted &&
            simFixture_.simRuntime_.RejectedStaleResults() == rejectsBefore + 1u &&
            simCompletion_.simResults_ == std::vector<int32_t> {0};
        return {succeeded, swapRequested, isolated, simFixture_.simPlatform_.SubmissionCount()};
    }

private:
    /** @brief Delivers the correlated device reply for one recorded command. */
    void DeliverReply(size_t index)
    {
        ASSERT_LT(index, simFixture_.simPlatform_.SubmissionCount());
        EXPECT_TRUE(simFixture_.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(simFixture_.simPlatform_.SubmissionAt(index), SimEffectKnowledge::ConfirmedApplied)));
    }

    /** @brief Delivers one reply and reports whether the phase and the original completion were held. */
    SimGuard::RadioProtocolPartialMemberObservation DeliverPartial(size_t index, size_t expectedCount)
    {
        DeliverReply(index);
        const size_t count = simFixture_.simPlatform_.SubmissionCount();
        const bool held = count == expectedCount && simFixture_.simSink_->NormalCount() == index &&
            simCompletion_.simResults_.empty() &&
            simFixture_.simBarrier_.ReadState(simFixture_.simDomains_.front()) == SimResourceState::InFlight;
        return {held, count};
    }

    /** @brief Reads the platform handoffs to verify both routes, phase, and original session. */
    SimGuard::RadioProtocolMemberPhaseObservation ObserveStage(size_t beginIndex, uint32_t expectedPhase) const
    {
        const size_t count = simFixture_.simPlatform_.SubmissionCount();
        if (count < beginIndex + simMembers_.size()) {
            return {count, false, false};
        }
        const auto first = simFixture_.simPlatform_.SubmissionAt(beginIndex).simRequest_;
        const auto second = simFixture_.simPlatform_.SubmissionAt(beginIndex + 1u).simRequest_;
        const bool dualRoutes = first.simMember_ == simMembers_[0] && second.simMember_ == simMembers_[1] &&
            first.simTarget_ == simMembers_[0].simRoute_ && second.simTarget_ == simMembers_[1].simRoute_ &&
            first.simPhase_ == expectedPhase && second.simPhase_ == expectedPhase;
        const bool sameSession = simSession_ != 0u && first.simProtocolSession_ == simSession_ &&
            second.simProtocolSession_ == simSession_;
        return {count, dualRoutes, sameSession};
    }

    /** @brief Confirms that the two successful COMPLETE commands carried one another's original capability. */
    bool CompletePayloadsSwapCapabilities() const
    {
        constexpr size_t firstComplete = 4u;
        if (simFixture_.simPlatform_.SubmissionCount() < firstComplete + simMembers_.size()) {
            return false;
        }
        const auto first = simFixture_.simPlatform_.SubmissionAt(firstComplete).simRequest_;
        const auto second = simFixture_.simPlatform_.SubmissionAt(firstComplete + 1u).simRequest_;
        return first.simPayload_ && second.simPayload_ && simMembers_[0].simCapability_ &&
            simMembers_[1].simCapability_ &&
            first.simPayload_->simStatus_ == SimRadioProtocolStatus::Success &&
            second.simPayload_->simStatus_ == SimRadioProtocolStatus::Success &&
            first.simPayload_->simCapability_ == *simMembers_[1].simCapability_ &&
            second.simPayload_->simCapability_ == *simMembers_[0].simCapability_;
    }

    MemberRouteFreezeTestFixture &simFixture_;
    SimAssignmentService &simAssignment_;
    const RecordingLegacyIntCompletionPort &simCompletion_;
    const SimBindingRef simTarget_;
    const std::vector<SimRadioProtocolMember> &simMembers_;
    uint32_t simSession_ {0};
};

/**
 * @brief Exercises one real Primary switch with more configured slots than native protocol members.
 *
 * The inline dispatcher finishes each callback before the next observation. Each run owns its Device
 * and parameters, and keeps both the forwarding sink and Assignment alive until the round drains.
 */
class SparseRadioRoundTestScenario final {
public:
    /** Selects an early CHECK rejection or a separate UPDATE error preceding the member's NOTIFY. */
    enum class Failure { NONE, CHECK, UPDATE_ACK };

    /**
     * @brief Starts a new switch, replaces the platform observation and closes the original round.
     * @param[in] failure Error to deliver on the original transport, or NONE for a successful switch.
     * @note The shared Assignment instance owns its retry identity. The fixture supplies no retry scheduler.
     */
    void Run(Failure failure)
    {
        const SimSlotCatalog catalog({
            {{0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"main"}, SimVisibilityClass::Ordinary, false},
            {{2}, SimEndpointKind::Physical, 1, SimRadioDomainId {"other"}, SimVisibilityClass::Ordinary, false},
            {{5}, SimEndpointKind::EuiccCapable, 2, SimRadioDomainId {"peer"}, SimVisibilityClass::Ordinary, false},
            {{9}, SimEndpointKind::EuiccCapable, 3, SimRadioDomainId {"target"}, SimVisibilityClass::Ordinary, false},
            {{14}, SimEndpointKind::EuiccCapable, 4, SimRadioDomainId {"extra"}, SimVisibilityClass::Ordinary, false}},
            {5, 5, 5, 5, 3});
        StubRejectingAccountStore accounts;
        SimTopologyService topology(catalog, accounts, DEFAULT_RUNTIME_EPOCH);
        ASSERT_TRUE(BindAccount(topology, {0}, {101}, "8900000000000000101"));
        const auto target = BindAccount(topology, {9}, {607}, "8900000000000000607");
        ASSERT_TRUE(target);
        FakeAssignmentParameterPort parameters;
        SimAssignmentStoreAdapter store(parameters);
        RecordingAssignmentOutputPort output;
        const auto assignment = std::make_shared<SimAssignmentService>(catalog, store, simFixture_.simRuntime_,
            output, topology, simCompletion_, DEFAULT_RUNTIME_EPOCH,
            SimAssignmentService::SimPrimarySwitchScope::ExistingBranches);
        const auto sink = std::make_shared<RecordingAssignmentRadioResultSink>(*simFixture_.simSink_, *assignment);
        simFixture_.simRuntime_.BindResultSink(sink);

        simFixture_.simPlatform_.SetObservation({{9}, 7, false, false, 1u, true,
            SimPrimaryProtocolRouting {73u, simMembers_}});
        const auto request = assignment->StartPrimarySwitch(Command(*target));
        ASSERT_EQ(simFixture_.simPlatform_.SubmissionCount(), simMembers_.size());
        const auto check = simFixture_.simPlatform_.SubmissionAt(0).simRequest_;
        ASSERT_EQ(check.simStep_.simRequest_, request);
        ASSERT_NE(check.simProtocolSession_, 0u);
        // The adapter stores the uppercase SHA-256 of the synthetic target ICCID before CHECK.
        const std::string targetDigest = "1A364C53003CCA03D5949E7667F2E7F28B94EC841C9DB26EA9E671E4CC960254";
        EXPECT_EQ(parameters.simValues_[kPrimary], "9");
        EXPECT_EQ(parameters.simValues_[kIccid], targetDigest);

        // A newer observation loses the peer and changes the target route revision during CHECK.
        auto changedTarget = simMembers_[1];
        ++changedTarget.simRouteRevision_;
        simFixture_.simPlatform_.SetObservation({{9}, 7, false, false, 2u, true,
            SimPrimaryProtocolRouting {73u, {changedTarget, simMembers_[2]}}});
        ASSERT_NO_FATAL_FAILURE(ExercisePhase(check, *target, PROTOCOL_PHASE_CHECK, failure));
        if (failure != Failure::CHECK) {
            ASSERT_NO_FATAL_FAILURE(ExercisePhase(check, *target, PROTOCOL_PHASE_UPDATE, failure));
        }
        ASSERT_NO_FATAL_FAILURE(ExercisePhase(check, *target, PROTOCOL_PHASE_COMPLETE, failure));
        const int32_t expected = failure == Failure::NONE ? 0 : LEGACY_PRIMARY_DEVICE_FAILURE;
        EXPECT_EQ(simCompletion_.simResults_, std::vector<int32_t> {expected});
        EXPECT_EQ(parameters.simValues_[kPrimary], failure == Failure::NONE ? "9" : "0");
        EXPECT_EQ(parameters.simValues_[kIccid], failure == Failure::NONE ? targetDigest : "previous");
        // Close retry-ready work only after checking the caller's original result and parameter projection.
        EXPECT_TRUE(assignment->StopAcceptingAndCancelScheduledRetries());
        EXPECT_FALSE(simFixture_.simRuntime_.HasCompletedProtocolReceipts());
        EXPECT_EQ(simFixture_.simBarrier_.ReadState(simDomain_), SimResourceState::Available);
        EXPECT_TRUE(simFixture_.simRuntime_.StopAcceptingAndObserveDrained());
    }

private:
    /**
     * @brief Publishes a stored account at its actual slot independently of its sparse subscription ID.
     * @param[in,out] topology Borrowed owner of the assembled slots and accepted bindings.
     * @param[in] slot Physical or eUICC endpoint observed by the Host.
     * @param[in] subscription Identity returned by the store.
     * @param[in] iccid Synthetic card identity copied into both account views.
     * @return The accepted binding or no value if assembly or discovery fails.
     */
    std::optional<SimBindingRef> BindAccount(SimTopologyService &topology, SimSlotId slot,
        SimSubscriptionId subscription, const std::string &iccid)
    {
        if (!topology.AcceptSlotAssembly(slot, true)) {
            return std::nullopt;
        }
        auto account = Account(subscription, iccid);
        account.simCurrent_->simLegacyPosition_ = slot;
        account.simHistorical_->simLegacyPosition_ = slot;
        return topology.AcceptStoredDiscovery({{DEFAULT_RUNTIME_EPOCH, {slot, "USIM"}, 1u}, 1u, iccid},
            account, Stored(subscription));
    }

    /**
     * @brief Checks every command against the original CHECK and waits for all distinct members in reverse order.
     * @param[in] check Copy of the first command kept across inline phase changes.
     * @param[in] target Original account binding expected only on the target member.
     * @param[in] phase Expected command phase.
     * @param[in] failure Failure mode determining the expected COMPLETE payload and reply sequence.
     */
    void ExercisePhase(const SimRadioSwitchRequest &check, const SimBindingRef &target, uint32_t phase, Failure failure)
    {
        const size_t begin = simFixture_.simSink_->NormalCount();
        const size_t end = begin + simMembers_.size();
        ASSERT_EQ(simFixture_.simPlatform_.SubmissionCount(), end);
        const auto receipt = simFixture_.simRuntime_.ReadCloseReceipt();
        ASSERT_EQ(receipt.simDevice_.size(), 1u);
        const auto &work = receipt.simDevice_.front();
        EXPECT_EQ(work.simLease_.simHolder_, check.simStep_);
        EXPECT_EQ(work.simMembers_, simMembers_);
        EXPECT_EQ(work.simProtocolSession_, check.simProtocolSession_);
        EXPECT_EQ(work.simTransmissions_.size(), simMembers_.size());
        for (size_t index = 0; index < simMembers_.size(); ++index) {
            const auto sent = simFixture_.simPlatform_.SubmissionAt(begin + index);
            const auto &command = sent.simRequest_;
            const auto &tokens = work.simTransmissions_;
            EXPECT_EQ(std::count(tokens.begin(), tokens.end(), sent.simToken_), 1);
            EXPECT_EQ(command.simStep_, work.simCurrent_);
            EXPECT_EQ(command.simStep_.simRequest_, check.simStep_.simRequest_);
            EXPECT_EQ(command.simProtocolSession_, check.simProtocolSession_);
            EXPECT_EQ(command.simPhase_, phase);
            EXPECT_EQ(command.simMemberCount_, simMembers_.size());
            EXPECT_EQ(command.simRoundMembers_, simMembers_);
            EXPECT_EQ(command.simMember_, simMembers_[index]);
            EXPECT_EQ(command.simTarget_, simMembers_[index].simRoute_);
            EXPECT_EQ(command.simExpectedBinding_, index == 1u ? std::make_optional(target) : std::nullopt);
            EXPECT_EQ(simFixture_.simRuntime_.ReadTransportSerial(sent.simToken_), sent.simSerial_);
            ASSERT_NO_FATAL_FAILURE(CheckPayload(command, index, failure));
        }
        ASSERT_NO_FATAL_FAILURE(DeliverReplies(begin, end, phase, failure));

        // Inline dispatch has returned. Match each delivery to its original handoff independently of reply order.
        const auto &results = simFixture_.simSink_->simNormalResults_;
        ASSERT_EQ(results.size(), end);
        for (size_t index = begin; index < end; ++index) {
            const auto sent = simFixture_.simPlatform_.SubmissionAt(index);
            const auto result = std::find_if(results.begin() + begin, results.end(), [&](const auto &candidate) {
                return candidate.simMemberSlot_ == sent.simRequest_.simTarget_;
            });
            ASSERT_NE(result, results.end());
            EXPECT_EQ(result->simStep_, sent.simRequest_.simStep_);
            EXPECT_EQ(result->simExpectedBinding_, sent.simRequest_.simExpectedBinding_);
            EXPECT_EQ(result->simProtocolSession_, check.simProtocolSession_);
            EXPECT_EQ(result->simPhase_, phase);
            if (phase == PROTOCOL_PHASE_UPDATE) {
                EXPECT_TRUE(result->simNotify_);
                EXPECT_EQ(result->simLegacyResult_, failure == Failure::UPDATE_ACK && index == begin ? -1 : 0);
            }
        }
    }

    /**
     * @brief Checks the peer's unchanged capability and the main and target payloads, including rollback.
     * @param[in] command Captured member request for this phase.
     * @param[in] index Position in the original peer, target, main order.
     * @param[in] failure Round outcome used to distinguish the two COMPLETE payloads.
     */
    void CheckPayload(const SimRadioSwitchRequest &command, size_t index, Failure failure) const
    {
        ASSERT_TRUE(command.simPayload_);
        const bool complete = command.simPhase_ == PROTOCOL_PHASE_COMPLETE;
        const auto status = failure == Failure::NONE ? SimRadioProtocolStatus::Success : SimRadioProtocolStatus::Fail;
        EXPECT_EQ(command.simPayload_->simStatus_, complete ? status : SimRadioProtocolStatus::None);
        const bool exchange = command.simPhase_ == PROTOCOL_PHASE_UPDATE || (complete && failure == Failure::NONE);
        constexpr size_t exchangedOrder[] {0u, 2u, 1u};
        const size_t source = exchange ? exchangedOrder[index] : index;
        EXPECT_EQ(command.simPayload_->simCapability_, *simMembers_[source].simCapability_);
    }

    /**
     * @brief Injects wrong and repeated results while withholding the peer's final reply.
     * @param[in] begin First handoff in this phase.
     * @param[in] end Exclusive end of this phase's handoffs.
     * @param[in] phase Expected phase for deciding the shape of the response.
     * @param[in] failure Error to inject before the final member completes.
     */
    void DeliverReplies(size_t begin, size_t end, uint32_t phase, Failure failure)
    {
        auto &runtime = simFixture_.simRuntime_;
        const auto peer = simFixture_.simPlatform_.SubmissionAt(begin);
        auto wrongRequest = MakeDeviceResult(peer, SimEffectKnowledge::ConfirmedApplied);
        ++wrongRequest.simResult_.simStep_.simRequest_.simValue_;
        EXPECT_FALSE(runtime.AcceptDeviceResult(wrongRequest));

        // A separate error ACK retains the peer's failure but cannot stand in for its notification.
        if (phase == PROTOCOL_PHASE_UPDATE && failure == Failure::UPDATE_ACK) {
            auto ack = MakeDeviceResult(peer, SimEffectKnowledge::Rejected);
            ack.simResult_.simNotify_ = false;
            ack.simResult_.simLegacyResult_ = -1;
            ack.simTransportSerial_ = peer.simSerial_;
            ASSERT_TRUE(runtime.AcceptDeviceResult(ack));
            EXPECT_FALSE(runtime.AcceptDeviceResult(ack));
        }
        for (size_t next = end; next > begin; --next) {
            const auto sent = simFixture_.simPlatform_.SubmissionAt(next - 1u);
            auto reply = MakeDeviceResult(sent, SimEffectKnowledge::ConfirmedApplied);
            if (phase == PROTOCOL_PHASE_CHECK && failure == Failure::CHECK && next == end) {
                reply.simResult_.simEffect_ = SimEffectKnowledge::Rejected;
                reply.simResult_.simLegacyResult_ = -1;
            }
            EXPECT_EQ(simFixture_.simSink_->NormalCount(), begin);
            EXPECT_EQ(simFixture_.simPlatform_.SubmissionCount(), end);
            EXPECT_TRUE(simCompletion_.simResults_.empty());
            EXPECT_EQ(simFixture_.simBarrier_.ReadState(simDomain_), SimResourceState::InFlight);
            ASSERT_TRUE(runtime.AcceptDeviceResult(reply));
            EXPECT_FALSE(runtime.AcceptDeviceResult(reply));
        }
        EXPECT_EQ(simFixture_.simSink_->NormalCount(), end);
        if (phase == PROTOCOL_PHASE_COMPLETE) {
            EXPECT_EQ(simFixture_.simPlatform_.SubmissionCount(), end);
        }
    }

    // The peer has no account. Neither ordered slot indices nor subscriptions identify protocol members.
    const std::vector<SimRadioProtocolMember> simMembers_ {
        {41u, {5}, 19u, SimRadioProtocolCapability {3, 0x33}},
        {73u, {9}, 23u, SimRadioProtocolCapability {7, 0x77}},
        {12u, {0}, 31u, SimRadioProtocolCapability {0, 0x11}},
    };
    const SimResourceKey simDomain_ {"sparse-protocol"};
    MemberRouteFreezeTestFixture simFixture_ {{simDomain_}};
    RecordingLegacyIntCompletionPort simCompletion_;
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP34T01.PreservesCharacterizedBehavior
// business: P3.4-T01 通过 Assignment 和 Device 运行双槽三阶段协议，与 Legacy 对照成员、会话及映射交换
// preconditions: 两个已绑定账户，所有协议成员共享同一物理域，平台与设备回执受控
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch → SimAssignmentService::BuildProtocolRequests → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyIntCompletionPort → SimLegacyIntCompletionPort
// assertions: 各阶段由收到全员回执的生产链路推进，成功 COMPLETE 命令的两个载荷交换原生 Modem 能力，迟到重复回执不触发新命令或完成
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch | role_assignment/assignment_service.cpp#SimAssignmentService::BuildProtocolRequests | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult
// coverage_boundary: Target Host 从生产 COMPLETE 载荷可观察到交换意图；Legacy 从控制器读映射，真实硬件映射回读仍需产品联验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP34T01, PreservesCharacterizedBehavior)
{
    const SimResourceKey dualDomain {"dual-slot-member-freeze-domain"};
    const std::vector<SimRadioProtocolMember> dualMembers {
        {0u, {0}, 1u, SimRadioProtocolCapability {0, 0x11}},
        {1u, {1}, 1u, SimRadioProtocolCapability {1, 0x22}},
    };
    MemberRouteFreezeTestFixture fixture({dualDomain});
    fixture.simPlatform_.SetObservation(
        {{1}, 1, false, false, 1u, true, SimPrimaryProtocolRouting {1u, dualMembers}});
    const SimSlotCatalog catalog({
        {{0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"modem-0"}, SimVisibilityClass::Ordinary, false},
        {{1}, SimEndpointKind::Physical, 1, SimRadioDomainId {"modem-1"}, SimVisibilityClass::Ordinary, false}},
        {2, 2, 2, 2, 2});
    StubRejectingAccountStore accountStore;
    SimTopologyService topology(catalog, accountStore, DEFAULT_RUNTIME_EPOCH);
    ASSERT_TRUE(topology.AcceptSlotAssembly({0}, true));
    ASSERT_TRUE(topology.AcceptSlotAssembly({1}, true));
    const std::string firstIccid = "8900000000000000000";
    const std::string secondIccid = "8900000000000000001";
    ASSERT_TRUE(topology.AcceptStoredDiscovery(
        {{DEFAULT_RUNTIME_EPOCH, {{0}, "USIM"}, 1u}, 1u, firstIccid},
        Account({0}, firstIccid), Stored({0})));
    const auto target = topology.AcceptStoredDiscovery(
        {{DEFAULT_RUNTIME_EPOCH, {{1}, "USIM"}, 2u}, 2u, secondIccid},
        Account({1}, secondIccid), Stored({1}));
    ASSERT_TRUE(target);

    FakeAssignmentParameterPort parameters;
    SimAssignmentStoreAdapter store(parameters);
    RecordingAssignmentOutputPort output;
    RecordingLegacyIntCompletionPort completion;
    const auto assignment = std::make_shared<SimAssignmentService>(catalog, store, fixture.simRuntime_, output,
        topology, completion, DEFAULT_RUNTIME_EPOCH, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches);
    const auto radioResults = std::make_shared<RecordingAssignmentRadioResultSink>(*fixture.simSink_, *assignment);
    fixture.simRuntime_.BindResultSink(radioResults);
    DualSlotAssignmentTestFixture driver(fixture, *assignment, completion, *target, dualMembers);
    SimGuard::ExerciseRadioProtocolMemberRouteFreezeCompatibility(SimGuard::BehaviorSide::Target, driver);
    RecordProperty("behavior_observation_sources",
        R"({"round1-finished/result-and-map":"SimAssignmentService::BuildProtocolRequests COMPLETE payload"})");
    EXPECT_TRUE(fixture.simRuntime_.StopAcceptingAndObserveDrained());
    ASSERT_NO_FATAL_FAILURE(ExpectChangedMembersRejected(dualDomain, dualMembers));
}

/** @brief Keeps a peer on its own modem while the original target and main exchange capabilities. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP34T01.SparseNativeMembersKeepOriginalRoutesThroughComplete
// business: P3.4-T01 后续观察变化时按 CHECK 冻结的原生成员完成协议切换
// preconditions: 五个配置端点、两个稀疏订阅、三个原生成员共享物理域，CHECK 后平台观察变化
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch → SimAssignmentService::BuildProtocolRequests → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyIntCompletionPort → SimLegacyIntCompletionPort
// assertions: 各阶段按原请求、路由版本和会话向三成员各发一次，仅主与目标交换能力，逆序回包全部到齐才推进
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch | role_assignment/assignment_service.cpp#SimAssignmentService::BuildProtocolRequests | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult
// coverage_boundary: Host 观察交接载荷、回执与参数，真实路由和 Modem 状态由产品回读验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP34T01, SparseNativeMembersKeepOriginalRoutesThroughComplete)
{
    SparseRadioRoundTestScenario scenario;
    scenario.Run(SparseRadioRoundTestScenario::Failure::NONE);
}

/** @brief Checks that a rejected CHECK skips UPDATE and preserves every original capability. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP34T01.FailedCheckCompletesWithFrozenCapabilities
// business: P3.4-T01 CHECK 失败时按原始能力完成全部成员的失败收尾
// preconditions: 五个配置端点、两个稀疏订阅、三个原生成员共享物理域，CHECK 后平台观察变化
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch → SimAssignmentService::BuildProtocolRequests → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyIntCompletionPort → SimLegacyIntCompletionPort
// assertions: 部分回执不提前推进，CHECK 收齐后跳过 UPDATE，三成员收到旧能力和失败状态，恢复原主槽及 ICCID
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch | role_assignment/assignment_service.cpp#SimAssignmentService::BuildProtocolRequests | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult
// coverage_boundary: Host 观察交接载荷、回执与参数，真实路由和 Modem 状态由产品回读验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP34T01, FailedCheckCompletesWithFrozenCapabilities)
{
    SparseRadioRoundTestScenario scenario;
    scenario.Run(SparseRadioRoundTestScenario::Failure::CHECK);
}

/** @brief Distinguishes an UPDATE error ACK from the final peer notification. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP34T01.UpdateErrorAckStillWaitsForEveryFrozenNotification
// business: P3.4-T01 UPDATE 失败应答与成员通知分别处理
// preconditions: 五个配置端点、两个稀疏订阅、三个原生成员共享物理域，CHECK 后平台观察变化
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch → SimAssignmentService::BuildProtocolRequests → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyIntCompletionPort → SimLegacyIntCompletionPort
// assertions: 错误应答及重复包不能代替该成员的 NOTIFY，通知收齐后用全员原始能力收尾并恢复参数
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch | role_assignment/assignment_service.cpp#SimAssignmentService::BuildProtocolRequests | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult
// coverage_boundary: Host 观察交接载荷、回执与参数，真实路由和 Modem 状态由产品回读验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP34T01, UpdateErrorAckStillWaitsForEveryFrozenNotification)
{
    SparseRadioRoundTestScenario scenario;
    scenario.Run(SparseRadioRoundTestScenario::Failure::UPDATE_ACK);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP34T01.RejectsContradictoryRoutesAndDeduplicatesIdenticalMembers
// business: P3.4-T01 ReadPrimaryRadioObservation 拒绝矛盾原生成员/路由、零代次、负槽号及缺失目标成员，并支持稀疏五端点与完全重复成员去重
// preconditions: 受控平台观察注入各类合法与矛盾路由快照
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::ReadPrimaryRadioObservation
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::ReadPrimaryRadioObservation
// test_doubles: FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 零 routeRevision、负槽号、两原生 ID 共用槽路由、同原生 ID 路由/代次/能力冲突及缺失目标成员均清除 simRouting_；完全重复条目去重；稀疏五端点原样保留
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::ReadPrimaryRadioObservation
// coverage_boundary: 仅覆盖 Host 观察校验与去重边界；真实 RIL/HDI 路由提供者归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP34T01, RejectsContradictoryRoutesAndDeduplicatesIdenticalMembers)
{
    MemberRouteFreezeTestFixture fixture({{"observation-validation-domain"}});

    // 1. Sparse 5-endpoint valid routing with one exact duplicate entry is normalized and preserved.
    const std::vector<SimRadioProtocolMember> sparseFiveMembers {
        {10u, {0}, 3u, SimRadioProtocolCapability {0, 0x10}},
        {20u, {2}, 4u, SimRadioProtocolCapability {1, 0x20}},
        {30u, {7}, 5u, SimRadioProtocolCapability {2, 0x30}},
        {40u, {11}, 6u, SimRadioProtocolCapability {3, 0x40}},
        {50u, {15}, 7u, SimRadioProtocolCapability {4, 0x50}},
    };
    std::vector<SimRadioProtocolMember> withExactDuplicate = sparseFiveMembers;
    withExactDuplicate.push_back(sparseFiveMembers[2]);
    fixture.simPlatform_.SetObservation(
        {{7}, 2, false, false, 9u, true, SimPrimaryProtocolRouting {30u, withExactDuplicate}});
    const auto normalized = fixture.simRuntime_.ReadPrimaryRadioObservation({7});
    ASSERT_TRUE(normalized.simRouting_.has_value());
    EXPECT_EQ(normalized.simRouting_->simTargetMember_, 30u);
    EXPECT_EQ(normalized.simRouting_->simMembers_, sparseFiveMembers);

    // 2. Zero route revision is rejected.
    auto zeroRevision = sparseFiveMembers;
    zeroRevision[1].simRouteRevision_ = 0u;
    fixture.simPlatform_.SetObservation(
        {{7}, 2, false, false, 10u, true, SimPrimaryProtocolRouting {30u, zeroRevision}});
    EXPECT_FALSE(fixture.simRuntime_.ReadPrimaryRadioObservation({7}).simRouting_.has_value());

    // 3. Negative slot route is rejected.
    auto negativeSlot = sparseFiveMembers;
    negativeSlot[3].simRoute_ = {-1};
    fixture.simPlatform_.SetObservation(
        {{7}, 2, false, false, 11u, true, SimPrimaryProtocolRouting {30u, negativeSlot}});
    EXPECT_FALSE(fixture.simRuntime_.ReadPrimaryRadioObservation({7}).simRouting_.has_value());

    // 4. Two distinct native members mapping to the same slot route are rejected.
    auto duplicateRoute = sparseFiveMembers;
    duplicateRoute[4].simRoute_ = duplicateRoute[1].simRoute_;
    fixture.simPlatform_.SetObservation(
        {{7}, 2, false, false, 12u, true, SimPrimaryProtocolRouting {30u, duplicateRoute}});
    EXPECT_FALSE(fixture.simRuntime_.ReadPrimaryRadioObservation({7}).simRouting_.has_value());

    // 5. Same native member repeated with conflicting route revision is rejected.
    auto conflictingRevision = sparseFiveMembers;
    auto modified = sparseFiveMembers[0];
    modified.simRouteRevision_ = 99u;
    conflictingRevision.push_back(modified);
    fixture.simPlatform_.SetObservation(
        {{7}, 2, false, false, 13u, true, SimPrimaryProtocolRouting {30u, conflictingRevision}});
    EXPECT_FALSE(fixture.simRuntime_.ReadPrimaryRadioObservation({7}).simRouting_.has_value());

    // 6. Same native member repeated with conflicting capability is rejected.
    auto conflictingCapability = sparseFiveMembers;
    auto modifiedCap = sparseFiveMembers[0];
    modifiedCap.simCapability_ = SimRadioProtocolCapability {9, 0xFF};
    conflictingCapability.push_back(modifiedCap);
    fixture.simPlatform_.SetObservation(
        {{7}, 2, false, false, 14u, true, SimPrimaryProtocolRouting {30u, conflictingCapability}});
    EXPECT_FALSE(fixture.simRuntime_.ReadPrimaryRadioObservation({7}).simRouting_.has_value());

    // 7. Target native member absent from the declared member set is rejected.
    fixture.simPlatform_.SetObservation(
        {{7}, 2, false, false, 15u, true, SimPrimaryProtocolRouting {999u, sparseFiveMembers}});
    EXPECT_FALSE(fixture.simRuntime_.ReadPrimaryRadioObservation({7}).simRouting_.has_value());

    EXPECT_TRUE(fixture.simRuntime_.StopAcceptingAndObserveDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP34T01.EnforcesProtocolMemberCountAndFreezesNativeMembersAcrossPhases
// business: P3.4-T01 稀疏五成员三阶段协议强制成员数匹配、全阶段冻结原生成员与路由、拒收异常成员与不完整整轮恢复
// preconditions: 五个稀疏槽与非连续原生 ID 共享物理协议域，平台与 Owner 派发端口受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::ReadCloseReceipt → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::EndLegacySenseSwitch → SimResourceRadioRuntime::RecoverProtocolRound
// test_doubles: FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 成员数不匹配、空成员、目标路由不一致、重复原生 ID/槽路由均拒发；五成员 CHECK/UPDATE/COMPLETE 中途篡改成员集、顺序、路由代次或能力均被拒；隔离后不完整或篡改路由的整轮恢复被拒，完整五成员恢复释放资源
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::RecoverProtocolRound
// coverage_boundary: 仅覆盖 Host 稀疏多成员协议冻结与整轮恢复不变量；真实多 Modem RIL 路由归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP34T01, EnforcesProtocolMemberCountAndFreezesNativeMembersAcrossPhases)
{
    const SimResourceKey sharedDomain {"sparse-five-member-protocol-domain"};
    MemberRouteFreezeTestFixture fixture({sharedDomain});
    const std::vector<SimRadioProtocolMember> fiveMembers {
        {101u, {0}, 2u, SimRadioProtocolCapability {0, 0x01}},
        {202u, {2}, 3u, SimRadioProtocolCapability {1, 0x02}},
        {303u, {5}, 4u, SimRadioProtocolCapability {2, 0x04}},
        {404u, {9}, 5u, SimRadioProtocolCapability {3, 0x08}},
        {505u, {14}, 6u, SimRadioProtocolCapability {4, 0x10}},
    };

    const SimStepRef checkStep = MakeStep(10u, 1u);
    const SimStepRef updateStep = MakeStep(10u, 2u);
    const SimStepRef completeStep = MakeStep(10u, 3u);
    constexpr uint32_t session = 7u;

    // 1. Pre-open rejections must all return ConfirmedNotSent with zero platform handoffs.
    auto wrongCount = MakeThreePhaseRequest(checkStep, session, PROTOCOL_PHASE_CHECK, fiveMembers[0], fiveMembers);
    wrongCount.simMemberCount_ = 4u;
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(wrongCount, ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::ConfirmedNotSent);

    auto missingMember = MakeThreePhaseRequest(checkStep, session, PROTOCOL_PHASE_CHECK, fiveMembers[0], fiveMembers);
    missingMember.simMember_.reset();
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(missingMember, ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::ConfirmedNotSent);

    auto routeMismatch = MakeThreePhaseRequest(checkStep, session, PROTOCOL_PHASE_CHECK, fiveMembers[0], fiveMembers);
    routeMismatch.simTarget_ = {99};
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(routeMismatch, ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::ConfirmedNotSent);

    auto duplicateNativeIds = fiveMembers;
    duplicateNativeIds[4].simNativeMember_ = duplicateNativeIds[0].simNativeMember_;
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
        MakeThreePhaseRequest(checkStep, session, PROTOCOL_PHASE_CHECK, duplicateNativeIds[0], duplicateNativeIds),
        ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::ConfirmedNotSent);

    auto duplicateSlots = fiveMembers;
    duplicateSlots[4].simRoute_ = duplicateSlots[1].simRoute_;
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
        MakeThreePhaseRequest(checkStep, session, PROTOCOL_PHASE_CHECK, duplicateSlots[0], duplicateSlots),
        ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::ConfirmedNotSent);

    const SimRadioProtocolMember foreignMember {999u, {20}, 1u, SimRadioProtocolCapability {9, 0x99}};
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
        MakeThreePhaseRequest(checkStep, session, PROTOCOL_PHASE_CHECK, foreignMember, fiveMembers),
        ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::ConfirmedNotSent);

    // Opening directly with UPDATE (without CHECK) is rejected.
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
        MakeThreePhaseRequest(updateStep, session, PROTOCOL_PHASE_UPDATE, fiveMembers[0], fiveMembers),
        ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::ConfirmedNotSent);
    EXPECT_EQ(fixture.simPlatform_.SubmissionCount(), 0u);

    // 2. Admit all 5 frozen CHECK members and verify close receipt captures every member and token.
    for (const auto &member : fiveMembers) {
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
            MakeThreePhaseRequest(checkStep, session, PROTOCOL_PHASE_CHECK, member, fiveMembers),
            ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
    }
    EXPECT_EQ(fixture.simPlatform_.SubmissionCount(), 5u);

    // Duplicate member route in the same phase is rejected with zero extra platform handoffs.
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
        MakeThreePhaseRequest(checkStep, session, PROTOCOL_PHASE_CHECK, fiveMembers[0], fiveMembers),
        ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::HandoffUnknown);
    EXPECT_EQ(fixture.simPlatform_.SubmissionCount(), 5u);

    const auto checkReceipt = fixture.simRuntime_.ReadCloseReceipt();
    ASSERT_EQ(checkReceipt.simDevice_.size(), 1u);
    EXPECT_EQ(checkReceipt.simDevice_[0].simMembers_, fiveMembers);
    EXPECT_EQ(checkReceipt.simDevice_[0].simProtocolSession_, session);
    EXPECT_EQ(checkReceipt.simDevice_[0].simTransmissions_.size(), 5u);

    // 3. Complete CHECK only when all 5 members reply.
    for (size_t idx = 0; idx < 4u; ++idx) {
        EXPECT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(fixture.simPlatform_.SubmissionAt(idx), SimEffectKnowledge::ConfirmedApplied)));
        EXPECT_EQ(fixture.simSink_->NormalCount(), 0u);
    }
    EXPECT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
        MakeDeviceResult(fixture.simPlatform_.SubmissionAt(4u), SimEffectKnowledge::ConfirmedApplied)));
    EXPECT_EQ(fixture.simSink_->NormalCount(), 5u);

    // 4. UPDATE rejects mutated route revision, mutated capability, or reordered member vector.
    auto alteredRevision = fiveMembers;
    alteredRevision[2].simRouteRevision_ = 99u;
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
        MakeThreePhaseRequest(updateStep, session, PROTOCOL_PHASE_UPDATE, alteredRevision[0], alteredRevision),
        ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::HandoffUnknown);

    auto alteredCapability = fiveMembers;
    alteredCapability[2].simCapability_ = SimRadioProtocolCapability {2, 0x40};
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
        MakeThreePhaseRequest(updateStep, session, PROTOCOL_PHASE_UPDATE, alteredCapability[0], alteredCapability),
        ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::HandoffUnknown);

    auto reordered = fiveMembers;
    std::swap(reordered[0], reordered[1]);
    EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
        MakeThreePhaseRequest(updateStep, session, PROTOCOL_PHASE_UPDATE, reordered[0], reordered),
        ALLOW_RADIO_QUALIFICATION),
        SimRadioSubmitDisposition::HandoffUnknown);
    EXPECT_EQ(fixture.simPlatform_.SubmissionCount(), 5u);

    // Valid frozen UPDATE for all 5 members succeeds.
    for (const auto &member : fiveMembers) {
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
            MakeThreePhaseRequest(updateStep, session, PROTOCOL_PHASE_UPDATE, member, fiveMembers),
            ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
    }
    EXPECT_EQ(fixture.simPlatform_.SubmissionCount(), 10u);

    for (size_t idx = 5u; idx < 10u; ++idx) {
        EXPECT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(fixture.simPlatform_.SubmissionAt(idx), SimEffectKnowledge::ConfirmedApplied)));
    }
    EXPECT_EQ(fixture.simSink_->NormalCount(), 10u);

    // 5. Submit 2 of 5 COMPLETE members, then quarantine via EndLegacySenseSwitch and test whole-round recovery.
    for (size_t idx = 0; idx < 2u; ++idx) {
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
            MakeThreePhaseRequest(completeStep, session, PROTOCOL_PHASE_COMPLETE, fiveMembers[idx], fiveMembers),
            ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
    }
    fixture.simRuntime_.EndLegacySenseSwitch(checkStep, {"protocol-domain"});
    EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::Quarantined);

    // Partial 4-member recovery and mutated-revision recovery must both be refused.
    std::vector<SimRadioProtocolMember> partialMembers(fiveMembers.begin(), fiveMembers.begin() + 4);
    EXPECT_FALSE(fixture.simRuntime_.RecoverProtocolRound(
        {checkStep, session, partialMembers, SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_FALSE(fixture.simRuntime_.RecoverProtocolRound(
        {checkStep, session, alteredRevision, SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::Quarantined);

    // Complete 5-member permutation recovery releases the quarantined physical domain cleanly.
    EXPECT_TRUE(fixture.simRuntime_.RecoverProtocolRound(
        {checkStep, session, reordered, SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_EQ(fixture.simBarrier_.ReadState(sharedDomain), SimResourceState::Available);
    EXPECT_EQ(fixture.simSink_->RoundRecoveryCount(), 1u);
    EXPECT_TRUE(fixture.simRuntime_.StopAcceptingAndObserveDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP34T01.PerMemberRecordsRequestRouteSessionAndIsolatesCrossMemberReplies
// business: P3.4-T01 逐成员传输记录独立关联 token/serial/binding/route/session，拒收跨成员路由、错序号、错绑定与错阶段回包
// preconditions: 三成员稀疏协议轮次已提交 CHECK，每个成员持有不同 BindingRef 与 transport serial
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::AcceptDeviceResult
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::ReadTransportSerial → SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::AcknowledgeCompletedProtocolRound
// test_doubles: FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: ReadTransportSerial 按成员返回对应序号并在收口后清理；跨成员槽路由、错 serial、错 binding、错 session、错 phase 及非法 NOTIFY 回包全部被拒并递增 RejectedStaleResults
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::ReadTransportSerial
// coverage_boundary: 仅覆盖 Host 逐成员回包关联与隔离；真实 RIL serial 映射归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP34T01, PerMemberRecordsRequestRouteSessionAndIsolatesCrossMemberReplies)
{
    const SimResourceKey domain {"per-member-correlation-domain"};
    MemberRouteFreezeTestFixture fixture({domain});
    const std::vector<SimRadioProtocolMember> threeMembers {
        {11u, {0}, 1u, SimRadioProtocolCapability {0, 0x11}},
        {22u, {3}, 2u, SimRadioProtocolCapability {1, 0x22}},
        {33u, {8}, 3u, SimRadioProtocolCapability {2, 0x33}},
    };
    const std::vector<SimBindingRef> bindings {
        {SimSubscriptionId {101}, {0}, 1u},
        {SimSubscriptionId {202}, {3}, 2u},
        {SimSubscriptionId {303}, {8}, 3u},
    };
    const SimStepRef checkStep = MakeStep(20u, 1u);
    constexpr uint32_t session = 4u;

    for (size_t idx = 0; idx < threeMembers.size(); ++idx) {
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
            MakeThreePhaseRequest(checkStep, session, PROTOCOL_PHASE_CHECK, threeMembers[idx], threeMembers,
                bindings[idx]),
            ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
    }
    ASSERT_EQ(fixture.simPlatform_.SubmissionCount(), 3u);

    for (size_t idx = 0; idx < 3u; ++idx) {
        const auto sub = fixture.simPlatform_.SubmissionAt(idx);
        EXPECT_EQ(fixture.simRuntime_.ReadTransportSerial(sub.simToken_), sub.simSerial_);
    }

    const auto memberZeroSub = fixture.simPlatform_.SubmissionAt(0u);
    const auto memberOneSub = fixture.simPlatform_.SubmissionAt(1u);
    const size_t baseRejects = fixture.simRuntime_.RejectedStaleResults();

    // 1. Cross-member slot route on member 0's token is rejected.
    auto wrongRoute = MakeDeviceResult(memberZeroSub, SimEffectKnowledge::ConfirmedApplied);
    wrongRoute.simResult_.simMemberSlot_ = threeMembers[1].simRoute_;
    EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(wrongRoute));

    // 2. Cross-member transport serial on member 0's token is rejected.
    auto wrongSerial = MakeDeviceResult(memberZeroSub, SimEffectKnowledge::ConfirmedApplied);
    wrongSerial.simTransportSerial_ = memberOneSub.simSerial_;
    EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(wrongSerial));

    // 3. Stale binding revision on member 0's token is rejected.
    auto wrongBinding = MakeDeviceResult(memberZeroSub, SimEffectKnowledge::ConfirmedApplied);
    wrongBinding.simResult_.simExpectedBinding_ = SimBindingRef {SimSubscriptionId {101}, {0}, 99u};
    EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(wrongBinding));

    // 4. Wrong protocol session on member 0's token is rejected.
    auto wrongSession = MakeDeviceResult(memberZeroSub, SimEffectKnowledge::ConfirmedApplied);
    wrongSession.simResult_.simProtocolSession_ = session + 1u;
    EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(wrongSession));

    // 5. Wrong phase and unexpected NOTIFY on CHECK token are rejected.
    auto wrongPhase = MakeDeviceResult(memberZeroSub, SimEffectKnowledge::ConfirmedApplied);
    wrongPhase.simResult_.simPhase_ = PROTOCOL_PHASE_UPDATE;
    EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(wrongPhase));

    auto wrongNotify = MakeDeviceResult(memberZeroSub, SimEffectKnowledge::ConfirmedApplied, true, true, true, 0, true);
    EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(wrongNotify));

    EXPECT_EQ(fixture.simRuntime_.RejectedStaleResults(), baseRejects + 6u);
    EXPECT_EQ(fixture.simSink_->NormalCount(), 0u);

    // Exact correlated replies for all 3 members succeed and retire their transport serial entries.
    for (size_t idx = 0; idx < 3u; ++idx) {
        const auto sub = fixture.simPlatform_.SubmissionAt(idx);
        EXPECT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(sub, SimEffectKnowledge::ConfirmedApplied)));
        EXPECT_FALSE(fixture.simRuntime_.ReadTransportSerial(sub.simToken_).has_value());
    }
    EXPECT_EQ(fixture.simSink_->NormalCount(), 3u);

    // Finish round directly via COMPLETE (e.g. failure/complete path) and verify clean drain.
    const SimStepRef completeStep = MakeStep(20u, 2u);
    for (size_t idx = 0; idx < threeMembers.size(); ++idx) {
        EXPECT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
            MakeThreePhaseRequest(completeStep, session, PROTOCOL_PHASE_COMPLETE, threeMembers[idx], threeMembers,
                bindings[idx]),
            ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
    }
    for (size_t idx = 3u; idx < 6u; ++idx) {
        EXPECT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(fixture.simPlatform_.SubmissionAt(idx), SimEffectKnowledge::ConfirmedApplied)));
    }
    fixture.simRuntime_.AcknowledgeCompletedProtocolRound(checkStep, session);
    EXPECT_TRUE(fixture.simRuntime_.StopAcceptingAndObserveDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP34T01.LateActivationAndCommandRepliesDoNotPolluteNextOperation
// business: P3.4-T01 LD-20 晚到激活与无线命令应答只结清原请求，绝不唤醒、释放或污染下一次激活与后继命令（含多线程竞态验证）
// preconditions: 五端点（2pSIM+3eSIM）稀疏槽位容量准入、SimActivationProgress 与 SimResourceRadioRuntime 初始化完成
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivationCapacityAdmission::Admit
// production_source: device/resource/activation_capacity_admission.cpp
// call_chain: SimActivationCapacityAdmission::Admit → SimResourceBarrier::SettleCapacity → SimActivationProgress::Accept → SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: 激活 1 超时后其晚到回执无法结清激活 2 的容量租约与进度，也无法污染后续激活 3；命令 1 晚到或错 serial 回包并发注入时绝不污染命令 2 且最终完全排空
// breakpoints: device/resource/activation_capacity_admission.cpp#SimActivationCapacityAdmission::Admit | device/resource/resource_barrier.cpp#SimResourceBarrier::SettleCapacity | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult
// coverage_boundary: 仅覆盖 Host 侧 Device 容量准入、进度与 Radio 运行时晚回隔离及 TSan 竞态；真实 RIL SetActiveSim 通道归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP34T01, LateActivationAndCommandRepliesDoNotPolluteNextOperation)
{
    // Part A: LD-20 isolation across SimActivationCapacityAdmission + SimResourceBarrier + SimActivationProgress
    // using a sparse 5-endpoint (2 pSIM + 3 eSIM) capability topology.
    {
        SimSlotCatalog catalog({
            {{0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"radio-0"}, SimVisibilityClass::Ordinary, true},
            {{2}, SimEndpointKind::Physical, 1, SimRadioDomainId {"radio-1"}, SimVisibilityClass::Ordinary, true},
            {{5}, SimEndpointKind::EuiccCapable, 2, SimRadioDomainId {"radio-2"}, SimVisibilityClass::Ordinary, true},
            {{9}, SimEndpointKind::EuiccCapable, 3, SimRadioDomainId {"radio-3"}, SimVisibilityClass::Ordinary, true},
            {{14}, SimEndpointKind::EuiccCapable, 4, SimRadioDomainId {"radio-4"}, SimVisibilityClass::Ordinary, true},
        }, {5u, 5u, 5u, 5u, 5u});

        const SimCapacityPoolKey activePool {"active-subscriptions"};
        const SimCapacityPoolKey portPoolA {"euicc-port-a"};
        const SimCapacityPoolKey portPoolB {"euicc-port-b"};
        SimActivationCapability capability {
            {
                {activePool, SimActivationPoolKind::ACTIVE_SUBSCRIPTIONS, 2u},
                {portPoolA, SimActivationPoolKind::EUICC_PORT, 1u},
                {portPoolB, SimActivationPoolKind::EUICC_PORT, 1u},
            },
            {
                {{0}, {activePool}, false},
                {{2}, {activePool}, false},
                {{5}, {activePool}, true},
                {{9}, {activePool}, true},
                {{14}, {activePool}, true},
            },
            {
                {"euicc-domain-0", 0, 1u, {{5}, {9}}, {portPoolA}},
                {"euicc-domain-1", 1, 1u, {{14}}, {portPoolB}},
            },
        };

        SimResourceBarrier barrier(DEFAULT_RUNTIME_EPOCH);
        SimActivationCapacityAdmission admission(barrier, catalog, capability);
        ASSERT_TRUE(admission.RegisterCapability());
        ASSERT_TRUE(admission.AcceptInitialOccupancy({DEFAULT_RUNTIME_EPOCH, true, {}}));

        SimActivationProgress progress(DEFAULT_RUNTIME_EPOCH);
        const SimStepRef actOne = MakeStep(101u, 1u, SimRequestOwner::Activation);
        const SimStepRef actTwo = MakeStep(102u, 1u, SimRequestOwner::Activation);
        const SimStepRef actThree = MakeStep(103u, 1u, SimRequestOwner::Activation);
        const SimSessionRef sessionOne {DEFAULT_RUNTIME_EPOCH, {{0}, "psim-app-0"}, 1u};
        const SimSessionRef sessionTwo {DEFAULT_RUNTIME_EPOCH, {{5}, "esim-app-5"}, 1u};
        const SimSessionRef sessionThree {DEFAULT_RUNTIME_EPOCH, {{0}, "psim-app-0"}, 2u};

        const SimActivationCandidate candSlotZero {{0}, std::nullopt};
        const SimActivationCandidate candSlotFive {{5}, SimVerifiedPortRoute {"euicc-domain-0", 0, 1u}};

        // Activation #1 on slot 0 is admitted, sent, then times out with Unknown effect (unit stays reserved).
        const auto decisionOne = admission.Admit(candSlotZero, actOne);
        ASSERT_EQ(decisionOne.simReason_, SimActivationAdmissionReason::ADMITTED);
        ASSERT_TRUE(decisionOne.simLease_.has_value());
        ASSERT_TRUE(barrier.MarkCapacitySent(*decisionOne.simLease_));

        const auto prepOne = progress.Prepare({actOne, {0}, sessionOne, SimSubscriptionId {11}, true});
        ASSERT_TRUE(prepOne.has_value());
        ASSERT_TRUE(progress.Begin(*prepOne));
        EXPECT_TRUE(progress.ReadLegacy({0}));

        EXPECT_EQ(barrier.SettleCapacity(*decisionOne.simLease_,
            {actOne, SimEffectKnowledge::Unknown, false}), SimCapacitySettlement::UNRESOLVED);
        // Timed-out Activation #1 still holds its unit in-flight; a competing request on slot 0 is blocked.
        EXPECT_EQ(admission.Admit(candSlotZero, actThree).simReason_, SimActivationAdmissionReason::ALREADY_IN_FLIGHT);

        // Activation #2 on sparse eSIM slot 5 is admitted independently and waits for its device reply.
        const auto decisionTwo = admission.Admit(candSlotFive, actTwo);
        ASSERT_EQ(decisionTwo.simReason_, SimActivationAdmissionReason::ADMITTED);
        ASSERT_TRUE(decisionTwo.simLease_.has_value());
        ASSERT_TRUE(barrier.MarkCapacitySent(*decisionTwo.simLease_));

        const auto prepTwo = progress.Prepare({actTwo, {5}, sessionTwo, SimSubscriptionId {55}, true});
        ASSERT_TRUE(prepTwo.has_value());
        ASSERT_TRUE(progress.Begin(*prepTwo));
        EXPECT_TRUE(progress.ReadLegacy({5}));

        // Late reply carrying Activation #1's identity CANNOT settle Activation #2's capacity lease or progress.
        EXPECT_FALSE(barrier.SettleCapacity(*decisionTwo.simLease_,
            {actOne, SimEffectKnowledge::ConfirmedApplied, true}).has_value());
        EXPECT_FALSE(progress.Accept(actOne, sessionTwo, false));
        EXPECT_TRUE(progress.ReadLegacy({5}));

        // Settling Activation #1 with its own lease as ConfirmedNotApplied closes ONLY Activation #1.
        EXPECT_EQ(barrier.SettleCapacity(*decisionOne.simLease_,
            {actOne, SimEffectKnowledge::ConfirmedNotApplied, true}), SimCapacitySettlement::RELEASED);
        EXPECT_TRUE(progress.Accept(actOne, sessionOne, false));
        EXPECT_FALSE(progress.ReadLegacy({0}));
        // Activation #2 on slot 5 remains completely untouched and in-flight.
        EXPECT_TRUE(progress.ReadLegacy({5}));

        // Activation #3 starts on slot 0 with a new session generation; duplicate late reply from #1 is rejected.
        const auto decisionThree = admission.Admit(candSlotZero, actThree);
        ASSERT_EQ(decisionThree.simReason_, SimActivationAdmissionReason::ADMITTED);
        ASSERT_TRUE(decisionThree.simLease_.has_value());
        ASSERT_TRUE(barrier.MarkCapacitySent(*decisionThree.simLease_));

        const auto prepThree = progress.Prepare({actThree, {0}, sessionThree, SimSubscriptionId {11}, true});
        ASSERT_TRUE(prepThree.has_value());
        ASSERT_TRUE(progress.Begin(*prepThree));

        EXPECT_FALSE(barrier.SettleCapacity(*decisionOne.simLease_,
            {actOne, SimEffectKnowledge::ConfirmedApplied, true}).has_value());
        EXPECT_FALSE(barrier.SettleCapacity(*decisionThree.simLease_,
            {actOne, SimEffectKnowledge::ConfirmedApplied, true}).has_value());
        EXPECT_FALSE(progress.Accept(actOne, sessionOne, false));
        EXPECT_FALSE(progress.Accept(actThree, sessionOne, false));
        EXPECT_TRUE(progress.ReadLegacy({0}));

        // Each active request (#2 and #3) settles independently only on its own correlated reply.
        EXPECT_EQ(barrier.SettleCapacity(*decisionTwo.simLease_,
            {actTwo, SimEffectKnowledge::ConfirmedApplied, true}), SimCapacitySettlement::HELD);
        EXPECT_TRUE(progress.Accept(actTwo, sessionTwo, false));
        EXPECT_EQ(barrier.SettleCapacity(*decisionThree.simLease_,
            {actThree, SimEffectKnowledge::ConfirmedApplied, true}), SimCapacitySettlement::HELD);
        EXPECT_TRUE(progress.Accept(actThree, sessionThree, false));
        EXPECT_FALSE(progress.ReadLegacy({0}));
        EXPECT_FALSE(progress.ReadLegacy({5}));
    }

    // Part B + C: LD-20 isolation on SimResourceRadioRuntime under sequential and concurrent late-reply races.
    {
        const SimResourceKey radioDomain {"ld20-late-reply-isolation-domain"};
        MemberRouteFreezeTestFixture fixture({radioDomain});

        // Command #1 on slot 0 is submitted, quarantined by timeout, then recovered cleanly.
        const SimStepRef cmdOne = MakeStep(201u, 1u);
        ASSERT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
            MakeDedicatedRequest(cmdOne, {0}, 1u), ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
        const auto subOne = fixture.simPlatform_.SubmissionAt(0u);
        fixture.simRuntime_.EndLegacySenseSwitch(cmdOne, {"dedicated-domain"});
        ASSERT_EQ(fixture.simBarrier_.ReadState(radioDomain), SimResourceState::Quarantined);
        ASSERT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(subOne, SimEffectKnowledge::ConfirmedNotApplied, true, true, true)));
        ASSERT_EQ(fixture.simBarrier_.ReadState(radioDomain), SimResourceState::Available);
        ASSERT_EQ(fixture.simSink_->LateCount(), 1u);

        // Command #2 on sparse slot 5 starts and remains in-flight while late replies from Command #1 race in.
        const SimStepRef cmdTwo = MakeStep(202u, 1u);
        ASSERT_EQ(fixture.simRuntime_.SwitchPrimaryRadio(
            MakeDedicatedRequest(cmdTwo, {5}, 2u), ALLOW_RADIO_QUALIFICATION),
            SimRadioSubmitDisposition::HandoffAccepted);
        const auto subTwo = fixture.simPlatform_.SubmissionAt(1u);

        std::atomic<bool> stopNoise {false};
        std::promise<void> firstNoiseDone;
        auto noiseReady = firstNoiseDone.get_future();
        auto lateReplyNoise = std::async(std::launch::async, [&] {
            size_t rejected = 0u;
            bool signaled = false;
            while (!stopNoise.load(std::memory_order_acquire) || !signaled) {
                // Late duplicate for retired token #1 must never wake or complete Command #2.
                EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(
                    MakeDeviceResult(subOne, SimEffectKnowledge::ConfirmedApplied, true, true, true)));
                // Command #1's serial delivered on Command #2's token must also be rejected.
                auto forgedSerial = MakeDeviceResult(subTwo, SimEffectKnowledge::Rejected, true, true, true, -1);
                forgedSerial.simTransportSerial_ = subOne.simSerial_;
                EXPECT_FALSE(fixture.simRuntime_.AcceptDeviceResult(forgedSerial));
                rejected += 2u;
                if (!signaled) {
                    signaled = true;
                    firstNoiseDone.set_value();
                }
                if (rejected >= 20u) {
                    break;
                }
            }
            return rejected;
        });

        // Wait until at least one wave of late replies has raced against in-flight Command #2.
        noiseReady.wait();
        // Command #2 remains undisturbed until its own correlated reply arrives.
        EXPECT_EQ(fixture.simSink_->NormalCount(), 0u);
        EXPECT_EQ(fixture.simBarrier_.ReadState(radioDomain), SimResourceState::InFlight);
        EXPECT_TRUE(fixture.simRuntime_.AcceptDeviceResult(
            MakeDeviceResult(subTwo, SimEffectKnowledge::ConfirmedApplied, true, true, true)));
        stopNoise.store(true, std::memory_order_release);
        EXPECT_GE(lateReplyNoise.get(), 2u);

        ASSERT_EQ(fixture.simSink_->NormalCount(), 1u);
        EXPECT_EQ(fixture.simSink_->simNormalResults_[0].simStep_, cmdTwo);
        EXPECT_EQ(fixture.simSink_->simNormalResults_[0].simMemberSlot_, SimSlotId {5});
        EXPECT_EQ(fixture.simSink_->simNormalResults_[0].simEffect_, SimEffectKnowledge::ConfirmedApplied);
        EXPECT_GE(fixture.simRuntime_.RejectedStaleResults(), 2u);
        EXPECT_TRUE(fixture.simRuntime_.StopAcceptingAndObserveDrained());
    }
}
} // namespace OHOS::Telephony::MultiSim::Test
