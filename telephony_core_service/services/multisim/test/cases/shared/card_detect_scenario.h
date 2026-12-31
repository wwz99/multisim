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
 * Shared card file detect scenario for Legacy and Target (P4.5-T02). Both sides replay the four
 * save decisions measured on the assembled graph: an absent ICCID is rejected before the provider,
 * an unknown card is inserted with its detect columns, a known card is updated in place, and an
 * unreachable provider makes the existence lookup return nothing so the save takes the insert
 * path. The rows keep the result next to the write the provider would see.
 */
#ifndef SIM_TEST_CARD_DETECT_SCENARIO_H
#define SIM_TEST_CARD_DETECT_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief One card file detect case; the Legacy and Target drivers replay the decision. */
struct CardDetectCase {
    const char *simName_;
    const char *simExpected_;
};

/** @brief The detect columns the measured rows write, in the Legacy bucket order. */
inline constexpr const char *CARD_DETECT_COLUMNS = "card_id=detecticcid1,icc_id=detecticcid1,is_esim=0,lsi=0,mnc_len=2,phy_card=1,sim_label_index=2,";

/** @brief Legacy-measured rows; expectations are frozen from the assembled graph probe. */
inline constexpr CardDetectCase kCardDetectRows[] = {
    {"save-empty-iccid", "stage=save-empty-iccid ret=83886082 writes="},
    {"save-new-card-insert", "stage=save-new-card-insert ret=0 writes=insert:card_id=detecticcid1,icc_id=detecticcid1,is_esim=0,lsi=0,mnc_len=2,phy_card=1,sim_label_index=2,"},
    {"save-known-card-update", "stage=save-known-card-update ret=0 writes=update:hit:card_id=detecticcid1,icc_id=detecticcid1,is_esim=0,lsi=0,mnc_len=2,phy_card=1,sim_label_index=2,"},
    {"save-provider-absent", "stage=save-provider-absent ret=0 writes=insert:card_id=detecticcid1,icc_id=detecticcid1,is_esim=0,lsi=0,mnc_len=2,phy_card=1,sim_label_index=2,"},
};

/** @brief Source label of the card detect rows; backend_capabilities row_sources binds it. */
inline constexpr const char *CARD_DETECT_ROW_SOURCE = "ObserveCardDetect";
/** @brief Digest of the reviewed card detect rows. */
inline constexpr uint64_t CARD_DETECT_INPUTS = 0x95C2C89D3F31FFEBULL;

/**
 * @brief Runs the shared card file detect trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Runs one case and returns the caller-visible row body.
 */
template<class Act>
void ExerciseCardDetect(BehaviorSide side, Act act)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &item : kCardDetectRows) {
        operations += std::string(operations.empty() ? "" : " > ") + item.simName_;
        const std::string output = act(item);
        trace.Check(CARD_DETECT_ROW_SOURCE, item.simName_, operations, item.simExpected_, output);
    }
    trace.Publish(0, CARD_DETECT_INPUTS);
}
} // namespace SimGuard
#endif
