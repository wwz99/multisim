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
 * SMS storage access decision view (P4.2-T01). The view encodes the Legacy access decisions
 * measured by the RealSmsStorage characterization: without the SMS controller, add, update and
 * delete return the null-pointer code before any card read and the read returns an empty list
 * without touching the card; with the controller, each write delegates to the controller and the
 * read selects EF_SMS once. The view records the decision and the card read it implies; it does
 * not read or write the card.
 */
#ifndef MULTISIM_CARD_SMS_STORAGE_SIM_SMS_ACCESS_VIEW_H
#define MULTISIM_CARD_SMS_STORAGE_SIM_SMS_ACCESS_VIEW_H

#include <cstdint>
#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief Legacy SMS storage result codes (telephony_errors.h numbering). */
inline constexpr int32_t SIM_SMS_SUCCESS = 0;
inline constexpr int32_t SIM_SMS_ERR_LOCAL_PTR_NULL = 83886087; // 0x500000F

/** @brief Legacy EF_SMS (sim_constant.h). */
inline constexpr int32_t SIM_SMS_FILE_SMS = 0x6F3C;

/** @brief One SMS storage access decision: the result and the card read it implies. */
struct SimSmsAccess {
    /** @brief The caller-visible result code (writes) or the record count (reads). */
    int32_t simResult_ = SIM_SMS_ERR_LOCAL_PTR_NULL;
    /** @brief True for a read decision, where simResult_ holds the record count. */
    bool simIsRead_ = false;
    /** @brief The elementary file the decision selects, or 0 when nothing is read. */
    int32_t simSelectedEf_ = 0;
};

/** @brief Encodes the Legacy SMS storage access decisions. */
class SimSmsAccessView {
public:
    SimSmsAccessView() = default;

    /**
     * @brief Decides one write access (add, update or delete).
     * @param[in] hasController True when the manager owns its controller.
     * @return The decision: the null-pointer code without a controller, a delegation otherwise.
     */
    static SimSmsAccess Write(bool hasController);

    /**
     * @brief Decides the read access.
     * @param[in] hasController True when the manager owns its controller.
     * @param[in] fileControllerReady True when the file manager exposes a file controller.
     * @param[in] recordsOnCard The records the card read yields (0 for an empty or failing card).
     * @return The decision: an empty list without a controller, otherwise the EF_SMS read and its count.
     */
    static SimSmsAccess Read(bool hasController, bool fileControllerReady, int32_t recordsOnCard);
};
} // namespace OHOS::Telephony::MultiSim
#endif
