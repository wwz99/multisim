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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ADAPTERS_ACTIVATION_HOOK_ADAPTER_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ADAPTERS_ACTIVATION_HOOK_ADAPTER_H

#include <functional>
#include <utility>
#include "account/activation/activation_runtime_port.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Executes vendor hooks at the legacy nodes selected by the activation owner.
 *
 * A hook return is not device completion and does not accept any Account fact. The account owner clears the progress
 * flag itself at the original node. The adapter neither changes the hook ABI nor decides the business result.
 *
 * @note The host owns symbol resolution and keeps the library and captured targets alive through drain.
 */
class SimActivationHookAdapter final : public SimActivationHookPort {
public:
    // Both optional EXT symbols take the legacy integer slot and state. An empty callable is a missing symbol.
    using SimHook = std::function<void(int32_t, int32_t)>;

    /**
     * @brief Takes the host callables for synchronous use on the activation thread.
     * @param[in] subState Optional UpdateSubState function.
     * @param[in] activeComplete Optional SetActiveSim function used on ordinary success.
     */
    explicit SimActivationHookAdapter(SimHook subState = {}, SimHook activeComplete = {})
        : simSubState_(std::move(subState)), simActiveComplete_(std::move(activeComplete))
    {}

    /** @brief Invokes UpdateSubState before Account clears progress. @see SimActivationHookPort */
    void ApplyLegacySubStateHook(SimSlotId slot, bool enable) override
    {
        if (simSubState_) {
            simSubState_(slot.simLegacySlotId_, static_cast<int32_t>(enable));
        }
    }

    /** @brief Invokes the ordinary completion symbol before Manager notifications. @see SimActivationHookPort */
    void ApplyLegacyActiveCompleteHook(SimSlotId slot, bool enable) override
    {
        if (simActiveComplete_) {
            simActiveComplete_(slot.simLegacySlotId_, static_cast<int32_t>(enable));
        }
    }

private:
    const SimHook simSubState_;
    const SimHook simActiveComplete_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ADAPTERS_ACTIVATION_HOOK_ADAPTER_H
