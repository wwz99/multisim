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
 * Shared perso unlock and authentication scenario for Legacy and Target (P2.3-T02). The rows
 * replay one UnlockSimLock reply and one SimAuthentication reply each: the perso incorrect
 * reply maps to UNLOCK_INCORRECT with the reply remain under an outer success, the success
 * maps to UNLOCK_OK, and the authentication passthrough preserves sw1, sw2 and the response
 * bytes with the handle return code.
 */
#ifndef SIM_TEST_PERSO_AUTH_SCENARIO_H
#define SIM_TEST_PERSO_AUTH_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One perso/auth case; the Legacy and Target drivers replay the reply. */
struct PersoCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr PersoCase kPersoRows[] = {
    {"simlock-incorrect", "stage=simlock-incorrect ret=0 result=-1 remain=3"},
    {"simlock-ok", "stage=simlock-ok ret=0 result=0 remain=0"},
    {"auth-sw", "stage=auth-sw ret=0 sw1=144 sw2=0 resp=aabb"},
};

/** @brief Source label of the perso rows; backend_capabilities row_sources binds it. */
inline constexpr const char *PERSO_AUTH_ROW_SOURCE = "ObservePersoAuthUnlock";
/** @brief Digest of the reviewed perso rows. */
inline constexpr uint64_t PERSO_AUTH_INPUTS = 0xFCDFA91F6B0BB73BULL;

/**
 * @brief Runs the shared perso unlock trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExercisePersoAuth(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kPersoRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(PERSO_AUTH_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, PERSO_AUTH_INPUTS);
}
} // namespace SimGuard
#endif
