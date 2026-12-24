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
/** @file Startup inputs and host dependencies for a single factory-created SIM instance. */

#ifndef OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_CORE_MODULE_PORTS_H
#define OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_CORE_MODULE_PORTS_H

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>
#include "account/account_registry.h"
#include "account/account_store.h"
#include "device/resource/activation_capacity_admission.h"
#include "device/resource/resource_barrier.h"
#include "infrastructure/sim_identity.h"

namespace OHOS::Telephony::MultiSim {
enum class SimPhysicalIccStatus;
enum class SimPhysicalCardType;
struct SimStepRef;
/** Terminal device evidence, with no status on transport failure. */
using SimStatusReply = std::function<void(std::optional<SimPhysicalIccStatus>, SimPhysicalCardType)>;
class SimAssignmentStore;
class SimAssignmentOutputPort;
class SimLegacyIntCompletionPort;
class SimRadioPlatformPort;
class SimRetrySchedulerPort;
class SimRadioOwnerDispatchPort;
class SimLegacyPrimaryHostPort;
class SimLegacyNumberHostPort;
class SimMsisdnPlatformPort;
class SimEfIoPort;
class SimPinIoPort;
class SimLegacyPinHostPort;
class SimLegacyPrimaryWaitPort;

/** @brief Confirmed role columns from the same startup Provider view as the seeded accounts. */
struct SimManagerRolePreferences {
    std::optional<SimSubscriptionId> simVoice_;
    std::optional<SimSubscriptionId> simSms_;
};

/**
 * @brief Dependency bundle used to assemble one isolated SIM Target object graph.
 *
 * Required ports are validated by CreateCoreSimModule. Startup adapters are instance-dedicated except for host-owned
 * platform services, which remain borrowed. The bundle does not transfer public Core/RIL shutdown responsibility.
 */
struct SimCoreModulePorts {
    std::shared_ptr<SimAccountStore> simAccountStore_;
    std::shared_ptr<SimAssignmentStore> simAssignmentStore_;
    std::shared_ptr<SimAssignmentOutputPort> simOutput_;
    std::shared_ptr<SimLegacyIntCompletionPort> simCompletion_;
    std::shared_ptr<SimRadioPlatformPort> simRadio_;
    std::shared_ptr<SimRetrySchedulerPort> simScheduler_;
    std::shared_ptr<SimRadioOwnerDispatchPort> simOwnerDispatch_;
    std::function<std::optional<SimInitialRecoveryEvidence>(const SimResourceKey &, SimRuntimeEpoch)>
        simInitialEvidence_;
    std::shared_ptr<SimLegacyPrimaryHostPort> simPrimaryHost_ {};
    std::shared_ptr<SimLegacyNumberHostPort> simNumberHost_ {};
    std::shared_ptr<SimMsisdnPlatformPort> simMsisdn_ {};
    std::shared_ptr<SimEfIoPort> simEfIo_ {};
    std::shared_ptr<SimPinIoPort> simPinIo_ {};
    std::shared_ptr<SimLegacyPinHostPort> simPinHost_ {};
    std::shared_ptr<SimLegacyPrimaryWaitPort> simPrimaryWait_ {};
    // Presence requests initialization of the internal Core Manager role contract.
    std::optional<SimManagerRolePreferences> simManagerRolePreferences_ {};
    /** Nonblocking independent GetSimStatus. Return false without issuing when concurrent reads are unsafe.
     * True requires retaining the reply and delivering terminal evidence at actual device end, including failure.
     * Copy the borrowed origin before returning if the transport needs it for later correlation.
     */
    std::function<bool(const SimStepRef &, SimSlotId, SimStatusReply)> simGetSimStatus_ {};
    /** Host activation capability. No value keeps capability unknown, so Device admits no activation. */
    std::optional<SimActivationCapability> simActivationCapability_ {};
    /**
     * Startup activation occupancy for the module epoch. Required when a capability is installed; creation fails
     * without it rather than assuming that no endpoint is active.
     */
    std::function<std::optional<SimActivationInitialEvidence>(SimRuntimeEpoch)> simActivationOccupancy_ {};
    /** @brief Reads current SIM-switch, card capabilities, and removal facts from the host's Device backend. */
    std::function<std::optional<SimLegacyAccountSlotFacts>(SimSlotId)> simReadLegacyAccountSlotFacts_ {};
    /** Explicit group for test transports that only model an indivisible command. */
    std::vector<SimResourceKey> simPrimaryResources_ {};
    /**
     * Confirmed ESIMLSICFG slot to physical card port for this epoch. Each port key includes its card
     * identity and matches that card's I/O key. SIMSLOT modem routes come from Radio independently.
     */
    std::map<SimSlotId, SimResourceKey> simCardPorts_ {};
};

/** @brief Startup-confirmed card application and Account snapshot used only during module seeding. */
struct SimConfirmedSlotAccount {
    SimCardApplicationTarget simApplication_;
    uint64_t simGeneration_;
    SimAccountRecord simAccount_;
    SimAccountDiscoveryStoreResult simStored_;
};

} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_CORE_MODULE_PORTS_H
