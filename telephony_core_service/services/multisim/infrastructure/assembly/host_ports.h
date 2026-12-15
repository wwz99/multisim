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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSEMBLY_HOST_PORTS_H
#define OHOS_TELEPHONY_MULTISIM_ASSEMBLY_HOST_PORTS_H

#include <memory>
#include "infrastructure/compatibility/api/legacy_boundary_ports.h"
#include "account/number/number_query_host_port.h"

namespace OHOS::Telephony { class ITelRilManager; class ISimManager; class IEsimManager; }
namespace OHOS::Telephony::MultiSim {
/**
 * @brief Host dependencies borrowed by the SIM-private factory during assembly.
 *
 * Core owns shared RIL creation and registration. Original network-search, IMS, and other consumers continue to use
 * that same instance, so SIM retains only a reference and neither initializes nor stops the host-owned RIL.
 * Process-wide singletons (vendor extension wrapper, system events, IMS and satellite clients) also stay defined in
 * Core or their original library. Compiling a second copy into the SIM library would split their state.
 *
 * @note The borrowed ports and their callback code must stay alive until the SIM module has drained. A new host
 *       dependency gets its own narrow port; this bundle is not a general host context.
 */
struct SimHostPorts {
    // Shared ownership keeps the host RIL alive; the SIM module never owns RIL shutdown.
    std::shared_ptr<ITelRilManager> simSharedRil_;
    SimLegacyIngressPort &simLegacyIngress_;
    SimCallbackHostPort &simCallbacks_;
    SimNumberQueryHostPort &simNumberQuery_;
};
/** @brief Publishes initialized legacy managers to Core without exposing Target internals. */
class SimServicePublicationPort {
public:
    virtual ~SimServicePublicationPort() = default;
    /**
     * @brief Publishes the already-initialized eSIM manager at the original host sequence point.
     * @param[in] euicc Host object that completed the original initialization path.
     */
    virtual void PublishInitializedEuicc(const std::shared_ptr<IEsimManager> &euicc) = 0;
    /**
     * @brief Publishes the already-initialized SIM manager at the original host sequence point.
     * @param[in] sim Host object that completed the original initialization path.
     */
    virtual void PublishInitializedSim(const std::shared_ptr<ISimManager> &sim) = 0;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSEMBLY_HOST_PORTS_H
