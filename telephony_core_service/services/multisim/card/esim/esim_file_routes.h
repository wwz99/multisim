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

#ifndef OHOS_TELEPHONY_MULTISIM_CARD_ESIM_FILE_ROUTES_H
#define OHOS_TELEPHONY_MULTISIM_CARD_ESIM_FILE_ROUTES_H

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include "card/esim/profile/euicc_profile.h"
#include "infrastructure/assembly/slot_catalog.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Product MEP inputs for one card. Absence has a distinct switch-body default. */
struct SimEsimMepSettings {
    std::optional<bool> simSupportsMep_;
    bool simRefresh_ = false;
};

/** @brief Card's immutable file eligibility for one host initialization.
 * @note Manager notifications keep their own routes. Only the external service schedules tasks and retries.
 */
class SimEsimFileRoutes final {
public:
    /** @brief Probes the service once per catalog endpoint before applying the endpoint capability.
     * @param[in] catalog Host slot identities, including virtual and distributed endpoints.
     * @param[in] isFeatureEnabled Whether the host includes the eSIM manager.
     * @param[in] querySupport Synchronous IsSupported adapter borrowed for discovery only. Zero means success.
     * @return File eligibility for both priorities. A missing adapter or failed reply grants no file access.
     */
    static SimEsimFileRoutes Discover(const SimSlotCatalog &catalog, bool isFeatureEnabled,
        const std::function<int32_t(SimSlotId)> &querySupport);

    /** @brief Binds both file paths to the same session and the eligibility of its exact slot.
     * @param[in] session Original card application and generation.
     * @param[in] mep Device settings independent of service support and port selection.
     * @param[in,out] ordinary Device route for ordinary commands, borrowed through file drain.
     * @param[in,out] low Device route for card notifications, borrowed through file drain.
     * @return The session owner, including the original manager error path for unavailable files.
     * @note The host retains the returned owner until Stop, device end and completion frames have drained.
     */
    SimEuiccProfile CreateProfile(const SimSessionRef &session, const SimEsimMepSettings &mep,
        SimEuiccChannelPort &ordinary, SimEuiccChannelPort &low) const;

private:
    SimEsimFileRoutes(bool isFeatureEnabled, std::set<SimSlotId> eligibleSlots);

    const bool simFeatureEnabled_;
    const std::set<SimSlotId> simEligibleSlots_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_CARD_ESIM_FILE_ROUTES_H
