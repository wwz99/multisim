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

#include "card/runtime/sim_seam_audit_view.h"

namespace OHOS::Telephony::MultiSim {
std::vector<SimSeamConsumers> SimSeamAuditView::Inventory()
{
    // The inventory frozen by the T2 audit on the audited tree; counts change only with consumers.
    return {
    {"SimStateHandle::GetSimCardData", 5, 0},
    {"SimStateHandle::ProcessIccCardState", 4, 0},
    {"SimStateHandle::HandleSimAbsent", 2, 0},
    {"IccFile::NotifyRegistrySimState", 4, 0},
    {"SimFileManager::InitSimFile", 3, 0},
    {"SimFileManager::InitIccFileController", 3, 0},
    {"SimFileManager::ChangeSimFileByCardType", 3, 0},
    {"SimFileManager::Init", 80, 12},
    {"IccFileController::ObtainBinaryFile@338", 27, 0},
    {"IccFileController::ObtainBinaryFile@358", 27, 0},
    {"SimFile::LoadSimFiles", 4, 0},
    {"SimFile::ProcessIccReady", 8, 0},
    {"SimFile::ProcessEvent", 46, 0},
    {"TelRilSim::GetSimIOResponse", 3, 0},
    {"SimFile::OnAllFilesFetched", 8, 0},
    {"SimFileManager::HandleIccRefresh", 2, 0},
    {"SimFile::ProcessIccRefresh", 7, 0},
    {"SimFile::ProcessObtainIMSIDone", 2, 0},
    {"SimFile::ProcessReloadImsi", 2, 0},
    {"SimManager::GetSimState", 31, 0},
    {"SimStateHandle::ProcessEvent", 48, 0},
    {"SimStateManager::UnlockPin", 10, 4},
    {"RadioProtocolController::ProcessSetRadioProtocolTimeout", 2, 0},
    {"TelRilBase::CreateTelRilRequest", 0, 0}
    };
}

SimSeamVerdict SimSeamAuditView::Judge(const SimSeamConsumers &seam)
{
    // A seam leaves only when nothing consumes it and the Target already carries the responsibility.
    if (seam.simLegacyCallSites_ == 0 && seam.simTargetMentions_ > 0) {
        return SimSeamVerdict::SIM_SEAM_REMOVABLE;
    }
    return SimSeamVerdict::SIM_SEAM_STAYS;
}
} // namespace OHOS::Telephony::MultiSim
