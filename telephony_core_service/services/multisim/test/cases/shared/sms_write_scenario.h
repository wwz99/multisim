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
 * Shared SMS record write scenario for Legacy and Target (P4.2-T02). Both sides replay the five
 * write decisions measured on the assembled graph over the same card answers: the controller hands
 * every record index to the card unchanged, so an out-of-range index reaches the card and the
 * card's answer decides; a rejecting card turns add, update or delete into the update failure while
 * an accepting card yields success. The rows keep the request the card saw next to the result.
 */
#ifndef SIM_TEST_SMS_WRITE_SCENARIO_H
#define SIM_TEST_SMS_WRITE_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One SMS record write case; the Legacy and Target drivers replay the decision. */
struct SmsWriteCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr SmsWriteCase kSmsWriteRows[] = {
    {"add-ok", "stage=add-ok ret=0 ril=add:0 "},
    {"add-fail", "stage=add-fail ret=84344834 ril=add:0 "},
    {"update-ok-index2", "stage=update-ok-index2 ret=0 ril=update:2 "},
    {"delete-fail", "stage=delete-fail ret=84344834 ril=delete:1 "},
    {"delete-index99", "stage=delete-index99 ret=0 ril=delete:99 "},
};

/** @brief Source label of the SMS write rows; backend_capabilities row_sources binds it. */
inline constexpr const char *SMS_WRITE_ROW_SOURCE = "ObserveSmsWrite";
/** @brief Digest of the reviewed SMS write rows. */
inline constexpr uint64_t SMS_WRITE_INPUTS = 0x63BB5D3E977B712CULL;

/**
 * @brief Runs the shared SMS record write trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseSmsWrite(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kSmsWriteRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(SMS_WRITE_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, SMS_WRITE_INPUTS);
}
} // namespace SimGuard
#endif
