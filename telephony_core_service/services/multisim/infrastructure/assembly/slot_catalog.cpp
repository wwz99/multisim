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

#include "infrastructure/assembly/slot_catalog.h"
#include <utility>

namespace OHOS::Telephony::MultiSim {
SimSlotCatalog::SimSlotCatalog(std::vector<SimSlotDescriptor> slots, SimLegacyCapacityMeasures capacities)
    : simSlots_(std::move(slots)), simCapacities_(std::move(capacities)) {}

const SimSlotDescriptor *SimSlotCatalog::Find(SimSlotId slot) const
{
    for (const auto &entry : simSlots_) {
        if (entry.simSlot_ == slot) {
            return &entry;
        }
    }
    return nullptr; // The host does not offer this slot. Never fall back to slot 0 or modem 0.
}

bool SimSlotCatalog::IsLegacySingleSlotConfiguration() const
{
    return simCapacities_.simConfigured_ == 1u;
}
} // namespace OHOS::Telephony::MultiSim
