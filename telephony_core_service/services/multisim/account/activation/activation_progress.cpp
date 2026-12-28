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

#include <limits>

namespace OHOS::Telephony::MultiSim {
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
    // Serialize admission allocation and publication. The lock ends before any caller can start the device.
    std::lock_guard<std::mutex> guard(simProgressMutex_);
    if (simNextAdmissionToken_ == std::numeric_limits<uint64_t>::max()) {
        return std::nullopt;
    }
    auto qualified = transition;
    qualified.simAdmission_ = ++simNextAdmissionToken_;
    simPrepared_.insert_or_assign(qualified.simSlot_, qualified);
    return qualified;
}

bool SimActivationProgress::Begin(const SimActivationTransition &transition)
{
    // Check and consume the exact prepared transition under one lock, released on return.
    std::lock_guard<std::mutex> guard(simProgressMutex_);
    const auto prepared = simPrepared_.find(transition.simSlot_);
    if (prepared == simPrepared_.end() || transition.simAdmission_ <= simLastStarted_[transition.simSlot_] ||
        transition.simAdmission_ != prepared->second.simAdmission_ ||
        !(prepared->second.simOwner_ == transition.simOwner_) ||
        !(prepared->second.simSentSession_ == transition.simSentSession_) ||
        !(prepared->second.simSubscription_ == transition.simSubscription_) ||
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
    // Match ownership and clear the flag atomically with respect to Begin and readers.
    std::lock_guard<std::mutex> guard(simProgressMutex_);
    auto current = simTransitions_.find(session.simApplication_.simSlot_);
    if (current == simTransitions_.end() || !(current->second.simOwner_ == owner) ||
        !(current->second.simSentSession_ == session)) {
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
    // Copy the compatibility flag before releasing the progress lock.
    std::lock_guard<std::mutex> guard(simProgressMutex_);
    auto current = simTransitions_.find(slot);
    return current != simTransitions_.end() && current->second.simLegacyProgress_;
}
} // namespace OHOS::Telephony::MultiSim
