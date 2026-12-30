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
 * Shared phone book guard scenario for Legacy and Target (P4.1-T01). Both sides replay four
 * decisions measured on the assembled graph: the query validation against card presence and the
 * phone book type, the file the query reads (PBR for a UICC card, the fixed EF otherwise), and the
 * FDN update precondition on PIN2. The rows compare the return code and the card reads triggered.
 */
#ifndef SIM_TEST_PHONEBOOK_GUARD_SCENARIO_H
#define SIM_TEST_PHONEBOOK_GUARD_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One phone book guard case; the Legacy and Target drivers replay the decision. */
struct PhonebookCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr PhonebookCase kPhonebookRows[] = {
    {"query-absent-card", "stage=query-absent-card ret=83886104 rows=0 ril="},
    {"query-invalid-type", "stage=query-invalid-type ret=83886082 rows=0 ril="},
    {"query-valid-type", "stage=query-valid-type ret=0 rows=0 ril=20272:192 20272:192 "},
    {"fdn-without-pin2", "stage=fdn-without-pin2 ret=83886082 rows=0 ril=28475:192 "},
};

/** @brief Source label of the phone book rows; backend_capabilities row_sources binds it. */
inline constexpr const char *PHONEBOOK_GUARD_ROW_SOURCE = "ObservePhonebookWrite";
/** @brief Digest of the reviewed phone book rows. */
inline constexpr uint64_t PHONEBOOK_GUARD_INPUTS = 0x20BFA29E1AB124FCULL;

/**
 * @brief Runs the shared phone book guard trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExercisePhonebookGuard(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kPhonebookRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(PHONEBOOK_GUARD_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, PHONEBOOK_GUARD_INPUTS);
}
} // namespace SimGuard
#endif
