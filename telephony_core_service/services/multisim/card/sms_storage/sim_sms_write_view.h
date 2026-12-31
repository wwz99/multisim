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
 * SMS record write decision view (P4.2-T02). The view encodes the Legacy write decisions measured
 * by the RealSmsWrite characterization: the controller hands every record index to the card
 * unchanged (no range check, so an out-of-range index reaches the card), a rejecting card or a
 * reply timeout turns the write into the update failure, and an accepting card yields success.
 * The full-card case shares the rejecting branch because the Legacy controller holds no capacity
 * of its own. The view records the request the card would see; it does not write the card.
 */
#ifndef MULTISIM_CARD_SMS_STORAGE_SIM_SMS_WRITE_VIEW_H
#define MULTISIM_CARD_SMS_STORAGE_SIM_SMS_WRITE_VIEW_H

#include <cstdint>
#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief Legacy SMS write result codes. */
inline constexpr int32_t SIM_SMS_WRITE_SUCCESS = 0;
inline constexpr int32_t SIM_SMS_WRITE_UPDATE_FAILED = 84344834; // CORE_ERR_SIM_CARD_UPDATE_FAILED (0x5050018)

/** @brief The SMS record write kinds in the Legacy controller. */
enum class SimSmsWriteKind {
    /** @brief Add a record (the card assigns the index). */
    SIM_SMS_ADD = 0,
    /** @brief Update a record at an index. */
    SIM_SMS_UPDATE = 1,
    /** @brief Delete a record at an index. */
    SIM_SMS_DELETE = 2,
};

/** @brief One SMS record write decision: the caller result and the request the card sees. */
struct SimSmsWrite {
    /** @brief The caller-visible result code. */
    int32_t simResult_ = SIM_SMS_WRITE_UPDATE_FAILED;
    /** @brief The request label the card sees ("add", "update" or "delete"). */
    std::string simRequest_;
    /** @brief The record index the card sees, passed through unchanged (-1 when none). */
    int32_t simIndex_ = -1;
};

/** @brief Encodes the Legacy SMS record write decisions. */
class SimSmsWriteView {
public:
    SimSmsWriteView() = default;

    /**
     * @brief Decides one record write.
     * @param[in] kind The write kind.
     * @param[in] index The record index the caller supplied (ignored for an add, which carries 0).
     * @param[in] cardAccepts True when the card accepts the request (or answers at all).
     * @return The decision: the index passes through unchanged; a rejecting card yields the failure.
     */
    static SimSmsWrite Write(SimSmsWriteKind kind, int32_t index, bool cardAccepts);
};
} // namespace OHOS::Telephony::MultiSim
#endif
