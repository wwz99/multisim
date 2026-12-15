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

#include "account/activation/activation_progress.h"

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief Compares the complete session generation dimensions relevant to activation. */
bool SameActivationSession(const SimSessionRef &left, const SimSessionRef &right)
{
    return left.simEpoch_ == right.simEpoch_ && left.simApplication_.simSlot_ == right.simApplication_.simSlot_ &&
        left.simApplication_.simApplicationKey_ == right.simApplication_.simApplicationKey_ &&
        left.simSessionGeneration_ == right.simSessionGeneration_;
}
} // namespace

std::optional<SimActivationTransition> SimActivationProgress::Prepare(const SimActivationTransition &transition)
{
    const auto owner = transition.simOwner_.simRequest_.simOwner_;
    if (transition.simOwner_.simRequest_.simValue_ == 0 ||
        (owner != SimRequestOwner::Activation && owner != SimRequestOwner::LegacyBridge) ||
        transition.simOwner_.simRequest_.simEpoch_ != simRuntimeEpoch_ ||
        transition.simSentSession_.simEpoch_ != simRuntimeEpoch_ ||
        !(transition.simSlot_ == transition.simSentSession_.simApplication_.simSlot_) ||
        !transition.simLegacyProgress_) {
        return std::nullopt;
    }
    auto qualified = transition;
    qualified.simAdmission_ = ++simNextAdmissionToken_;
    simPrepared_.insert_or_assign(qualified.simSlot_, qualified);
    return qualified;
}

bool SimActivationProgress::Begin(const SimActivationTransition &transition)
{
    const auto prepared = simPrepared_.find(transition.simSlot_);
    if (prepared == simPrepared_.end() || transition.simAdmission_ <= simLastStarted_[transition.simSlot_] ||
        transition.simAdmission_ != prepared->second.simAdmission_ ||
        !(prepared->second.simOwner_ == transition.simOwner_) ||
        !SameActivationSession(prepared->second.simSentSession_, transition.simSentSession_) ||
        !transition.simLegacyProgress_) {
        return false;
    }
    auto current = simTransitions_.find(transition.simSlot_);
    if (current != simTransitions_.end() && (current->second.simLegacyProgress_ ||
        current->second.simOwner_ == transition.simOwner_)) {
        return false;
    }
    simLastStarted_[transition.simSlot_] = transition.simAdmission_;
    simTransitions_.insert_or_assign(transition.simSlot_, transition);
    return true;
}

bool SimActivationProgress::Accept(const SimStepRef &owner, const SimSessionRef &session, bool inProgress)
{
    if (owner.simRequest_.simEpoch_ != simRuntimeEpoch_ || session.simEpoch_ != simRuntimeEpoch_) {
        return false;
    }
    auto current = simTransitions_.find(session.simApplication_.simSlot_);
    if (current == simTransitions_.end() || !(current->second.simOwner_ == owner) ||
        !SameActivationSession(current->second.simSentSession_, session)) {
        return false;
    }
    // Only Begin starts progress. A late step must not switch it on again after it was cleared.
    if (inProgress && !current->second.simLegacyProgress_) {
        return false;
    }
    current->second.simLegacyProgress_ = inProgress;
    return true;
}

bool SimActivationProgress::ReadLegacy(SimSlotId slot) const
{
    auto current = simTransitions_.find(slot);
    return current != simTransitions_.end() && current->second.simLegacyProgress_;
}
} // namespace OHOS::Telephony::MultiSim
