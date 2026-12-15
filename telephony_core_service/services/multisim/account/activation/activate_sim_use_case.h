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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ACTIVATION_ACTIVATE_SIM_USE_CASE_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ACTIVATION_ACTIVATE_SIM_USE_CASE_H

#include "account/topology_service.h"
#include "account/activation/activation_runtime_port.h"
#include "account/activation/activation_assignment_port.h"
#include "infrastructure/request/runtime_operation_store.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Coordinates ordinary SIM activation across Account, Assignment, and Runtime ports.
 *
 * Account owns activation progress and active projections. Role Assignment owns
 * conflict admission and primary recheck, while the runtime owns the device call.
 */
class SimActivateUseCase final : public SimActivationResultSink {
public:
    /** @brief Constructs a use case over borrowed owner and adapter ports. */
    SimActivateUseCase(SimTopologyService &topology, SimActivationAssignmentPort &assignment,
        SimActivationRuntimePort &runtime, SimActivationHookPort &hooks, SimLegacyIntCompletionPort &completion,
        SimRuntimeEpoch epoch);
    /**
     * @brief Starts the legacy ordinary activation path.
     * @param[in] command Origin, target state, mode, and completion routing.
     * @return The request identity issued by the use case.
     */
    SimRequestId StartOrdinaryActivation(const SimActivateCommand &command);
    /**
     * @brief Accepts a correlated device result for an activation step.
     * @param[in] result Original step/session plus legacy and effect facts.
     */
    void AcceptDeviceResult(const SimActivationDeviceResult &result) override;
    // Force and satellite activation are declaration-only here and require separate legacy ordering.
    /** @brief Starts the forced activation route and returns its request identity. */
    SimRequestId StartForceActivation(const SimActivateCommand &command);
    /** @brief Starts the satellite activation route and returns its request identity. */
    SimRequestId StartSatelliteActivation(const SimActivateCommand &command);
private:
    /** @brief Borrowed Account owner for binding, progress, and active acceptance. */
    SimTopologyService &simTopologyService_;
    /** @brief Borrowed Role Assignment port for conflict and primary responsibilities. */
    SimActivationAssignmentPort &simAssignmentService_;
    /** @brief Borrowed Card/Device execution port. */
    SimActivationRuntimePort &simRuntimePort_;
    /** @brief Borrowed vendor hook port used only at original compatibility nodes. */
    SimActivationHookPort &simHooks_;
    /** @brief Borrowed legacy completion delivery port. */
    SimLegacyIntCompletionPort &simCompletionPort_;
    /** @brief Correlates activation requests and late device evidence. */
    SimRuntimeOperationStore simRuntimeOperationStore_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ACTIVATION_ACTIVATE_SIM_USE_CASE_H
