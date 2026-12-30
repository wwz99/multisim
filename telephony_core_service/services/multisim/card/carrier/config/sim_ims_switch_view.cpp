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

#include "card/carrier/config/sim_ims_switch_view.h"

namespace OHOS::Telephony::MultiSim {
bool SimImsSwitchView::SlotHasWriteRight(int32_t slotId, int32_t cacheSize)
{
    // The Legacy resolver indexes the account cache: a slot at or beyond its size has no ICCID.
    return slotId >= 0 && slotId < cacheSize;
}

SimImsSwitch SimImsSwitchView::Save(int32_t slotId, int32_t cacheSize)
{
    SimImsSwitch decision;
    if (!SlotHasWriteRight(slotId, cacheSize)) {
        // Refused before the provider: no write leaves the controller.
        decision.simResult_ = SIM_IMS_ERROR;
        decision.simWritesProvider_ = false;
        return decision;
    }
    decision.simResult_ = 0;
    decision.simWritesProvider_ = true;
    return decision;
}

SimImsSwitch SimImsSwitchView::Query(int32_t slotId, int32_t cacheSize, int32_t storedValue)
{
    SimImsSwitch decision;
    if (!SlotHasWriteRight(slotId, cacheSize)) {
        decision.simResult_ = SIM_IMS_ERROR;
        decision.simValue_ = SIM_IMS_UNKNOWN;
        return decision;
    }
    decision.simResult_ = 0;
    decision.simValue_ = storedValue;
    return decision;
}

int SimImsSwitchView::ChipVolteCapToConfig(int32_t volteCapInChip)
{
    // The Legacy merger writes the config key only for an explicit off or on; unknown leaves it.
    if (volteCapInChip == 0) {
        return 0;
    }
    if (volteCapInChip == 1) {
        return 1;
    }
    return -1;
}
} // namespace OHOS::Telephony::MultiSim
