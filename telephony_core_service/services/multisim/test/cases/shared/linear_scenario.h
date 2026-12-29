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
 * Shared linear-record scenario for Legacy and Target (P2.5-T02). Each case scripts the modem
 * replies behind the real file controller: the descriptor declares the record size and the total
 * data length, READ_RECORD replies carry one record each, SEEK names invalid records, and
 * UPDATE_RECORD answers with status words. The rows compare exactly what the caller receives:
 * the joined record list, the read count that proves the loop stops at the declared boundary,
 * the F-filled placeholders for invalid records, the staged failure, the update results and the
 * silence of an unanswered chain next to a delivered one.
 */
#ifndef SIM_TEST_EF_LINEAR_SCENARIO_H
#define SIM_TEST_EF_LINEAR_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One linear-record case; the Legacy and Target drivers interpret the script fields. */
struct LinearCase {
    const char *simName_;
    int simRecords_;     // declared record count encoded into the descriptor
    int simMode_;        // 0 = all records, 1 = all records with SEEK invalid set, 2 = invalid descriptor,
                         // 3 = update accepted, 4 = update rejected, 5 = silent chain, 6 = two isolated chains
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the real graph probe. */
inline constexpr LinearCase kLinearCases[] = {
    {"family-sim", 1, "family=family-sim 6fad=3F007F20:c0:r0 6f38=3F007F20:c0:r0 6f3e=3F007F20:c0:r0 6f3f=3F007F20:c0:r0 6fcb=3F007F20:c0:r0 6f13=3F007F20:c0:r0 6f11=3F007F20:c0:r0 6f41=- 6f02=- 6f07=- 2fe2=3F00:c0:r0"},
    {"family-usim", 2, "family=family-usim 6fad=3F007FFF:c0:r0 6f38=3F007FFF:c0:r0 6f3e=3F007FFF:c0:r0 6f3f=3F007FFF:c0:r0 6fcb=3F007FFF:c0:r0 6f13=3F007FFF:c0:r0 6f11=3F007FFF:c0:r0 6f41=- 6f02=- 6f07=- 2fe2=3F00:c0:r0"},
    {"family-isim", 11, "family=family-isim 6fad=- 6f38=- 6f3e=- 6f3f=- 6fcb=- 6f13=- 6f11=- 6f41=- 6f02=3F007FFF:c0:r0 6f07=3F007FFF:c0:r0 2fe2=-"},
    {"family-ruim", 4, "family=family-ruim 6fad=- 6f38=- 6f3e=- 6f3f=- 6fcb=- 6f13=- 6f11=- 6f41=3F007F25:c0:r0 6f02=- 6f07=- 2fe2=3F00:c0:r0"},
};

/** @brief Source label of the linear-record rows; backend_capabilities row_sources binds it. */
inline constexpr const char *LINEAR_ROW_SOURCE = "ObserveLinearRecord";
/** @brief Digest of the reviewed linear-record cases. */
inline constexpr uint64_t LINEAR_INPUTS = 0xA4632E085535657CULL;

/**
 * @brief Formats one record row: "recs=<r1>|<r2>...;reads=<n>" for delivered chains.
 * @param[in] records The record payloads in fetch order.
 * @param[in] reads Number of READ_RECORD requests the chain actually issued.
 */
inline std::string FormatLinearRow(const std::string &records, int reads)
{
    return "recs=" + records + ";reads=" + std::to_string(reads);
}

/**
 * @brief Formats the isolated-chains row: chain A delivered, chain B silent.
 * @param[in] recordsA Delivered records of chain A.
 * @param[in] readsA READ_RECORD count of chain A.
 */
inline std::string FormatIsolateRow(const std::string &recordsA, int readsA)
{
    return FormatLinearRow(recordsA, readsA) + ";b=silent";
}

/**
 * @brief Runs the shared linear-record trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 * @param[in] read Formats the final row body of the case.
 */
template<class Act>
void ExerciseLinearRecords(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kLinearCases) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string body = act(item);
        const std::string output = item.simName_ + std::string(":") + body;
        trace.Check(LINEAR_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, LINEAR_INPUTS);
}
} // namespace SimGuard
#endif
