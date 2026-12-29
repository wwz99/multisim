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
    using Action = SimPrimaryAction;
    if (facts.simVendorMappingRequired_) {
        // Routing schedules a later Primary decision. Only that subsequent save may also select default Data.
        return SimPrimarySwitchPlan {facts.simTarget_.simSlot_, *facts.simTarget_.simRadioDomain_,
            SimPrimarySwitchMode::VendorRouteMapping, SimParameterWritePosition::AfterDevice, false,
            {Action::RequestThirdCardRoute}, {Action::ReturnOriginalResult}, {Action::ReturnOriginalResult}};
    }
    if (facts.simUserSet_ && facts.simDedicatedPrimaryRilSupported_) {
        return SimPrimarySwitchPlan {facts.simTarget_.simSlot_, *facts.simTarget_.simRadioDomain_,
            SimPrimarySwitchMode::WithoutModemRestart, SimParameterWritePosition::AfterDevice, true,
            {Action::ValidateDedicatedGuards, Action::BeginProgress, Action::PublishStarted,
                Action::ExecuteDedicatedRil},
            {Action::WritePrimaryParameters, Action::PublishMainCard, Action::SaveDefaultData, Action::FinishDedicated,
                Action::RemoveDedicatedTimeout, Action::ClearDedicatedTarget, Action::ReturnOriginalResult},
            {Action::FinishDedicated, Action::ReturnOriginalResult}};
    }
    if (facts.simAlreadyOnPrimaryModem_) {
        return SimPrimarySwitchPlan {facts.simTarget_.simSlot_, *facts.simTarget_.simRadioDomain_,
            SimPrimarySwitchMode::AlreadyPrimary, SimParameterWritePosition::WithoutDevice, true,
            {Action::ValidateOrdinaryGuards},
            {Action::WritePrimaryParameters, Action::PublishMainCard, Action::SaveDefaultData, Action::ResetRetry,
                Action::ReturnOriginalResult},
            {Action::ReturnOriginalResult}};
    }
    return SimPrimarySwitchPlan {facts.simTarget_.simSlot_, *facts.simTarget_.simRadioDomain_,
        SimPrimarySwitchMode::ThreePhaseProtocol, SimParameterWritePosition::BeforeDevice, true,
        {Action::ValidateOrdinaryGuards, Action::BeginProgress, Action::BeginSenseSwitch, Action::SaveOldParameters,
            Action::WritePrimaryParameters, Action::PublishStarted, Action::SendSwitchType, Action::ExecuteThreePhase},
        {Action::PublishMainCard, Action::SaveDefaultData, Action::FinishOrdinary, Action::ResetRetry,
            Action::ReturnOriginalResult},
        {Action::RestoreValidOldParameters, Action::FinishOrdinary, Action::ScheduleLegacyRetry,
            Action::ReturnOriginalResult}};
}
} // namespace OHOS::Telephony::MultiSim
