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
// TARGET ARCHITECTURE SKELETON / PROPOSED: 仅接入 testonly 骨架构建，尚未接入生产，未转移写权。
// Design: docs/SIM_Target_Architecture_Design_v1.2.md §4.3、§10.1。
// 未定义的方法有意仅保留声明；不提供伪成功或可执行设备路径。
/** @file Implements Account discovery, binding publication, reload, and Primary fact exposure. */

#include "account/topology_service.h"
#include <algorithm>
#include <set>

namespace OHOS::Telephony::MultiSim {
/** @brief Constructs Account-owned state with the catalog-selected legacy role policy. */
SimTopologyService::SimTopologyService(const SimSlotCatalog &catalog, SimAccountStore &store, SimRuntimeEpoch epoch)
    : simBindingIndex_(catalog), simDiscoveryObservationLedger_(epoch), simStorePort_(store),
      simUseLegacySingleSlotRoles_(catalog.Capacities().simConfigured_ == 1), simDiscoveryEpoch_(epoch),
      simSupportsMetadata_(store.SupportsMetadata()), simHasIndependentMetadataFields_(store.HasIndependentMetadataFields()),
      simMetadataOperations_(epoch, SimRequestOwner::AccountMetadata), simActivationProgress_(epoch) {}

/** @brief Publishes a one-time non-owning Role Assignment dependency. */
void SimTopologyService::BindRolePlanner(SimAccountRolePlanningPort &roles)
{
    simAccountRolePlanningPort_ = &roles; // H仅在发布前绑定一次；它和TopologyService不互相拥有生命周期。
}
/** @brief Records assembly state in the binding index's short commit domain. */
bool SimTopologyService::AcceptSlotAssembly(SimSlotId slot, bool assembled)
{ std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simBindingIndex_.AcceptAssemblyState(slot, assembled); }

/** @brief Delegates activation preparation to the Account-owned progress ledger. */
std::optional<SimActivationTransition> SimTopologyService::PrepareActivationProgress(const SimActivationTransition &transition)
{ return simActivationProgress_.Prepare(transition); }
/** @brief Starts the exact previously prepared activation transition. */
bool SimTopologyService::BeginActivationProgress(const SimActivationTransition &transition)
{ return simActivationProgress_.Begin(transition); }
/** @brief Applies a matching legacy progress update for the original owner/session. */
bool SimTopologyService::AcceptActivationProgress(const SimStepRef &owner, const SimSessionRef &session, bool inProgress)
{ return simActivationProgress_.Accept(owner, session, inProgress); }
/** @brief Exposes the current compatibility activation-progress fact. */
bool SimTopologyService::ReadLegacyActivationProgress(SimSlotId slot) const
{ return simActivationProgress_.ReadLegacy(slot); }

/** @brief Reserved route-mapping entry; the skeleton intentionally admits no route. */
std::optional<SimRequestId> SimTopologyService::BeginRouteMapping(const SimStepRef &, SimSlotTarget)
{ return std::nullopt; }

/** @brief Projects exact binding, ICCID, and active facts for Primary planning. */
std::optional<SimPrimaryTargetFacts> SimTopologyService::ReadPrimaryTarget(SimSlotId slot) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto binding = simBindingIndex_.Find(slot);
    if (!binding || !simBindingIndex_.StillMatches(*binding)) { return std::nullopt; }
    const auto account = simAccounts_.Read(binding->simSubscription_);
    if (!account || !(account->simSubscription_ == binding->simSubscription_) || account->simIccid_.empty() ||
        !account->simCurrent_) {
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
    if (!actual || !actual->simActive_ || actual->simBinding_.simBindingRevision_ != expected.simBinding_.simBindingRevision_ ||
        !(actual->simBinding_.simSubscription_ == expected.simBinding_.simSubscription_) || actual->simIccid_ != expected.simIccid_) {
        return false;
    }
    admit(); // A's short effect registration only. No I/O or delivery under T's source domain.
    return true;
}

/** @brief Routes a Card observation through the normal discovery pipeline. */
void SimTopologyService::AcceptCardDiscoveryObservation(const SimCardDiscoveryObservation &observation)
{
    (void)DiscoverAccount(observation);
}

/** @brief Registers an observation without admitting provider I/O. */
bool SimTopologyService::RegisterCardDiscoveryObservation(const SimCardDiscoveryObservation &observation)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simIsAcceptingDiscovery_ && simBindingIndex_.CanObserve(observation.simSession_.simApplication_) &&
        simDiscoveryObservationLedger_.AcceptDiscovery(observation);
}

/** @brief Compares a session's registered identity without exposing another session. */
std::optional<bool> SimTopologyService::MatchesObservedIdentity(const SimSessionRef &session, const std::string &iccid) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simDiscoveryObservationLedger_.MatchesIdentity(session, iccid);
}

/** @brief Revokes only a non-current binding source and exact observation identity. */
bool SimTopologyService::RevokePendingIdentity(const SimSessionRef &session, uint64_t sequence)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto source = simBindingIndex_.Source(session.simApplication_.simSlot_);
    return (!source || !(*source == session)) && simDiscoveryObservationLedger_.RevokeIdentity(session, sequence);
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
    std::optional<SimDiscoveryStoreTicket> ticket;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        if (!simIsAcceptingDiscovery_ || !simAccountRolePlanningPort_ || !simBindingIndex_.CanObserve(observation.simSession_.simApplication_) ||
            MetadataConflictsWithDiscovery(observation.simIccid_) ||
            (!simDiscoveryObservationLedger_.StillCurrent(observation) && !simDiscoveryObservationLedger_.AcceptDiscovery(observation))) {
            return rejected;
        }
        ticket = simDiscoveryObservationLedger_.BeginStore(observation, simBindingIndex_);
        if (!ticket) { return rejected; }
        rejected.simObservationAdmitted_ = true;
        simPendingDiscoveries_.emplace(ticket->simAdmission_, PendingDiscovery {*ticket});
    }
    const SimDiscoveryCallRef call {simDiscoveryEpoch_, ticket->simAdmission_};

    auto matched = simStorePort_.MatchDiscoveryAccount(call, observation.simIccid_);
    rejected.simStorage_ = {matched.simLegacyResult_, false, matched.simCallFinished_};
    if (!matched.simCallFinished_) {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        auto &pending = simPendingDiscoveries_.at(call.simAdmission_);
        pending.simPhase_ = DiscoveryPhase::WaitingMatch;
        pending.simExecuting_ = false;
        return rejected;
    }

    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        simPendingDiscoveries_.at(call.simAdmission_).simPhase_ = DiscoveryPhase::Planning;
    }
    const auto identity = matched.simExisting_ ? std::make_optional(matched.simExisting_->simSubscription_) : std::nullopt;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        const auto known = simAccounts_.FindByIccid(observation.simIccid_);
        if (matched.simLegacyResult_ != 0 ||
            (matched.simExisting_ && (matched.simExisting_->simIccid_ != observation.simIccid_ ||
                matched.simExisting_->simSubscription_.simLegacySimId_ < 0)) ||
            (known && !(identity == known)) || !simIsAcceptingDiscovery_ ||
            !simDiscoveryObservationLedger_.CanPublish(*ticket, simBindingIndex_) ||
            (identity && !simBindingIndex_.PrepareBinding(observation.simSession_.simApplication_.simSlot_, *identity,
                ticket->simBindingRevision_))) {
            FinishWithoutWrite(call);
            return rejected;
        }
    }

    const auto role = simAccountRolePlanningPort_->PrepareAccountRoleFragment(
        {identity, observation.simSession_.simApplication_.simSlot_, simUseLegacySingleSlotRoles_, call});
    if (!role) {
        FinishWithoutWrite(call);
        return rejected;
    }
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        simPendingDiscoveries_.at(call.simAdmission_).simRolePlan_ = role;
    }
    const SimAccountDiscoveryWritePlan plan {observation, ticket->simBindingRevision_, identity,
        {observation.simSession_.simApplication_.simSlot_, observation.simIccid_,
         observation.simLegacyLabel_ ? observation.simLegacyLabel_ :
             (matched.simExisting_ ? matched.simExisting_->simLegacyLabel_ : std::nullopt),
         observation.simActive_, observation.simIsEsim_}, *role, call};
    const bool roleOwned = simAccountRolePlanningPort_->StillOwnsInitialRoleReservation(*role);
    bool send = false;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        auto &pending = simPendingDiscoveries_.at(call.simAdmission_);
        if (simIsAcceptingDiscovery_ && roleOwned && simDiscoveryObservationLedger_.CanPublish(*ticket, simBindingIndex_) &&
            simBindingIndex_.CanObserve(observation.simSession_.simApplication_)) {
            pending.simMatched_ = std::move(matched.simExisting_);
            pending.simPlan_ = plan;
            pending.simPhase_ = DiscoveryPhase::Writing;
            send = true; // Seal and the one original send grant share this domain.
        }
    }
    if (!send) {
        FinishWithoutWrite(call);
        return rejected;
    }
    auto accepted = ContinueDiscovery(call, simStorePort_.WriteDiscoveredAccount(plan));
    accepted.simObservationAdmitted_ = true;
    return accepted;
}

/** @brief Converts an executing discovery into its waiting phase after external return. */
void SimTopologyService::MarkDiscoveryReturned(SimDiscoveryCallRef call)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto found = simPendingDiscoveries_.find(call.simAdmission_);
    if (found == simPendingDiscoveries_.end()) { return; }
    auto &pending = found->second;
    if (pending.simPhase_ == DiscoveryPhase::Matching) { pending.simPhase_ = DiscoveryPhase::WaitingMatch; }
    if (pending.simPhase_ == DiscoveryPhase::Writing) { pending.simPhase_ = DiscoveryPhase::WaitingEvidence; }
    pending.simExecuting_ = false;
}

/** @brief Settles a no-write discovery directly or through Role reservation finalization. */
void SimTopologyService::FinishWithoutWrite(SimDiscoveryCallRef call)
{
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        auto &pending = simPendingDiscoveries_.at(call.simAdmission_);
        if (pending.simRolePlan_) {
            pending.simFinalization_ = SimInitialRoleFinalizationEvidence {true, SimEffectKnowledge::NotSent, true, call};
            pending.simPhase_ = DiscoveryPhase::Finalizing;
        } else {
            simDiscoveryObservationLedger_.ReleaseStore(pending.simTicket_);
            simPendingDiscoveries_.erase(call.simAdmission_);
            return;
        }
    }
    (void)FinalizeDiscovery(call);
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
    std::optional<SimAccountRoleFragment> role;
    std::optional<SimSubscriptionId> identity;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        auto &pending = simPendingDiscoveries_.at(call.simAdmission_);
        const auto &plan = *pending.simPlan_;
        const auto columns = plan.Columns();
        if (result && pending.simPhase_ == DiscoveryPhase::Writing) {
            pending.simOriginalLegacyResult_ = result->simLegacyResult_;
        }
        acceptance.simLegacyResult_ = pending.simOriginalLegacyResult_;
        if (result) {
            acceptance.simStoredSubscription_ = result->simAssignedSubscription_;
            acceptance.simStorage_ = {pending.simOriginalLegacyResult_, result->simWriteConfirmed_, result->simCallFinished_};
        }
        pending.simPhase_ = DiscoveryPhase::WaitingEvidence;
        if (result && result->simEvidence_ && result->simEvidence_->simCall_ == call) {
            const auto &evidence = *result->simEvidence_;
            if (((evidence.simApplied_ | evidence.simNotApplied_) & ~columns) != 0 ||
                ((evidence.simApplied_ | pending.simApplied_) & (evidence.simNotApplied_ | pending.simNotApplied_)) != 0 ||
                (pending.simAssigned_ && result->simAssignedSubscription_ &&
                    !(pending.simAssigned_ == result->simAssignedSubscription_)) ||
                (plan.simExistingSubscription_ && result->simAssignedSubscription_ &&
                    !(plan.simExistingSubscription_ == result->simAssignedSubscription_))) {
                pending.simAmbiguous_ = true;
            } else {
                if (evidence.simApplied_ == columns && pending.simApplied_ != columns) { pending.simPosition_ = result->simPosition_; }
                pending.simApplied_ |= evidence.simApplied_;
                pending.simNotApplied_ |= evidence.simNotApplied_;
                if (result->simAssignedSubscription_) { pending.simAssigned_ = result->simAssignedSubscription_; }
                pending.simCallFinished_ = pending.simCallFinished_ || result->simCallFinished_;
            }
        }
        if (!pending.simAmbiguous_ && pending.simCallFinished_ && pending.simNotApplied_ == columns) {
            pending.simFinalization_ = SimInitialRoleFinalizationEvidence {true, SimEffectKnowledge::ConfirmedNotApplied,
                true, call};
            pending.simPhase_ = DiscoveryPhase::Finalizing;
        } else if (!pending.simAmbiguous_ && pending.simCallFinished_ && pending.simApplied_ == columns && pending.simAssigned_ &&
            pending.simAssigned_->simLegacySimId_ >= 0) {
            role = pending.simRolePlan_;
            identity = pending.simAssigned_;
        } else {
            pending.simExecuting_ = false;
            return acceptance;
        }
    }
    if (role) {
        if (!simAccountRolePlanningPort_->AcceptDiscoveredRoleProjection(*role, *identity)) {
            MarkDiscoveryReturned(call);
            return acceptance;
        }
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        auto &pending = simPendingDiscoveries_.at(call.simAdmission_);
        const auto &plan = *pending.simPlan_;
        const auto &source = pending.simTicket_.simObservation_.simSession_;
        const bool current = simDiscoveryObservationLedger_.CanPublish(pending.simTicket_, simBindingIndex_) &&
            simBindingIndex_.CanObserve(source.simApplication_);
        const auto prepared = current ?
            simBindingIndex_.PrepareBinding(source.simApplication_.simSlot_, *identity, pending.simTicket_.simBindingRevision_) : std::nullopt;
        if (current && !prepared) {
            pending.simExecuting_ = false;
            return acceptance;
        }
        std::optional<SimSessionRef> preparedSource = prepared ? std::make_optional(source) : std::nullopt;
        SimAccountProjection projection {{}, {}, plan.simAccountFields_.simLegacyLabel_, std::nullopt,
            plan.simAccountFields_.simActive_, {}, plan.simAccountFields_.simLegacyPosition_};
        if (pending.simMatched_) {
            projection.simDisplayName_ = pending.simMatched_->simName_;
            projection.simDisplayNumber_ = pending.simMatched_->simNumber_;
            projection.simImsPreference_ = pending.simMatched_->simImsPreference_;
        }
        const SimAccountRecord account {*identity, plan.simAccountFields_.simIccid_, 1,
            current ? std::make_optional(projection) : std::nullopt, projection};
        if (simAccounts_.PublishDiscovery(account, plan.simAccountFields_.simLegacyLabel_.has_value(), pending.simPosition_) !=
            SimAccountAcceptance::Accepted) {
            pending.simExecuting_ = false;
            return acceptance;
        }
        RevokeReloadRoles();
        // The binding and the original witness become visible in the same T domain.
        if (prepared) { simBindingIndex_.PublishBinding(*prepared, std::move(preparedSource)); }
        pending.simPublished_ = prepared;
        pending.simFinalization_ = SimInitialRoleFinalizationEvidence {true, SimEffectKnowledge::ConfirmedApplied,
            true, call, identity, !current, pending.simPosition_};
        pending.simPhase_ = DiscoveryPhase::Finalizing;
        acceptance.simBindingAccepted_ = prepared.has_value();
        acceptance.simStoredSubscription_ = identity;
    }
    (void)FinalizeDiscovery(call);
    return acceptance;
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
    // A retains the exact result until T acknowledges the returned disposition.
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
        if (call.simEpoch_ != simDiscoveryEpoch_ || found == simPendingDiscoveries_.end() || found->second.simExecuting_ ||
            found->second.simAmbiguous_) { return false; }
        auto &pending = found->second;
        pending.simExecuting_ = true;
        phase = pending.simPhase_;
        alreadyProven = pending.simPlan_ && pending.simCallFinished_ &&
            (pending.simNotApplied_ == pending.simPlan_->Columns() ||
                (pending.simApplied_ == pending.simPlan_->Columns() && pending.simAssigned_ &&
                    pending.simAssigned_->simLegacySimId_ >= 0));
    }
    if (phase == DiscoveryPhase::Finalizing) { return FinalizeDiscovery(call); }
    if (phase == DiscoveryPhase::WaitingMatch && simStorePort_.DiscoveryMatchReturned(call)) {
        FinishWithoutWrite(call);
        return !ReadDiscoveryReceipt(call);
    }
    if (phase == DiscoveryPhase::WaitingEvidence) {
        const auto evidence = alreadyProven ? std::nullopt : simStorePort_.ReadDiscoveryEvidence(call);
        if (alreadyProven || evidence) {
            (void)ContinueDiscovery(call, evidence);
            return !ReadDiscoveryReceipt(call);
        }
    }
    MarkDiscoveryReturned(call);
    return false;
}

/** @brief Finds the retained call by complete original observation identity. */
bool SimTopologyService::ReconcileDiscovery(const SimCardDiscoveryObservation &observation)
{
    std::optional<SimDiscoveryCallRef> call;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        for (const auto &[id, pending] : simPendingDiscoveries_) {
            const auto &original = pending.simTicket_.simObservation_;
            if (original.simSession_.simEpoch_ == observation.simSession_.simEpoch_ &&
                original.simSession_.simApplication_.simSlot_ == observation.simSession_.simApplication_.simSlot_ &&
                original.simSession_.simApplication_.simApplicationKey_ == observation.simSession_.simApplication_.simApplicationKey_ &&
                original.simSession_.simSessionGeneration_ == observation.simSession_.simSessionGeneration_ &&
                original.simObservationSequence_ == observation.simObservationSequence_ && original.simIccid_ == observation.simIccid_) {
                call = SimDiscoveryCallRef {simDiscoveryEpoch_, id};
                break;
            }
        }
    }
    return call && ReconcileDiscovery(*call);
}

/** @brief Seals discovery admission without discarding pending evidence responsibilities. */
void SimTopologyService::SealDiscovery()
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    simIsAcceptingDiscovery_ = false;
}

/** @brief Reports discovery admission so the legacy read facade can gate queries (CD-09). */
bool SimTopologyService::IsAcceptingDiscovery() const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simIsAcceptingDiscovery_;
}

/** @brief Counts retained discovery responsibilities under the commit domain. */
size_t SimTopologyService::PendingDiscoveryCount() const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simPendingDiscoveries_.size();
}

/** @brief Builds a diagnostic receipt for the exact discovery epoch and admission. */
std::optional<SimTopologyService::DiscoveryReceipt> SimTopologyService::ReadDiscoveryReceipt(SimDiscoveryCallRef call) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto found = simPendingDiscoveries_.find(call.simAdmission_);
    if (call.simEpoch_ != simDiscoveryEpoch_ || found == simPendingDiscoveries_.end()) { return std::nullopt; }
    return MakeDiscoveryReceipt(call, found->second);
}

/** @brief Copies the retained phase, mask, reservation, and publication state. */
SimTopologyService::DiscoveryReceipt SimTopologyService::MakeDiscoveryReceipt(SimDiscoveryCallRef call,
    const PendingDiscovery &pending)
{
    return DiscoveryReceipt {call, pending.simPhase_, pending.simExecuting_, pending.simApplied_, pending.simNotApplied_,
        pending.simRolePlan_ ? std::make_optional(pending.simRolePlan_->simReservation_.simToken_) : std::nullopt, pending.simPublished_};
}

/** @brief Returns stable value snapshots of all retained discovery receipts. */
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

/** @brief Invalidates the exact Card observation and source binding in one commit. */
void SimTopologyService::AcceptCardSessionInvalidation(const SimCardSessionInvalidation &invalidation)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    if (simDiscoveryObservationLedger_.AcceptInvalidation(invalidation)) {
        simBindingIndex_.InvalidateSource(invalidation.simInvalidatedSession_);
    }
}
/** @brief Removes only the exact currently accepted binding. */
void SimTopologyService::AcceptCardRemoval(const SimBindingRef &expected)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    simBindingIndex_.RemoveBinding(expected);
}

/**
 * @brief Runs the legacy full ForgetAllData boundary as an unbind, not a delete.
 *
 * Legacy SimRdbHelper::ForgetAllData (no-arg) updates every row SLOT_INDEX=-1 and
 * retains the account rows; it is not a Delete. The store WriteRemovalAll port
 * persists that unbind, then the service drops every accepted in-memory binding
 * while keeping the account rows. It must not call ClearData (Delete) or clear
 * the registry, which would lose rows.
 * @return True when the store unbind succeeds and the in-memory unbind completes.
 */
bool SimTopologyService::ForgetAllData()
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto result = simStorePort_.WriteRemovalAll();
    if (result.simLegacyResult_ == -1) { return false; }
    for (const auto &entry : simBindingIndex_.ReadRuntimeSlots()) {
        if (entry.simAcceptedBinding_) { simBindingIndex_.RemoveBinding(*entry.simAcceptedBinding_); }
    }
    return true;
}

/** @brief Runs the legacy per-slot ForgetAllData removal boundary. */
bool SimTopologyService::ForgetAllData(SimSlotId slot)
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto binding = simBindingIndex_.Find(slot);
    if (!binding) { return false; }
    SimAccountRemovalPatch patch;
    patch.simSubscription_ = binding->simSubscription_;
    const auto result = simStorePort_.WriteRemoval(patch);
    if (result.simLegacyResult_ == -1) { return false; }
    simBindingIndex_.RemoveBinding(*binding);
    return true;
}

/** @brief Reports the legacy IsValidData result: dense slot bound + physical Card presence. */
bool SimTopologyService::IsValidData(SimSlotId slot) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto slotCount = simBindingIndex_.ReadRuntimeSlots().size();
    if (static_cast<uint32_t>(slot.simLegacySlotId_) >= slotCount) { return false; }
    return IsSlotAssembled(slot);
}

/** @brief Reads a binding snapshot under the Account commit lock. */
std::optional<SimBindingRef> SimTopologyService::FindBinding(SimSlotId slot) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simBindingIndex_.Find(slot);
}
/** @brief Builds a read-only account view from the selected projection. */
std::optional<SimAccountView> SimTopologyService::ReadAccount(SimSubscriptionId subscription, SimAccountReadView view) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto record = simAccounts_.Read(subscription);
    const auto projection = simAccounts_.ReadProjection(subscription, view);
    if (!record || !projection) { return std::nullopt; }
    return SimAccountView {subscription, view, projection->simDisplayName_, projection->simDisplayNumber_,
        projection->simActive_, record->simIdentityRevision_, projection->simRevisions_, projection->simLegacyLabel_};
}

/** @brief Finds the first active Current account for a legacy sparse simId. */
std::optional<SimSlotId> SimTopologyService::FindLegacyActiveSlot(int32_t simId) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    std::optional<SimSlotId> first;
    for (const auto &record : simAccounts_.ReadAll()) {
        if (record.simSubscription_.simLegacySimId_ != simId || !record.simCurrent_ ||
            !record.simCurrent_->simActive_ || !record.simCurrent_->simLegacyPosition_) {
            continue;
        }
        const auto slot = *record.simCurrent_->simLegacyPosition_;
        if (!first || slot < *first) { first = slot; }
    }
    return first;
}

/** @brief Reports the physical slot assembly fact owned by the Card runtime (CD-06). */
bool SimTopologyService::IsSlotAssembled(SimSlotId slot) const
{
    for (const auto &entry : simBindingIndex_.ReadRuntimeSlots()) {
        if (entry.simSlot_ == slot) { return entry.simInstanceAssembled_; }
    }
    return false;
}

/** @brief Builds one typed legacy projection from the accepted Current row. */
SimLegacyAccountLookupResult SimTopologyService::ReadLegacyAccountAtSlot(SimSlotId slot) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    if (!simBindingIndex_.ReadPositionRevision(slot)) { return {SimLegacyAccountLookup::NoCard, std::nullopt}; }
    // CD-06: "has card" follows the physical Card runtime assembly fact, never the business Binding.
    const bool hasCard = IsSlotAssembled(slot);
    for (const auto &record : simAccounts_.ReadAll()) {
        if (!record.simCurrent_ || !record.simCurrent_->simLegacyPosition_ ||
            !(*record.simCurrent_->simLegacyPosition_ == slot)) {
            continue;
        }
        if (record.simIccid_.empty()) { return {SimLegacyAccountLookup::NotLoaded, std::nullopt}; }
        SimLegacyAccountInfo info;
        info.simSimId_ = record.simSubscription_.simLegacySimId_;
        info.simSlotIndex_ = slot.simLegacySlotId_;
        info.simShowName_ = record.simCurrent_->simDisplayName_;
        info.simShowNumber_ = record.simCurrent_->simDisplayNumber_;
        info.simIccId_ = std::u16string(record.simIccid_.begin(), record.simIccid_.end());
        info.simActive_ = record.simCurrent_->simActive_;
        info.simLegacyLabel_ = record.simCurrent_->simLegacyLabel_;
        return {SimLegacyAccountLookup::Success, info};
    }
    return {hasCard ? SimLegacyAccountLookup::NotLoaded : SimLegacyAccountLookup::NoCard, std::nullopt};
}

/** @brief Reads the persisted row simId for an internal legacy caller (CD-07). */
SimLegacyTargetSimIdStatus SimTopologyService::ReadLegacyTargetSimId(SimSlotId slot, int32_t &simId) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    simId = 0;
    // CD-07: the unsigned slot bound is the dense catalog slot count, matching
    // Legacy localCacheInfo_.size(); a negative slot overflows unsigned and rejects.
    const auto slotCount = simBindingIndex_.ReadRuntimeSlots().size();
    if (static_cast<uint32_t>(slot.simLegacySlotId_) >= slotCount) {
        return SimLegacyTargetSimIdStatus::ArgumentInvalid;
    }
    for (const auto &record : simAccounts_.ReadAll()) {
        if (record.simCurrent_ && record.simCurrent_->simLegacyPosition_ &&
            (*record.simCurrent_->simLegacyPosition_ == slot)) {
            simId = record.simSubscription_.simLegacySimId_;
            return SimLegacyTargetSimIdStatus::Success;
        }
    }
    // In-range empty slot keeps the success shape and exposes the zero sentinel.
    return SimLegacyTargetSimIdStatus::Success;
}

/**
 * @brief Lists accepted accounts; all-list compares simId values, active-list compares slot (CD-08).
 *
 * Sparse simId is a comparison key only. It must never be used (directly or as
 * simId-1) as a dense array index, which is the Legacy SortAllCache sparse-row bug.
 */
std::vector<SimLegacyAccountInfo> SimTopologyService::ListLegacyAccounts(bool activeOnly, bool denied) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    std::vector<SimLegacyAccountInfo> result;
    for (const auto &record : simAccounts_.ReadAll()) {
        const auto *projection = record.simCurrent_ ? &*record.simCurrent_ :
            (record.simHistorical_ ? &*record.simHistorical_ : nullptr);
        if (!projection) { continue; }
        if (activeOnly && (!record.simCurrent_ || !record.simCurrent_->simActive_)) { continue; }
        SimLegacyAccountInfo info;
        info.simSimId_ = record.simSubscription_.simLegacySimId_;
        info.simSlotIndex_ = record.simCurrent_ && record.simCurrent_->simLegacyPosition_ ?
            record.simCurrent_->simLegacyPosition_->simLegacySlotId_ : -1;
        info.simShowName_ = projection->simDisplayName_;
        info.simShowNumber_ = denied ? std::u16string {} : projection->simDisplayNumber_;
        info.simIccId_ = denied ? std::u16string {} : std::u16string(record.simIccid_.begin(), record.simIccid_.end());
        info.simActive_ = record.simCurrent_ ? record.simCurrent_->simActive_ : projection->simActive_;
        info.simLegacyLabel_ = projection->simLegacyLabel_;
        result.push_back(std::move(info));
    }
    std::sort(result.begin(), result.end(), [activeOnly](const SimLegacyAccountInfo &left,
        const SimLegacyAccountInfo &right) {
        return activeOnly ? left.simSlotIndex_ < right.simSlotIndex_ : left.simSimId_ < right.simSimId_;
    });
    return result;
}

/** @brief Legacy facade: active-first slot query with the original invalid sentinel. */
int32_t SimLegacyAccountQuery::GetSlotId(int32_t simId) const
{
    if (!simService_.IsAcceptingDiscovery()) { return -1; } // CD-09: sealed facade rejects reads.
    const auto slot = simService_.FindLegacyActiveSlot(simId);
    return slot ? slot->simLegacySlotId_ : -1;
}

/** @brief Legacy facade: current simId query with the original generic error. */
int32_t SimLegacyAccountQuery::GetSimId(SimSlotId slot) const
{
    if (!simService_.IsAcceptingDiscovery()) { return -1; } // CD-09: sealed facade rejects reads.
    const auto lookup = simService_.ReadLegacyAccountAtSlot(slot);
    return lookup.simAccount_ ? lookup.simAccount_->simSimId_ : -1;
}

/** @brief Legacy facade: typed account projection at the requested slot. */
SimLegacyAccountLookupResult SimLegacyAccountQuery::ReadAccount(SimSlotId slot) const
{
    if (!simService_.IsAcceptingDiscovery()) { return {SimLegacyAccountLookup::NoCard, std::nullopt}; }
    return simService_.ReadLegacyAccountAtSlot(slot);
}

/** @brief Legacy facade: target resolution with out=0 on failure. */
SimLegacyTargetSimIdStatus SimLegacyAccountQuery::GetTargetSimId(SimSlotId slot, int32_t &simId) const
{
    if (!simService_.IsAcceptingDiscovery()) { simId = 0; return SimLegacyTargetSimIdStatus::ArgumentInvalid; }
    return simService_.ReadLegacyTargetSimId(slot, simId);
}

/** @brief Legacy facade: all accepted accounts without an active filter. */
std::vector<SimLegacyAccountInfo> SimLegacyAccountQuery::GetAllSimAccountInfoList(bool denied) const
{
    if (!simService_.IsAcceptingDiscovery()) { return {}; }
    return simService_.ListLegacyAccounts(false, denied);
}

/** @brief Legacy facade: active Current accounts only. */
std::vector<SimLegacyAccountInfo> SimLegacyAccountQuery::GetActiveSimAccountInfoList(bool denied) const
{
    if (!simService_.IsAcceptingDiscovery()) { return {}; }
    return simService_.ListLegacyAccounts(true, denied);
}

/** @brief Accepts and protects an activation-owned active projection change. */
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

/** @brief Revokes all not-yet-accepted weak Role reload delivery permits. */
void SimTopologyService::RevokeReloadRoles()
{
    for (auto &permit : simReloadDeliveries_) {
        if (const auto delivery = permit.lock()) { delivery->Revoke(); }
    }
}

/** @brief Seals reload admission and invalidates outstanding delivery permits. */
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
    const auto expectedRoleRevision = simAccountRolePlanningPort_ ? simAccountRolePlanningPort_->ReadRoleProjectionRevision(historical) : 0;
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    if (!simIsReloadOpen_) { return {{view, 0, simDiscoveryEpoch_}, {view, 0, 0, {}}, 0, {}}; }
    if (const auto delivery = simReloadDeliveries_[historical].lock()) { delivery->Revoke(); }
    auto ticket = simAccounts_.BeginReload(view);
    std::vector<SimReloadAccountInput> affected;
    for (const auto &[subscription, expected] : ticket.simExpected_) {
        affected.push_back({subscription, expected.simIdentityRevision_, expected.simFields_});
    }
    const auto attempt = ticket.simAttempt_;
    return {{view, attempt, simDiscoveryEpoch_}, std::move(ticket), expectedRoleRevision, std::move(affected)};
}

/** @brief Runs one complete prepare/load/accept sequence without caching partial failures. */
SimReloadResult SimTopologyService::ReloadAccounts(SimAccountReadView view)
{
    const auto request = PrepareAccountReload(view);
    if (!request.simStoreRequest_.simLoadAttempt_) {
        return {};
    }
    const auto loaded = simStorePort_.LoadAccounts(request.simStoreRequest_);
    return AcceptAccountReload(request, loaded);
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
SimReloadResult SimTopologyService::AcceptAccountReload(const SimReloadRequest &request, const SimAccountLoadResult &loaded)
{
    SimReloadResult result {true, loaded.simLegacyResult_, loaded.simLegacyReturn_};
    const auto view = request.simStoreRequest_.simView_;
    const bool historical = view == SimAccountReadView::Historical;
    const auto sameRead = loaded.simRequest_ == request.simStoreRequest_ &&
        request.simStoreRequest_.simEpoch_ == simDiscoveryEpoch_ && request.simAcceptance_.simView_ == view &&
        request.simAcceptance_.simAttempt_ == request.simStoreRequest_.simLoadAttempt_;
    const bool imageValid = !loaded.simImage_ ||
        (loaded.simImage_->simSample_ == loaded.simRequest_ && loaded.simImage_->simPosition_.Valid());
    bool complete = sameRead && imageValid && loaded.simComplete_ && loaded.simLegacyResult_ == 0;
    std::vector<SimAccountRecord> records;
    std::vector<uint8_t> columns;
    std::set<SimSubscriptionId> identities;
    std::set<SimSubscriptionId> roleIdentities;
    if (complete) {
        records.reserve(loaded.simRows_.size());
        columns.reserve(loaded.simRows_.size());
        for (const auto &row : loaded.simRows_) {
            complete &= identities.insert(row.simSubscription_).second;
            if (!historical && (!(row.simValidReloadFields_ & ReloadPosition) ||
                !row.simLegacyPosition_ || row.simLegacyPosition_->simLegacySlotId_ < 0)) { complete = false; }
            const SimAccountProjection projection {row.simName_, row.simNumber_, row.simLegacyLabel_, row.simImsPreference_,
                row.simActive_, {}, row.simLegacyPosition_};
            records.push_back({row.simSubscription_, row.simIccid_, 1,
                historical ? std::nullopt : std::make_optional(projection),
                historical ? std::make_optional(projection) : std::nullopt});
            columns.push_back(row.simValidReloadFields_);
        }
    }
    bool roleRowsComplete = loaded.simRoleColumnsValid_;
    if (complete && roleRowsComplete) {
        for (const auto &row : loaded.simStoredRoles_) {
            roleRowsComplete &= roleIdentities.insert(row.simSubscription_).second;
        }
        roleRowsComplete &= roleIdentities == identities;
    }
    std::shared_ptr<SimRoleReloadDelivery> delivery;
    if (complete && roleRowsComplete && simAccountRolePlanningPort_) {
        delivery = std::make_shared<SimRoleReloadDelivery>();
        delivery->simEpoch_ = simDiscoveryEpoch_;
        delivery->simAttempt_ = request.simStoreRequest_.simLoadAttempt_;
        delivery->simExpectedRevision_ = request.simExpectedRoleProjectionRevision_;
        delivery->simHistorical_ = historical;
        if (loaded.simImage_ && loaded.simImage_->simCoversRoles_) { delivery->simPosition_ = loaded.simImage_->simPosition_; }
        delivery->simRows_ = loaded.simStoredRoles_;
    }
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        if (!simIsReloadOpen_) { result.simRoles_ = SimRoleReloadDisposition::Revoked; return result; }
        std::vector<SimAccountReloadPending> pending;
        pending.reserve(simPendingMetadata_.size() + simPendingDiscoveries_.size());
        for (const auto &[id, entry] : simPendingMetadata_) {
            (void)id;
            const auto &operation = entry.simEvidence_.simOperation_;
            pending.push_back({operation.simSubscription_, ReloadField(operation.simField_)});
        }
        for (const auto &[id, entry] : simPendingDiscoveries_) {
            (void)id;
            const auto subscription = simAccounts_.FindByIccid(entry.simTicket_.simObservation_.simIccid_);
            if (subscription) {
                const auto fields = ReloadPosition | ReloadActive |
                    (entry.simPlan_ && entry.simPlan_->simAccountFields_.simLegacyLabel_ ? ReloadLabel : 0);
                pending.push_back({*subscription, static_cast<uint8_t>(fields)});
            }
        }
        result.simAccounts_ = simAccounts_.AcceptReload(request.simAcceptance_, complete, records, columns,
            loaded.simImage_, pending, !simPendingDiscoveries_.empty(),
            SimAccountRemovalEvidencePolicy::REQUIRE_CERTIFIED);
        if (delivery && result.simAccounts_.simRoleMembershipEligible_) { simReloadDeliveries_[historical] = delivery; }
        else { delivery.reset(); }
    }
    if (delivery) {
        simAccountRolePlanningPort_->AcceptReloadedRoleProjectionSet(*delivery);
        result.simRoles_ = delivery->simReceipt_.load();
    }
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
    const auto existingIdentity = simAccounts_.FindByIccid(observation.simIccid_);
    if ((existingIdentity && !(*existingIdentity == account.simSubscription_)) ||
        !stored.simCallFinished_ || !stored.simWriteConfirmed_ || stored.simEffect_ != SimEffectKnowledge::ConfirmedApplied ||
        !stored.simAssignedSubscription_ || !(*stored.simAssignedSubscription_ == account.simSubscription_) ||
        account.simIccid_ != observation.simIccid_ || account.simIdentityRevision_ == 0) {
        return std::nullopt;
    }
    (void)simDiscoveryObservationLedger_.AcceptDiscovery(observation);
    const auto ticket = simDiscoveryObservationLedger_.BeginStore(observation, simBindingIndex_);
    if (!ticket) { return std::nullopt; }
    const auto existing = simAccounts_.Read(account.simSubscription_);
    if (!existing) {
        if (simAccounts_.AcceptDiscoveredAccount(account) != SimAccountAcceptance::Accepted) { return std::nullopt; }
    } else if (existing->simIccid_ != account.simIccid_ || existing->simIdentityRevision_ != account.simIdentityRevision_) {
        return std::nullopt;
    }
    const auto accepted = simDiscoveryObservationLedger_.CompleteStored(*ticket, stored.simEffect_, stored.simAssignedSubscription_,
        stored.simCallFinished_, simBindingIndex_);
    if (!accepted.simBindingAccepted_) { return std::nullopt; }
    const auto binding = simBindingIndex_.Find(observation.simSession_.simApplication_.simSlot_);
    simAccounts_.ProtectDiscovery(account.simSubscription_, account.simCurrent_.has_value(), false, stored.simPosition_);
    RevokeReloadRoles();
    simBindingIndex_.PublishBinding(*binding, observation.simSession_);
    return binding;
}

/* DiscoverAccount 已执行写前资格、锁外I/O与最终接纳；下列其余方法仍保留协议说明：
 *
 * AcceptNumberAfterCardWrite / AcceptIndependentNumberBackwrite：
 * 1. T短提交域核查binding/session、身份及号码字段版本，ReserveNumberField。
 *    显示名、IMS、label、active改变不使号码资格失效；同号码冲突资格覆盖整个调用。
 * 2. 锁外WriteDisplayNumber；返回后复核并依旧节点分别接纳Current/Historical，
 *    每投影使用自己的numberRevision，当前成功/历史失败保留原部分效果。
 * 3. 调用已结束且结果已接纳后才释放；已写但目标失效进入核对，不盲重发写卡/写库。
 *
 * AcceptCardDiscoveryObservation：
 * 1. 与AcceptCardSessionInvalidation同一T接纳序列，simDiscoveryObservationLedger_.AcceptDiscovery。
 *    simDiscoveryObservationLedger_.BeginStore固定独立admission/绑定revision；序列/epoch失效停止尚未发出的步骤。
 *    匹配读取或纯规划失败走EndPreparationFailure；已结束确认未生效时原用例按旧预算
 *    RetryAfterKnownNoEffect在同一有效观察上取得新admission，不要求新R事件、不因重复观察重发。
 * 2. 锁外MatchAccountByIccid；返回后复核观察及绑定键。向roles_请求角色片段，输入
 *    可以只有位置/既有策略，existingSubscription为空不强求插入前未知的新simId。
 *    父子关联、不嵌套等待；跨Owner冲突集合一次登记，失败不得持一个Owner资格等另一个。
 * 3. 经roles_->StillOwnsInitialRoleReservation复核A角色预留及T受影响键资格后，
 *    锁外WriteDiscoveredAccount一次旧Insert/Update。
 * 4. 返回后observations_.StillCurrent、绑定键和roles_->StillOwnsInitialRoleReservation分别复核。
 *    provider返回身份/effect/callFinished交observations_.CompleteStored最终接纳绑定或登记核对；
 *    Unknown/已写或未结束不能重试，旧失败不影响后来票据；
 *    角色片段经roles_->AcceptDiscoveredRoleProjection交A；不整行回灌或恢复旧快照。
 *    若已写而观察失效，保存assignedSubscription/部分效果进入核对，不绑定到新卡。
 *    通过FinalizeInitialRoleReservation(planned,{callFinished,storageEffect,projectionsAcceptedOrReconciled})
 *    交A核验释放；DB已写但观察失效时先核对，不以callFinished单独释放；T资格遵守相同结束/核对条件。
 * AcceptCardSessionInvalidation：按同一序列失效观察，再以原BindingRef撤销相关键；
 *    R合法观察校验不替代本T序列及锁外I/O后的复核，禁止回包时补贴当前会话。
 *
 * PrepareAccountReload / AcceptAccountReload：Current与Historical分别发起LoadAccounts，
 * 保存本次view/attempt、相关身份/各字段版本及A角色投影版本。失败只保留该view旧值并
 * 沿原预算重试，不阻止另一view成功；同次读取的storedRoles交roles_->AcceptReloadedRoleProjectionSet。
 * T在发起时accounts_.BeginReload生成独立view/attempt及成员快照；结果按accounts_.AcceptReload
 * 接纳整次读取与成员移除，再用AcceptReloadProjection按相关版本接纳字段；同值重载不增号码版本，
 * 旧读取不覆盖新写的号码等字段，也不能删除读取后新增/更新的成员；
 * 同一行较新名称可以保留，而未冲突号码/active仍可接受。不要从A当前态重造旧DB角色。
 *
 * 原执行接纳点先PrepareActivationProgress取得T admission，再BeginActivationProgress；
 * AcceptActivationProgress按完整epoch/owner/request/step/attempt/session准入，
 * 在原两次Hook及失败出口更新槽进度；false不释放R资源、不证明设备静止。
 *
 * G2仍保留SetShowNumberToDB在该步骤GetTargetSimId(slot)的解析时点及旧错误轨迹；
 * 固定目标/陈旧拒绝为G3增强。名称、IMS、标签、初始化、current/all重载、Monitor、
 * provider/用户重连、卡探测、eSIM插入和普通/force/卫星旧写者全部按WU委托，不能双写。
 */
} // namespace OHOS::Telephony::MultiSim
