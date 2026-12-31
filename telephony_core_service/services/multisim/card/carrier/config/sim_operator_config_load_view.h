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
 * Operator config load decision view (P4.4-T01). The view encodes the Legacy load decisions
 * measured by the RealOperatorConfig characterization: without a file manager the read returns the
 * null-pointer code; with a file manager the read serves the memory cache when it holds keys and
 * otherwise resolves the config file, then the custom system, and fails with the operator-config
 * error when the host carries neither. The update clears the memory cache before reloading, and
 * the cache clear wipes the shared file cache every slot relies on. The view records the decision;
 * it reads no file and contacts no provider.
 */
#ifndef MULTISIM_CARD_CARRIER_CONFIG_SIM_OPERATOR_CONFIG_LOAD_VIEW_H
#define MULTISIM_CARD_CARRIER_CONFIG_SIM_OPERATOR_CONFIG_LOAD_VIEW_H

#include <cstdint>
#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief Legacy operator config result codes. */
inline constexpr int32_t SIM_OPC_SUCCESS = 0;
inline constexpr int32_t SIM_OPC_ERR_LOCAL_PTR_NULL = 83886087;      // 0x500000F
inline constexpr int32_t SIM_OPC_ERR_CONF_NOT_EXIT = 84344836;       // CORE_ERR_OPERATOR_CONF_NOT_EXIT (0x5050014)

/** @brief The host sources the Legacy loader consults, in its order. */
struct SimOperatorConfigHost {
    /** @brief True when a SimFileManager backs the cache. */
    bool simHasFileManager_ = false;
    /** @brief True when the operator config file for the card exists on the host. */
    bool simConfigFilePresent_ = false;
    /** @brief True when the custom system carries an operator config for the card. */
    bool simCustomSystemPresent_ = false;
    /** @brief Keys the memory cache holds before the read. */
    int32_t simMemoryKeys_ = 0;
};

/** @brief One operator config load decision: the caller result and the key count. */
struct SimOperatorConfigLoad {
    /** @brief The caller-visible result code. */
    int32_t simResult_ = SIM_OPC_ERR_CONF_NOT_EXIT;
    /** @brief Keys the caller receives. */
    int32_t simKeys_ = 0;
};

/** @brief Encodes the Legacy operator config load decisions. */
class SimOperatorConfigLoadView {
public:
    SimOperatorConfigLoadView() = default;

    /**
     * @brief Resolves a read the way the Legacy cache does, in its order.
     * @param[in] host The host sources and the memory cache state.
     * @return The decision: memory hit, file hit, custom-system hit, or the failure code.
     */
    static SimOperatorConfigLoad Resolve(const SimOperatorConfigHost &host);

    /**
     * @brief The update path: the memory cache is cleared before the read, so a memory hit is impossible.
     * @param[in] host The host sources; the memory keys are ignored.
     * @return The decision after the forced reload.
     */
    static SimOperatorConfigLoad Update(const SimOperatorConfigHost &host);

    /**
     * @brief The cache clear effect: the shared file cache is wiped for every slot.
     * @return True, because the Legacy clear has no slot boundary for the file cache.
     */
    static bool ClearTouchesEverySlot();
};
} // namespace OHOS::Telephony::MultiSim
#endif
