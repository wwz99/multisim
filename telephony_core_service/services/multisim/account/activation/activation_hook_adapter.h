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

#include "account/activation/activation_runtime_port.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Executes vendor hooks at the legacy nodes selected by the activation owner.
 *
 * A hook return is not device completion and does not accept any Account fact. The account owner clears the progress
 * flag itself at the original node. The adapter neither changes the hook ABI nor decides the business result.
 *
 * @note The member functions are declared only; no host installs the vendor hooks through this class yet.
 */
class SimActivationHookAdapter final : public SimActivationHookPort {
public:
    /** @brief Calls the vendor hook for a changed subscription state. @see SimActivationHookPort */
    void ApplyLegacySubStateHook(SimSlotId slot, bool enable) override;
    /** @brief Calls the vendor hook at the end of an activation. @see SimActivationHookPort */
    void ApplyLegacyActiveCompleteHook(SimSlotId slot, bool enable) override;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ADAPTERS_ACTIVATION_HOOK_ADAPTER_H
