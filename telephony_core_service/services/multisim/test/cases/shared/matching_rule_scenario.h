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
 * Shared operator matching rule scenario for Legacy and Target (P4.5-T01). Both sides replay the
 * six rule decisions measured on the production matchers: ICCID and IMSI rules are regular
 * expressions that reject an absent card value, the SPN rule accepts an absent SPN only through
 * the explicit "null" rule, and the GID1 prefix rule hits on a prefix. The rows record the
 * missing-field semantics and the hit/miss decisions the OpKey lookup applies to every rule row.
 */
#ifndef SIM_TEST_MATCHING_RULE_SCENARIO_H
#define SIM_TEST_MATCHING_RULE_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One matching rule case; the Legacy and Target drivers replay the decision. */
struct MatchingRuleCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the production matchers. */
inline constexpr MatchingRuleCase kMatchingRuleRows[] = {
    {"iccid-regex-hit", "stage=iccid-regex-hit match=1"},
    {"iccid-regex-miss", "stage=iccid-regex-miss match=0"},
    {"imsi-absent-rejected", "stage=imsi-absent-rejected match=0"},
    {"spn-null-rule-accepts-absent", "stage=spn-null-rule-accepts-absent match=1"},
    {"spn-absent-rejected", "stage=spn-absent-rejected match=0"},
    {"gid1-prefix-hit", "stage=gid1-prefix-hit match=1"},
};

/** @brief Source label of the matching rule rows; backend_capabilities row_sources binds it. */
inline constexpr const char *MATCHING_RULE_ROW_SOURCE = "ObserveMatchingRule";
/** @brief Digest of the reviewed matching rule rows. */
inline constexpr uint64_t MATCHING_RULE_INPUTS = 0x84779A2FF1BE3F90ULL;

/**
 * @brief Runs the shared matching rule trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseMatchingRule(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kMatchingRuleRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(MATCHING_RULE_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, MATCHING_RULE_INPUTS);
}
} // namespace SimGuard
#endif
