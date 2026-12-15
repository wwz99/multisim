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
/** @file Wires ordinary activation to borrowed Account, Role Assignment, runtime, and completion ports. */

#include "account/activation/activate_sim_use_case.h"

#include "account/legacy_entry.h"

namespace OHOS::Telephony::MultiSim {
SimRequestId StartLegacyOrdinaryActivation(SimActivateUseCase &entry, const SimActivateCommand &command)
{
    return entry.StartOrdinaryActivation(command);
}

SimActivateUseCase::SimActivateUseCase(SimTopologyService &topology, SimActivationAssignmentPort &assignment,
    SimActivationRuntimePort &runtime, SimActivationHookPort &hooks, SimLegacyIntCompletionPort &completion,
    SimRuntimeEpoch epoch)
    : simTopologyService_(topology),
      simAssignmentService_(assignment),
      simRuntimePort_(runtime),
      simHooks_(hooks),
      simCompletionPort_(completion),
      simRuntimeOperationStore_(epoch, SimRequestOwner::Activation)
{}

/*
 * StartOrdinaryActivation and AcceptDeviceResult have no executable definition here.
 * Account owns activation progress and active projections. Assignment owns conflict
 * admission and recheck. A legacy bounded wait grants no device execution lease.
 * Completion must carry the original step and sent Card session. Preserve the legacy ordering
 * of cache, hooks, Provider writes and notification, including partial effects on failure.
 * A caller result does not release an outstanding device conflict. Assignment settles the
 * original lease using termination evidence or retains it for reconciliation.
 */
} // namespace OHOS::Telephony::MultiSim
