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
/**
 * @file Admits exact device command leases and counted activation capacity, and holds unresolved
 *       physical domains and activation units until their effect is proven.
 */

#ifndef OHOS_TELEPHONY_MULTISIM_RUNTIME_RESOURCE_RESOURCE_BARRIER_H
#define OHOS_TELEPHONY_MULTISIM_RUNTIME_RESOURCE_RESOURCE_BARRIER_H

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "infrastructure/request/request_ref.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Describes the admission state of one verified physical resource domain.
 *
 * A resource starts in Checking, becomes Available only after startup recovery
 * evidence, and is InFlight while one command lease owns execution authority.
 * Quarantined preserves an unresolved effect or termination obligation after the
 * original caller has lost a normal completion path.
 */
enum class SimResourceState { Checking, Available, InFlight, Quarantined };

/**
 * @brief Defines how much effect knowledge is required before a lease may be released.
 *
 * NoBusinessWrite permits a command with no business-side mutation to end after
 * real termination and reuse evidence. VerifyWriteEffect additionally requires a
 * known applied or not-applied business effect.
 */
enum class SimEffectRequirement { NoBusinessWrite, VerifyWriteEffect };

/**
 * @brief Identifies one verified physical Modem/eUICC sharing domain.
 *
 * The key is supplied by the runtime owner; it is deliberately not inferred
 * from a logical slot. Unknown independence must be represented conservatively
 * by the same key rather than by assumed parallel domains.
 */
struct SimResourceKey {
    /** Verified sharing identity; ordinary and low-priority paths use the same key when they share the domain. */
    std::string simVerifiedPhysicalDomain_;
    /**
     * @brief Orders physical resource keys for atomic multi-resource acquisition.
     * @param[in] other The key compared with this key.
     * @return True when this key's physical-domain identity sorts before other.
     */
    bool operator<(const SimResourceKey &other) const
    {
        return simVerifiedPhysicalDomain_ < other.simVerifiedPhysicalDomain_;
    }
    bool operator==(const SimResourceKey &other) const
    { return simVerifiedPhysicalDomain_ == other.simVerifiedPhysicalDomain_; }
};

/**
 * @brief Carries exclusive execution authority for a complete resource set.
 *
 * A lease identifies the runtime epoch, original request step, and resource fence
 * acquired atomically by SimResourceBarrier. The barrier owns the records and an
 * immutable shared registration; the caller retains the returned value and sole
 * submission responsibility until completion, confirmed non-send, or quarantine.
 */
struct SimResourceLease {
    /** Runtime generation that prevents an old module instance from claiming a later lease. */
    SimRuntimeEpoch simEpoch_;
    /** Complete, sorted resource set reserved as one indivisible acquisition. */
    std::vector<SimResourceKey> simResources_;
    /** Original request step that owns submission and result reconciliation. */
    SimStepRef simHolder_;
    /** Barrier-instance fence that identifies this acquisition; it is not global across runtime epochs. */
    uint64_t simFence_;
    /** Release policy selected for the command's business effect obligation. */
    SimEffectRequirement simEffectRequirement_;
};

/**
 * @brief Proves that a newly registered runtime may initially admit a resource.
 *
 * The evidence must establish that no prior command can continue and that the
 * actual device resource is reusable. A local connection, timeout, or new
 * transport table alone does not establish either fact.
 */
struct SimInitialRecoveryEvidence {
    /** Epoch of the runtime that obtained this startup evidence. */
    SimRuntimeEpoch simEpoch_;
    /** True only when prior execution for the resource has been proven impossible. */
    bool simNoPriorExecutionCanContinue_;
    /** True only when the real device resource is available for a new command. */
    bool simResourceReusable_;
};

/**
 * @brief Supplies normal completion evidence for a sent command lease.
 *
 * The original request association is checked by the barrier. CommandEnded and
 * ResourceReusable are independent termination obligations; neither local
 * channel cleanup nor a call return substitutes for them.
 */
struct SimCompletionEvidence {
    /** Original request step that must match the lease holder. */
    SimStepRef simOriginal_;
    /** Effect, excluding NotSent for a sent lease; Unknown is allowed only by the no-business-write policy. */
    SimEffectKnowledge simEffect_;
    /** True when the submitted device command can no longer continue. */
    bool simCommandEnded_;
    /** True after real termination establishes reuse; a local channel value of zero is insufficient. */
    bool simResourceReusable_;
};

/**
 * @brief Supplies evidence needed to release a quarantined command lease.
 *
 * Recovery must both terminate the old command and verify current business state
 * before reuse. Agreement with the current state alone cannot prove that the
 * old command has stopped.
 */
struct SimRecoveryEvidence {
    /** Original request step that must match the quarantined lease. */
    SimStepRef simOriginal_;
    /** Effect established for the original command during recovery. */
    SimEffectKnowledge simEffect_;
    /** True only when the old command can no longer continue or produce another result. */
    bool simOldCommandEnded_;
    /** True when the relevant current state has been observed after the old command ended. */
    bool simCurrentStateVerified_;
    /** True only after real channel/resource termination; state agreement alone does not establish reuse. */
    bool simResourceReusable_;
};

/**
 * @brief Names one counted device capacity pool declared by the host activation capability.
 *
 * A pool counts admitted and confirmed activation occupants. It is distinct from
 * SimResourceKey: a command lease serializes one command on a physical domain,
 * while a pool limits how many endpoints may hold an activation at the same time.
 * The name is product-defined and is never derived from a slot value or count.
 */
struct SimCapacityPoolKey {
    /** Host-declared pool identity, for example a shared subscription limit or one eUICC Port. */
    std::string simPoolName_;
    /**
     * @brief Orders pool keys so a multi-pool admission is validated in one deterministic order.
     * @param[in] other The key compared with this key.
     * @return True when this pool name sorts before other.
     */
    bool operator<(const SimCapacityPoolKey &other) const { return simPoolName_ < other.simPoolName_; }
    /**
     * @brief Compares two pool identities.
     * @param[in] other The key compared with this key.
     * @return True when both keys name the same pool.
     */
    bool operator==(const SimCapacityPoolKey &other) const { return simPoolName_ == other.simPoolName_; }
};

/**
 * @brief Explains why a counted capacity admission was refused.
 *
 * CAPACITY_CHECKING and POOL_EXHAUSTED are both temporary, but differ: the first
 * means occupancy is not yet known, the second that known held and unsettled
 * units already reach a declared limit. OCCUPANT_HELD and OCCUPANT_IN_FLIGHT
 * separate a confirmed activation from one whose effect is still unsettled.
 */
enum class SimCapacityRefusal {
    INVALID_REQUEST,    // Empty or duplicate pools, invalid requester, foreign epoch or exhausted fences.
    UNKNOWN_POOL,       // A requested pool was never registered.
    CAPACITY_CHECKING,  // Startup occupancy evidence has not been accepted.
    OCCUPANT_HELD,      // The endpoint already holds confirmed capacity.
    OCCUPANT_IN_FLIGHT, // The endpoint already owns an unsettled admission.
    POOL_EXHAUSTED,     // Held plus unsettled units reach the declared units of a pool.
};

/**
 * @brief Carries one atomic counted-capacity admission for one activation command.
 *
 * The lease reserves one unit in every listed pool until the original step settles
 * it. The barrier keeps the authoritative record; the caller keeps this value and
 * the sole responsibility to mark it sent, cancel it or settle it.
 */
struct SimCapacityLease {
    /** Runtime generation that prevents an old module instance from settling a later lease. */
    SimRuntimeEpoch simEpoch_;
    /** Complete, sorted pool set reserved as one indivisible admission. */
    std::vector<SimCapacityPoolKey> simPools_;
    /** Logical endpoint that becomes the occupant when the activation applies. */
    SimSlotId simOccupant_;
    /** Original request step that owns submission and settlement. */
    SimStepRef simHolder_;
    /** Barrier-instance fence that identifies this admission. */
    uint64_t simFence_;
};

/**
 * @brief Reports the outcome of one counted capacity check or admission.
 *
 * A read-only evaluation never carries a lease; an empty refusal there means the
 * pools could admit the occupant at that instant, which grants nothing.
 */
struct SimCapacityAdmission {
    /** Admission lease; present only when AcquireCapacity reserved the complete pool set. */
    std::optional<SimCapacityLease> simLease_;
    /** Reason for refusal; empty when admitted or when an evaluation found no refusal. */
    std::optional<SimCapacityRefusal> simRefusal_;
    /** First exhausted pool in sorted order; present only for POOL_EXHAUSTED. */
    std::optional<SimCapacityPoolKey> simLimitingPool_;
};

/**
 * @brief Proves the activation occupancy that exists when a runtime starts.
 *
 * The evidence must list every endpoint the device already keeps active and must
 * establish that no activation command of an older runtime can still apply.
 * Confirmed usage may exceed the declared units; admission then stays closed
 * until releases bring usage below the limit.
 */
struct SimInitialCapacityEvidence {
    /** Epoch of the runtime that obtained this startup evidence. */
    SimRuntimeEpoch simEpoch_;
    /** True only when no earlier activation or deactivation command can still change occupancy. */
    bool simNoPriorActivationCanContinue_;
    /** Pools held by each endpoint the device reports as active. */
    std::map<SimSlotId, std::vector<SimCapacityPoolKey>> simConfirmedOccupants_;
};

/**
 * @brief Supplies the result of a sent activation command for its capacity lease.
 *
 * ConfirmedApplied converts the reservation into confirmed occupancy. A known
 * non-applied effect releases it only after the command can no longer continue.
 * Unknown retains the units until recovery establishes the effect.
 */
struct SimCapacityEvidence {
    /** Original request step that must match the lease holder. */
    SimStepRef simOriginal_;
    /** Effect of the activation command; NotSent is invalid once the lease was sent. */
    SimEffectKnowledge simEffect_;
    /** True when the activation command can no longer continue or apply later. */
    bool simCommandEnded_;
};

/**
 * @brief Describes the capacity state left by one settlement.
 *
 * HELD keeps the units with the occupant, RELEASED returns them, and UNRESOLVED
 * keeps them with the original lease until recovery evidence arrives.
 */
enum class SimCapacitySettlement { HELD, RELEASED, UNRESOLVED };

/**
 * @brief Proves that the device no longer keeps one endpoint active.
 *
 * Deactivation success, card removal or another device-reported inactive state
 * may supply this evidence. A local request or a lost session alone does not.
 * The occupancy fence names the occupancy the report refers to, so a late or
 * repeated report about an earlier activation cannot end a later one.
 */
struct SimCapacityReleaseEvidence {
    /** Epoch of the runtime that observed the inactive state. */
    SimRuntimeEpoch simEpoch_;
    /** Endpoint whose confirmed occupancy ends. */
    SimSlotId simOccupant_;
    /**
     * Fence of the ended occupancy, captured when that occupancy was established (the lease fence
     * settled as HELD, the fence ObserveCapacityOccupancy returned, or ReadCapacityOccupant read
     * before a deactivation command was sent) and kept with the card session it belongs to.
     */
    uint64_t simOccupancyFence_;
    /** True only when the device itself reported that the endpoint is inactive. */
    bool simDeviceInactiveConfirmed_;
};

/**
 * @brief Snapshot of one capacity pool for diagnostics and admission explanations.
 *
 * Held, in-flight and unresolved units are reported separately because each has
 * a different owner and release condition. Held may exceed the declared units
 * when the device already reported more active endpoints than the product limit.
 */
struct SimCapacityUsage {
    /** Units declared by the host capability. */
    uint32_t simUnits_;
    /** Units held by confirmed occupants. */
    uint32_t simHeld_;
    /** Units reserved by admissions not yet settled, including unresolved ones. */
    uint32_t simInFlight_;
    /** Subset of simInFlight_ whose activation effect is Unknown. */
    uint32_t simUnresolved_;
    /** True after startup occupancy evidence opened admission. */
    bool simAvailable_;
};

/**
 * @brief Stores the authoritative runtime state for one physical resource key.
 *
 * Records are protected by the barrier mutex. The optional shared lease record
 * provides one immutable identity object to every key in an atomic acquisition;
 * the record itself remains owned by SimResourceBarrier.
 */
struct SimResourceRecord {
    /** Current admission and termination state under the barrier mutex. */
    SimResourceState simState_;
    /** Immutable lease shared by every resource of one acquisition; null while no command holds the resource. */
    std::shared_ptr<const SimResourceLease> simLease_;
    /** Whether the command may have been sent. All resources of a lease change together. */
    bool simSent_;
};

/**
 * @brief Serializes qualified device commands across verified physical sharing domains.
 *
 * The return of a RIL submission only says that the request was queued, and a caller can stop waiting while the modem
 * still executes the command. Handing the channel or radio domain to the next command at that moment would run two
 * commands on the same hardware. The barrier therefore frees a resource only on evidence about the device itself.
 *
 * One command uses it in this order:
 * 1. Acquire reserves every resource of the command, or none of them.
 * 2. MarkSent is called when the platform call has returned without proof that nothing was sent. From then on only
 *    evidence can end the lease. With that proof, CancelConfirmedNotSent frees the resources at once.
 * 3. Complete frees the resources once the command has ended, its effect is known and the hardware is reusable.
 * 4. Quarantine keeps them when that proof is missing, for example after a timeout. AcceptRecoveryEvidence frees them
 *    when the original command is finally settled.
 *
 * Device owns the physical lease facts; Card and Radio execution adapters
 * borrow this barrier and acquire the complete key set before external
 * submission. Role-assignment admission is distinct from device admission.
 * Assembly owns the one instance for its module graph and must not replace it
 * while unresolved leases can still exist.
 *
 * The same barrier also owns counted activation capacity. A capacity pool limits
 * how many endpoints hold an activation at once; it does not serialize commands.
 * Confirmed occupancy, unsettled admissions and declared units are kept apart, so
 * neither the configured slot count nor the count of active accounts is a limit.
 *
 * @note The mutex makes each acquisition and state transition atomic only within
 *       this instance. The barrier does not prove exclusivity across processes,
 *       old SIM executors, or RIL consumers that do not use it.
 */
class SimResourceBarrier final {
public:
    /**
     * @brief Creates an empty barrier bound to one runtime generation.
     * @param[in] epoch Runtime generation copied into leases and accepted evidence.
     */
    explicit SimResourceBarrier(SimRuntimeEpoch epoch) : simRuntimeEpoch_(epoch) {}
    /**
     * @brief Registers a verified domain in Checking so startup evidence can be audited.
     * @param[in] key Non-empty physical-domain key.
     * @return True only when a previously unknown key was registered.
     * @post On success, the key is Checking and cannot be acquired until recovery is accepted.
     */
    bool RegisterForInitialCheck(const SimResourceKey &key);
    /**
     * @brief Makes a checked resource available after valid same-epoch startup evidence.
     * @param[in] key Resource previously registered in Checking.
     * @param[in] evidence Proof that old execution ended and the real resource is reusable.
     * @return True only for matching-epoch, reusable, quiescent evidence on a Checking key.
     */
    bool AcceptInitialRecoveryEvidence(const SimResourceKey &key, const SimInitialRecoveryEvidence &evidence);
    /**
     * @brief Atomically reserves all requested physical domains for one request step.
     * @param[in] keys Complete, non-empty resource set; duplicates are rejected.
     * @param[in] requester Original request step that will own submission and completion.
     * @param[in] requirement Effect knowledge required when releasing the lease.
     * @return An acquisition snapshot, or no value on invalid identity,
     *         exhausted fences, duplicate keys, unknown keys, or any unavailable key.
     * @post On success, every key is InFlight and references one shared immutable lease record.
     * @note Keys are sorted locally before validation; no external call is made while holding the barrier lock.
     */
    std::optional<SimResourceLease> Acquire(const std::vector<SimResourceKey> &keys, SimStepRef requester,
        SimEffectRequirement requirement = SimEffectRequirement::VerifyWriteEffect);
    /**
     * @brief Records that the command of a lease was, or may have been, sent.
     * @param[in] lease Lease returned by Acquire.
     * @return True once all records match the InFlight lease and have not previously been marked sent.
     * @post On success the lease counts as sent and can no longer be cancelled as unsent.
     */
    bool MarkSent(const SimResourceLease &lease);
    /**
     * @brief Releases an in-flight reservation after strict proof that no member was sent.
     * @param[in] lease Matching lease whose records are all still marked not sent.
     * @return True when every record was cancelled and returned to Available.
     */
    bool CancelConfirmedNotSent(const SimResourceLease &lease);
    /**
     * @brief Releases a sent lease after normal command-end and reuse evidence.
     * @param[in] lease Matching InFlight lease previously marked sent.
     * @param[in] evidence Original request, known effect policy, termination, and reuse proof.
     * @return True only when all records and evidence satisfy the lease contract.
     */
    bool Complete(const SimResourceLease &lease, const SimCompletionEvidence &evidence);
    /**
     * @brief Preserves a lease as quarantined when its normal release cannot be proved.
     * @param[in] lease Matching InFlight lease.
     * @return True when every matching resource record was isolated.
     * @post The lease and fence remain registered until valid recovery evidence releases them.
     * @note The barrier keeps no effect. What is known about the command belongs to the owner of the request.
     */
    bool Quarantine(const SimResourceLease &lease);
    /**
     * @brief Releases a quarantined lease after old-command, state, and reuse reconciliation.
     * @param[in] lease Matching Quarantined lease.
     * @param[in] evidence Original request and recovery proof satisfying the lease policy.
     * @return True only after the complete resource set is safely returned to Available.
     */
    bool AcceptRecoveryEvidence(const SimResourceLease &lease, const SimRecoveryEvidence &evidence);
    /**
     * @brief Reads the current synchronized admission state for one key.
     * @param[in] key Registered or unregistered physical-domain key.
     * @return The state snapshot, or no value when the key is unknown.
     */
    std::optional<SimResourceState> ReadState(const SimResourceKey &key) const;
    /**
     * @brief Reads a consistent snapshot of the physical domains in one command group.
     * @param[in] keys Domains required by the command. The caller retains the vector.
     * @return Their common state, or no value for an empty, unknown or mixed group.
     * @note The snapshot grants no lease. Only Acquire can admit a new command.
     */
    std::optional<SimResourceState> ReadGroupState(const std::vector<SimResourceKey> &keys) const;
    /**
     * @brief Declares one counted capacity pool before startup occupancy is known.
     * @param[in] pool Non-empty pool identity.
     * @param[in] units Declared simultaneous units; zero declares a pool that never admits.
     * @return True only for a new pool registered before AcceptInitialCapacityOccupancy.
     * @post On success, the pool exists but admits nothing until occupancy evidence is accepted.
     */
    bool RegisterCapacityPool(const SimCapacityPoolKey &pool, uint32_t units);
    /**
     * @brief Opens every registered pool after complete same-epoch startup occupancy evidence.
     * @param[in] evidence Endpoints the device keeps active and the pools each one holds.
     * @return True when the epoch matches, no older command can continue, every pool is
     *         registered, and occupancy had not been accepted before.
     * @post On success, the listed endpoints hold their pools and admissions can be evaluated.
     */
    bool AcceptInitialCapacityOccupancy(const SimInitialCapacityEvidence &evidence);
    /**
     * @brief Checks a counted admission without reserving anything.
     * @param[in] pools Complete pool set the occupant would consume.
     * @param[in] occupant Endpoint that would hold the pools.
     * @return The first refusal, or an empty admission when the pools could admit at this instant.
     * @warning The answer is advisory; only AcquireCapacity may grant units.
     */
    SimCapacityAdmission EvaluateCapacity(const std::vector<SimCapacityPoolKey> &pools, SimSlotId occupant) const;
    /**
     * @brief Atomically reserves one unit in every requested pool for one activation command.
     * @param[in] pools Complete, non-empty pool set; duplicates are rejected.
     * @param[in] occupant Endpoint that becomes the occupant if the activation applies.
     * @param[in] requester Original request step that owns submission and settlement.
     * @return A lease, or the refusal and the limiting pool when exhausted.
     * @post On success, every pool counts one more in-flight unit until settlement or cancellation.
     * @note The check and the reservation run under one lock, so two requests for the last
     *       unit cannot both succeed. No external call is made while holding the lock.
     */
    SimCapacityAdmission AcquireCapacity(const std::vector<SimCapacityPoolKey> &pools, SimSlotId occupant,
        SimStepRef requester);
    /**
     * @brief Records that the activation command crossed the platform submission boundary.
     * @param[in] lease Lease returned by AcquireCapacity.
     * @return True once for a matching reserved lease.
     * @post On success, the lease can no longer be cancelled as unsent.
     */
    bool MarkCapacitySent(const SimCapacityLease &lease);
    /**
     * @brief Returns the units of an admission whose command was proven never sent.
     * @param[in] lease Matching lease that was not marked sent.
     * @return True when the reservation was removed.
     */
    bool CancelCapacityNotSent(const SimCapacityLease &lease);
    /**
     * @brief Settles a sent or unresolved admission with the original command's effect.
     * @param[in] lease Matching sent or unresolved lease.
     * @param[in] evidence Original step, effect and command-end proof.
     * @return HELD, RELEASED or UNRESOLVED; no value for a foreign lease or invalid evidence.
     * @retval SimCapacitySettlement::HELD ConfirmedApplied; the occupant now holds the pools under
     *         the lease fence, which a later release must name.
     * @retval SimCapacitySettlement::RELEASED ConfirmedNotApplied or Rejected after the command ended.
     * @retval SimCapacitySettlement::UNRESOLVED Unknown; the units stay reserved for recovery.
     */
    std::optional<SimCapacitySettlement> SettleCapacity(const SimCapacityLease &lease,
        const SimCapacityEvidence &evidence);
    /**
     * @brief Records occupancy that the device established without a local admission.
     * @param[in] occupant Endpoint the device reports as active.
     * @param[in] pools Pools that endpoint holds under the host capability.
     * @param[in] epoch Runtime epoch of the observation.
     * @return The new occupancy fence, or no value when the endpoint already had confirmed or
     *         in-flight capacity or the input is invalid.
     * @note Device-originated activation is a fact, so it is recorded even beyond the
     *       declared units; later admissions then stay refused until usage falls.
     */
    std::optional<uint64_t> ObserveCapacityOccupancy(SimSlotId occupant, const std::vector<SimCapacityPoolKey> &pools,
        SimRuntimeEpoch epoch);
    /**
     * @brief Reads the fence of an endpoint's current confirmed occupancy.
     * @param[in] occupant Endpoint to read.
     * @return The occupancy fence, or no value when the endpoint holds no confirmed capacity.
     * @note A deactivation reads the fence before its command is sent and names it in the
     *       release evidence, so the release cannot end an occupancy established later. A report
     *       not caused by a local command, such as card removal, must name the fence kept with its
     *       own session; reading the current fence when such a report arrives could end a later one.
     */
    std::optional<uint64_t> ReadCapacityOccupant(SimSlotId occupant) const;
    /**
     * @brief Returns the pools held by an endpoint the device reported inactive.
     * @param[in] evidence Device-confirmed inactive state for the occupant and its occupancy fence.
     * @return True when the occupant still holds the named occupancy and the evidence is valid.
     */
    bool ReleaseCapacityOccupancy(const SimCapacityReleaseEvidence &evidence);
    /**
     * @brief Reads one pool's synchronized usage.
     * @param[in] pool Registered or unknown pool.
     * @return The usage snapshot, or no value for an unknown pool.
     */
    std::optional<SimCapacityUsage> ReadCapacity(const SimCapacityPoolKey &pool) const;
    /** @return True while any capacity admission is reserved, sent or unresolved. */
    bool HasUnsettledCapacity() const;
private:
    /**
     * @brief Reports the stage of one counted admission.
     *
     * RESERVED may still be cancelled. SENT needs the command result. UNRESOLVED
     * keeps the units after an Unknown result until recovery settles it.
     */
    enum class SimCapacityAdmissionStage { RESERVED, SENT, UNRESOLVED };
    /** @brief Authoritative record of one counted admission, indexed by its fence. */
    struct SimCapacityAdmissionRecord {
        /** Lease identity returned to the original holder. */
        SimCapacityLease simLease_;
        /** Current settlement stage. */
        SimCapacityAdmissionStage simStage_;
    };
    /** @brief Confirmed occupancy of one endpoint. */
    struct SimCapacityOccupancyRecord {
        /** Fence that identifies this occupancy; a release must name it. */
        uint64_t simFence_;
        /** Sorted pools the occupant holds. */
        std::vector<SimCapacityPoolKey> simPools_;
    };
    /**
     * @brief Checks that a request step may hold a lease of this barrier instance.
     * @return False for an unidentified requester, another runtime epoch, or exhausted fences.
     * @pre The barrier mutex is held by the caller.
     */
    bool MayReserve(const SimStepRef &requester) const;
    /** @brief Reports whether every pool was registered. The barrier mutex must be held. */
    bool KnowsPools(const std::vector<SimCapacityPoolKey> &pools) const;
    /** @brief Reports whether an endpoint has an unsettled admission. The barrier mutex must be held. */
    bool IsCapacityInFlight(SimSlotId occupant) const;
    /**
     * @brief Finds the first refusal for a sorted pool set and occupant.
     * @param[in] pools Sorted pool set with duplicates already rejected.
     * @param[in] occupant Endpoint that would hold the pools.
     * @return The first refusal, or an empty admission when every pool has a free unit.
     * @pre The barrier mutex is held by the caller.
     */
    SimCapacityAdmission CheckCapacity(const std::vector<SimCapacityPoolKey> &pools, SimSlotId occupant) const;
    /**
     * @brief Counts held and in-flight units for one pool.
     * @param[in] pool Registered pool.
     * @return Held, in-flight and unresolved units.
     * @pre The barrier mutex is held by the caller.
     */
    SimCapacityUsage CountCapacity(const SimCapacityPoolKey &pool) const;
    /**
     * @brief Finds the admission record that matches every field of a lease.
     * @param[in] lease Candidate lease.
     * @return The record, or null for a foreign, stale or altered lease.
     * @pre The barrier mutex is held by the caller.
     */
    SimCapacityAdmissionRecord *FindCapacityAdmission(const SimCapacityLease &lease);
    /**
     * @brief Verifies that every lease key points to the same immutable acquisition in state.
     * @param[in] lease Candidate lease to validate.
     * @param[in] state Required state for every resource record.
     * @return True only for the matching epoch, fence, holder, policy, and full sorted key set.
     * @pre The barrier mutex is held by the caller.
     */
    bool MatchesAll(const SimResourceLease &lease, SimResourceState state) const;
    /**
     * @brief Reports whether the command of a lease may have been sent.
     * @param[in] lease Lease that MatchesAll has accepted under the same lock.
     */
    bool WasSent(const SimResourceLease &lease) const;
    /**
     * @brief Resets all records of a fully validated lease to Available.
     * @param[in] lease Fully validated lease with no remaining submission.
     * @pre The barrier mutex is held and lease membership has been proven.
     */
    void Release(const SimResourceLease &lease);
    /** Serializes record transitions, leases, and fence allocation; guards no external device calls. */
    mutable std::mutex simStateMutex_;
    /** Immutable generation assigned to every key registered by this barrier instance. */
    const SimRuntimeEpoch simRuntimeEpoch_;
    /** Next fence unique within this instance; fence checks must also match the runtime epoch. */
    uint64_t simNextResourceFence_ {1};
    /** Authoritative resource records; new keys remain Checking until evidence arrives, never on timeout alone. */
    std::map<SimResourceKey, SimResourceRecord> simRecordsByResource_;
    /** Declared units for each counted pool; registration closes once occupancy is accepted. */
    std::map<SimCapacityPoolKey, uint32_t> simCapacityUnitsByPool_;
    /** False until startup occupancy evidence is accepted; no pool admits before that. */
    bool simCapacityOccupancyKnown_ {false};
    /** Confirmed activation occupants, each with its occupancy fence and held pools. */
    std::map<SimSlotId, SimCapacityOccupancyRecord> simCapacityOccupancyByOccupant_;
    /** Unsettled counted admissions by fence; each one blocks Drain as an unresolved device effect. */
    std::map<uint64_t, SimCapacityAdmissionRecord> simCapacityAdmissionsByFence_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_RUNTIME_RESOURCE_RESOURCE_BARRIER_H
