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
 * Shared SMS storage access scenario for Legacy and Target (P4.2-T01). Both sides replay the five
 * access decisions measured on the assembled graph: without the controller, add, update and delete
 * fail with the null-pointer code before any card read and the read returns an empty list; with
 * the controller, the read selects EF_SMS once and returns the list the card read yields (empty
 * under the failing stub). The rows keep the no-controller read and the empty-card read
 * distinguishable only through the card read they trigger.
 */
#ifndef SIM_TEST_SMS_ACCESS_SCENARIO_H
#define SIM_TEST_SMS_ACCESS_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One SMS storage access case; the Legacy and Target drivers replay the decision. */
struct SmsAccessCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr SmsAccessCase kSmsAccessRows[] = {
    {"add-no-controller", "stage=add-no-controller ret=83886087 ril="},
    {"update-no-controller", "stage=update-no-controller ret=83886087 ril="},
    {"delete-no-controller", "stage=delete-no-controller ret=83886087 ril="},
    {"read-no-controller", "stage=read-no-controller count=0 ril="},
    {"read-with-controller", "stage=read-with-controller count=0 ril=6f3c:c0 "},
};

/** @brief Source label of the SMS access rows; backend_capabilities row_sources binds it. */
inline constexpr const char *SMS_ACCESS_ROW_SOURCE = "ObserveSmsStorage";
/** @brief Digest of the reviewed SMS access rows. */
inline constexpr uint64_t SMS_ACCESS_INPUTS = 0x04AA73E0649267DBULL;

/**
 * @brief Runs the shared SMS storage access trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseSmsAccess(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kSmsAccessRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(SMS_ACCESS_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, SMS_ACCESS_INPUTS);
}
} // namespace SimGuard
#endif
