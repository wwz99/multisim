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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACTIVATION_RUNTIME_PORT_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACTIVATION_RUNTIME_PORT_H

#include "infrastructure/request/request_ref.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Device request retaining the original step and source session. */
struct SimActivationDeviceRequest {
    SimStepRef simStep_;
    SimSessionRef simSession_;
    bool simEnable_;
};
/** @brief Device result retaining call return, sent session, and effect knowledge. */
struct SimActivationDeviceResult {
    SimStepRef simStep_;
    SimSessionRef simSentSession_;
    SimEffectKnowledge simEffect_;
    int32_t simLegacyResult_;
};
/** @brief Sink used by runtime execution to return activation results to Account. */
class SimActivationResultSink {
public:
    /** @brief Destroys the borrowed result sink. */
    virtual ~SimActivationResultSink() = default;
    /**
     * @brief Accepts the device result of one activation step.
     * @param[in] result Original step and session with the legacy code and the device effect.
     */
    virtual void AcceptDeviceResult(const SimActivationDeviceResult &result) = 0;
};
/**
 * @brief Narrow Card/Device port for ordinary activation.
 *
 * Implementations retain the legacy serialization and wait behavior without
 * letting Account assume that call return proves physical device completion.
 *
 * @note Legacy serializes activations of all slots with one mutex (activeSimMutex_) that it holds across the device
 *       wait. An implementation must not split that order by slot.
 */
class SimActivationRuntimePort {
public:
    /** @brief Destroys the borrowed runtime port. */
    virtual ~SimActivationRuntimePort() = default;
    /**
     * @brief Sends an ordinary activation or deactivation to the card.
     * @param[in] request Original step, card session and requested state.
     */
    virtual void SetOrdinarySimActive(const SimActivationDeviceRequest &request) = 0;
};
/** @brief Vendor-hook boundary invoked only at Account-selected legacy nodes. */
class SimActivationHookPort {
public:
    /** @brief Destroys the borrowed hook port. */
    virtual ~SimActivationHookPort() = default;
    /**
     * @brief Calls the vendor hook for a changed subscription state. Its return does not prove a device change.
     * @param[in] slot Affected slot.
     * @param[in] enable Requested state.
     */
    virtual void ApplyLegacySubStateHook(SimSlotId slot, bool enable) = 0;
    /**
     * @brief Calls the vendor hook at the end of an activation. Its return accepts no account fact.
     * @param[in] slot Affected slot.
     * @param[in] enable Requested state.
     */
    virtual void ApplyLegacyActiveCompleteHook(SimSlotId slot, bool enable) = 0;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACTIVATION_RUNTIME_PORT_H
