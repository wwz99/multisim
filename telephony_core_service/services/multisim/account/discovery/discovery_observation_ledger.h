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

/** @file Defines Account's ordered Card-observation and discovery-admission ledger. */

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DISCOVERY_DISCOVERY_OBSERVATION_LEDGER_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DISCOVERY_DISCOVERY_OBSERVATION_LEDGER_H

#include <map>
#include "account/topology_requests.h"
#include "account/binding_index.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Original observation, Account admission, and slot revision for one storage attempt. */
struct SimDiscoveryStoreTicket {
    SimCardDiscoveryObservation simObservation_;
    uint64_t simAdmission_;
    uint64_t simBindingRevision_;
};
/** @brief Binding and reconciliation disposition for completed discovery storage. */
struct SimDiscoveryStoreAcceptance {
    bool simBindingAccepted_;
    bool simNeedsFieldReconciliation_;
    bool simDuplicate_;
};
/**
 * @brief Orders Card observations and grants one-at-a-time storage admissions.
 *
 * The ledger owns no device session and performs no I/O. It records whether an
 * exact observation is current, whether a provider write is pending, and which
 * storage admission still owns an ICCID reservation.
 *
 * @note Access is serialized by the enclosing Account commit domain.
 */
class SimDiscoveryObservationLedger final {
public:
    /**
     * @brief Creates an empty ledger for one module instance.
     * @param[in] epoch Instance that accepted observations must belong to.
     */
    explicit SimDiscoveryObservationLedger(SimRuntimeEpoch epoch) : simRuntimeEpoch_(epoch) {}
    /** @brief Keep each admission and its release obligation under a single owner. */
    SimDiscoveryObservationLedger(const SimDiscoveryObservationLedger &) = delete;
    /** @brief Preserve outstanding admissions when another graph exists. */
    SimDiscoveryObservationLedger &operator=(const SimDiscoveryObservationLedger &) = delete;
    /** @brief Keep the owner stable throughout in-flight discovery. */
    SimDiscoveryObservationLedger(SimDiscoveryObservationLedger &&) = delete;
    /** @brief Prevent moving outstanding responsibilities between epochs. */
    SimDiscoveryObservationLedger &operator=(SimDiscoveryObservationLedger &&) = delete;
    /**
     * @brief Records an observation as the latest one of its application.
     * @param[in] observation Card session, sequence and ICCID. Display keys cannot identify a session.
     * @return True if Card may publish this identity. Invalid, stale or inconsistent inputs are refused.
     * @retval false An active store reservation also defers registration without consuming the new sequence.
     * @pre The Account commit lock protects the observation and ICCID indexes together.
     * @see ReleaseStore
     */
    bool AcceptDiscovery(const SimCardDiscoveryObservation &observation);
    /**
     * @brief Records that a session ended.
     * @param[in] invalidation Ended session with its ordered sequence.
     * @return False when the event is older, or when another card has already taken the place of this session.
     */
    bool AcceptInvalidation(const SimCardSessionInvalidation &invalidation);
    /**
     * @brief Checks that an observation is still the latest valid one of its application.
     * @param[in] observation Observation captured before an external call.
     */
    bool StillCurrent(const SimCardDiscoveryObservation &observation) const;
    /**
     * @brief Compares an ICCID with the one recorded for a session.
     * @return No value when this session has no recorded observation.
     */
    std::optional<bool> MatchesIdentity(const SimSessionRef &session, const std::string &iccid) const;
    /**
     * @brief Withdraws one observation but keeps its sequence, so that an older one cannot return.
     * @return True when the observation was current and is now withdrawn.
     */
    bool RevokeIdentity(const SimSessionRef &session, uint64_t sequence);
    /**
     * @brief Reserves the ICCID and grants the only store attempt for a current observation.
     * @param[in] observation Observation to store.
     * @param[in] bindings Source of the slot revision that the attempt must still match when it finishes.
     * @return No value when the observation is stale or was already stored, or its ICCID is being stored elsewhere.
     */
    std::optional<SimDiscoveryStoreTicket> BeginStore(const SimCardDiscoveryObservation &observation,
        const SimBindingIndex &bindings);
    /**
     * @brief Ends an attempt that failed before any row was written.
     * @param[in] ticket Attempt returned by BeginStore.
     * @param[in] callFinished Whether the lookup or planning call has returned; false is refused.
     * @param[in] bindings Source of the current slot revision.
     * @return True when the attempt was open and current, and its ICCID is free again.
     */
    bool EndPreparationFailure(const SimDiscoveryStoreTicket &ticket, bool callFinished,
        const SimBindingIndex &bindings);
    /**
     * @brief Grants another attempt after the previous one is known to have written nothing.
     * @param[in] ticket Previous attempt.
     * @param[in] bindings Source of the current slot revision.
     * @return No value when the previous attempt is open, may have written the row, or is no longer current.
     */
    std::optional<SimDiscoveryStoreTicket> RetryAfterKnownNoEffect(const SimDiscoveryStoreTicket &ticket,
        const SimBindingIndex &bindings);
    /**
     * @brief Accepts original storage effect and optionally publishes its binding.
     * @param[in] ticket Exact original storage admission.
     * @param[in] effect Evidence-known storage effect.
     * @param[in] identity Optional provider-assigned subscription.
     * @param[in] callFinished Whether the original provider call ended.
     * @param[in,out] bindings Account-owned binding state.
     * @param[in] allowBinding Whether this call is allowed to publish a binding.
     * @return Binding, reconciliation, and duplicate disposition.
     */
    SimDiscoveryStoreAcceptance CompleteStored(const SimDiscoveryStoreTicket &ticket, SimEffectKnowledge effect,
        std::optional<SimSubscriptionId> identity, bool callFinished, SimBindingIndex &bindings,
        bool allowBinding = true);
    /**
     * @brief Settles an attempt with evidence that arrived late. It never publishes a binding.
     * @param[in] ticket Original attempt.
     * @param[in] effect Effect proved by the evidence.
     * @param[in] identity Subscription that the provider assigned, when known.
     * @param[in] callFinished Whether the original store call has returned.
     * @return Whether reconciliation must continue, or a duplicate when the attempt is unknown.
     */
    SimDiscoveryStoreAcceptance ReconcileStored(const SimDiscoveryStoreTicket &ticket, SimEffectKnowledge effect,
        std::optional<SimSubscriptionId> identity, bool callFinished);
    /** @brief Reports whether exact @p ticket still owns publication eligibility. */
    bool CanPublish(const SimDiscoveryStoreTicket &ticket, const SimBindingIndex &bindings) const
    { return MatchesStore(ticket, bindings); }
    /** @brief Prevents a registered but not yet admitted observation from restoring a removed card. */
    void InvalidateSlot(SimSlotId slot);
    /** @brief Frees the ICCID when it is still reserved by this attempt. */
    void ReleaseStore(const SimDiscoveryStoreTicket &ticket);
private:
    /** @brief Mutable lifecycle state for the latest observation of one application. */
    struct Entry {
        SimSessionRef simSession_;
        uint64_t simSequence_;
        bool simValid_;
        std::string simIccid_;
        uint64_t simAdmission_ {0};
        bool simPending_ {false};
        SimEffectKnowledge simEffect_ {SimEffectKnowledge::NotSent};
        bool simCallFinished_ {false};
    };
    /**
     * @brief Finds the latest observation entry while it still describes @p session.
     * @return Null when the application was never observed or another session has taken its place.
     */
    const Entry *FindEntry(const SimSessionRef &session) const;
    Entry *FindEntry(const SimSessionRef &session);
    /** @brief Revalidates observation, admission, and binding revision as one token. */
    bool MatchesStore(const SimDiscoveryStoreTicket &ticket, const SimBindingIndex &bindings) const;
    /** @brief Epoch required for all accepted observations. */
    SimRuntimeEpoch simRuntimeEpoch_;
    /** @brief Latest observation state of each card application. */
    std::map<SimCardApplicationTarget, Entry> simAccepted_;
    /** @brief ICCIDs reserved by in-flight discovery admissions. */
    std::map<std::string, uint64_t> simActiveIccids_;
    /** @brief Monotonic admission clock for storage attempts. */
    uint64_t simNextAdmissionToken_ {0};
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DISCOVERY_DISCOVERY_OBSERVATION_LEDGER_H
