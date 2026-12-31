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
 * Shared EONS and SPN scenario for Legacy and Target (P2.6-T04). Both sides replay five display
 * decisions over the same OPL/PNN caches and SPN display condition: the long and short operator
 * names resolve through the OPL match on the home PLMN and the requested LAC, a LAC miss resolves
 * empty, and the SPN display condition yields both bits at home and the PLMN bit while roaming.
 */
#ifndef SIM_TEST_EONS_SPN_SCENARIO_H
#define SIM_TEST_EONS_SPN_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One EONS/SPN case; the Legacy and Target drivers replay the decision. */
struct EonsCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr EonsCase kEonsRows[] = {
    {"eons-long", "stage=eons-long eons=LongName@"},
    {"eons-short", "stage=eons-short eons=ShrtName@"},
    {"eons-lac-miss", "stage=eons-lac-miss eons="},
    {"spn-home", "stage=spn-home cond=3"},
    {"spn-roaming", "stage=spn-roaming cond=2"},
};

/** @brief Source label of the EONS rows; backend_capabilities row_sources binds it. */
inline constexpr const char *EONS_SPN_ROW_SOURCE = "ObserveEonsSpn";
/** @brief Digest of the reviewed EONS rows. */
inline constexpr uint64_t EONS_SPN_INPUTS = 0x735BD946940D6F73ULL;

/**
 * @brief Runs the shared EONS and SPN trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseEonsSpn(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kEonsRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(EONS_SPN_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, EONS_SPN_INPUTS);
}
} // namespace SimGuard
#endif
