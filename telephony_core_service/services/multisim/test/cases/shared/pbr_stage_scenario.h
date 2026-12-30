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
 * Shared PBR stage scenario for Legacy and Target (P4.1-T02). Both sides replay the five stage
 * decisions measured on the assembled graph over the same PBR records: which elementary files the
 * stage machine selects after the PBR read and after the ADN stage result. An empty, erased or
 * EXT1-less record selects nothing; a complete TYPE1 record selects ADN; adding ANR makes the ADN
 * result drive the ANR read.
 */
#ifndef SIM_TEST_PBR_STAGE_SCENARIO_H
#define SIM_TEST_PBR_STAGE_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One PBR stage case; the Legacy and Target drivers replay the decision. */
struct PbrStageCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr PbrStageCase kPbrStageRows[] = {
    {"pbr-empty-list", "stage=pbr-empty-list loaded=0 ril="},
    {"pbr-all-erased", "stage=pbr-all-erased loaded=0 ril="},
    {"pbr-missing-ext1", "stage=pbr-missing-ext1 loaded=0 ril="},
    {"pbr-complete-type1", "stage=pbr-complete-type1 loaded=1 ril=4f3a "},
    {"pbr-with-anr", "stage=pbr-with-anr loaded=1 ril=4f3a 4f3b "},
};

/** @brief Source label of the PBR stage rows; backend_capabilities row_sources binds it. */
inline constexpr const char *PBR_STAGE_ROW_SOURCE = "ObservePbrStages";
/** @brief Digest of the reviewed PBR stage rows. */
inline constexpr uint64_t PBR_STAGE_INPUTS = 0x91D0444A2B7D6FA5ULL;

/**
 * @brief Runs the shared PBR stage trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExercisePbrStage(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kPbrStageRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(PBR_STAGE_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, PBR_STAGE_INPUTS);
}
} // namespace SimGuard
#endif
