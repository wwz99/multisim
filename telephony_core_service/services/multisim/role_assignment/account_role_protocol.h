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
        for (const auto &[token, reserved] : simReservations_) {
            (void)token;
            if (reserved.simReceipt_) {
                continue;
            }
            if (input.simExistingSubscription_) {
                if (reserved.simPlan_.simSubscription_ == input.simExistingSubscription_ ||
                    reserved.simResolvedIdentity_ == input.simExistingSubscription_) {
                    return std::nullopt;
                }
            } else if (!input.simDiscoveryCall_ && !reserved.simPlan_.simDiscoveryCall_ &&
                !reserved.simPlan_.simSubscription_ && reserved.simDiscoveredSlot_ == input.simDiscoveredSlot_) {
                return std::nullopt;
            }
        }
        if (simNextRoleReservationToken_ == std::numeric_limits<uint64_t>::max()) {
            return std::nullopt;
        }
        const bool main = input.simUseLegacySingleSlotRoles_;
        SimAccountRoleFragment plan {input.simExistingSubscription_,
            {simNextRoleReservationToken_ + 1, simRoleRevision_}, main, main, main, main,
            !input.simExistingSubscription_ || main, input.simDiscoveryCall_};
        simReservations_.emplace(plan.simReservation_.simToken_,
            ReservedPlan {plan, std::nullopt, input.simDiscoveredSlot_, std::nullopt});
        ++simNextRoleReservationToken_;
        return plan;
    }
    /** @brief Returns whether an exact reservation is still unresolved and owned. */
    bool StillOwns(const SimAccountRoleFragment &plan) const
    {
        const auto found = simReservations_.find(plan.simReservation_.simToken_);
        return found != simReservations_.end() && !found->second.simReceipt_ &&
            SamePlan(found->second.simPlan_, plan) &&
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
        if (found == simReservations_.end() || !SamePlan(found->second.simPlan_, plan) ||
            !MayFinalizeInitialRoles(evidence)) {
            return false;
        }
        auto &reserved = found->second;
        if (reserved.simReceipt_) {
            return *reserved.simReceipt_ == evidence;
        }
        if (plan.simDiscoveryCall_ && (evidence.simDiscoveryCall_ != plan.simDiscoveryCall_ ||
            (evidence.simStorageEffect_ == SimEffectKnowledge::ConfirmedApplied &&
             (!evidence.simAssigned_ || !(reserved.simResolvedIdentity_ == evidence.simAssigned_))))) {
            return false;
        }
        if (plan.simDiscoveryCall_) {
            if (evidence.simStorageEffect_ == SimEffectKnowledge::ConfirmedApplied && plan.simIncludeInStorage_) {
                const auto id = *evidence.simAssigned_;
                if (!evidence.simHistoricalOnly_) {
                    simCurrentRoleProjection_.simDiscovery_.Set(evidence.simPosition_);
                }
                simHistoricalRoleProjection_.simDiscovery_.Set(evidence.simPosition_);
                simConfirmedDiscoveryRoles_.insert_or_assign(id,
                    SimConfirmedDiscoveryRoles {*plan.simDiscoveryCall_,
                        {id, plan.simVoice_, plan.simSms_, plan.simMainCardColumn_, plan.simDataCardColumn_},
                        evidence.simHistoricalOnly_});
            }
            reserved.simReceipt_ = evidence;
        } else {
            simReservations_.erase(found);
        }
        return true;
    }
    /** @brief Removes an exact finalized discovery receipt after observation. */
    void ConfirmReceipt(const SimAccountRoleFragment &plan, const SimInitialRoleFinalizationEvidence &evidence)
    {
        const auto found = simReservations_.find(plan.simReservation_.simToken_);
        if (found != simReservations_.end() && SamePlan(found->second.simPlan_, plan) &&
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
     * @brief Applies a synchronous rows/attempt/revision reload delivery.
     * @return True only when the internally constructed delivery is accepted.
     */
    bool AcceptReloadSet(const std::vector<SimStoredAccountRoleFragment> &rows, uint64_t attempt,
        uint64_t expectedRevision, bool historical)
    {
        SimRoleReloadDelivery delivery {{}, attempt, expectedRevision, historical, {}, rows};
        AcceptReloadSet(delivery);
        return delivery.simReceipt_.load() == SimRoleReloadDisposition::Accepted;
    }
    /**
     * @brief Validates and atomically applies one current or historical reload.
     * Acceptance requires an Available receipt, exact revision, newer attempt,
     * sufficient Store-position coverage, unique valid sparse identities, and a
     * compatible image at an existing position floor.
     */
    void AcceptReloadSet(const SimRoleReloadDelivery &delivery)
    {
        auto &projection = delivery.simHistorical_ ? simHistoricalRoleProjection_ : simCurrentRoleProjection_;
        auto available = SimRoleReloadDisposition::Available;
        if (delivery.simReceipt_.load() != available) {
            return;
        }
        if (projection.simRevision_ != delivery.simExpectedRevision_ ||
            delivery.simAttempt_ <= projection.simLastAttempt_ ||
            projection.simRevision_ == std::numeric_limits<uint64_t>::max() ||
            simRoleRevision_ == std::numeric_limits<uint64_t>::max()) {
            (void)delivery.simReceipt_.compare_exchange_strong(available, SimRoleReloadDisposition::StaleRevision);
            return;
        }
        if (!projection.simImage_.CoveredBy(delivery.simPosition_) ||
            !projection.simDiscovery_.CoveredBy(delivery.simPosition_) ||
            !projection.simVoice_.CoveredBy(delivery.simPosition_) ||
            !projection.simSms_.CoveredBy(delivery.simPosition_)) {
            (void)delivery.simReceipt_.compare_exchange_strong(available,
                SimRoleReloadDisposition::InsufficientCoverage);
            return;
        }
        std::map<SimSubscriptionId, SimStoredAccountRoleFragment> next;
        for (const auto &row : delivery.simRows_) {
            if (row.simSubscription_.simLegacySimId_ < 0 || !next.emplace(row.simSubscription_, row).second) {
                (void)delivery.simReceipt_.compare_exchange_strong(available, SimRoleReloadDisposition::InvalidBatch);
                return;
            }
        }
        if (projection.simImage_.simFloor_ && delivery.simPosition_ == projection.simImage_.simFloor_ &&
            next != projection.simRows_) {
            (void)delivery.simReceipt_.compare_exchange_strong(available, SimRoleReloadDisposition::InvalidBatch);
            return;
        }
        if (!delivery.simReceipt_.compare_exchange_strong(available, SimRoleReloadDisposition::Applying)) {
            return;
        }
        if (next != projection.simRows_) {
            projection.simRows_.swap(next);
            ++projection.simRevision_;
            ++simRoleRevision_;
        }
        projection.simLastAttempt_ = delivery.simAttempt_;
        if (delivery.simPosition_) {
            projection.simImage_.Set(delivery.simPosition_);
        }
        delivery.simReceipt_.store(SimRoleReloadDisposition::Accepted);
    }
    /** @brief Returns whether any reservation with storage responsibility is unresolved. */
    bool HasPendingStorageRoles() const
    {
        for (const auto &[token, reserved] : simReservations_) {
            (void)token;
            if (reserved.simPlan_.simIncludeInStorage_ && !reserved.simReceipt_) {
                return true;
            }
        }
        return false;
    }
    /** @brief Establishes Store-position floors for a local Provider role mutation. */
    void ProtectProviderRole(SimDefaultRole role, std::optional<SimStorePosition> position)
    {
        (role == SimDefaultRole::Voice ? simCurrentRoleProjection_.simVoice_ : simCurrentRoleProjection_.simSms_)
            .Set(position);
        (role == SimDefaultRole::Voice ? simHistoricalRoleProjection_.simVoice_ : simHistoricalRoleProjection_.simSms_)
            .Set(position);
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
    /** @brief Returns whether all identity, reservation, and role-plan fields match. */
    static bool SamePlan(const SimAccountRoleFragment &a, const SimAccountRoleFragment &b)
    {
        return a.simSubscription_ == b.simSubscription_ && a.simReservation_.simToken_ == b.simReservation_.simToken_ &&
            a.simReservation_.simAssignmentRevision_ == b.simReservation_.simAssignmentRevision_ &&
            a.simVoice_ == b.simVoice_ && a.simSms_ == b.simSms_ && a.simMainCardColumn_ == b.simMainCardColumn_ &&
            a.simDataCardColumn_ == b.simDataCardColumn_ && a.simIncludeInStorage_ == b.simIncludeInStorage_ &&
            a.simDiscoveryCall_ == b.simDiscoveryCall_;
    }
    /** @brief Plan, resolved identity, source slot, and optional terminal receipt. */
    struct ReservedPlan {
        SimAccountRoleFragment simPlan_;
        std::optional<SimSubscriptionId> simResolvedIdentity_;
        SimSlotId simDiscoveredSlot_;
        std::optional<SimInitialRoleFinalizationEvidence> simReceipt_;
    };
    /** @brief Store-position floor protecting one projection component from stale reloads. */
    struct Protection {
        bool simKnown_ {false};
        std::optional<SimStorePosition> simFloor_;
        /** @brief Returns whether a delivered position covers the established floor. */
        bool CoveredBy(const std::optional<SimStorePosition> &position) const
        { return !simKnown_ || (simFloor_ && position && position->Covers(*simFloor_)); }
        /** @brief Establishes or raises a floor without accepting an older position. */
        void Set(std::optional<SimStorePosition> position)
        {
            if (simKnown_ && simFloor_ && position && !position->Covers(*simFloor_)) {
                position.reset();
            }
            simKnown_ = true;
            simFloor_ = position;
        }
    };
    /** @brief One role image and its independent revision/Store coverage state. */
    struct RoleProjection {
        std::map<SimSubscriptionId, SimStoredAccountRoleFragment> simRows_;
        uint64_t simRevision_ {0};
        uint64_t simLastAttempt_ {0};
        Protection simImage_;
        Protection simDiscovery_;
        Protection simVoice_;
        Protection simSms_;
    };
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
