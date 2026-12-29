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

#ifndef SIM_TEST_EUICC_CHANNEL_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_EUICC_CHANNEL_COMPATIBILITY_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One client operation. Only positive replies grant a channel to the waiting caller. */
enum class ChannelOperation { EXCLUSIVE, REUSABLE, LATE };

/** @brief Observations are card result, cumulative opens, usable channel and spare close target, in order. */
struct ChannelOpenCase {
    const char *simName_;
    const char *simInput_;
    ChannelOperation simOperation_;
    const char16_t *simAid_;
    int32_t simReplyId_;
    const char *simExpected_;
};

/** @brief Drives both real entries in the same order, retaining the open channel across conflicts.
 * @tparam Driver Synchronous function that returns the observations for a single operation.
 * @param[in] side Backend owning the channel.
 * @param[in] run Executes the operation and joins any controlled response before returning.
 */
template<class Driver>
void ExerciseChannelOpen(BehaviorSide side, Driver run)
{
    const ChannelOpenCase steps[] = {
        {"zero-exclusive", "exclusive ISD-R reply=0", ChannelOperation::EXCLUSIVE, u"", 0, "10002 1 0 0"},
        {"negative-reuse", "reuse A000 reply=-1", ChannelOperation::REUSABLE, u"A000", -1, "10002 2 0 0"},
        {"late-success", "reuse A000 timeout then reply=13", ChannelOperation::LATE, u"A000", 13, "10002 3 0 13"},
        {"fresh", "reuse A000 reply=7", ChannelOperation::REUSABLE, u"A000", 7, "0 4 7 0"},
        {"same-aid", "reuse A000", ChannelOperation::REUSABLE, u"A000", 0, "0 4 7 0"},
        {"other-aid", "reuse B000", ChannelOperation::REUSABLE, u"B000", 0, "10003 4 0 0"},
        {"exclusive-busy", "exclusive ISD-R", ChannelOperation::EXCLUSIVE, u"", 0, "10001 4 0 0"},
        {"empty-aid", "reuse empty", ChannelOperation::REUSABLE, u"", 0, "10005 4 0 0"},
        {"still-owned", "reuse A000 after conflicts", ChannelOperation::REUSABLE, u"A000", 0, "0 4 7 0"},
    };
    BehaviorTrace trace(side);
    std::string history;
    for (const auto &step : steps) {
        history += std::string(history.empty() ? "" : " > ") + step.simInput_;
        trace.Check("OpenChannel", step.simName_, history, step.simExpected_, run(step));
    }
    trace.Publish(0, 0x9ad5d4cd6583174dULL);
}
} // namespace SimGuard
#endif // SIM_TEST_EUICC_CHANNEL_COMPATIBILITY_SCENARIO_H
