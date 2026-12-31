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
 * EONS display and SPN condition decision view (P2.6-T04). The view encodes the Legacy decisions
 * measured by the RealEonsSpn characterization: the operator name resolves through the OPL records
 * that match the PLMN and the requested LAC (or the full-range record), then indexes the PNN names
 * for the long or short form; a miss resolves empty. The SPN display condition maps the display
 * byte and the roaming flag to the display bit mask in the Legacy order.
 */
#ifndef MULTISIM_CARD_RECORDS_SIM_EONS_SPN_VIEW_H
#define MULTISIM_CARD_RECORDS_SIM_EONS_SPN_VIEW_H

#include <string>
#include <vector>

namespace OHOS::Telephony::MultiSim {
/** @brief One OPL record as the Legacy parser stores it. */
struct SimOplRecord {
    /** @brief PLMN numeric string the record covers. */
    std::string simPlmnNumeric_;
    /** @brief First LAC of the covered range; 0 with a 0xFFFE end means the full range. */
    int simLacStart_ = 0;
    /** @brief Last LAC of the covered range. */
    int simLacEnd_ = 0;
    /** @brief 1-based PNN record index the record points at. */
    int simPnnRecordId_ = 1;
};

/** @brief One PNN record's two name forms. */
struct SimPnnName {
    /** @brief Long operator name; empty when the record carries none. */
    std::string simLongName_;
    /** @brief Short operator name; empty when the record carries none. */
    std::string simShortName_;
};

/** @brief SPN display bit: show the service provider name. */
inline constexpr int SIM_SPN_DISPLAY_SPN = 0x01;
/** @brief SPN display bit: show the PLMN name. */
inline constexpr int SIM_SPN_DISPLAY_PLMN = 0x02;

/** @brief Encodes the Legacy EONS resolution and the SPN display condition. */
class SimEonsSpnView {
public:
    SimEonsSpnView() = default;

    /**
     * @brief Resolves the operator name through the OPL records and the PNN names.
     * @param[in] oplRecords The parsed OPL records in card order.
     * @param[in] pnnNames The parsed PNN names in card order.
     * @param[in] plmn The requested PLMN numeric string.
     * @param[in] lac The requested location area code.
     * @param[in] longNameRequired True for the long form, false for the short form.
     * @return The resolved name, or empty when no record matches.
     */
    static std::string ResolveEons(const std::vector<SimOplRecord> &oplRecords,
        const std::vector<SimPnnName> &pnnNames, const std::string &plmn, int lac, bool longNameRequired);

    /**
     * @brief Maps the SPN display byte and the roaming flag to the display bit mask.
     * @param[in] displayCondition The SPN display condition byte; values at or below -1 yield 0.
     * @param[in] roaming True while roaming.
     * @return The display bit mask (SPN bit 0x01, PLMN bit 0x02).
     */
    static int SpnCondition(int displayCondition, bool roaming);
};
} // namespace OHOS::Telephony::MultiSim
#endif
