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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_MODULE_FACTORY_H
#define OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_MODULE_FACTORY_H

#include <memory>
#include <variant>
#include "infrastructure/assembly/slot_catalog.h"
#include "infrastructure/assembly/host_ports.h"
#include "infrastructure/assembly/manager_publication.h"
namespace OHOS::Telephony::MultiSim {
class SimModule;
struct SimExistingBindings;
struct SimCoreModulePorts;
struct SimConfirmedSlotAccount;

using SimCoreModuleHandle = std::shared_ptr<SimModule>;

/** @brief Delete function paired with the module's private destructor and factory-friend ownership. */
struct SimModuleDeleter { void operator()(SimModule *module) const; };
using SimModuleHandle = std::unique_ptr<SimModule, SimModuleDeleter>;
/**
 * @brief Reports the initialization milestone that failed and the corresponding legacy result observation.
 */
struct SimModuleInitFailure {
    /** @brief Ordered factory/attachment stages used for diagnostic attribution. */
    enum class Stage {
        ValidateCatalog, BindExistingRuntime, BindHostPorts, RegisterCallbacks,
        CreateLegacyObjects, InitializeEuicc, PublishEuicc, InitializeSim, PublishSim,
        AllocateCore, InitializeResources, SeedAccount
    };
    Stage simStage_;
    int32_t simLegacyResult_;
};
/** @brief Shared-owner creation result: a complete module graph or a precise initialization failure. */
using SimCoreModuleCreationResult = std::variant<SimCoreModuleHandle, SimModuleInitFailure>;
/**
 * @brief Constructs and validates one complete Target module object graph.
 *
 * A process must hold only one graph. The role reservations, the account cache and the resource barrier each assume
 * that they are the only instance: a second graph would own a second copy of all three and could send commands to the
 * modem that the first one believes to be reserved.
 *
 * @param[in] ports Required/optional host and platform ports; required pointers must all be present.
 * @param[in] catalog Immutable host-authored sparse slot view.
 * @param[in] accounts Startup-confirmed sessions/accounts to seed after resource recovery.
 * @return First usable shared handle only after all required bindings, resource evidence, and seeds succeed; otherwise
 *         the exact failed initialization stage.
 * @note The module uses shared ownership because asynchronous call frames and pending effects may retain it.
 */
SimCoreModuleCreationResult CreateCoreSimModule(SimCoreModulePorts ports,
    std::shared_ptr<const SimSlotCatalog> catalog, const std::vector<SimConfirmedSlotAccount> &accounts);

using SimModuleCreationResult = std::variant<SimModuleHandle, SimModuleInitFailure>;
/**
 * @brief Planned same-SO attachment boundary for migrating an existing legacy host.
 * @note This entry has no definition here. Attaching to a host graph requires exclusive assembly of that graph.
 */
SimModuleCreationResult AttachSimModuleToExisting(SimHostPorts host, std::shared_ptr<const SimSlotCatalog> catalog,
    SimRuntimeEpoch epoch, const SimExistingBindings &existing);
/** @brief Legacy startup inputs preserved when the owned-services factory is attached. */
struct SimLegacyStartup {
    int32_t simOriginalSlotCount_;
    bool simEuiccFeatureEnabled_;
};
/**
 * @brief Owns the SIM and eSIM manager objects created for one legacy startup sequence.
 *
 * The managers retain their concrete implementation control blocks. Interface pointers are never independently
 * deleted, and the publication record preserves the exact host-published ownership identity.
 */
class SimOwnedServices final {
public:
    /** @return Owned initialized SIM manager object. */
    const std::shared_ptr<ISimManager> &Sim() const { return sim_; }
    /** @return Owned initialized eSIM manager object, or no object for a product without eSIM. */
    const std::shared_ptr<IEsimManager> &Euicc() const { return simEuicc_; }
    /** @return Legacy eSIM-before-SIM initialization/publication sequence record. */
    const SimManagerPublicationSequence &Publication() const { return simPublication_; }
private:
    friend struct OwnedSimServicesFactoryAccess;
    friend struct SimOwnedServicesDeleter;
    explicit SimOwnedServices(bool hasEuicc) : simPublication_(hasEuicc) {}
    ~SimOwnedServices() = default;
    // The creator builds both control blocks from the concrete type, because the legacy manager interfaces have no
    // virtual destructor that could be deleted through.
    std::shared_ptr<ISimManager> sim_;
    std::shared_ptr<IEsimManager> simEuicc_;
    // Keeps each original OnInit result and the control block the host published, without promoting false to a failure.
    SimManagerPublicationSequence simPublication_;
};
/** @brief Delete function paired with the private destructor of the owned-service aggregate. */
struct SimOwnedServicesDeleter { void operator()(SimOwnedServices *services) const; };
using SimOwnedServicesHandle = std::unique_ptr<SimOwnedServices, SimOwnedServicesDeleter>;
using SimOwnedServicesCreationResult = std::variant<SimOwnedServicesHandle, SimModuleInitFailure>;
/**
 * @brief Planned factory for the original eSIM initialization/publication followed by SIM initialization/publication.
 *
 * It keeps the legacy order: create and initialize eSIM, let Core publish it, then do the same for SIM. Network search
 * and CMI objects stay with Core.
 *
 * @note This entry has no definition yet. A legacy false `OnInit` observation is recorded but is not promoted to a new
 *       hard factory failure.
 * @warning The library stays loaded for the process lifetime. Unloading it would additionally require the Core ports,
 *          every shared handle and all callback code to have drained; Core releases the shared RIL last.
 */
SimOwnedServicesCreationResult CreateOwnedSimServices(SimHostPorts host, const SimLegacyStartup &startup,
    SimServicePublicationPort &publication);
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_MODULE_FACTORY_H
