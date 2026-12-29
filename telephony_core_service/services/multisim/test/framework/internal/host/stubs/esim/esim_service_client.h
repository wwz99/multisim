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

#ifndef SIM_HOST_ESIM_SERVICE_CLIENT_H
#define SIM_HOST_ESIM_SERVICE_CLIENT_H

#include <cstdint>
#include <string>

// Preserve the Core declaration used by EsimManager for its user-preference write.
#include "core_service_sim.h"
#include "parameters.h"
#include "singleton.h"
#include "telephony_errors.h"

namespace OHOS::Telephony {
/** @brief Models the external eSIM service capability query using the scoped Host parameter service. */
class EsimServiceClient final {
public:
    /**
     * @brief Allows a fixture to advertise eSIM support for each slot independently.
     * @param[in] slotId Slot queried by the Legacy manager during initialization.
     * @return The service result that controls whether the manager creates files for this slot.
     * @retval TELEPHONY_ERR_SUCCESS The fixture explicitly enabled this slot.
     * @retval TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL No service is available for the slot.
     */
    int32_t IsSupported(int32_t slotId) const
    {
        return system::GetBoolParameter("sim.host.esim.supported." + std::to_string(slotId), false) ?
            TELEPHONY_ERR_SUCCESS : TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
};
} // namespace OHOS::Telephony

#endif // SIM_HOST_ESIM_SERVICE_CLIENT_H
