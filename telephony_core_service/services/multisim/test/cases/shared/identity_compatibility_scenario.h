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

#ifndef OHOS_TELEPHONY_MULTISIM_TEST_IDENTITY_COMPATIBILITY_SCENARIO_H
#define OHOS_TELEPHONY_MULTISIM_TEST_IDENTITY_COMPATIBILITY_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
// The low 16 bits also form a positive ID, making narrowing observable in both lookup directions.
inline constexpr int32_t SPARSE_ACCOUNT_ID = 100003;

/**
 * @brief Checks that the active account key alone identifies its slot, including after lookup failures.
 * @param[in] side Backend supplying the observed results.
 * @param[in] read Synchronous GetSlotId call with the original signed input.
 */
template<class Read>
void CheckSparseSlotLookup(BehaviorSide side, const Read &read)
{
    BehaviorTrace trace(side);
    trace.Check("GetSlotId", "sparse", "simId=100003 active=100003@1", "1", std::to_string(read(SPARSE_ACCOUNT_ID)));
    trace.Check("GetSlotId", "slot-as-account", "simId=1 active=100003@1", "-1", std::to_string(read(1)));
    trace.Check("GetSlotId", "truncated", "simId=34467 active=100003@1", "-1", std::to_string(read(34467)));
    trace.Check("GetSlotId", "negative-id", "simId=-1 active=100003@1", "-1", std::to_string(read(-1)));
    trace.Check("GetSlotId", "sparse-again", "simId=100003 active=100003@1", "1",
        std::to_string(read(SPARSE_ACCOUNT_ID)));
    trace.Publish(0, 0x60F33A0E708ED335ULL);
}

/**
 * @brief Checks signed slot failures and the full provider ID before and after rejected queries.
 * @param[in] side Backend supplying the observed results.
 * @param[in] read Synchronous GetSimId call with the original signed input.
 */
template<class Read>
void CheckSignedSlotLookup(BehaviorSide side, const Read &read)
{
    BehaviorTrace trace(side);
    trace.Check("GetSimId", "loaded", "slotId=1 active=100003@1", "100003", std::to_string(read(1)));
    trace.Check("GetSimId", "negative", "slotId=-1 active=100003@1", "-1", std::to_string(read(-1)));
    trace.Check("GetSimId", "min-slot", "slotId=-2147483648 active=100003@1", "-1", std::to_string(read(INT32_MIN)));
    trace.Check("GetSimId", "empty", "slotId=0 active=100003@1", "-1", std::to_string(read(0)));
    trace.Check("GetSimId", "past-end", "slotId=99 active=100003@1", "-1", std::to_string(read(99)));
    trace.Check("GetSimId", "loaded-again", "slotId=1 active=100003@1", "100003", std::to_string(read(1)));
    trace.Publish(0, 0x9A3EFC11D994DFD5ULL);
}

/**
 * @brief Checks independent caller projections and pass-through of vendor counts and errors.
 * @param[in] side Backend supplying the observed results.
 * @param[in] read Synchronous GetRealSimCount call with raw count and third-slot permission.
 */
template<class Read>
void CheckVisibleCount(BehaviorSide side, const Read &read)
{
    BehaviorTrace trace(side);
    constexpr bool MAY_ACCESS_THIRD_SLOT = true;
    trace.Check("GetRealSimCount", "ordinary", "raw=3 allowed=0", "2", std::to_string(read(3, !MAY_ACCESS_THIRD_SLOT)));
    trace.Check("GetRealSimCount", "privileged", "raw=3 allowed=1", "3",
        std::to_string(read(3, MAY_ACCESS_THIRD_SLOT)));
    trace.Check("GetRealSimCount", "ordinary-again", "raw=3 allowed=0", "2",
        std::to_string(read(3, !MAY_ACCESS_THIRD_SLOT)));
    trace.Check("GetRealSimCount", "zero", "raw=0 allowed=0", "0", std::to_string(read(0, !MAY_ACCESS_THIRD_SLOT)));
    trace.Check("GetRealSimCount", "dual", "raw=2 allowed=0", "2", std::to_string(read(2, !MAY_ACCESS_THIRD_SLOT)));
    trace.Check("GetRealSimCount", "vendor", "raw=5 allowed=0", "5", std::to_string(read(5, !MAY_ACCESS_THIRD_SLOT)));
    trace.Check("GetRealSimCount", "error", "raw=-31 allowed=0", "-31",
        std::to_string(read(-31, !MAY_ACCESS_THIRD_SLOT)));
    trace.Publish(0, 0xE6E7F745E0DC2502ULL);
}
} // namespace SimGuard

#endif // OHOS_TELEPHONY_MULTISIM_TEST_IDENTITY_COMPATIBILITY_SCENARIO_H
