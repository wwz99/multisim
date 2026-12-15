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

#include "card/esim/local_card_requests.h"

namespace OHOS::Telephony::MultiSim {
SimLocalCardRequests::SimLocalCardRequests(SimLocalCardPort &runtime, SimProfilePreferencePort &preferences)
    : simRuntimePort_(runtime), simPreferences_(preferences) {}

SimEuiccPrimitiveResult SimLocalCardRequests::SwitchLocalProfile(const SimSwitchProfileRequest &request)
{
    // Expectation registration precedes the primitive so a new session observation
    // can be correlated without granting completion from arbitrary card readiness.
    const auto transition = simRuntimePort_.RegisterExpectedProfileTransition(request);
    const auto result = simRuntimePort_.SwitchLocalProfile(request);
    if (result.simReachedLegacyPreferenceNode_) {
        simPreferences_.AcceptLocalProfilePreference(
            request.simContext_.simStep_, request.simTarget_.simSlot_);
    }
    if (transition) {
        simRuntimePort_.EndLocalProfileWait(*transition, result.simEffect_);
    }
    return result.simLegacy_;
}

/* Named continuation order for the existing compatibility behavior:
 * 1. Reuse installed entry checks and the initiating RequestContext.
 * 2. RegisterExpectedProfileTransition runs before the device step.
 *    It uses the original session, ICCID, affected applications, budget, and
 *    causal evidence. Current slot or arbitrary READY cannot fabricate continuation.
 * 3. SwitchLocalProfile reuses the installed eSIM channel/APDU and dual result.
 *    The preference owner is notified only at the legacy preference node; a
 *    valid File failure may reach it, while an invalid slot does not.
 * 4. EndLocalProfileWait ends this wait only. Unknown effect or unproven
 *    channel closure retains original association/resource responsibility.
 * 5. Account accepts binding only from real Card observations carrying a
 *    session and sequence; primitive success does not prove Profile or Radio ready.
 *
 * Download/OSU and same-layer compensation remain in the 66250 state machine.
 * DisableProfile compatibility hints remain on the Account bridge.
 */
} // namespace OHOS::Telephony::MultiSim
