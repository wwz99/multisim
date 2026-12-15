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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACCOUNT_ROLE_PLANNING_PORT_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACCOUNT_ROLE_PLANNING_PORT_H

#include <optional>
#include "role_assignment/assignment_requests.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Narrow Account-to-Role-Assignment contract for discovery and reload.
 *
 * Assembly supplies the implementation after assignment is created. Role
 * reservations and receipts remain owned by Role Assignment; Account never
 * writes role fields directly.
 *
 * A reservation stays held after the store call returns. If the row was written but the card observation became stale
 * meanwhile, the reservation is released only once the projection was accepted or the write was reconciled.
 *
 * @note Returning from a store call alone does not finish an outstanding role
 *       reservation or prove that Account projections were accepted.
 */
class SimAccountRolePlanningPort {
public:
    /** @brief Destroys the borrowed polymorphic port. */
    virtual ~SimAccountRolePlanningPort() = default;
    /**
     * @brief Returns the role projection revision for the selected reload view.
     * @param[in] historicalView True for Historical, false for Current.
     * @return Projection revision captured for reload acceptance.
     */
    virtual uint64_t ReadRoleProjectionRevision(bool historicalView) const = 0;
    /**
     * @brief Delivers role rows from the same completed account-store load.
     * @param[in] delivery Epoch, attempt, expected revision, image, and rows.
     */
    virtual void AcceptReloadedRoleProjectionSet(const SimRoleReloadDelivery &delivery) = 0;
    /**
     * @brief Reserves the initial roles for a newly discovered account.
     * @param[in] input Discovered slot, known subscription if any, and the legacy single-slot rule.
     * @return The reserved role fields to store with the row, or no value when the roles cannot be reserved now.
     */
    virtual std::optional<SimAccountRoleFragment> PrepareAccountRoleFragment(
        const SimAccountRolePlanningInput &input) = 0;
    /**
     * @brief Accepts a planned role fragment for the provider identity.
     * @param[in] planned Exact original reservation.
     * @param[in] assigned Provider-assigned subscription.
     * @return True when the original plan still owns the role write.
     */
    virtual bool AcceptDiscoveredRoleProjection(const SimAccountRoleFragment &planned, SimSubscriptionId assigned) = 0;
    /**
     * @brief Checks that the reservation made by PrepareAccountRoleFragment is still held.
     * @param[in] planned Reservation returned for the original discovery.
     * @return False once it was released or replaced; the row must then not be written.
     */
    virtual bool StillOwnsInitialRoleReservation(const SimAccountRoleFragment &planned) const = 0;
    /** @brief Settles an initial-role reservation from its original execution evidence. */
    virtual bool FinalizeInitialRoleReservation(const SimAccountRoleFragment &planned,
        const SimInitialRoleFinalizationEvidence &evidence) = 0;
    /** @brief Optionally acknowledges final @p planned/@p evidence; the default is a no-op. */
    virtual void ConfirmInitialRoleReceipt(const SimAccountRoleFragment &, const SimInitialRoleFinalizationEvidence &)
    {}
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACCOUNT_ROLE_PLANNING_PORT_H
