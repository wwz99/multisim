/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_OBSERVATION_RUNTIME_H
#define OHOS_TELEPHONY_MULTISIM_CARD_OBSERVATION_RUNTIME_H

#include <functional>
#include <mutex>
#include "account/discovery/card_observation_port.h"
#include "card/state/session_registry.h"
#include "infrastructure/assembly/slot_catalog.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Validates and publishes card-application observations as session generations.
 *
 * This runtime serializes session replacement and identity publication through
 * its state mutex. It is the Card-side owner of observations, while the bound
 * sink retains Account discovery and invalidation behavior.
 */
class SimCardObservationRuntime final {
public:
    /**
     * @brief Borrows the slot catalog, session registry, and observation sink.
     * @param[in] catalog Physical endpoint validation source.
     * @param[in] sessions Card-owned session registry.
     * @param[in] sink Account-discovery observation consumer.
     * @param[in] epoch Runtime identity used for generated session references.
     */
    SimCardObservationRuntime(const SimSlotCatalog &catalog, SimSessionRegistry &sessions,
        SimCardObservationSink &sink, SimRuntimeEpoch epoch);
    /**
     * @brief Publishes an application generation and returns its immutable session reference.
     * @param[in] application Card application target.
     * @param[in] generation Monotonic application generation supplied by the source.
     * @return The accepted session, or no value for invalid/rejected publication.
     */
    std::optional<SimSessionRef> ObserveCardApplication(const SimCardApplicationTarget &application,
        uint64_t generation);
    /**
     * @brief Publishes an application and verified ICCID observation, or rejects invalid input.
     * @param[in] application Card application target.
     * @param[in] generation Monotonic application generation.
     * @param[in] iccid Verified ICCID text; empty input is rejected.
     * @return The accepted session, or no value when validation/publication fails.
     */
    std::optional<SimSessionRef> ObserveVerifiedCard(const SimCardApplicationTarget &application, uint64_t generation,
        const std::string &iccid);
    /**
     * @brief Returns whether `session` is still the current generation.
     * @param[in] session Session to check.
     * @return Whether epoch, application, and generation are all current.
     */
    bool StillCurrent(const SimSessionRef &session);
    /**
     * @brief Returns the current session for an application, if one is published.
     * @param[in] application Stable card application target.
     * @return The published session, or no value when none exists.
     */
    std::optional<SimSessionRef> ReadCurrentApplication(const SimCardApplicationTarget &application);
    /**
     * @brief Records a PIN-locked state only for the current session.
     * @param[in] session Original session that observed the lock.
     * @return Whether the current session accepted the lock observation.
     */
    bool ObservePinLocked(const SimSessionRef &session);
    /**
     * @brief Advances a current locked session after verified PIN success.
     * @param[in] session Session associated with the unlock reply.
     * @return No value for a stale session, false for a non-locked state, or true after change.
     */
    std::optional<bool> AcceptPinUnlock(const SimSessionRef &session);
    /**
     * @brief Reads the internal lock state only for the current session.
     * @param[in] session Session whose state is requested.
     * @return The lock state, or no value for a stale session.
     */
    std::optional<SimCardLockState> ReadLockState(const SimSessionRef &session);
    /**
     * @brief Runs a local registration commit only while the original session is current.
     * @param[in] session Original session protecting the commit.
     * @param[in] commit Lock-domain callback that mutates only local Card responsibilities.
     * @return Whether the session was current and the commit succeeded.
     * @note The callback executes under `simStateMutex_` and must not perform
     *       platform I/O or deliver external results.
     */
    bool WithCurrentApplication(const SimSessionRef &session, const std::function<bool()> &commit);
    /**
     * @brief Reconciles a loaded ICCID with discovery and commits its records identity.
     * @param[in] session Exact load session.
     * @param[in] full Full decoded ICCID representation.
     * @param[in] decimal Decimal ICCID identity representation.
     * @param[in] commit Records commit callback receiving acceptance and observation sequence.
     * @return Whether the publication/revocation sequence completed.
     */
    bool PublishRecordIdentity(const SimSessionRef &session, const std::string &full, const std::string &decimal,
        const std::function<bool(bool accepted, std::optional<uint64_t> sequence)> &commit);
    /**
     * @brief Revokes a pending identity publication and refreshes the affected records state.
     * @param[in] session Exact session being refreshed.
     * @param[in] refresh Callback that invalidates local records and returns its sequence.
     * @return Whether the current-session refresh commit succeeded.
     */
    bool RefreshRecordIdentity(const SimSessionRef &session,
        const std::function<bool(std::optional<uint64_t> &sequence)> &refresh);
    /**
     * @brief Reports whether the slot has at least one published card session.
     * @param[in] slot Physical slot to query.
     * @return True even if the identity of the card has not been read yet.
     */
    bool HasVerifiedCard(SimSlotId slot);
    /** @brief Records absence for the current card and forwards the remap with the exact session invalidation. */
    std::optional<uint64_t> NotifySimSlotsMapping(SimSlotId slot);
    /**
     * @brief Invalidates a current verified card and emits an ordered invalidation.
     * @param[in] session Exact verified session to invalidate.
     * @return Whether invalidation was emitted and the session retired.
     */
    bool InvalidateVerifiedCard(const SimSessionRef &session);
    /** @brief Captures the application and issue order before external submission.
     * @param[in] slot Physical destination.
     * @return Completion bound to this owner, or empty on exhaustion or ambiguous identity.
     * The caller retains the graph until delivery. A failed query supplies no observation.
     */
    std::function<void(SimPhysicalIccStatus, SimPhysicalCardType)> PrepareStatusRead(SimSlotId slot);
    /** @brief Reads the current Card projection under the observation lock.
     * @param[in] slot Physical destination.
     * @return No state before the first valid response or after session retirement.
     */
    std::optional<SimPublicCardState> ReadPhysicalState(SimSlotId slot);
private:
    /** @brief Accepts or replaces a validated physical card application session. */
    bool AcceptApplication(const SimSessionRef &session);
    /** @brief Tells Account first that a card is gone, and then ends its session. Uses one sequence number. */
    void EndSession(const SimSessionRef &session);
    const SimSlotCatalog &simSlotCatalog_;
    SimSessionRegistry &simSessionRegistry_;
    SimCardObservationSink &simResultSink_;
    const SimRuntimeEpoch simRuntimeEpoch_;
    /** Serializes session, generation-sequence, sink reservation, and identity state. */
    std::mutex simStateMutex_;
    /** Monotonic observation sequence; one is the reserved startup seed. */
    uint64_t simSequence_ {1};
};
} // namespace OHOS::Telephony::MultiSim
#endif
