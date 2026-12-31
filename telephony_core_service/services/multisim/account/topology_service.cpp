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

/** @file Implements Account discovery, binding publication, reload, and Primary fact exposure. */

#include "account/legacy_entry.h"
#include "account/topology_service.h"
#include <algorithm>
#include <set>
#include <utility>

namespace OHOS::Telephony::MultiSim {
SimTopologyService::SimTopologyService(const SimSlotCatalog &catalog, SimAccountStore &store, SimRuntimeEpoch epoch,
    std::function<std::optional<SimLegacyAccountSlotFacts>(SimSlotId)> readLegacySlotFacts)
    : simBindingIndex_(catalog),
      simDiscoveryObservationLedger_(epoch),
      simStorePort_(store),
      simReadLegacySlotFacts_(std::move(readLegacySlotFacts)),
      simUseLegacySingleSlotRoles_(catalog.IsLegacySingleSlotConfiguration()),
      simDiscoveryEpoch_(epoch),
      simSupportsMetadata_(store.SupportsMetadata()),
      simHasIndependentMetadataFields_(store.HasIndependentMetadataFields()),
      simMetadataOperations_(epoch, SimRequestOwner::AccountMetadata),
      simActivationProgress_(epoch)
{}

void SimTopologyService::BindRolePlanner(SimAccountRolePlanningPort &roles)
{
    // Assembly binds once before publication. Neither service owns the other's lifetime.
    simAccountRolePlanningPort_ = &roles;
}

bool SimTopologyService::AcceptSlotAssembly(SimSlotId slot, bool assembled)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simBindingIndex_.AcceptAssemblyState(slot, assembled);
}

std::optional<SimActivationTransition> SimTopologyService::PrepareActivationProgress(
    const SimActivationTransition &transition)
{
    return simActivationProgress_.Prepare(transition);
}

bool SimTopologyService::BeginActivationProgress(const SimActivationTransition &transition)
{
    return simActivationProgress_.Begin(transition);
}

bool SimTopologyService::AcceptActivationProgress(const SimStepRef &owner, const SimSessionRef &session,
    bool inProgress)
{
    return simActivationProgress_.Accept(owner, session, inProgress);
}

bool SimTopologyService::ReadLegacyActivationProgress(SimSlotId slot) const
{
    return simActivationProgress_.ReadLegacy(slot);
}

std::optional<SimRequestId> SimTopologyService::BeginRouteMapping(const SimStepRef &, SimSlotTarget)
{
    return std::nullopt;
}

std::optional<SimPrimaryTargetFacts> SimTopologyService::ReadPrimaryTarget(SimSlotId slot) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto binding = simBindingIndex_.Find(slot);
    if (!binding) {
        return std::nullopt;
    }
    const auto account = simAccounts_.Read(binding->simSubscription_);
    if (!account || account->simIccid_.empty() || !account->simCurrent_) {
        return std::nullopt;
    }
    return SimPrimaryTargetFacts {*binding, account->simIccid_, account->simCurrent_->simActive_};
}

/**
 * @brief Runs a Role Assignment admission registration against revalidated Account facts.
 *
 * The callback must only register the short effect under Role Assignment. The
 * Account lock deliberately spans the check and callback to prevent a binding
 * or active-projection change between them.
 */
bool SimTopologyService::WithCurrentPrimaryTarget(const SimPrimaryTargetFacts &expected,
    const std::function<void()> &admit) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto actual = ReadPrimaryTarget(expected.simBinding_.simSlot_);
    if (!actual || !actual->simActive_ || !actual->SameAccount(expected)) {
        return false;
    }
    admit(); // The caller registers its effect while the facts cannot change. It must not do I/O or deliver results.
    return true;
}

bool SimTopologyService::WithCurrentDefaultDataTarget(const SimPrimaryTargetFacts &target,
    const std::function<void()> &accept) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto current = ReadPrimaryTarget(target.simBinding_.simSlot_);
    // An inactive account is accepted here: default Data addresses the slot, unlike Primary.
    if (!current || !current->SameAccount(target)) {
        return false;
    }
    accept();
    return true;
}

void SimTopologyService::AcceptCardDiscoveryObservation(const SimCardDiscoveryObservation &observation)
{
    (void)DiscoverAccount(observation);
}

bool SimTopologyService::RegisterCardDiscoveryObservation(const SimCardDiscoveryObservation &observation)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simIsAcceptingDiscovery_ && !simRemovingSlots_.count(observation.simSession_.simApplication_.simSlot_) &&
        simBindingIndex_.CanObserve(observation.simSession_.simApplication_) &&
        simDiscoveryObservationLedger_.AcceptDiscovery(observation);
}

std::optional<bool> SimTopologyService::MatchesObservedIdentity(const SimSessionRef &session,
    const std::string &iccid) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simDiscoveryObservationLedger_.MatchesIdentity(session, iccid);
}

bool SimTopologyService::RevokePendingIdentity(const SimSessionRef &session, uint64_t sequence)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto source = simBindingIndex_.Source(session.simApplication_.simSlot_);
    return (!source || !(*source == session)) && simDiscoveryObservationLedger_.RevokeIdentity(session, sequence);
}

std::optional<SimDiscoveryStoreTicket> SimTopologyService::AdmitDiscovery(
    const SimCardDiscoveryObservation &observation)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    if (!simIsAcceptingDiscovery_ || !simAccountRolePlanningPort_ ||
        simRemovingSlots_.count(observation.simSession_.simApplication_.simSlot_) ||
        !simBindingIndex_.CanObserve(observation.simSession_.simApplication_)) {
        return std::nullopt;
    }
    const auto known = simAccounts_.FindByIccid(observation.simIccid_);
    if (known && HasPendingMetadata(*known, SimAccountMetadataField::Label)) {
        return std::nullopt; // The discovery could overwrite the label that is being stored.
    }
    if (!simDiscoveryObservationLedger_.StillCurrent(observation) &&
        !simDiscoveryObservationLedger_.AcceptDiscovery(observation)) {
        return std::nullopt;
    }
    const auto ticket = simDiscoveryObservationLedger_.BeginStore(observation, simBindingIndex_);
    if (ticket) {
        simPendingDiscoveries_.emplace(ticket->simAdmission_, PendingDiscovery {*ticket});
    }
    return ticket;
}

bool SimTopologyService::AcceptDiscoveryMatch(const SimDiscoveryStoreTicket &ticket,
    const SimAccountIdentityMatch &matched)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    simPendingDiscoveries_.at(ticket.simAdmission_).simPhase_ = DiscoveryPhase::Planning;
    const auto &observation = ticket.simObservation_;
    if (matched.simLegacyResult_ != 0 || !simIsAcceptingDiscovery_ ||
        !simDiscoveryObservationLedger_.CanPublish(ticket, simBindingIndex_)) {
        return false;
    }
    const auto known = simAccounts_.FindByIccid(observation.simIccid_);
    if (!matched.simExisting_) {
        return !known; // An account that is known here must also have a row in the store.
    }
    const auto stored = matched.simExisting_->simSubscription_;
    return matched.simExisting_->simIccid_ == observation.simIccid_ && stored.simLegacySimId_ >= 0 &&
        (!known || *known == stored) &&
        simBindingIndex_.PrepareBinding(observation.simSession_.simApplication_.simSlot_, stored,
            ticket.simBindingRevision_).has_value();
}

bool SimTopologyService::GrantDiscoveryWrite(const SimDiscoveryStoreTicket &ticket,
    const SimAccountDiscoveryWritePlan &plan, const std::optional<SimAccountStorageRow> &existing)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    if (!simIsAcceptingDiscovery_ || !simDiscoveryObservationLedger_.CanPublish(ticket, simBindingIndex_) ||
        !simBindingIndex_.CanObserve(ticket.simObservation_.simSession_.simApplication_)) {
        return false;
    }
    auto &pending = simPendingDiscoveries_.at(ticket.simAdmission_);
    pending.simMatched_ = existing;
    pending.simPlan_ = plan;
    pending.simPhase_ = DiscoveryPhase::Writing;
    return true;
}

/**
 * @brief Executes discovery's match, role planning, original write, and final acceptance.
 *
 * Observation/admission state is fixed under the commit lock. Match and write
 * calls run unlocked, with current observation, binding revision, pending
 * metadata, and Role reservation rechecked before and after each Owner transfer.
 */
SimDiscoveryAcceptance SimTopologyService::DiscoverAccount(const SimCardDiscoveryObservation &observation)
{
    SimDiscoveryAcceptance rejected {};
    const auto ticket = AdmitDiscovery(observation);
    if (!ticket) {
        return rejected;
    }
    rejected.simObservationAdmitted_ = true;
    const SimDiscoveryCallRef call {simDiscoveryEpoch_, ticket->simAdmission_};

    // Look up whether the store already knows this card.
    const auto matched = simStorePort_.MatchDiscoveryAccount(call, observation.simIccid_);
    rejected.simStorage_ = {matched.simLegacyResult_, false, matched.simCallFinished_};
    if (!matched.simCallFinished_) {
        MarkDiscoveryReturned(call);
        return rejected;
    }
    if (!AcceptDiscoveryMatch(*ticket, matched)) {
        FinishWithoutWrite(call);
        return rejected;
    }

    // Resolve device facts once before reserving any columns. A stored eSIM cannot move to a physical card.
    const auto slot = observation.simSession_.simApplication_.simSlot_;
    const auto slotFacts = simReadLegacySlotFacts_ ? simReadLegacySlotFacts_(slot) : std::nullopt;
    const bool isEsim = slotFacts ? slotFacts->simIsEsim_ : observation.simIsEsim_;
    if ((simReadLegacySlotFacts_ && !slotFacts) ||
        (matched.simExisting_ && matched.simExisting_->simIsEsim_ && !isEsim)) {
        FinishWithoutWrite(call);
        return rejected;
    }

    // Let Role Assignment choose and reserve the role columns, because they are written with the account columns.
    const auto existing = matched.simExisting_ ? std::make_optional(matched.simExisting_->simSubscription_) :
        std::nullopt;
    const auto role = simAccountRolePlanningPort_->PrepareAccountRoleFragment(
        {existing, slot, simUseLegacySingleSlotRoles_, call});
    if (!role) {
        FinishWithoutWrite(call);
        return rejected;
    }
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        simPendingDiscoveries_.at(call.simAdmission_).simRolePlan_ = role;
    }
    // Account selects the write mask. A mixed-layout reactivation can omit the label entirely.
    auto label = observation.simLegacyLabel_;
    if (!label && slotFacts) {
        const auto write = existing ? SimLegacyDiscoveryWrite::UPDATE : SimLegacyDiscoveryWrite::INSERT;
        label = ResolveLegacyDiscoveryLabel(*slotFacts, observation.simIccid_, write);
    }
    const SimAccountDiscoveryWritePlan plan {observation, ticket->simBindingRevision_, existing,
        {slot, observation.simIccid_, label, observation.simActive_, isEsim},
        *role, call};

    // Write the row once. The last check and the permission to write happen under the same lock as SealDiscovery.
    if (!simAccountRolePlanningPort_->StillOwnsInitialRoleReservation(*role) ||
        !GrantDiscoveryWrite(*ticket, plan, matched.simExisting_)) {
        FinishWithoutWrite(call);
        return rejected;
    }
    auto accepted = ContinueDiscovery(call, simStorePort_.WriteDiscoveredAccount(plan));
    accepted.simObservationAdmitted_ = true;
    return accepted;
}

void SimTopologyService::MarkDiscoveryReturned(SimDiscoveryCallRef call)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto found = simPendingDiscoveries_.find(call.simAdmission_);
    if (found == simPendingDiscoveries_.end()) {
        return;
    }
    auto &pending = found->second;
    if (pending.simPhase_ == DiscoveryPhase::Matching) {
        pending.simPhase_ = DiscoveryPhase::WaitingMatch;
    }
    if (pending.simPhase_ == DiscoveryPhase::Writing) {
        pending.simPhase_ = DiscoveryPhase::WaitingEvidence;
    }
    pending.simExecuting_ = false;
}

void SimTopologyService::FinishWithoutWrite(SimDiscoveryCallRef call)
{
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        auto &pending = simPendingDiscoveries_.at(call.simAdmission_);
        if (pending.simRolePlan_) {
            pending.simFinalization_ = SimInitialRoleFinalizationEvidence {true, SimEffectKnowledge::NotSent, true,
                call};
            pending.simPhase_ = DiscoveryPhase::Finalizing;
        } else {
            simDiscoveryObservationLedger_.ReleaseStore(pending.simTicket_);
            simPendingDiscoveries_.erase(call.simAdmission_);
            return;
        }
    }
    (void)FinalizeDiscovery(call);
}

bool SimTopologyService::PendingDiscovery::ProvesApplied() const
{
    return simPhase_ == DiscoveryPhase::WaitingEvidence && simPlan_ && simCallFinished_ &&
        simApplied_ == simPlan_->Columns() && simAssigned_ && simAssigned_->simLegacySimId_ >= 0;
}

bool SimTopologyService::PendingDiscovery::ProvesNotApplied() const
{
    return simPhase_ == DiscoveryPhase::WaitingEvidence && simPlan_ && simCallFinished_ &&
        simNotApplied_ == simPlan_->Columns();
}

bool SimTopologyService::PendingDiscovery::IsFinalDisposition(const SimAccountDiscoveryStoreResult &result) const
{
    const auto &proof = *result.simEvidence_;
    if (!result.simCallFinished_) {
        return false;
    }
    if (proof.simApplied_ == simPlan_->Columns() && proof.simNotApplied_ == 0) {
        return result.simAssignedSubscription_ && result.simWriteConfirmed_ &&
            result.simEffect_ == SimEffectKnowledge::ConfirmedApplied;
    }
    return proof.simNotApplied_ == simPlan_->Columns() && proof.simApplied_ == 0 &&
        !result.simWriteConfirmed_ && result.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied;
}

void SimTopologyService::PendingDiscovery::IsolateAssignedAlias(const SimAccountRegistry &accounts)
{
    if (!simAssigned_) {
        return;
    }
    const auto owner = accounts.Read(*simAssigned_);
    if (!owner || owner->simIccid_ == simTicket_.simObservation_.simIccid_) {
        return;
    }

    // Only the registry can disprove a tentative insert ID. The plan still pins an existing row's ID.
    simPhase_ = DiscoveryPhase::ConflictingEvidence;
    if (!simPlan_->simExistingSubscription_) {
        simAssigned_.reset();
    }
}

bool SimTopologyService::PendingDiscovery::MergeEffect(const SimAccountDiscoveryStoreResult &result,
    uint16_t appliedColumns, uint16_t unwrittenColumns)
{
    const bool applied = simEffectConstraint_ == EffectConstraint::APPLIED || result.simWriteConfirmed_ ||
        result.simEffect_ == SimEffectKnowledge::ConfirmedApplied;
    const bool unwritten = simEffectConstraint_ == EffectConstraint::UNWRITTEN ||
        result.simEffect_ == SimEffectKnowledge::NotSent || result.simEffect_ == SimEffectKnowledge::Rejected ||
        result.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied;

    // An empty mask can still contradict earlier columns. Unknown alone allows a genuine mixed result.
    if ((applied && (unwritten || unwrittenColumns != 0)) || (unwritten && appliedColumns != 0)) {
        return false;
    }
    if (applied) {
        simEffectConstraint_ = EffectConstraint::APPLIED;
    } else if (unwritten) {
        simEffectConstraint_ = EffectConstraint::UNWRITTEN;
    }
    return true;
}

void SimTopologyService::PendingDiscovery::MergeEvidence(const SimAccountDiscoveryStoreResult &result,
    const SimAccountRegistry &accounts)
{
    const auto columns = simPlan_->Columns();
    const auto &evidence = *result.simEvidence_;
    const auto &assigned = result.simAssignedSubscription_;
    const bool unplannedColumns = ((evidence.simApplied_ | evidence.simNotApplied_) & ~columns) != 0;
    // The registry may have changed during the unlocked evidence read. An alias requires a full correction.
    IsolateAssignedAlias(accounts);
    const auto owner = assigned ? accounts.Read(*assigned) : std::nullopt;
    const bool otherIdentity = assigned && (assigned->simLegacySimId_ < 0 ||
        (owner && owner->simIccid_ != simTicket_.simObservation_.simIccid_) ||
        (simAssigned_ && !(*simAssigned_ == *assigned)) ||
        (simPlan_->simExistingSubscription_ && !(*simPlan_->simExistingSubscription_ == *assigned)));
    if (unplannedColumns || otherIdentity) {
        simPhase_ = DiscoveryPhase::ConflictingEvidence;
        return;
    }

    // Only a self-contained final correction can replace the disputed masks and effect.
    const bool disputed = simPhase_ == DiscoveryPhase::PartialWrite || simPhase_ == DiscoveryPhase::ConflictingEvidence;
    if (disputed && IsFinalDisposition(result)) {
        simPhase_ = DiscoveryPhase::WaitingEvidence;
        simEffectConstraint_ = EffectConstraint::UNSPECIFIED;
        simApplied_ = 0;
        simNotApplied_ = 0;
        simPosition_.reset();
    }
    if (simPhase_ == DiscoveryPhase::ConflictingEvidence) {
        return;
    }

    // Check both within-fragment overlap and reversals across reads before retaining any new columns.
    const auto applied = static_cast<uint16_t>(simApplied_ | evidence.simApplied_);
    const auto unwritten = static_cast<uint16_t>(simNotApplied_ | evidence.simNotApplied_);
    if ((applied & unwritten) != 0 || !MergeEffect(result, applied, unwritten)) {
        simPhase_ = DiscoveryPhase::ConflictingEvidence;
        return;
    }
    if (simPhase_ == DiscoveryPhase::PartialWrite) {
        return; // Compatible fragments cannot change a complete split or its original assignment.
    }
    if (evidence.simApplied_ == columns && simApplied_ != columns) {
        simPosition_ = result.simPosition_;
    }
    simApplied_ = applied;
    simNotApplied_ = unwritten;
    if (assigned) {
        simAssigned_ = assigned;
    }
    simCallFinished_ = simCallFinished_ || result.simCallFinished_;
    if (simCallFinished_ && (simApplied_ | simNotApplied_) == columns && simApplied_ && simNotApplied_) {
        simPhase_ = DiscoveryPhase::PartialWrite;
    }
}

/**
 * @brief Accumulates storage evidence and, once complete, publishes Account effects.
 *
 * Partial column evidence is merged only when it does not contradict the planned
 * mask or prior identity. A complete applied write is accepted into Role
 * Assignment, Account, and Binding in that order; final receipt remains retained
 * until Role Assignment acknowledges it.
 */
SimDiscoveryAcceptance SimTopologyService::ContinueDiscovery(SimDiscoveryCallRef call,
    const std::optional<SimAccountDiscoveryStoreResult> &result)
{
    SimDiscoveryAcceptance acceptance {};
    bool applied = false;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        auto &pending = simPendingDiscoveries_.at(call.simAdmission_);
        const bool attributed = result && result->simEvidence_ && result->simEvidence_->simCall_ == call;
        if (result && pending.simPhase_ == DiscoveryPhase::Writing) {
            pending.simOriginalLegacyResult_ = result->simLegacyResult_; // Later evidence never replaces it.
            pending.simPhase_ = DiscoveryPhase::WaitingEvidence;
            // The write itself identifies the call. Its effect constrains subsequent proof even without
            // attributed columns, but cannot supply an assigned ID, a completion witness or a column mask.
            if (!attributed && !pending.MergeEffect(*result, pending.simApplied_, pending.simNotApplied_)) {
                pending.simPhase_ = DiscoveryPhase::ConflictingEvidence;
            }
        }
        acceptance.simLegacyResult_ = pending.simOriginalLegacyResult_;
        if (result) {
            acceptance.simStoredSubscription_ = result->simAssignedSubscription_;
            acceptance.simStorage_ = {pending.simOriginalLegacyResult_, result->simWriteConfirmed_,
                result->simCallFinished_};
        }
        if (attributed) {
            pending.MergeEvidence(*result, simAccounts_);
        }
        applied = pending.ProvesApplied();
        if (!applied && !pending.ProvesNotApplied()) {
            pending.simExecuting_ = false;
            return acceptance;
        }
        if (!applied) {
            pending.simFinalization_ = SimInitialRoleFinalizationEvidence {true,
                SimEffectKnowledge::ConfirmedNotApplied, true, call};
            pending.simPhase_ = DiscoveryPhase::Finalizing;
        }
    }
    if (applied && !PublishDiscoveredAccount(call, acceptance)) {
        return acceptance;
    }
    (void)FinalizeDiscovery(call);
    return acceptance;
}

bool SimTopologyService::TryProjectRole(PendingDiscovery &pending, std::unique_lock<std::recursive_mutex> &guard)
{
    // Another card may have claimed the tentative ID since ContinueDiscovery released the lock.
    pending.IsolateAssignedAlias(simAccounts_);
    if (!pending.ProvesApplied()) {
        return false;
    }
    // A second call must not overtake this handoff and finalize the same ID while the lock is released.
    for (const auto &entry : simPendingDiscoveries_) {
        if (entry.second.simProjectingRole_ && entry.second.simAssigned_ == pending.simAssigned_) {
            return false;
        }
    }
    const auto identity = *pending.simAssigned_;
    const auto role = *pending.simRolePlan_;
    pending.simProjectingRole_ = true;
    guard.unlock();
    const bool accepted = simAccountRolePlanningPort_->AcceptDiscoveredRoleProjection(role, identity);
    guard.lock();
    pending.simProjectingRole_ = false;
    return accepted;
}

/**
 * @brief Publishes a stored row to Role Assignment, Account and Binding, in that order.
 *
 * The row may have been written for a card that has been removed meanwhile. The account then appears only in the
 * Historical view and no binding is published.
 */
bool SimTopologyService::PublishDiscoveredAccount(SimDiscoveryCallRef call, SimDiscoveryAcceptance &acceptance)
{
    std::unique_lock<std::recursive_mutex> guard(simCommitMutex_);
    // The executing call retains its entry across the unlocked role transfer.
    auto &pending = simPendingDiscoveries_.find(call.simAdmission_)->second;
    if (!TryProjectRole(pending, guard)) {
        pending.simExecuting_ = false;
        return false;
    }

    // Recheck the live session after Role Assignment returns before publishing any binding.
    const auto identity = *pending.simAssigned_;
    const auto &fields = pending.simPlan_->simAccountFields_;
    const auto &source = pending.simTicket_.simObservation_.simSession_;
    const bool current = simDiscoveryObservationLedger_.CanPublish(pending.simTicket_, simBindingIndex_) &&
        simBindingIndex_.CanObserve(source.simApplication_);
    const auto binding = current ? simBindingIndex_.PrepareBinding(source.simApplication_.simSlot_, identity,
        pending.simTicket_.simBindingRevision_) : std::nullopt;
    SimAccountProjection projection {{}, {}, fields.simLegacyLabel_, std::nullopt, fields.simActive_, {},
        fields.simLegacyPosition_, fields.simIsEsim_};
    if (pending.simMatched_) {
        projection.simDisplayName_ = pending.simMatched_->simName_;
        projection.simDisplayNumber_ = pending.simMatched_->simNumber_;
        projection.simImsPreference_ = pending.simMatched_->simImsPreference_;
        projection.simOperatorName_ = pending.simMatched_->simOperatorName_;
        if (!fields.simLegacyLabel_) {
            // A recreated Current view prefers a known cached label and can use the matched row when it is unknown.
            const auto cached = simAccounts_.ReadProjection(identity, SimAccountReadView::Historical);
            projection.simLegacyLabel_ = cached && cached->simLegacyLabel_ ?
                cached->simLegacyLabel_ : pending.simMatched_->simLegacyLabel_;
        }
    }
    const SimAccountRecord account {identity, fields.simIccid_, 1,
        current ? std::make_optional(projection) : std::nullopt, projection};
    if ((current && !binding) || simAccounts_.PublishDiscovery(account, fields.simLegacyLabel_.has_value(),
        pending.simPosition_) != SimAccountAcceptance::Accepted) {
        pending.simExecuting_ = false;
        return false;
    }
    RevokeReloadRoles();
    if (binding) {
        simRemappedSlots_.erase(source.simApplication_.simSlot_);
        simLastIccidBySlot_[source.simApplication_.simSlot_] = fields.simIccid_;
        simBindingIndex_.PublishBinding(*binding, source); // The binding and its source session appear together.
    }
    pending.simPublished_ = binding;
    pending.simFinalization_ = SimInitialRoleFinalizationEvidence {true, SimEffectKnowledge::ConfirmedApplied, true,
        call, identity, !current, pending.simPosition_};
    pending.simPhase_ = DiscoveryPhase::Finalizing;
    acceptance.simBindingAccepted_ = binding.has_value();
    acceptance.simStoredSubscription_ = identity;
    return true;
}

/**
 * @brief Finalizes and confirms the original Role reservation after Account disposition.
 *
 * Until both finalization and receipt confirmation succeed, the discovery
 * responsibility remains retained for an exact retry.
 */
bool SimTopologyService::FinalizeDiscovery(SimDiscoveryCallRef call)
{
    std::optional<SimAccountRoleFragment> role;
    std::optional<SimInitialRoleFinalizationEvidence> disposition;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        const auto &pending = simPendingDiscoveries_.at(call.simAdmission_);
        role = pending.simRolePlan_;
        disposition = pending.simFinalization_;
    }
    // Account keeps this disposition until Role Assignment has confirmed it, so that a failed call can be repeated.
    if (!simAccountRolePlanningPort_->FinalizeInitialRoleReservation(*role, *disposition)) {
        MarkDiscoveryReturned(call);
        return false;
    }
    simAccountRolePlanningPort_->ConfirmInitialRoleReceipt(*role, *disposition);
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto found = simPendingDiscoveries_.find(call.simAdmission_);
    simDiscoveryObservationLedger_.ReleaseStore(found->second.simTicket_);
    simPendingDiscoveries_.erase(found);
    return true;
}

/**
 * @brief Advances retained matching, evidence, or finalization for one discovery call.
 *
 * Late work must match the epoch and be idle. Already-proven storage masks avoid
 * a duplicate provider operation while preserving original result correlation.
 */
bool SimTopologyService::ReconcileDiscovery(SimDiscoveryCallRef call)
{
    DiscoveryPhase phase;
    bool alreadyProven = false;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        const auto found = simPendingDiscoveries_.find(call.simAdmission_);
        if (call.simEpoch_ != simDiscoveryEpoch_ || found == simPendingDiscoveries_.end() ||
            found->second.simExecuting_) {
            return false;
        }
        auto &pending = found->second;
        pending.simExecuting_ = true;
        // A previously proven write can lose its tentative ID while a role retry is pending.
        if (pending.simPhase_ != DiscoveryPhase::Finalizing) {
            pending.IsolateAssignedAlias(simAccounts_);
        }
        phase = pending.simPhase_;
        alreadyProven = pending.ProvesApplied() || pending.ProvesNotApplied();
    }
    if (phase == DiscoveryPhase::Finalizing) {
        return FinalizeDiscovery(call);
    }
    if (phase == DiscoveryPhase::WaitingMatch && simStorePort_.DiscoveryMatchReturned(call)) {
        FinishWithoutWrite(call);
        return !ReadDiscoveryReceipt(call);
    }
    // The execution flag serializes the unlocked evidence read with other attempts, including after Stop.
    if (phase == DiscoveryPhase::WaitingEvidence || phase == DiscoveryPhase::ConflictingEvidence ||
        phase == DiscoveryPhase::PartialWrite) {
        const auto evidence = alreadyProven ? std::nullopt : simStorePort_.ReadDiscoveryEvidence(call);
        if (alreadyProven || evidence) {
            (void)ContinueDiscovery(call, evidence);
            return !ReadDiscoveryReceipt(call);
        }
    }
    MarkDiscoveryReturned(call);
    return false;
}

bool SimTopologyService::ReconcileDiscovery(const SimCardDiscoveryObservation &observation)
{
    std::optional<SimDiscoveryCallRef> call;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        for (const auto &[id, pending] : simPendingDiscoveries_) {
            const auto &original = pending.simTicket_.simObservation_;
            if (original.simSession_ == observation.simSession_ &&
                original.simObservationSequence_ == observation.simObservationSequence_ &&
                original.simIccid_ == observation.simIccid_) {
                call = SimDiscoveryCallRef {simDiscoveryEpoch_, id};
                break;
            }
        }
    }
    return call && ReconcileDiscovery(*call);
}

void SimTopologyService::SealDiscovery()
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    simIsAcceptingDiscovery_ = false;
}

size_t SimTopologyService::PendingDiscoveryCount() const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simPendingDiscoveries_.size();
}

std::optional<SimTopologyService::DiscoveryReceipt> SimTopologyService::ReadDiscoveryReceipt(
    SimDiscoveryCallRef call) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto found = simPendingDiscoveries_.find(call.simAdmission_);
    if (call.simEpoch_ != simDiscoveryEpoch_ || found == simPendingDiscoveries_.end()) {
        return std::nullopt;
    }
    return MakeDiscoveryReceipt(call, found->second);
}

SimTopologyService::DiscoveryReceipt SimTopologyService::MakeDiscoveryReceipt(SimDiscoveryCallRef call,
    const PendingDiscovery &pending)
{
    return DiscoveryReceipt {call, pending.simPhase_, pending.simExecuting_, pending.simApplied_,
        pending.simNotApplied_,
        pending.simRolePlan_ ? std::make_optional(pending.simRolePlan_->simReservation_.simToken_) : std::nullopt,
        pending.simPublished_};
}

std::vector<SimTopologyService::DiscoveryReceipt> SimTopologyService::ReadPendingDiscoveries() const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    std::vector<DiscoveryReceipt> receipts;
    receipts.reserve(simPendingDiscoveries_.size());
    for (const auto &[admission, pending] : simPendingDiscoveries_) {
        receipts.push_back(MakeDiscoveryReceipt({simDiscoveryEpoch_, admission}, pending));
    }
    return receipts;
}

void SimTopologyService::AcceptCardSessionInvalidation(const SimCardSessionInvalidation &invalidation)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    if (simDiscoveryObservationLedger_.AcceptInvalidation(invalidation)) {
        if (invalidation.simReason_ == SimCardInvalidationReason::SlotRemapped) {
            simRemappedSlots_.insert_or_assign(invalidation.simInvalidatedSession_.simApplication_.simSlot_,
                invalidation.simObservationSequence_);
        }
        simBindingIndex_.InvalidateSource(invalidation.simInvalidatedSession_);
    }
}

void SimTopologyService::AcceptCardRemoval(const SimBindingRef &expected)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    simBindingIndex_.RemoveBinding(expected);
}

std::optional<SimBindingRef> SimTopologyService::FindBinding(SimSlotId slot) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simBindingIndex_.Find(slot);
}

std::optional<SimAccountView> SimTopologyService::ReadAccount(SimSubscriptionId subscription,
    SimAccountReadView view) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto record = simAccounts_.Read(subscription);
    const auto projection = simAccounts_.ReadProjection(subscription, view);
    if (!record || !projection) {
        return std::nullopt;
    }
    return SimAccountView {subscription, view, projection->simDisplayName_, projection->simDisplayNumber_,
        projection->simActive_, record->simIdentityRevision_, projection->simRevisions_, projection->simLegacyLabel_,
        projection->simIsEsim_, projection->simOperatorName_};
}

std::vector<SimHistoricalAccountSnapshot> SimTopologyService::ReadHistoricalAccounts() const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simAccounts_.ReadHistoricalAccounts();
}

SimAccountAcceptance SimTopologyService::AcceptActivationProjection(SimSubscriptionId subscription,
    SimAccountReadView view, uint64_t expectedActiveRevision, bool active)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    simAccounts_.ReserveReloadFieldProtection(subscription);
    const auto accepted = simAccounts_.AcceptActiveProjection(subscription, view, expectedActiveRevision, active);
    if (accepted == SimAccountAcceptance::Accepted) {
        simAccounts_.ProtectReloadFields(subscription, view, ReloadActive, {});
    }
    return accepted;
}

void SimTopologyService::RevokeReloadRoles()
{
    for (auto &permit : simReloadDeliveries_) {
        if (const auto delivery = permit.lock()) {
            delivery->Revoke();
        }
    }
}

void SimTopologyService::SealReload()
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    simIsReloadOpen_ = false;
    RevokeReloadRoles();
}

/**
 * @brief Captures one Account reload ticket and matching Role projection revision.
 *
 * Current and Historical attempts are independent. A stale delivery for the
 * same view is revoked before the new attempt is issued.
 */
SimReloadRequest SimTopologyService::PrepareAccountReload(SimAccountReadView view)
{
    const bool historical = view == SimAccountReadView::Historical;
    const auto expectedRoleRevision = simAccountRolePlanningPort_ ?
        simAccountRolePlanningPort_->ReadRoleProjectionRevision(historical) :
        0;
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    if (!simIsReloadOpen_) {
        return {{view, 0, simDiscoveryEpoch_}, {view, 0, 0, {}}, 0, {}};
    }
    if (const auto delivery = simReloadDeliveries_[historical].lock()) {
        delivery->Revoke();
    }
    auto ticket = simAccounts_.BeginReload(view);
    std::vector<SimReloadAccountInput> affected;
    for (const auto &[subscription, expected] : ticket.simExpected_) {
        affected.push_back({subscription, expected.simIdentityRevision_, expected.simFields_});
    }
    const auto attempt = ticket.simAttempt_;
    return {{view, attempt, simDiscoveryEpoch_}, std::move(ticket), expectedRoleRevision, std::move(affected)};
}

SimReloadResult SimTopologyService::ReloadAccounts(SimAccountReadView view)
{
    const auto request = PrepareAccountReload(view);
    if (!request.simStoreRequest_.simLoadAttempt_) {
        return {};
    }
    const auto loaded = simStorePort_.LoadAccounts(request.simStoreRequest_);
    return AcceptAccountReload(request, loaded);
}

bool SimTopologyService::IsCompleteLoad(const SimReloadRequest &request, const SimAccountLoadResult &loaded) const
{
    const auto &original = request.simStoreRequest_;
    const bool sameRead = loaded.simRequest_ == original && original.simEpoch_ == simDiscoveryEpoch_ &&
        request.simAcceptance_.simView_ == original.simView_ &&
        request.simAcceptance_.simAttempt_ == original.simLoadAttempt_;
    const bool imageValid = !loaded.simImage_ ||
        (loaded.simImage_->simSample_ == loaded.simRequest_ && loaded.simImage_->simPosition_.Valid());
    if (!sameRead || !imageValid || !loaded.simComplete_ || loaded.simLegacyResult_ != 0) {
        return false;
    }
    std::set<SimSubscriptionId> identities;
    return std::all_of(loaded.simRows_.begin(), loaded.simRows_.end(), [&](const SimAccountStorageRow &row) {
        // The Current view is selected by slot position, so each of its rows must have one.
        const bool positionValid = original.simView_ == SimAccountReadView::Historical ||
            ((row.simValidReloadFields_ & ReloadPosition) && row.simLegacyPosition_ &&
                row.simLegacyPosition_->simLegacySlotId_ >= 0);
        return identities.insert(row.simSubscription_).second && positionValid;
    });
}

std::shared_ptr<SimRoleReloadDelivery> SimTopologyService::MakeRoleDelivery(const SimReloadRequest &request,
    const SimAccountLoadResult &loaded) const
{
    if (!loaded.simRoleColumnsValid_ || !simAccountRolePlanningPort_ ||
        loaded.simStoredRoles_.size() != loaded.simRows_.size()) {
        return nullptr;
    }
    // Every account row must have exactly one row with its role columns.
    std::set<SimSubscriptionId> accounts;
    std::set<SimSubscriptionId> roles;
    for (const auto &row : loaded.simRows_) {
        accounts.insert(row.simSubscription_);
    }
    for (const auto &row : loaded.simStoredRoles_) {
        roles.insert(row.simSubscription_);
    }
    if (roles != accounts) {
        return nullptr;
    }
    auto delivery = std::make_shared<SimRoleReloadDelivery>();
    delivery->simEpoch_ = simDiscoveryEpoch_;
    delivery->simAttempt_ = request.simStoreRequest_.simLoadAttempt_;
    delivery->simExpectedRevision_ = request.simExpectedRoleProjectionRevision_;
    delivery->simHistorical_ = request.simStoreRequest_.simView_ == SimAccountReadView::Historical;
    if (loaded.simImage_ && loaded.simImage_->simCoversRoles_) {
        delivery->simPosition_ = loaded.simImage_->simPosition_;
    }
    delivery->simRows_ = loaded.simStoredRoles_;
    return delivery;
}

std::vector<SimAccountReloadPending> SimTopologyService::PendingReloadFields() const
{
    std::vector<SimAccountReloadPending> pending;
    pending.reserve(simPendingMetadata_.size() + simPendingDiscoveries_.size());
    for (const auto &entry : simPendingMetadata_) {
        const auto &operation = entry.second.simEvidence_.simOperation_;
        pending.push_back({operation.simSubscription_, ReloadField(operation.simField_)});
    }
    for (const auto &entry : simPendingDiscoveries_) {
        const auto &discovery = entry.second;
        const auto subscription = simAccounts_.FindByIccid(discovery.simTicket_.simObservation_.simIccid_);
        if (subscription) {
            const bool writesLabel = discovery.simPlan_ && discovery.simPlan_->simAccountFields_.simLegacyLabel_;
            const uint8_t fields = ReloadPosition | ReloadActive | (writesLabel ? ReloadLabel : 0);
            pending.push_back({*subscription, fields});
        }
    }
    return pending;
}

/**
 * @brief Validates and accepts an exact provider load into Account and Role Assignment.
 *
 * Current position, row identities, role-row identity sets, image coverage, and
 * pending operations are checked before the Account registry merge. A weak
 * delivery permit preserves its short lifetime until Role Assignment accepts it.
 *
 * @note std::shared_ptr provides only the delivery-permit lifetime. Role
 *       Assignment receives the value payload; Account does not retain it strongly.
 */
SimReloadResult SimTopologyService::AcceptAccountReload(const SimReloadRequest &request,
    const SimAccountLoadResult &loaded)
{
    SimReloadResult result {true, loaded.simLegacyResult_, loaded.simLegacyReturn_};
    const bool historical = request.simStoreRequest_.simView_ == SimAccountReadView::Historical;
    const bool complete = IsCompleteLoad(request, loaded);
    std::vector<SimAccountRecord> records;
    std::vector<uint8_t> columns;
    for (const auto &row : loaded.simRows_) {
        const SimAccountProjection projection {row.simName_, row.simNumber_, row.simLegacyLabel_,
            row.simImsPreference_, row.simActive_, {}, row.simLegacyPosition_, row.simIsEsim_, row.simOperatorName_};
        records.push_back({row.simSubscription_, row.simIccid_, 1,
            historical ? std::nullopt : std::make_optional(projection),
            historical ? std::make_optional(projection) : std::nullopt});
        columns.push_back(row.simValidReloadFields_);
    }
    auto delivery = complete ? MakeRoleDelivery(request, loaded) : nullptr;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        if (!simIsReloadOpen_) {
            result.simRoles_ = SimRoleReloadDisposition::Revoked;
            return result;
        }
        // An incomplete load is handed over as well: it uses up its attempt, and nothing of it is merged.
        result.simAccounts_ = simAccounts_.AcceptReload(request.simAcceptance_, complete, records, columns,
            loaded.simImage_, PendingReloadFields(), !simPendingDiscoveries_.empty(),
            SimAccountRemovalEvidencePolicy::REQUIRE_CERTIFIED);
        if (!delivery || !result.simAccounts_.simRoleMembershipEligible_) {
            return result;
        }
        simReloadDeliveries_[historical] = delivery;
    }
    // A newly published discovery, another reload of this view or the end of reloads can still revoke the delivery
    // until Role Assignment has accepted it.
    simAccountRolePlanningPort_->AcceptReloadedRoleProjectionSet(*delivery);
    result.simRoles_ = delivery->simReceipt_.load();
    return result;
}

/**
 * @brief Accepts a provider-confirmed discovery ingress as a complete Account fact.
 *
 * Existing identity and the stored subscription must agree. The function
 * registers the observation, imports only a new account, and publishes the
 * binding from the same original source session.
 */
std::optional<SimBindingRef> SimTopologyService::AcceptStoredDiscovery(const SimCardDiscoveryObservation &observation,
    const SimAccountRecord &account, const SimAccountDiscoveryStoreResult &stored)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    if (simRemovingSlots_.count(observation.simSession_.simApplication_.simSlot_)) {
        return std::nullopt;
    }
    const auto existingIdentity = simAccounts_.FindByIccid(observation.simIccid_);
    if ((existingIdentity && !(*existingIdentity == account.simSubscription_)) || !stored.simCallFinished_ ||
        !stored.simWriteConfirmed_ || stored.simEffect_ != SimEffectKnowledge::ConfirmedApplied ||
        !stored.simAssignedSubscription_ || !(*stored.simAssignedSubscription_ == account.simSubscription_) ||
        account.simIccid_ != observation.simIccid_ || account.simIdentityRevision_ == 0) {
        return std::nullopt;
    }
    (void)simDiscoveryObservationLedger_.AcceptDiscovery(observation);
    const auto ticket = simDiscoveryObservationLedger_.BeginStore(observation, simBindingIndex_);
    if (!ticket) {
        return std::nullopt;
    }
    const auto existing = simAccounts_.Read(account.simSubscription_);
    if (!existing) {
        if (simAccounts_.AcceptDiscoveredAccount(account) != SimAccountAcceptance::Accepted) {
            return std::nullopt;
        }
    } else if (existing->simIccid_ != account.simIccid_ ||
        existing->simIdentityRevision_ != account.simIdentityRevision_) {
        return std::nullopt;
    }
    const auto accepted = simDiscoveryObservationLedger_.CompleteStored(*ticket, stored.simEffect_,
        stored.simAssignedSubscription_, stored.simCallFinished_, simBindingIndex_);
    if (!accepted.simBindingAccepted_) {
        return std::nullopt;
    }
    const auto binding = simBindingIndex_.Find(observation.simSession_.simApplication_.simSlot_);
    simAccounts_.ProtectDiscovery(account.simSubscription_, account.simCurrent_.has_value(), false,
        stored.simPosition_);
    RevokeReloadRoles();
    simRemappedSlots_.erase(observation.simSession_.simApplication_.simSlot_);
    simLastIccidBySlot_[observation.simSession_.simApplication_.simSlot_] = observation.simIccid_;
    simBindingIndex_.PublishBinding(*binding, observation.simSession_);
    return binding;
}

namespace {
constexpr int32_t LEGACY_LOOKUP_UNAVAILABLE = -1;
constexpr int32_t LEGACY_UNBOUND_SLOT = -1;
constexpr int32_t LEGACY_REMOVAL_WRITE_FAILED = -1;

/** @brief Projects the number only for callers with explicit access to private fields. */
SimLegacyAccountInfo MakeLegacyAccountInfo(const SimAccountView &account, SimSlotId slot,
    SimLegacyAccountPrivacy privacy)
{
    SimLegacyAccountInfo info;
    info.simSimId_ = account.simSubscription_.simLegacySimId_;
    info.simSlotIndex_ = slot.simLegacySlotId_;
    info.simActive_ = account.simActiveProjection_;
    info.simDisplayName_ = account.simDisplayName_;
    info.simDisplayNumber_ = privacy == SimLegacyAccountPrivacy::INCLUDE_PRIVATE_FIELDS ?
        account.simDisplayNumber_ : std::u16string {};
    info.simLegacyLabel_ = account.simLegacyLabel_;
    info.simIsEsim_ = account.simIsEsim_;
    info.simOperatorName_ = account.simOperatorName_;
    return info;
}
} // namespace

SimLegacyAccountQuery::SimLegacyAccountQuery(const SimTopologyService &topology, const SimSlotCatalog &catalog,
    SimPhysicalCardPresenceQuery hasPhysicalCard)
    : simTopology_(topology), simCatalog_(catalog), simHasPhysicalCard_(std::move(hasPhysicalCard))
{}

bool SimLegacyAccountQuery::IsValidData(SimSlotId slot) const
{
    return simCatalog_.Find(slot) != nullptr && simHasPhysicalCard_ && simHasPhysicalCard_(slot);
}

int32_t SimLegacyAccountQuery::GetSlotId(int32_t simId) const
{
    for (const auto &descriptor : simCatalog_.Slots()) {
        const auto binding = simTopology_.FindBinding(descriptor.simSlot_);
        if (!binding || binding->simSubscription_.simLegacySimId_ != simId) {
            continue;
        }
        const auto account = simTopology_.ReadAccount(binding->simSubscription_, SimAccountReadView::Current);
        if (account && account->simActiveProjection_) {
            return descriptor.simSlot_.simLegacySlotId_;
        }
    }
    return LEGACY_LOOKUP_UNAVAILABLE;
}

int32_t SimLegacyAccountQuery::GetSimId(SimSlotId slot, SimLegacyAccountPrivacy privacy) const
{
    const auto result = GetSimAccountInfo(slot, privacy);
    if (result.simLookup_ != SimLegacyAccountLookup::SUCCESS || !result.simAccount_) {
        return LEGACY_LOOKUP_UNAVAILABLE;
    }
    return result.simAccount_->simSimId_;
}

SimLegacyTargetSimIdResult SimLegacyAccountQuery::GetTargetSimId(SimSlotId slot) const
{
    SimLegacyTargetSimIdResult result {false, 0};
    if (simCatalog_.Find(slot) == nullptr) {
        return result;
    }
    const auto binding = simTopology_.FindBinding(slot);
    if (!binding) {
        return result;
    }
    const auto account = simTopology_.ReadAccount(binding->simSubscription_, SimAccountReadView::Current);
    if (!account) {
        return result;
    }
    result.simValid_ = true;
    result.simSimId_ = account->simSubscription_.simLegacySimId_;
    return result;
}

SimLegacyAccountLookupResult SimLegacyAccountQuery::GetSimAccountInfo(SimSlotId slot,
    SimLegacyAccountPrivacy privacy) const
{
    // The legacy controller checks Card presence before consulting the Account cache.
    if (slot.simLegacySlotId_ < 0 || !simHasPhysicalCard_ || !simHasPhysicalCard_(slot)) {
        return {SimLegacyAccountLookup::NO_CARD, std::nullopt};
    }
    if (simCatalog_.Find(slot) == nullptr) {
        return {SimLegacyAccountLookup::SLOT_INVALID, std::nullopt};
    }
    const auto binding = simTopology_.FindBinding(slot);
    if (!binding) {
        return {SimLegacyAccountLookup::NOT_LOADED, std::nullopt};
    }
    const auto account = simTopology_.ReadAccount(binding->simSubscription_, SimAccountReadView::Current);
    if (!account) {
        return {SimLegacyAccountLookup::NOT_LOADED, std::nullopt};
    }
    return {SimLegacyAccountLookup::SUCCESS, MakeLegacyAccountInfo(*account, slot, privacy)};
}

std::vector<SimLegacyAccountInfo> SimLegacyAccountQuery::GetActiveSimAccountInfoList(
    SimLegacyAccountPrivacy privacy) const
{
    std::vector<SimLegacyAccountInfo> activeAccounts;
    for (const auto &descriptor : simCatalog_.Slots()) {
        const auto binding = simTopology_.FindBinding(descriptor.simSlot_);
        if (!binding) {
            continue;
        }
        const auto account = simTopology_.ReadAccount(binding->simSubscription_, SimAccountReadView::Current);
        if (account && account->simActiveProjection_) {
            activeAccounts.push_back(MakeLegacyAccountInfo(*account, descriptor.simSlot_, privacy));
        }
    }
    return activeAccounts;
}

SimLegacyAccountListResult SimLegacyAccountQuery::GetAllSimAccountInfoList(SimLegacyAccountPrivacy privacy,
    std::vector<SimLegacyAccountInfo> &accounts) const
{
    const auto historical = simTopology_.ReadHistoricalAccounts();
    if (historical.empty()) {
        return SimLegacyAccountListResult::NO_SIM_CARD;
    }

    const bool includePrivate = privacy == SimLegacyAccountPrivacy::INCLUDE_PRIVATE_FIELDS;
    accounts.clear();
    accounts.reserve(historical.size());
    for (const auto &row : historical) {
        const auto &projection = row.simProjection_;
        const auto slot = projection.simLegacyPosition_.value_or(SimSlotId {LEGACY_UNBOUND_SLOT});
        accounts.push_back({row.simSubscription_.simLegacySimId_, slot.simLegacySlotId_, projection.simActive_,
            projection.simDisplayName_, includePrivate ? projection.simDisplayNumber_ : std::u16string {},
            projection.simLegacyLabel_, includePrivate ? row.simIccid_ : std::string {},
            projection.simIsEsim_, projection.simOperatorName_});
    }
    return SimLegacyAccountListResult::SUCCESS;
}

std::optional<SimLegacyAccountInfo> SimLegacyAccountQuery::ReadHistoricalAccount(SimSubscriptionId subscription,
    SimLegacyAccountPrivacy privacy) const
{
    const auto account = simTopology_.ReadAccount(subscription, SimAccountReadView::Historical);
    if (!account) {
        return std::nullopt;
    }
    SimSlotId boundSlot {LEGACY_UNBOUND_SLOT};
    for (const auto &descriptor : simCatalog_.Slots()) {
        const auto binding = simTopology_.FindBinding(descriptor.simSlot_);
        if (binding && binding->simSubscription_ == subscription) {
            boundSlot = descriptor.simSlot_;
            break;
        }
    }
    return MakeLegacyAccountInfo(*account, boundSlot, privacy);
}

std::optional<int32_t> DefaultLegacyPhysicalSlotLabel(const SimSlotCatalog &catalog, SimSlotId slot)
{
    int32_t ordinal = 0;
    for (const auto &descriptor : catalog.Slots()) {
        const bool physical = descriptor.simKind_ == SimEndpointKind::Physical ||
            descriptor.simKind_ == SimEndpointKind::RestrictedPhysical;
        if (!physical) {
            continue;
        }
        ++ordinal;
        if (descriptor.simSlot_ == slot) {
            return ordinal;
        }
    }
    return std::nullopt;
}

bool ForgetAllData(SimTopologyService &topology, SimAccountStore &store, SimSlotId slot,
    const SimLegacyAccountRemovalOptions &options)
{
    return topology.ForgetSlotAccounts(slot, options, store);
}

bool SimTopologyService::ForgetSlotAccounts(SimSlotId slot, const SimLegacyAccountRemovalOptions &options,
    SimAccountStore &store)
{
    return &store == &simStorePort_ && RemoveSlotAccounts(slot, &options);
}

bool SimTopologyService::ForgetSlotAccounts(SimSlotId slot)
{
    return RemoveSlotAccounts(slot, nullptr);
}

bool SimTopologyService::ForgetRemappedSlot(SimSlotId slot, uint64_t sequence)
{
    return RemoveSlotAccounts(slot, nullptr, sequence);
}

bool SimTopologyService::RemoveSlotAccounts(SimSlotId slot, const SimLegacyAccountRemovalOptions *requested,
    std::optional<uint64_t> remapSequence)
{
    std::optional<SimBindingRef> binding;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        const auto remap = simRemappedSlots_.find(slot);
        if (remapSequence && (remap == simRemappedSlots_.end() || remap->second != *remapSequence)) {
            return false;
        }
        const bool discovering = std::any_of(simPendingDiscoveries_.begin(), simPendingDiscoveries_.end(),
            [slot](const auto &item) {
                return item.second.simTicket_.simObservation_.simSession_.simApplication_.simSlot_ == slot;
            });
        if (!simIsAcceptingDiscovery_ || !simBindingIndex_.ReadPositionRevision(slot) || discovering ||
            !simRemovingSlots_.insert(slot).second) {
            return false;
        }
        binding = simBindingIndex_.Find(slot);
    }
    const auto facts = !requested && simReadLegacySlotFacts_ ? simReadLegacySlotFacts_(slot) : std::nullopt;
    if (!requested && !facts) {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        simRemovingSlots_.erase(slot);
        return false;
    }
    SimLegacyAccountRemovalOptions options;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        // Legacy consumes the notification before the Provider attempt, including a failed write.
        // A later notification during I/O belongs to the next attempt and must survive this one.
        const auto reason = simRemappedSlots_.erase(slot) ? SimCardInvalidationReason::SlotRemapped :
            SimCardInvalidationReason::SessionEnded;
        options = requested ? *requested :
            ResolveLegacyRemovalOptions(*facts, reason, simAccounts_.HasCurrentEsim(slot));
    }
    auto &store = simStorePort_;
    // The Provider can still hold rows for this slot after its live binding has disappeared.
    const SimAccountRemovalPatch patch {slot,
        options.simUpdateLabel_ ? std::optional<int32_t>(LEGACY_NO_DEFAULT_LABEL) : std::nullopt,
        options.simUpdateActive_ ? std::optional<bool>(true) : std::nullopt};
    const auto written = store.WriteRemoval(patch);
    const bool confirmed = written.simCallFinished_ && written.simWriteConfirmed_ &&
        written.simLegacyResult_ != LEGACY_REMOVAL_WRITE_FAILED;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        if (!confirmed) {
            simRemovingSlots_.erase(slot);
            return false;
        }
        simDiscoveryObservationLedger_.InvalidateSlot(slot);
        if (binding) {
            simBindingIndex_.RemoveBinding(*binding);
        }
    }
    const auto current = ReloadAccounts(SimAccountReadView::Current);
    const auto historical = ReloadAccounts(SimAccountReadView::Historical);
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    simRemovingSlots_.erase(slot);
    return current.simLegacyReturn_ && historical.simLegacyReturn_;
}
} // namespace OHOS::Telephony::MultiSim
