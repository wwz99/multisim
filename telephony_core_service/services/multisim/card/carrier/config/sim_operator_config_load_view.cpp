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

#include "card/carrier/config/sim_operator_config_load_view.h"

namespace OHOS::Telephony::MultiSim {
SimOperatorConfigLoad SimOperatorConfigLoadView::Resolve(const SimOperatorConfigHost &host)
{
    SimOperatorConfigLoad decision;
    // The Legacy order: file manager, memory cache, config file, custom system, then failure.
    if (!host.simHasFileManager_) {
        decision.simResult_ = SIM_OPC_ERR_LOCAL_PTR_NULL;
        decision.simKeys_ = 0;
        return decision;
    }
    if (host.simMemoryKeys_ > 0) {
        decision.simResult_ = SIM_OPC_SUCCESS;
        decision.simKeys_ = host.simMemoryKeys_;
        return decision;
    }
    if (host.simConfigFilePresent_ || host.simCustomSystemPresent_) {
        decision.simResult_ = SIM_OPC_SUCCESS;
        decision.simKeys_ = 1;
        return decision;
    }
    decision.simResult_ = SIM_OPC_ERR_CONF_NOT_EXIT;
    decision.simKeys_ = 0;
    return decision;
}

SimOperatorConfigLoad SimOperatorConfigLoadView::Update(const SimOperatorConfigHost &host)
{
    // The update clears the memory cache before it reloads, so only the host sources decide.
    SimOperatorConfigHost cleared = host;
    cleared.simMemoryKeys_ = 0;
    return Resolve(cleared);
}

bool SimOperatorConfigLoadView::ClearTouchesEverySlot()
{
    // The Legacy clear wipes the shared file cache directory, so every slot reloads afterwards.
    return true;
}
} // namespace OHOS::Telephony::MultiSim
