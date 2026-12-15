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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_PRIMARY_TOPOLOGY_PORT_H
#define OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_PRIMARY_TOPOLOGY_PORT_H

#include <functional>
#include <optional>
#include <string>
#include "infrastructure/request/request_ref.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Narrow account/topology snapshot needed to assign a Primary slot.
 *
 * The binding identifies the original account relation; the ICCID is raw input
 * for the Store adapter, and active states whether the relation may be used.
 */
struct SimPrimaryTargetFacts {
    SimBindingRef simBinding_;
    std::string simIccid_;
    bool simActive_;
    /** @return True when both snapshots show the same account relation; the active state may have changed. */
    bool SameAccount(const SimPrimaryTargetFacts &other) const
    { return simBinding_ == other.simBinding_ && simIccid_ == other.simIccid_; }
};
/**
 * @brief Supplies account-qualified topology facts and ordered target checks.
 *
 * Implementations own account binding truth. The assignment owner borrows this
 * port and must not infer topology or synchronously wait on the account owner.
 */
class SimPrimaryTopologyPort {
public:
    virtual ~SimPrimaryTopologyPort() = default;
    /**
     * @brief Reads current facts for a slot on the compatibility topology path.
     * @param[in] slot Logical slot to resolve.
     * @return Current binding, raw ICCID, and active state, or no value when the
     *         slot cannot currently supply a usable target.
     */
    virtual std::optional<SimPrimaryTargetFacts> ReadPrimaryTarget(SimSlotId slot) const = 0;
    /**
     * @brief Runs a local effect while the original target remains current.
     *
     * The host-backed capability orders effect admission against account-source
     * revocation; the callback must not retain references beyond this call.
     * The first unnamed input supplies the original target snapshot, and the
     * second unnamed input supplies the local effect to run while it is current.
     *
     * @return True when the current-target check admitted and ran the action.
     */
    virtual bool WithCurrentPrimaryTarget(const SimPrimaryTargetFacts &, const std::function<void()> &) const
    { return false; }
    /**
     * @brief Orders a slot-based Data effect against changes to the original account relation.
     * @param[in] target Original slot, binding and ICCID, which may belong to an inactive account.
     * @param[in] accept Short local effect, invoked synchronously only while the relation matches.
     * @return Whether the original relation still authorized the local effect.
     */
    virtual bool WithCurrentDefaultDataTarget(const SimPrimaryTargetFacts &target,
        const std::function<void()> &accept) const
    { return WithCurrentPrimaryTarget(target, accept); }
    /**
     * @brief Starts the account-owned route-mapping request for a target.
     *
     * @param[in] parent Original assignment step that will receive the result.
     * @param[in] target Slot target requiring vendor/account route mapping.
     * @return Identity of the child request, or no value when mapping cannot be admitted.
     */
    virtual std::optional<SimRequestId> BeginRouteMapping(const SimStepRef &parent, SimSlotTarget target) = 0;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_PRIMARY_TOPOLOGY_PORT_H
