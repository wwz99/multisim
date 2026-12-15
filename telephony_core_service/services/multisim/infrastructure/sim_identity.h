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

#ifndef OHOS_TELEPHONY_MULTISIM_FOUNDATION_SIM_IDENTITY_H
#define OHOS_TELEPHONY_MULTISIM_FOUNDATION_SIM_IDENTITY_H

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Identifies a subscription account using the legacy sparse SIM identifier.
 *
 * It wraps the simId that the Provider already assigned and never allocates a new identity. Values are sparse, so a
 * container must look them up as keys and must not derive them from an index or a row number.
 *
 * @note The identity is not guaranteed to be stable across account deletion or device reprovisioning.
 */
struct SimSubscriptionId {
    int32_t simLegacySimId_;
    /** @return True when the legacy SIM IDs sort in ascending order. */
    bool operator<(const SimSubscriptionId &other) const { return simLegacySimId_ < other.simLegacySimId_; }
    /** @return True when both values name the same legacy sparse SIM ID. */
    bool operator==(const SimSubscriptionId &other) const { return simLegacySimId_ == other.simLegacySimId_; }
};
/**
 * @brief Identifies a legacy-compatible logical slot without implying account identity.
 *
 * A slot is only a position. The card or account behind it can change while a request is in flight, so asynchronous
 * work also carries a SimSessionRef (which card access) or a SimBindingRef (which account in that slot).
 */
struct SimSlotId {
    int32_t simLegacySlotId_;
    /** @return True when the legacy slot IDs sort in ascending order. */
    bool operator<(const SimSlotId &other) const { return simLegacySlotId_ < other.simLegacySlotId_; }
    /** @return True when both values name the same legacy slot. */
    bool operator==(const SimSlotId &other) const { return simLegacySlotId_ == other.simLegacySlotId_; }
};
/**
 * @brief Names a shared physical radio domain supplied by the host.
 */
struct SimRadioDomainId {
    std::string simKey_; // Supplied by the host; the number of slots never proves that two radios are independent.
    /** @return True when this host-defined domain key sorts before the other key. */
    bool operator<(const SimRadioDomainId &other) const { return simKey_ < other.simKey_; }
};
/** @brief Resolves an operation by a slot while allowing the slot to be empty. */
struct SimSlotTarget { SimSlotId simSlot_; };
/**
 * @brief Identifies a card application that is currently reachable through a slot.
 *
 * @note The application key is supplied by the card-observation owner; callers must not synthesize Port 0.
 */
struct SimCardApplicationTarget {
    SimSlotId simSlot_;
    std::string simApplicationKey_;
    /** @return True when this target sorts first by slot and then by application key. */
    bool operator<(const SimCardApplicationTarget &other) const
    {
        return simSlot_ < other.simSlot_ ||
            (simSlot_ == other.simSlot_ && simApplicationKey_ < other.simApplicationKey_);
    }
    /** @return True when both values name the same application in the same slot, whatever card is present. */
    bool operator==(const SimCardApplicationTarget &other) const
    { return simSlot_ == other.simSlot_ && simApplicationKey_ == other.simApplicationKey_; }
};
/** @brief Resolves an operation to an account, including an account no longer bound to a slot. */
struct SimSubscriptionTarget { SimSubscriptionId simSubscription_; };
/**
 * @brief Closed set of target forms used to retain the original owner and routing intent.
 */
using SimResolvedTarget = std::variant<SimSlotTarget, SimCardApplicationTarget, SimSubscriptionTarget>;
/**
 * @brief Token that isolates request and session identities across module instances.
 *
 * Request values and call frames restart from one in every new module instance. The epoch is what keeps a reply
 * addressed to the previous instance from matching an equal number in the current one.
 *
 * @note Each module instance receives a fresh epoch at creation; resetting counters is not a substitute.
 */
using SimRuntimeEpoch = std::array<uint64_t, 2>;

/**
 * @brief Identifies an ordered position within one authenticated Store lineage.
 *
 * Positions are issued by the Store route rather than inferred from row order or a module counter.
 */
struct SimStorePosition {
    uint64_t simLineage_;
    uint64_t simPosition_;
    /** @return True when both lineage and position are non-zero. */
    bool Valid() const { return simLineage_ != 0 && simPosition_ != 0; }
    /**
     * @brief Tests whether this position is at or after another position in the same lineage.
     * @param[in] other Position that may be covered.
     * @return True for valid positions in one lineage when this position is not earlier than @p other.
     */
    bool Covers(const SimStorePosition &other) const
    { return Valid() && other.Valid() && simLineage_ == other.simLineage_ && simPosition_ >= other.simPosition_; }
    /** @return True when lineage and position match exactly. */
    bool operator==(const SimStorePosition &other) const
    { return simLineage_ == other.simLineage_ && simPosition_ == other.simPosition_; }
};

/**
 * @brief Decides whether a store image is new enough to replace one value in memory.
 *
 * A row can be read before the module writes a newer value and arrive after it. Each accepted write or read therefore
 * sets a floor: the image that contains the value. A later image may replace the value only if it covers the floor.
 * When the position of a write is unknown, no image can prove that it contains the write, and the value stays
 * protected until a write or read with a position sets a new floor.
 */
struct SimStoreImageFloor {
    /** False until the first write or read; any image may then supply the value. */
    bool simIsSet_ {false};
    std::optional<SimStorePosition> simPosition_ {};
    /** True when the floor comes from a read. Another read of the same image must then give the same value. */
    bool simWasRead_ {false};

    bool CoveredBy(const std::optional<SimStorePosition> &image) const
    { return !simIsSet_ || (simPosition_ && image && image->Covers(*simPosition_)); }
    void AcceptWrite(const std::optional<SimStorePosition> &position) { Move(position, false); }
    void AcceptRead(const std::optional<SimStorePosition> &position) { Move(position, true); }
private:
    void Move(const std::optional<SimStorePosition> &position, bool wasRead)
    {
        // An older position, or one of another lineage, cannot describe the newest value. The position is then unknown.
        const bool comparable = !simIsSet_ || !simPosition_ || !position || position->Covers(*simPosition_);
        simIsSet_ = true;
        simPosition_ = comparable ? position : std::nullopt;
        simWasRead_ = wasRead;
    }
};

/**
 * @brief Identifies one generation of access to a specific card application.
 *
 * A slotId alone cannot identify the card a request was sent to: the slot may hold a different card, or the same card
 * inserted again, before the reply arrives. The generation changes each time, so a late reply for the previous card
 * fails the comparison instead of updating the new card's records, lock state or account.
 *
 * The Card session registry admits each generation and invalidates stale references. Other domains capture the value
 * when they send and pass it back with the result; they never rebuild it from the card present at reply time.
 */
struct SimSessionRef {
    SimRuntimeEpoch simEpoch_;
    SimCardApplicationTarget simApplication_;
    uint64_t simSessionGeneration_;
    /** @return True for the same epoch, application route, and card-session generation. */
    bool operator==(const SimSessionRef &other) const
    {
        return simEpoch_ == other.simEpoch_ && simApplication_ == other.simApplication_ &&
            simSessionGeneration_ == other.simSessionGeneration_;
    }
};
/**
 * @brief Captures which account occupies which slot, as one revision of an Account-owned binding.
 *
 * Roles and stored parameters follow the account, while radio commands address the slot. A binding joins the two for
 * the duration of one request. It becomes valid when Account accepts the discovered account for the slot, and stops
 * being valid when that account is unbound or replaced. Reinserting the same card creates a new revision, so a
 * request that captured the old binding is rejected even though subscription and slot look the same.
 *
 * @note The revision belongs to the slot; it is not a global topology revision. Compare a captured binding with the
 *       current one before every effect that happens after a wait or an asynchronous callback.
 */
struct SimBindingRef {
    SimSubscriptionId simSubscription_;
    SimSlotId simSlot_;
    uint64_t simBindingRevision_;
    /** @return True when both values describe the same account in the same slot without a rebinding in between. */
    bool operator==(const SimBindingRef &other) const
    {
        return simSubscription_ == other.simSubscription_ && simSlot_ == other.simSlot_ &&
            simBindingRevision_ == other.simBindingRevision_;
    }
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_FOUNDATION_SIM_IDENTITY_H
