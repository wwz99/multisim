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
 * Shared load-and-refresh scenario for Legacy and Target (P2.6-T01). Each row scripts one stage
 * of the Legacy load session: the READY full round anchors the serial baffle, requests the IMSI
 * over the RIL and walks the family load set, and the ICC refresh replays the same full round
 * through the default branch. The rows compare the measured request digests exactly.
 */
#ifndef SIM_TEST_LOAD_REFRESH_SCENARIO_H
#define SIM_TEST_LOAD_REFRESH_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One load-refresh case; the Legacy and Target drivers replay the stage. */
struct LoadCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr LoadCase kLoadRows[] = {
    {"ready-usim", "stage=ready-usim imsi=1 6fad=c0 6f38=c0 6f3e=c0 6f3f=c0 6f13=c0 6fcb=c0 6f11=c0 6f02=- 6f07=-"},
    {"refresh-usim", "stage=refresh-usim imsi=1 6fad=c0 6f38=c0 6f3e=c0 6f3f=c0 6f13=c0 6fcb=c0 6f11=c0 6f02=- 6f07=-"},
};

/** @brief Source label of the load-refresh rows; backend_capabilities row_sources binds it. */
inline constexpr const char *LOAD_REFRESH_ROW_SOURCE = "ObserveLoadRefresh";
/** @brief Digest of the reviewed load-refresh rows. */
inline constexpr uint64_t LOAD_REFRESH_INPUTS = 0x3520938321EF8853ULL;

/**
 * @brief Runs the shared load-refresh trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseLoadRefresh(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kLoadRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(LOAD_REFRESH_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, LOAD_REFRESH_INPUTS);
}
} // namespace SimGuard
#endif
