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
 * Shared number writeback scenario for Legacy and Target (P1.4-T02). The row replays one
 * SetShowNumber call through the assembled graph: the MSISDN update chain fails before the
 * card update command and the Legacy path still reports the observed success, so the provider
 * cell stays unchanged and no partial effects are produced.
 */
#ifndef SIM_TEST_NUMBER_WRITEBACK_SCENARIO_H
#define SIM_TEST_NUMBER_WRITEBACK_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One number writeback case; the Legacy and Target drivers replay the call. */
struct WritebackCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr WritebackCase kWritebackRows[] = {
    {"set-partial", "stage=set-partial ret=83886080 updates=0 db=555123"},
};

/** @brief Source label of the writeback rows; backend_capabilities row_sources binds it. */
inline constexpr const char *NUMBER_WRITEBACK_ROW_SOURCE = "ObserveNumberWriteback";
/** @brief Digest of the reviewed writeback rows. */
inline constexpr uint64_t NUMBER_WRITEBACK_INPUTS = 0xEFA883A49C657E00ULL;

/**
 * @brief Runs the shared number writeback trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseNumberWriteback(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kWritebackRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(NUMBER_WRITEBACK_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, NUMBER_WRITEBACK_INPUTS);
}
} // namespace SimGuard
#endif
