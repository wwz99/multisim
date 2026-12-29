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

/*
 * IMSI reply decision view (P2.6-T02). The view encodes the Legacy IMSI reply decisions
 * measured by the RealImsiReload characterization: a valid value updates the record, the
 * country code and the loaded-ready notification in the Legacy order, while an empty value
 * arms the delayed reload exactly once per round. The dispatcher wiring is an explicit input
 * because the characterized Legacy graph leaves the armed timer event undispatched; the
 * request count therefore follows the observed wiring, not the armed intent alone.
 */
#ifndef MULTISIM_CARD_RECORDS_SIM_IMSI_RELOAD_VIEW_H
#define MULTISIM_CARD_RECORDS_SIM_IMSI_RELOAD_VIEW_H

#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief One IMSI reply decision: what the session does next and how many requests it costs. */
struct SimImsiDecision {
    /** @brief "notify" for a valid value, "retry-delayed" for the first empty reply, "silent" after. */
    std::string simAction_;
    /** @brief Number of RIL requests the decision adds (0 or 1). */
    int simRequestDelta_ = 0;
    /** @brief True when the loaded-ready notification path runs (valid values only). */
    bool simNotifyReady_ = false;
    /** @brief True when the country code save runs (valid values only). */
    bool simSaveCountry_ = false;
};

/** @brief Encodes the Legacy IMSI reply decisions and the observed request accounting. */
class SimImsiReloadView {
public:
    SimImsiReloadView() = default;

    /**
     * @brief Decides one IMSI reply: valid values notify in the Legacy order, empty values arm
     *     the delayed reload once per round, and a repeated empty reply stays silent.
     * @param[in] value IMSI digits carried by the reply, possibly empty.
     * @param[in] hasReloaded True when this round already armed the delayed reload.
     */
    static SimImsiDecision OnImsiReply(const std::string &value, bool hasReloaded);

    /**
     * @brief Counts the RIL requests for one reply under the dispatcher wiring: the armed
     *     delayed reload only costs a request when the timer event is actually dispatched.
     * @param[in] decision The reply decision.
     * @param[in] reloadDispatched True when the armed timer event reaches the handler.
     */
    static int RequestCount(const SimImsiDecision &decision, bool reloadDispatched);
};
} // namespace OHOS::Telephony::MultiSim
#endif
