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

#include "card/carrier/matching/sim_card_detect_view.h"

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief Builds the detect column bucket the Legacy manager writes, in its order. */
std::string Columns(const SimCardDetectData &data)
{
    // The Legacy bucket: card_id and icc_id carry the ICCID, is_esim is always 0 for a physical
    // card, and sim_label_index is the physical card index plus one.
    return "card_id=" + data.simIccid_ + ",icc_id=" + data.simIccid_ + ",is_esim=0,lsi=" + std::to_string(data.simLsi_) +
        ",mnc_len=" + std::to_string(data.simMncLen_) + ",phy_card=" + std::to_string(data.simPhyCard_) +
        ",sim_label_index=" + std::to_string(data.simPhyCard_ + 1) + ",";
}
} // namespace

SimCardDetectSave SimCardDetectView::Save(const SimCardDetectData &data, bool knownOnProvider, bool providerReachable)
{
    SimCardDetectSave decision;
    // An absent ICCID never reaches the provider.
    if (data.simIccid_.empty()) {
        decision.simResult_ = SIM_DETECT_ERR_ARGUMENT_INVALID;
        decision.simPath_ = SimDetectPath::SIM_DETECT_REJECT;
        return decision;
    }
    // The existence lookup decides; an unreachable provider counts as "not known".
    const bool known = providerReachable && knownOnProvider;
    decision.simResult_ = SIM_DETECT_SUCCESS;
    decision.simPath_ = known ? SimDetectPath::SIM_DETECT_UPDATE : SimDetectPath::SIM_DETECT_INSERT;
    decision.simWrites_ = std::string(known ? "update:hit:" : "insert:") + Columns(data);
    return decision;
}
} // namespace OHOS::Telephony::MultiSim
