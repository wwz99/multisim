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

#include "role_assignment/primary/primary_switch_plan.h"
namespace OHOS::Telephony::MultiSim {
std::optional<SimPrimarySwitchPlan> PlanPrimarySwitch(const SimPrimaryDecisionFacts &facts)
{
    if (!facts.simTarget_.simRadioDomain_) {
        return std::nullopt;
    }
    using A = SimPrimaryAction;
    if (facts.simVendorMappingRequired_) {
        return SimPrimarySwitchPlan {facts.simTarget_.simSlot_, *facts.simTarget_.simRadioDomain_,
            SimPrimarySwitchMode::VendorRouteMapping, SimParameterWritePosition::AfterDevice, true,
            {A::RequestThirdCardRoute}, {A::ReturnOriginalResult}, {A::ReturnOriginalResult}};
    }
    if (facts.simUserSet_ && facts.simDedicatedPrimaryRilSupported_) {
        return SimPrimarySwitchPlan {facts.simTarget_.simSlot_, *facts.simTarget_.simRadioDomain_,
            SimPrimarySwitchMode::WithoutModemRestart, SimParameterWritePosition::AfterDevice, true,
            {A::ValidateDedicatedGuards, A::BeginProgress, A::PublishStarted, A::ExecuteDedicatedRil},
            {A::WritePrimaryParameters, A::PublishMainCard, A::SaveDefaultData, A::FinishDedicated,
                A::RemoveDedicatedTimeout, A::ClearDedicatedTarget, A::ReturnOriginalResult},
            {A::FinishDedicated, A::ReturnOriginalResult}};
    }
    if (facts.simAlreadyOnPrimaryModem_) {
        return SimPrimarySwitchPlan {facts.simTarget_.simSlot_, *facts.simTarget_.simRadioDomain_,
            SimPrimarySwitchMode::AlreadyPrimary, SimParameterWritePosition::WithoutDevice, true,
            {A::ValidateOrdinaryGuards},
            {A::WritePrimaryParameters, A::PublishMainCard, A::SaveDefaultData, A::ResetRetry, A::ReturnOriginalResult},
            {A::ReturnOriginalResult}};
    }
    return SimPrimarySwitchPlan {facts.simTarget_.simSlot_, *facts.simTarget_.simRadioDomain_,
        SimPrimarySwitchMode::ThreePhaseProtocol, SimParameterWritePosition::BeforeDevice, true,
        {A::ValidateOrdinaryGuards, A::BeginProgress, A::BeginSenseSwitch, A::SaveOldParameters,
            A::WritePrimaryParameters, A::PublishStarted, A::SendSwitchType, A::ExecuteThreePhase},
        {A::PublishMainCard, A::SaveDefaultData, A::FinishOrdinary, A::ResetRetry, A::ReturnOriginalResult},
        {A::RestoreValidOldParameters, A::FinishOrdinary, A::ScheduleLegacyRetry, A::ReturnOriginalResult}};
}
} // namespace OHOS::Telephony::MultiSim
