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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_RADIO_EXECUTION_PORT_H
#define OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_RADIO_EXECUTION_PORT_H

#include <functional>
#include <optional>
#include <vector>
#include "infrastructure/request/request_ref.h"
#include "role_assignment/assignment_types.h"
#include "role_assignment/primary/primary_execution.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Modem identifier and technology observed for one protocol member. */
struct SimRadioProtocolCapability {
    int32_t simModemId_;
    int32_t simTechnology_;
    bool operator==(const SimRadioProtocolCapability &other) const
    { return simModemId_ == other.simModemId_ && simTechnology_ == other.simTechnology_; }
};
/** @brief One native member, route, route revision, and optional modem capability. */
struct SimRadioProtocolMember {
    uint32_t simNativeMember_;
    SimSlotId simRoute_;
    uint64_t simRouteRevision_;
    std::optional<SimRadioProtocolCapability> simCapability_ {};
    /** @brief Returns whether native member, slot route, and route revision match. */
    bool MatchesRoute(const SimRadioProtocolMember &other) const
    {
        return simNativeMember_ == other.simNativeMember_ && simRoute_ == other.simRoute_ &&
            simRouteRevision_ == other.simRouteRevision_;
    }
    /** @brief Returns whether route identity and capability both match. */
    bool operator==(const SimRadioProtocolMember &other) const
    { return MatchesRoute(other) && simCapability_ == other.simCapability_; }
};
/**
 * @brief Routing image for a three-phase Primary protocol round.
 *
 * The target member identifies the selected native endpoint; multiple logical
 * slots/endpoints may route to the same native member.
 */
struct SimPrimaryProtocolRouting {
    uint32_t simTargetMember_;
    std::vector<SimRadioProtocolMember> simMembers_;
};
/** @brief Revision-qualified Radio observation used to choose and execute a Primary mode. */
struct SimPrimaryRadioObservation {
    SimSlotId simSlot_;
    std::optional<int32_t> simCurrentModemId_;
    bool simDedicatedPrimaryRilSupported_;
    bool simVendorMappingRequired_;
    uint64_t simObservationRevision_;
    bool simOrdinarySwitchAllowed_ {true};
    std::optional<SimPrimaryProtocolRouting> simRouting_ {};
};
/**
 * Values of simPhase_ in a three-phase round; the dedicated command uses zero. The modem receives these numbers, so
 * they are the ones of RadioProtocolPhase in telephony_types.h. Its NOTIFY value has no command of its own: it marks
 * the notification that carries the result of UPDATE.
 */
inline constexpr uint32_t PROTOCOL_PHASE_CHECK = 1;
inline constexpr uint32_t PROTOCOL_PHASE_UPDATE = 2;
inline constexpr uint32_t PROTOCOL_PHASE_COMPLETE = 4;
/** @brief UPDATE payload status for the three-phase protocol; None is used before COMPLETE. */
enum class SimRadioProtocolStatus { None, Success, Fail };
/** @brief Capability and protocol status encoded in an UPDATE/COMPLETE request. */
struct SimRadioProtocolPayload {
    SimRadioProtocolCapability simCapability_;
    SimRadioProtocolStatus simStatus_;
};
/**
 * @brief Correlated Radio command for one Primary switch member and phase.
 *
 * Step, binding, protocol session, phase, member, and capability associate
 * callbacks with the original request. Vectors are value snapshots for the round
 * and do not transfer device ownership.
 */
struct SimRadioSwitchRequest {
    SimStepRef simStep_;
    SimSlotId simTarget_;
    SimRadioDomainId simDomain_;
    SimPrimarySwitchMode simMode_;
    std::optional<SimBindingRef> simExpectedBinding_;
    uint32_t simProtocolSession_;
    uint32_t simPhase_;
    uint32_t simMemberCount_ {1};
    std::optional<SimRadioProtocolMember> simMember_ {};
    std::optional<SimRadioProtocolPayload> simPayload_ {};
    std::vector<SimRadioProtocolMember> simRoundMembers_ {};

    bool UsesThreePhaseProtocol() const { return simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol; }
};
/**
 * @brief Result returned for one correlated Primary Radio step/member.
 *
 * The result of UPDATE is delivered as a notification and its
 * compatibility result can be attached to the result. Effect knowledge,
 * recovery verification, and the completed CHECK reference are independent facts.
 */
struct SimRadioSwitchResult {
    SimStepRef simStep_;
    SimSlotId simMemberSlot_;
    std::optional<SimBindingRef> simExpectedBinding_;
    uint32_t simProtocolSession_;
    uint32_t simPhase_;
    /** @brief True for the protocol UPDATE notification shape. */
    bool simNotify_;
    SimEffectKnowledge simEffect_;
    int32_t simLegacyResult_;
    /** @brief True after Radio accepts state evidence for recovery of the original transport. */
    bool simRecoveryVerified_ {false};
    /** @brief Original CHECK reference set on the last accepted COMPLETE. */
    std::optional<SimStepRef> simCompletedProtocolCheck_ {};
};
/** @brief Transport, command-ended, resource-reuse, and state-verification evidence. */
struct SimRadioDeviceResult {
    uint64_t simTransportToken_;
    SimRadioSwitchResult simResult_;
    bool simCommandEnded_;
    bool simResourceReusable_;
    bool simCurrentStateVerified_ {false};
    std::optional<int32_t> simTransportSerial_ {std::nullopt};
};
/**
 * @brief Recovery evidence for a stopped three-phase protocol session.
 *
 * The original CHECK, protocol session, and complete member set qualify recovery.
 * Individual CHECK acknowledgements or UPDATE notifications do not prove whole
 * round end, current-state verification, or resource reuse.
 */
struct SimRadioProtocolRoundRecovery {
    SimStepRef simOriginalCheck_;
    uint32_t simProtocolSession_;
    std::vector<SimRadioProtocolMember> simMembers_;
    SimEffectKnowledge simEffect_;
    bool simOldRoundEnded_;
    bool simCurrentStateVerified_;
    bool simResourcesReusable_;
};
/** @brief Result sink implemented by the assignment owner for Radio outcomes. */
class SimRadioResultSink {
public:
    virtual ~SimRadioResultSink() = default;
    /** @brief Accepts a normal result only when the original request identity still matches. */
    virtual void AcceptRadioStep(const SimRadioSwitchResult &result) = 0;
    /** @brief Accepts late, independently qualified device evidence after timeout/reconciliation. */
    virtual void AcceptLateRadioEvidence(const SimRadioSwitchResult &result) = 0;
    /** @brief Accepts whole-round recovery evidence when supported by the Radio owner. */
    virtual void ForwardRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &) {}
};
/** @brief Synchronous, one-use admission check executed immediately before a Radio send. */
using SimRadioSendPermit = std::function<bool()>;
/**
 * Registers a short synchronous permit under the Radio owner's admission lock.
 *
 * The assignment owner validates the original business target before invoking
 * this registration callback. Radio must evaluate the permit in the same
 * irreversible-send domain and must not retain the callback.
 */
using SimRadioPermissionRegistration = std::function<bool(const SimRadioSendPermit &stillAccepting)>;
/** @brief Qualification callback passed from assignment to the Radio execution owner. */
using SimRadioSendQualification = std::function<bool(const SimRadioPermissionRegistration &registerPermission)>;
/**
 * @brief Platform handoff disposition, not the final device effect.
 *
 * ConfirmedNotSent proves the handoff boundary was not crossed. HandoffAccepted
 * proves association-table entry. HandoffUnknown requires reconciliation because
 * a failing return may still have crossed the transport boundary.
 */
enum class SimRadioSubmitDisposition {
    ConfirmedNotSent,
    HandoffAccepted,
    HandoffUnknown,
};
/**
 * @brief Device boundary consumed by the assignment owner.
 *
 * Radio implementations reuse the three-phase controller or dedicated shared
 * RIL command without re-entering a legacy mixed controller. Business state and
 * retry decisions remain in the assignment owner.
 */
class SimRadioExecutionPort {
public:
    virtual ~SimRadioExecutionPort() = default;
    /** @brief Reads a revision-qualified Radio observation for one slot. */
    virtual SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const = 0;
    /**
     * @brief Qualifies and submits one correlated Radio request.
     *
     * ConfirmedNotSent closes the entire original group only when every preceding
     * member is proven unsent; otherwise return HandoffUnknown for reconciliation.
     */
    virtual SimRadioSubmitDisposition SwitchPrimaryRadio(const SimRadioSwitchRequest &request,
        const SimRadioSendQualification &qualify) = 0;
    /** @brief Ends legacy sense-switch ownership for the original step/domain. */
    virtual void EndLegacySenseSwitch(const SimStepRef &owner, const SimRadioDomainId &domain) = 0;
    /** @brief Acknowledges a fully completed protocol round when supported. */
    virtual void AcknowledgeCompletedProtocolRound(const SimStepRef &, uint32_t) {}
};
/**
 * @brief Submission receipt at the low platform boundary.
 *
 * The token remains opaque to business code; a real RIL adapter may retain the
 * transport serial separately for correlation.
 */
struct SimRadioSubmitResult {
    SimRadioSubmitDisposition simDisposition_;
    std::optional<int32_t> simTransportSerial_;
};
/** @brief Owner-queue posting disposition, preserving uncertainty when queue state is unknown. */
enum class SimRadioOwnerTaskDisposition { ConfirmedNotQueued, Queued, QueueStateUnknown };
/** @brief Queue receipt returned by a Radio owner dispatcher. */
struct SimRadioOwnerTaskPost {
    SimRadioOwnerTaskDisposition simDisposition_;
    /** @brief Returns true only for proven queue admission. */
    bool ConfirmedQueued() const { return simDisposition_ == SimRadioOwnerTaskDisposition::Queued; }
    /** @brief Returns true unless the operation is proven not to have queued. */
    bool MayHaveQueued() const { return simDisposition_ != SimRadioOwnerTaskDisposition::ConfirmedNotQueued; }
};
/** @brief Thread/queue boundary owned by the Radio implementation. */
class SimRadioOwnerDispatchPort {
public:
    virtual ~SimRadioOwnerDispatchPort() = default;
    /** @brief Posts a task; the returned disposition controls retention of its receipt. */
    virtual SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) = 0;
    /** @brief Audits callback drain; no value means quiescence was not observable. */
    virtual std::optional<bool> RadioOwnerCallbacksDrained() const = 0;
};
/** @brief Platform adapter seam below the Radio owner; it does not make business decisions. */
class SimRadioPlatformPort {
public:
    virtual ~SimRadioPlatformPort() = default;
    virtual SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const = 0;
    /**
     * @brief Submits an already-correlated request at the irreversible platform boundary.
     *
     * The adapter verifies native member, endpoint, and route revision in the
     * send domain, calls the permit once synchronously immediately before send,
     * and returns ConfirmedNotSent when qualification denies the handoff.
     * It must not retain the permit.
     */
    virtual SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &request,
        uint64_t transportToken, const SimRadioSendPermit &permit) = 0;
    virtual void EndLegacySenseSwitch(const SimStepRef &owner, const SimRadioDomainId &domain) = 0;
};
/** @brief Legacy Primary phase notification state; FINISHED is not device success. */
enum class SimPrimaryPhaseNotification { STARTED, FINISHED };
/** @brief Output boundary for compatibility phase, role, and notification effects. */
class SimAssignmentOutputPort {
public:
    virtual ~SimAssignmentOutputPort() = default;
    /** @brief Publishes the legacy STARTED/FINISHED Primary phase. */
    virtual void PublishPrimaryPhase(SimPrimaryPhaseNotification phase, bool isUserSet) = 0;
    /** @brief Publishes a Primary slot change without an account identity. */
    virtual void PublishMainCardChanged(SimSlotId slot) = 0;
    /** @brief Compatibility forwarding overload for a subscription-qualified change. */
    virtual void PublishMainCardChanged(SimSlotId slot, SimSubscriptionId)
    { PublishMainCardChanged(slot); }
    /** @brief Publishes an accepted default-Data slot/subscription projection. */
    virtual void PublishDefaultDataChanged(SimSlotId slot, SimSubscriptionId subscription) = 0;
    /** @brief Reports which slot is selected for default cellular data. */
    virtual void ReportDefaultDataSelection(SimSlotId slot) = 0;
    /** @brief Publishes a default Voice/SMS role change when implemented. */
    virtual bool PublishDefaultRoleChanged(SimDefaultRole, std::optional<SimSubscriptionId>) { return false; }
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_RADIO_EXECUTION_PORT_H
