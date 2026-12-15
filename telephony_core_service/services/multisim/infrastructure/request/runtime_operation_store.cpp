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
/**
 * @brief Marks an operation terminal without allowing a contradictory terminal transition.
 * @return True for a successful open-to-terminal transition or an idempotent identical state.
 */
bool SimRuntimeOperationStore::TryMarkTerminal(SimRequestId request, SimTerminalState terminal)
{
    if (request.simEpoch_ != simRuntimeEpoch_ || request.simOwner_ != simRuntimeOwner_) {
        return false;
    }
    const auto found = simRuntimeOperationStore_.find(request.simValue_);
    if (found == simRuntimeOperationStore_.end()) {
        return false;
    }
    const auto current = found->second.simTerminal_;
    if (terminal == SimTerminalState::Open) {
        return current == SimTerminalState::Open;
    }
    if (current != SimTerminalState::Open) {
        return current == terminal;
    }
    found->second.simTerminal_ = terminal;
    return true;
}

/**
 * @brief Admits primary step evidence exactly once in the original epoch/Owner namespace.
 * @return `Accepted`, or a precise stale/foreign/terminal/step/duplicate rejection.
 */
SimRuntimeOperationStore::ResultAdmission SimRuntimeOperationStore::AcceptResult(
    SimStepRef step, SimEffectKnowledge evidence)
{
    if (step.simRequest_.simEpoch_ != simRuntimeEpoch_ || step.simRequest_.simOwner_ != simRuntimeOwner_) {
        return ResultAdmission::UnknownRequest;
    }
    const auto found = simRuntimeOperationStore_.find(step.simRequest_.simValue_);
    if (found == simRuntimeOperationStore_.end()) {
        return ResultAdmission::UnknownRequest;
    }
    if (found->second.simTerminal_ != SimTerminalState::Open) {
        return ResultAdmission::AlreadyTerminal;
    }
    if (!(found->second.simContext_.simStep_ == step)) {
        return ResultAdmission::WrongStep;
    }
    if (simStepConsumed_[step.simRequest_.simValue_]) {
        return ResultAdmission::Duplicate;
    }
    simStepConsumed_[step.simRequest_.simValue_] = true;
    found->second.simDeviceEffect_ = evidence;
    return ResultAdmission::Accepted;
}

/**
 * @brief Retains one conclusive late effect for the original step awaiting reconciliation.
 * @note `Unknown` is rejected because it adds no evidence that would make retirement safe.
 */
bool SimRuntimeOperationStore::AcceptLateEvidence(SimStepRef step, SimEffectKnowledge evidence)
{
    if (step.simRequest_.simEpoch_ != simRuntimeEpoch_ || step.simRequest_.simOwner_ != simRuntimeOwner_) {
        return false;
    }
    const auto found = simRuntimeOperationStore_.find(step.simRequest_.simValue_);
    if (evidence == SimEffectKnowledge::Unknown || found == simRuntimeOperationStore_.end() ||
        !(found->second.simContext_.simStep_ == step) ||
        found->second.simTerminal_ != SimTerminalState::NeedsReconciliation) {
        return false;
    }
    const auto late = simLateEffects_.find(step.simRequest_.simValue_);
    if (late != simLateEffects_.end()) {
        return false;
    }
    simLateEffects_[step.simRequest_.simValue_] = evidence;
    return true;
}

std::optional<SimEffectKnowledge> SimRuntimeOperationStore::ReadLateEvidence(SimRequestId request) const
{
    if (request.simEpoch_ != simRuntimeEpoch_ || request.simOwner_ != simRuntimeOwner_) {
        return std::nullopt;
    }
    const auto found = simLateEffects_.find(request.simValue_);
    return found == simLateEffects_.end() ? std::nullopt : std::make_optional(found->second);
}

bool SimRuntimeOperationStore::ClaimCompletion(SimRequestId request)
{
    if (request.simEpoch_ != simRuntimeEpoch_ || request.simOwner_ != simRuntimeOwner_) {
        return false;
    }
    const auto found = simRuntimeOperationStore_.find(request.simValue_);
    if (found == simRuntimeOperationStore_.end() || found->second.simTerminal_ == SimTerminalState::Open ||
        simCompletionClaimed_[request.simValue_]) {
        return false;
    }
    simCompletionClaimed_[request.simValue_] = true;
    return true;
}

bool SimRuntimeOperationStore::ClaimEarlyCompletion(SimRequestId request)
{
    if (request.simEpoch_ != simRuntimeEpoch_ || request.simOwner_ != simRuntimeOwner_) {
        return false;
    }
    const auto found = simRuntimeOperationStore_.find(request.simValue_);
    if (found == simRuntimeOperationStore_.end() || found->second.simTerminal_ != SimTerminalState::Open ||
        simCompletionClaimed_[request.simValue_]) {
        return false;
    }
    simCompletionClaimed_[request.simValue_] = true;
    return true;
}
} // namespace OHOS::Telephony::MultiSim
