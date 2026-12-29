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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_ASSIGNMENT_SERVICE_H
#define OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_ASSIGNMENT_SERVICE_H

#include "infrastructure/request/runtime_operation_store.h"
#include <array>
#include <atomic>
#include <mutex>
#include <vector>
#include "role_assignment/assignment_requests.h"
#include "role_assignment/assignment_aggregate.h"
#include "role_assignment/account_role_protocol.h"
#include "role_assignment/assignment_store.h"
#include "role_assignment/primary/radio_execution_port.h"
#include "role_assignment/primary/primary_topology_port.h"
#include "role_assignment/profile_preference_port.h"
#include "account/account_role_planning_port.h"
#include "account/activation/activation_assignment_port.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Sole assignment owner for Primary, Data, Voice, and SMS switching state.
 *
 * The service coordinates narrow Store, Radio, topology, output, and account
 * ports behind one recursive commit mutex. Request/step tokens, binding revisions,
 * protocol sessions, and write-set ownership qualify every mutable handoff.
 *
 * Every role change follows the same outline. The service reserves the roles that the request will write, persists
 * the values and sends device commands with the mutex released, and takes the mutex again to check that the request and
 * the account binding are still the original ones before it publishes the role and completes the caller. If an effect
 * stays unknown the caller gets its legacy answer, while the reservation and a receipt are kept until the original
 * evidence arrives. A later request can thus never be overwritten by the remains of an earlier one.
 *
 * A Primary switch takes one of three routes, chosen once per request by PlanPrimarySwitch:
 * - The user asked for the switch and the modem has a dedicated command: the user preference is stored first, one
 *   command is sent, and the Primary parameters follow its success. This applies even if the slot already is Primary.
 * - Otherwise, if the slot already uses the main modem, only the stored parameters and the notifications change.
 * - In all other cases all modems run CHECK, UPDATE and COMPLETE. The new parameters are stored before the first
 *   command, as in Legacy, and are restored when the round fails.
 *
 * @note Shared ownership is enabled only so scheduler callbacks may weakly observe the already-published service; no
 *       port takes lasting ownership here.
 */
class SimAssignmentService final : public SimRadioResultSink, public SimProfilePreferencePort,
    public SimAccountRolePlanningPort, public SimActivationAssignmentPort, public SimScheduledRetrySink,
    public std::enable_shared_from_this<SimAssignmentService> {
public:
    /** @brief Selects how far a Primary switch may go. SimModule derives it from the ports that the host installed. */
    enum class SimPrimarySwitchScope {
        /**
         * Runs every branch. The update of a slot that already is Primary keeps no receipt; the other branches keep
         * one if the store supports it. Only component tests use this scope; SimModule never selects it.
         */
        ExistingBranches,
        /** Updates the parameters of a slot that already is Primary, with receipts. Every other switch is refused. */
        DirectPrimaryUpdateOnly,
        /** Commands the modem, keeps a receipt for each write and repeats the switch through the host scheduler. */
        TrackedHost
    };
    /** @brief Observable unresolved stage of a tracked Primary/default-Data projection. */
    enum class SimPrimaryProjectionStage {
        Preference,
        PrimaryParameters,
        MainNotification,
        DataParameters,
        DataNotification,
        Completion
    };
    /** @brief Receipt retaining original writes, binding, restore data, and unresolved stage. */
    struct SimPrimaryProjectionReceipt {
        /** @brief Request that owns all writes and the possible restoration. */
        SimRequestId simRequest_;
        /** @brief Current externally visible/close-relevant outstanding stage. */
        SimPrimaryProjectionStage simOutstanding_;
        /** @brief Original account binding, absent for a CMI Data write to an empty slot. */
        std::optional<SimBindingRef> simBinding_;
        /** @brief Per-key original operation/effect evidence indexed by SimTrackedParameterKey. */
        std::array<std::optional<SimTrackedParameterEvidence>, static_cast<size_t>(SimTrackedParameterKey::Count)>
            simWrites_ {};
        /** @brief Whether the accepted business projection reached its intended success point. */
        bool simBusinessSucceeded_ {false};
        /** @brief Role write members reserved by this receipt's request. */
        uint32_t simWriteSet_ {kPrimaryRoleWriteSet};
        /** @brief True only while a Store call is running outside the commit lock. */
        bool simStoreCallInFlight_ {false};
        /** @brief Original parameters to restore after a failed/unsent prewrite. */
        std::optional<SimPrimaryParameterSnapshot> simRestore_ {};
        /** @brief Distinguishes restore-after-prewrite from restore of an earlier phase. */
        bool simRestoreAfterPrewrite_ {false};
    };

    /**
     * @brief Constructs a service that borrows all execution/output ports.
     * @param[in] catalog Static slot/domain catalog.
     * @param[in] store Assignment Store implementation.
     * @param[in] radio Radio execution implementation.
     * @param[in] output Compatibility output implementation.
     * @param[in] topology Account-qualified target lookup.
     * @param[in] completion Legacy integer completion sink.
     * @param[in] epoch Runtime epoch isolating reloaded state.
     * @param[in] primaryScope Selects the permitted Primary branches and write tracking for this graph.
     * @note Every reference must outlive the service; the scheduler may be weakly retained.
     */
    SimAssignmentService(const SimSlotCatalog &catalog, SimAssignmentStore &store, SimRadioExecutionPort &radio,
        SimAssignmentOutputPort &output, SimPrimaryTopologyPort &topology, SimLegacyIntCompletionPort &completion,
        SimRuntimeEpoch epoch, SimPrimarySwitchScope primaryScope);
    /**
     * @brief Sets the default account for Voice, SMS or Data, or clears Voice and SMS.
     *
     * Data is stored in a system parameter, Voice and SMS by the account Provider. The caller is answered before
     * this call returns. When the stored result is unknown, the role stays reserved until it is reconciled.
     *
     * @param[in] command Role, slot and subscription selected by the caller.
     * @param[in] binding Account that the caller selected. It is absent when Voice or SMS is cleared, and when the
     *                    Manager selects an empty Data slot.
     * @param[in] completion Compatibility completion route.
     * @param[in] ingress Entry that checked the request; the Manager may select an inactive account for Data.
     */
    void SetDefaultRole(const SimSetRoleCommand &command, const std::optional<SimBindingRef> &binding,
        const SimCompletionPlan &completion, SimRoleIngress ingress = SimRoleIngress::PERMISSION_CHECKED);
    /** @brief Reads retained unresolved Provider evidence for a Voice/SMS role. */
    std::optional<SimRoleProviderEvidence> ReadRoleProviderReceipt(SimDefaultRole role) const;
    /**
     * @brief Reconciles one exact retained Provider role operation.
     * @return True when settled matching evidence releases the original responsibility.
     */
    bool ReconcileRoleProvider(const SimRoleProviderOperation &operation);
    /** @brief Reads an unresolved default-Data tracked parameter receipt. */
    std::optional<SimTrackedParameterEvidence> ReadDataParameterReceipt() const;
    /**
     * @brief Admits and starts a binding-qualified Primary switch.
     * @param[in] command Target, user preference, expected binding, and completion route.
     * @return Allocated request identity, including for immediately completed rejection.
     * @note The recursive commit mutex serializes admission, state transitions, and receipt retention.
     */
    SimRequestId StartPrimarySwitch(const SimSwitchPrimaryCommand &command);
    /** @brief Accepts a normal Radio result for the matching original step/protocol session. */
    void AcceptRadioStep(const SimRadioSwitchResult &result) override;
    /** @brief Accepts token/phase-qualified evidence after timeout or reconciliation. */
    void AcceptLateRadioEvidence(const SimRadioSwitchResult &result) override;
    /** @brief Accepts whole-round recovery evidence for a stopped CHECK session. */
    void ForwardRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &evidence) override;
    /** @brief Reads retained late device-effect knowledge for one original step. */
    std::optional<SimEffectKnowledge> ReadPrimaryDeviceEvidence(const SimStepRef &original) const;
    /** @brief Reads the mode-specific wait budget, in milliseconds, for a live request. */
    std::optional<uint64_t> ReadLegacyPrimaryWaitBudget(SimRequestId request) const;
    /**
     * @brief Applies a legacy wait-budget timeout to a live Primary request.
     * @param[in] request Original request identity.
     * @param[in] elapsedMilliseconds Elapsed wait duration in milliseconds.
     * @return True when the request qualified for timeout handling.
     */
    bool AcceptPrimarySwitchTimeout(SimRequestId request, uint64_t elapsedMilliseconds);
    /** @brief Starts one ready retry round when its request/owner/token still qualifies. */
    bool AcceptProtocolRetryDue(SimRequestId request);
    /**
     * @brief Binds the optional scheduler used for retry and protocol deadlines.
     * @param[in] scheduler Shared scheduler lifetime; the service stores only a weak reference.
     */
    void BindRetryScheduler(const std::shared_ptr<SimRetrySchedulerPort> &scheduler);
    /** @brief Accepts a scheduler event only when request, generation, attempt, and purpose match. */
    bool AcceptScheduledProtocolRetry(const SimScheduledRetryEvent &event) override;
    /** @brief Atomically seals new Primary admissions and scheduler event acceptance. */
    void RequestStopAccepting();
    /** @brief Observation returned after Stop and scheduler cancellation are requested. */
    struct ScheduledRetryStopResult {
        /** @brief No Primary request record remains after Stop processing. */
        bool simNoPending_;
        /** @brief Scheduler acknowledged cancellation for this owner/epoch. */
        bool simCancellationAcknowledged_;
    };
    /**
     * @brief Seals new work, retires only cancellable retry-waiting requests, and audits pending/scheduler state.
     * @return Independent observations of no pending Primary work and owner cancellation acknowledgement.
     */
    ScheduledRetryStopResult StopAcceptingAndObserveScheduledRetries();
    /** @brief Compatibility wrapper returning only whether no Primary request remains pending. */
    bool StopAcceptingAndCancelScheduledRetries();
    /** @brief Returns whether new Primary admission has been atomically sealed. */
    bool IsStoppingPrimaryRequests() const;
    /** @brief Returns whether any Primary device step has not reached a proven end. */
    bool HasPendingDeviceEffects() const;
    /** @brief Device, Store, and completed-device reconciliation flags needed during close/drain. */
    struct PrimaryCloseEffects {
        /** @brief A device step has not proven its end. */
        bool simDevice_;
        /** @brief A tracked Store write-set receipt remains owned. */
        bool simStore_;
        /** @brief A completed protocol device step still requires reconciliation/settlement. */
        bool simCompletedDeviceNeedsReconciliation_;
        /** @brief Returns whether Store or completed-device reconciliation remains. */
        bool HasBusinessEffects() const { return simStore_ || simCompletedDeviceNeedsReconciliation_; }
    };
    /**
     * @brief Reports retained business responsibilities under the commit lock.
     * @return Store work includes unsent preference conflicts as well as writes awaiting evidence.
     */
    PrimaryCloseEffects ReadPrimaryCloseEffects() const;
    /** @brief Audit snapshot of one live Primary step, protocol identity, tasks, and device end. */
    struct PendingPrimaryWork {
        /** @brief Current correlated request step. */
        SimStepRef simCurrent_;
        /** @brief Original protocol CHECK step, if a round was started. */
        std::optional<SimStepRef> simOriginalCheck_;
        /** @brief Protocol session isolating this Radio round. */
        uint32_t simProtocolSession_;
        /** @brief Scheduler task identity for an armed retry, if any. */
        std::optional<uint64_t> simRetryTask_;
        /** @brief Scheduler task identity for a protocol deadline, if any. */
        std::optional<uint64_t> simProtocolDeadline_;
        /** @brief Whether the protocol device end has been observed. */
        bool simDeviceEnded_;
    };
    /** @brief Preference intent at the original entry. Only a Profile result carries a source step and slot. */
    struct SimPreferenceHint {
        std::optional<SimStepRef> simSource_;
        std::optional<SimSlotId> simSlot_;
        bool simUserSet_;
    };
    /** @brief One reserved preference write. Its ticket stays valid even when a lending Primary request ends. */
    struct SimPreferenceWrite {
        SimPreferenceHint simHint_;
        SimTrackedParameterEvidence simEvidence_;
        // Evidence cannot settle an operation until the original Store call has returned.
        bool simInFlight_ {true};
    };
    /** @brief Aggregate close audit receipt across Primary, parameter, Provider, and discovery work. */
    struct CloseReceipt {
        /** @brief Pending Primary rounds and their scheduler/device-end audit state. */
        std::vector<PendingPrimaryWork> simPrimary_;
        /** @brief Outstanding tracked parameter writes, if retained. */
        std::optional<SimPrimaryProjectionReceipt> simParameterWrites_;
        /** @brief Retained Voice/SMS Provider write evidence. */
        std::vector<SimRoleProviderEvidence> simProviderWrites_;
        /** @brief Retained asynchronous account discovery role reservations. */
        std::vector<SimAccountRoleFragment> simDiscoveryRoles_;
        /** @brief Preference I/O or unresolved effect, separate from independent Data projection. */
        std::optional<SimPreferenceWrite> simPreferenceWrite_;
        /** @brief Unsent hints retained in arrival order. No retry time has been authorized. */
        std::vector<SimPreferenceHint> simPendingPreferences_;
    };
    /**
     * @brief Copies outstanding work under the commit lock for close and reconciliation.
     * @return Independent value snapshot separating unsent preferences from issued parameter tickets.
     */
    CloseReceipt ReadCloseReceipt() const;
    /** @brief Reads the retained Primary write receipt, excluding default-Data-only receipts. */
    std::optional<SimPrimaryProjectionReceipt> ReadPrimaryProjectionReceipt() const;
    /**
     * @brief Reconciles one exact parameter operation against Store evidence.
     * @param[in] operation Original write ticket, borrowed for this call.
     * @return True only for matched, settled evidence. An obsolete or in-flight operation returns false.
     * @note Evidence reads run outside the commit lock. Settlement remains available after Stop.
     */
    bool ReconcileTrackedParameter(const SimTrackedParameterOperation &operation);
    /** @brief Returns the accepted legacy-observable assignment projection. */
    SimAssignmentView ReadLegacyAssignment() const;
    /**
     * @brief Imports the stored Data slot and the Provider's persisted Voice and SMS preferences before publication.
     * @param[in] voice Confirmed Voice preference, absent when unset.
     * @param[in] sms Confirmed SMS preference, absent when unset.
     */
    void InitializeManagerRoleProjection(std::optional<SimSubscriptionId> voice, std::optional<SimSubscriptionId> sms);
    /**
     * @brief Resolves the default role slot from a single committed Assignment view.
     * @param[in] role Default role selected by the Manager.
     * @return The visible slot, or -1 when the role has no effective slot.
     */
    SimSlotId ReadManagerRoleSlot(SimDefaultRole role) const;
    /** @brief Placeholder until activation is migrated: waits for nothing and returns a constant. */
    SimLegacyActivationWaitResult WaitForLegacyPrimaryBeforeActivation(SimSlotId slot) override;
    /** @brief Rejects activation conflict admission and returns no lease. */
    std::optional<SimActivationConflictLease> AdmitActivationBeforeDevice(
        const SimActivationConflictRequest &request) override;
    /** @brief Rejects conflict release because this service admits no activation leases. */
    bool ReleaseActivationConflict(const SimActivationConflictLease &lease,
        const SimActivationConflictEndEvidence &evidence) override;
    /** @brief Rejects conflict transfer because this service admits no activation leases. */
    bool TransferActivationConflictToReconciliation(const SimActivationConflictLease &lease,
        SimEffectKnowledge effect) override;
    /**
     * @brief Reserves the preference key at the Core entry without changing its downstream result.
     * @param[in] userSet Value requested by the caller before its Manager operation.
     * @note Conflicts remain unsent. This call never waits for the other writer to finish.
     */
    void AcceptEntryPrimaryPreference(bool userSet) override;
    /** @brief Returns without starting a Primary recheck. */
    void RecheckPrimaryAfterAccountChange(const SimPrimaryRecheck &cause) override;
    /**
     * @brief Accepts the preference hint after a valid File call, including a returned card error.
     * @param[in] source Original step copied on admission. Only its live Primary owner may lend the key.
     * @param[in] slot Profile route for correlation, never a Primary selection.
     * @post The caller keeps both File results. No role notification is emitted by the hint.
     */
    void AcceptLocalProfilePreference(const SimStepRef &source, SimSlotId slot) override;
    /** @brief Reserves an initial account-role fragment under the commit mutex. */
    std::optional<SimAccountRoleFragment> PrepareAccountRoleFragment(const SimAccountRolePlanningInput &input) override;
    /** @brief Associates a newly inserted subscription with its exact role reservation. */
    bool AcceptDiscoveredRoleProjection(const SimAccountRoleFragment &planned, SimSubscriptionId assigned) override;
    /** @brief Returns whether the original account discovery reservation remains owned. */
    bool StillOwnsInitialRoleReservation(const SimAccountRoleFragment &planned) const override;
    /** @brief Accepts final evidence and releases/retains the original reservation as qualified. */
    bool FinalizeInitialRoleReservation(const SimAccountRoleFragment &planned,
        const SimInitialRoleFinalizationEvidence &evidence) override;
    /** @brief Removes an exact retained finalized receipt after the account owner observes it. */
    void ConfirmInitialRoleReceipt(const SimAccountRoleFragment &planned,
        const SimInitialRoleFinalizationEvidence &evidence) override;
    /** @brief Counts role reservations retained for asynchronous discovery finalization. */
    size_t PendingDiscoveryRoles() const;
    /** @brief Reads confirmed persisted discovery roles for one subscription. */
    std::optional<SimConfirmedDiscoveryRoles> ReadConfirmedDiscoveryRoles(SimSubscriptionId id) const;
    /** @brief Reads the selected current/historical role projection revision. */
    uint64_t ReadRoleProjectionRevision(bool historicalView) const override;
    /** @brief Reads one row from the selected Legacy-shaped role projection. */
    std::optional<SimStoredAccountRoleFragment> ReadStoredAccountRoles(SimSubscriptionId id, bool historical) const;
    /** @brief Atomically accepts a runtime-epoch and conflict-qualified role reload batch. */
    void AcceptReloadedRoleProjectionSet(const SimRoleReloadDelivery &delivery) override;
    /** @brief Wires the asynchronous Card refresh before publication.
     * @param[in] refresh Nonblocking submission bound to the owning graph by weak reference.
     */
    void BindProtocolRefresh(std::function<void(const SimStepRef &)> refresh)
    {
        simProtocolRefresh_ = std::move(refresh);
    }
private:
    // Asks Card for a fresh physical status after a finished three-phase round; empty when the host has no such read.
    std::function<void(const SimStepRef &)> simProtocolRefresh_;
    /** @brief Serializes all service-owned projections, receipts, pending rounds, and write sets. */
    mutable std::recursive_mutex simPrimaryCommitMutex_;
    /** @brief Start-time snapshots assembled before request admission into a device branch. */
    struct SimPrimarySwitchStartContext {
        /** @brief Borrowed immutable compatibility command. */
        const SimSwitchPrimaryCommand &simCommand_;
        /** @brief Request allocated for this start. */
        SimRequestId simRequest_;
        /** @brief Catalog target borrowed only while the catalog remains alive. */
        const SimSlotDescriptor *simTarget_ {nullptr};
        /** @brief Account/binding facts revalidated before effects. */
        std::optional<SimPrimaryTargetFacts> simFacts_ {};
        /** @brief Radio observation used to select the branch. */
        std::optional<SimPrimaryRadioObservation> simObservation_ {};
        /** @brief Routing member selected for the target logical endpoint. */
        std::optional<SimRadioProtocolMember> simTargetMember_ {};
        /** @brief Route chosen by PlanPreparedPrimarySwitch. */
        SimPrimarySwitchMode simMode_ {SimPrimarySwitchMode::AlreadyPrimary};
        /** @return Radio domain of the target. ReadInitialPrimarySwitchTarget proved that it has one. */
        const SimRadioDomainId &Domain() const { return *simTarget_->simRadioDomain_; }
    };
    /**
     * @brief Mutable state retained for one in-flight or reconciling Primary switch.
     *
     * Step, binding, protocol session, member set, old parameters, scheduler
     * generations, and late evidence all belong to the original request. The
     * entry is erased only after its device/Store responsibility is settled.
     */
    struct PendingPrimarySwitch {
        /** Current device step. A result for any other step or attempt does not belong to this state. */
        SimStepRef simStep_;
        /** Account relation captured before the first effect. */
        SimPrimaryTargetFacts simFacts_;
        SimSlotDescriptor simTarget_;
        /** Original input, including the completion route and the ownership of the preference write. */
        SimSwitchPrimaryCommand simCommand_;
        SimPrimarySwitchMode simMode_;
        /** One of the PROTOCOL_PHASE values, or zero for the dedicated command. */
        uint32_t simPhase_ {0};
        uint32_t simProtocolSession_ {0};
        /** Native member of simMembers_ that shall become the main modem. */
        uint32_t simTargetMember_ {0};
        std::vector<SimRadioProtocolMember> simMembers_;
        /** Members that have answered the current phase. */
        std::vector<SimSlotId> simCompletedMembers_;
        /** Parameters to store again when the three-phase round fails. */
        SimPrimaryParameterSnapshot simOldParameters_;
        bool simRoundFailed_ {false};
        /** Number of automatic attempts started after the first round. */
        uint32_t simAttemptCount_ {0};
        bool simRetryReady_ {false};
        bool simRetryScheduled_ {false};
        /** Scheduler generation of the armed retry; an event with another generation is obsolete. */
        uint64_t simRetryScheduleGeneration_ {0};
        std::optional<uint64_t> simRetrySchedulerTask_;
        /** Conclusive effect of a dedicated command that did not end as a normal success, kept for the settlement. */
        std::optional<SimEffectKnowledge> simLateDeviceEffect_;
        /** True while the timeout answer is delivered without the lock; settlement waits for its end. */
        bool simTimeoutDeliveryInFlight_ {false};
        /** Set when the effect was proven absent during that delivery. */
        bool simNoDeviceEffect_ {false};
        uint64_t simProtocolDeadlineGeneration_ {0};
        std::optional<uint64_t> simProtocolDeadlineTask_ {};
        /** Late answers of the current phase, by member route. */
        std::map<SimSlotId, SimRadioSwitchResult> simLateProtocolEvidence_ {};
        /** CHECK step that opened the current round; it names the round for acknowledgement and recovery. */
        std::optional<SimStepRef> simOriginalProtocolCheck_ {};
        /** Whether FINISHED was already published for the current round. */
        bool simProtocolPhaseEndStarted_ {false};
        /** Whether Radio reported that the device has ended the round. */
        bool simProtocolDeviceEnded_ {false};
        /** UPDATE received the first irreversible Device send permit for the current attempt. */
        bool simProtocolUpdatePermitted_ {false};

        bool UsesThreePhaseProtocol() const { return simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol; }
        const SimRadioDomainId &Domain() const { return *simTarget_.simRadioDomain_; }
        /** @return True when the result is the last COMPLETE answer of this very round. */
        bool EndedBy(const SimRadioSwitchResult &result) const
        {
            return result.simPhase_ == PROTOCOL_PHASE_COMPLETE && result.simCompletedProtocolCheck_ &&
                simOriginalProtocolCheck_ == result.simCompletedProtocolCheck_;
        }
    };
    /** @brief Inputs and progress of the parameter sequence that ends a Primary switch. */
    struct PrimaryParameterRun {
        /** Current step of the request; every registered write advances it. */
        SimStepRef simStep_;
        /** Admitted when no modem had to change, DevicePending after a successful device switch. */
        SimTransitionPhase simPhase_;
        const SimSwitchPrimaryCommand &simCommand_;
        const SimSlotDescriptor &simTarget_;
        const SimPrimaryTargetFacts &simFacts_;
        /** Old parameters if the three-phase route already stored the new ones before CHECK; otherwise null. */
        const SimPrimaryParameterSnapshot *simProtocolPrewrite_;
        const bool simDeviceSwitched_ {simPhase_ == SimTransitionPhase::DevicePending};
        /** Step that the device answered, kept because simStep_ moves on. */
        const SimStepRef simDeviceStep_ {simStep_};
        /** Whether the new Primary slot became visible to readers. */
        bool simPrimaryAccepted_ {false};
        /** Whether the last Store call ended without returning a result. */
        bool simStoreCallUnfinished_ {false};
        /** @return True if this sequence writes the preference. Every device route has settled it before the switch. */
        bool StoresPreference() const
        {
            return !simDeviceSwitched_ && simCommand_.simPreferenceWrite_ == SimPrimaryPreferenceWrite::ASSIGNMENT;
        }
    };
    /**
     * @brief Finds the switch that is still waiting at exactly this step.
     *
     * Replies, timers and code that has just taken the lock again use this lookup. The original request may have
     * ended or moved on in the meantime.
     *
     * @return Null when the step is no longer current.
     */
    PendingPrimarySwitch *FindPendingSwitch(const SimStepRef &step);
    /** @brief Finds a pending switch by its request, whatever step it has reached. */
    PendingPrimarySwitch *FindPendingSwitch(SimRequestId request);
    /**
     * @brief Ends a request whose effect is unknown, but keeps its roles reserved for the original evidence.
     * @param[in] request Request that can no longer succeed or fail normally.
     * @param[in] domain Radio domain of its target.
     * @param[in] from Phase that the request has reached.
     * @param[in] to Reconciling keeps the switch visible to Legacy readers as in progress. NeedsReconciliation ends it
     *               for them, although its roles stay reserved.
     */
    void RetainForReconciliation(SimRequestId request, const SimRadioDomainId &domain, SimTransitionPhase from,
        SimTransitionPhase to);
    /** @brief Frees the roles of an ended request with known effects, and forgets the request. */
    void ReleasePrimaryRequest(SimRequestId request);
    /** @brief Fails a request that needs no further completion, and releases it. */
    void EndFailedPrimaryRequest(SimRequestId request, const SimRadioDomainId &domain, SimTransitionPhase from);
    bool ReadInitialPrimarySwitchTarget(SimPrimarySwitchStartContext &context);
    bool ReadCurrentPrimarySwitchObservation(SimPrimarySwitchStartContext &context,
        std::unique_lock<std::recursive_mutex> &guard);
    bool PlanPreparedPrimarySwitch(SimPrimarySwitchStartContext &context);
    void ExecutePreparedPrimarySwitch(SimPrimarySwitchStartContext &context,
        std::unique_lock<std::recursive_mutex> &guard);
    std::optional<SimStepRef> BeginDeviceStep(const SimPrimarySwitchStartContext &context, const SimStepRef &step,
        SimTransitionPhase from, std::unique_lock<std::recursive_mutex> &guard);
    PendingPrimarySwitch MakePendingSwitch(const SimPrimarySwitchStartContext &context,
        const SimStepRef &deviceStep);
    void ExecuteDedicatedPrimarySwitch(SimPrimarySwitchStartContext &context,
        std::unique_lock<std::recursive_mutex> &guard);
    std::optional<bool> WritePrimaryPreferenceBeforeDedicatedSwitch(
        SimPrimarySwitchStartContext &simPrimarySwitchContext, SimStepRef &simPrimaryPreferenceStep,
        std::unique_lock<std::recursive_mutex> &simPrimaryCommitGuard);
    void SubmitDedicatedPrimarySwitch(const SimPrimarySwitchStartContext &context,
        const PendingPrimarySwitch &pending, bool preferenceSettled, std::unique_lock<std::recursive_mutex> &guard);
    void ExecuteThreePhasePrimarySwitch(SimPrimarySwitchStartContext &context,
        std::unique_lock<std::recursive_mutex> &guard);
    bool PrepareThreePhaseParameters(SimPrimarySwitchStartContext &context, SimStepRef &step,
        const SimPrimaryParameterSnapshot &oldParameters, std::unique_lock<std::recursive_mutex> &guard);
    void ExecuteParameterOnlyPrimarySwitch(const SimPrimarySwitchStartContext &context,
        std::unique_lock<std::recursive_mutex> &guard);
    void CompleteOnce(SimRequestId request, const SimCompletionPlan &plan, int32_t result,
        SimTerminalState terminal, std::unique_lock<std::recursive_mutex> *commit = nullptr);
    bool WriteTrackedParameter(SimTrackedParameterKey key, SimStepRef &step, const SimPrimaryTargetFacts *facts,
        bool userSet, std::unique_lock<std::recursive_mutex> &guard,
        const SimPrimaryParameterSnapshot *restore = nullptr, bool requireOpenAdmission = false,
        SimRoleIngress ingress = SimRoleIngress::PERMISSION_CHECKED, std::optional<SimSlotId> unboundDataSlot = {});
    /**
     * @brief Applies one tracked Data slot selection through the existing Assignment receipt.
     * @param[in] command Data slot and optional original subscription.
     * @param[in] binding Original account qualification, absent for an empty CMI slot.
     * @param[in] completion Retained synchronous result route.
     * @param[in] ingress Manager requests can select a slot without an account.
     */
    void SetDataRole(const SimSetRoleCommand &command, const std::optional<SimBindingRef> &binding,
        const SimCompletionPlan &completion, SimRoleIngress ingress);
    bool IsValidDataRoleTarget(const SimSetRoleCommand &command, const std::optional<SimBindingRef> &binding,
        const std::optional<SimPrimaryTargetFacts> &facts, SimRoleIngress ingress) const;
    static bool IsValidProviderRoleTarget(const SimSetRoleCommand &command,
        const std::optional<SimBindingRef> &binding, const std::optional<SimPrimaryTargetFacts> &facts);
    bool AdmitRoleProviderWrite(SimRequestId request, const SimSetRoleCommand &command,
        const std::optional<SimPrimaryTargetFacts> &facts);
    SimLegacyRoleResult AcceptRoleProviderOutcome(const SimSetRoleCommand &command,
        const std::optional<SimPrimaryTargetFacts> &facts, const SimRoleProviderOutcome &outcome,
        SimRoleIngress ingress, std::unique_lock<std::recursive_mutex> &guard);
    /**
     * @brief Runs a local effect while the account of the request is still current.
     * @param[in] facts Account facts captured at the start. Without an account there is nothing to become outdated,
     *                  and the action always runs.
     * @param[in] action Short effect without I/O.
     * @return Whether the action ran.
     */
    bool RunWhileTargetCurrent(const std::optional<SimPrimaryTargetFacts> &facts,
        const std::function<void()> &action) const;
    /**
     * @brief Resolves effective Voice and SMS bindings from the same active-account scan.
     * @param[in] voice Stored Voice preference, if present.
     * @param[in] sms Stored SMS preference, if present.
     * @return Voice and SMS bindings in that order. Only SMS falls back to the first active slot.
     * @pre The caller holds the Assignment commit lock.
     */
    std::array<std::optional<SimBindingRef>, 2> FindEffectiveCallMessageBindings(
        std::optional<SimSubscriptionId> voice, std::optional<SimSubscriptionId> sms) const;
    bool RestoreTrackedPrimary(SimStepRef &step, const SimPrimaryTargetFacts &facts,
        const SimPrimaryParameterSnapshot &old, std::unique_lock<std::recursive_mutex> &guard);
    bool PrepareTrackedProtocolParameters(SimStepRef &step, const SimPrimaryTargetFacts &facts,
        const SimPrimaryParameterSnapshot &old, std::optional<bool> preference,
        std::unique_lock<std::recursive_mutex> &guard);
    void FailProtocolPreparation(SimRequestId request, const SimRadioDomainId &domain, SimTransitionPhase phase,
        const SimCompletionPlan &completion, std::unique_lock<std::recursive_mutex> &guard);
    bool ContinuePrimaryRestore(SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard);
    void AcceptRestoredPrimaryProjection(const SimPrimaryParameterSnapshot &old);
    void RunTrackedPrimaryParameters(PrimaryParameterRun run, std::unique_lock<std::recursive_mutex> &guard);
    bool WriteRunParameter(SimTrackedParameterKey key, PrimaryParameterRun &run,
        std::unique_lock<std::recursive_mutex> &guard);
    bool StoreAndPublishPrimary(PrimaryParameterRun &run, std::unique_lock<std::recursive_mutex> &guard);
    bool StoreAndPublishDefaultData(PrimaryParameterRun &run, std::unique_lock<std::recursive_mutex> &guard);
    void SettlePrimaryParameters(const PrimaryParameterRun &run, bool success,
        std::unique_lock<std::recursive_mutex> &guard);
    SimTrackedParameterEvidence *FindUnsettledWrite(const SimTrackedParameterOperation &operation);
    void SettleReconciledParameters(SimStepRef step, std::unique_lock<std::recursive_mutex> &guard);
    void FinishProtocolPhase(const SimStepRef &step, const SimRadioDomainId &domain,
        std::unique_lock<std::recursive_mutex> &guard);
    bool ScheduleProtocolRetry(SimRequestId request, uint32_t attempt, std::unique_lock<std::recursive_mutex> &guard);
    bool ArmProtocolDeadline(const SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard);
    void CancelProtocolDeadline(const SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard);
    void CancelScheduledTask(std::optional<uint64_t> task, std::unique_lock<std::recursive_mutex> &guard);
    /** @brief Distinguishes legacy compatibility timeout from scheduler deadline expiry. */
    enum class PrimarySwitchExpirationSource { LEGACY_WAIT_BUDGET, PROTOCOL_DEADLINE };
    bool AcceptExpiration(const PendingPrimarySwitch &pending, const SimRuntimeOperation &operation,
        PrimarySwitchExpirationSource source);
    bool ExpirePrimarySwitch(SimRequestId request, PrimarySwitchExpirationSource source,
        std::unique_lock<std::recursive_mutex> &guard);
    /** @brief Provider write receipt and its protected role write members. */
    struct RoleProviderReceipt {
        /** @brief Exact original operation and latest outcome. */
        SimRoleProviderEvidence simEvidence_;
        /** @brief Conflict-admission members owned by the request. */
        uint32_t simWriteSet_;
        /** @brief Whether the receipt has entered asynchronous Provider reconciliation. */
        bool simReconcilable_ {false};
    };
    /** @brief Voice/SMS Provider receipts indexed by the role enum order. */
    std::array<std::optional<RoleProviderReceipt>, 2> simRoleProviderReceipts_;
    // Original Controller broadcast identities. Provider startup preferences do not advance them.
    std::array<std::optional<SimSubscriptionId>, 2> simAnnouncedRoleSubscriptions_ {};
    /** @brief Manager preference projection is enabled only by pre-publication startup. */
    bool simHasManagerRoleProjection_ {false};
    const bool simSupportsRoleProvider_;
    const bool simHasIndependentRoleTransactions_;
    const SimSlotCatalog &simSlotCatalog_;
    const SimPrimarySwitchScope simPrimarySwitchScope_;
    const SimRuntimeEpoch simReloadEpoch_;
    /** @brief Sole outstanding tracked Primary or default-Data projection receipt. */
    std::optional<SimPrimaryProjectionReceipt> simPrimaryProjectionReceipt_;
    /** @brief Non-thread-safe aggregate state owned under the commit mutex. */
    SimAssignmentAggregate simAssignmentAggregate_;
    // A live Primary step lends its ticket at most once, even across duplicate File callbacks.
    std::optional<SimStepRef> simBorrowedPreferenceStep_;
    // The commit mutex protects the single occupied preference key and every unsent hint, including across Stop.
    std::optional<SimPreferenceWrite> simPreferenceWrite_;
    std::vector<SimPreferenceHint> simPendingPreferences_;
    void AcceptPreferenceHint(const SimPreferenceHint &hint);
    std::optional<SimStepRef> AdmitPreferenceHint(const SimPreferenceHint &hint, SimSlotId slot);
    bool CanBorrowPreference(const SimStepRef &source) const;
    void ReleaseProjectionWriteSet(SimRequestId request, uint32_t members);
    void FinishPreferenceWrite();
    bool ReconcilePreferenceWrite(const SimTrackedParameterOperation &operation,
        std::unique_lock<std::recursive_mutex> &guard);
    /** @brief Request/step terminal and evidence-retention owner for this assignment epoch. */
    SimRuntimeOperationStore simRuntimeOperationStore_;
    /** @brief Borrowed Store boundary; caller retains it for the service lifetime. */
    SimAssignmentStore &simStorePort_;
    /** @brief Borrowed Radio owner boundary; caller retains it for the service lifetime. */
    SimRadioExecutionPort &simRadioPort_;
    /** @brief Borrowed compatibility output boundary. */
    SimAssignmentOutputPort &simOutputPort_;
    /** @brief Borrowed account-qualified topology boundary. */
    SimPrimaryTopologyPort &simPrimaryTopologyPort_;
    /** @brief Borrowed compatibility completion sink. */
    SimLegacyIntCompletionPort &simCompletionPort_;
    /** @brief Sole initial-role reservation and current/historical role projection owner. */
    SimAccountRoleProtocol simAccountRoleProtocol_;
    bool MatchesPendingPrimaryRadioResult(const PendingPrimarySwitch &pending,
        const SimRadioSwitchResult &result) const;
    bool ConsumeProtocolPhaseResult(PendingPrimarySwitch &pending, const SimRadioSwitchResult &result,
        std::unique_lock<std::recursive_mutex> &guard);
    void CompleteAcceptedPrimaryRadioResult(PendingPrimarySwitch &pending, const SimRadioSwitchResult &result,
        std::unique_lock<std::recursive_mutex> &guard);
    void AcknowledgeEndedProtocolRound(const std::optional<SimStepRef> &endedCheck, uint32_t protocolSession);
    void CompleteFailedProtocolRadioResult(PendingPrimarySwitch &pending, const SimRadioSwitchResult &result,
        const std::optional<SimStepRef> &endedCheck, std::unique_lock<std::recursive_mutex> &guard);
    void ScheduleFailedProtocolRadioRetry(PendingPrimarySwitch &pending, SimRequestId request,
        std::unique_lock<std::recursive_mutex> &guard);
    void CompleteTrackedPrimaryRadioSuccess(PendingPrimarySwitch &pending, const SimRadioSwitchResult &result,
        const std::optional<SimStepRef> &endedCheck, std::unique_lock<std::recursive_mutex> &guard);
    void CompleteLegacyPrimaryRadioSuccess(PendingPrimarySwitch &pending, const SimRadioSwitchResult &result,
        const std::optional<SimStepRef> &endedCheck, std::unique_lock<std::recursive_mutex> &guard);
    void CompleteUnsuccessfulPrimaryRadioResult(PendingPrimarySwitch &pending, const SimRadioSwitchResult &result,
        bool bindingCurrent, const std::optional<SimStepRef> &endedCheck,
        std::unique_lock<std::recursive_mutex> &guard);
    bool AcceptProtocolRetryDue(SimRequestId request, std::unique_lock<std::recursive_mutex> &guard);
    bool CanStartRetryRound(const PendingPrimarySwitch &round, const SimPrimaryRadioObservation &observed) const;
    bool PrepareRetryParameters(PendingPrimarySwitch &round, SimStepRef &step,
        std::unique_lock<std::recursive_mutex> &guard);
    bool StartRetryRound(PendingPrimarySwitch &round, const SimStepRef &preparedStep,
        const SimPrimaryProtocolRouting &routing, std::unique_lock<std::recursive_mutex> &guard);
    SimRadioSubmitDisposition SubmitRadioOutsideCommit(const SimRadioSwitchRequest &device,
        const SimPrimaryTargetFacts &facts, std::unique_lock<std::recursive_mutex> &guard, bool firstInAttempt);
    void FinishPrimaryWithNoDeviceEffect(const SimStepRef &step);
    bool AcceptNoDeviceEffect(const SimStepRef &original, bool reconciling, bool wholeRoundVerified);
    void FinishProtocolWithNoDeviceEffect(PendingPrimarySwitch &round, std::unique_lock<std::recursive_mutex> &guard,
        bool wholeRoundVerified = false);
    void AcceptLateRadioEvidenceLocked(const SimRadioSwitchResult &result,
        std::unique_lock<std::recursive_mutex> &guard);
    void RetainLateProtocolEvidence(PendingPrimarySwitch &round, const SimRadioSwitchResult &result,
        bool callerTimedOut, std::unique_lock<std::recursive_mutex> &guard);
    void RetainLateDedicatedEvidence(PendingPrimarySwitch &pending, const SimRadioSwitchResult &result,
        bool callerTimedOut);
    bool SubmitProtocolCheck(const SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard);
    static std::vector<SimRadioSwitchRequest> BuildProtocolRequests(const PendingPrimarySwitch &round);
    bool SubmitProtocolRound(const PendingPrimarySwitch &round, std::unique_lock<std::recursive_mutex> &guard);
    /** @brief Original request state keyed by request token; retained until effects settle. */
    std::map<uint64_t, PendingPrimarySwitch> simPendingPrimarySwitches_;
    /** @brief Weak scheduler observation; callbacks do not prolong scheduler lifetime. */
    std::weak_ptr<SimRetrySchedulerPort> simAssignmentRetrySchedulerPort_;
    bool simRetrySchedulerIsBound_ {false};
    /** @brief Atomic admission seal observed before and during scheduler/device handoffs. */
    std::atomic<bool> simIsStopping_ {false};
    uint64_t simNextRetryScheduleGeneration_ {1};
    uint32_t simNextRadioProtocolSession_ {1};
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_ASSIGNMENT_SERVICE_H
