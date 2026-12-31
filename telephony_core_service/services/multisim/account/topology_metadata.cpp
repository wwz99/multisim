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
/** @file Implements Account metadata, IMS preference, and number acceptance flows. */
#include "account/topology_service.h"

#include <algorithm>

namespace OHOS::Telephony::MultiSim {
std::optional<SimAccountView> SimTopologyService::ReadAccountAtSlot(SimSlotTarget origin) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto binding = simBindingIndex_.Find(origin.simSlot_);
    return binding ? ReadAccount(binding->simSubscription_) : std::nullopt;
}

SimAccountMetadataResult SimTopologyService::SetDisplayName(SimSlotTarget origin, const std::u16string &name,
    const SimCompletionPlan &completion)
{
    return UpdateMetadata(origin, MetadataValue::Text(SimAccountMetadataField::DisplayName, name), completion)
        .simAcceptance_;
}

SimAccountMetadataResult SimTopologyService::SetSimLabel(const std::string &iccid, int32_t legacyLabel,
    const SimCompletionPlan &completion)
{
    if (iccid.empty() || !IsLegacyLabelIndex(legacyLabel)) {
        return SimAccountMetadataResult::InvalidLabel;
    }
    return UpdateMetadata(iccid, MetadataValue::Integer(SimAccountMetadataField::Label, legacyLabel), completion)
        .simAcceptance_;
}

int32_t SimTopologyService::SaveImsPreference(SimSlotTarget origin, int32_t preference,
    const SimCompletionPlan &completion)
{
    return UpdateMetadata(origin, MetadataValue::Integer(SimAccountMetadataField::ImsPreference, preference),
        completion).RawResult();
}

/**
 * @brief Reads IMS preference without conflating no row, failure, and value.
 *
 * The output preserves the legacy UNKNOWN sentinel on every path except a
 * provider Value response; the return remains the legacy success interpretation.
 */
int32_t SimTopologyService::QueryImsPreference(SimSlotTarget origin, int32_t &preference)
{
    preference = -1; // Legacy UNKNOWN, also the fallback for a missing Provider row or failed query.
    std::string iccid;
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        const auto binding = simBindingIndex_.Find(origin.simSlot_);
        const auto account = binding ? simAccounts_.Read(binding->simSubscription_) : std::nullopt;
        if (!simSupportsMetadata_ || !account || !account->simCurrent_ || account->simIccid_.empty()) {
            return -1;
        }
        iccid = account->simIccid_;
    }
    const auto read = simStorePort_.QueryImsPreferenceByIccid(iccid);
    if (read.simStatus_ == SimImsPreferenceReadStatus::Value) {
        preference = read.simValue_;
    }
    return 0;
}

std::optional<SimSessionRef> SimTopologyService::ReadNumberSession(SimSlotId slot) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simBindingIndex_.Source(slot);
}

std::optional<SimNumberExecutionTarget> SimTopologyService::PrepareNumberTarget(SimSlotTarget origin,
    const SimSessionRef &session) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return PrepareNumberTargetLocked(origin, session);
}

std::optional<SimNumberExecutionTarget> SimTopologyService::PrepareNumberTargetLocked(SimSlotTarget origin,
    const SimSessionRef &session) const
{
    const auto binding = simBindingIndex_.Find(origin.simSlot_);
    const auto source = simBindingIndex_.Source(origin.simSlot_);
    if (!binding || !source || !(*source == session)) {
        return std::nullopt;
    }
    const auto account = simAccounts_.Read(binding->simSubscription_);
    if (!account || !account->simCurrent_) {
        return std::nullopt;
    }
    return SimNumberExecutionTarget {*binding, session, account->simIdentityRevision_,
        {account->simCurrent_->simRevisions_.simNumber_, account->simHistorical_ ?
            std::make_optional(account->simHistorical_->simRevisions_.simNumber_) : std::nullopt}};
}

bool SimTopologyService::StillMatchesNumberTarget(const SimNumberExecutionTarget &target) const
{
    const auto current = PrepareNumberTargetLocked({target.simBinding_.simSlot_}, target.simSession_);
    return current && current->simBinding_ == target.simBinding_ &&
        current->simIdentityRevision_ == target.simIdentityRevision_ &&
        current->simNumberRevisions_ == target.simNumberRevisions_;
}

SimNumberAcceptance SimTopologyService::AcceptNumberAfterCardWrite(const SimNumberExecutionTarget &target,
    const std::u16string &number, SimStepRef original)
{
    return WriteNumber(target, number, original);
}

SimNumberAcceptance SimTopologyService::WriteNumber(const SimNumberExecutionTarget &target,
    const std::u16string &number, std::optional<SimStepRef> parent)
{
    const SimCompletionPlan internal {SimInternalCompletionRoute {{0}}, false};
    const auto result = UpdateMetadata(SimSlotTarget {target.simBinding_.simSlot_},
        MetadataValue::Text(SimAccountMetadataField::DisplayNumber, number), internal, &target, parent);
    return {result.simAcceptance_, result.simOutcome_, result.simCurrentAccepted_, result.simHistoricalAccepted_};
}

SimNumberAcceptance SimTopologyService::AcceptIndependentNumberBackwrite(const SimNumberExecutionTarget &target,
    const std::u16string &number)
{
    return WriteNumber(target, number, std::nullopt);
}

bool SimTopologyService::HasPendingMetadata(SimSubscriptionId subscription, SimAccountMetadataField field) const
{
    return std::any_of(simPendingMetadata_.begin(), simPendingMetadata_.end(), [&](const auto &entry) {
        const auto &operation = entry.second.simEvidence_.simOperation_;
        return operation.simSubscription_ == subscription &&
            (!simHasIndependentMetadataFields_ || operation.simField_ == field);
    });
}

bool SimTopologyService::HasPendingDiscoveryWrite(const std::string &iccid, SimAccountMetadataField field) const
{
    if (simHasIndependentMetadataFields_ && field != SimAccountMetadataField::Label) {
        return false; // Of these fields, a discovery only writes the label.
    }
    return std::any_of(simPendingDiscoveries_.begin(), simPendingDiscoveries_.end(), [&](const auto &entry) {
        return entry.second.simTicket_.simObservation_.simIccid_ == iccid;
    });
}

/**
 * @brief Pin the selected account and its revisions under the caller's commit lock.
 * @param[in] target Original slot, direct ICCID or historical eSIM subscription.
 * @return An owned write target, or no match when identity or eligibility is missing.
 */
std::optional<SimTopologyService::MetadataAccount> SimTopologyService::FindMetadataAccount(
    const MetadataTarget &target) const
{
    std::optional<SimBindingRef> binding;
    std::optional<SimSubscriptionId> subscription;
    if (const auto *iccid = std::get_if<std::string>(&target)) {
        subscription = simAccounts_.FindByIccid(*iccid);
    } else if (const auto *identity = std::get_if<SimSubscriptionId>(&target)) {
        subscription = *identity;
    } else if (const auto *location = std::get_if<SimSlotTarget>(&target)) {
        binding = simBindingIndex_.Find(location->simSlot_);
        if (!binding) {
            return std::nullopt;
        }
        subscription = binding->simSubscription_;
    }
    auto account = subscription ? simAccounts_.Read(*subscription) : std::nullopt;
    if (!account || account->simIccid_.empty() || (binding && !account->simCurrent_)) {
        return std::nullopt;
    }
    if (std::holds_alternative<SimSubscriptionId>(target) &&
        (!account->simHistorical_ || !account->simHistorical_->simIsEsim_)) {
        return std::nullopt;
    }
    return MetadataAccount {std::move(*account), binding};
}

std::optional<SimAccountMetadataOperation> SimTopologyService::BeginMetadataWrite(const SimAccountRecord &account,
    SimAccountMetadataField field, const SimCompletionPlan &completion, std::optional<SimStepRef> parent)
{
    const auto subscription = account.simSubscription_;
    if (HasPendingMetadata(subscription, field) || HasPendingDiscoveryWrite(account.simIccid_, field)) {
        return std::nullopt;
    }
    const auto request = simMetadataOperations_.Begin(SimSubscriptionTarget {subscription}, completion, parent);
    if (!simMetadataOperations_.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt)) {
        simMetadataOperations_.MarkTerminal(request, SimTerminalState::Failed);
        simMetadataOperations_.RetireAfterEvidenceRetention(request);
        return std::nullopt;
    }
    const SimAccountMetadataOperation operation {{request, 1, 0}, subscription, field};
    simAccounts_.ReserveReloadFieldProtection(subscription);
    simPendingMetadata_.emplace(request, PendingMetadata {{operation, {}}});
    return operation;
}

SimAccountMetadataOutcome SimTopologyService::StoreMetadata(const SimAccountMetadataOperation &operation,
    const SimAccountRecord &account, const MetadataValue &value)
{
    const auto subscription = account.simSubscription_;
    switch (value.simField_) {
        case SimAccountMetadataField::DisplayNumber:
            return simStorePort_.WriteDisplayNumber(operation, SimAccountNumberPatch {subscription, value.simText_});
        case SimAccountMetadataField::DisplayName:
            return simStorePort_.WriteDisplayName(operation, SimAccountNamePatch {subscription, value.simText_});
        case SimAccountMetadataField::Label:
            return simStorePort_.WriteLabel(operation,
                SimAccountLabelPatch {subscription, value.simInteger_, account.simIccid_});
        case SimAccountMetadataField::ImsPreference:
            return simStorePort_.WriteImsPreference(operation,
                SimAccountImsPreferencePatch {subscription, value.simInteger_, account.simIccid_});
    }
    return {};
}

/**
 * @brief Admits one metadata operation, performs store I/O unlocked, then accepts its effect.
 *
 * The request and expected identity are fixed before the external call. The
 * service re-locks to validate Account facts, mark the request terminal, and
 * retain Unknown effects for later reconciliation. No lock spans provider I/O.
 *
 * @param[in] target Slot, ICCID or eSIM subscription supplied by the original entry.
 * @param[in] value Single field and proposed value.
 * @param[in] completion Original completion route and notification policy.
 * @param[in] number Optional execution target borrowed for this call after a Card write.
 * @param[in] parent Original Card step, when the write follows a Card result.
 * @return Account acceptance and the store evidence, if a write was submitted.
 */
SimTopologyService::MetadataWriteResult SimTopologyService::UpdateMetadata(const MetadataTarget &target,
    const MetadataValue &value, const SimCompletionPlan &completion, const SimNumberExecutionTarget *number,
    std::optional<SimStepRef> parent)
{
    std::unique_lock<std::recursive_mutex> guard(simCommitMutex_);
    // A number that the card already accepted is still written after discovery has been sealed, if its target is valid.
    if (number ? !StillMatchesNumberTarget(*number) : !simIsAcceptingDiscovery_) {
        return {SimAccountMetadataResult::Conflict};
    }
    const auto found = FindMetadataAccount(target);
    // The subscription entry reads the full historical list before searching for an eligible eSIM.
    if (!found && std::holds_alternative<SimSubscriptionId>(target)) {
        return {simAccounts_.HasHistoricalAccounts() ? SimAccountMetadataResult::InvalidLabel :
            SimAccountMetadataResult::HistoricalMissing};
    }
    // SetShowName checks the current identity before attempting the provider update.
    if (!found && value.simField_ == SimAccountMetadataField::DisplayName) {
        return {SimAccountMetadataResult::NoAccount};
    }
    if (!simSupportsMetadata_) {
        return {SimAccountMetadataResult::DatabaseWriteFailed};
    }
    if (!found) {
        return {SimAccountMetadataResult::NoAccount};
    }
    const auto operation = BeginMetadataWrite(found->simAccount_, value.simField_, completion, parent);
    if (!operation) {
        return {SimAccountMetadataResult::Conflict};
    }
    guard.unlock();
    const auto outcome = StoreMetadata(*operation, found->simAccount_, value);
    guard.lock();
    return SettleMetadataWrite(*operation, *found, value, outcome);
}

SimTopologyService::MetadataWriteResult SimTopologyService::SettleMetadataWrite(
    const SimAccountMetadataOperation &operation, const MetadataAccount &target, const MetadataValue &value,
    const SimAccountMetadataOutcome &outcome)
{
    const auto request = operation.simOriginal_.simRequest_;
    const bool unresolved = !outcome.Settled();
    simMetadataOperations_.AcceptResult(operation.simOriginal_,
        unresolved ? SimEffectKnowledge::Unknown : outcome.simEffect_);
    MetadataWriteResult result {SimAccountMetadataResult::DatabaseWriteFailed, outcome};
    // Legacy judges the same store result differently for each field: any result, zero only, or anything but -1.
    const bool legacyAccepts = value.simField_ == SimAccountMetadataField::ImsPreference ||
        (value.simField_ == SimAccountMetadataField::Label ? outcome.simLegacyResult_ == 0 :
            outcome.simLegacyResult_ != -1);
    if (outcome.simCallFinished_ && outcome.simEffect_ == SimEffectKnowledge::ConfirmedApplied && legacyAccepts) {
        result = AcceptMetadata(target, value, outcome);
    }
    auto &pending = simPendingMetadata_.at(request);
    pending.simEvidence_.simOutcome_ = outcome;
    const bool succeeded = result.simAcceptance_ == SimAccountMetadataResult::Success;
    simMetadataOperations_.MarkTerminal(request,
        unresolved ? SimTerminalState::NeedsReconciliation :
        (succeeded ? SimTerminalState::Succeeded : SimTerminalState::Failed));
    if (!simMetadataOperations_.ClaimCompletion(request)) {
        return {SimAccountMetadataResult::Conflict};
    }
    if (unresolved) {
        pending.simReconcilable_ = true;
    } else {
        simMetadataOperations_.RetireAfterEvidenceRetention(request);
        simPendingMetadata_.erase(request);
    }
    return result;
}

SimTopologyService::MetadataWriteResult SimTopologyService::AcceptMetadata(const MetadataAccount &target,
    const MetadataValue &value, const SimAccountMetadataOutcome &outcome)
{
    const auto &original = target.simAccount_;
    const auto current = simAccounts_.Read(original.simSubscription_);
    if (!current || current->simIdentityRevision_ != original.simIdentityRevision_ ||
        current->simIccid_ != original.simIccid_ ||
        (target.simBinding_ && !simBindingIndex_.StillMatches(*target.simBinding_))) {
        return {SimAccountMetadataResult::Conflict, outcome};
    }
    const bool currentAccepted = original.simCurrent_ && AcceptMetadataInView(original.simSubscription_,
        SimAccountReadView::Current, original.simCurrent_->simRevisions_, value, outcome.simPosition_);
    const bool historicalAccepted = original.simHistorical_ && AcceptMetadataInView(original.simSubscription_,
        SimAccountReadView::Historical, original.simHistorical_->simRevisions_, value, outcome.simPosition_);
    auto acceptance = SimAccountMetadataResult::Success;
    if ((original.simCurrent_ && !currentAccepted) || (original.simHistorical_ && !historicalAccepted)) {
        acceptance = SimAccountMetadataResult::Conflict;
    } else if (!original.simHistorical_ && (value.simField_ == SimAccountMetadataField::DisplayName ||
        value.simField_ == SimAccountMetadataField::DisplayNumber)) {
        acceptance = SimAccountMetadataResult::HistoricalMissing;
    }
    return {acceptance, outcome, currentAccepted, historicalAccepted};
}

bool SimTopologyService::AcceptMetadataInView(SimSubscriptionId subscription, SimAccountReadView view,
    const SimAccountFieldRevisions &expected, const MetadataValue &value, std::optional<SimStorePosition> position)
{
    auto accepted = SimAccountAcceptance::ChangedInputs;
    switch (value.simField_) {
        case SimAccountMetadataField::DisplayNumber:
            accepted = simAccounts_.AcceptNumberVisibility(subscription, view, expected.simNumber_, value.simText_);
            break;
        case SimAccountMetadataField::DisplayName:
            accepted = simAccounts_.AcceptDisplayName(subscription, view, expected.simName_, value.simText_);
            break;
        case SimAccountMetadataField::Label:
            accepted = simAccounts_.AcceptLabel(subscription, view, expected.simLabel_, value.simInteger_);
            break;
        case SimAccountMetadataField::ImsPreference:
            accepted = simAccounts_.ConfirmImsPreferenceWrite(subscription, view, expected.simImsPreference_);
            break;
    }
    if (accepted != SimAccountAcceptance::Accepted) {
        return false;
    }
    simAccounts_.ProtectReloadFields(subscription, view, ReloadField(value.simField_), position);
    return true;
}

uint8_t SimTopologyService::ReloadField(SimAccountMetadataField field)
{
    switch (field) {
        case SimAccountMetadataField::DisplayName: return ReloadName;
        case SimAccountMetadataField::DisplayNumber: return ReloadNumber;
        case SimAccountMetadataField::Label: return ReloadLabel;
        case SimAccountMetadataField::ImsPreference: return ReloadIms;
    }
    return 0;
}

size_t SimTopologyService::PendingMetadataCount() const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simPendingMetadata_.size();
}

std::vector<SimAccountMetadataEvidence> SimTopologyService::ReadPendingMetadata() const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    std::vector<SimAccountMetadataEvidence> receipts;
    receipts.reserve(simPendingMetadata_.size());
    for (const auto &entry : simPendingMetadata_) {
        receipts.push_back(entry.second.simEvidence_);
    }
    return receipts;
}

/**
 * @brief Reconciles retained late provider evidence without replaying the write.
 *
 * Matching is repeated before and after the unlocked evidence read. A retained
 * operation is retired only for settled, non-conflicting evidence from the exact
 * original operation.
 */
bool SimTopologyService::ReconcileMetadata(const SimAccountMetadataOperation &operation)
{
    std::unique_lock<std::recursive_mutex> guard(simCommitMutex_);
    const auto matches = [&] {
        const auto found = simPendingMetadata_.find(operation.simOriginal_.simRequest_);
        return found != simPendingMetadata_.end() && found->second.simReconcilable_ &&
            found->second.simEvidence_.simOperation_ == operation;
    };
    if (!matches()) {
        return false;
    }
    guard.unlock();
    const auto evidence = simStorePort_.ReadMetadataEvidence(operation);
    guard.lock();
    if (!matches() || !evidence || !(evidence->simOperation_ == operation) ||
        !evidence->simOutcome_.Settled()) {
        return false;
    }
    const auto previous =
        simPendingMetadata_.at(operation.simOriginal_.simRequest_).simEvidence_.simOutcome_.simEffect_;
    if (previous != SimEffectKnowledge::Unknown && previous != evidence->simOutcome_.simEffect_) {
        return false;
    }
    if (!simMetadataOperations_.AcceptLateEvidence(operation.simOriginal_, evidence->simOutcome_.simEffect_)) {
        return false;
    }
    if (evidence->simOutcome_.simEffect_ == SimEffectKnowledge::ConfirmedApplied) {
        for (const auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
            simAccounts_.ProtectReloadFields(operation.simSubscription_, view, ReloadField(operation.simField_),
                evidence->simOutcome_.simPosition_);
        }
    }
    simMetadataOperations_.RetireAfterEvidenceRetention(operation.simOriginal_.simRequest_);
    simPendingMetadata_.erase(operation.simOriginal_.simRequest_);
    return true;
}
} // namespace OHOS::Telephony::MultiSim
