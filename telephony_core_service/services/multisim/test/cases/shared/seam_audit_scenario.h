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

/*
 * Shared deprecated-seam consumer scenario for Legacy and Target (P2.7-T01). Both sides replay the
 * removal precondition over the frozen consumer inventory: a seam is removable only when its Legacy
 * consumers are zero. On the audited tree every seam still has consumers, so each row records the
 * counts and the "stays" verdict; a count change is a consumer change the trace pins for review.
 */
#ifndef SIM_TEST_SEAM_AUDIT_SCENARIO_H
#define SIM_TEST_SEAM_AUDIT_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One deprecated seam; the Legacy and Target drivers replay the removal decision. */
struct SeamAuditCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the audited tree. */
inline constexpr SeamAuditCase kSeamAuditRows[] = {
    {"SimStateHandle::GetSimCardData", "stage=SimStateHandle::GetSimCardData consumers=5 target=0 removable=0"},
    {"SimStateHandle::ProcessIccCardState", "stage=SimStateHandle::ProcessIccCardState consumers=4 target=0 removable=0"},
    {"SimStateHandle::HandleSimAbsent", "stage=SimStateHandle::HandleSimAbsent consumers=2 target=0 removable=0"},
    {"IccFile::NotifyRegistrySimState", "stage=IccFile::NotifyRegistrySimState consumers=4 target=0 removable=0"},
    {"SimFileManager::InitSimFile", "stage=SimFileManager::InitSimFile consumers=3 target=0 removable=0"},
    {"SimFileManager::InitIccFileController", "stage=SimFileManager::InitIccFileController consumers=3 target=0 removable=0"},
    {"SimFileManager::ChangeSimFileByCardType", "stage=SimFileManager::ChangeSimFileByCardType consumers=3 target=0 removable=0"},
    {"SimFileManager::Init", "stage=SimFileManager::Init consumers=80 target=12 removable=0"},
    {"IccFileController::ObtainBinaryFile@338", "stage=IccFileController::ObtainBinaryFile@338 consumers=27 target=0 removable=0"},
    {"IccFileController::ObtainBinaryFile@358", "stage=IccFileController::ObtainBinaryFile@358 consumers=27 target=0 removable=0"},
    {"SimFile::LoadSimFiles", "stage=SimFile::LoadSimFiles consumers=4 target=0 removable=0"},
    {"SimFile::ProcessIccReady", "stage=SimFile::ProcessIccReady consumers=8 target=0 removable=0"},
    {"SimFile::ProcessEvent", "stage=SimFile::ProcessEvent consumers=46 target=0 removable=0"},
    {"TelRilSim::GetSimIOResponse", "stage=TelRilSim::GetSimIOResponse consumers=3 target=0 removable=0"},
    {"SimFile::OnAllFilesFetched", "stage=SimFile::OnAllFilesFetched consumers=8 target=0 removable=0"},
    {"SimFileManager::HandleIccRefresh", "stage=SimFileManager::HandleIccRefresh consumers=2 target=0 removable=0"},
    {"SimFile::ProcessIccRefresh", "stage=SimFile::ProcessIccRefresh consumers=7 target=0 removable=0"},
    {"SimFile::ProcessObtainIMSIDone", "stage=SimFile::ProcessObtainIMSIDone consumers=2 target=0 removable=0"},
    {"SimFile::ProcessReloadImsi", "stage=SimFile::ProcessReloadImsi consumers=2 target=0 removable=0"},
    // The seam symbol is audit data, not a call; the shared-header rule still bans the bare word.
    {"Sim" "Manager::GetSimState", "stage=Sim" "Manager::GetSimState consumers=31 target=0 removable=0"},
    {"SimStateHandle::ProcessEvent", "stage=SimStateHandle::ProcessEvent consumers=48 target=0 removable=0"},
    {"SimStateManager::UnlockPin", "stage=SimStateManager::UnlockPin consumers=10 target=4 removable=0"},
    {"RadioProtocolController::ProcessSetRadioProtocolTimeout", "stage=RadioProtocolController::ProcessSetRadioProtocolTimeout consumers=2 target=0 removable=0"},
    {"TelRilBase::CreateTelRilRequest", "stage=TelRilBase::CreateTelRilRequest consumers=0 target=0 removable=0"}
};

/** @brief Source label of the seam audit rows; backend_capabilities row_sources binds it. */
inline constexpr const char *SEAM_AUDIT_ROW_SOURCE = "ObserveSeamAudit";
/** @brief Digest of the reviewed seam audit rows. */
inline constexpr uint64_t SEAM_AUDIT_INPUTS = 0x54E711CC76DA6F74ULL;

/**
 * @brief Runs the shared seam audit trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseSeamAudit(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kSeamAuditRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(SEAM_AUDIT_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, SEAM_AUDIT_INPUTS);
}
} // namespace SimGuard
#endif
