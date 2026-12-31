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
 * Phone book guard decision view (P4.1-T01). The view encodes the Legacy query validation and the
 * FDN update precondition measured by the RealPhonebookWrite characterization: the query returns
 * the absent-card code before any read, rejects an unknown phone book type without any read, and
 * reads PBR for an ADN query on a UICC card (the fixed EF otherwise); the FDN update requires a
 * PIN2. The record-index bounds of the write path stay a source-confirmed boundary because the
 * Legacy cache cannot be filled on the assembled graph.
 */
#ifndef MULTISIM_CARD_PHONEBOOK_SIM_PHONEBOOK_GUARD_VIEW_H
#define MULTISIM_CARD_PHONEBOOK_SIM_PHONEBOOK_GUARD_VIEW_H

#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief Phone book types in the Legacy DiallingNumbersInfo numbering. */
enum class SimPhonebookType { SIM_ADN = 1, SIM_FDN = 2, SIM_SDN = 3, SIM_UNKNOWN = 0 };

/** @brief Legacy return codes for the phone book paths (telephony_errors.h numbering). */
inline constexpr int32_t SIM_PB_SUCCESS = 0;
inline constexpr int32_t SIM_PB_ERR_ARGUMENT_INVALID = 83886082;   // 0x5000002
inline constexpr int32_t SIM_PB_ERR_NO_SIM_CARD = 83886104;        // 0x5000018
inline constexpr int32_t SIM_PB_ERR_LOCAL_PTR_NULL = 83886089;     // 0x5000009

/** @brief Legacy elementary files for the phone book (sim_constant.h). */
inline constexpr int32_t SIM_PB_FILE_PBR = 0x4F30;
inline constexpr int32_t SIM_PB_FILE_ADN = 0x6F3A;
inline constexpr int32_t SIM_PB_FILE_FDN = 0x6F3B;

/** @brief Encodes the Legacy phone book guard decisions. */
class SimPhonebookGuardView {
public:
    SimPhonebookGuardView() = default;

    /**
     * @brief Validates a phone book query the way the Legacy manager does, in its order.
     * @param[in] cacheReady False when the dialling numbers cache is absent.
     * @param[in] cardPresent True when a card is present.
     * @param[in] type The phone book type.
     * @return The Legacy return code (0 when the query may proceed).
     */
    static int32_t CheckQuery(bool cacheReady, bool cardPresent, SimPhonebookType type);

    /**
     * @brief Maps a phone book type to the file the query reads.
     * @param[in] type The phone book type.
     * @param[in] uiccCard True for a UICC card, whose ADN query reads PBR.
     * @return The elementary file id, or 0 for an unknown type.
     */
    static int32_t QueryFileId(SimPhonebookType type, bool uiccCard);

    /**
     * @brief Validates the update parameter the way the Legacy manager does.
     * @param[in] type The phone book type.
     * @param[in] pin2 The PIN2 supplied with the update.
     * @return True when the update may proceed.
     */
    static bool CheckUpdateParam(SimPhonebookType type, const std::u16string &pin2);
};
} // namespace OHOS::Telephony::MultiSim
#endif
