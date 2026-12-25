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

#ifndef OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_OUTPUT_ADAPTER_H
#define OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_OUTPUT_ADAPTER_H

#include "infrastructure/compatibility/api/legacy_boundary_ports.h"
#include "infrastructure/compatibility/events/account_callback_registry.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Bridges legacy compatibility output to the account registrar and callback host.
 *
 * It holds borrowed host objects and no business cache. Output errors do not trigger Target business/device retries.
 */
class SimLegacyOutputAdapter final : public SimLegacyOutputPort {
public:
    /**
     * @brief Routes completion delivery to the borrowed Target monitor and original callback host.
     * @param[in] monitor Account callback registry, kept alive for this adapter's lifetime.
     * @param[in] callbacks Original callback and waiter host, kept alive for this adapter's lifetime.
     */
    SimLegacyOutputAdapter(SimAccountCallbackRegistry &monitor, SimCallbackHostPort &callbacks)
        : simMonitor_(monitor), simCallbacks_(callbacks) {}
    /** @brief Requests the original account-changed monitor notification. */
    void NotifyOriginalAccountChanged() override { simMonitor_.NotifySimAccountChanged(); }
    /**
     * @brief Transfers a show-number result through the original retained callback route.
     * @param[in] completion Identity of the retained original callback.
     * @param[in] legacyResult Result code already mapped by the Owner.
     */
    void TransferOriginalShowNumberResult(SimCompletionId completion, int32_t legacyResult) override
    {
        simCallbacks_.TransferOriginalIntResult(completion, legacyResult);
    }
    /**
     * @brief Delivers a legacy integer through the host's original route semantics.
     * @param[in] route Route selected by the original caller.
     * @param[in] legacyResult Result code already mapped by the Owner.
     */
    void DeliverOriginalInt(const SimCompletionRoute &route, int32_t legacyResult) override
    {
        simCallbacks_.DeliverOriginalInt(route, legacyResult);
    }
private:
    SimAccountCallbackRegistry &simMonitor_;
    SimCallbackHostPort &simCallbacks_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_OUTPUT_ADAPTER_H
