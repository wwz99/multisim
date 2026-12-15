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

/** @file Implements ordinary Card-number execution, completion, and late evidence settlement. */

#include "account/number/set_show_number_use_case.h"

namespace OHOS::Telephony::MultiSim {
SimSetShowNumberUseCase::SimSetShowNumberUseCase(SimTopologyService &topology, SimShowNumberRuntimePort &runtime,
    SimShowNumberCompletionPort &completion, SimRuntimeEpoch epoch)
    : simTopologyService_(topology),
      simRuntimePort_(runtime),
      simCompletionPort_(completion),
      simRuntimeOperationStore_(epoch, SimRequestOwner::ShowNumber)
{}

/**
 * @brief Resolves and submits a Card-number write at the legacy execution point.
 *
 * Session, Card cache, binding, and Account target are read before registering
 * the original step. The pending payload is moved out of the request map only
 * after a matching ordinary Card result is accepted.
 */
void SimSetShowNumberUseCase::StartAtExecutionPoint(const SimSetShowNumberCommand &command,
    const SimNumberLegacyErrors &errors)
{
    const auto session = simTopologyService_.ReadNumberSession(command.simOrigin_.simSlot_);
    if (!session) {
        simCompletionPort_.CompleteShowNumber(
            {command.simCompletion_, errors.simNoCard_, SimEffectKnowledge::NotSent, {}});
        return;
    }
    const auto card = simRuntimePort_.ReadMsisdnCache(*session);
    const auto target = simTopologyService_.PrepareNumberTarget(command.simOrigin_, *session);
    if (!card || !target) {
        simCompletionPort_.CompleteShowNumber({command.simCompletion_,
            card ? errors.simNoCard_ : errors.simUnavailable_, SimEffectKnowledge::NotSent, {}});
        return;
    }
    SimStepRef step;
    {
        std::lock_guard<std::mutex> guard(simStateMutex_);
        const auto request = simRuntimeOperationStore_.Begin(command.simOrigin_, command.simCompletion_);
        step = {request, 1, 0};
        simRuntimeOperationStore_.AdvanceStep({request, 0, 0}, step.simStep_, step.simAttempt_, *session);
        simPending_.emplace(request.simValue_, PendingNumber {*target, command.simNumber_, errors});
    }
    simRuntimePort_.WriteMsisdn({step, *session, card->simAlphaTag_, command.simNumber_});
}

/**
 * @brief Accepts a normal Card result and conditionally performs Account persistence.
 *
 * An unknown effect is never converted into success or a safe retry. The caller is completed once. The request is then
 * forgotten, unless its effect is still unknown.
 */
void SimSetShowNumberUseCase::AcceptMsisdnResult(const SimMsisdnWriteResult &result)
{
    std::optional<PendingNumber> pending;
    std::optional<SimCompletionPlan> completion;
    {
        std::lock_guard<std::mutex> guard(simStateMutex_);
        const auto entry = simPending_.find(result.simStep_.simRequest_.simValue_);
        const auto operation = simRuntimeOperationStore_.Read(result.simStep_.simRequest_);
        if (entry == simPending_.end() || !operation ||
            !(entry->second.simTarget_.simSession_ == result.simSentSession_) ||
            simRuntimeOperationStore_.AcceptResult(result.simStep_, result.simEffect_) !=
                SimRuntimeOperationStore::ResultAdmission::Accepted) {
            return;
        }
        pending = std::move(entry->second);
        simPending_.erase(entry);
        completion = operation->simContext_.simCompletion_;
    }
    int32_t legacyResult = pending->simErrors_.simFailed_;
    std::optional<SimNumberAcceptance> account;
    if (result.simLegacyWaitSucceeded_ && result.simEffect_ == SimEffectKnowledge::ConfirmedApplied) {
        account = simTopologyService_.AcceptNumberAfterCardWrite(pending->simTarget_, pending->simNumber_,
            result.simStep_);
        switch (account->simAcceptance_) {
            case SimAccountMetadataResult::Success: legacyResult = 0; break;
            case SimAccountMetadataResult::DatabaseWriteFailed:
                legacyResult = pending->simErrors_.simDatabaseWriteFailed_;
                break;
            case SimAccountMetadataResult::HistoricalMissing:
                legacyResult = pending->simErrors_.simHistoricalMissing_;
                break;
            default: break;
        }
    }
    {
        std::lock_guard<std::mutex> guard(simStateMutex_);
        simRuntimeOperationStore_.MarkTerminal(result.simStep_.simRequest_,
            result.simEffect_ == SimEffectKnowledge::Unknown ?
                SimTerminalState::NeedsReconciliation :
                (legacyResult == 0 ? SimTerminalState::Succeeded : SimTerminalState::Failed));
        if (!simRuntimeOperationStore_.ClaimCompletion(result.simStep_.simRequest_)) {
            return;
        }
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(result.simStep_.simRequest_);
    }
    simCompletionPort_.CompleteShowNumber({*completion, legacyResult, result.simEffect_, account});
}

void SimSetShowNumberUseCase::AcceptLateEvidence(const SimMsisdnWriteResult &result)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    const auto operation = simRuntimeOperationStore_.Read(result.simStep_.simRequest_);
    if (operation && operation->simContext_.simSentSession_ == result.simSentSession_ &&
        simRuntimeOperationStore_.AcceptLateEvidence(result.simStep_, result.simEffect_)) {
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(result.simStep_.simRequest_);
    }
}
} // namespace OHOS::Telephony::MultiSim
