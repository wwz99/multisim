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

/** @file Implements observation ordering, storage admission, and late-effect reconciliation. */

#include "account/discovery/discovery_observation_ledger.h"
#include "account/discovery/discovery_projection.h"
#include <limits>

namespace OHOS::Telephony::MultiSim {
const SimDiscoveryObservationLedger::Entry *SimDiscoveryObservationLedger::FindEntry(
    const SimSessionRef &session) const
{
    const auto found = simAccepted_.find(session.simApplication_);
    return found != simAccepted_.end() && found->second.simSession_ == session ? &found->second : nullptr;
}

SimDiscoveryObservationLedger::Entry *SimDiscoveryObservationLedger::FindEntry(const SimSessionRef &session)
{
    const auto found = simAccepted_.find(session.simApplication_);
    return found != simAccepted_.end() && found->second.simSession_ == session ? &found->second : nullptr;
}

void SimDiscoveryObservationLedger::InvalidateSlot(SimSlotId slot)
{
    for (auto &[application, entry] : simAccepted_) {
        if (application.simSlot_ == slot) {
            entry.simValid_ = false;
        }
    }
}

bool SimDiscoveryObservationLedger::AcceptDiscovery(const SimCardDiscoveryObservation &observation)
{
    if (observation.simSession_.simEpoch_ != simRuntimeEpoch_ || observation.simObservationSequence_ == 0 ||
        observation.simIccid_.empty() ||
        observation.simIccid_.compare(0, sizeof(SIM_PRESENT_KEY) - 1, SIM_PRESENT_KEY) == 0) {
        return false;
    }
    // Direct verification publishes the identity once registration succeeds. Keep it retryable
    // while another admission holds this ICCID, including the wait for the final role receipt.
    if (simActiveIccids_.count(observation.simIccid_) != 0) {
        return false;
    }
    const auto &application = observation.simSession_.simApplication_;
    const auto current = simAccepted_.find(application);
    if (current != simAccepted_.end()) {
        const auto &previous = current->second;
        if (observation.simObservationSequence_ <= previous.simSequence_ ||
            observation.simSession_.simSessionGeneration_ < previous.simSession_.simSessionGeneration_ ||
            (observation.simSession_ == previous.simSession_ && previous.simIccid_ != observation.simIccid_)) {
            return false;
        }
    }
    simAccepted_.insert_or_assign(application,
        Entry {observation.simSession_, observation.simObservationSequence_, true, observation.simIccid_});
    return true;
}

bool SimDiscoveryObservationLedger::AcceptInvalidation(const SimCardSessionInvalidation &invalidation)
{
    if (invalidation.simInvalidatedSession_.simEpoch_ != simRuntimeEpoch_ ||
        invalidation.simObservationSequence_ == 0) {
        return false;
    }
    const auto &application = invalidation.simInvalidatedSession_.simApplication_;
    const auto current = simAccepted_.find(application);
    if (current != simAccepted_.end() && (invalidation.simObservationSequence_ <= current->second.simSequence_ ||
        !(current->second.simSession_ == invalidation.simInvalidatedSession_))) {
        return false; // A removal of the previous card must not clear the card that replaced it.
    }
    simAccepted_.insert_or_assign(application,
        Entry {invalidation.simInvalidatedSession_, invalidation.simObservationSequence_, false, {}});
    return true;
}

bool SimDiscoveryObservationLedger::StillCurrent(const SimCardDiscoveryObservation &observation) const
{
    const auto *entry = FindEntry(observation.simSession_);
    return entry && entry->simValid_ && entry->simSequence_ == observation.simObservationSequence_ &&
        entry->simIccid_ == observation.simIccid_;
}

std::optional<bool> SimDiscoveryObservationLedger::MatchesIdentity(const SimSessionRef &session,
    const std::string &iccid) const
{
    const auto *entry = FindEntry(session);
    return entry ? std::make_optional(entry->simIccid_ == iccid) : std::nullopt;
}

bool SimDiscoveryObservationLedger::RevokeIdentity(const SimSessionRef &session, uint64_t sequence)
{
    auto *entry = FindEntry(session);
    if (!entry || entry->simSequence_ != sequence || !entry->simValid_) {
        return false;
    }
    // Preserve the last seen identity and sequence. Only a newer observation of that same
    // identity can reopen discovery within this application session.
    entry->simValid_ = false;
    return true;
}

bool SimDiscoveryObservationLedger::MatchesStore(const SimDiscoveryStoreTicket &ticket,
    const SimBindingIndex &bindings) const
{
    const auto &session = ticket.simObservation_.simSession_;
    return bindings.ReadPositionRevision(session.simApplication_.simSlot_) == ticket.simBindingRevision_ &&
        StillCurrent(ticket.simObservation_) && FindEntry(session)->simAdmission_ == ticket.simAdmission_;
}

std::optional<SimDiscoveryStoreTicket> SimDiscoveryObservationLedger::BeginStore(
    const SimCardDiscoveryObservation &observation, const SimBindingIndex &bindings)
{
    const auto revision = bindings.ReadPositionRevision(observation.simSession_.simApplication_.simSlot_);
    if (!revision || !StillCurrent(observation)) {
        return std::nullopt;
    }
    auto &entry = *FindEntry(observation.simSession_);
    // A repeated observation never writes the row twice, and two slots never write the same ICCID at once.
    if (entry.simAdmission_ != 0 || simActiveIccids_.count(observation.simIccid_) != 0 ||
        simNextAdmissionToken_ == std::numeric_limits<uint64_t>::max()) {
        return std::nullopt;
    }
    entry.simAdmission_ = ++simNextAdmissionToken_;
    entry.simPending_ = true;
    simActiveIccids_.emplace(observation.simIccid_, entry.simAdmission_);
    return SimDiscoveryStoreTicket {observation, entry.simAdmission_, *revision};
}

void SimDiscoveryObservationLedger::ReleaseStore(const SimDiscoveryStoreTicket &ticket)
{
    const auto found = simActiveIccids_.find(ticket.simObservation_.simIccid_);
    if (found != simActiveIccids_.end() && found->second == ticket.simAdmission_) {
        simActiveIccids_.erase(found);
    }
}

bool SimDiscoveryObservationLedger::EndPreparationFailure(const SimDiscoveryStoreTicket &ticket, bool callFinished,
    const SimBindingIndex &bindings)
{
    if (!callFinished || !MatchesStore(ticket, bindings)) {
        return false;
    }
    auto &entry = *FindEntry(ticket.simObservation_.simSession_);
    if (!entry.simPending_) {
        return false;
    }
    entry.simPending_ = false;
    entry.simEffect_ = SimEffectKnowledge::NotSent; // Lookup or role planning failed; no row write was issued.
    entry.simCallFinished_ = callFinished;
    ReleaseStore(ticket);
    return true;
}

std::optional<SimDiscoveryStoreTicket> SimDiscoveryObservationLedger::RetryAfterKnownNoEffect(
    const SimDiscoveryStoreTicket &ticket, const SimBindingIndex &bindings)
{
    if (!MatchesStore(ticket, bindings)) {
        return std::nullopt;
    }
    auto &entry = *FindEntry(ticket.simObservation_.simSession_);
    if (entry.simPending_ || !entry.simCallFinished_ || simActiveIccids_.count(ticket.simObservation_.simIccid_) ||
        simNextAdmissionToken_ == std::numeric_limits<uint64_t>::max() ||
        (entry.simEffect_ != SimEffectKnowledge::NotSent && entry.simEffect_ != SimEffectKnowledge::Rejected &&
            entry.simEffect_ != SimEffectKnowledge::ConfirmedNotApplied)) {
        return std::nullopt;
    }
    entry.simAdmission_ = ++simNextAdmissionToken_;
    entry.simPending_ = true;
    entry.simEffect_ = SimEffectKnowledge::NotSent;
    entry.simCallFinished_ = false;
    simActiveIccids_.emplace(ticket.simObservation_.simIccid_, entry.simAdmission_);
    return SimDiscoveryStoreTicket {ticket.simObservation_, entry.simAdmission_, ticket.simBindingRevision_};
}

/**
 * @brief Settles the original storage effect and publishes a binding only while current.
 *
 * Unknown or applied effects retain reconciliation responsibility when the
 * observation is no longer publishable. Known no-effect outcomes release the
 * ICCID reservation immediately.
 */
SimDiscoveryStoreAcceptance SimDiscoveryObservationLedger::CompleteStored(const SimDiscoveryStoreTicket &ticket,
    SimEffectKnowledge effect, std::optional<SimSubscriptionId> identity, bool callFinished, SimBindingIndex &bindings,
    bool allowBinding)
{
    const auto found = simAccepted_.find(ticket.simObservation_.simSession_.simApplication_);
    if (found != simAccepted_.end() && found->second.simAdmission_ == ticket.simAdmission_ &&
        !found->second.simPending_) {
        return {false, false, true};
    }
    const bool mayHaveWritten = effect == SimEffectKnowledge::Unknown || effect == SimEffectKnowledge::ConfirmedApplied;
    if (!MatchesStore(ticket, bindings)) {
        return {false, mayHaveWritten, false};
    }
    auto &entry = found->second;
    entry.simPending_ = false;
    entry.simEffect_ = effect;
    entry.simCallFinished_ = callFinished;
    if (!allowBinding || effect != SimEffectKnowledge::ConfirmedApplied || !identity) {
        if (!mayHaveWritten) {
            ReleaseStore(ticket);
        }
        return {false, mayHaveWritten, false};
    }
    const bool accepted = bindings.AcceptBinding(ticket.simObservation_.simSession_.simApplication_.simSlot_, *identity,
        ticket.simBindingRevision_);
    if (accepted) {
        ReleaseStore(ticket);
    }
    return {accepted, !accepted, false};
}

SimDiscoveryStoreAcceptance SimDiscoveryObservationLedger::ReconcileStored(const SimDiscoveryStoreTicket &ticket,
    SimEffectKnowledge effect, std::optional<SimSubscriptionId> identity, bool callFinished)
{
    const auto found = simAccepted_.find(ticket.simObservation_.simSession_.simApplication_);
    if (found == simAccepted_.end() || found->second.simAdmission_ != ticket.simAdmission_) {
        return {false, false, true};
    }
    if (!callFinished) {
        return {false, effect == SimEffectKnowledge::Unknown, false};
    }
    found->second.simPending_ = false;
    found->second.simEffect_ = effect;
    found->second.simCallFinished_ = true;
    if (identity && effect == SimEffectKnowledge::ConfirmedApplied) {
        ReleaseStore(ticket);
    }
    return {false, !identity || effect == SimEffectKnowledge::Unknown, false};
}
} // namespace OHOS::Telephony::MultiSim
