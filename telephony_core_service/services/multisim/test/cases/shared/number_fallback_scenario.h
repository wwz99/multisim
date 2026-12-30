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
 * Shared number fallback scenario for Legacy and Target (P1.4-T01). Both rows replay one
 * GetShowNumber read under the characterized wiring: the library value reaches the read through
 * the account cache, and an empty provider leaves the observed error return with an empty value;
 * the card-number read with the async DB write-back stays at the coverage boundary.
 */
#ifndef SIM_TEST_NUMBER_FALLBACK_SCENARIO_H
#define SIM_TEST_NUMBER_FALLBACK_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One number fallback case; the Legacy and Target drivers replay the read. */
struct NumberCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr NumberCase kNumberRows[] = {
    {"library-cache", "stage=library-cache branch=value ret=0 value=555123"},
    {"provider-empty", "stage=provider-empty branch=empty ret=83886087 value="},
    {"set-fail", "stage=set-fail branch=set ret=83886080 value=460012345678901"},
};

/** @brief Source label of the number rows; backend_capabilities row_sources binds it. */
inline constexpr const char *NUMBER_FALLBACK_ROW_SOURCE = "ObserveNumberFallback";
/** @brief Digest of the reviewed number rows. */
inline constexpr uint64_t NUMBER_FALLBACK_INPUTS = 0xD3D12D5A5820174FULL;

/**
 * @brief Runs the shared number fallback trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseNumberFallback(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kNumberRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(NUMBER_FALLBACK_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, NUMBER_FALLBACK_INPUTS);
}
} // namespace SimGuard
#endif
