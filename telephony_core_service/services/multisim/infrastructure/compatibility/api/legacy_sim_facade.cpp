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

#include "infrastructure/compatibility/api/legacy_sim_facade.h"
#include "card/esim/legacy_profile_result.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Binds borrowed compatibility, Account, Assignment, and Card ports.
 * @note The facade creates no ownership edge and no second lifecycle domain.
 */
SimLegacyFacade::SimLegacyFacade(const SimSlotCatalog &catalog, SimLegacyIngressPort &ingress,
    SimCallbackHostPort &callbacks, SimSetShowNumberUseCase &numbers, SimShowNumberQuery &query,
    SimActivateUseCase &activation, SimAssignmentService &assignment, SimLocalCardRequests &localCards)
    : simSlotCatalog_(catalog),
      simIngress_(ingress),
      simCallbacks_(callbacks),
      simSetShowNumberUseCase_(numbers),
      simQuery_(query),
      simActivation_(activation),
      simAssignmentService_(assignment),
      simLocalCards_(localCards)
{}

int32_t SimLegacyFacade::RunOrdinaryActivationAtExecutionPoint(const SimActivateCommand &command)
{
    auto issued = command;
    const auto waiter = simCallbacks_.RetainSynchronousWaiter(SimLegacySynchronousCall::SimActivation);
    issued.simCompletion_.simRoute_ = SimSynchronousCompletionRoute {waiter};
    StartLegacyOrdinaryActivation(simActivation_, issued);
    return simCallbacks_.AwaitOriginalIntResult(waiter);
}

SimEuiccPrimitiveResult SimLegacyFacade::SwitchLocalProfileAtExecutionPoint(const SimSwitchProfileRequest &request)
{
    return simLocalCards_.SwitchLocalProfile(request);
}

int32_t SimLegacyFacade::SwitchLocalProfileAndAssignAtExecutionPoint(const SimSwitchProfileRequest &request,
    int32_t &enumResult)
{
    const auto result = SwitchLocalProfileAtExecutionPoint(request);
    return AssignLocalProfileLegacyResult(result, enumResult);
}

/*
 * The remaining declaration-only entries require host wiring. Preserve legacy ingress
 * check order and the original callback or wait route. A queued number callback may
 * arrive before the ingress reply. The synchronous integer result does not prove
 * device termination. Compatibility translates caller-visible results while Account,
 * Assignment and Card retain their respective facts and business decisions.
 */
} // namespace OHOS::Telephony::MultiSim
