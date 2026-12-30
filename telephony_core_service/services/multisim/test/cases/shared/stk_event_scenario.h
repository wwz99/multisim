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
 * Shared STK event scenario for Legacy and Target (P4.3-T02).
 * Every row is one STK event on slot 1 while the card is absent-normalized first, and the
 * compared text is how many STK application-ready notifications (SimStkIsReady) reached the
 * modem. The extension publish path is guarded by an empty bundle name on the Legacy Host,
 * so queue, retry and publish results are source facts; the Target unit tests cover them
 * and the product evidence stays with P7.3.
 */
#ifndef SIM_TEST_STK_EVENT_SCENARIO_H
#define SIM_TEST_STK_EVENT_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief STK event step under test. */
enum class StkEventStep { SessionEnd, CardAbsent, CardPresent, Refresh, Proactive };

/** @brief One named STK event step with its Legacy-measured observation. */
struct StkEventCase {
    const char *simName_;
    StkEventStep simStep_;
    const char *simExpected_;
};

/**
 * @brief Legacy-measured steps. Slot 1 is driven to absent first, so the counter starts at
 * zero and only the re-insertion of the card raises it again.
 */
inline constexpr StkEventCase kStkEventCases[] = {
    {"session-end", StkEventStep::SessionEnd, "stkReady=0"},
    {"card-absent", StkEventStep::CardAbsent, "stkReady=0"},
    {"card-present", StkEventStep::CardPresent, "stkReady=1"},
    {"refresh", StkEventStep::Refresh, "stkReady=1"},
    {"proactive", StkEventStep::Proactive, "stkReady=1"},
};

/** @brief Source label of every row; backend_capabilities.json row_sources binds it to this scenario. */
inline constexpr const char *STK_EVENT_ROW_SOURCE = "ObserveStkEvent";
/** @brief Digest of the reviewed STK event steps (row names, inputs and states). */
inline constexpr uint64_t STK_EVENT_INPUTS = 0x154DD832BC199D6BULL;

/**
 * @brief Runs the shared STK event trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Performs one step on the real backend entry.
 * @param[in] read Returns "stkReady=N" after the step settled.
 */
template<class Act, class Read>
void ExerciseStkEvents(BehaviorSide side, Act act, Read read)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &eventCase : kStkEventCases) {
        act(eventCase.simStep_);
        operations += std::string(operations.empty() ? "" : " > ") + eventCase.simName_;
        trace.Check(STK_EVENT_ROW_SOURCE, eventCase.simName_, operations, eventCase.simExpected_, read());
    }
    trace.Publish(0, STK_EVENT_INPUTS);
}
} // namespace SimGuard
#endif