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

#ifndef OHOS_TELEPHONY_MULTISIM_RUNTIME_API_LOCAL_CARD_REQUESTS_H
#define OHOS_TELEPHONY_MULTISIM_RUNTIME_API_LOCAL_CARD_REQUESTS_H

#include "card/security/pin_requests.h"
#include "card/records/ef_requests.h"
#include "card/esim/profile_requests.h"
#include "role_assignment/profile_preference_port.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Card operations required by short compatibility requests.
 *
 * The runtime reuses existing PIN, EF, and eSIM profile paths without forcing
 * account creation or multi-step APDU aggregation into the Card request layer.
 */
class SimLocalCardPort {
public:
    /** @brief Allows polymorphic Card implementations to be destroyed through this interface. */
    virtual ~SimLocalCardPort() = default;
    /**
     * @brief Starts the original PIN verification request.
     * @param[in] request Original card target, credential, and request context.
     */
    virtual void VerifyPin(const SimVerifyPinRequest &request) = 0;
    /**
     * @brief Starts the original elementary-file read.
     * @param[in] request Original card target, file identity, and request context.
     */
    virtual void ReadElementaryFile(const SimReadEfRequest &request) = 0;
    /**
     * @brief Registers the expected session transition before a profile command.
     * @param[in] request Original profile operation and expected transition metadata.
     * @return The original transition reference, or no expectation when existing
     *         Manager slot/File checks reject registration.
     */
    virtual std::optional<SimLocalProfileTransitionRef> RegisterExpectedProfileTransition(
        const SimSwitchProfileRequest &request) = 0;
    /**
     * @brief Executes the legacy profile primitive and returns its dual result and effect evidence.
     * @param[in] request Original profile operation.
     */
    virtual SimLocalProfileExecutionResult SwitchLocalProfile(const SimSwitchProfileRequest &request) = 0;
    /**
     * @brief Ends the original expectation wait without releasing device resources.
     * @param[in] transition Exact original step/session association.
     * @param[in] effect Reconciled command effect.
     */
    virtual void EndLocalProfileWait(const SimLocalProfileTransitionRef &transition, SimEffectKnowledge effect) = 0;
};
/**
 * @brief Coordinates short local-card requests without becoming their business owner.
 *
 * Profile preference notification is sent at the legacy preference node only.
 * The primitive's outer/card result and profile/session effect are intentionally
 * kept distinct.
 */
class SimLocalCardRequests final {
public:
    /**
     * @brief Borrows the Card runtime and profile-preference owner.
     * @param[in] runtime Card operation implementation.
     * @param[in] preferences Preference-change owner.
     */
    SimLocalCardRequests(SimLocalCardPort &runtime, SimProfilePreferencePort &preferences);
    /**
     * @brief Forwards one PIN verification request to the runtime.
     * @param[in] request Original PIN request.
     */
    void VerifyPin(const SimVerifyPinRequest &request);
    /**
     * @brief Forwards one EF read request to the runtime.
     * @param[in] request Original EF request.
     */
    void ReadElementaryFile(const SimReadEfRequest &request);
    /**
     * @brief Runs local profile switching and preserves the legacy dual-result projection.
     * @param[in] request Original profile operation and compatibility values.
     * @return The primitive's outer/card legacy result pair.
     */
    SimEuiccPrimitiveResult SwitchLocalProfile(const SimSwitchProfileRequest &request);

    /** @brief Reports preference at the File return point even when its enum indicates failure.
     * @param[in] request Initiating step and slot retained across the local wait.
     * @param[in] result File projection and independent device evidence. Neither proves Profile readiness.
     * @param[in,out] preferences Borrowed role owner called once before ending the original wait.
     * @return Unchanged caller results regardless of preference persistence.
     */
    static SimEuiccPrimitiveResult CompleteProfileSwitch(const SimSwitchProfileRequest &request,
        const SimLocalProfileExecutionResult &result, SimProfilePreferencePort &preferences)
    {
        if (result.simReachedLegacyPreferenceNode_) {
            preferences.AcceptLocalProfilePreference(request.simContext_.simStep_, request.simTarget_.simSlot_);
        }
        return result.simLegacy_;
    }

private:
    SimLocalCardPort &simRuntimePort_;
    SimProfilePreferencePort &simPreferences_;
};
// Download/OSU operations continue through the existing EsimServiceClient/66250 path;
// this short-request type intentionally does not duplicate that remote state machine.
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_RUNTIME_API_LOCAL_CARD_REQUESTS_H
