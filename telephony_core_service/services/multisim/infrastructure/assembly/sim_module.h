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
/** @file Owns the assembled SIM graph and keeps original completion routes available during drain. */

#ifndef OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_MODULE_H
#define OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_MODULE_H

#include <condition_variable>
#include <set>
#include <thread>
#include "infrastructure/assembly/sim_core_module_ports.h"
#include "infrastructure/assembly/sim_module_factory.h"
#include "infrastructure/assembly/primary_host_lifecycle.h"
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
 * @brief One complete SIM object graph and the gate through which requests and device replies enter it.
 *
 * The module creates the business owners (account, role assignment, card, device), connects them through their ports
 * and forwards calls. It makes no business decision: eligibility, state changes and persistence order belong to the
 * owner, and the order of legacy checks belongs to SimLegacyFacade.
 *
 * A public method has three steps: admit the call, return a refusal if that fails, and delegate. The refusal is the
 * legacy unavailable result for entries with an error code, and false or no value for the others. Two groups take no
 * lease. The const methods copy bindings, accounts, receipts, resource state and capacity; their caller must hold a
 * handle to the module. StopAcceptingAndDrain must still work after the gate is closed.
 *
 * New requests use SimModuleCallAdmission::NEW_REQUEST. Methods that deliver the result of earlier work use
 * EXISTING_OPERATION_COMPLETION, because that work must still be able to finish after Stop. Only one Primary switch
 * runs at a time, so those entries use AdmitPrimaryCall.
 *
 * Shutdown has three separate steps. Stop refuses new requests, and takes effect at once. The modem and the stores can
 * still owe answers to requests admitted before, and these answers arrive through callbacks that point into this
 * graph. Drain asks whether all of them have been settled; the host repeats the question until the answer is Drained.
 * Only then may the last handle be released. Destroying the graph earlier would leave a running modem command without
 * an owner and a callback without a target.
 *
 * @note Every admitted call holds a lease that keeps the graph alive until the call returns. The graph also keeps
 *       itself alive while device or storage effects are unresolved.
 */
class SimModule final : public std::enable_shared_from_this<SimModule>, public SimRadioResultSink {
public:
    /** @brief Queries the Card Owner through the active module.
     * @param[in] slot Physical position.
     * @return Current public state or no fact when stopped, stale or unknown to the registry.
     */
    std::optional<SimPublicCardState> ReadPhysicalState(SimSlotId slot);

    /** @brief Classifies the distinct Stop/Drain reasons visible to the object-graph owner. */
    using DrainResult = SimPrimaryHostLifecycle::DrainResult;
    /** @return Epoch that isolates all requests and sessions created by this module instance. */
    SimRuntimeEpoch Epoch() const { return simRuntimeEpoch_; }
    /** @return Immutable slot catalog borrowed by all assembled Owners. */
    const SimSlotCatalog &Catalog() const { return *simSlotCatalog_; }
    /** @return Current binding at the exact slot, or no value for an absent binding. */
    std::optional<SimBindingRef> FindBinding(SimSlotId slot) const;
    /** @return Account projection for a sparse subscription identity and requested read view. */
    std::optional<SimAccountView> ReadAccount(SimSubscriptionId subscription,
        SimAccountReadView view = SimAccountReadView::Current) const;
    /** @brief Reloads the requested Account view under new-call admission. */
    SimReloadResult ReloadAccounts(SimAccountReadView view);
    /** @return Stored role fragment for a sparse subscription and requested view. */
    std::optional<SimStoredAccountRoleFragment> ReadStoredAccountRoles(SimSubscriptionId id,
        SimAccountReadView view) const;
    /** @brief Queues a legacy show-number write and returns its original admission result. */
    int32_t SetShowNumber(int32_t slot, const std::u16string &number, SimLegacyCallerRef caller,
        SimLegacyCallbackRef callback);
    /** @brief Queues a legacy show-number read and returns its original admission result. */
    int32_t GetShowNumber(int32_t slot, SimLegacyCallerRef caller, SimLegacyCallbackRef callback);
    /** @brief Accepts conclusive MSISDN write transport evidence for an original show-number request. */
    bool AcceptMsisdnEvidence(const SimMsisdnTransportEvidence &evidence);
    /** @brief Starts ICCID loading for a verified session and returns its request identity unless refused. */
    std::optional<SimRequestId> LoadIccid(const SimSessionRef &session);
    /** @brief Discards the cached ICCID and any read in flight. The caller must start a new load. */
    bool RefreshIccid(const SimSessionRef &session);
    /** @return Cached ICCID records for the session, or no value if unavailable or not admitted. */
    std::optional<SimIccidRecords> ReadIccidRecords(const SimSessionRef &session);
    /** @brief Accepts ICCID read transport evidence and routes it to the Card/Records Owner. */
    bool AcceptIccidIoEvidence(const SimCardCommandEvidence &evidence);
    /** @brief Starts GID1 loading for a verified session. */
    std::optional<SimRequestId> LoadGid1(const SimSessionRef &session);
    /** @brief Discards the cached GID1 and any read in flight. The caller must start a new load. */
    bool RefreshGid1(const SimSessionRef &session);
    /** @return Cached GID1 text for the session, or no value if unavailable. */
    std::optional<std::string> ReadGid1Records(const SimSessionRef &session);
    /** @brief Accepts GID1 read transport evidence. */
    bool AcceptGid1IoEvidence(const SimCardCommandEvidence &evidence);
    /** @brief Starts IMSI loading for a verified session. */
    std::optional<SimRequestId> LoadImsi(const SimSessionRef &session);
    /** @brief Discards the cached IMSI and any read in flight. The caller must start a new load. */
    bool RefreshImsi(const SimSessionRef &session);
    /** @return Cached IMSI for the session, or no value if unavailable. */
    std::optional<std::string> ReadImsiRecords(const SimSessionRef &session);
    /** @return Cached IMSI MCC for the session, or no value if unavailable. */
    std::optional<std::string> ReadImsiMcc(const SimSessionRef &session);
    /** @return Cached IMSI MNC for the session, or no value if unavailable. */
    std::optional<std::string> ReadImsiMnc(const SimSessionRef &session);
    /** @brief Accepts IMSI read evidence and publishes IMSI-loaded only when decoding completed. */
    bool AcceptImsiIoEvidence(const SimCardCommandEvidence &evidence);
    /** @brief Starts reading the selected one-based ADN record from the original card application. */
    std::optional<SimRequestId> LoadAdn(const SimSessionRef &session, uint8_t recordNumber);
    /** @brief Returns the accepted ADN fields for the current application and record. */
    std::optional<SimAdnRecord> ReadAdn(const SimSessionRef &session, uint8_t recordNumber);
    /** @brief Delivers ADN metadata or record evidence to its original card command. */
    bool AcceptAdnIoEvidence(const SimCardCommandEvidence &evidence);
    /** @brief Clears all stored account rows for the supplied slot using Device facts. */
    bool ForgetSlotAccounts(SimSlotId slot);
    /** @brief Queues legacy PIN unlock and returns the original admission result. */
    int32_t UnlockPin(int32_t slot, const std::u16string &pin, SimLegacyCallerRef caller,
        SimLegacyCallbackRef callback);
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
    std::optional<SimSessionRef> ObserveCardApplication(const SimCardApplicationTarget &application,
        uint64_t generation);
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
    /**
     * @brief Selects a default role on behalf of the internal ISimManager caller.
     * @param[in] role Data, Voice or SMS.
     * @param[in] slot Legacy slot, or -1 to clear a Voice/SMS preference.
     * @return The legacy Manager result. Accounts are notified on success.
     */
    int32_t SetManagerDefaultRole(SimDefaultRole role, int32_t slot);
    /**
     * @brief Reads the default slot with the Manager's single-slot shortcut.
     * @param[in] role Data, Voice or SMS.
     * @return Effective legacy slot or the Manager's negative sentinel/error.
     */
    int32_t GetManagerDefaultRoleSlot(SimDefaultRole role);
    /**
     * @brief Resolves the original Manager's SIM ID from the role slot and current binding.
     * @param[in] role Data, Voice or SMS.
     * @param[out] simId Positive SIM ID on success, or -1 for absent Voice/SMS. Preserved on failure.
     * @return The legacy Manager result.
     */
    int32_t GetManagerDefaultRoleSimId(SimDefaultRole role, int32_t &simId);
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
    /**
     * @brief Reads presence from the Card owner for the Core Manager.
     * @param[in] slot Configured legacy slot.
     * @param[in,out] hasCard Set to true on verified presence; otherwise preserved as in Legacy.
     * @return Legacy status, including unavailable for a stopped module or invalid slot.
     */
    int32_t HasManagerSimCard(int32_t slot, bool &hasCard);
    /** @brief Forwards an external slot remap, returning the Manager's no-card error on absence. */
    int32_t NotifySimSlotsMapping(int32_t slot);
    /**
     * @brief Reads the current Account activation for a Core Manager slot.
     * @param[in] slot Legacy slot position.
     * @return True if the slot has an active Account, false if absent, inactive or stopped.
     */
    bool IsManagerSimActive(int32_t slot);
    /**
     * @brief Applies a trusted Manager Primary request with caller-owned preference handling.
     * @param[in] slot Requested legacy slot position.
     * @param[in] isUserSet Original Manager flag, used for Radio branch selection.
     * @return Original result from the shared Primary owner and success notification route.
     */
    int32_t SetManagerPrimarySlotId(int32_t slot, bool isUserSet);
    /**
     * @brief Applies an explicitly manual Core request, with priority over unstarted automatic work.
     * @param[in] slot Requested legacy slot.
     * @return The mapped legacy result; an expired or sealed admission is unavailable.
     * @pre The trusted Core ingress already validated permissions and handled the preference write.
     * @note May wait for the previous automatic frame and its device responsibility without holding the admission lock.
     */
    int32_t SetManualManagerPrimarySlotId(int32_t slot);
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
     * @note Stop does not unload or stop host-owned Core/RIL resources. A caller that already waits for UnlockPin or
     *       UnlockPuk still gets its reply or its timeout, so the host repeats the call until it returns `Drained`.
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
    /** @return Common state of all primary domains, or no value if mixed or unregistered. */
    std::optional<SimResourceState> ReadPrimaryResourceState() const;
    /**
     * @brief Reads one Device activation capacity pool.
     * @param[in] pool Pool declared by the host activation capability.
     * @return Declared, held, in-flight and unresolved units, or no value for an undeclared pool.
     */
    std::optional<SimCapacityUsage> ReadActivationCapacity(const SimCapacityPoolKey &pool) const;
    /**
     * @brief Explains whether Device capacity could admit an activation candidate now.
     * @param[in] candidate Catalog endpoint and optional verified Port route.
     * @return ADMITTED without a lease, or the first refusal and limiting pool.
     * @warning Read-only and advisory: it reserves nothing and is not activation eligibility.
     */
    SimActivationAdmissionDecision EvaluateActivationCapacity(const SimActivationCandidate &candidate) const;
private:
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
     * @note The closure and its run share the lease. The module stays alive until the host has dropped the closure and
     *       the task, if it was started, has returned.
     */
    bool QueueModuleTask(const std::function<bool(std::function<void()>)> &post, std::function<void()> task);
    /** @brief Queues a module task on the number host. */
    bool QueueNumberTask(std::function<void()> task);
    /** @brief Performs legacy number validation, retains the callback, and queues the execution-point work. */
    int32_t QueueNumberEntry(SimSlotId slot, SimLegacyCallerRef caller, SimLegacyCallbackRef callback,
        const std::optional<std::u16string> &number);
    /** @brief Runs a queued number write. The Account use case completes the retained callback. */
    void WriteNumberAtExecutionPoint(SimSlotId slot, const std::u16string &number, SimCompletionId receiver,
        const SimNumberLegacyErrors &errors);
    /** @brief Runs a queued number read and transfers the result to the retained callback. */
    void ReadNumberAtExecutionPoint(SimSlotId slot, SimCompletionId receiver, const SimNumberLegacyErrors &errors);
    /** @brief Performs PIN/PUK permission and slot validation, then queues the card operation. */
    int32_t QueuePinEntry(SimSlotId slot, const std::u16string &pin, const std::u16string *puk,
        SimLegacyCallerRef caller, SimLegacyCallbackRef callback);
    /** @brief Starts loading one EF field of a session. Returns the request, unless the call or the load is refused. */
    std::optional<SimRequestId> LoadEf(const SimSessionRef &session, SimEfField field);
    /** @brief Discards the cached value of one EF field and any read in flight. It does not start a new load. */
    bool RefreshEf(const SimSessionRef &session, SimEfField field);
    /** @brief Accepts the evidence of an EF read of the given kind. */
    bool AcceptEfEvidence(const SimCardCommandEvidence &evidence, SimCardCommandKind kind);
    /** @brief Gives card command evidence to the transport if the command belongs to the expected owner. */
    bool AcceptCardEvidence(const SimCardCommandEvidence &evidence, SimRequestOwner expectedOwner);
    /** @brief Publishes one startup-confirmed session/account into the Session and Account Owners. */
    bool SeedAccount(const SimConfirmedSlotAccount &confirmed);
    /** @brief Separates trusted manual ingress from background Manager work and tracked reconciliation. */
    enum class SimPrimaryCallAdmission { NEW_REQUEST, AUTOMATIC_MANAGER, MANUAL_MANAGER,
        TRACKED_PARAMETER_RECONCILIATION };
    /**
     * @brief Runs the compatibility path and submits under one exclusive Primary lease.
     * @param[in] slot Requested legacy slot.
     * @param[in] caller Caller requiring authorization, absent for a validated Manager entry.
     * @param[in] isUserSet Legacy input for branch selection, not scheduling priority.
     * @param[in] admission Priority derived from the actual ingress.
     * @return Mapped compatibility result, never success for an unadmitted call.
     */
    int32_t RunPrimarySlotSwitch(int32_t slot, std::optional<SimLegacyCallerRef> caller, bool isUserSet,
        SimPrimaryCallAdmission admission = SimPrimaryCallAdmission::NEW_REQUEST);
    /** @brief Adds the work of the other Owners and the calls of this module to a Primary close observation. */
    DrainResult ReadCloseStatus(DrainResult primaryDrainResult) const;
    /** @return True while a call runs or a manual Primary request waits. The admission lock must be held. */
    bool HasCallInProgress() const;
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
     * @brief Reserves the next frame for one manual caller while its automatic predecessor settles.
     * @param[in,out] admissionLock Held on entry and return; released by the bounded wait.
     * @return Whether the predecessor no longer owns a frame or outstanding device responsibility.
     */
    bool WaitForManualPrimaryAdmission(std::unique_lock<std::mutex> &admissionLock);
    /** @return Whether the prior Primary operation still owns unresolved device or business effects. */
    bool HasOutstandingPrimaryWork() const;
    /**
     * @brief Registers an ordinary call frame, allowing original completions after Stop but before drain completes.
     * @return RAII frame-return lease, or no value when admission is sealed for the selected path.
     */
    std::optional<SimModuleCallLease> AdmitModuleCall(SimModuleCallAdmission simModuleCallAdmission);
    /** @brief Admits a new request of a legacy entry, which needs the host to check callers and to map errors. */
    std::optional<SimModuleCallLease> AdmitLegacyEntry();
    /** @return Legacy result of an entry that cannot be served: the host's unavailable error, or -1 without a host. */
    int32_t LegacyEntryUnavailable() const;
    /** @brief Admits a new EF request, if the host installed the EF ports. */
    std::optional<SimModuleCallLease> AdmitEfEntry();
    /** @brief Admits evidence for a Primary switch that waits for the modem, if the host installed that wait. */
    std::optional<SimModuleCallLease> AdmitRadioCompletion();
    /** @return Card presence check in the form that the legacy entries take. Valid during the admitted call. */
    std::function<bool(SimSlotId)> CardPresenceCheck();
    /** @brief Returns one exact frame identity under the admission mutex and refreshes self-retention. */
    void ReturnCallFrame(uint64_t callFrameId, bool isPrimaryCall);

    /** @brief Reads the card status of every physical slot again, outside the Assignment lock.
     *
     * Each read takes its own call lease until its first terminal reply. After Stop no further read is started.
     * @param[in] origin Original three-phase step identifying the completed round.
     */
    void RefreshProtocolCards(const SimStepRef &origin);
    // Owns instance adapters. Host ports remain borrowed or shared by contract.
    SimCoreModulePorts simModulePorts_;
    // Immutable identity/capability catalog assembled by the host.
    const std::shared_ptr<const SimSlotCatalog> simSlotCatalog_;
    const SimRuntimeEpoch simRuntimeEpoch_;
    // Serializes shared physical resource eligibility within this module instance.
    SimResourceBarrier simResourceBarrier_;
    // Device activation capacity over the same barrier; the module exposes only read-only evaluation.
    SimActivationCapacityAdmission simActivationCapacityAdmission_;
    SimResourceRadioRuntime simRadioRuntime_; // Device admission/result bridge; does not own host RIL shutdown.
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
    bool simAcceptingNewModuleCalls_ {true}; // Sealed permanently by the first Stop.
    uint64_t simNextModuleCallFrameId_ {1}; // Monotonic frame token; exhaustion rejects admission.
    std::set<uint64_t> simActiveOrdinaryModuleCallFrameIds_; // Ordinary calls retaining frame return responsibility.
    std::optional<uint64_t> simActivePrimaryCallFrameId_; // The exclusive Primary call frame, when active.
    std::optional<std::thread::id> simAutomaticPrimaryThread_; // Under admission lock; identifies reentrant callers.
    // Written under admission lock; automatic requests retain a read-only flag, independent of module lifetime.
    const std::shared_ptr<std::atomic<bool>> simManualPrimaryReserved_ {std::make_shared<std::atomic<bool>>(false)};
    std::condition_variable simPrimaryAdmissionChanged_; // Signaled on frame return and Stop, not on timeout alone.
    bool simModuleDrainVerificationInProgress_ {false};
    bool simModuleCallAdmittedDuringDrainVerification_ {false}; // Invalidates an in-progress close observation.
    bool simModuleDrainCompleted_ {false}; // Latched only after stable Owner/callback/effect observations.
    // Self-retention is required only while pending effects or a Stop-before-Drain closure still need this graph.
    SimCoreModuleHandle simModuleKeepAlive_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSEMBLY_SIM_MODULE_H
