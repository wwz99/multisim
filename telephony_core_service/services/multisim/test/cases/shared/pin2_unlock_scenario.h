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
 * Shared PIN2 unlock scenario for Legacy and Target (P2.3-T01). The rows replay one UnlockPin2
 * reply each: the password error maps to UNLOCK_INCORRECT with the reply remain under an outer
 * success, the other error maps to UNLOCK_FAIL with the RIL command failure, and the success
 * maps to UNLOCK_OK; the remain always carries the reply value.
 */
#ifndef SIM_TEST_PIN2_UNLOCK_SCENARIO_H
#define SIM_TEST_PIN2_UNLOCK_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One PIN2 unlock case; the Legacy and Target drivers replay the reply. */
struct Pin2Case {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr Pin2Case kPin2Rows[] = {
    {"pin2-incorrect", "stage=pin2-incorrect ret=0 result=-1 remain=5"},
    {"pin2-fail", "stage=pin2-fail ret=83886107 result=-2 remain=0"},
    {"pin2-ok", "stage=pin2-ok ret=0 result=0 remain=0"},
};

/** @brief Source label of the PIN2 rows; backend_capabilities row_sources binds it. */
inline constexpr const char *PIN2_UNLOCK_ROW_SOURCE = "ObservePin2Unlock";
/** @brief Digest of the reviewed PIN2 rows. */
inline constexpr uint64_t PIN2_UNLOCK_INPUTS = 0xFE177857C2F04612ULL;

/**
 * @brief Runs the shared PIN2 unlock trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExercisePin2Unlock(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kPin2Rows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(PIN2_UNLOCK_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, PIN2_UNLOCK_INPUTS);
}
} // namespace SimGuard
#endif
