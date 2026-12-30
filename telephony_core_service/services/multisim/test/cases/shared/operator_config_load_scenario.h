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
 * Shared operator config load scenario for Legacy and Target (P4.4-T01). Both sides replay the
 * four load decisions measured on an empty host: the read without a file manager, the read with a
 * file manager but nothing to load, the forced reload after an update, and the read after a cache
 * clear. The rows compare the return code and the key count the caller receives.
 */
#ifndef SIM_TEST_OPERATOR_CONFIG_LOAD_SCENARIO_H
#define SIM_TEST_OPERATOR_CONFIG_LOAD_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One operator config load case; the Legacy and Target drivers replay the decision. */
struct OperatorConfigLoadCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr OperatorConfigLoadCase kOperatorConfigLoadRows[] = {
    {"load-no-file-manager", "stage=load-no-file-manager ret=83886087 keys=0"},
    {"load-nothing-on-host", "stage=load-nothing-on-host ret=84344836 keys=0"},
    {"update-reloads-nothing", "stage=update-reloads-nothing ret=84344836 keys=0"},
    {"read-after-clear", "stage=read-after-clear ret=84344836 keys=0"},
};

/** @brief Source label of the operator config load rows; backend_capabilities row_sources binds it. */
inline constexpr const char *OPERATOR_CONFIG_LOAD_ROW_SOURCE = "ObserveOperatorConfig";
/** @brief Digest of the reviewed operator config load rows. */
inline constexpr uint64_t OPERATOR_CONFIG_LOAD_INPUTS = 0xCB9586310809F3B0ULL;

/**
 * @brief Runs the shared operator config load trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseOperatorConfigLoad(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kOperatorConfigLoadRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(OPERATOR_CONFIG_LOAD_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, OPERATOR_CONFIG_LOAD_INPUTS);
}
} // namespace SimGuard
#endif
