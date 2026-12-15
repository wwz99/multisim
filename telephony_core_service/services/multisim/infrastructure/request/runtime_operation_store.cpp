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
#include "infrastructure/request/runtime_operation_store.h"

namespace OHOS::Telephony::MultiSim {
const SimRuntimeOperationStore::SimOperationRecord *SimRuntimeOperationStore::FindRecord(SimRequestId request) const
{
    const auto found = IssuedHere(request) ? simRecordsByRequest_.find(request.simValue_) : simRecordsByRequest_.end();
    return found == simRecordsByRequest_.end() ? nullptr : &found->second;
}

SimRuntimeOperationStore::SimOperationRecord *SimRuntimeOperationStore::FindRecord(SimRequestId request)
{
    const auto found = IssuedHere(request) ? simRecordsByRequest_.find(request.simValue_) : simRecordsByRequest_.end();
    return found == simRecordsByRequest_.end() ? nullptr : &found->second;
}

SimRuntimeOperationStore::SimOperationRecord *SimRuntimeOperationStore::FindRecordAtStep(const SimStepRef &step)
{
    auto *record = FindRecord(step.simRequest_);
    return record && record->simOperation_.simContext_.simStep_ == step ? record : nullptr;
}

SimRequestId SimRuntimeOperationStore::Begin(SimResolvedTarget origin, SimCompletionPlan completion,
    std::optional<SimStepRef> parent)
{
    const SimRequestId request {simNextRuntimeOperationId_++, simRuntimeEpoch_, simRuntimeOwner_};
    const SimStepRef firstStep {request, 0, 0};
    SimRequestContext context {firstStep, parent, std::move(origin), std::nullopt, std::move(completion)};
    simRecordsByRequest_.emplace(request.simValue_, SimOperationRecord {
        {std::move(context), SimEffectKnowledge::NotSent, SimWaitState::Waiting, SimTerminalState::Open}});
    return request;
}

std::optional<SimRuntimeOperation> SimRuntimeOperationStore::Read(SimRequestId request) const
{
    const auto *record = FindRecord(request);
    return record ? std::make_optional(record->simOperation_) : std::nullopt;
}

bool SimRuntimeOperationStore::AdvanceStep(SimStepRef expected, uint32_t nextStep, uint32_t attempt,
    std::optional<SimSessionRef> sentSession)
{
    return AdvanceStepAtTerminal(expected, nextStep, attempt, std::move(sentSession), SimTerminalState::Open);
}

bool SimRuntimeOperationStore::AdvanceReconciliationStep(SimStepRef expected, uint32_t nextStep)
{
    return AdvanceStepAtTerminal(expected, nextStep, expected.simAttempt_, std::nullopt,
        SimTerminalState::NeedsReconciliation);
}

bool SimRuntimeOperationStore::AdvanceStepAtTerminal(SimStepRef expected, uint32_t nextStep, uint32_t attempt,
    std::optional<SimSessionRef> sentSession, SimTerminalState terminal)
{
    auto *record = FindRecordAtStep(expected);
    if (!record || nextStep <= expected.simStep_ || record->simOperation_.simTerminal_ != terminal) {
        return false;
    }
    auto &context = record->simOperation_.simContext_;
    context.simStep_ = SimStepRef {expected.simRequest_, nextStep, attempt};
    context.simDeviceStepRegistered_ = sentSession.has_value();
    context.simSentSession_ = std::move(sentSession);
    record->simOperation_.simDeviceEffect_ = SimEffectKnowledge::NotSent;
    record->simStepResultConsumed_ = false;
    return true;
}

bool SimRuntimeOperationStore::RegisterDeviceStep(SimStepRef expected, std::optional<SimSessionRef> sentSession)
{
    auto *record = FindRecordAtStep(expected);
    if (!record || record->simOperation_.simTerminal_ != SimTerminalState::Open ||
        record->simOperation_.simContext_.simDeviceStepRegistered_) {
        return false;
    }
    record->simOperation_.simContext_.simSentSession_ = std::move(sentSession);
    record->simOperation_.simContext_.simDeviceStepRegistered_ = true;
    return true;
}

SimRuntimeOperationStore::ResultAdmission SimRuntimeOperationStore::AcceptResult(
    SimStepRef step, SimEffectKnowledge evidence)
{
    auto *record = FindRecord(step.simRequest_);
    if (!record) {
        return ResultAdmission::UnknownRequest;
    }
    if (record->simOperation_.simTerminal_ != SimTerminalState::Open) {
        return ResultAdmission::AlreadyTerminal;
    }
    if (!(record->simOperation_.simContext_.simStep_ == step)) {
        return ResultAdmission::WrongStep;
    }
    if (record->simStepResultConsumed_) {
        return ResultAdmission::Duplicate;
    }
    record->simStepResultConsumed_ = true;
    record->simOperation_.simDeviceEffect_ = evidence;
    return ResultAdmission::Accepted;
}

bool SimRuntimeOperationStore::AcceptLateEvidence(SimStepRef step, SimEffectKnowledge evidence)
{
    auto *record = FindRecordAtStep(step);
    // Unknown would add nothing that makes it safe to retire the request.
    if (!record || evidence == SimEffectKnowledge::Unknown || record->simLateEffect_ ||
        record->simOperation_.simTerminal_ != SimTerminalState::NeedsReconciliation) {
        return false;
    }
    record->simLateEffect_ = evidence;
    return true;
}

std::optional<SimEffectKnowledge> SimRuntimeOperationStore::ReadLateEvidence(SimRequestId request) const
{
    const auto *record = FindRecord(request);
    return record ? record->simLateEffect_ : std::nullopt;
}

bool SimRuntimeOperationStore::TryMarkTerminal(SimRequestId request, SimTerminalState terminal)
{
    auto *record = FindRecord(request);
    if (!record) {
        return false;
    }
    auto &current = record->simOperation_.simTerminal_;
    if (current == SimTerminalState::Open) {
        current = terminal;
    }
    // The first terminal state stays. Asking for the state that already holds succeeds, a different one fails.
    return current == terminal;
}

bool SimRuntimeOperationStore::ClaimCompletion(SimRequestId request)
{
    auto *record = FindRecord(request);
    return record && record->simOperation_.simTerminal_ != SimTerminalState::Open &&
        !std::exchange(record->simCompletionClaimed_, true);
}

bool SimRuntimeOperationStore::ClaimEarlyCompletion(SimRequestId request)
{
    auto *record = FindRecord(request);
    return record && record->simOperation_.simTerminal_ == SimTerminalState::Open &&
        !std::exchange(record->simCompletionClaimed_, true);
}

void SimRuntimeOperationStore::EndWait(SimRequestId request, SimWaitState reason)
{
    if (auto *record = FindRecord(request)) {
        record->simOperation_.simWait_ = reason;
    }
}

void SimRuntimeOperationStore::RetireAfterEvidenceRetention(SimRequestId request, bool verifiedTransportEnd)
{
    const auto *record = FindRecord(request);
    if (!record || record->simOperation_.simTerminal_ == SimTerminalState::Open) {
        return;
    }
    // An unknown effect keeps the record: late evidence can only be matched while the identity still exists.
    const bool effectKnown = record->simOperation_.simDeviceEffect_ != SimEffectKnowledge::Unknown ||
        record->simLateEffect_;
    if (verifiedTransportEnd || effectKnown) {
        simRecordsByRequest_.erase(request.simValue_);
    }
}
} // namespace OHOS::Telephony::MultiSim
