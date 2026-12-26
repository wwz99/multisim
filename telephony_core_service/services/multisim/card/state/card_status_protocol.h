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

/** @file Card-side ordering of physical status replies and software mapping notifications. */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_STATUS_PROTOCOL_H
#define OHOS_TELEPHONY_MULTISIM_CARD_STATUS_PROTOCOL_H

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "card/state/session_registry.h"
#include "infrastructure/assembly/slot_catalog.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Correlated physical reply. Transport failures supply no payload. */
struct SimCardStatusReply {
    SimPhysicalIccStatus simRaw_;
    SimPhysicalCardType simType_;
    std::string simIccid_;
};

/** @brief Ordered requests to consumers. An account change is requested after a cleanup attempt, even on failure. */
enum class SimCardStatusEvent {
    TYPE_CHANGED, READY, LOCKED, BROADCAST, RESET_LOADED, STATE_CHANGED, ICCID_LOADED, REGISTRY, ACCOUNT_CHANGED
};

/** @brief A rejected or duplicate input has no events. Only accepted mapping supplies a cleanup sequence. */
struct SimCardStatusEffects {
    std::vector<SimCardStatusEvent> simEvents_;
    /** Snapshot for the current notification batch, also returned for an accepted repeat with no events. */
    std::optional<SimPhysicalCardStatus> simObservation_ {};
    std::optional<uint64_t> simCleanupSequence_ {};
    std::string simPublishedIccid_ {};
};

/**
 * @brief Associates status requests with their original Card sessions and orders mapping effects per slot.
 *
 * The runtime remains the only writer of physical state and session generations. Its callbacks below
 * bind this protocol to the same registry without giving Card access to Account storage.
 * @note One serialized Card event domain owns this object, all registry access and synchronous calls.
 *       Marshal device completions back to that domain. The catalog, runtime and registry outlive
 *       the last completion. No lock is held across cleanup. Callbacks may inspect the protocol but
 *       must not reenter it for writes. Use one instance per epoch and route all status reads through it.
 */
class SimCardStatusProtocol final {
public:
    /** @brief Status reads have their own issue order, separate from card command request IDs. */
    struct ReadTicket {
        SimRuntimeEpoch simEpoch_;
        uint64_t simValue_;
    };

    using Delivery = std::function<void(SimPhysicalIccStatus, SimPhysicalCardType)>;
    using Prepare = std::function<Delivery(SimSlotId)>;
    using Remap = std::function<std::optional<uint64_t>(SimSlotId)>;
    using SenseSwitch = std::function<bool(SimSlotId)>;

    /**
     * @brief Records the Provider outcome for this mapping sequence.
     * UNCONFIRMED means there is no completed write receipt, including when Account rejected a stale
     * sequence before I/O. REJECTED means the Provider returned failure. WRITTEN includes cases
     * where Account subsequently failed to reload a view.
     */
    enum class RemovalWrite { UNCONFIRMED, REJECTED, WRITTEN };

    /** @brief Keep this attempt's Provider fact separate from Account's combined write and reload result. */
    struct RemovalResult {
        RemovalWrite simWrite_;
        bool simSucceeded_;
    };

    /** @brief Synchronous Account operations. Both views are independent even when the first load fails. */
    struct Cleanup {
        std::function<RemovalResult(SimSlotId, uint64_t)> simForget_;
        std::function<bool()> simReloadCurrent_;
        std::function<bool()> simReloadHistorical_;
    };

    /**
     * @brief Borrows the current observation graph for one runtime epoch.
     * @param[in] catalog Legal endpoints for the lifetime of the graph.
     * @param[in] sessions Registry used by the observation runtime.
     * @param[in] epoch Runtime identity to reject callbacks from a previous graph.
     * @param[in] senseSwitch Reads the slot's current switching phase on admission and delivery.
     *     The callable is owned by this protocol. Borrowed inputs must outlive all pending reads.
     */
    SimCardStatusProtocol(const SimSlotCatalog &catalog, const SimSessionRegistry &sessions, SimRuntimeEpoch epoch,
        SenseSwitch senseSwitch);
    SimCardStatusProtocol(const SimCardStatusProtocol &) = delete;
    SimCardStatusProtocol &operator=(const SimCardStatusProtocol &) = delete;
    SimCardStatusProtocol(SimCardStatusProtocol &&) = delete;
    SimCardStatusProtocol &operator=(SimCardStatusProtocol &&) = delete;

    /**
     * @brief Captures the original source and runtime delivery before issuing a physical query.
     * @param[in] slot Physical endpoint to query.
     * @param[in] prepare Synchronous runtime factory. Its delivery stays owned until the original reply.
     * @return Original ticket or no value on closed, switching, invalid, ambiguous or exhausted admission.
     */
    std::optional<ReadTicket> BeginStatusRead(SimSlotId slot, const Prepare &prepare);

    /**
     * @brief Settles only the matching ticket and derives outputs from the accepted physical projection.
     * @param[in] request Original ticket, including its runtime epoch.
     * @param[in] reply Validated device payload or no value for transport failure or cancelled submission.
     * @param[in] specifiedIccid Current identity filter, empty when unrestricted.
     * @return Ordered requests. Switching, filtered, obsolete and repeated replies cannot publish state.
     */
    SimCardStatusEffects CompleteStatusRead(ReadTicket request, const std::optional<SimCardStatusReply> &reply,
        const std::string &specifiedIccid = {});

    /**
     * @brief Marks the exact source before asking Card to synthesize absence and retire its session.
     * @param[in] slot Endpoint identified by the verified mapping notification.
     * @param[in] remap Synchronous runtime entry, borrowed only during this call.
     * @return No value for missing card or closed admission. A missing cleanup sequence denotes
     *         failure after marking. Only a successful transition establishes the generation boundary.
     * @post A post-mark failure retains the original source for the next attempt.
     */
    std::optional<SimCardStatusEffects> NotifySimSlotsMapping(SimSlotId slot, const Remap &remap);

    /**
     * @brief Checks the source marked for mapping before cleanup consumes it.
     * @param[in] slot Original endpoint.
     * @return Captured source or no value when no mapping is pending.
     */
    std::optional<SimSessionRef> MappingSource(SimSlotId slot) const;

    /** @brief The Account outcome and the requested notification are independent after a store failure. */
    struct CleanupResult {
        bool simSucceeded_;
        SimCardStatusEvent simNotification_;
        RemovalWrite simWrite_;
        /** Only the rejected-write path needs explicit reloads after Account returns. */
        std::optional<bool> simCurrentReload_;
        std::optional<bool> simHistoricalReload_;
    };

    /**
     * @brief Consumes the original mapping before Account attempts its sequence-checked cleanup.
     * @param[in] slot Endpoint from the mapping notification.
     * @param[in] sequence Sequence returned by the runtime for that notification.
     * @param[in] cleanup Synchronous Account operations borrowed for this attempt only. The write
     *     disposition must come from the same removal, never from the aggregate return code.
     * @post After a rejected write, Current and Historical reloads precede notification. A confirmed
     *     write already triggers both reloads in Account even if either of them fails.
     * @return No result or notification for a missing or stale ticket or an unconfirmed attempt.
     *     A completed Provider attempt requests one notification even if the write or a reload failed.
     */
    std::optional<CleanupResult> ConsumeMapping(SimSlotId slot, uint64_t sequence, const Cleanup &cleanup);

    /** @brief Seals admission. Previously issued replies still settle without changing state. */
    void Stop() { simStopped_ = true; }
    /** @brief Counts original status deliveries still owed by the transport. @return Unsettled reads. */
    size_t PendingReads() const { return simReads_.size(); }

private:
    /** @brief Slot notification history carries no session identity or public lock state. */
    struct Published {
        SimPhysicalIccStatus simRaw_ {SimPhysicalIccStatus::Unknown};
        SimPhysicalCardType simType_ {SimPhysicalCardType::Unknown};
    };
    /**
     * @brief Updates only notification history after a successful Card observation.
     * @param[in] slot Physical endpoint, stable across application replacements.
     * @param[in] after Current accepted projection, independent of the prior session's lock result.
     * @param[in] iccid Identity supplied by the observation, empty for software absence.
     * @return Type and raw-state changes in Legacy publication order.
     */
    SimCardStatusEffects ProjectChanges(SimSlotId slot, const SimPhysicalCardStatus &after, const std::string &iccid);

    struct Read {
        SimSlotId simSlot_;
        std::optional<SimSessionRef> simSource_;
        Delivery simDeliver_;
    };
    struct Mapping {
        SimSessionRef simSource_;
        std::optional<uint64_t> simSequence_;
    };

    const SimSlotCatalog &simCatalog_;
    const SimSessionRegistry &simSessions_;
    const SimRuntimeEpoch simEpoch_;
    const SenseSwitch simSenseSwitch_;
    std::map<SimSlotId, Published> simPublished_;
    bool simStopped_ {false};
    uint64_t simLastRequest_ {0};
    /** Retain old deliveries across a remap until their real replies arrive. */
    std::map<uint64_t, Read> simReads_;
    /** Highest accepted device request at each endpoint. Software input does not advance it. */
    std::map<SimSlotId, uint64_t> simApplied_;
    /** Pre-marked sources acquire a cleanup sequence only after a successful remap. */
    std::map<SimSlotId, Mapping> simMappings_;
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_STATUS_PROTOCOL_H
