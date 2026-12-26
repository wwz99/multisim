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
    using Cleanup = std::function<bool(SimSlotId, uint64_t)>;

    /**
     * @brief Borrows the current observation graph for one runtime epoch.
     * @param[in] catalog Legal endpoints for the lifetime of the graph.
     * @param[in] sessions Registry used by the observation runtime.
     * @param[in] epoch Runtime identity to reject callbacks from a previous graph.
     */
    SimCardStatusProtocol(const SimSlotCatalog &catalog, const SimSessionRegistry &sessions, SimRuntimeEpoch epoch);
    SimCardStatusProtocol(const SimCardStatusProtocol &) = delete;
    SimCardStatusProtocol &operator=(const SimCardStatusProtocol &) = delete;
    SimCardStatusProtocol(SimCardStatusProtocol &&) = delete;
    SimCardStatusProtocol &operator=(SimCardStatusProtocol &&) = delete;

    /**
     * @brief Captures the original source and runtime delivery before issuing a physical query.
     * @param[in] slot Physical endpoint to query.
     * @param[in] prepare Synchronous runtime factory. Its delivery stays owned until the original reply.
     * @return Original ticket or no value on closed, invalid, ambiguous or exhausted admission.
     */
    std::optional<ReadTicket> BeginStatusRead(SimSlotId slot, const Prepare &prepare);

    /**
     * @brief Settles only the matching ticket and derives outputs from the accepted physical projection.
     * @param[in] request Original ticket, including its runtime epoch.
     * @param[in] reply Validated device payload or no value for transport failure or cancelled submission.
     * @param[in] specifiedIccid Current identity filter, empty when unrestricted.
     * @return Ordered requests. Filtered, obsolete and repeated replies cannot publish state.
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
    };

    /**
     * @brief Consumes the original mapping before Account attempts its sequence-checked cleanup.
     * @param[in] slot Endpoint from the mapping notification.
     * @param[in] sequence Sequence returned by the runtime for that notification.
     * @param[in] cleanup Synchronous Account entry, borrowed for this attempt only.
     * @return No result for a stale or missing ticket. Otherwise the Account outcome, including
     *         false for a failed write or reload. Either outcome requires an account change notification.
     */
    std::optional<CleanupResult> ConsumeMapping(SimSlotId slot, uint64_t sequence, const Cleanup &cleanup);

    /** @brief Seals admission. Previously issued replies still settle without changing state. */
    void Stop() { simStopped_ = true; }
    /** @brief Counts original status deliveries still owed by the transport. @return Unsettled reads. */
    size_t PendingReads() const { return simReads_.size(); }

private:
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
