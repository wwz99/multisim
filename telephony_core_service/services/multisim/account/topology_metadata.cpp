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
/** @brief Resolves a still-current binding to its Current account projection. */
std::optional<SimAccountView> SimTopologyService::ReadAccountAtSlot(SimSlotTarget origin) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    const auto binding = simBindingIndex_.Find(origin.simSlot_);
    return binding && simBindingIndex_.StillMatches(*binding) ? ReadAccount(binding->simSubscription_) : std::nullopt;
}

/** @brief Starts a tracked display-name update at the current Account binding. */
SimAccountMetadataResult SimTopologyService::SetDisplayName(SimSlotTarget origin, const std::u16string &name,
    const SimCompletionPlan &completion)
{
    return UpdateMetadata(SimAccountMetadataField::DisplayName, origin, name, completion).simAcceptance_;
}

/** @brief Validates the legacy label and starts an ICCID-selected tracked update. */
SimAccountMetadataResult SimTopologyService::SetSimLabel(const std::string &iccid, int32_t legacyLabel,
    const SimCompletionPlan &completion)
{
    if (iccid.empty() || legacyLabel < 1 || legacyLabel > 10) { return SimAccountMetadataResult::InvalidLabel; }
    return UpdateMetadata(SimAccountMetadataField::Label, iccid, legacyLabel, completion).simAcceptance_;
}

/** @brief Starts a tracked IMS preference update and returns its original call result. */
int32_t SimTopologyService::SaveImsPreference(SimSlotTarget origin, int32_t preference, const SimCompletionPlan &completion)
{
    return UpdateMetadata(SimAccountMetadataField::ImsPreference, origin, preference, completion).RawResult();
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
        if (!simSupportsMetadata_ || !account || !account->simCurrent_ || account->simIccid_.empty() ||
            !simBindingIndex_.StillMatches(*binding)) {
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

/** @brief Reads the Account-owned source session used by number operations. */
std::optional<SimSessionRef> SimTopologyService::ReadNumberSession(SimSlotId slot) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simBindingIndex_.Source(slot);
}

/** @brief Captures a number target under the same lock used to validate identity. */
std::optional<SimNumberExecutionTarget> SimTopologyService::PrepareNumberTarget(SimSlotTarget origin,
    const SimSessionRef &session) const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return PrepareNumberTargetLocked(origin, session);
}

/** @brief Captures number identity facts; caller must already protect the commit domain. */
std::optional<SimNumberExecutionTarget> SimTopologyService::PrepareNumberTargetLocked(SimSlotTarget origin,
    const SimSessionRef &session) const
{
    const auto binding = simBindingIndex_.Find(origin.simSlot_);
    const auto source = simBindingIndex_.Source(origin.simSlot_);
    if (!binding || !source || !(*source == session)) { return std::nullopt; }
    const auto account = simAccounts_.Read(binding->simSubscription_);
    if (!account || !account->simCurrent_) { return std::nullopt; }
    return SimNumberExecutionTarget {*binding, session, account->simIdentityRevision_,
        {account->simCurrent_->simRevisions_.simNumber_, account->simHistorical_ ?
            std::make_optional(account->simHistorical_->simRevisions_.simNumber_) : std::nullopt}};
}

/** @brief Revalidates the target's binding, identity revision, and both number revisions. */
bool SimTopologyService::StillMatchesNumberTarget(const SimNumberExecutionTarget &target) const
{
    const auto current = PrepareNumberTargetLocked({target.simBinding_.simSlot_}, target.simSession_);
    return current && current->simBinding_.simBindingRevision_ == target.simBinding_.simBindingRevision_ &&
        current->simBinding_.simSubscription_ == target.simBinding_.simSubscription_ &&
        current->simIdentityRevision_ == target.simIdentityRevision_ && current->simNumberRevisions_ == target.simNumberRevisions_;
}

/** @brief Accepts a number after the Card write and original runtime step settled. */
SimNumberAcceptance SimTopologyService::AcceptNumberAfterCardWrite(const SimNumberExecutionTarget &target,
    const std::u16string &number, SimStepRef original)
{
    return WriteNumber(target, number, original);
}

/** @brief Runs tracked number persistence and converts its result to number acceptance. */
SimNumberAcceptance SimTopologyService::WriteNumber(const SimNumberExecutionTarget &target, const std::u16string &number,
    std::optional<SimStepRef> parent)
{
    const SimCompletionPlan internal {SimInternalCompletionRoute {{0}}, false};
    const auto result = UpdateMetadata(SimAccountMetadataField::DisplayNumber, SimSlotTarget {target.simBinding_.simSlot_},
        number, internal, &target, parent);
    return {result.simAcceptance_, result.simOutcome_, result.simCurrentAccepted_, result.simHistoricalAccepted_};
}

/** @brief Persists a query-derived number without adding a Card-write step. */
SimNumberAcceptance SimTopologyService::AcceptIndependentNumberBackwrite(const SimNumberExecutionTarget &target,
    const std::u16string &number)
{
    return WriteNumber(target, number, std::nullopt);
}

/** @brief Detects metadata/discovery overlap for the stable account identified by ICCID. */
bool SimTopologyService::MetadataConflictsWithDiscovery(const std::string &iccid) const
{
    if (simPendingMetadata_.empty()) { return false; }
    const auto subscription = simAccounts_.FindByIccid(iccid);
    return std::any_of(simPendingMetadata_.begin(), simPendingMetadata_.end(), [&](const auto &entry) {
        const auto &operation = entry.second.simEvidence_.simOperation_;
        return subscription == operation.simSubscription_ &&
            (!simHasIndependentMetadataFields_ || operation.simField_ == SimAccountMetadataField::Label);
    });
}

/**
 * @brief Admits one metadata operation, performs store I/O unlocked, then accepts its effect.
 *
 * The request and expected identity are fixed before the external call. The
 * service re-locks to validate Account facts, mark the request terminal, and
 * retain Unknown effects for later reconciliation. No lock spans provider I/O.
 */
SimTopologyService::MetadataWriteResult SimTopologyService::UpdateMetadata(SimAccountMetadataField field,
    const MetadataTarget &target, const MetadataValue &value, const SimCompletionPlan &completion,
    const SimNumberExecutionTarget *number, std::optional<SimStepRef> parent)
{
    std::unique_lock<std::recursive_mutex> guard(simCommitMutex_);
    if ((!simIsAcceptingDiscovery_ && !number) || (number && !StillMatchesNumberTarget(*number))) {
        return {SimAccountMetadataResult::Conflict};
    }
    if (!simSupportsMetadata_) { return {SimAccountMetadataResult::DatabaseWriteFailed}; }

    const auto *location = std::get_if<SimSlotTarget>(&target);
    const auto *iccidTarget = std::get_if<std::string>(&target);
    if (!location && !iccidTarget) { return {SimAccountMetadataResult::NoAccount}; }
    const auto binding = location ? simBindingIndex_.Find(location->simSlot_) : std::nullopt;
    const auto identity = location ? (binding ? std::make_optional(binding->simSubscription_) : std::nullopt) :
        simAccounts_.FindByIccid(*iccidTarget);
    const auto account = identity ? simAccounts_.Read(*identity) : std::nullopt;
    if (!account || account->simIccid_.empty() ||
        (location && (!binding || !simBindingIndex_.StillMatches(*binding) || !account->simCurrent_))) {
        return {SimAccountMetadataResult::NoAccount};
    }
    const auto overlaps = [&](const auto &entry) {
        const auto &operation = entry.second.simEvidence_.simOperation_;
        return operation.simSubscription_ == *identity &&
            (!simHasIndependentMetadataFields_ || operation.simField_ == field);
    };
    if (std::any_of(simPendingMetadata_.begin(), simPendingMetadata_.end(), overlaps) ||
        ((!simHasIndependentMetadataFields_ || field == SimAccountMetadataField::Label) &&
         std::any_of(simPendingDiscoveries_.begin(), simPendingDiscoveries_.end(), [&](const auto &entry) {
             return entry.second.simTicket_.simObservation_.simIccid_ == account->simIccid_;
         }))) {
        return {SimAccountMetadataResult::Conflict};
    }

    using Patch = std::variant<SimAccountNamePatch, SimAccountLabelPatch, SimAccountImsPreferencePatch, SimAccountNumberPatch>;
    std::optional<Patch> write;
    const auto setStringPatch = [&](SimAccountMetadataField expected) -> const std::u16string * {
        return field == expected ? std::get_if<std::u16string>(&value) : nullptr;
    };
    switch (field) {
        case SimAccountMetadataField::DisplayNumber:
            if (const auto *text = setStringPatch(SimAccountMetadataField::DisplayNumber)) {
                write = SimAccountNumberPatch {*identity, *text};
            }
            break;
        case SimAccountMetadataField::DisplayName:
            if (const auto *text = setStringPatch(SimAccountMetadataField::DisplayName)) {
                write = SimAccountNamePatch {*identity, *text};
            }
            break;
        case SimAccountMetadataField::Label:
            if (const auto *label = std::get_if<int32_t>(&value)) {
                write = SimAccountLabelPatch {*identity, *label, account->simIccid_};
            }
            break;
        case SimAccountMetadataField::ImsPreference:
            if (const auto *preferenceValue = std::get_if<int32_t>(&value)) {
                write = SimAccountImsPreferencePatch {*identity, *preferenceValue, account->simIccid_};
            }
            break;
    }
    if (!write) { return {SimAccountMetadataResult::Conflict}; }
    const auto request = simMetadataOperations_.Begin(SimSubscriptionTarget {*identity}, completion, parent);
    const SimAccountMetadataOperation operation {{request, 1, 0}, *identity, field};
    if (!simMetadataOperations_.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt)) {
        simMetadataOperations_.MarkTerminal(request, SimTerminalState::Failed);
        simMetadataOperations_.RetireAfterEvidenceRetention(request);
        return {SimAccountMetadataResult::Conflict};
    }
    simAccounts_.ReserveReloadFieldProtection(*identity);
    simPendingMetadata_.emplace(request, PendingMetadata {{operation, {}}});

    guard.unlock();
    SimAccountMetadataOutcome outcome;
    switch (field) {
        case SimAccountMetadataField::DisplayNumber: {
            const auto *patch = std::get_if<SimAccountNumberPatch>(&*write);
            if (!patch) { outcome = {}; break; }
            outcome = simStorePort_.WriteDisplayNumber(operation, *patch);
            break;
        }
        case SimAccountMetadataField::DisplayName: {
            const auto *patch = std::get_if<SimAccountNamePatch>(&*write);
            if (!patch) { outcome = {}; break; }
            outcome = simStorePort_.WriteDisplayName(operation, *patch);
            break;
        }
        case SimAccountMetadataField::Label: {
            const auto *patch = std::get_if<SimAccountLabelPatch>(&*write);
            if (!patch) { outcome = {}; break; }
            outcome = simStorePort_.WriteLabel(operation, *patch);
            break;
        }
        case SimAccountMetadataField::ImsPreference: {
            const auto *patch = std::get_if<SimAccountImsPreferencePatch>(&*write);
            if (!patch) { outcome = {}; break; }
            outcome = simStorePort_.WriteImsPreference(operation, *patch);
            break;
        }
    }
    guard.lock();

    const bool unresolved = !outcome.Settled();
    simMetadataOperations_.AcceptResult(operation.simOriginal_, unresolved ? SimEffectKnowledge::Unknown : outcome.simEffect_);
    MetadataWriteResult result {SimAccountMetadataResult::DatabaseWriteFailed, outcome};
    const bool mayAccept = field == SimAccountMetadataField::ImsPreference ||
        (field == SimAccountMetadataField::Label ? outcome.simLegacyResult_ == 0 : outcome.simLegacyResult_ != -1);
    if (outcome.simCallFinished_ && outcome.simEffect_ == SimEffectKnowledge::ConfirmedApplied && mayAccept) {
        result = AcceptMetadata(*account, binding, field, value, outcome.simPosition_);
        result.simOutcome_ = outcome;
    }
    auto &pending = simPendingMetadata_.at(request);
    pending.simEvidence_.simOutcome_ = outcome;
    simMetadataOperations_.MarkTerminal(request, unresolved ? SimTerminalState::NeedsReconciliation :
        (result.simAcceptance_ == SimAccountMetadataResult::Success ? SimTerminalState::Succeeded : SimTerminalState::Failed));
    if (!simMetadataOperations_.ClaimCompletion(request)) { return {SimAccountMetadataResult::Conflict}; }
    if (unresolved) {
        pending.simReconcilable_ = true;
    } else {
        simMetadataOperations_.RetireAfterEvidenceRetention(request);
        simPendingMetadata_.erase(request);
    }
    return result;
}

/** @brief Applies confirmed metadata to each still-matching original account projection. */
SimTopologyService::MetadataWriteResult SimTopologyService::AcceptMetadata(const SimAccountRecord &original,
    const std::optional<SimBindingRef> &binding, SimAccountMetadataField field, const MetadataValue &value,
    std::optional<SimStorePosition> position)
{
    const auto current = simAccounts_.Read(original.simSubscription_);
    if (!current || current->simIdentityRevision_ != original.simIdentityRevision_ || current->simIccid_ != original.simIccid_ ||
        (binding && !simBindingIndex_.StillMatches(*binding))) {
        return {SimAccountMetadataResult::Conflict};
    }
    // CD-05 写后错误原子化：先按写者捕获的字段版本做只读预检，任何一视图在
    // Provider I/O 窗口后缺失或版本已变，都整体拒绝，不在 Current 上留下半写。
    // 这里只比版本相等（不含 MAX 耗尽边界）：即使命中 MAX，后续 Accept* 在失败
    // 路径同样不落任何值，且幂等值分支本就不需要推进版本，因此不会产生半写。
    const auto fieldRevisionMatches = [&](const SimAccountProjection &now, const SimAccountProjection &captured) {
        switch (field) {
            case SimAccountMetadataField::DisplayName:
                return now.simRevisions_.simName_ == captured.simRevisions_.simName_;
            case SimAccountMetadataField::DisplayNumber:
                return now.simRevisions_.simNumber_ == captured.simRevisions_.simNumber_;
            case SimAccountMetadataField::Label:
                return now.simRevisions_.simLabel_ == captured.simRevisions_.simLabel_;
            case SimAccountMetadataField::ImsPreference:
                return now.simRevisions_.simImsPreference_ == captured.simRevisions_.simImsPreference_;
        }
        return false;
    };
    const auto *currentNow = current->simCurrent_ ? &*current->simCurrent_ : nullptr;
    const auto *historicalNow = current->simHistorical_ ? &*current->simHistorical_ : nullptr;
    const bool currentProjectable = !original.simCurrent_ ||
        (currentNow && fieldRevisionMatches(*currentNow, *original.simCurrent_));
    const bool historicalProjectable = !original.simHistorical_ ||
        (historicalNow && fieldRevisionMatches(*historicalNow, *original.simHistorical_));
    if (!currentProjectable || !historicalProjectable) {
        return {SimAccountMetadataResult::Conflict};
    }
    if (!original.simHistorical_ &&
        (field == SimAccountMetadataField::DisplayName || field == SimAccountMetadataField::DisplayNumber)) {
        return {SimAccountMetadataResult::HistoricalMissing};
    }
    // 两视图均仍匹配写者捕获；在同一提交锁内落值并建立 reload 保护。
    MetadataWriteResult acceptance {SimAccountMetadataResult::Success};
    const auto apply = [&](SimAccountReadView view, const std::optional<SimAccountProjection> &projection) {
        if (!projection) { return true; }
        auto result = SimAccountAcceptance::ChangedInputs;
        switch (field) {
            case SimAccountMetadataField::DisplayNumber: {
                const auto *text = std::get_if<std::u16string>(&value);
                if (!text) { return false; }
                result = simAccounts_.AcceptNumberVisibility(
                    original.simSubscription_, view, projection->simRevisions_.simNumber_, *text);
                break;
            }
            case SimAccountMetadataField::DisplayName: {
                const auto *text = std::get_if<std::u16string>(&value);
                if (!text) { return false; }
                result = simAccounts_.AcceptDisplayName(original.simSubscription_, view, projection->simRevisions_.simName_, *text);
                break;
            }
            case SimAccountMetadataField::Label: {
                const auto *label = std::get_if<int32_t>(&value);
                if (!label) { return false; }
                result = simAccounts_.AcceptLabel(
                    original.simSubscription_, view, projection->simRevisions_.simLabel_, *label);
                break;
            }
            case SimAccountMetadataField::ImsPreference:
                result = simAccounts_.ConfirmImsPreferenceWrite(original.simSubscription_, view,
                    projection->simRevisions_.simImsPreference_);
                break;
        }
        if (result != SimAccountAcceptance::Accepted) { return false; }
        simAccounts_.ProtectReloadFields(original.simSubscription_, view, ReloadField(field), position);
        return true;
    };
    const bool currentAccepted = apply(SimAccountReadView::Current, original.simCurrent_);
    const bool historicalAccepted = apply(SimAccountReadView::Historical, original.simHistorical_);
    acceptance.simCurrentAccepted_ = original.simCurrent_ && currentAccepted;
    acceptance.simHistoricalAccepted_ = original.simHistorical_ && historicalAccepted;
    if (!currentAccepted || !historicalAccepted) {
        acceptance.simAcceptance_ = SimAccountMetadataResult::Conflict;
    }
    return acceptance;
}

/** @brief Maps Account metadata identity to the corresponding reload protection bit. */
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

/** @brief Counts requests that retain unresolved metadata evidence. */
size_t SimTopologyService::PendingMetadataCount() const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    return simPendingMetadata_.size();
}

/** @brief Copies pending evidence values while holding the Account commit lock. */
std::vector<SimAccountMetadataEvidence> SimTopologyService::ReadPendingMetadata() const
{
    std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
    std::vector<SimAccountMetadataEvidence> receipts;
    receipts.reserve(simPendingMetadata_.size());
    for (const auto &entry : simPendingMetadata_) { receipts.push_back(entry.second.simEvidence_); }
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
    if (!matches()) { return false; }
    guard.unlock();
    const auto evidence = simStorePort_.ReadMetadataEvidence(operation);
    guard.lock();
    if (!matches() || !evidence || !(evidence->simOperation_ == operation) ||
        !evidence->simOutcome_.Settled()) { return false; }
    const auto previous = simPendingMetadata_.at(operation.simOriginal_.simRequest_).simEvidence_.simOutcome_.simEffect_;
    if (previous != SimEffectKnowledge::Unknown && previous != evidence->simOutcome_.simEffect_) { return false; }
    if (!simMetadataOperations_.AcceptLateEvidence(operation.simOriginal_, evidence->simOutcome_.simEffect_)) { return false; }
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
