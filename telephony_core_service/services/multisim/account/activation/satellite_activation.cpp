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
/** @file Account-owned satellite updates share request isolation with ordinary activation and send no RIL command. */

#include "account/activation/activate_sim_use_case.h"

namespace OHOS::Telephony::MultiSim {
SimRequestId SimActivateUseCase::StartSatelliteActivation(const SimActivateCommand &command)
{
    return Start(command, Route::SATELLITE);
}

/**
 * @brief Delivers one local result and retains only unresolved storage responsibility.
 * @param[in,out] pending Original satellite request, exclusively owned by this start frame.
 */
void SimActivateUseCase::RunSatellite(Pending &pending)
{
    const auto request = pending.simDevice_.simStep_.simRequest_;
    const auto code = ApplySatellite(pending);
    // Every terminal error ends the original visible flag, including failure after a partial projection.
    ClearProgress(pending);
    Complete(request, code, &pending);

    // Release the reservation only after synchronous callbacks return. An unfinished write blocks
    // retries until ConfirmStoreEnd matches both the original step and the subscription.
    std::lock_guard<std::mutex> guard(simRequestsMutex_);
    if (pending.simStorePending_) {
        auto &operation = simOperations_.find(request)->second;
        operation.simPending_ = pending;
        operation.simCompleted_ = true;
        operation.simProcessing_ = false;
    } else {
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
        simOperations_.erase(request);
    }
}

/**
 * @brief Applies the satellite Controller sequence while preserving each successful prefix.
 * @param[in,out] pending Captured binding, session and account revisions for this update.
 * @return Legacy storage or projection error, refusal on replacement, or zero after successful hooks.
 */
int32_t SimActivateUseCase::ApplySatellite(Pending &pending)
{
    const auto slot = pending.simTarget_.simBinding_.simSlot_;
    const auto refused = simEnvironment_.simErrors_.simRefused_;
    if (!pending.simForce_) {
        // The Provider sees the old caches and busy flag. Project revalidates the session after I/O.
        const auto stored = PersistActive(pending);
        if (stored != 0) {
            return stored;
        }
        const auto projected = Project(pending);
        if (projected != 0) {
            return projected;
        }
    }
    if (!Current(pending)) {
        return refused;
    }
    // Force ends after this hook. Neither satellite path emits the ordinary completion hook.
    simHooks_.ApplyLegacySubStateHook(slot, pending.simDevice_.simEnable_);
    ClearProgress(pending);
    if (!pending.simForce_ && Current(pending)) {
        simAssignmentService_.RecheckPrimaryAfterAccountChange({slot, true});
    }
    return Current(pending) ? 0 : refused;
}
} // namespace OHOS::Telephony::MultiSim
