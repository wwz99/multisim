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
/** @file Private same-build C++ contract for the host of the resident SIM service library. */

#ifndef OHOS_TELEPHONY_MULTISIM_ASSEMBLY_EXPORTS_SIM_SERVICE_MODULE_H
#define OHOS_TELEPHONY_MULTISIM_ASSEMBLY_EXPORTS_SIM_SERVICE_MODULE_H

#include <cstdint>
#include <memory>
#include <optional>
#include <variant>
#include <vector>
#include "infrastructure/assembly/sim_module_factory.h"
#include "infrastructure/sim_identity.h"

namespace OHOS::Telephony::MultiSim {
enum class SimPublicCardState;
enum class SimDefaultRole;
class SimAssignmentParameterPort;
class SimAssignmentRoleProviderPort;
class SimAccountMetadataProviderPort;
struct SimAssignmentView;
struct SimCardCommandEvidence;
struct SimDiscoveryCallRef;
struct SimRadioDeviceResult;
struct SimRadioProtocolRoundRecovery;
struct SimRoleProviderOperation;
struct SimTrackedParameterOperation;

/**
 * @brief Host-owned backends borrowed by the library's production Assignment Store adapter.
 *
 * The adapter retains these owners until the module releases its input ports.
 * The role provider may be absent on hosts without that backend.
 */
struct SimServiceAssignmentPorts {
    std::shared_ptr<SimAssignmentParameterPort> simParameters_;
    std::shared_ptr<SimAssignmentRoleProviderPort> simProvider_;
};

/**
 * @brief Receives verified card/radio events and handles host role requests for one SIM instance.
 *
 * This is the only interface that Core uses across the library boundary. Core keeps ownership of the shared RIL, the
 * platform services and the callback code it passes in. The library owns the account, role, card and device state
 * behind the handle. A new entry is needed only when Core calls a legacy manager method that has no entry yet. It is
 * forwarded to SimModule without other work, except that ReconcileRoleProvider accepts only Voice and SMS. Business
 * rules belong to the owner behind it.
 *
 * Callers retain the factory's shared handle for each call. The caller that owns
 * shutdown keeps this handle and the injected services, including their callback
 * code, alive until drain succeeds. The library remains loaded through final
 * release. The handle already carries the creating library's concrete deleter.
 * Assemble the inputs from sim_core_module_ports.h with the same C++ ABI and RTTI disabled.
 * Both sides report failures through the existing results. Exceptions must stay in the caller's own ELF.
 */
class SimServiceModule {
public:
    /** @brief Queries the Card Owner through the active module.
     * @param[in] slot Physical position.
     * @return Current public state or no fact when stopped, stale or unknown to the registry.
     */
    virtual std::optional<SimPublicCardState> ReadPhysicalState(SimSlotId slot) = 0;

    /**
     * @brief Opens a session for a verified card application.
     * @param[in] application Verified slot and application identity.
     * @param[in] generation Host observation generation for that application.
     * @return The admitted session or no value when the application or generation was rejected.
     */
    virtual std::optional<SimSessionRef> ObserveCardApplication(
        const SimCardApplicationTarget &application, uint64_t generation) = 0;
    /**
     * @brief Starts the EF read used for account discovery.
     * @param[in] session Current application session.
     * @return The accepted request identity or no value when the read was rejected.
     */
    virtual std::optional<SimRequestId> LoadIccid(const SimSessionRef &session) = 0;
    /**
     * @brief Routes the original EF transport evidence into Records and account discovery.
     * @param[in] evidence Original EF ticket, payload and device-end evidence.
     * @return Whether the original EF evidence was accepted. Available while draining original requests.
     */
    virtual bool AcceptIccidIoEvidence(const SimCardCommandEvidence &evidence) = 0;
    /**
     * @brief Reads the current subscription binding for a slot.
     * @param[in] slot Exact legacy slot position.
     * @return A binding snapshot or no value if the slot has no current account.
     */
    virtual std::optional<SimBindingRef> FindBinding(SimSlotId slot) const = 0;
    /**
     * @brief Selects the primary slot through the existing legacy entry.
     * @param[in] slot Requested legacy slot position.
     * @param[in] caller Verified by the injected legacy host port.
     * @return The legacy result after the original wait and completion on an asynchronous device path.
     */
    virtual int32_t SetPrimarySlotId(int32_t slot, SimLegacyCallerRef caller) = 0;
    /**
     * @brief Reads presence from the Card owner for the Core Manager.
     * @param[in] slot Configured legacy slot.
     * @param[in,out] hasCard Set to true on verified presence; otherwise preserved as in Legacy.
     * @return Legacy status, including unavailable for a stopped module or invalid slot.
     */
    virtual int32_t HasManagerSimCard(int32_t slot, bool &hasCard) = 0;
    /** @brief Forwards an external slot remap, returning the Manager's no-card error on absence. */
    virtual int32_t NotifySimSlotsMapping(int32_t slot) = 0;
    /**
     * @brief Reads the current Account activation for a Core Manager slot.
     * @param[in] slot Legacy slot position.
     * @return True if the slot has an active Account, false if absent, inactive or stopped.
     */
    virtual bool IsManagerSimActive(int32_t slot) = 0;
    /**
     * @brief Applies a trusted Manager Primary request with caller-owned preference handling.
     * @param[in] slot Requested legacy slot position.
     * @param[in] isUserSet Original Manager flag, used for Radio branch selection.
     * @return Original result from the shared Primary owner and success notification route.
     */
    virtual int32_t SetManagerPrimarySlotId(int32_t slot, bool isUserSet) = 0;
    /**
     * @brief Routes device completion for a previously admitted radio step.
     * @param[in] result Original ticket, radio result and device-end evidence.
     * @return Whether the original radio evidence was accepted. Available during drain.
     */
    virtual bool AcceptRadioDeviceResult(const SimRadioDeviceResult &result) = 0;
    /**
     * @brief Selects the default data subscription through its slot binding.
     * @param[in] slot Requested legacy slot position.
     * @param[in] caller Verified by the injected legacy host port.
     * @return The legacy Data selection result.
     */
    virtual int32_t SetDefaultCellularDataSlotId(int32_t slot, SimLegacyCallerRef caller) = 0;
    /**
     * @brief Selects the default voice subscription through its slot binding.
     * @param[in] slot Requested legacy slot position.
     * @param[in] caller Verified by the injected legacy host port.
     * @return The legacy Voice selection result.
     */
    virtual int32_t SetDefaultVoiceSlotId(int32_t slot, SimLegacyCallerRef caller) = 0;
    /**
     * @brief Selects the default SMS subscription through its slot binding.
     * @param[in] slot Requested legacy slot position.
     * @param[in] caller Verified by the injected legacy host port.
     * @return The legacy SMS selection result.
     */
    virtual int32_t SetDefaultSmsSlotId(int32_t slot, SimLegacyCallerRef caller) = 0;
    /**
     * @brief Reads the primary and default role projection.
     * @return A value snapshot of the currently published role assignments.
     */
    virtual SimAssignmentView ReadAssignment() const = 0;
    /**
     * @brief Reads the current binding's IMS preference through the existing Account query.
     * @param[in] slot Legacy slot position to resolve.
     * @param[out] preference The Provider value or -1 for an unknown value once Account is reached.
     *                        Preserved if the slot or the module call is rejected before the Account query.
     * @return The legacy query result. A valid binding can return success with an unknown Provider value.
     * @retval -1 Account did not find a queryable current binding, or the host port is absent.
     */
    virtual int32_t QueryImsSwitch(int32_t slot, int32_t &preference) = 0;
    // Keep the original-effect routes available when the host receives evidence after Stop.
    /**
     * @brief Settles discovery using the original Account Store correlation.
     * @param[in] original Discovery identity supplied to the host Account Store.
     * @return Whether Topology accepted reconciliation.
     */
    virtual bool ReconcileDiscovery(SimDiscoveryCallRef original) = 0;
    /**
     * @brief Reconciles an outstanding Primary parameter projection.
     * @param[in] operation Exact tracked write captured by the parameter backend.
     * @return Whether Assignment accepted the evidence. Other steps may remain outstanding.
     */
    virtual bool ReconcilePrimaryParameter(const SimTrackedParameterOperation &operation) = 0;
    /**
     * @brief Reconciles an outstanding default Data parameter write.
     * @param[in] operation Exact Data parameter operation captured by the backend.
     * @return Whether Assignment accepted the original evidence.
     */
    virtual bool ReconcileDataParameter(const SimTrackedParameterOperation &operation) = 0;
    /**
     * @brief Reconciles an outstanding Voice or SMS role Provider operation.
     * @param[in] operation Original Voice or SMS role operation captured by the Provider.
     * @return Whether Assignment accepted the original Provider evidence.
     */
    virtual bool ReconcileRoleProvider(const SimRoleProviderOperation &operation) = 0;
    /**
     * @brief Accepts device recovery evidence for the original radio protocol round.
     * @param[in] evidence Original round, device association and proof of effects.
     * @return Whether the device runtime accepted the recovery evidence.
     */
    virtual bool AcceptRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &evidence) = 0;
    /**
     * @brief Retries delivery of original radio results to the host owner scheduler.
     * @return Whether the device runtime flushed its queued deliveries.
     */
    virtual bool FlushRadioOwnerDeliveries() = 0;
    /**
     * @brief Seals new calls and verifies quiescence using the module's existing drain checks.
     * @return True only after drain completes. False requires retaining the handle and original completion routes.
     */
    virtual bool StopAcceptingAndDrain() = 0;
    /**
     * @brief Selects a role using the internal Core Manager contract.
     * @param[in] role Data, Voice or SMS.
     * @param[in] slot Legacy slot, or -1 to clear Voice/SMS.
     * @return The original Manager result and success-only account notification.
     * @pre Called by the trusted in-process Manager after the graph has initialized Manager role preferences.
     */
    virtual int32_t SetManagerDefaultRole(SimDefaultRole role, int32_t slot) = 0;
    /**
     * @brief Reads the effective legacy slot, including the single-slot Manager shortcut.
     * @param[in] role Data, Voice or SMS.
     * @return Effective slot, -1 when unset, or the closed-entry error.
     */
    virtual int32_t GetManagerDefaultRoleSlot(SimDefaultRole role) = 0;
    /**
     * @brief Returns the legacy subscription ID associated with the actual role slot.
     * @param[in] role Data, Voice or SMS.
     * @param[out] simId Legacy identity, or -1 on a successful absent Voice/SMS read. Preserved on failure.
     * @return The original Manager result.
     */
    virtual int32_t GetManagerDefaultRoleSimId(SimDefaultRole role, int32_t &simId) = 0;
    /**
     * @brief Routes a validated Core manual request to the priority admission path.
     * @param[in] slot Requested legacy slot.
     * @return The mapped synchronous Primary result or the legacy unavailable error.
     * @pre Use a matching private Host SO; Core has already validated the call and handled the preference write.
     * @note This may wait for an in-flight automatic request; do not invoke from the Radio owner thread.
     */
    virtual int32_t SetManualManagerPrimarySlotId(int32_t slot) = 0;

    /** @brief Clears a known slot through Account admission and both Provider views. */
    virtual bool ForgetSlotAccounts(SimSlotId slot) = 0;
protected:
    /** @brief Constructs the base of an instance created by the SIM shared library. */
    SimServiceModule() = default;
    /** @brief Releases the base only through the library-owned implementation. */
    ~SimServiceModule() = default;

private:
    SimServiceModule(const SimServiceModule &) = delete;
    SimServiceModule &operator=(const SimServiceModule &) = delete;
};

using SimServiceModuleHandle = std::shared_ptr<SimServiceModule>;
using SimServiceModuleCreationResult = std::variant<SimServiceModuleHandle, SimModuleInitFailure>;

/** @brief Host startup snapshots consumed during single-instance factory initialization. */
struct SimServiceStartup {
    std::vector<SimSlotDescriptor> simSlots_;
    SimLegacyCapacityMeasures simCapacity_;
    const std::vector<SimConfirmedSlotAccount> &simAccounts_; // Borrowed only for the factory call.
    // When supplied, the library wraps the discovery Store with its metadata adapter.
    std::shared_ptr<SimAccountMetadataProviderPort> simMetadataProvider_ {};
};

/**
 * @brief Creates a host-consumable SIM instance with the production Assignment Store adapter.
 * @param[in] simPorts Existing graph input ports. Leave the Assignment Store empty for library-owned assembly.
 * @param[in] simAssignmentPorts Required parameter backend and optional role provider, retained by the graph.
 * @param[in] simStartup Slot/capacity snapshots and borrowed confirmed account seeds for this call.
 * @return A matching shared handle, or the existing factory's failed initialization stage and result.
 * @retval SimModuleInitFailure Missing parameters or a prebound store fail at BindHostPorts after catalog validation.
 * @note Use the same C++ toolchain and standard library ABI on both sides. Keep the SO loaded through final release.
 * @see SimServiceModule::StopAcceptingAndDrain
 */
[[gnu::visibility("default")]] SimServiceModuleCreationResult CreateSimServiceModule(
    SimCoreModulePorts simPorts, SimServiceAssignmentPorts simAssignmentPorts, SimServiceStartup simStartup);
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSEMBLY_EXPORTS_SIM_SERVICE_MODULE_H
