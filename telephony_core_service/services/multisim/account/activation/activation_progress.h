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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ACTIVATION_ACTIVATION_PROGRESS_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ACTIVATION_ACTIVATION_PROGRESS_H

#include <map>
#include <mutex>
#include "account/topology_requests.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Captures the owner, source session, and Account admission for activation progress. */
struct SimActivationTransition {
    SimStepRef simOwner_;
    SimSlotId simSlot_;
    SimSessionRef simSentSession_;
    std::optional<SimSubscriptionId> simSubscription_;
    bool simLegacyProgress_;
    uint64_t simAdmission_ {0}; // Issued by Prepare before the device call; a device reply never supplies it.
};
/**
 * @brief Owns legacy activation-progress facts for Account.
 *
 * A false progress flag does not prove device resources are idle. Updates must
 * match the original epoch, request, step, slot, application, and session.
 */
class SimActivationProgress final {
public:
    /**
     * @brief Creates an empty record for one module instance.
     * @param[in] epoch Instance that accepted transitions must belong to.
     */
    explicit SimActivationProgress(SimRuntimeEpoch epoch) : simRuntimeEpoch_(epoch) {}
    /**
     * @brief Qualifies and reserves an activation transition for later start.
     * @param[in] transition Owner, slot, and source-session facts.
     * @return The qualified transition with a new admission, or nullopt.
     */
    std::optional<SimActivationTransition> Prepare(const SimActivationTransition &transition);
    /**
     * @brief Sets the progress flag for a prepared activation.
     * @param[in] transition Value returned by Prepare.
     * @return False when a newer activation was prepared for the slot, or another one is still in progress.
     */
    bool Begin(const SimActivationTransition &transition);
    /**
     * @brief Accepts a progress change from the exact owner/session.
     * @param[in] owner Original request step that owns progress.
     * @param[in] session Original Card source session.
     * @param[in] inProgress New compatibility progress fact.
     * @return False for stale ownership, session mismatch, or resurrection.
     */
    bool Accept(const SimStepRef &owner, const SimSessionRef &session, bool inProgress);
    /** @brief Returns the progress flag of a slot; false when it has no activation. */
    bool ReadLegacy(SimSlotId slot) const;
private:
    SimActivationProgress(const SimActivationProgress &) = delete;
    SimActivationProgress &operator=(const SimActivationProgress &) = delete;
    SimActivationProgress(SimActivationProgress &&) = delete;
    SimActivationProgress &operator=(SimActivationProgress &&) = delete;
    // Progress is read outside the topology commit lock, including during a device wait.
    mutable std::mutex simProgressMutex_;
    /** @brief Runtime epoch required for every accepted transition. */
    SimRuntimeEpoch simRuntimeEpoch_;
    /** @brief Current transition facts indexed by slot. */
    std::map<SimSlotId, SimActivationTransition> simTransitions_;
    /** @brief Prepared transitions awaiting original-owner Begin. */
    std::map<SimSlotId, SimActivationTransition> simPrepared_;
    /** @brief Most recent started admission token for each slot. */
    std::map<SimSlotId, uint64_t> simLastStarted_;
    /** @brief Monotonic local admission clock. */
    uint64_t simNextAdmissionToken_ {0};
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ACTIVATION_ACTIVATION_PROGRESS_H
