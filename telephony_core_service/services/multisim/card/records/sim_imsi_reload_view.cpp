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

#include "card/records/sim_imsi_reload_view.h"

namespace OHOS::Telephony::MultiSim {
SimImsiDecision SimImsiReloadView::OnImsiReply(const std::string &value, bool hasReloaded)
{
    SimImsiDecision decision;
    if (!value.empty()) {
        decision.simAction_ = "notify";
        decision.simNotifyReady_ = true;
        decision.simSaveCountry_ = true;
        return decision;
    }
    if (hasReloaded) {
        decision.simAction_ = "silent";
        return decision;
    }
    decision.simAction_ = "retry-delayed";
    decision.simRequestDelta_ = 1;
    return decision;
}

int SimImsiReloadView::RequestCount(const SimImsiDecision &decision, bool reloadDispatched)
{
    const int reply = 1;
    return reply + (decision.simRequestDelta_ > 0 && reloadDispatched ? 1 : 0);
}
} // namespace OHOS::Telephony::MultiSim
