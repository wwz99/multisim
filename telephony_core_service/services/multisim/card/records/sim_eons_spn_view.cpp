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

#include "card/records/sim_eons_spn_view.h"

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief The full-range LAC end that matches any LAC when the start is 0. */
constexpr int kFullRangeLacEnd = 0xFFFE;
/** @brief Legacy SPN invalid marker: display conditions at or below this value display nothing. */
constexpr int kSpnInvalid = -1;
/** @brief Legacy SPN_COND: the roaming bit that keeps the SPN name displayed. */
constexpr int kSpnCond = 2;
/** @brief Legacy SPN_COND_PLMN: the home bit that adds the PLMN name. */
constexpr int kSpnCondPlmn = 1;
} // namespace

std::string SimEonsSpnView::ResolveEons(const std::vector<SimOplRecord> &oplRecords,
    const std::vector<SimPnnName> &pnnNames, const std::string &plmn, int lac, bool longNameRequired)
{
    // The Legacy resolver starts at index 1, so an empty OPL list resolves the first PNN name.
    int pnnIndex = 1;
    for (const auto &opl : oplRecords) {
        pnnIndex = -1;
        const bool fullRange = opl.simLacStart_ == 0 && opl.simLacEnd_ == kFullRangeLacEnd;
        const bool inRange = opl.simLacStart_ <= lac && opl.simLacEnd_ >= lac;
        if (plmn == opl.simPlmnNumeric_ && (fullRange || inRange)) {
            pnnIndex = opl.simPnnRecordId_;
            break;
        }
    }
    if (pnnIndex < 1 || pnnIndex > static_cast<int>(pnnNames.size())) {
        return "";
    }
    return longNameRequired ? pnnNames.at(pnnIndex - 1).simLongName_ : pnnNames.at(pnnIndex - 1).simShortName_;
}

int SimEonsSpnView::SpnCondition(int displayCondition, bool roaming)
{
    int condition = 0;
    if (displayCondition <= kSpnInvalid) {
        return condition;
    }
    if (roaming) {
        condition = SIM_SPN_DISPLAY_PLMN;
        if ((displayCondition & kSpnCond) == 0) {
            condition |= SIM_SPN_DISPLAY_SPN;
        }
    } else {
        condition = SIM_SPN_DISPLAY_SPN;
        if ((displayCondition & kSpnCondPlmn) == kSpnCondPlmn) {
            condition |= SIM_SPN_DISPLAY_PLMN;
        }
    }
    return condition;
}
} // namespace OHOS::Telephony::MultiSim
