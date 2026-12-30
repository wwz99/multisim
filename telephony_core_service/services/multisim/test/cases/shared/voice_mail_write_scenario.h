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
 * Shared voice mail write scenario for Legacy and Target (P2.6-T03). Both sides replay three
 * update decisions through the same read caches: the MWIS count update reaches the card carrying
 * the original cached record while the caller sees success, so the modified byte array never
 * reaches the card; the CFIS forwarding write and the absent-cache count produce no update and a
 * false result under the delivered caches.
 */
#ifndef SIM_TEST_VOICE_MAIL_WRITE_SCENARIO_H
#define SIM_TEST_VOICE_MAIL_WRITE_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One voice mail write case; the Legacy and Target drivers replay the decision. */
struct VoiceMailCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr VoiceMailCase kVoiceMailRows[] = {
    {"mwis-count", "stage=mwis-count done=1 writes=1 written=0103"},
    {"cfis-forwarding", "stage=cfis-forwarding done=0 writes=0 written="},
    {"mwis-no-cache", "stage=mwis-no-cache done=0 writes=0 written="},
};

/** @brief Source label of the voice mail rows; backend_capabilities row_sources binds it. */
inline constexpr const char *VOICE_MAIL_WRITE_ROW_SOURCE = "ObserveVoiceMailWrite";
/** @brief Digest of the reviewed voice mail rows. */
inline constexpr uint64_t VOICE_MAIL_WRITE_INPUTS = 0x62C9614B8CD85A21ULL;

/**
 * @brief Runs the shared voice mail write trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseVoiceMailWrite(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kVoiceMailRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(VOICE_MAIL_WRITE_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, VOICE_MAIL_WRITE_INPUTS);
}
} // namespace SimGuard
#endif
