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

#include "card/phonebook/sim_phonebook_guard_view.h"

namespace OHOS::Telephony::MultiSim {
int32_t SimPhonebookGuardView::CheckQuery(bool cacheReady, bool cardPresent, SimPhonebookType type)
{
    // The Legacy order: cache, card, type; each rejection returns before any card read.
    if (!cacheReady) {
        return SIM_PB_ERR_LOCAL_PTR_NULL;
    }
    if (!cardPresent) {
        return SIM_PB_ERR_NO_SIM_CARD;
    }
    if (type == SimPhonebookType::SIM_UNKNOWN) {
        return SIM_PB_ERR_ARGUMENT_INVALID;
    }
    return SIM_PB_SUCCESS;
}

int32_t SimPhonebookGuardView::QueryFileId(SimPhonebookType type, bool uiccCard)
{
    switch (type) {
        case SimPhonebookType::SIM_ADN:
            // A UICC card keeps its phone book behind PBR; the write path stays fixed to EF_ADN (LD-21).
            return uiccCard ? SIM_PB_FILE_PBR : SIM_PB_FILE_ADN;
        case SimPhonebookType::SIM_FDN:
            return SIM_PB_FILE_FDN;
        case SimPhonebookType::SIM_SDN:
            return SIM_PB_FILE_ADN; // the Legacy mapping resolves SDN through the ADN file id
        default:
            return 0;
    }
}

bool SimPhonebookGuardView::CheckUpdateParam(SimPhonebookType type, const std::u16string &pin2)
{
    // Only the FDN update carries a PIN2 requirement; other types pass the parameter check.
    return type != SimPhonebookType::SIM_FDN || !pin2.empty();
}
} // namespace OHOS::Telephony::MultiSim
