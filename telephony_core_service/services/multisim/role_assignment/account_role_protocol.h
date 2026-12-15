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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_ACCOUNT_ROLES_ACCOUNT_ROLE_PROTOCOL_H
#define OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_ACCOUNT_ROLES_ACCOUNT_ROLE_PROTOCOL_H
#include <algorithm>
#include <limits>
#include <map>
#include "role_assignment/assignment_requests.h"
namespace OHOS::Telephony::MultiSim {
/**
 * @brief Assignment-owned reservations and projections for discovered account roles.
 *
 * Reservations span asynchronous account insertion and storage writes. Unknown
 * storage effects retain the original token; this class is not a Provider
 * compare-and-swap. Current and historical projections are separate and are
 * protected by the caller's synchronization.
 */
class SimAccountRoleProtocol final {
public:
    /**
     * @brief Reserves the initial role plan for account discovery.
     * @param[in] input Discovery identity, slot, legacy role mode, and call correlation.
     * @return A token/revision-qualified fragment, or no value for a conflict or
     *         exhausted token space.
     */
    std::optional<SimAccountRoleFragment> Prepare(const SimAccountRolePlanningInput &input)
    {
        const bool conflicts = std::any_of(simReservations_.begin(), simReservations_.end(),
            [&input](const auto &entry) { return MayConcernSameAccount(entry.second, input); });
        if (conflicts || simNextRoleReservationToken_ == std::numeric_limits<uint64_t>::max()) {
            return std::nullopt;
        }
        // A device with one slot gives every role to its only account. With more slots, a new account starts without
        // roles, and the roles of a known account stay as they are.
        const bool takesAllRoles = input.simUseLegacySingleSlotRoles_;
        const uint64_t token = ++simNextRoleReservationToken_;
        SimAccountRoleFragment plan {input.simExistingSubscription_, {token, simRoleRevision_},
            takesAllRoles, takesAllRoles, takesAllRoles, takesAllRoles,
            !input.simExistingSubscription_ || takesAllRoles, input.simDiscoveryCall_};
        simReservations_.emplace(token, ReservedPlan {plan, std::nullopt, input.simDiscoveredSlot_, std::nullopt});
        return plan;
    }
    /** @brief Returns whether an exact reservation is still unresolved and owned. */
    bool StillOwns(const SimAccountRoleFragment &plan) const
    {
        const auto found = simReservations_.find(plan.simReservation_.simToken_);
        // Role changes after the reservation make the plan stale only until the account identity is known.
        return found != simReservations_.end() && !found->second.simReceipt_ && found->second.simPlan_ == plan &&
            (found->second.simResolvedIdentity_.has_value() ||
                plan.simReservation_.simAssignmentRevision_ == simRoleRevision_);
    }
    /**
     * @brief Binds a discovered subscription identity to its original reservation.
     * @return True for an owned, compatible, unique identity; false otherwise.
     */
    bool AcceptDiscovered(const SimAccountRoleFragment &plan, SimSubscriptionId identity)
    {
        if (!StillOwns(plan) || (plan.simSubscription_ && !(*plan.simSubscription_ == identity))) {
            return false;
        }
        auto &reserved = simReservations_.at(plan.simReservation_.simToken_);
        if (reserved.simResolvedIdentity_) {
            return *reserved.simResolvedIdentity_ == identity;
        }
        for (const auto &[token, other] : simReservations_) {
            if (token != plan.simReservation_.simToken_ && !other.simReceipt_ &&
                (other.simPlan_.simSubscription_ == identity || other.simResolvedIdentity_ == identity)) {
                return false;
            }
        }
        reserved.simResolvedIdentity_ = identity;
        return true;
    }
    /**
     * @brief Accepts final storage/projection evidence for an original reservation.
     * Discovery reservations retain equal receipts until confirmation; ordinary
     * plans are removed immediately. Applied discovery evidence is recorded
     * separately from Legacy-shaped reload projections.
     */
    bool Finalize(const SimAccountRoleFragment &plan, const SimInitialRoleFinalizationEvidence &evidence)
    {
        const auto found = simReservations_.find(plan.simReservation_.simToken_);
        if (found == simReservations_.end() || !(found->second.simPlan_ == plan) ||
            !MayFinalizeInitialRoles(evidence)) {
            return false;
        }
        auto &reserved = found->second;
        if (reserved.simReceipt_) {
            return *reserved.simReceipt_ == evidence;
        }
        if (!plan.simDiscoveryCall_) {
            simReservations_.erase(found);
            return true;
        }
        const bool applied = evidence.simStorageEffect_ == SimEffectKnowledge::ConfirmedApplied;
        const bool sameAccount = evidence.simAssigned_ && reserved.simResolvedIdentity_ == evidence.simAssigned_;
        if (evidence.simDiscoveryCall_ != plan.simDiscoveryCall_ || (applied && !sameAccount)) {
            return false;
        }
        if (applied && plan.simIncludeInStorage_) {
            RecordConfirmedRoles(plan, evidence);
        }
        reserved.simReceipt_ = evidence;
        return true;
    }
    /** @brief Removes an exact finalized discovery receipt after observation. */
    void ConfirmReceipt(const SimAccountRoleFragment &plan, const SimInitialRoleFinalizationEvidence &evidence)
    {
        const auto found = simReservations_.find(plan.simReservation_.simToken_);
        if (found != simReservations_.end() && found->second.simPlan_ == plan &&
            found->second.simReceipt_ && *found->second.simReceipt_ == evidence) {
            simReservations_.erase(found);
        }
    }
    /** @brief Reads confirmed discovery roles for an assigned subscription. */
    std::optional<SimConfirmedDiscoveryRoles> ReadConfirmedDiscoveryRoles(SimSubscriptionId id) const
    {
        const auto row = simConfirmedDiscoveryRoles_.find(id);
        return row == simConfirmedDiscoveryRoles_.end() ? std::nullopt : std::make_optional(row->second);
    }
    /** @brief Counts unresolved or awaiting-confirmation reservations. */
    size_t PendingDiscoveryRoles() const { return simReservations_.size(); }
    /** @brief Returns value copies of pending plans for close-effect auditing. */
    std::vector<SimAccountRoleFragment> ReadPendingDiscoveryRoles() const
    {
        std::vector<SimAccountRoleFragment> parts;
        parts.reserve(simReservations_.size());
        for (const auto &entry : simReservations_) {
            parts.push_back(entry.second.simPlan_);
        }
        return parts;
    }
    /** @brief Returns the selected projection's mutation revision. */
    uint64_t Revision(bool historical) const
    {
        return historical ? simHistoricalRoleProjection_.simRevision_ : simCurrentRoleProjection_.simRevision_;
    }
    /**
     * @brief Validates and atomically applies one current or historical reload.
     * Acceptance requires an Available receipt, exact revision, newer attempt,
     * sufficient Store-position coverage, unique valid sparse identities, and a
     * compatible image at an existing position floor.
     */
    void AcceptReloadSet(const SimRoleReloadDelivery &delivery)
    {
        auto expected = SimRoleReloadDisposition::Available;
        if (delivery.simReceipt_.load() != expected) {
            return;
        }
        auto &projection = delivery.simHistorical_ ? simHistoricalRoleProjection_ : simCurrentRoleProjection_;
        auto rows = IndexRows(delivery.simRows_);
        const auto disposition = CheckReload(projection, delivery, rows);
        // The producer may revoke the batch up to this exchange. The batch is then either refused or being applied.
        if (!delivery.simReceipt_.compare_exchange_strong(expected, disposition) ||
            disposition != SimRoleReloadDisposition::Applying) {
            return;
        }
        if (*rows != projection.simRows_) {
            projection.simRows_.swap(*rows);
            ++projection.simRevision_;
            ++simRoleRevision_;
        }
        projection.simLastAttempt_ = delivery.simAttempt_;
        if (delivery.simPosition_) {
            projection.simImageFloor_.AcceptRead(delivery.simPosition_);
        }
        delivery.simReceipt_.store(SimRoleReloadDisposition::Accepted);
    }
    /** @brief Returns whether any reservation with storage responsibility is unresolved. */
    bool HasPendingStorageRoles() const
    {
        return std::any_of(simReservations_.begin(), simReservations_.end(), [](const auto &entry) {
            return entry.second.simPlan_.simIncludeInStorage_ && !entry.second.simReceipt_;
        });
    }
    /** @brief Establishes Store-position floors for a local Provider role mutation. */
    void ProtectProviderRole(SimDefaultRole role, std::optional<SimStorePosition> position)
    {
        for (auto *projection : {&simCurrentRoleProjection_, &simHistoricalRoleProjection_}) {
            auto &floor = role == SimDefaultRole::Voice ? projection->simVoiceFloor_ : projection->simSmsFloor_;
            floor.AcceptWrite(position);
        }
    }
    /**
     * @brief Updates current role columns after an accepted local mutation.
     * Historical columns remain unchanged until their original reload path runs.
     */
    void NoteLocalRoleMutation(SimDefaultRole role, std::optional<SimSubscriptionId> subscription,
        std::optional<SimStorePosition> position = {})
    {
        for (auto &[id, row] : simCurrentRoleProjection_.simRows_) {
            auto &column = role == SimDefaultRole::Voice ? row.simVoice_ : row.simSms_;
            column = subscription == id;
        }
        ProtectProviderRole(role, position);
        NoteLocalRoleMutation();
    }
    /** @brief Advances revisions after a current-projection role mutation. */
    void NoteLocalRoleMutation()
    {
        ++simRoleRevision_;
        // Legacy setters update current only; historical state waits for its reload.
        ++simCurrentRoleProjection_.simRevision_;
    }
    /** @brief Returns a read view of the selected Legacy-shaped role image. */
    const std::map<SimSubscriptionId, SimStoredAccountRoleFragment> &Projection(bool historical) const
    { return historical ? simHistoricalRoleProjection_.simRows_ : simCurrentRoleProjection_.simRows_; }
private:
    using RoleRows = std::map<SimSubscriptionId, SimStoredAccountRoleFragment>;
    /** @brief Plan, resolved identity, source slot, and optional terminal receipt. */
    struct ReservedPlan {
        SimAccountRoleFragment simPlan_;
        std::optional<SimSubscriptionId> simResolvedIdentity_;
        SimSlotId simDiscoveredSlot_;
        std::optional<SimInitialRoleFinalizationEvidence> simReceipt_;
    };
    /**
     * @brief One role image and the store images that may replace it.
     *
     * A reload replaces all rows at once, while discovery and each role setter write single columns. A reload must
     * therefore contain the last accepted image and the last write of every kind.
     */
    struct RoleProjection {
        RoleRows simRows_;
        uint64_t simRevision_ {0};
        uint64_t simLastAttempt_ {0};
        SimStoreImageFloor simImageFloor_;
        SimStoreImageFloor simDiscoveryFloor_;
        SimStoreImageFloor simVoiceFloor_;
        SimStoreImageFloor simSmsFloor_;
        bool CoveredBy(const std::optional<SimStorePosition> &image) const
        {
            return simImageFloor_.CoveredBy(image) && simDiscoveryFloor_.CoveredBy(image) &&
                simVoiceFloor_.CoveredBy(image) && simSmsFloor_.CoveredBy(image);
        }
    };
    /** @brief Reports whether an unsettled reservation may belong to the account that is being discovered. */
    static bool MayConcernSameAccount(const ReservedPlan &reserved, const SimAccountRolePlanningInput &input)
    {
        const auto &plan = reserved.simPlan_;
        if (reserved.simReceipt_) {
            return false;
        }
        if (input.simExistingSubscription_) {
            return plan.simSubscription_ == input.simExistingSubscription_ ||
                reserved.simResolvedIdentity_ == input.simExistingSubscription_;
        }
        // Two new accounts without discovery calls can only be told apart by their slots.
        return !input.simDiscoveryCall_ && !plan.simDiscoveryCall_ && !plan.simSubscription_ &&
            reserved.simDiscoveredSlot_ == input.simDiscoveredSlot_;
    }
    /** @brief Keeps the roles that a discovery wrote, and requires later reloads to contain that write. */
    void RecordConfirmedRoles(const SimAccountRoleFragment &plan, const SimInitialRoleFinalizationEvidence &evidence)
    {
        if (!evidence.simHistoricalOnly_) {
            simCurrentRoleProjection_.simDiscoveryFloor_.AcceptWrite(evidence.simPosition_);
        }
        simHistoricalRoleProjection_.simDiscoveryFloor_.AcceptWrite(evidence.simPosition_);
        const SimStoredAccountRoleFragment stored {*evidence.simAssigned_, plan.simVoice_, plan.simSms_,
            plan.simMainCardColumn_, plan.simDataCardColumn_};
        simConfirmedDiscoveryRoles_.insert_or_assign(stored.simSubscription_,
            SimConfirmedDiscoveryRoles {*plan.simDiscoveryCall_, stored, evidence.simHistoricalOnly_});
    }
    /** @brief Indexes reloaded rows by simId; returns nothing for an invalid or repeated simId. */
    static std::optional<RoleRows> IndexRows(const std::vector<SimStoredAccountRoleFragment> &loaded)
    {
        RoleRows rows;
        for (const auto &row : loaded) {
            if (row.simSubscription_.simLegacySimId_ < 0 || !rows.emplace(row.simSubscription_, row).second) {
                return std::nullopt;
            }
        }
        return rows;
    }
    /** @brief Returns Applying when a reload may replace the projection, or the reason to refuse it. */
    SimRoleReloadDisposition CheckReload(const RoleProjection &projection, const SimRoleReloadDelivery &delivery,
        const std::optional<RoleRows> &rows) const
    {
        if (projection.simRevision_ != delivery.simExpectedRevision_ ||
            delivery.simAttempt_ <= projection.simLastAttempt_ ||
            projection.simRevision_ == std::numeric_limits<uint64_t>::max() ||
            simRoleRevision_ == std::numeric_limits<uint64_t>::max()) {
            return SimRoleReloadDisposition::StaleRevision;
        }
        if (!projection.CoveredBy(delivery.simPosition_)) {
            return SimRoleReloadDisposition::InsufficientCoverage;
        }
        // One store image has one content. Different rows for the accepted image mean that the batch is damaged.
        const auto &accepted = projection.simImageFloor_.simPosition_;
        const bool sameImage = accepted && delivery.simPosition_ == accepted;
        if (!rows || (sameImage && *rows != projection.simRows_)) {
            return SimRoleReloadDisposition::InvalidBatch;
        }
        return SimRoleReloadDisposition::Applying;
    }
    /** @brief Current role rows and their mutation/coverage guards. */
    RoleProjection simCurrentRoleProjection_;
    /** @brief Historical role rows and independent reload state. */
    RoleProjection simHistoricalRoleProjection_;
    /** @brief Monotonic reservation token source; maximum rejects new reservations. */
    uint64_t simNextRoleReservationToken_ {0};
    /** @brief Aggregate revision shared by current and historical projection mutations. */
    uint64_t simRoleRevision_ {0};
    /** @brief Unresolved reservations indexed by original token. */
    std::map<uint64_t, ReservedPlan> simReservations_;
    /** @brief Confirmed persisted discovery effects, separate from both read projections. */
    std::map<SimSubscriptionId, SimConfirmedDiscoveryRoles> simConfirmedDiscoveryRoles_;
};
} // namespace OHOS::Telephony::MultiSim
#endif
