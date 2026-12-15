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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DOMAIN_BINDING_INDEX_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DOMAIN_BINDING_INDEX_H

#include <map>
#include <optional>
#include <vector>
#include "infrastructure/assembly/slot_catalog.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Snapshot of one slot's assembly, binding, and source-session state.
 *
 * The revision survives an empty slot, so a reinserted card cannot satisfy a
 * stale binding request through revision reuse.
 */
struct SimSlotRuntimeEntry {
    SimSlotId simSlot_;
    bool simInstanceAssembled_ {false};
    // Kept while the slot is empty and never reset, so that reinserting the same card cannot revive an old request.
    uint64_t simBindingRevision_ {0};
    std::optional<SimBindingRef> simAcceptedBinding_;
    std::optional<SimSessionRef> simSource_ {};
};
/**
 * @brief Owns accepted Account-to-slot bindings and slot revisions.
 *
 * Card runtime owns device-session facts. This index accepts observations and
 * assembly facts while enforcing one current binding per slot and subscription.
 *
 * @note The topology commit domain serializes access; the index itself is not
 *       internally synchronized.
 */
class SimBindingIndex final {
public:
    /**
     * @brief Initializes all catalog slots as unassembled and revision-zero.
     * @param[in] catalog Borrowed slot catalog retained for this index's lifetime.
     */
    explicit SimBindingIndex(const SimSlotCatalog &catalog);
    /**
     * @brief Returns the accepted binding.
     * @param[in] slot Sparse logical slot identity.
     * @return The binding, or nullopt if the slot is unknown/unbound.
     */
    std::optional<SimBindingRef> Find(SimSlotId slot) const;
    /**
     * @brief Returns the slot revision, including while empty.
     * @param[in] slot Sparse logical slot identity.
     * @return Current revision, or nullopt for an unknown slot.
     */
    std::optional<uint64_t> ReadPositionRevision(SimSlotId slot) const;
    /**
     * @brief Returns the source session for a bound slot.
     * @param[in] slot Sparse logical slot identity.
     * @return Source session, or nullopt when unbound/unknown.
     */
    std::optional<SimSessionRef> Source(SimSlotId slot) const;
    /**
     * @brief Checks that a binding captured earlier is still the current one.
     * @param[in] expected Binding captured before an external call.
     * @return True when subscription and revision both match.
     */
    bool StillMatches(const SimBindingRef &expected) const;
    /**
     * @brief Records assembly state; clearing a bound slot is rejected.
     * @param[in] slot Sparse logical slot identity.
     * @param[in] assembled New assembly fact.
     * @return True on acceptance.
     */
    bool AcceptAssemblyState(SimSlotId slot, bool assembled);
    /**
     * @brief Prepares a binding if assembly, revision, and uniqueness checks hold.
     * @param[in] slot Target slot.
     * @param[in] subscription Provider-assigned account identity.
     * @param[in] expectedRevision Exact current slot generation.
     * @return Prepared binding or nullopt.
     */
    std::optional<SimBindingRef> PrepareBinding(SimSlotId slot, SimSubscriptionId subscription,
        uint64_t expectedRevision) const;
    /**
     * @brief Publishes a prepared binding and optional source session.
     * @param[in] binding Exact prepared binding identity.
     * @param[in] source Optional source session; absence retains the existing source.
     * @pre @p binding was prepared for the current runtime entry.
     */
    void PublishBinding(const SimBindingRef &binding, std::optional<SimSessionRef> source) noexcept;
    /** @brief Invalidates binding originating from exact @p session. */
    void InvalidateSource(const SimSessionRef &session);
    /**
     * @brief Checks whether an application may report observations for its slot.
     * @param[in] application Card application that wants to report.
     * @return False when the slot is unknown or bound through a different application.
     */
    bool CanObserve(const SimCardApplicationTarget &application) const;
    /**
     * @brief Publishes a newly prepared binding.
     * @param[in] slot Target slot.
     * @param[in] subscription Account identity.
     * @param[in] expectedRevision Exact slot generation.
     * @return False for stale or conflicting inputs.
     */
    bool AcceptBinding(SimSlotId slot, SimSubscriptionId subscription, uint64_t expectedRevision);
    /**
     * @brief Removes a binding and advances the slot revision, so that captured references become stale.
     * @param[in] expected Binding to remove.
     * @return False when it is no longer current or the revision counter is exhausted.
     */
    bool RemoveBinding(const SimBindingRef &expected);
    /** @brief Returns a copy of every slot entry in slot order. */
    std::vector<SimSlotRuntimeEntry> ReadRuntimeSlots() const;
private:
    /** @brief Borrowed catalog whose lifetime covers this index. */
    const SimSlotCatalog &simSlotCatalog_;
    /** @brief Runtime state indexed by sparse logical slot identity. */
    std::map<SimSlotId, SimSlotRuntimeEntry> simSlots_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DOMAIN_BINDING_INDEX_H
