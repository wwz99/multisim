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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACCOUNT_TYPES_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACCOUNT_TYPES_H

#include <cstddef>
#include <cstdint>
#include "infrastructure/sim_identity.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Selects the active-location or historical/all-record account projection. */
enum class SimAccountReadView { Current, Historical };
/**
 * @brief Bit mask for independently valid account reload columns.
 * ReloadPosition carries the Provider slot and its profile data (eSIM type and operator).
 */
enum SimAccountReloadColumn : uint8_t {
    ReloadName = 1 << 0, ReloadNumber = 1 << 1, ReloadActive = 1 << 2,
    ReloadLabel = 1 << 3, ReloadIms = 1 << 4, ReloadPosition = 1 << 5,
    ReloadAllFields = (1 << 6) - 1
};
/** @brief Number of columns in ReloadAllFields. */
inline constexpr size_t RELOAD_COLUMNS = 6;
/** @brief Correlates a store load with its read view, attempt, and runtime epoch. */
struct SimAccountLoadRequest {
    SimAccountReadView simView_;
    uint64_t simLoadAttempt_;
    SimRuntimeEpoch simEpoch_ {};
    bool operator==(const SimAccountLoadRequest &other) const
    { return simView_ == other.simView_ && simLoadAttempt_ == other.simLoadAttempt_ && simEpoch_ == other.simEpoch_; }
};
/** @brief Describes the provider image position and covered data dimensions. */
struct SimAccountLoadImage {
    SimAccountLoadRequest simSample_;
    SimStorePosition simPosition_;
    uint8_t simCoveredFields_;
    bool simCoversMembership_;
    bool simCoversRoles_;
};
/**
 * @brief Independently advanced revisions for mutable account fields.
 *
 * A change to one field does not invalidate operations on unrelated fields.
 */
struct SimAccountFieldRevisions {
    uint64_t simName_ {0};
    uint64_t simNumber_ {0};
    uint64_t simActive_ {0};
    uint64_t simLabel_ {0};
    uint64_t simImsPreference_ {0};
    uint64_t simPosition_ {0};
    bool operator==(const SimAccountFieldRevisions &other) const
    {
        return simName_ == other.simName_ && simNumber_ == other.simNumber_ && simActive_ == other.simActive_ &&
            simLabel_ == other.simLabel_ && simImsPreference_ == other.simImsPreference_ &&
            simPosition_ == other.simPosition_;
    }
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACCOUNT_TYPES_H
