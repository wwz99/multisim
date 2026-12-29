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
 * Shared IMSI reply scenario for Legacy and Target (P2.6-T02). Both rows replay one IMSI reply
 * through the assembled graph: an empty value and a valid value each produce exactly one RIL
 * request, because the armed delayed-reload timer is never dispatched through the member
 * function map in this version; that dead dispatch stays at the coverage boundary.
 */
#ifndef SIM_TEST_IMSI_RELOAD_SCENARIO_H
#define SIM_TEST_IMSI_RELOAD_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One IMSI reply case; the Legacy and Target drivers replay the reply. */
struct ImsiCase {
    const char *simName_;
    int simScript_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr ImsiCase kImsiRows[] = {
    {"imsi-empty", 0, "stage=imsi-empty imsi=1"},
    {"imsi-valid", 1, "stage=imsi-valid imsi=1"},
};

/** @brief Source label of the IMSI rows; backend_capabilities row_sources binds it. */
inline constexpr const char *IMSI_RELOAD_ROW_SOURCE = "ObserveImsiReload";
/** @brief Digest of the reviewed IMSI rows. */
inline constexpr uint64_t IMSI_RELOAD_INPUTS = 0xF39FDE3EB360042DULL;

/**
 * @brief Runs the shared IMSI reply trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseImsiReload(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kImsiRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(IMSI_RELOAD_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, IMSI_RELOAD_INPUTS);
}
} // namespace SimGuard
#endif
