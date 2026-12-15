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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_ASSIGNMENT_REQUESTS_H
#define OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_ASSIGNMENT_REQUESTS_H

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "infrastructure/request/request_context.h"
#include "role_assignment/assignment_types.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Legacy-compatible result categories for default role commands.
 */
enum class SimLegacyRoleResult : int32_t { Success = 0, Failed = -1, StoreFailed = -2, PublicationFailed = -3 };
/** @brief Command accepted at the legacy or Provider-backed role entry. */
struct SimSetRoleCommand {
    SimDefaultRole simRole_;
    std::optional<SimSubscriptionId> simSubscription_;
    SimSlotId simLegacySlot_;
};
/** @brief Selects the parameter writer independently of the user's Radio switching policy. */
enum class SimPrimaryPreferenceWrite { ASSIGNMENT, CALLER_OWNED };
/**
 * @brief Original Primary-switch input and compatibility correlation.
 *
 * The expected binding, when present, prevents a late request from applying to a
 * replacement account relation. The completion route remains owned by the
 * compatibility caller and is only invoked according to request ownership.
 */
struct SimSwitchPrimaryCommand {
    SimSlotTarget simTarget_;
    /** @brief True when the legacy entry reports an explicit user preference. */
    bool simUserSet_;
    /** @brief Compatibility callback/waiter route for the original request. */
    SimCompletionPlan simCompletion_;
    /** @brief Parent step when the switch is a child of another owner. */
    std::optional<SimStepRef> simParent_;
    /** @brief Binding revision accepted at request origin; absence is rejected by StartPrimarySwitch. */
    std::optional<SimBindingRef> simExpectedBinding_;
    /** @brief The Manager contract leaves parameter writes to the caller, including automatic calls. */
    SimPrimaryPreferenceWrite simPreferenceWrite_ {SimPrimaryPreferenceWrite::ASSIGNMENT};
    /** Shared read-only reservation for explicitly automatic Manager requests; null for other ingress. */
    std::shared_ptr<const std::atomic<bool>> simManualAdmissionReserved_ {};
    /**
     * @return True if this automatic request must yield to a manual one.
     * @note Read before a new attempt, never during a round that already reached the device.
     */
    bool ManualPrimaryHasPriority() const
    {
        return simManualAdmissionReserved_ && simManualAdmissionReserved_->load(std::memory_order_acquire);
    }
};
/** @brief One Radio routing observation attached to an assignment compatibility view. */
struct SimRadioAssignmentView {
    /** @brief Observed logical slot. */
    SimSlotId simSlot_;
    /** @brief Observed modem identifier; zero denotes the Primary modem in this protocol. */
    int32_t simModemId_;
    /** @brief Revision that qualifies the observation. */
    uint64_t simObservationRevision_;
};
/**
 * @brief Snapshot of legacy-observable role and assignment projections.
 *
 * Optional identities remain absent when the corresponding accepted fact is not
 * known. Sparse subscription identities are preserved without positional indexing.
 */
struct SimAssignmentView {
    std::optional<SimSubscriptionId> simDefaultVoice_;
    std::optional<SimSubscriptionId> simDefaultSms_;
    std::optional<SimSlotId> simLastPrimary_;
    std::optional<SimSlotId> simLastData_;
    bool simPrimarySwitchInProgress_;
    uint64_t simAssignmentRevision_;
    /** @brief Radio observations used only by compatibility projection logic. */
    std::vector<SimRadioAssignmentView> simRadioAssignments_;
    std::optional<SimSubscriptionId> simDefaultData_ {};
    std::optional<SimSubscriptionId> simVoicePreference_ {};
    std::optional<SimSubscriptionId> simSmsPreference_ {};
};
/** @brief Inputs from account discovery used to reserve the initial role projection. */
struct SimAccountRolePlanningInput {
    std::optional<SimSubscriptionId> simExistingSubscription_;
    SimSlotId simDiscoveredSlot_;
    bool simUseLegacySingleSlotRoles_;
    std::optional<SimDiscoveryCallRef> simDiscoveryCall_ {};
};
/** @brief Opaque token and assignment revision protecting one discovery role reservation. */
struct SimAccountRoleReservation {
    uint64_t simToken_;
    uint64_t simAssignmentRevision_;
    bool operator==(const SimAccountRoleReservation &other) const
    { return simToken_ == other.simToken_ && simAssignmentRevision_ == other.simAssignmentRevision_; }
};
/**
 * @brief Planned initial Voice/SMS/default-Card columns for an account discovery.
 *
 * The reservation is retained across asynchronous insertion I/O. A newly
 * discovered subscription remains optional until the original insertion
 * returns its identity; a late result may only complete the matching reservation.
 */
struct SimAccountRoleFragment {
    std::optional<SimSubscriptionId> simSubscription_;
    SimAccountRoleReservation simReservation_;
    bool simVoice_;
    bool simSms_;
    bool simMainCardColumn_;
    bool simDataCardColumn_;
    /** @brief Whether this fragment must participate in storage finalization. */
    bool simIncludeInStorage_;
    std::optional<SimDiscoveryCallRef> simDiscoveryCall_ {};
    bool operator==(const SimAccountRoleFragment &other) const
    {
        return simSubscription_ == other.simSubscription_ && simReservation_ == other.simReservation_ &&
            simVoice_ == other.simVoice_ && simSms_ == other.simSms_ &&
            simMainCardColumn_ == other.simMainCardColumn_ && simDataCardColumn_ == other.simDataCardColumn_ &&
            simIncludeInStorage_ == other.simIncludeInStorage_ && simDiscoveryCall_ == other.simDiscoveryCall_;
    }
};
/** @brief Persisted current or historical role columns returned by a Legacy-shaped read. */
struct SimStoredAccountRoleFragment {
    SimSubscriptionId simSubscription_;
    bool simVoice_;
    bool simSms_;
    bool simMainCardColumn_;
    bool simDataCardColumn_;
    bool operator==(const SimStoredAccountRoleFragment &other) const
    {
        return simSubscription_ == other.simSubscription_ && simVoice_ == other.simVoice_ && simSms_ == other.simSms_ &&
            simMainCardColumn_ == other.simMainCardColumn_ && simDataCardColumn_ == other.simDataCardColumn_;
    }
};
/** @brief Receipt state for asynchronous role-projection reload publication. */
enum class SimRoleReloadDisposition {
    Available, Revoked, Applying, Accepted, Rejected, StaleRevision, InsufficientCoverage, InvalidBatch
};
/**
 * @brief One reload batch awaiting revision and coverage-qualified acceptance.
 *
 * The atomic receipt is the handoff between producer and assignment owner:
 * Available may be revoked or consumed once, while Accepted/Rejected and the
 * validation failures describe the final batch disposition.
 */
struct SimRoleReloadDelivery {
    SimRuntimeEpoch simEpoch_;
    uint64_t simAttempt_;
    uint64_t simExpectedRevision_;
    bool simHistorical_;
    std::optional<SimStorePosition> simPosition_;
    std::vector<SimStoredAccountRoleFragment> simRows_;
    /** @brief Atomically published receipt; transitions originate from a one-batch handoff. */
    mutable std::atomic<SimRoleReloadDisposition> simReceipt_ {SimRoleReloadDisposition::Available};
    /**
     * @brief Revokes an unconsumed batch.
     * @note A batch is revoked only while its receipt is still Available.
     */
    void Revoke() const
    {
        auto expected = SimRoleReloadDisposition::Available;
        (void)simReceipt_.compare_exchange_strong(expected, SimRoleReloadDisposition::Revoked);
    }
};
/** @brief Confirmed persisted discovery roles associated with the original discovery call. */
struct SimConfirmedDiscoveryRoles {
    SimDiscoveryCallRef simCall_;
    SimStoredAccountRoleFragment simStored_;
    bool simHistoricalOnly_;
};
/** @brief Legacy bounded-wait observation; expiry does not create an activation lease. */
struct SimLegacyActivationWaitResult {
    bool simPrimaryStillInProgress_;
    bool simBoundedWaitExpired_;
};
/** @brief Original step and Card session used to request activation conflict admission. */
struct SimActivationConflictRequest {
    SimStepRef simStep_;
    SimSessionRef simSentSession_;
};
/**
 * @brief Assignment-owned qualification for activation/Primary resource conflict.
 *
 * The lease is not a Radio resource lease. A matching owner, Card session,
 * domain, and token are required before release or transfer can settle the
 * registration.
 */
struct SimActivationConflictLease {
    SimStepRef simOwner_;
    SimSessionRef simSentSession_;
    SimRadioDomainId simDomain_;
    uint64_t simToken_;
    bool operator==(const SimActivationConflictLease &other) const
    {
        return simOwner_ == other.simOwner_ && simSentSession_ == other.simSentSession_ &&
            simDomain_.simKey_ == other.simDomain_.simKey_ && simToken_ == other.simToken_;
    }
};
/** @brief Device-ended and effect evidence required to release an activation conflict. */
struct SimActivationConflictEndEvidence {
    SimEffectKnowledge simEffect_;
    bool simDeviceStepEnded_;
};
/**
 * @brief Returns whether activation conflict evidence permits release.
 * @param[in] evidence Device completion and effect knowledge for the original step.
 * @return True only when the device step ended and the effect is not Unknown.
 */
inline bool MayReleaseActivationConflict(const SimActivationConflictEndEvidence &evidence)
{
    return evidence.simDeviceStepEnded_ && evidence.simEffect_ != SimEffectKnowledge::Unknown;
}
/**
 * @brief Evidence required to finish an initial account-role reservation.
 *
 * Storage, projection, discovery-call, assigned identity, historical scope, and
 * Store position are all qualified independently; call completion alone is not
 * sufficient to release the reservation.
 */
struct SimInitialRoleFinalizationEvidence {
    bool simCallFinished_;
    SimEffectKnowledge simStorageEffect_;
    bool simProjectionsAcceptedOrReconciled_;
    std::optional<SimDiscoveryCallRef> simDiscoveryCall_ {};
    std::optional<SimSubscriptionId> simAssigned_ {};
    bool simHistoricalOnly_ {false};
    std::optional<SimStorePosition> simPosition_ {};
    bool operator==(const SimInitialRoleFinalizationEvidence &other) const
    {
        return simCallFinished_ == other.simCallFinished_ && simStorageEffect_ == other.simStorageEffect_ &&
            simProjectionsAcceptedOrReconciled_ == other.simProjectionsAcceptedOrReconciled_ &&
            simDiscoveryCall_ == other.simDiscoveryCall_ && simAssigned_ == other.simAssigned_ &&
            simHistoricalOnly_ == other.simHistoricalOnly_ && simPosition_ == other.simPosition_;
    }
};
/**
 * @brief Returns whether initial-role storage and projections are settled.
 * @param[in] evidence Finalization evidence from the original asynchronous write.
 * @return True when the call ended, storage effect is not Unknown, and both role
 *         projections were accepted or reconciled.
 */
inline bool MayFinalizeInitialRoles(const SimInitialRoleFinalizationEvidence &evidence)
{
    return evidence.simCallFinished_ && evidence.simStorageEffect_ != SimEffectKnowledge::Unknown &&
        evidence.simProjectionsAcceptedOrReconciled_;
}
/** @brief Account-change cause that may require the assignment owner to recheck Primary. */
struct SimPrimaryRecheck {
    SimSlotId simChangedSlot_;
    bool simCausedByActivation_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_ASSIGNMENT_REQUESTS_H
