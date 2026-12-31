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
 * PBR stage decision view (P4.1-T02). The view encodes the Legacy stage machine measured by the
 * RealPbrStages characterization: a PBR record is decoded into the elementary files it names
 * (ADN, EXT1, ANR, IAP) through its TYPE1/TYPE2/TYPE3 TLV containers, the first stage selects ADN
 * only when both ADN and EXT1 are present, and after the ADN result the next stage selects ANR
 * when the record names it (IAP follows only for a TYPE2 ANR). The view records which file each
 * stage would read; it does not read the card.
 */
#ifndef MULTISIM_CARD_PHONEBOOK_SIM_PBR_STAGE_VIEW_H
#define MULTISIM_CARD_PHONEBOOK_SIM_PBR_STAGE_VIEW_H

#include <cstdint>
#include <string>
#include <vector>

namespace OHOS::Telephony::MultiSim {
/** @brief PBR TLV container tags (3GPP TS 31.102 4.4.2.1). */
inline constexpr uint8_t SIM_PBR_TYPE1 = 0xA8;
inline constexpr uint8_t SIM_PBR_TYPE2 = 0xA9;
inline constexpr uint8_t SIM_PBR_TYPE3 = 0xAA;
/** @brief PBR elementary file tags inside a container. */
inline constexpr uint8_t SIM_PBR_TAG_ADN = 0xC0;
inline constexpr uint8_t SIM_PBR_TAG_IAP = 0xC1;
inline constexpr uint8_t SIM_PBR_TAG_EXT1 = 0xC2;
inline constexpr uint8_t SIM_PBR_TAG_ANR = 0xC4;

/** @brief The elementary files one PBR record names; 0 when the record does not name the file. */
struct SimPbrFiles {
    /** @brief ADN file id, or 0. */
    int32_t simAdnEf_ = 0;
    /** @brief EXT1 file id, or 0. */
    int32_t simExt1Ef_ = 0;
    /** @brief ANR file id, or 0. */
    int32_t simAnrEf_ = 0;
    /** @brief IAP file id, or 0. */
    int32_t simIapEf_ = 0;
    /** @brief True when the ANR file sits in a TYPE2 container (IAP follows). */
    bool simAnrType2_ = false;
};

/** @brief The stage the machine selects next. */
enum class SimPbrStage {
    /** @brief The record is unusable: nothing is read. */
    SIM_PBR_SKIP = 0,
    /** @brief Read the ADN file. */
    SIM_PBR_READ_ADN = 1,
    /** @brief Read the ANR file after the ADN result. */
    SIM_PBR_READ_ANR = 2,
    /** @brief Read the IAP file after a TYPE2 ANR. */
    SIM_PBR_READ_IAP = 3,
    /** @brief The record's stages are complete. */
    SIM_PBR_DONE = 4,
};

/** @brief Decodes PBR records and selects the stage the Legacy machine would run. */
class SimPbrStageView {
public:
    SimPbrStageView() = default;

    /**
     * @brief Decodes one PBR record (hex text) into the files it names.
     * @param[in] record The PBR record as hex text.
     * @return The named files; an erased or unparseable record yields an empty result.
     */
    static SimPbrFiles ParseRecord(const std::string &record);

    /**
     * @brief The first stage after the PBR read: ADN only when both ADN and EXT1 are present.
     * @param[in] files The decoded record.
     * @return SIM_PBR_READ_ADN or SIM_PBR_SKIP.
     */
    static SimPbrStage FirstStage(const SimPbrFiles &files);

    /**
     * @brief The stage after the ADN result: ANR when named, then IAP for a TYPE2 ANR.
     * @param[in] files The decoded record.
     * @param[in] adnStageDone True once the ADN stage result arrived.
     * @return The next stage.
     */
    static SimPbrStage NextStage(const SimPbrFiles &files, bool adnStageDone);

    /**
     * @brief The load success flag the Legacy service reports for the record.
     * @param[in] files The decoded record.
     * @return True when the record drove a stage (ADN present with EXT1).
     */
    static bool LoadSuccess(const SimPbrFiles &files);
};
} // namespace OHOS::Telephony::MultiSim
#endif
