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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACTIVATION_ASSIGNMENT_PORT_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACTIVATION_ASSIGNMENT_PORT_H

#include "role_assignment/assignment_requests.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Narrow Role Assignment contract required by SIM activation.
 *
 * The port registers complete activation conflicts and preserves original leases
 * until a confirmed end or reconciliation transfer. It never exposes the
 * AssignmentService aggregate to Account.
 *
 * @note The legacy wait only delays the caller. It is not an admission: reading an "in progress" flag neither reserves
 *       the roles nor proves, once false, that a lease may be released.
 */
class SimActivationAssignmentPort {
public:
    /** @brief Destroys the borrowed polymorphic port. */
    virtual ~SimActivationAssignmentPort() = default;
    /**
     * @brief Waits, as Legacy does, for a running Primary switch before an activation starts. Not implemented yet.
     * @param[in] slot Slot to activate.
     * @return Whether a switch is still running and whether the wait expired.
     */
    virtual SimLegacyActivationWaitResult WaitForLegacyPrimaryBeforeActivation(SimSlotId slot) = 0;
    /**
     * @brief Atomically admits a complete activation conflict before device submission.
     * @param[in] request Original owner, target, and conflict write set.
     * @return The owned lease, or nullopt when admission is rejected.
     */
    virtual std::optional<SimActivationConflictLease> AdmitActivationBeforeDevice(
        const SimActivationConflictRequest &request) = 0;
    /**
     * @brief Releases a lease after its activation has ended.
     * @param[in] lease Lease returned by AdmitActivationBeforeDevice.
     * @param[in] evidence Proof that the original device step ended.
     * @return True when the lease was held and is now released.
     */
    virtual bool ReleaseActivationConflict(const SimActivationConflictLease &lease,
        const SimActivationConflictEndEvidence &evidence) = 0;
    /**
     * @brief Keeps a lease for reconciliation when the device effect is unknown.
     * @param[in] lease Lease returned by AdmitActivationBeforeDevice.
     * @param[in] effect Best knowledge of the device effect.
     * @return True when the lease was held and is now kept for reconciliation.
     */
    virtual bool TransferActivationConflictToReconciliation(const SimActivationConflictLease &lease,
        SimEffectKnowledge effect) = 0;
    /** @brief Records the @p userSet preference fact from the legacy public entry. */
    virtual void AcceptEntryPrimaryPreference(bool userSet) = 0;
    /** @brief Rechecks primary ownership from accepted Account change @p cause. */
    virtual void RecheckPrimaryAfterAccountChange(const SimPrimaryRecheck &cause) = 0;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACTIVATION_ASSIGNMENT_PORT_H
