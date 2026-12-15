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
#ifndef OHOS_TELEPHONY_MULTISIM_RUNTIME_RESULT_SINKS_H
#define OHOS_TELEPHONY_MULTISIM_RUNTIME_RESULT_SINKS_H

#include "account/number/show_number_runtime_port.h"
#include "account/activation/activation_runtime_port.h"
#include "account/discovery/card_observation_port.h"
#include "role_assignment/primary/radio_execution_port.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Non-owning result routes bound by the module assembly.
 *
 * This is a narrow sink set, not an application event bus. The Card event bridge
 * validates the original serial and session before deciding whether a result may
 * advance its request or is late evidence only.
 */
struct SimRuntimeResultSinks {
    /** Borrowed owner-specific result consumers. */
    SimMsisdnResultSink &simNumbers_;
    SimActivationResultSink &simActivation_;
    SimRadioResultSink &simAssignment_;
    SimCardObservationSink &simObservations_;
    /**
     * @brief Routes a number result to active completion or late-evidence handling.
     * @param[in] result Original number-write result.
     * @param[in] mayAdvanceRequest Whether the original request still has completion authority.
     */
    void DeliverMsisdn(const SimMsisdnWriteResult &result, bool mayAdvanceRequest) const
    {
        if (mayAdvanceRequest) {
            simNumbers_.AcceptMsisdnResult(result);
        } else {
            simNumbers_.AcceptLateEvidence(result);
        }
    }
    /**
     * @brief Delivers an activation device result to the Activation owner.
     * @param[in] result Original activation device result.
     */
    void DeliverActivation(const SimActivationDeviceResult &result) const
    { simActivation_.AcceptDeviceResult(result); }
    /**
     * @brief Routes a radio result to active completion or late-evidence handling.
     * @param[in] result Original radio result.
     * @param[in] mayAdvanceRequest Whether the original request still has completion authority.
     */
    void DeliverRadio(const SimRadioSwitchResult &result, bool mayAdvanceRequest) const
    {
        if (mayAdvanceRequest) {
            simAssignment_.AcceptRadioStep(result);
        } else {
            simAssignment_.AcceptLateRadioEvidence(result);
        }
    }
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_RUNTIME_RESULT_SINKS_H
