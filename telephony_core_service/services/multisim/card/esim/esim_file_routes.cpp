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

#include "card/esim/esim_file_routes.h"
#include <utility>

namespace OHOS::Telephony::MultiSim {
SimEsimFileRoutes::SimEsimFileRoutes(bool isFeatureEnabled, std::set<SimSlotId> eligibleSlots)
    : simFeatureEnabled_(isFeatureEnabled), simEligibleSlots_(std::move(eligibleSlots))
{}

SimEsimFileRoutes SimEsimFileRoutes::Discover(const SimSlotCatalog &catalog, bool isFeatureEnabled,
    const std::function<int32_t(SimSlotId)> &querySupport)
{
    std::set<SimSlotId> eligibleSlots;
    if (isFeatureEnabled && querySupport) {
        for (const auto &endpoint : catalog.Slots()) {
            // Preserve the service probe even for reserved slots. Other endpoints cannot veto this reply.
            const auto reply = querySupport(endpoint.simSlot_);
            if (reply == 0 && endpoint.simKind_ == SimEndpointKind::EuiccCapable) {
                eligibleSlots.insert(endpoint.simSlot_);
            }
        }
    }
    return SimEsimFileRoutes(isFeatureEnabled, std::move(eligibleSlots));
}

SimEuiccProfile SimEsimFileRoutes::CreateProfile(const SimSessionRef &session, const SimEsimMepSettings &mep,
    SimEuiccChannelPort &ordinary, SimEuiccChannelPort &low) const
{
    SimEuiccAccess access;
    access.simFeatureEnabled_ = simFeatureEnabled_;
    access.simSlotSupported_ = simEligibleSlots_.count(session.simApplication_.simSlot_) != 0;
    access.simSupportsMep_ = mep.simSupportsMep_.value_or(false);
    access.simMepParameterAbsent_ = !mep.simSupportsMep_.has_value();
    access.simMepRefresh_ = mep.simRefresh_;
    // Direct construction keeps the non-movable channel owner at its final address.
    return SimEuiccProfile(session, access, ordinary, low);
}
} // namespace OHOS::Telephony::MultiSim
