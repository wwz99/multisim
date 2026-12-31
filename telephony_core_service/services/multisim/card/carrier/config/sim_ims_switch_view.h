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
 * IMS switch decision view (P4.4-T02). The view encodes the Legacy write boundary measured by the
 * RealImsSwitch characterization: the IMS switch save and query resolve the slot's ICCID through
 * the account cache first, so a slot outside the cache (an out-of-range slot, or the loaded slot
 * while the cache is empty) is refused with TELEPHONY_ERROR and the unknown value before any
 * provider access; a cached slot delegates the write and the read to the provider. The chip
 * capability half merges a system parameter into the config keys; the view records that mapping
 * too. The view touches no provider and no parameter.
 */
#ifndef MULTISIM_CARD_CARRIER_CONFIG_SIM_IMS_SWITCH_VIEW_H
#define MULTISIM_CARD_CARRIER_CONFIG_SIM_IMS_SWITCH_VIEW_H

#include <cstdint>
#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief Legacy IMS switch result codes. */
inline constexpr int32_t SIM_IMS_ERROR = -1;
/** @brief Legacy IMS switch unknown value. */
inline constexpr int32_t SIM_IMS_UNKNOWN = -1;

/** @brief One IMS switch decision: the caller result, the value read and the provider write. */
struct SimImsSwitch {
    /** @brief The caller-visible result code. */
    int32_t simResult_ = SIM_IMS_ERROR;
    /** @brief The switch value a query yields (SIM_IMS_UNKNOWN when refused). */
    int32_t simValue_ = SIM_IMS_UNKNOWN;
    /** @brief True when the decision reaches the provider. */
    bool simWritesProvider_ = false;
};

/** @brief Encodes the Legacy IMS switch decisions. */
class SimImsSwitchView {
public:
    SimImsSwitchView() = default;

    /**
     * @brief The account write boundary: a slot resolves only inside the account cache.
     * @param[in] slotId The slot the caller addressed.
     * @param[in] cacheSize The number of cached accounts.
     * @return True when the slot resolves to a cached ICCID.
     */
    static bool SlotHasWriteRight(int32_t slotId, int32_t cacheSize);

    /**
     * @brief Decides a save.
     * @param[in] slotId The slot the caller addressed.
     * @param[in] cacheSize The number of cached accounts.
     * @return The decision: refused before the provider, or delegated.
     */
    static SimImsSwitch Save(int32_t slotId, int32_t cacheSize);

    /**
     * @brief Decides a query.
     * @param[in] slotId The slot the caller addressed.
     * @param[in] cacheSize The number of cached accounts.
     * @param[in] storedValue The value the provider holds for the cached slot.
     * @return The decision: refused with the unknown value, or the stored value.
     */
    static SimImsSwitch Query(int32_t slotId, int32_t cacheSize, int32_t storedValue);

    /**
     * @brief Maps the chip VoLTE capability parameter into the config key the Legacy merger writes.
     * @param[in] volteCapInChip The chip parameter (-1 unknown, 0 off, 1 on).
     * @return The bool the "volte_supported_bool" key receives, or -1 when the parameter is unknown.
     */
    static int ChipVolteCapToConfig(int32_t volteCapInChip);
};
} // namespace OHOS::Telephony::MultiSim
#endif
