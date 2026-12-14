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
// TARGET ARCHITECTURE SKELETON / PROPOSED: 仅接入 testonly 骨架构建，尚未接入生产，未转移写权。
// Design: docs/SIM_Target_Architecture_Design_v1.2.md §5.2、§7.1、§14.2～14.3、§22.1。
// M1 core assembly; Legacy attachment and product startup remain separate.

#ifndef OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_MODULE_H
#define OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_MODULE_H

#include <atomic>
#include <set>
#include "infrastructure/assembly/sim_module_factory.h"
#include "infrastructure/assembly/primary_host_lifecycle.h"
#include "account/legacy_entry.h"
#include "account/topology_service.h"
#include "infrastructure/compatibility/events/legacy_completion.h"
#include "card/runtime/card_observation_runtime.h"
#include "card/records/ef_records_runtime.h"
#include "card/security/pin_unlock_runtime.h"
#include "card/runtime/msisdn_runtime.h"
#include "account/number/set_show_number_use_case.h"
#include "account/number/show_number_query.h"

namespace OHOS::Telephony::MultiSim {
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
    std::function<std::optional<SimInitialRecoveryEvidence>(const SimResourceKey &, SimRuntimeEpoch)> simInitialEvidence_;
    std::shared_ptr<SimLegacyPrimaryHostPort> simPrimaryHost_ {};
    std::shared_ptr<SimLegacyNumberHostPort> simNumberHost_ {};
    std::shared_ptr<SimMsisdnPlatformPort> simMsisdn_ {};
    std::shared_ptr<SimEfIoPort> simEfIo_ {};
    std::shared_ptr<SimPinIoPort> simPinIo_ {};
    std::shared_ptr<SimLegacyPinHostPort> simPinHost_ {};
    std::shared_ptr<SimLegacyPrimaryWaitPort> simPrimaryWait_ {};
};

/** @brief Startup-confirmed card application and Account snapshot used only during module seeding. */
struct SimConfirmedSlotAccount {
    SimCardApplicationTarget simApplication_;
    uint64_t simGeneration_;
    SimAccountRecord simAccount_;
    SimAccountDiscoveryStoreResult simStored_;
};

class SimModule final : public std::enable_shared_from_this<SimModule>, public SimRadioResultSink {
public:
    /** @brief Classifies the distinct Stop/Drain reasons visible to the object-graph owner. */
    enum class DrainResult { Drained, CallbacksStillInFlight, DeviceEffectsUnresolved, BusinessEffectsUnresolved };
    /** @return Epoch that isolates all requests and sessions created by this module instance. */
    SimRuntimeEpoch Epoch() const { return simRuntimeEpoch_; }
    /** @return Immutable slot catalog borrowed by all assembled Owners. */
    const SimSlotCatalog &Catalog() const { return *simSlotCatalog_; }
    /** @return Current binding at the exact slot, or no value for an absent binding. */
    std::optional<SimBindingRef> FindBinding(SimSlotId slot) const;
    /** @return Account projection for a sparse subscription identity and requested read view. */
    std::optional<SimAccountView> ReadAccount(SimSubscriptionId subscription,
        SimAccountReadView view = SimAccountReadView::Current) const;
    /** @return Legacy active-first slot for @p simId, or -1 after Stop/absence. */
    int32_t GetSlotId(int32_t simId) const;
    /** @return Legacy current simId for @p slotId, or -1 after Stop/absence. */
    int32_t GetSimId(int32_t slotId) const;
    /** @return Legacy target result; out is zero on failure. */
    SimLegacyTargetSimIdStatus GetTargetSimId(int32_t slotId, int32_t &simId) const;
    /** @return Legacy all-account projection, empty after Stop/absence. */
    std::vector<SimLegacyAccountInfo> GetAllSimAccountInfoList(bool denied) const;
    /** @return Legacy active-account projection, empty after Stop/absence. */
    std::vector<SimLegacyAccountInfo> GetActiveSimAccountInfoList(bool denied) const;
    /** @brief Reloads the requested Account view under new-call admission. */
    SimReloadResult ReloadAccounts(SimAccountReadView view);
    /** @return Stored role fragment for a sparse subscription and requested view. */
    std::optional<SimStoredAccountRoleFragment> ReadStoredAccountRoles(SimSubscriptionId id, SimAccountReadView view) const;
    /** @brief Queues a legacy show-number write and returns its original admission result. */
    int32_t SetShowNumber(int32_t slot, const std::u16string &number, SimLegacyCallerRef caller, SimLegacyCallbackRef callback);
    /** @brief Queues a legacy show-number read and returns its original admission result. */
    int32_t GetShowNumber(int32_t slot, SimLegacyCallerRef caller, SimLegacyCallbackRef callback);
    /** @brief Accepts conclusive MSISDN write transport evidence for an original show-number request. */
    bool AcceptMsisdnEvidence(const SimMsisdnTransportEvidence &evidence);
    /** @brief Starts ICCID loading for a verified session. @return Issued request identity or no admission value. */
    std::optional<SimRequestId> LoadIccid(const SimSessionRef &session);
    /** @brief Reissues ICCID loading for the verified session after admission. */
    bool RefreshIccid(const SimSessionRef &session);
    /** @return Cached ICCID records for the session, or no value if unavailable or not admitted. */
    std::optional<SimIccidRecords> ReadIccidRecords(const SimSessionRef &session);
    /** @brief Accepts ICCID read transport evidence and routes it to the Card/Records Owner. */
    bool AcceptIccidIoEvidence(const SimCardCommandEvidence &evidence);
    /** @brief Starts GID1 loading for a verified session. */
    std::optional<SimRequestId> LoadGid1(const SimSessionRef &session);
    /** @brief Reissues GID1 loading for the verified session. */
    bool RefreshGid1(const SimSessionRef &session);
    /** @return Cached GID1 text for the session, or no value if unavailable. */
    std::optional<std::string> ReadGid1Records(const SimSessionRef &session);
    /** @brief Accepts GID1 read transport evidence. */
    bool AcceptGid1IoEvidence(const SimCardCommandEvidence &evidence);
    /** @brief Starts IMSI loading for a verified session. */
    std::optional<SimRequestId> LoadImsi(const SimSessionRef &session);
    /** @brief Reissues IMSI loading for the verified session. */
    bool RefreshImsi(const SimSessionRef &session);
    /** @return Cached IMSI for the session, or no value if unavailable. */
    std::optional<std::string> ReadImsiRecords(const SimSessionRef &session);
    /** @return Cached IMSI MCC for the session, or no value if unavailable. */
    std::optional<std::string> ReadImsiMcc(const SimSessionRef &session);
    /** @return Cached IMSI MNC for the session, or no value if unavailable. */
    std::optional<std::string> ReadImsiMnc(const SimSessionRef &session);
    /** @brief Accepts IMSI read evidence and publishes IMSI-loaded only when decoding completed. */
    bool AcceptImsiIoEvidence(const SimCardCommandEvidence &evidence);
    /** @brief Queues legacy PIN unlock and returns the original admission result. */
    int32_t UnlockPin(int32_t slot, const std::u16string &pin, SimLegacyCallerRef caller, SimLegacyCallbackRef callback);
    /** @brief Queues legacy PUK unlock with a replacement PIN and returns the original admission result. */
    int32_t UnlockPuk(int32_t slot, const std::u16string &newPin, const std::u16string &puk,
        SimLegacyCallerRef caller, SimLegacyCallbackRef callback);
    /** @brief Accepts a verified-session PIN-locked observation. */
    bool ObservePinLocked(const SimSessionRef &session);
    /** @return Current card lock state for the session, or no value if not available/admitted. */
    std::optional<SimCardLockState> ReadLockState(const SimSessionRef &session);
    /** @brief Accepts PIN/PUK transport evidence for an original LocalCard operation. */
    bool AcceptPinIoEvidence(const SimCardCommandEvidence &evidence);
    /** @brief Saves an IMS preference after the legacy slot checks. */
    int32_t SaveImsSwitch(int32_t slot, int32_t preference);
    /**
     * @brief Reads an IMS preference after the legacy slot checks.
     * @param[out] preference Overwritten by a successful Account read.
     */
    int32_t QueryImsSwitch(int32_t slot, int32_t &preference);
    /** @brief Sets display-name metadata after legacy caller, slot, and card validation. */
    int32_t SetShowName(int32_t slot, const std::u16string &name, SimLegacyCallerRef caller);
    /** @brief Reads display-name metadata into the legacy output after validation. */
    int32_t GetShowName(int32_t slot, std::u16string &name, SimLegacyCallerRef caller);
    /** @brief Sets a label for the current or historical account identified by ICCID. */
    int32_t SetSimLabelIndexByIccId(const std::string &iccid, int32_t label);
    /** @brief Reconciles Store/Provider account-metadata completion with the original Account operation. */
    bool ReconcileAccountMetadata(const SimAccountMetadataOperation &operation);
    /** @return Current Role Assignment projection in the legacy-compatible shape. */
    SimAssignmentView ReadAssignment() const;
    /** @brief Publishes a verified current card application and creates a generation-qualified session. */
    std::optional<SimSessionRef> ObserveCardApplication(const SimCardApplicationTarget &application, uint64_t generation);
    /** @brief Publishes a verified card identity for Account discovery. */
    std::optional<SimSessionRef> ObserveVerifiedCard(const SimCardApplicationTarget &application,
        uint64_t generation, const std::string &iccid);
    /** @brief Invalidates the exact verified session and rejects later references to that session. */
    bool InvalidateVerifiedCard(const SimSessionRef &session);
    /** @brief Reconciles Account discovery completion under the original discovery admission identity. */
    bool ReconcileDiscovery(SimDiscoveryCallRef call);
    /** @return Close/reconciliation receipt for the original discovery admission. */
    std::optional<SimTopologyService::DiscoveryReceipt> ReadDiscoveryReceipt(SimDiscoveryCallRef call) const;
    /** @return Number of Assignment role confirmations still outstanding for discovery. */
    size_t PendingDiscoveryRoles() const;
    /** @return Confirmed discovery-role evidence for the sparse subscription. */
    std::optional<SimConfirmedDiscoveryRoles> ReadConfirmedDiscoveryRoles(SimSubscriptionId id) const;
    /** @return Outstanding Primary tracked-parameter projection receipt, if any. */
    std::optional<SimAssignmentService::SimPrimaryProjectionReceipt> ReadPrimaryProjectionReceipt() const;
    /**
     * @brief Reconciles one original Primary parameter projection.
     * @return False for admission rejection or Owner rejection; true means this evidence was accepted, even when the
     *         receipt still contains other unresolved effects.
     */
    bool ReconcilePrimaryParameter(const SimTrackedParameterOperation &operation);
    /** @brief Sets the legacy Voice role through compatibility validation and Assignment ownership. */
    int32_t SetDefaultVoiceSlotId(int32_t slot, SimLegacyCallerRef caller);
    /** @brief Sets the legacy SMS role through compatibility validation and Assignment ownership. */
    int32_t SetDefaultSmsSlotId(int32_t slot, SimLegacyCallerRef caller);
    /** @return Outstanding Provider evidence for the requested role, if any. */
    std::optional<SimRoleProviderEvidence> ReadRoleProviderReceipt(SimDefaultRole role) const;
    /** @brief Reconciles Provider role evidence with the original Assignment operation. */
    bool ReconcileRoleProvider(const SimRoleProviderOperation &operation);
    /** @brief Sets the legacy default data role. */
    int32_t SetDefaultCellularDataSlotId(int32_t slot, SimLegacyCallerRef caller);
    /** @return Outstanding tracked Data-parameter evidence. */
    std::optional<SimTrackedParameterEvidence> ReadDataParameterReceipt() const;
    /** @brief Reconciles Data-parameter evidence only when it matches the current receipt. */
    bool ReconcileDataParameter(const SimTrackedParameterOperation &operation);
    /** @brief Starts the legacy Primary-slot switch under the exclusive Primary call admission. */
    int32_t SetPrimarySlotId(int32_t slot, SimLegacyCallerRef caller);
    /** @brief Starts a Primary switch directly and returns its qualified request identity. */
    std::optional<SimRequestId> StartPrimarySwitch(const SimSwitchPrimaryCommand &command);
    /** @brief Accepts a Radio transport/device result as completion of an existing operation. */
    bool AcceptRadioDeviceResult(const SimRadioDeviceResult &result);
    /** @brief Accepts recovered evidence for an original Radio protocol round. */
    bool AcceptRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &evidence);
    /** @brief Hands an elapsed original Primary wait deadline to Assignment for evidence-aware timeout handling. */
    bool AcceptPrimarySwitchTimeout(SimRequestId request, uint64_t elapsedMilliseconds);
    /** @brief Flushes Radio Owner-domain delivery while retaining the module completion frame. */
    bool FlushRadioOwnerDeliveries();
    /**
     * @brief Seals new calls and observes in-flight callbacks, device effects, and business effects until drained.
     * @return `Drained` only after two stable close observations agree and no call entered verification.
     * @note Stop does not unload or stop host-owned Core/RIL resources.
     */
    DrainResult StopAcceptingAndDrain();
    /**
     * @brief Diagnostic snapshot of sealed/drained state and retained unresolved responsibilities.
     */
    struct CloseReceipt {
        SimRuntimeEpoch simEpoch_;
        bool simSealed_;
        bool simDrained_;
        std::vector<uint64_t> simModuleFrames_;
        std::optional<uint64_t> simPrimaryFrame_;
        SimAssignmentService::CloseReceipt simAssignment_;
        SimResourceRadioRuntime::CloseReceipt simRadio_;
        std::vector<SimCardCommandTransport::CloseEffect> simCard_;
        std::vector<SimTopologyService::DiscoveryReceipt> simDiscoveries_;
        std::vector<SimAccountMetadataEvidence> simMetadata_;
    };
    /** @return Snapshot of module and Owner close evidence without mutating drain state. */
    CloseReceipt ReadCloseReceipt() const;
    /** @return Current Primary shared-resource barrier state, if registered. */
    std::optional<SimResourceState> ReadPrimaryResourceState() const;
private:
    /** @brief Routes EF evidence to the expected Card command kind and existing-operation admission. */
    bool AcceptEfIoEvidence(const SimCardCommandEvidence &evidence, SimCardCommandKind kind);
    friend SimCoreModuleCreationResult CreateCoreSimModule(SimCoreModulePorts ports,
        std::shared_ptr<const SimSlotCatalog> catalog, const std::vector<SimConfirmedSlotAccount> &accounts);
    friend struct SimModuleDeleter;
    /** @brief Constructs an object graph from an already-validated port bundle and immutable catalog. */
    SimModule(SimCoreModulePorts ports, std::shared_ptr<const SimSlotCatalog> catalog, SimRuntimeEpoch epoch);
    ~SimModule() = default;
    /** @brief Registers each initial resource key and accepts its epoch-qualified recovery evidence. */
    bool InitializeResources();
    /**
     * @brief Admits a module frame, transfers it into a queue closure, and returns task rejection to the caller.
     * @note The shared lease capture keeps the module alive until the admitted task executes or the host discards it.
     */
    bool QueueModuleTask(const std::function<bool(std::function<void()>)> &post, std::function<void()> task);
    /** @brief Performs legacy number validation, retains the callback, and queues the execution-point work. */
    int32_t QueueNumberEntry(SimSlotId slot, SimLegacyCallerRef caller, SimLegacyCallbackRef callback,
        const std::optional<std::u16string> &number);
    /** @brief Performs PIN/PUK permission and slot validation, then queues the card operation. */
    int32_t QueuePinEntry(SimSlotId slot, const std::u16string &pin, const std::u16string *puk,
        SimLegacyCallerRef caller, SimLegacyCallbackRef callback);
    /** @brief Publishes one startup-confirmed session/account into the Session and Account Owners. */
    bool SeedAccount(const SimConfirmedSlotAccount &confirmed);
    /** @brief Maps a Primary close observation and module counters to the public drain result. */
    DrainResult ReadCloseStatus(SimPrimaryHostLifecycle::DrainResult primaryDrainResult) const;
    /** @return True when Owners retain work requiring reconciliation or completion. */
    bool HasPendingBusinessEffects() const;
    /** @brief Refreshes the module self-retention edge after calls and Owner evidence change. */
    void UpdateModuleKeepAlive();
    /** @brief Admits a normal Radio-step result for the Assignment Owner. */
    void AcceptRadioStep(const SimRadioSwitchResult &result) override;
    /** @brief Admits late Radio effect evidence for the original Assignment operation. */
    void AcceptLateRadioEvidence(const SimRadioSwitchResult &result) override;
    /** @brief Forwards protocol-round recovery only through an existing-operation completion frame. */
    void ForwardRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &evidence) override;
    /** @brief Shares role setting while retaining Voice/SMS-specific compatibility behavior. */
    int32_t SetDefaultCallMessageRole(SimDefaultRole role, int32_t slot, SimLegacyCallerRef caller);

    /** @brief Selects ordinary new work or an existing operation's completion path during drain. */
    enum class SimModuleCallAdmission { NEW_REQUEST, EXISTING_OPERATION_COMPLETION };
    /** @brief Selects exclusive new Primary work or reconciliation of its tracked projection. */
    enum class SimPrimaryCallAdmission { NEW_REQUEST, TRACKED_PARAMETER_RECONCILIATION };
    /**
     * @brief RAII responsibility to keep the module alive and return one call frame.
     *
     * Move-only construction transfers ownership from admission to the synchronous/queued access scope. Destruction
     * returns the frame exactly once while the retained shared owner keeps the module alive.
     */
    struct SimModuleCallLease {
        SimModuleCallLease(SimCoreModuleHandle moduleOwner, uint64_t frameId, bool primaryCall)
            : simModule_(std::move(moduleOwner)), simCallFrameId_(frameId), simIsPrimaryCall_(primaryCall) {}
        SimModuleCallLease(SimModuleCallLease &&) = default;
        SimModuleCallLease(const SimModuleCallLease &) = delete;
        ~SimModuleCallLease()
        {
            if (simModule_) {
                simModule_->ReturnCallFrame(simCallFrameId_, simIsPrimaryCall_);
            }
        }
        SimCoreModuleHandle simModule_;
        uint64_t simCallFrameId_;
        bool simIsPrimaryCall_;
    };
    /**
     * @brief Registers the one exclusive Primary call frame under the admission mutex.
     * @return RAII lease, or no value for completed drain, exhausted frame IDs, or ineligible policy.
     * @note `shared_from_this()` requires the module to already have a shared owner.
     */
    std::optional<SimModuleCallLease> AdmitPrimaryCall(SimPrimaryCallAdmission simPrimaryCallAdmission);
    /**
     * @brief Registers an ordinary call frame, allowing original completions after Stop but before drain completes.
     * @return RAII frame-return lease, or no value when admission is sealed for the selected path.
     */
    std::optional<SimModuleCallLease> AdmitModuleCall(SimModuleCallAdmission simModuleCallAdmission);
    /** @brief Returns one exact frame identity under the admission mutex and refreshes self-retention. */
    void ReturnCallFrame(uint64_t callFrameId, bool isPrimaryCall);

    // Owns instance adapters; host/platform ports remain borrowed/shared by their contract.
    SimCoreModulePorts simModulePorts_;
    // Immutable identity/capability catalog assembled by the host.
    const std::shared_ptr<const SimSlotCatalog> simSlotCatalog_;
    const SimRuntimeEpoch simRuntimeEpoch_;
    const SimResourceKey simPrimaryResourceKey_ {"primary-shared"};
    // Serializes shared physical resource eligibility within this module instance.
    SimResourceBarrier simResourceBarrier_;
    SimResourceRadioRuntime simRadioPort_; // Device admission/result bridge; does not own host RIL shutdown.
    SimSessionRegistry simSessionRegistry_; // Card Session Owner's registry for generation-qualified current access.
    SimTopologyService simTopologyService_;
    SimCardObservationRuntime simCardObservationRuntime_;
    SimCardCommandTransport simCardCommandTransport_;
    SimLegacyCompletion simCompletionPort_;
    // Optional components exist only when the corresponding complete port set was installed during construction.
    std::optional<SimMsisdnRuntime> simMsisdnRuntime_;
    std::optional<SimEfRecordsRuntime> simEfRecordsRuntime_;
    std::optional<SimPinUnlockRuntime> simPinUnlockRuntime_;
    std::optional<SimSetShowNumberUseCase> simSetShowNumberUseCase_;
    std::optional<SimShowNumberQuery> simShowNumberQuery_;
    // Shared ownership allows the Primary lifecycle to retain Assignment only for asynchronous completion access.
    std::shared_ptr<SimAssignmentService> simAssignmentService_;
    SimPrimaryHostLifecycle simPrimaryHostLifecycle_;
    mutable std::mutex simModuleAdmissionMutex_; // Protects admission, frame registry, and drain state.
    std::atomic<bool> simAcceptingNewModuleCalls_ {true}; // Sealed permanently by the first Stop.
    uint64_t simNextModuleCallFrameId_ {1}; // Monotonic frame token; exhaustion rejects admission.
    std::set<uint64_t> simActiveOrdinaryModuleCallFrameIds_; // Ordinary calls retaining frame return responsibility.
    std::optional<uint64_t> simActivePrimaryCallFrameId_; // The exclusive Primary call frame, when active.
    bool simModuleDrainVerificationInProgress_ {false};
    bool simModuleCallAdmittedDuringDrainVerification_ {false}; // Invalidates an in-progress close observation.
    bool simModuleDrainCompleted_ {false}; // Latched only after stable Owner/callback/effect observations.
    // Self-retention is required only while pending effects or a Stop-before-Drain closure still need this graph.
    SimCoreModuleHandle simModuleKeepAlive_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_MODULE_H
