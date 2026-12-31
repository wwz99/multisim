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
 * Shared IMS switch write scenario for Legacy and Target (P4.4-T02). Both sides replay the four
 * refusals measured on the assembled graph: the IMS switch save and query refuse an out-of-range
 * slot, and the loaded slot whose account cache stays empty is refused the same way, with no
 * provider write; the chip capability rows merge the VoLTE parameter into the config key. The
 * rows keep the two entry conditions of the same account write boundary and the chip merge.
 */
#ifndef SIM_TEST_IMS_SWITCH_SCENARIO_H
#define SIM_TEST_IMS_SWITCH_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One IMS switch case; the Legacy and Target drivers replay the decision. */
struct ImsSwitchCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr ImsSwitchCase kImsSwitchRows[] = {
    {"save-out-of-range", "stage=save-out-of-range ret=-1 wrote=="},
    {"query-out-of-range", "stage=query-out-of-range ret=-1 value=-1"},
    {"save-empty-cache", "stage=save-empty-cache ret=-1 wrote=="},
    {"query-empty-cache", "stage=query-empty-cache ret=-1 value=-1"},
    // The chip capability half: the VoLTE parameter merges into the config key (explicit off/on).
    {"chip-volte-off", "stage=chip-volte-off volte=0"},
    {"chip-volte-on", "stage=chip-volte-on volte=1"},
    {"chip-volte-unknown", "stage=chip-volte-unknown volte=absent"},
};

/** @brief Source label of the IMS switch rows; backend_capabilities row_sources binds it. */
inline constexpr const char *IMS_SWITCH_ROW_SOURCE = "ObserveImsSwitch";
/** @brief Digest of the reviewed IMS switch rows. */
inline constexpr uint64_t IMS_SWITCH_INPUTS = 0x153740D94E32D0DDULL;

/**
 * @brief Runs the shared IMS switch trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseImsSwitch(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kImsSwitchRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(IMS_SWITCH_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, IMS_SWITCH_INPUTS);
}
} // namespace SimGuard
#endif
