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
/** @file Coordinates role-write admission, original device and store effects, and legacy result delivery. */

#include "role_assignment/assignment_service.h"
#include "role_assignment/primary/primary_switch_plan.h"

#include <algorithm>
#include <set>
#include "role_assignment/legacy_entry.h"

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief Returns whether call completion and applied/not-applied knowledge both settled. */
bool IsTrackedParameterEffectSettled(const SimTrackedParameterOutcome &outcome)
{
    return outcome.simCall_.simCallFinished_ && (outcome.simEffect_ == SimEffectKnowledge::ConfirmedApplied ||
        outcome.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied);
}

/** @brief Validates complete, unique modem routing for a three-phase protocol switch. */
bool CanPlanRadioProtocolSwitch(const SimPrimaryRadioObservation &observed, const SimRadioProtocolMember &target)
{
    if (!target.simCapability_ || target.simCapability_->simModemId_ <= 0 || !observed.simCurrentModemId_ ||
        target.simCapability_->simModemId_ != *observed.simCurrentModemId_ || !observed.simRouting_) {
        return false;
    }
    std::set<int32_t> modems;
    for (const auto &member : observed.simRouting_->simMembers_) {
        if (!member.simCapability_ || member.simCapability_->simModemId_ < 0 ||
            !modems.insert(member.simCapability_->simModemId_).second) {
            return false;
        }
    }
    return modems.count(0) == 1;
}
} // namespace

/** @brief Forwards the compatibility Primary entry to the assignment owner. */
SimRequestId StartLegacyPrimarySwitch(SimAssignmentService &entry, const SimSwitchPrimaryCommand &command)
{ return entry.StartPrimarySwitch(command); }

/** @brief Forwards a legacy Voice/SMS command without creating another owner. */
void SetLegacyDefaultCallMessage(SimAssignmentService &entry, const SimSetRoleCommand &command,
    const std::optional<SimBindingRef> &binding, const SimCompletionPlan &completion)
{
    entry.SetDefaultRole(command, binding, completion);
}

/** @brief Forwards a CMI role command with the Core Manager ingress, without creating another owner. */
void SetLegacyManagerRole(SimAssignmentService &entry, const SimSetRoleCommand &command,
    const std::optional<SimBindingRef> &binding, const SimCompletionPlan &completion)
{
    entry.SetDefaultRole(command, binding, completion, SimRoleIngress::CORE_MANAGER);
}

/** @brief Adapts an original binding into the tracked default-Data command. */
void SetLegacyDefaultData(SimAssignmentService &entry, const SimBindingRef &binding, const SimCompletionPlan &completion)
{
    entry.SetDefaultRole({SimDefaultRole::Data, binding.simSubscription_, binding.simSlot_}, binding, completion);
}

/** @brief Initializes the epoch-qualified owners over borrowed execution ports. */
SimAssignmentService::SimAssignmentService(const SimSlotCatalog &catalog, SimAssignmentStore &store,
    SimRadioExecutionPort &radio, SimAssignmentOutputPort &output, SimPrimaryTopologyPort &topology,
    SimLegacyIntCompletionPort &completion, SimRuntimeEpoch epoch, SimPrimarySwitchScope primaryScope)
    : simSupportsRoleProvider_(store.SupportsRoleProvider()),
      simHasIndependentRoleTransactions_(store.HasIndependentRoleTransactions()), simSlotCatalog_(catalog), simPrimarySwitchScope_(primaryScope),
      simReloadEpoch_(epoch),
      simRuntimeOperationStore_(epoch, SimRequestOwner::Assignment), simStorePort_(store), simRadioPort_(radio),
      simOutputPort_(output), simTopologyService_(topology), simCompletionPort_(completion) {}

/** @brief Claims completion once and invokes the compatibility sink outside the commit lock. */
void SimAssignmentService::CompleteOnce(SimRequestId request, const SimCompletionPlan &plan, int32_t result,
    SimTerminalState terminal, std::unique_lock<std::recursive_mutex> *commit)
{
    if (!simRuntimeOperationStore_.TryMarkTerminal(request, terminal)) { return; }
    const bool claimed = terminal == SimTerminalState::Open ? simRuntimeOperationStore_.ClaimEarlyCompletion(request) :
        simRuntimeOperationStore_.ClaimCompletion(request);
    if (claimed) {
        if (commit) { commit->unlock(); }
        simCompletionPort_.CompleteLegacyInt(plan, result);
        if (commit) { commit->lock(); }
    }
}

/** @brief Retains only a weak scheduler observation for retry callbacks. */
void SimAssignmentService::BindRetryScheduler(const std::shared_ptr<SimRetrySchedulerPort> &scheduler)
{
    simAssignmentRetrySchedulerPort_ = scheduler;
    simRetrySchedulerIsBound_ = static_cast<bool>(scheduler);
}

/** @brief Schedules a generation-qualified retry and revalidates state after scheduler registration. */
bool SimAssignmentService::ScheduleProtocolRetry(SimRequestId request, uint32_t attempt,
    std::unique_lock<std::recursive_mutex> &guard)
{
    auto pending = simPendingPrimarySwitches_.find(request.simValue_);
    if (pending == simPendingPrimarySwitches_.end() || pending->second.simRetryScheduled_ || simIsStopping_) { return false; }
    if (!simRetrySchedulerIsBound_) {
        pending->second.simRetryReady_ = true;
        return true;
    }
    const auto scheduler = simAssignmentRetrySchedulerPort_.lock();
    const std::weak_ptr<SimAssignmentService> self = weak_from_this();
    const std::weak_ptr<SimScheduledRetrySink> sink(self);
    if (!scheduler || sink.expired()) { return false; }
    const uint64_t generation = simNextRetryScheduleGeneration_++;
    const SimScheduledRetryEvent event {request, generation, attempt};
    pending->second.simRetryReady_ = true;
    pending->second.simRetryScheduled_ = true;
    pending->second.simRetryScheduleGeneration_ = generation;
    guard.unlock();
    const auto task = scheduler->ScheduleRetry(event, LEGACY_PRIMARY_PROTOCOL_RETRY_MS, sink);
    guard.lock();
    pending = simPendingPrimarySwitches_.find(request.simValue_);
    if (pending == simPendingPrimarySwitches_.end() || !pending->second.simRetryScheduled_ ||
        pending->second.simRetryScheduleGeneration_ != generation) {
        // A callback or Stop consumed the original intent while registration was in flight.
        CancelScheduledTask(task, guard);
        return true;
    }
    if (!task) {
        pending->second.simRetryReady_ = false;
        pending->second.simRetryScheduled_ = false;
        pending->second.simRetryScheduleGeneration_ = 0;
        return false;
    }
    pending->second.simRetrySchedulerTask_ = task;
    return true;
}

/** @brief Cancels a scheduler task outside the commit lock while retaining task ownership semantics. */
void SimAssignmentService::CancelScheduledTask(std::optional<uint64_t> task,
    std::unique_lock<std::recursive_mutex> &guard)
{
    if (!task) { return; }
    const auto scheduler = simAssignmentRetrySchedulerPort_.lock();
    if (!scheduler) { return; }
    guard.unlock();
    (void)scheduler->CancelRetry(*task);
    guard.lock();
}

/** @brief Arms a generation-qualified tracked-host deadline after verifying the original step. */
bool SimAssignmentService::ArmProtocolDeadline(const SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard)
{
    if (simPrimarySwitchScope_ != SimPrimarySwitchScope::TrackedHost) { return true; }
    const auto scheduler = simAssignmentRetrySchedulerPort_.lock();
    const std::weak_ptr<SimScheduledRetrySink> sink(weak_from_this());
    if (!scheduler || sink.expired() || simIsStopping_) { return false; }
    const auto original = simPendingPrimarySwitches_.find(step.simRequest_.simValue_);
    if (original == simPendingPrimarySwitches_.end() || !(original->second.simStep_ == step)) { return false; }
    const auto generation = simNextRetryScheduleGeneration_++;
    original->second.simProtocolDeadlineGeneration_ = generation;
    const SimScheduledRetryEvent event {step.simRequest_, generation, step.simAttempt_,
        SimScheduledRetryEvent::Purpose::ProtocolDeadline};
    guard.unlock();
    const auto task = scheduler->ScheduleRetry(event, LEGACY_PRIMARY_PROTOCOL_DEADLINE_MS, sink);
    guard.lock();
    const auto pending = simPendingPrimarySwitches_.find(step.simRequest_.simValue_);
    if (pending == simPendingPrimarySwitches_.end() || !(pending->second.simStep_ == step) ||
        pending->second.simProtocolDeadlineGeneration_ != generation || simIsStopping_) {
        CancelScheduledTask(task, guard);
        return false;
    }
    pending->second.simProtocolDeadlineTask_ = task;
    return task.has_value();
}

/** @brief Invalidates and cancels the exact attempt protocol deadline. */
void SimAssignmentService::CancelProtocolDeadline(const SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard)
{
    const auto pending = simPendingPrimarySwitches_.find(step.simRequest_.simValue_);
    if (pending == simPendingPrimarySwitches_.end() || !(pending->second.simStep_.simRequest_ == step.simRequest_) ||
        pending->second.simStep_.simAttempt_ != step.simAttempt_) { return; }
    pending->second.simProtocolDeadlineGeneration_ = 0;
    const auto task = std::exchange(pending->second.simProtocolDeadlineTask_, std::nullopt);
    CancelScheduledTask(task, guard);
}

/** @brief Dispatches scheduler events only after purpose, request, generation, and attempt qualification. */
bool SimAssignmentService::AcceptScheduledProtocolRetry(const SimScheduledRetryEvent &event)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (simIsStopping_) { return false; }
    const auto pending = simPendingPrimarySwitches_.find(event.simRequest_.simValue_);
    if (event.simPurpose_ == SimScheduledRetryEvent::Purpose::ProtocolDeadline) {
        if (pending == simPendingPrimarySwitches_.end() || !(pending->second.simStep_.simRequest_ == event.simRequest_) ||
            event.simScheduleGeneration_ == 0 || pending->second.simProtocolDeadlineGeneration_ != event.simScheduleGeneration_ ||
            pending->second.simStep_.simAttempt_ != event.simAttempt_) {
            return false;
        }
        pending->second.simProtocolDeadlineGeneration_ = 0;
        pending->second.simProtocolDeadlineTask_.reset();
        return ExpirePrimarySwitch(
            event.simRequest_, PrimarySwitchExpirationSource::PROTOCOL_DEADLINE, guard);
    }
    if (pending == simPendingPrimarySwitches_.end() || !pending->second.simRetryScheduled_ ||
        pending->second.simRetryScheduleGeneration_ != event.simScheduleGeneration_ ||
        pending->second.simAttemptCount_ != event.simAttempt_ || !(pending->second.simStep_.simRequest_ == event.simRequest_)) {
        return false;
    }
    pending->second.simRetryScheduled_ = false;
    pending->second.simRetrySchedulerTask_.reset();
    return AcceptProtocolRetryDue(event.simRequest_, guard);
}

/** @brief Atomically seals new Primary admission before close processing. */
void SimAssignmentService::RequestStopAccepting()
{
    simIsStopping_.store(true, std::memory_order_release);
}

/** @brief Seals admission, retires cancellable waits, and audits pending work plus scheduler cancellation. */
SimAssignmentService::ScheduledRetryStopResult SimAssignmentService::StopAcceptingAndObserveScheduledRetries()
{
    RequestStopAccepting();
    bool noPending = false;
    {
        std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
        for (auto pending = simPendingPrimarySwitches_.begin(); pending != simPendingPrimarySwitches_.end();) {
            const auto operation = simRuntimeOperationStore_.Read(pending->second.simStep_.simRequest_);
            const bool cancellableRetry = pending->second.simRetryReady_ && pending->second.simPhase_ == 4 && operation &&
                operation->simTerminal_ == SimTerminalState::Open;
            if (!cancellableRetry) { ++pending; continue; }
            simAssignmentService_.AcceptTransitionPhase(pending->second.simTarget_.simRadioDomain_.value(),
                pending->second.simStep_.simRequest_.simValue_, SimTransitionPhase::Reconciling, SimTransitionPhase::Failed);
            simRuntimeOperationStore_.MarkTerminal(pending->second.simStep_.simRequest_, SimTerminalState::Failed);
            simAssignmentService_.ReleaseRoleWriteSet(pending->second.simStep_.simRequest_.simValue_, kPrimaryRoleWriteSet);
            simRuntimeOperationStore_.RetireAfterEvidenceRetention(pending->second.simStep_.simRequest_);
            pending = simPendingPrimarySwitches_.erase(pending);
        }
        noPending = simPendingPrimarySwitches_.empty();
    }
    bool cancellationAcknowledged = true;
    if (const auto scheduler = simAssignmentRetrySchedulerPort_.lock()) {
        cancellationAcknowledged =
            scheduler->CancelAllForOwner(simRuntimeOperationStore_.ReadRuntimeEpoch(), SimRequestOwner::Assignment);
    }
    return {noPending, cancellationAcknowledged};
}

/** @brief Compatibility wrapper returning the pending-work observation. */
bool SimAssignmentService::StopAcceptingAndCancelScheduledRetries()
{
    return StopAcceptingAndObserveScheduledRetries().simNoPending_;
}

/** @brief Reads the atomic admission seal with acquire visibility. */
bool SimAssignmentService::IsStoppingPrimaryRequests() const
{
    return simIsStopping_.load(std::memory_order_acquire);
}

/** @brief Reports whether close audit still observes an unended device step. */
bool SimAssignmentService::HasPendingDeviceEffects() const
{
    return ReadPrimaryCloseEffects().simDevice_;
}

/** @brief Snapshots device, Store, and completed-device reconciliation responsibilities. */
SimAssignmentService::PrimaryCloseEffects SimAssignmentService::ReadPrimaryCloseEffects() const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    PrimaryCloseEffects effects {false, simPrimaryProjectionReceipt_ && simPrimaryProjectionReceipt_->simWriteSet_ == kPrimaryRoleWriteSet, false};
    for (const auto &entry : simPendingPrimarySwitches_) {
        effects.simDevice_ |= !entry.second.simProtocolDeviceEnded_;
        effects.simCompletedDeviceNeedsReconciliation_ |= entry.second.simProtocolDeviceEnded_;
    }
    return effects;
}

/** @brief Copies all close-relevant retained work while holding the commit mutex. */
SimAssignmentService::CloseReceipt SimAssignmentService::ReadCloseReceipt() const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    CloseReceipt receipt;
    receipt.simPrimary_.reserve(simPendingPrimarySwitches_.size());
    for (const auto &entry : simPendingPrimarySwitches_) {
        const auto &pending = entry.second;
        receipt.simPrimary_.push_back({pending.simStep_, pending.simOriginalProtocolCheck_, pending.simProtocolSession_,
            pending.simRetrySchedulerTask_, pending.simProtocolDeadlineTask_, pending.simProtocolDeviceEnded_});
    }
    receipt.simParameterWrites_ = simPrimaryProjectionReceipt_;
    for (const auto &provider : simRoleProviderReceipts_) {
        if (provider) { receipt.simProviderWrites_.push_back(provider->simEvidence_); }
    }
    receipt.simDiscoveryRoles_ = simAccountRoleProtocol_.ReadPendingDiscoveryRoles();
    return receipt;
}

/** @brief Copies the retained Primary projection receipt under synchronization. */
std::optional<SimAssignmentService::SimPrimaryProjectionReceipt> SimAssignmentService::ReadPrimaryProjectionReceipt() const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simPrimaryProjectionReceipt_ && simPrimaryProjectionReceipt_->simWriteSet_ == kPrimaryRoleWriteSet ? simPrimaryProjectionReceipt_ : std::nullopt;
}

/** @brief Copies the retained default-Data parameter evidence. */
std::optional<SimTrackedParameterEvidence> SimAssignmentService::ReadDataParameterReceipt() const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (!simPrimaryProjectionReceipt_ || simPrimaryProjectionReceipt_->simWriteSet_ != kDefaultDataWriteSet) { return std::nullopt; }
    return simPrimaryProjectionReceipt_->simWrites_[static_cast<size_t>(SimTrackedParameterKey::DefaultData)];
}

/** @brief Admits a request, validates current binding/Radio facts, and dispatches the selected branch. */
SimRequestId SimAssignmentService::StartPrimarySwitch(const SimSwitchPrimaryCommand &command)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const bool directPrimaryUpdateOnly = simPrimarySwitchScope_ == SimPrimarySwitchScope::DirectPrimaryUpdateOnly;
    const bool trackedHost = simPrimarySwitchScope_ != SimPrimarySwitchScope::ExistingBranches;
    const SimRequestId request = simRuntimeOperationStore_.Begin(command.simTarget_, command.simCompletion_, command.simParent_);
    const auto fail = [&] {
        CompleteOnce(request, command.simCompletion_, -1, SimTerminalState::Failed, trackedHost ? &guard : nullptr);
        if (trackedHost) { simRuntimeOperationStore_.RetireAfterEvidenceRetention(request); }
    };
    if (simIsStopping_) {
        fail();
        return request;
    }
    if (command.simParent_ && command.simParent_->simRequest_.simEpoch_ != request.simEpoch_) {
        fail();
        return request;
    }
    if (!simRuntimeOperationStore_.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt)) {
        fail();
        return request;
    }
    SimPrimarySwitchStartContext context {command, request, nullptr, std::nullopt, std::nullopt, std::nullopt};
    SimPrimarySwitchMode mode {SimPrimarySwitchMode::AlreadyPrimary};
    if (!ReadInitialPrimarySwitchTarget(context) ||
        !ReadCurrentPrimarySwitchObservation(context, directPrimaryUpdateOnly, guard) ||
        !PlanPreparedPrimarySwitch(context, directPrimaryUpdateOnly, mode) ||
        (command.simManualAdmissionReserved_ && command.simManualAdmissionReserved_->load(std::memory_order_acquire))) {
        fail();
        return request;
    }
    if (simAssignmentService_.AdmitTransitionWithRoleWriteSet(*context.simTarget_, request.simValue_, kPrimaryRoleWriteSet) !=
        SimTransitionAdmission::Admitted) {
        fail();
        return request;
    }
    ExecutePreparedPrimarySwitch(context, mode, trackedHost, guard);
    return request;
}

/** @brief Resolves a catalog target, active binding, revision, and nonempty ICCID. */
bool SimAssignmentService::ReadInitialPrimarySwitchTarget(SimPrimarySwitchStartContext &context)
{
    const auto *target = simSlotCatalog_.Find(context.simCommand_.simTarget_.simSlot_);
    const auto facts = simTopologyService_.ReadPrimaryTarget(context.simCommand_.simTarget_.simSlot_);
    const bool expectedBindingUnchanged = facts && context.simCommand_.simExpectedBinding_ &&
        context.simCommand_.simExpectedBinding_->simSubscription_ == facts->simBinding_.simSubscription_ &&
        context.simCommand_.simExpectedBinding_->simSlot_ == facts->simBinding_.simSlot_ &&
        context.simCommand_.simExpectedBinding_->simBindingRevision_ == facts->simBinding_.simBindingRevision_;
    if (!target || !target->simRadioDomain_ || !facts || !facts->simActive_ ||
        !(facts->simBinding_.simSlot_ == context.simCommand_.simTarget_.simSlot_) || !expectedBindingUnchanged || facts->simIccid_.empty()) {
        return false;
    }
    context.simTarget_ = target;
    context.simFacts_ = facts;
    return true;
}

/** @brief Reads Radio outside the commit lock, then revalidates binding/topology before use. */
bool SimAssignmentService::ReadCurrentPrimarySwitchObservation(SimPrimarySwitchStartContext &context, bool directPrimaryUpdateOnly,
    std::unique_lock<std::recursive_mutex> &guard)
{
    std::optional<SimPrimaryRadioObservation> observation;
    guard.unlock();
    if (!directPrimaryUpdateOnly || simStorePort_.SupportsTrackedParameterEvidence()) {
        observation = simRadioPort_.ReadPrimaryRadioObservation(context.simCommand_.simTarget_.simSlot_);
    }
    guard.lock();
    if (!observation || simIsStopping_) {
        return false;
    }
    const auto refreshedFacts = simTopologyService_.ReadPrimaryTarget(context.simCommand_.simTarget_.simSlot_);
    const auto &facts = *context.simFacts_;
    if (!refreshedFacts || !(refreshedFacts->simBinding_.simSubscription_ == facts.simBinding_.simSubscription_) ||
        !(refreshedFacts->simBinding_.simSlot_ == facts.simBinding_.simSlot_) ||
        refreshedFacts->simBinding_.simBindingRevision_ != facts.simBinding_.simBindingRevision_ ||
        refreshedFacts->simIccid_ != facts.simIccid_ || refreshedFacts->simActive_ != facts.simActive_) {
        return false;
    }
    const auto &observed = *observation;
    const bool validObservation = observed.simSlot_ == context.simCommand_.simTarget_.simSlot_ &&
        observed.simObservationRevision_ != 0 && observed.simCurrentModemId_ && *observed.simCurrentModemId_ >= 0;
    if (!validObservation) {
        return false;
    }
    context.simObservation_ = std::move(observation);
    return true;
}

/** @brief Selects the execution mode and resolves a valid protocol target member. */
bool SimAssignmentService::PlanPreparedPrimarySwitch(SimPrimarySwitchStartContext &context, bool directPrimaryUpdateOnly,
    SimPrimarySwitchMode &mode)
{
    const auto &observed = *context.simObservation_;
    const bool alreadyOnPrimaryModem = *observed.simCurrentModemId_ == 0;
    const auto plan = PlanPrimarySwitch({*context.simTarget_, context.simCommand_.simUserSet_,
        observed.simDedicatedPrimaryRilSupported_, alreadyOnPrimaryModem, observed.simVendorMappingRequired_});
    if (!plan || (directPrimaryUpdateOnly && plan->simMode_ != SimPrimarySwitchMode::AlreadyPrimary) ||
        (!observed.simOrdinarySwitchAllowed_ && plan->simMode_ != SimPrimarySwitchMode::WithoutModemRestart) ||
        (plan->simMode_ != SimPrimarySwitchMode::AlreadyPrimary &&
        plan->simMode_ != SimPrimarySwitchMode::WithoutModemRestart &&
        plan->simMode_ != SimPrimarySwitchMode::ThreePhaseProtocol)) {
        return false;
    }
    if (plan->simMode_ != SimPrimarySwitchMode::AlreadyPrimary) {
        const auto &routing = observed.simRouting_;
        if (routing) {
            const auto member = std::find_if(routing->simMembers_.begin(), routing->simMembers_.end(),
                [&](const auto &entry) { return entry.simNativeMember_ == routing->simTargetMember_; });
            if (member != routing->simMembers_.end()) {
                context.simTargetMember_ = *member;
            }
        }
        if (!context.simTargetMember_ || (plan->simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol &&
            !CanPlanRadioProtocolSwitch(observed, *context.simTargetMember_))) {
            return false;
        }
    }
    mode = plan->simMode_;
    return true;
}

/** @brief Dispatches parameter-only, dedicated, or three-phase execution. */
void SimAssignmentService::ExecutePreparedPrimarySwitch(SimPrimarySwitchStartContext &context, SimPrimarySwitchMode mode,
    bool trackedHost, std::unique_lock<std::recursive_mutex> &guard)
{
    if (trackedHost && mode == SimPrimarySwitchMode::AlreadyPrimary) {
        RunTrackedPrimaryParameters({context.simRequest_, 1, 0}, SimTransitionPhase::Admitted, context.simCommand_,
            *context.simTarget_, *context.simFacts_, guard);
    } else if (mode == SimPrimarySwitchMode::WithoutModemRestart) {
        ExecuteDedicatedPrimarySwitch(context, mode, guard);
    } else if (mode == SimPrimarySwitchMode::ThreePhaseProtocol) {
        ExecuteThreePhasePrimarySwitch(context, guard);
    } else {
        ExecuteParameterOnlyPrimarySwitch(context);
    }
}

/** @brief Writes preference, registers the device step, and starts the dedicated handoff. */
void SimAssignmentService::ExecuteDedicatedPrimarySwitch(SimPrimarySwitchStartContext &context, SimPrimarySwitchMode mode,
    std::unique_lock<std::recursive_mutex> &guard)
{
    SimStepRef step {context.simRequest_, 1, 0};
    const auto preferenceSettled = WritePrimaryPreferenceBeforeDedicatedSwitch(context, step, guard);
    if (!preferenceSettled) {
        return;
    }
    const SimStepRef sentStep {context.simRequest_, step.simStep_ + 1, step.simAttempt_};
    if (!simRuntimeOperationStore_.AdvanceStep(step, sentStep.simStep_, sentStep.simAttempt_, std::nullopt) ||
        !simRuntimeOperationStore_.RecordRadioStep(sentStep) ||
        !simAssignmentService_.AcceptTransitionPhase(*context.simTarget_->simRadioDomain_, context.simRequest_.simValue_,
            SimTransitionPhase::Admitted, SimTransitionPhase::DevicePending)) {
        CompleteOnce(context.simRequest_, context.simCommand_.simCompletion_, -1, SimTerminalState::Failed,
            simPrimarySwitchScope_ != SimPrimarySwitchScope::ExistingBranches ? &guard : nullptr);
        if (simPrimarySwitchScope_ != SimPrimarySwitchScope::ExistingBranches) {
            simRuntimeOperationStore_.RetireAfterEvidenceRetention(context.simRequest_);
        }
        simAssignmentService_.ReleaseRoleWriteSet(context.simRequest_.simValue_, kPrimaryRoleWriteSet);
        return;
    }
    PendingPrimarySwitch pending {sentStep, *context.simFacts_, *context.simTarget_, context.simFacts_->simIccid_,
        context.simCommand_.simUserSet_, context.simCommand_.simCompletion_, mode, 0, simNextRadioProtocolSession_++,
        context.simTargetMember_->simNativeMember_, {*context.simTargetMember_}, {}, {},
        false, 0, false, false, false, 0, std::nullopt, std::nullopt};
    pending.simPreferenceWrite_ = context.simCommand_.simPreferenceWrite_;
    pending.simManualAdmissionReserved_ = context.simCommand_.simManualAdmissionReserved_;
    simPendingPrimarySwitches_.emplace(context.simRequest_.simValue_, std::move(pending));
    SubmitDedicatedPrimarySwitch(context, sentStep, *preferenceSettled, guard);
}

/**
 * @brief Tracks the standalone preference write before dedicated Radio submission.
 * @param[in] simPrimarySwitchContext Original request, including ownership of the preference write.
 * @param[in,out] simPrimaryPreferenceStep Current step, advanced by tracked parameter effects.
 * @param[in,out] simPrimaryCommitGuard Protects pending operations and is released during backend I/O.
 * @return True for a settled success or a caller-owned write, false for a settled failure, or no value
 *         if responsibility remains with reconciliation or the backend rejected registration.
 */
std::optional<bool> SimAssignmentService::WritePrimaryPreferenceBeforeDedicatedSwitch(
    SimPrimarySwitchStartContext &simPrimarySwitchContext, SimStepRef &simPrimaryPreferenceStep,
    std::unique_lock<std::recursive_mutex> &simPrimaryCommitGuard)
{
    // The original Manager continues after the Core parameter call returns, regardless of its status.
    if (simPrimarySwitchContext.simCommand_.simPreferenceWrite_ == SimPrimaryPreferenceWrite::CALLER_OWNED) {
        return true;
    }
    if (!simStorePort_.SupportsTrackedParameterEvidence()) {
        const auto simPrimaryPreferenceResult =
            simStorePort_.WriteUserPrimaryPreference(simPrimarySwitchContext.simCommand_.simUserSet_);
        if (simPrimaryPreferenceResult.simCallFinished_) {
            return simPrimaryPreferenceResult.simParameterResult_ == 0;
        }
        simAssignmentService_.AcceptTransitionPhase(
            *simPrimarySwitchContext.simTarget_->simRadioDomain_, simPrimarySwitchContext.simRequest_.simValue_,
            SimTransitionPhase::Admitted, SimTransitionPhase::Reconciling);
        simRuntimeOperationStore_.MarkTerminal(
            simPrimarySwitchContext.simRequest_, SimTerminalState::NeedsReconciliation);
        return std::nullopt;
    }
    simPrimaryProjectionReceipt_.emplace(SimPrimaryProjectionReceipt {
        simPrimarySwitchContext.simRequest_, SimPrimaryProjectionStage::Preference,
        simPrimarySwitchContext.simFacts_->simBinding_});
    const bool simTrackedPreferenceWriteReturned =
        WriteTrackedParameter(SimTrackedParameterKey::Preference, simPrimaryPreferenceStep,
            &*simPrimarySwitchContext.simFacts_, simPrimarySwitchContext.simCommand_.simUserSet_, simPrimaryCommitGuard);
    const auto &simPrimaryPreferenceWriteEvidence =
        simPrimaryProjectionReceipt_->simWrites_[static_cast<size_t>(SimTrackedParameterKey::Preference)];
    if (!simPrimaryPreferenceWriteEvidence) {
        simPrimaryProjectionReceipt_.reset();
        simAssignmentService_.AcceptTransitionPhase(
            *simPrimarySwitchContext.simTarget_->simRadioDomain_, simPrimarySwitchContext.simRequest_.simValue_,
            SimTransitionPhase::Admitted, SimTransitionPhase::Failed);
        CompleteOnce(simPrimarySwitchContext.simRequest_, simPrimarySwitchContext.simCommand_.simCompletion_, -1,
            SimTerminalState::Failed, &simPrimaryCommitGuard);
        simAssignmentService_.ReleaseRoleWriteSet(
            simPrimarySwitchContext.simRequest_.simValue_, kPrimaryRoleWriteSet);
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(simPrimarySwitchContext.simRequest_, true);
        return std::nullopt;
    }
    if (!simTrackedPreferenceWriteReturned ||
        !IsTrackedParameterEffectSettled(simPrimaryPreferenceWriteEvidence->simOutcome_)) {
        simAssignmentService_.AcceptTransitionPhase(
            *simPrimarySwitchContext.simTarget_->simRadioDomain_, simPrimarySwitchContext.simRequest_.simValue_,
            SimTransitionPhase::Admitted, SimTransitionPhase::Reconciling);
        simRuntimeOperationStore_.MarkTerminal(
            simPrimarySwitchContext.simRequest_, SimTerminalState::NeedsReconciliation);
        simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::Completion;
        CompleteOnce(simPrimarySwitchContext.simRequest_, simPrimarySwitchContext.simCommand_.simCompletion_, 83886087,
            SimTerminalState::NeedsReconciliation, &simPrimaryCommitGuard);
        simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::Preference;
        return std::nullopt;
    }
    simPrimaryProjectionReceipt_.reset();
    return true;
}

/** @brief Publishes STARTED, performs qualified handoff, and closes only a proven unsent request. */
void SimAssignmentService::SubmitDedicatedPrimarySwitch(const SimPrimarySwitchStartContext &context,
    const SimStepRef &sentStep, bool preferenceSettled, std::unique_lock<std::recursive_mutex> &guard)
{
    const SimRadioSwitchRequest device {sentStep, context.simTargetMember_->simRoute_, *context.simTarget_->simRadioDomain_,
        SimPrimarySwitchMode::WithoutModemRestart, context.simFacts_->simBinding_,
        simPendingPrimarySwitches_.at(context.simRequest_.simValue_).simProtocolSession_, 0, 1, context.simTargetMember_};
    guard.unlock();
    simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::STARTED, context.simCommand_.simUserSet_);
    guard.lock();
    const auto handoff = SubmitRadioOutsideCommit(device, *context.simFacts_, guard, /* firstInAttempt = */ true);
    if (handoff == SimRadioSubmitDisposition::HandoffAccepted) {
        return;
    }
    const auto pending = simPendingPrimarySwitches_.find(context.simRequest_.simValue_);
    const auto operation = simRuntimeOperationStore_.Read(context.simRequest_);
    if (pending == simPendingPrimarySwitches_.end() || !(pending->second.simStep_ == sentStep) || !operation) {
        return;
    }
    const bool waiting = operation->simTerminal_ == SimTerminalState::Open;
    const bool timedOut = operation->simTerminal_ == SimTerminalState::NeedsReconciliation &&
        operation->simWait_ == SimWaitState::TimedOut;
    if (handoff != SimRadioSubmitDisposition::ConfirmedNotSent || !preferenceSettled || (!waiting && !timedOut)) {
        if (waiting) {
            simAssignmentService_.AcceptTransitionPhase(*context.simTarget_->simRadioDomain_, context.simRequest_.simValue_,
                SimTransitionPhase::DevicePending, SimTransitionPhase::NeedsReconciliation);
            simRuntimeOperationStore_.MarkTerminal(context.simRequest_, SimTerminalState::NeedsReconciliation);
        }
        return;
    }
    if (waiting) {
        simAssignmentService_.AcceptTransitionPhase(*context.simTarget_->simRadioDomain_, context.simRequest_.simValue_,
            SimTransitionPhase::DevicePending, SimTransitionPhase::Failed);
        simRuntimeOperationStore_.AcceptResult(sentStep, SimEffectKnowledge::NotSent);
        simRuntimeOperationStore_.EndWait(context.simRequest_, SimWaitState::Delivered);
        simRuntimeOperationStore_.MarkTerminal(context.simRequest_, SimTerminalState::Failed);
        guard.unlock();
        simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, context.simCommand_.simUserSet_);
        guard.lock();
        CompleteOnce(context.simRequest_, context.simCommand_.simCompletion_, 83886087, SimTerminalState::Failed, &guard);
    }
    FinishPrimaryWithNoDeviceEffect(sentStep);
}

/** @brief Saves/prewrites parameters and starts the first protocol CHECK phase. */
void SimAssignmentService::ExecuteThreePhasePrimarySwitch(SimPrimarySwitchStartContext &context,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto oldParameters = ReadThreePhaseOldParameters(guard);
    if (!oldParameters || !oldParameters->simConfirmed_ || simIsStopping_ ||
        !simTopologyService_.WithCurrentPrimaryTarget(*context.simFacts_, [] {})) {
        simAssignmentService_.AcceptTransitionPhase(*context.simTarget_->simRadioDomain_, context.simRequest_.simValue_,
            SimTransitionPhase::Admitted, SimTransitionPhase::Failed);
        CompleteOnce(context.simRequest_, context.simCommand_.simCompletion_, -1, SimTerminalState::Failed, &guard);
        simAssignmentService_.ReleaseRoleWriteSet(context.simRequest_.simValue_, kPrimaryRoleWriteSet);
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(context.simRequest_, true);
        return;
    }
    SimStepRef step {context.simRequest_, 1, 0};
    if (!PrepareThreePhaseParameters(context, step, *oldParameters, guard)) {
        return;
    }
    simAssignmentService_.AcceptTransitionPhase(*context.simTarget_->simRadioDomain_, context.simRequest_.simValue_,
        SimTransitionPhase::Admitted, SimTransitionPhase::ParametersWritten);
    const SimStepRef sentStep {context.simRequest_, step.simStep_ + 1, step.simAttempt_};
    if (!simRuntimeOperationStore_.AdvanceStep(step, sentStep.simStep_, sentStep.simAttempt_, std::nullopt) ||
        !simRuntimeOperationStore_.RecordRadioStep(sentStep) ||
        !simAssignmentService_.AcceptTransitionPhase(*context.simTarget_->simRadioDomain_, context.simRequest_.simValue_,
            SimTransitionPhase::ParametersWritten, SimTransitionPhase::DevicePending)) {
        CompleteOnce(context.simRequest_, context.simCommand_.simCompletion_, -1, SimTerminalState::Failed,
            simPrimarySwitchScope_ != SimPrimarySwitchScope::ExistingBranches ? &guard : nullptr);
        if (simPrimarySwitchScope_ != SimPrimarySwitchScope::ExistingBranches) {
            simRuntimeOperationStore_.RetireAfterEvidenceRetention(context.simRequest_);
        }
        simAssignmentService_.ReleaseRoleWriteSet(context.simRequest_.simValue_, kPrimaryRoleWriteSet);
        return;
    }
    PendingPrimarySwitch pending {sentStep, *context.simFacts_, *context.simTarget_, context.simFacts_->simIccid_,
        context.simCommand_.simUserSet_, context.simCommand_.simCompletion_, SimPrimarySwitchMode::ThreePhaseProtocol, 1,
        simNextRadioProtocolSession_++, context.simTargetMember_->simNativeMember_, context.simObservation_->simRouting_->simMembers_, {},
        *oldParameters, false, 0, false, false, false, 0, std::nullopt, std::nullopt};
    pending.simManualAdmissionReserved_ = context.simCommand_.simManualAdmissionReserved_;
    simPendingPrimarySwitches_.emplace(context.simRequest_.simValue_, std::move(pending));
    guard.unlock();
    simOutputPort_.PublishPrimaryPhase(
        SimPrimaryPhaseNotification::STARTED, false); // Legacy C1 status ignores the user-set flag.
    guard.lock();
    (void)SubmitProtocolCheck(sentStep, guard);
}

/** @brief Reads restorable original parameters outside the commit lock. */
std::optional<SimPrimaryParameterSnapshot> SimAssignmentService::ReadThreePhaseOldParameters(
    std::unique_lock<std::recursive_mutex> &guard)
{
    std::optional<SimPrimaryParameterSnapshot> oldParameters;
    guard.unlock();
    oldParameters = simStorePort_.ReadPrimaryParameters();
    guard.lock();
    return oldParameters;
}

/**
 * @brief Projects Primary slot and ICCID before the protocol sends CHECK.
 * @param[in] context Original switch, binding, and preference writer.
 * @param[in,out] step Original request step advanced by tracked effects.
 * @param[in] oldParameters Confirmed original slot and ICCID used for rollback.
 * @param[in,out] guard Protects pending operations and is released during tracked backend I/O.
 * @return True when the device can proceed, false when preparation failed or needs reconciliation.
 */
bool SimAssignmentService::PrepareThreePhaseParameters(SimPrimarySwitchStartContext &context, SimStepRef &step,
    const SimPrimaryParameterSnapshot &oldParameters, std::unique_lock<std::recursive_mutex> &guard)
{
    const bool writesPreference = context.simCommand_.simPreferenceWrite_ == SimPrimaryPreferenceWrite::ASSIGNMENT;
    if (simStorePort_.SupportsTrackedParameterEvidence()) {
        const auto preference = writesPreference ? std::make_optional(context.simCommand_.simUserSet_) : std::nullopt;
        if (PrepareTrackedProtocolParameters(step, *context.simFacts_, oldParameters, preference, guard)) {
            return true;
        }
        FailProtocolPreparation(context.simRequest_, *context.simTarget_->simRadioDomain_, SimTransitionPhase::Admitted,
            context.simCommand_.simCompletion_, guard);
        return false;
    }
    const auto preference = writesPreference ?
        simStorePort_.WriteUserPrimaryPreference(context.simCommand_.simUserSet_) :
        SimAssignmentParameterResult {0, true};
    const auto primary = simStorePort_.WritePrimaryParameters(context.simTarget_->simSlot_, context.simFacts_->simIccid_);
    if (!preference.simCallFinished_ || !primary.simCallFinished_) {
        simAssignmentService_.AcceptTransitionPhase(*context.simTarget_->simRadioDomain_, context.simRequest_.simValue_,
            SimTransitionPhase::Admitted, SimTransitionPhase::Reconciling);
        simRuntimeOperationStore_.MarkTerminal(context.simRequest_, SimTerminalState::NeedsReconciliation);
        return false;
    }
    simAssignmentService_.AcceptPrimaryParameterProjection(context.simTarget_->simSlot_);
    return true;
}

/** @brief Applies Primary/Data parameter projections without a device handoff. */
void SimAssignmentService::ExecuteParameterOnlyPrimarySwitch(const SimPrimarySwitchStartContext &context)
{
    const auto retainUnknownEffect = [&](SimTransitionPhase expected) {
        simAssignmentService_.AcceptTransitionPhase(*context.simTarget_->simRadioDomain_, context.simRequest_.simValue_, expected,
            SimTransitionPhase::Reconciling);
        simRuntimeOperationStore_.MarkTerminal(context.simRequest_, SimTerminalState::NeedsReconciliation);
    };
    const auto preference = simStorePort_.WriteUserPrimaryPreference(context.simCommand_.simUserSet_);
    if (!preference.simCallFinished_) {
        retainUnknownEffect(SimTransitionPhase::Admitted);
        return;
    }
    const auto primary = simStorePort_.WritePrimaryParameters(context.simTarget_->simSlot_, context.simFacts_->simIccid_);
    if (!primary.simCallFinished_) {
        retainUnknownEffect(SimTransitionPhase::Admitted);
        return;
    }
    simAssignmentService_.AcceptPrimaryParameterProjection(context.simTarget_->simSlot_);
    simAssignmentService_.AcceptTransitionPhase(*context.simTarget_->simRadioDomain_, context.simRequest_.simValue_,
        SimTransitionPhase::Admitted, SimTransitionPhase::ParametersWritten);
    simOutputPort_.PublishMainCardChanged(context.simTarget_->simSlot_);
    const auto data = simStorePort_.WriteDefaultData(context.simTarget_->simSlot_);
    if (!data.simCallFinished_) {
        retainUnknownEffect(SimTransitionPhase::ParametersWritten);
        return;
    }
    simAssignmentService_.AcceptDataParameterProjection(context.simTarget_->simSlot_, context.simFacts_->simBinding_.simSubscription_);
    simOutputPort_.PublishDefaultDataChanged(context.simTarget_->simSlot_, context.simFacts_->simBinding_.simSubscription_);
    simAssignmentService_.AcceptTransitionPhase(*context.simTarget_->simRadioDomain_, context.simRequest_.simValue_,
        SimTransitionPhase::ParametersWritten, SimTransitionPhase::Completed);
    CompleteOnce(context.simRequest_, context.simCommand_.simCompletion_, 0, SimTerminalState::Succeeded);
    simAssignmentService_.ReleaseRoleWriteSet(context.simRequest_.simValue_, kPrimaryRoleWriteSet);
}

namespace {
using SimPrimaryProjectionStage = SimAssignmentService::SimPrimaryProjectionStage;
/** @brief Maps a tracked key to its externally visible receipt stage. */
SimPrimaryProjectionStage ParameterStage(SimTrackedParameterKey key)
{
    if (key == SimTrackedParameterKey::Preference) { return SimPrimaryProjectionStage::Preference; }
    if (key == SimTrackedParameterKey::DefaultData) { return SimPrimaryProjectionStage::DataParameters; }
    return SimPrimaryProjectionStage::PrimaryParameters;
}

/** @brief Finds the first tracked write whose effect remains unsettled. */
std::optional<SimPrimaryProjectionStage> FirstUnresolved(const SimAssignmentService::SimPrimaryProjectionReceipt &receipt)
{
    for (const auto &write : receipt.simWrites_) {
        if (write && !IsTrackedParameterEffectSettled(write->simOutcome_)) { return ParameterStage(write->simOperation_.simKey_); }
    }
    return std::nullopt;
}

/** @brief Reports whether either Primary parameter was confirmed applied. */
bool AnyPrimaryParameterApplied(const SimAssignmentService::SimPrimaryProjectionReceipt &receipt)
{
    for (const auto key : {SimTrackedParameterKey::PrimarySlot, SimTrackedParameterKey::PrimaryIccid}) {
        const auto &original = receipt.simWrites_[static_cast<size_t>(key)];
        if (original && original->simOutcome_.simEffect_ == SimEffectKnowledge::ConfirmedApplied) { return true; }
    }
    return false;
}

/** @brief Reports whether either Primary parameter operation was registered. */
bool AnyPrimaryParameterRegistered(const SimAssignmentService::SimPrimaryProjectionReceipt &receipt)
{
    return receipt.simWrites_[static_cast<size_t>(SimTrackedParameterKey::PrimarySlot)] ||
        receipt.simWrites_[static_cast<size_t>(SimTrackedParameterKey::PrimaryIccid)];
}
} // namespace

/**
 * @brief Registers one original operation, performs Store I/O unlocked, then records its outcome.
 * @param[in] key Parameter selected by the existing receipt.
 * @param[in,out] step Original request step advanced when the write is registered.
 * @param[in] facts Borrowed target facts, absent for restoration.
 * @param[in] userSet Value supplied for a Primary preference write.
 * @param[in,out] guard Assignment commit lock, released only across external I/O.
 * @param[in] restore Borrowed previous parameter snapshot for restoration, otherwise null.
 * @param[in] requireOpenAdmission Whether Stop can prevent this step before it registers.
 * @param[in] ingress CMI Data qualifies the binding without requiring activation.
 * @param[in] unboundDataSlot Valid CMI Data slot when no account qualifies the write.
 * @return Whether the original platform call finished.
 */
bool SimAssignmentService::WriteTrackedParameter(SimTrackedParameterKey key, SimStepRef &step, const SimPrimaryTargetFacts *facts,
    bool userSet, std::unique_lock<std::recursive_mutex> &guard, const SimPrimaryParameterSnapshot *restore,
    bool requireOpenAdmission, SimRoleIngress ingress, std::optional<SimSlotId> unboundDataSlot)
{
    auto &receipt = *simPrimaryProjectionReceipt_;
    auto &original = receipt.simWrites_[static_cast<size_t>(key)];
    const auto registerWrite = [&] {
        if (requireOpenAdmission && simIsStopping_) { return; }
        const bool registered = simRuntimeOperationStore_.AdvanceStep(
                step, step.simStep_ + 1, step.simAttempt_, std::nullopt) ||
            (restore && simRuntimeOperationStore_.AdvanceReconciliationStep(step, step.simStep_ + 1));
        if (registered) {
            ++step.simStep_;
            original.emplace(SimTrackedParameterEvidence {{step, key}, {}});
            receipt.simOutstanding_ = ParameterStage(key);
        }
    };
    if (restore) {
        if (simAssignmentService_.OwnsRoleWriteSet(step.simRequest_.simValue_, kPrimaryRoleWriteSet)) { registerWrite(); }
    } else if (facts && key == SimTrackedParameterKey::DefaultData && ingress == SimRoleIngress::CORE_MANAGER) {
        simTopologyService_.WithCurrentDefaultDataTarget(*facts, registerWrite);
    } else if (facts) {
        simTopologyService_.WithCurrentPrimaryTarget(*facts, registerWrite);
    } else if (unboundDataSlot && key == SimTrackedParameterKey::DefaultData && ingress == SimRoleIngress::CORE_MANAGER) {
        registerWrite();
    }
    if (!original) { return false; }

    receipt.simStoreCallInFlight_ = true;
    guard.unlock();
    const auto outcome = restore ? simStorePort_.RestorePrimaryParameter(original->simOperation_, *restore) :
        simStorePort_.WriteTrackedParameter(original->simOperation_, facts ? facts->simBinding_.simSlot_ : *unboundDataSlot,
            facts ? facts->simIccid_ : std::string {}, userSet);
    guard.lock();
    original->simOutcome_ = outcome;
    receipt.simStoreCallInFlight_ = false;
    return outcome.simCall_.simCallFinished_;
}

/** @brief Restores a valid original Primary snapshot through tracked or Legacy writes. */
bool SimAssignmentService::RestoreTrackedPrimary(SimStepRef &step, const SimPrimaryTargetFacts &facts,
    const SimPrimaryParameterSnapshot &old, std::unique_lock<std::recursive_mutex> &guard)
{
    if (!old.CanRestore()) { return true; }
    if (!simStorePort_.SupportsTrackedParameterEvidence()) {
        guard.unlock();
        const bool returned = simStorePort_.RestorePrimaryIfLegacyValid(old).simCallFinished_;
        guard.lock();
        return returned;
    }
    simPrimaryProjectionReceipt_.emplace(SimPrimaryProjectionReceipt {step.simRequest_, SimPrimaryProjectionStage::PrimaryParameters, facts.simBinding_});
    simPrimaryProjectionReceipt_->simRestore_ = old;
    if (!ContinuePrimaryRestore(step, guard)) { return false; }
    simPrimaryProjectionReceipt_.reset();
    return true;
}

/** @brief Advances tracked Primary restoration and stops on an unsettled key. */
bool SimAssignmentService::ContinuePrimaryRestore(SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard)
{
    auto &receipt = *simPrimaryProjectionReceipt_;
    for (const auto key : {SimTrackedParameterKey::PrimarySlot, SimTrackedParameterKey::PrimaryIccid}) {
        const auto &write = receipt.simWrites_[static_cast<size_t>(key)];
        if (!write) { (void)WriteTrackedParameter(key, step, nullptr, false, guard, &*receipt.simRestore_); }
        if (!write || !IsTrackedParameterEffectSettled(write->simOutcome_) ||
            write->simOutcome_.simEffect_ != SimEffectKnowledge::ConfirmedApplied) { return false; }
    }
    return true;
}

/** @brief Reprojects the saved decimal slot into aggregate state. */
void SimAssignmentService::AcceptRestoredPrimaryProjection(const SimPrimaryParameterSnapshot &old)
{
    for (const auto &slot : simSlotCatalog_.Slots()) {
        if (std::to_string(slot.simSlot_.simLegacySlotId_) == old.simSlotText_) {
            simAssignmentService_.AcceptPrimaryParameterProjection(slot.simSlot_);
            return;
        }
    }
}

/** @brief Tracks protocol prewrites and retains unresolved/restoration evidence. */
bool SimAssignmentService::PrepareTrackedProtocolParameters(SimStepRef &step, const SimPrimaryTargetFacts &facts,
    const SimPrimaryParameterSnapshot &old, std::optional<bool> preference, std::unique_lock<std::recursive_mutex> &guard)
{
    simPrimaryProjectionReceipt_.emplace(SimPrimaryProjectionReceipt {step.simRequest_, preference ? SimPrimaryProjectionStage::Preference : SimPrimaryProjectionStage::PrimaryParameters,
        facts.simBinding_});
    const auto write = [&](SimTrackedParameterKey key) {
        if (simIsStopping_) { return false; }
        (void)WriteTrackedParameter(key, step, &facts, preference.value_or(false), guard, nullptr, true);
        const auto &original = simPrimaryProjectionReceipt_->simWrites_[static_cast<size_t>(key)];
        // Legacy SavePrimaryCardInfo proceeds after completed parameter calls regardless of their return codes.
        return original && IsTrackedParameterEffectSettled(original->simOutcome_);
    };
    const bool ready = (!preference || write(SimTrackedParameterKey::Preference)) &&
        write(SimTrackedParameterKey::PrimarySlot) && write(SimTrackedParameterKey::PrimaryIccid) &&
        !simIsStopping_ && simTopologyService_.WithCurrentPrimaryTarget(facts, [&] {
            simAssignmentService_.AcceptPrimaryParameterProjection(facts.simBinding_.simSlot_);
        });
    if (ready) {
        simPrimaryProjectionReceipt_.reset();
        return true;
    }
    if (const auto unresolved = FirstUnresolved(*simPrimaryProjectionReceipt_)) {
        simPrimaryProjectionReceipt_->simOutstanding_ = *unresolved;
        if (old.CanRestore() && AnyPrimaryParameterRegistered(*simPrimaryProjectionReceipt_)) {
            simPrimaryProjectionReceipt_->simRestore_ = old;
            simPrimaryProjectionReceipt_->simRestoreAfterPrewrite_ = true;
        }
        return false;
    }
    const bool mustRestore = AnyPrimaryParameterApplied(*simPrimaryProjectionReceipt_);
    simPrimaryProjectionReceipt_.reset();
    if (mustRestore && RestoreTrackedPrimary(step, facts, old, guard)) { AcceptRestoredPrimaryProjection(old); }
    return false;
}

/** @brief Completes failed or reconciliation-required preparation while retaining evidence. */
void SimAssignmentService::FailProtocolPreparation(SimRequestId request, const SimRadioDomainId &domain, SimTransitionPhase phase,
    const SimCompletionPlan &completion, std::unique_lock<std::recursive_mutex> &guard)
{
    if (simPrimaryProjectionReceipt_) {
        simAssignmentService_.AcceptTransitionPhase(domain, request.simValue_, phase, SimTransitionPhase::Reconciling);
        const auto simOutstanding_ = simPrimaryProjectionReceipt_->simOutstanding_;
        simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::Completion;
        CompleteOnce(request, completion, 83886087, SimTerminalState::NeedsReconciliation, &guard);
        simPrimaryProjectionReceipt_->simOutstanding_ = simOutstanding_;
        return;
    }
    simAssignmentService_.AcceptTransitionPhase(domain, request.simValue_, phase, SimTransitionPhase::Failed);
    CompleteOnce(request, completion, 83886087, SimTerminalState::Failed, &guard);
    simAssignmentService_.ReleaseRoleWriteSet(request.simValue_, kPrimaryRoleWriteSet);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(request, true);
}

/** @brief Executes tracked post-Radio/Data phases, publications, and reconciliation retention. */
void SimAssignmentService::RunTrackedPrimaryParameters(SimStepRef step, SimTransitionPhase phase, const SimSwitchPrimaryCommand &command,
    const SimSlotDescriptor &target, const SimPrimaryTargetFacts &facts, std::unique_lock<std::recursive_mutex> &guard,
    const SimPrimaryParameterSnapshot *protocolPrewrite)
{
    const auto request = step.simRequest_;
    const auto deviceStep = step;
    const bool prewritten = protocolPrewrite != nullptr;
    const bool completedRadio = phase == SimTransitionPhase::DevicePending;
    const bool writesPreference = command.simPreferenceWrite_ == SimPrimaryPreferenceWrite::ASSIGNMENT;
    const auto firstStage = completedRadio || !writesPreference ?
        SimPrimaryProjectionStage::PrimaryParameters : SimPrimaryProjectionStage::Preference;
    simPrimaryProjectionReceipt_.emplace(SimPrimaryProjectionReceipt {request, firstStage, facts.simBinding_});
    auto &receipt = *simPrimaryProjectionReceipt_;
    bool callDidNotReturn = false;
    const auto write = [&](SimTrackedParameterKey key) {
        const bool returned = WriteTrackedParameter(key, step, &facts, command.simUserSet_, guard);
        const auto &original = receipt.simWrites_[static_cast<size_t>(key)];
        callDidNotReturn = original && !returned;
        return returned && (!prewritten || (original && IsTrackedParameterEffectSettled(original->simOutcome_)));
    };
    const auto publish = [&](SimPrimaryProjectionStage stage, const auto &commit, const auto &notify) {
        if (!simTopologyService_.WithCurrentPrimaryTarget(facts, [&] {
            commit();
            receipt.simOutstanding_ = stage;
        })) { return false; }
        guard.unlock();
        notify();
        guard.lock();
        return true;
    };

    bool announcePrimary = false;
    bool mainAdmitted = false;
    // Preserve the original treatment of completed parameter return codes.
    const bool success = (completedRadio || !writesPreference || write(SimTrackedParameterKey::Preference)) &&
        (prewritten || (write(SimTrackedParameterKey::PrimarySlot) && write(SimTrackedParameterKey::PrimaryIccid))) &&
        publish(SimPrimaryProjectionStage::MainNotification, [&] {
            mainAdmitted = true;
            simAssignmentService_.AcceptPrimaryParameterProjection(target.simSlot_);
            announcePrimary = simAssignmentService_.ClaimPrimaryAnnouncement(target.simSlot_, facts.simBinding_.simSubscription_);
            simAssignmentService_.AcceptTransitionPhase(*target.simRadioDomain_, request.simValue_, phase,
                SimTransitionPhase::ParametersWritten);
            phase = SimTransitionPhase::ParametersWritten;
        }, [&] {
            if (announcePrimary) { simOutputPort_.PublishMainCardChanged(target.simSlot_, facts.simBinding_.simSubscription_); }
        }) &&
        write(SimTrackedParameterKey::DefaultData) && publish(SimPrimaryProjectionStage::DataNotification,
            [&] { simAssignmentService_.AcceptDataParameterProjection(target.simSlot_, facts.simBinding_.simSubscription_); },
            [&] {
                simOutputPort_.PublishDefaultDataChanged(target.simSlot_, facts.simBinding_.simSubscription_);
                // The Manager path retains the Legacy behavior event for all Data changes made by Primary.
                if (prewritten || !writesPreference) {
                    simOutputPort_.ReportDefaultDataSelection(target.simSlot_);
                }
            });
    if (prewritten && !mainAdmitted) {
        simPrimaryProjectionReceipt_.reset();
        if (RestoreTrackedPrimary(step, facts, *protocolPrewrite, guard)) {
            AcceptRestoredPrimaryProjection(*protocolPrewrite);
        }
        FinishProtocolPhase(deviceStep, *target.simRadioDomain_, guard);
        FailProtocolPreparation(request, *target.simRadioDomain_, phase, command.simCompletion_, guard);
        return;
    }
    receipt.simBusinessSucceeded_ = success;
    const auto unsettled = FirstUnresolved(receipt);
    simAssignmentService_.AcceptTransitionPhase(*target.simRadioDomain_, request.simValue_, phase, unsettled ?
        SimTransitionPhase::Reconciling : (success ? SimTransitionPhase::Completed : SimTransitionPhase::Failed));
    const auto terminal = unsettled ? SimTerminalState::NeedsReconciliation :
        (success ? SimTerminalState::Succeeded : SimTerminalState::Failed);

    if (completedRadio) {
        simRuntimeOperationStore_.MarkTerminal(request, terminal);
        receipt.simOutstanding_ = SimPrimaryProjectionStage::Completion;
        if (prewritten) {
            FinishProtocolPhase(deviceStep, *target.simRadioDomain_, guard);
        } else {
            guard.unlock();
            simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, command.simUserSet_);
            guard.lock();
        }
    }
    const auto *sync = std::get_if<SimSynchronousCompletionRoute>(&command.simCompletion_.simRoute_);
    if (completedRadio || !callDidNotReturn || (sync && sync->simWaiter_.simOrigin_ == SimSynchronousWaitRef::Origin::ModuleRole)) {
        receipt.simOutstanding_ = SimPrimaryProjectionStage::Completion;
        const int32_t failure = completedRadio ? 83886087 : -1;
        if (prewritten && success && deviceStep.simAttempt_ != 0 && command.simCompletion_.simAccountNotificationOnWholeSuccess_) {
            guard.unlock();
            simCompletionPort_.NotifyRetriedPrimarySuccess();
            guard.lock();
        }
        CompleteOnce(request, command.simCompletion_, success ? 0 : failure, terminal, &guard);
    } else {
        simRuntimeOperationStore_.MarkTerminal(request, terminal);
    }
    if (unsettled) {
        receipt.simOutstanding_ = *unsettled;
        return;
    }
    simAssignmentService_.ReleaseRoleWriteSet(request.simValue_, kPrimaryRoleWriteSet);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(request, completedRadio);
    simPrimaryProjectionReceipt_.reset();
}

/** @brief Cancels the deadline, publishes FINISHED, and ends original sense-switch ownership once. */
void SimAssignmentService::FinishProtocolPhase(const SimStepRef &step, const SimRadioDomainId &domain,
    std::unique_lock<std::recursive_mutex> &guard)
{
    if (const auto pending = simPendingPrimarySwitches_.find(step.simRequest_.simValue_);
        pending != simPendingPrimarySwitches_.end() && pending->second.simStep_.simRequest_ == step.simRequest_ &&
        pending->second.simStep_.simAttempt_ == step.simAttempt_) {
        if (pending->second.simProtocolPhaseEndStarted_) { return; }
        pending->second.simProtocolPhaseEndStarted_ = true;
    }
    CancelProtocolDeadline(step, guard);
    guard.unlock();
    simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, false);
    simRadioPort_.EndLegacySenseSwitch(step, domain);
    // The original C1 FINISHED owns submission only. Status evidence never completes Primary.
    if (simProtocolRefresh_) { simProtocolRefresh_(step); }
    guard.lock();
}

/** @brief Accepts fresh Store evidence only for the exact retained original operation. */
bool SimAssignmentService::ReconcileTrackedParameter(const SimTrackedParameterOperation &operation)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto index = static_cast<size_t>(operation.simKey_);
    if (!simPrimaryProjectionReceipt_ || simPrimaryProjectionReceipt_->simOutstanding_ == SimPrimaryProjectionStage::Completion || simPrimaryProjectionReceipt_->simStoreCallInFlight_ ||
        index >= simPrimaryProjectionReceipt_->simWrites_.size()) { return false; }
    const auto context = simRuntimeOperationStore_.Read(operation.simOriginal_.simRequest_);
    if (!context || context->simTerminal_ != SimTerminalState::NeedsReconciliation) { return false; }
    auto original = simPrimaryProjectionReceipt_->simWrites_[index];
    if (!original || !(original->simOperation_ == operation) ||
        IsTrackedParameterEffectSettled(original->simOutcome_)) { return false; }
    guard.unlock();
    const auto evidence = simStorePort_.ReadTrackedParameterEvidence(operation);
    guard.lock();
    if (!simPrimaryProjectionReceipt_ || simPrimaryProjectionReceipt_->simOutstanding_ == SimPrimaryProjectionStage::Completion || simPrimaryProjectionReceipt_->simStoreCallInFlight_) { return false; }
    original = simPrimaryProjectionReceipt_->simWrites_[index];
    if (!original || !(original->simOperation_ == operation) ||
        IsTrackedParameterEffectSettled(original->simOutcome_)) { return false; }
    if (!evidence || !(evidence->simOperation_ == operation) ||
        !IsTrackedParameterEffectSettled(evidence->simOutcome_)) { return false; }
    if (original->simOutcome_.simEffect_ != SimEffectKnowledge::Unknown && original->simOutcome_.simEffect_ != evidence->simOutcome_.simEffect_) {
        return false;
    }
    simPrimaryProjectionReceipt_->simWrites_[index]->simOutcome_ = evidence->simOutcome_;
    if (simPrimaryProjectionReceipt_->simRestore_ && !simPrimaryProjectionReceipt_->simRestoreAfterPrewrite_) {
        auto step = context->simContext_.simStep_;
        if (!ContinuePrimaryRestore(step, guard)) { return true; }
        AcceptRestoredPrimaryProjection(*simPrimaryProjectionReceipt_->simRestore_);
    }
    const auto unsettled = FirstUnresolved(*simPrimaryProjectionReceipt_);
    if (unsettled) {
        simPrimaryProjectionReceipt_->simOutstanding_ = *unsettled;
        return true;
    }
    if (simPrimaryProjectionReceipt_->simRestoreAfterPrewrite_ && AnyPrimaryParameterApplied(*simPrimaryProjectionReceipt_)) {
        simPrimaryProjectionReceipt_->simWrites_ = {};
        simPrimaryProjectionReceipt_->simRestoreAfterPrewrite_ = false;
        simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::PrimaryParameters;
        auto step = context->simContext_.simStep_;
        if (!ContinuePrimaryRestore(step, guard)) { return true; }
        AcceptRestoredPrimaryProjection(*simPrimaryProjectionReceipt_->simRestore_);
    }
    const auto request = simPrimaryProjectionReceipt_->simRequest_;
    if (simPrimaryProjectionReceipt_->simWriteSet_ == kPrimaryRoleWriteSet) {
        const auto *target = simSlotCatalog_.Find(simPrimaryProjectionReceipt_->simBinding_->simSlot_);
        simAssignmentService_.AcceptTransitionPhase(*target->simRadioDomain_, request.simValue_, SimTransitionPhase::Reconciling,
            simPrimaryProjectionReceipt_->simBusinessSucceeded_ ? SimTransitionPhase::Completed : SimTransitionPhase::Failed);
    }
    simAssignmentService_.ReleaseRoleWriteSet(request.simValue_, simPrimaryProjectionReceipt_->simWriteSet_);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
    simPrimaryProjectionReceipt_.reset();
    return true;
}


/** @brief Builds a legacy projection from accepted aggregate state and active topology. */
SimAssignmentView SimAssignmentService::ReadLegacyAssignment() const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    SimAssignmentView view {};
    const auto &slots = simSlotCatalog_.Slots();
    for (const auto &slot : slots) {
        if (slot.simRadioDomain_ && simAssignmentService_.IsSwitchInProgress(*slot.simRadioDomain_)) {
            view.simPrimarySwitchInProgress_ = true;
        }
    }
    view.simLastPrimary_ = simAssignmentService_.ReadLastPrimary();
    view.simLastData_ = simAssignmentService_.ReadLastData();
    if (const auto data = simAssignmentService_.ReadRoleSelection(SimDefaultRole::Data)) {
        view.simDefaultData_ = data->simEffective_;
    }
    const auto voice = simAssignmentService_.ReadRoleSelection(SimDefaultRole::Voice);
    const auto sms = simAssignmentService_.ReadRoleSelection(SimDefaultRole::Sms);
    if (voice) { view.simVoicePreference_ = voice->simPreference_; }
    if (sms) { view.simSmsPreference_ = sms->simPreference_; }
    if (simSupportsRoleProvider_) {
        const auto [voiceBinding, smsBinding] =
            FindEffectiveCallMessageBindings(view.simVoicePreference_, view.simSmsPreference_);
        if (voiceBinding) { view.simDefaultVoice_ = voiceBinding->simSubscription_; }
        if (smsBinding) { view.simDefaultSms_ = smsBinding->simSubscription_; }
    } else {
        view.simDefaultVoice_ = view.simVoicePreference_;
        view.simDefaultSms_ = view.simSmsPreference_;
    }
    view.simAssignmentRevision_ = simAssignmentService_.Revision();
    return view;
}

/** @see SimAssignmentService::FindEffectiveCallMessageBindings */
std::array<std::optional<SimBindingRef>, 2> SimAssignmentService::FindEffectiveCallMessageBindings(
    std::optional<SimSubscriptionId> voice, std::optional<SimSubscriptionId> sms) const
{
    std::optional<SimBindingRef> firstActive;
    std::optional<SimBindingRef> voiceBinding;
    std::optional<SimBindingRef> smsBinding;
    for (const auto &slot : simSlotCatalog_.Slots()) {
        const auto target = simTopologyService_.ReadPrimaryTarget(slot.simSlot_);
        if (!target || !target->simActive_) {
            continue;
        }
        const auto &binding = target->simBinding_;
        if (!firstActive || binding.simSlot_ < firstActive->simSlot_) {
            firstActive = binding;
        }
        if (voice == binding.simSubscription_ && (!voiceBinding || binding.simSlot_ < voiceBinding->simSlot_)) {
            voiceBinding = binding;
        }
        if (sms == binding.simSubscription_ && (!smsBinding || binding.simSlot_ < smsBinding->simSlot_)) {
            smsBinding = binding;
        }
    }
    return {voiceBinding, smsBinding ? smsBinding : firstActive};
}

void SimAssignmentService::InitializeManagerRoleProjection(
    std::optional<SimSubscriptionId> voice, std::optional<SimSubscriptionId> sms)
{
    // Factory startup runs before publication, so external parameter reads need no commit lock.
    const auto slot = simStorePort_.ReadDefaultDataSlot();
    const auto data = simTopologyService_.ReadPrimaryTarget(slot);
    simAssignmentService_.AcceptDataParameterProjection(slot,
        data ? std::make_optional(data->simBinding_.simSubscription_) : std::nullopt);
    simAssignmentService_.AcceptRoleSelection({SimDefaultRole::Voice, voice, voice}, simAssignmentService_.Revision());
    simAssignmentService_.AcceptRoleSelection({SimDefaultRole::Sms, sms, sms}, simAssignmentService_.Revision());
    simHasManagerRoleProjection_ = true;
}

SimSlotId SimAssignmentService::ReadManagerRoleSlot(SimDefaultRole role) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (role == SimDefaultRole::Data) {
        return simAssignmentService_.ReadLastData().value_or(SimSlotId {0});
    }
    const auto voice = simAssignmentService_.ReadRoleSelection(SimDefaultRole::Voice);
    const auto sms = simAssignmentService_.ReadRoleSelection(SimDefaultRole::Sms);
    const auto [voiceBinding, smsBinding] =
        FindEffectiveCallMessageBindings(voice ? voice->simPreference_ : std::nullopt,
            sms ? sms->simPreference_ : std::nullopt);
    const auto &selected = role == SimDefaultRole::Voice ? voiceBinding : smsBinding;
    return selected ? selected->simSlot_ : SimSlotId {-1};
}

/** @brief Executes the overload-specific Voice/SMS, Provider, or tracked Data role flow. */
int32_t SimAssignmentService::SetDefaultRole(const SimSetRoleCommand &command)
{
    // Retain the old recording-store component tests. Formal and Provider graphs use original operations.
    if (command.simRole_ == SimDefaultRole::Data || simPrimarySwitchScope_ != SimPrimarySwitchScope::ExistingBranches ||
        simSupportsRoleProvider_) { return -1; }
    const uint32_t members = command.simRole_ == SimDefaultRole::Voice ? kVoiceParameters : kSmsParameters;
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (simIsStopping_) { return -1; }
    const uint64_t ownerToken = ~uint64_t {0} - simNextAssignmentConflictToken_++;
    if (!simAssignmentService_.AdmitRoleWriteSet(ownerToken, members)) { return -1; }
    guard.unlock();
    const auto result = simStorePort_.WriteDefaultRole(command);
    guard.lock();
    if (result.simCallFinished_ && result.simWriteConfirmed_ && result.simLegacyResult_ == 0) {
        simAssignmentService_.AcceptRoleSelection({command.simRole_, command.simSubscription_, command.simSubscription_},
            simAssignmentService_.Revision());
    }
    if (result.simCallFinished_) { simAssignmentService_.ReleaseRoleWriteSet(ownerToken, members); }
    return result.simLegacyResult_;
}

/** @see SimAssignmentService::SetDefaultRole */
void SimAssignmentService::SetDefaultRole(const SimSetRoleCommand &command, const SimBindingRef &binding,
    const SimCompletionPlan &completion, SimRoleIngress ingress)
{
    SetDataRole(command, binding, completion, ingress);
}

/** @see SimAssignmentService::SetDataRole */
void SimAssignmentService::SetDataRole(const SimSetRoleCommand &command, const std::optional<SimBindingRef> &binding,
    const SimCompletionPlan &completion, SimRoleIngress ingress)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto slot = command.simLegacySlot_;
    const auto request = simRuntimeOperationStore_.Begin(binding ?
        SimResolvedTarget {SimSubscriptionTarget {binding->simSubscription_}} : SimResolvedTarget {SimSlotTarget {slot}},
        completion, std::nullopt);
    auto step = SimStepRef {request, 0, 0};
    const auto facts = binding ? simTopologyService_.ReadPrimaryTarget(slot) : std::nullopt;
    const bool validTarget = command.simRole_ == SimDefaultRole::Data && (binding ?
        facts && command.simSubscription_ == binding->simSubscription_ && slot == binding->simSlot_ &&
            facts->simBinding_.simSubscription_ == binding->simSubscription_ &&
            facts->simBinding_.simBindingRevision_ == binding->simBindingRevision_ :
        ingress == SimRoleIngress::CORE_MANAGER && !command.simSubscription_ && simSlotCatalog_.Find(slot));
    if (simIsStopping_ || !simStorePort_.SupportsTrackedParameterEvidence() || !validTarget ||
        !simAssignmentService_.AdmitRoleWriteSet(request.simValue_, kDefaultDataWriteSet)) {
        CompleteOnce(request, completion, -1, SimTerminalState::Failed, &guard);
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
        return;
    }

    simPrimaryProjectionReceipt_.emplace(SimPrimaryProjectionReceipt {request, SimPrimaryProjectionStage::DataParameters, binding, {}, false, kDefaultDataWriteSet});
    auto &receipt = *simPrimaryProjectionReceipt_;
    const bool returned = WriteTrackedParameter(SimTrackedParameterKey::DefaultData, step, facts ? &*facts : nullptr,
        false, guard, nullptr, false, ingress, binding ? std::nullopt : std::make_optional(slot));
    const auto unsettled = FirstUnresolved(receipt);
    const auto accept = [&] {
        simAssignmentService_.AcceptDataParameterProjection(slot, command.simSubscription_);
        receipt.simOutstanding_ = SimPrimaryProjectionStage::DataNotification;
    };
    // A completed Legacy parameter error still updates the visible slot; pending effects stay with their request.
    bool success = returned;
    if (returned && facts) {
        success = ingress == SimRoleIngress::CORE_MANAGER ?
            simTopologyService_.WithCurrentDefaultDataTarget(*facts, accept) :
            simTopologyService_.WithCurrentPrimaryTarget(*facts, accept);
    } else if (returned) {
        accept();
    }
    if (success) {
        guard.unlock();
        // CD-ROLE-02 publishes a subscription event only for an originally qualified identity.
        if (binding) { simOutputPort_.PublishDefaultDataChanged(slot, binding->simSubscription_); }
        simOutputPort_.ReportDefaultDataSelection(slot);
        guard.lock();
    }

    receipt.simBusinessSucceeded_ = success;
    receipt.simOutstanding_ = SimPrimaryProjectionStage::Completion;
    CompleteOnce(request, completion, success ? 0 : -1, unsettled ? SimTerminalState::NeedsReconciliation :
        (success ? SimTerminalState::Succeeded : SimTerminalState::Failed), &guard);
    if (unsettled) {
        receipt.simOutstanding_ = *unsettled;
        return;
    }
    simAssignmentService_.ReleaseRoleWriteSet(request.simValue_, kDefaultDataWriteSet);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
    simPrimaryProjectionReceipt_.reset();
}

/**
 * @brief Routes Data to its tracked write or persists Voice/SMS using the original Provider request.
 * @param[in] command Role and optional subscription selected by the caller.
 * @param[in] binding Original account relation, absent for Voice/SMS clear or empty-slot Data.
 * @param[in] completion Retained synchronous result route.
 * @param[in] ingress Manager calls compare against the last announcement, even when a preference is loaded at startup.
 */
void SimAssignmentService::SetDefaultRole(const SimSetRoleCommand &command, const std::optional<SimBindingRef> &binding,
    const SimCompletionPlan &completion, SimRoleIngress ingress)
{
    const auto role = command.simRole_;
    if (role == SimDefaultRole::Data) {
        SetDataRole(command, binding, completion, ingress);
        return;
    }
    const auto index = static_cast<size_t>(role);
    const uint32_t members = simHasIndependentRoleTransactions_ ?
        (role == SimDefaultRole::Voice ? kVoiceParameters : kSmsParameters) : kVoiceParameters | kSmsParameters;
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto facts = binding ? simTopologyService_.ReadPrimaryTarget(binding->simSlot_) : std::nullopt;
    const auto request = simRuntimeOperationStore_.Begin(command.simSubscription_ ?
        SimResolvedTarget {SimSubscriptionTarget {*command.simSubscription_}} : SimResolvedTarget {SimSlotTarget {command.simLegacySlot_}},
        completion, std::nullopt);
    auto &receipt = simRoleProviderReceipts_[index];
    const auto finish = [&](SimLegacyRoleResult result, bool unresolved) {
        CompleteOnce(request, completion, static_cast<int32_t>(result), unresolved ? SimTerminalState::NeedsReconciliation :
            (result == SimLegacyRoleResult::Success ? SimTerminalState::Succeeded : SimTerminalState::Failed), &guard);
        if (unresolved) {
            receipt->simReconcilable_ = true;
        } else {
            simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
        }
    };
    const bool validTarget = binding ?
        facts && binding->simSubscription_.simLegacySimId_ > 0 && command.simSubscription_ == binding->simSubscription_ &&
            command.simLegacySlot_ == binding->simSlot_ &&
            facts->simBinding_.simSubscription_ == binding->simSubscription_ &&
            facts->simBinding_.simBindingRevision_ == binding->simBindingRevision_ :
        !command.simSubscription_ && command.simLegacySlot_.simLegacySlotId_ == -1;
    if (simIsStopping_ || !simSupportsRoleProvider_ || !validTarget || simAccountRoleProtocol_.HasPendingStorageRoles()) {
        finish(SimLegacyRoleResult::Failed, false);
        return;
    }
    const auto admit = [&] {
        if (!simAssignmentService_.AdmitRoleWriteSet(request.simValue_, members)) { return; }
        if (!simRuntimeOperationStore_.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt)) {
            simAssignmentService_.ReleaseRoleWriteSet(request.simValue_, members);
            return;
        }
        receipt.emplace(RoleProviderReceipt {{{{request, 1, 0}, role, command.simSubscription_}, {}}, members});
    };
    if (facts) { (void)simTopologyService_.WithCurrentPrimaryTarget(*facts, admit); }
    else { admit(); }
    if (!receipt || !(receipt->simEvidence_.simOperation_.simOriginal_.simRequest_ == request)) {
        finish(SimLegacyRoleResult::Failed, false);
        return;
    }
    const auto original = receipt->simEvidence_.simOperation_;
    guard.unlock();
    const auto outcome = simStorePort_.WriteDefaultRole(original);
    guard.lock();
    receipt->simEvidence_.simOutcome_ = outcome;
    auto result = SimLegacyRoleResult::StoreFailed;
    if (outcome.simCallFinished_ && (outcome.simEffect_ == SimRoleProviderEffect::Applied ||
        outcome.simEffect_ == SimRoleProviderEffect::Partial)) {
        simAccountRoleProtocol_.ProtectProviderRole(role, outcome.simPosition_);
    }
    if (outcome.simCallFinished_ && outcome.simResult_ != -1 && outcome.simEffect_ == SimRoleProviderEffect::Applied) {
        const auto previous = simAssignmentService_.ReadRoleSelection(role);
        const auto announced = ingress == SimRoleIngress::CORE_MANAGER ? simAnnouncedRoleSubscriptions_[index] :
            (previous ? previous->simPreference_ : std::nullopt);
        const bool announce = !(announced == command.simSubscription_);
        const auto commit = [&] {
            simAssignmentService_.AcceptRoleSelection({role, command.simSubscription_, command.simSubscription_}, simAssignmentService_.Revision());
            simAccountRoleProtocol_.NoteLocalRoleMutation(role, command.simSubscription_, outcome.simPosition_);
        };
        const bool accepted = facts ? simTopologyService_.WithCurrentPrimaryTarget(*facts, commit) :
            (commit(), true);
        result = accepted ? SimLegacyRoleResult::Success : SimLegacyRoleResult::Failed;
        if (accepted && announce) {
            // Controller retains the attempted identity even if publication fails.
            simAnnouncedRoleSubscriptions_[index] = command.simSubscription_;
            guard.unlock();
            const bool published = simOutputPort_.PublishDefaultRoleChanged(role, command.simSubscription_);
            guard.lock();
            if (!published) { result = SimLegacyRoleResult::PublicationFailed; }
        }
    }
    const bool unresolved = !outcome.Settled();
    finish(result, unresolved);
    if (!unresolved) {
        simAssignmentService_.ReleaseRoleWriteSet(request.simValue_, members);
        receipt.reset();
    }
}

/** @brief Returns retained Provider evidence for a non-Data role. */
std::optional<SimRoleProviderEvidence> SimAssignmentService::ReadRoleProviderReceipt(SimDefaultRole role) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (role == SimDefaultRole::Data) { return std::nullopt; }
    const auto &receipt = simRoleProviderReceipts_[static_cast<size_t>(role)];
    return receipt ? std::make_optional(receipt->simEvidence_) : std::nullopt;
}

/** @brief Releases an original role write set only after exact settled Provider evidence. */
bool SimAssignmentService::ReconcileRoleProvider(const SimRoleProviderOperation &operation)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (operation.simRole_ == SimDefaultRole::Data) { return false; }
    auto &receipt = simRoleProviderReceipts_[static_cast<size_t>(operation.simRole_)];
    const auto matches = [&] {
        return receipt && receipt->simReconcilable_ && receipt->simEvidence_.simOperation_ == operation;
    };
    if (!matches()) { return false; }
    guard.unlock();
    const auto evidence = simStorePort_.ReadRoleProviderEvidence(operation);
    guard.lock();
    if (!matches() || !evidence || !(evidence->simOperation_ == operation) ||
        !evidence->simOutcome_.Settled()) { return false; }
    const auto previousEffect = receipt->simEvidence_.simOutcome_.simEffect_;
    if (previousEffect != SimRoleProviderEffect::Unknown && previousEffect != evidence->simOutcome_.simEffect_) { return false; }
    if (evidence->simOutcome_.simEffect_ == SimRoleProviderEffect::Applied || evidence->simOutcome_.simEffect_ == SimRoleProviderEffect::Partial) {
        simAccountRoleProtocol_.ProtectProviderRole(operation.simRole_, evidence->simOutcome_.simPosition_);
    }
    simAssignmentService_.ReleaseRoleWriteSet(operation.simOriginal_.simRequest_.simValue_, receipt->simWriteSet_);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(operation.simOriginal_.simRequest_);
    receipt.reset();
    return true;
}

/** @brief Qualifies normal Radio results by original step, session, phase, member, and ownership. */
void SimAssignmentService::AcceptRadioStep(const SimRadioSwitchResult &result)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto pending = simPendingPrimarySwitches_.find(result.simStep_.simRequest_.simValue_);
    if (pending == simPendingPrimarySwitches_.end()) { return; }
    const auto operation = simRuntimeOperationStore_.Read(result.simStep_.simRequest_);
    if (!simAssignmentService_.OwnsRoleWriteSet(result.simStep_.simRequest_.simValue_, kPrimaryRoleWriteSet) ||
        !operation || !(pending->second.simStep_ == result.simStep_) || !operation->simContext_.simDeviceStepRegistered_ ||
        result.simProtocolSession_ != pending->second.simProtocolSession_) {
        return;
    }
    if (operation->simTerminal_ == SimTerminalState::NeedsReconciliation && operation->simWait_ == SimWaitState::TimedOut) {
        // R may have queued normal, already verified device evidence just before A consumed the timeout.
        AcceptLateRadioEvidenceLocked(result, guard);
        return;
    }
    if (operation->simTerminal_ != SimTerminalState::Open) { return; }
    if (!MatchesPendingPrimaryRadioResult(pending->second, result)) {
        return;
    }
    if (pending->second.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol &&
        ConsumeProtocolPhaseResult(pending->second, result, guard)) {
        return;
    }
    CompleteAcceptedPrimaryRadioResult(pending, result, guard);
}

/** @brief Matches a result to the original dedicated or protocol request shape. */
bool SimAssignmentService::MatchesPendingPrimaryRadioResult(const PendingPrimarySwitch &pending,
    const SimRadioSwitchResult &result) const
{
    if (pending.simMode_ == SimPrimarySwitchMode::WithoutModemRestart) {
        return result.simMemberSlot_ == pending.simMembers_.front().simRoute_ && result.simExpectedBinding_ &&
            result.simExpectedBinding_->simSubscription_ == pending.simFacts_.simBinding_.simSubscription_ &&
            result.simExpectedBinding_->simBindingRevision_ == pending.simFacts_.simBinding_.simBindingRevision_;
    }
    if (result.simPhase_ != pending.simPhase_ || (pending.simPhase_ == 2 && !result.simNotify_) ||
        (result.simExpectedBinding_ &&
         (!(result.simExpectedBinding_->simSubscription_ == pending.simFacts_.simBinding_.simSubscription_) ||
          result.simExpectedBinding_->simBindingRevision_ != pending.simFacts_.simBinding_.simBindingRevision_)) ||
        std::none_of(pending.simMembers_.begin(), pending.simMembers_.end(),
              [&](const auto &member) { return member.simRoute_ == result.simMemberSlot_; })) {
        return false;
    }
    return std::find(pending.simCompletedMembers_.begin(), pending.simCompletedMembers_.end(), result.simMemberSlot_) ==
        pending.simCompletedMembers_.end();
}

/** @brief Consumes a member result and advances only after a full protocol phase completes. */
bool SimAssignmentService::ConsumeProtocolPhaseResult(PendingPrimarySwitch &pending, const SimRadioSwitchResult &result,
    std::unique_lock<std::recursive_mutex> &guard)
{
    if (result.simPhase_ == 4 && result.simCompletedProtocolCheck_ && pending.simOriginalProtocolCheck_ == result.simCompletedProtocolCheck_) {
        pending.simProtocolDeviceEnded_ = true;
    }
    if (result.simEffect_ == SimEffectKnowledge::Unknown) {
        if (simRuntimeOperationStore_.AcceptResult(result.simStep_, result.simEffect_) !=
            SimRuntimeOperationStore::ResultAdmission::Accepted) { return true; }
        simRuntimeOperationStore_.EndWait(result.simStep_.simRequest_, SimWaitState::Delivered);
        simAssignmentService_.AcceptTransitionPhase(pending.simTarget_.simRadioDomain_.value(),
            result.simStep_.simRequest_.simValue_,
            SimTransitionPhase::DevicePending, SimTransitionPhase::NeedsReconciliation);
        simRuntimeOperationStore_.MarkTerminal(result.simStep_.simRequest_, SimTerminalState::NeedsReconciliation);
        FinishProtocolPhase(result.simStep_, *pending.simTarget_.simRadioDomain_, guard);
        CompleteOnce(result.simStep_.simRequest_, pending.simCompletion_, 83886087,
            SimTerminalState::NeedsReconciliation, &guard);
        return true;
    }
    pending.simRoundFailed_ |= result.simEffect_ != SimEffectKnowledge::ConfirmedApplied || result.simLegacyResult_ != 0;
    pending.simCompletedMembers_.push_back(result.simMemberSlot_);
    if (pending.simCompletedMembers_.size() != pending.simMembers_.size()) {
        return true;
    }
    pending.simCompletedMembers_.clear();
    if (pending.simPhase_ == 4) {
        return false;
    }
    if (IsStoppingPrimaryRequests()) {
        simAssignmentService_.AcceptTransitionPhase(*pending.simTarget_.simRadioDomain_, result.simStep_.simRequest_.simValue_,
            SimTransitionPhase::DevicePending, SimTransitionPhase::NeedsReconciliation);
        simRuntimeOperationStore_.MarkTerminal(result.simStep_.simRequest_, SimTerminalState::NeedsReconciliation);
        return true;
    }
    const uint32_t nextPhase = pending.simRoundFailed_ ? 4 : pending.simPhase_ == 1 ? 2 : 4;
    const uint32_t nextStep = pending.simStep_.simStep_ + 1;
    if (!simRuntimeOperationStore_.AdvanceStep(pending.simStep_, nextStep, pending.simStep_.simAttempt_, std::nullopt)) {
        return true;
    }
    pending.simStep_.simStep_ = nextStep;
    if (!simRuntimeOperationStore_.RecordRadioStep(pending.simStep_)) {
        return true;
    }
    pending.simPhase_ = nextPhase;
    (void)SubmitProtocolRound(pending, guard);
    return true;
}

/** @brief Dispatches an accepted result to tracked, Legacy, failed, or reconciliation completion. */
void SimAssignmentService::CompleteAcceptedPrimaryRadioResult(PendingPrimaryIterator pending,
    const SimRadioSwitchResult &result, std::unique_lock<std::recursive_mutex> &guard)
{
    const auto admission = simRuntimeOperationStore_.AcceptResult(result.simStep_, result.simEffect_);
    if (admission != SimRuntimeOperationStore::ResultAdmission::Accepted) { return; }
    simRuntimeOperationStore_.EndWait(result.simStep_.simRequest_, SimWaitState::Delivered);
    const auto domain = pending->second.simTarget_.simRadioDomain_.value();
    const bool usesThreePhaseProtocol = pending->second.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol;
    const SimRadioProtocolRoundAcknowledgement acknowledgement {
        usesThreePhaseProtocol && pending->second.simProtocolDeviceEnded_ ? pending->second.simOriginalProtocolCheck_ : std::nullopt,
        result.simProtocolSession_};
    if (usesThreePhaseProtocol) {
        CancelProtocolDeadline(result.simStep_, guard);
    } else {
        guard.unlock();
        simRadioPort_.EndLegacySenseSwitch(result.simStep_, domain);
        guard.lock();
    }
    if (usesThreePhaseProtocol && pending->second.simRoundFailed_) {
        CompleteFailedProtocolRadioResult(pending, result, acknowledgement, guard);
        return;
    }
    const bool deviceSucceeded = result.simEffect_ == SimEffectKnowledge::ConfirmedApplied && result.simLegacyResult_ == 0;
    if (usesThreePhaseProtocol && deviceSucceeded && simStorePort_.SupportsTrackedParameterEvidence()) {
        CompleteTrackedPrimaryRadioSuccess(pending, result, acknowledgement, true, guard);
        return;
    }
    const auto currentFacts = simTopologyService_.ReadPrimaryTarget(pending->second.simTarget_.simSlot_);
    const bool bindingCurrent = currentFacts && currentFacts->simActive_ &&
        currentFacts->simBinding_.simSubscription_ == pending->second.simFacts_.simBinding_.simSubscription_ &&
        currentFacts->simBinding_.simSlot_ == pending->second.simFacts_.simBinding_.simSlot_ &&
        currentFacts->simBinding_.simBindingRevision_ == pending->second.simFacts_.simBinding_.simBindingRevision_ &&
        currentFacts->simIccid_ == pending->second.simFacts_.simIccid_;
    if (deviceSucceeded && bindingCurrent) {
        if (simStorePort_.SupportsTrackedParameterEvidence()) {
            CompleteTrackedPrimaryRadioSuccess(pending, result, acknowledgement, false, guard);
            return;
        }
        CompleteLegacyPrimaryRadioSuccess(pending, result, acknowledgement, guard);
        return;
    }
    CompleteUnsuccessfulPrimaryRadioResult(pending, result, bindingCurrent, acknowledgement, guard);
}

/** @brief Acknowledges the exact original CHECK and protocol session. */
void SimAssignmentService::AcknowledgeCompletedRadioProtocolRound(const SimRadioProtocolRoundAcknowledgement &acknowledgement)
{
    if (acknowledgement.simCompletedCheck_) {
        simRadioPort_.AcknowledgeCompletedProtocolRound(*acknowledgement.simCompletedCheck_, acknowledgement.simProtocolSession_);
    }
}

/** @brief Restores parameters, closes the round, and schedules an eligible legacy retry. */
void SimAssignmentService::CompleteFailedProtocolRadioResult(PendingPrimaryIterator pending,
    const SimRadioSwitchResult &result, const SimRadioProtocolRoundAcknowledgement &acknowledgement,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto domain = pending->second.simTarget_.simRadioDomain_.value();
    if (!RestoreTrackedPrimary(pending->second.simStep_, pending->second.simFacts_, pending->second.simOldParameters_, guard)) {
        simAssignmentService_.AcceptTransitionPhase(domain, result.simStep_.simRequest_.simValue_,
            SimTransitionPhase::DevicePending, SimTransitionPhase::Reconciling);
        simRuntimeOperationStore_.MarkTerminal(result.simStep_.simRequest_, SimTerminalState::NeedsReconciliation);
        if (simPrimaryProjectionReceipt_) {
            const auto simOutstanding_ = simPrimaryProjectionReceipt_->simOutstanding_;
            simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::Completion;
            AcknowledgeCompletedRadioProtocolRound(acknowledgement);
            FinishProtocolPhase(result.simStep_, domain, guard);
            CompleteOnce(result.simStep_.simRequest_, pending->second.simCompletion_, 83886087,
                SimTerminalState::NeedsReconciliation, &guard);
            simPrimaryProjectionReceipt_->simOutstanding_ = simOutstanding_;
            simPendingPrimarySwitches_.erase(pending);
        }
        return;
    }
    AcceptRestoredPrimaryProjection(pending->second.simOldParameters_);
    AcknowledgeCompletedRadioProtocolRound(acknowledgement);
    FinishProtocolPhase(result.simStep_, domain, guard);
    if (pending->second.simAttemptCount_ == 0) {
        CompleteOnce(result.simStep_.simRequest_, pending->second.simCompletion_, 83886087, SimTerminalState::Open, &guard);
        pending->second.simCompletionDelivered_ = true;
        simRuntimeOperationStore_.EndWait(result.simStep_.simRequest_, SimWaitState::Delivered);
    }
    ScheduleFailedProtocolRadioRetry(pending, result, guard);
}

/** @brief Schedules a bounded retry or retires the failed request. */
void SimAssignmentService::ScheduleFailedProtocolRadioRetry(PendingPrimaryIterator pending,
    const SimRadioSwitchResult &result, std::unique_lock<std::recursive_mutex> &guard)
{
    const auto domain = pending->second.simTarget_.simRadioDomain_.value();
    // The old attempt has settled its rollback. Manual demand may suppress a retry but never an in-flight round.
    if (pending->second.simAttemptCount_ < 5 && !pending->second.ManualPrimaryHasPriority()) {
        ++pending->second.simAttemptCount_;
        simAssignmentService_.AcceptTransitionPhase(domain, result.simStep_.simRequest_.simValue_,
            SimTransitionPhase::DevicePending, SimTransitionPhase::Reconciling);
        simRuntimeOperationStore_.MarkTerminal(result.simStep_.simRequest_, SimTerminalState::Open);
        if (!ScheduleProtocolRetry(result.simStep_.simRequest_, pending->second.simAttemptCount_, guard)) {
            simAssignmentService_.AcceptTransitionPhase(domain, result.simStep_.simRequest_.simValue_,
                SimTransitionPhase::Reconciling, SimTransitionPhase::Failed);
            simRuntimeOperationStore_.MarkTerminal(result.simStep_.simRequest_, SimTerminalState::Failed);
            simAssignmentService_.ReleaseRoleWriteSet(result.simStep_.simRequest_.simValue_, kPrimaryRoleWriteSet);
            simRuntimeOperationStore_.RetireAfterEvidenceRetention(result.simStep_.simRequest_);
            simPendingPrimarySwitches_.erase(pending);
        }
        return;
    }
    simAssignmentService_.AcceptTransitionPhase(domain, result.simStep_.simRequest_.simValue_,
        SimTransitionPhase::DevicePending, SimTransitionPhase::Failed);
    simRuntimeOperationStore_.MarkTerminal(result.simStep_.simRequest_, SimTerminalState::Failed);
    simAssignmentService_.ReleaseRoleWriteSet(result.simStep_.simRequest_.simValue_, kPrimaryRoleWriteSet);
    simPendingPrimarySwitches_.erase(pending);
}

/** @brief Runs tracked post-device projections and retires the pending Radio round. */
void SimAssignmentService::CompleteTrackedPrimaryRadioSuccess(PendingPrimaryIterator pending,
    const SimRadioSwitchResult &result, const SimRadioProtocolRoundAcknowledgement &acknowledgement, bool prewrittenProtocol,
    std::unique_lock<std::recursive_mutex> &guard)
{
    AcknowledgeCompletedRadioProtocolRound(acknowledgement);
    const SimSwitchPrimaryCommand command {{pending->second.simTarget_.simSlot_}, pending->second.simUserSet_,
        pending->second.simCompletion_, std::nullopt, pending->second.simFacts_.simBinding_,
        pending->second.simPreferenceWrite_};
    RunTrackedPrimaryParameters(result.simStep_, SimTransitionPhase::DevicePending, command, pending->second.simTarget_,
        pending->second.simFacts_, guard, prewrittenProtocol ? &pending->second.simOldParameters_ : nullptr);
    simPendingPrimarySwitches_.erase(pending);
}

/** @brief Runs Legacy post-device Primary/Data writes and notifications. */
void SimAssignmentService::CompleteLegacyPrimaryRadioSuccess(PendingPrimaryIterator pending,
    const SimRadioSwitchResult &result, const SimRadioProtocolRoundAcknowledgement &acknowledgement,
    std::unique_lock<std::recursive_mutex> &guard)
{
    AcknowledgeCompletedRadioProtocolRound(acknowledgement);
    const auto domain = pending->second.simTarget_.simRadioDomain_.value();
    const bool usesThreePhaseProtocol = pending->second.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol;
    const bool prewritten = pending->second.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol;
    const auto primary = prewritten ? SimAssignmentParameterResult {0, true} :
        simStorePort_.WritePrimaryParameters(pending->second.simTarget_.simSlot_, pending->second.simIccid_);
    if (!primary.simCallFinished_) {
        simAssignmentService_.AcceptTransitionPhase(pending->second.simTarget_.simRadioDomain_.value(),
            result.simStep_.simRequest_.simValue_, SimTransitionPhase::DevicePending, SimTransitionPhase::Reconciling);
        simRuntimeOperationStore_.MarkTerminal(result.simStep_.simRequest_, SimTerminalState::NeedsReconciliation);
        simPendingPrimarySwitches_.erase(pending);
        return;
    }
    simAssignmentService_.AcceptPrimaryParameterProjection(pending->second.simTarget_.simSlot_);
    simOutputPort_.PublishMainCardChanged(pending->second.simTarget_.simSlot_);
    const auto data = simStorePort_.WriteDefaultData(pending->second.simTarget_.simSlot_);
    if (!data.simCallFinished_) {
        simAssignmentService_.AcceptTransitionPhase(pending->second.simTarget_.simRadioDomain_.value(),
            result.simStep_.simRequest_.simValue_, SimTransitionPhase::DevicePending, SimTransitionPhase::Reconciling);
        simRuntimeOperationStore_.MarkTerminal(result.simStep_.simRequest_, SimTerminalState::NeedsReconciliation);
        simPendingPrimarySwitches_.erase(pending);
        return;
    }
    simAssignmentService_.AcceptDataParameterProjection(pending->second.simTarget_.simSlot_,
        pending->second.simFacts_.simBinding_.simSubscription_);
    simOutputPort_.PublishDefaultDataChanged(pending->second.simTarget_.simSlot_, pending->second.simFacts_.simBinding_.simSubscription_);
    simAssignmentService_.AcceptTransitionPhase(pending->second.simTarget_.simRadioDomain_.value(),
        result.simStep_.simRequest_.simValue_,
        SimTransitionPhase::DevicePending, SimTransitionPhase::Completed);
    if (usesThreePhaseProtocol) {
        FinishProtocolPhase(result.simStep_, domain, guard);
    } else {
        simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, pending->second.simUserSet_);
    }
    CompleteOnce(result.simStep_.simRequest_, pending->second.simCompletion_, 0, SimTerminalState::Succeeded);
    simAssignmentService_.ReleaseRoleWriteSet(result.simStep_.simRequest_.simValue_, kPrimaryRoleWriteSet);
    simPendingPrimarySwitches_.erase(pending);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(result.simStep_.simRequest_);
}

/** @brief Selects failure or reconciliation while preserving applicable late evidence. */
void SimAssignmentService::CompleteUnsuccessfulPrimaryRadioResult(PendingPrimaryIterator pending,
    const SimRadioSwitchResult &result, bool bindingCurrent, const SimRadioProtocolRoundAcknowledgement &acknowledgement,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto domain = pending->second.simTarget_.simRadioDomain_.value();
    const bool needsReconciliation = result.simEffect_ == SimEffectKnowledge::Unknown ||
        (result.simEffect_ == SimEffectKnowledge::ConfirmedApplied && !bindingCurrent) ||
        (result.simEffect_ == SimEffectKnowledge::ConfirmedApplied && result.simLegacyResult_ != 0);
    if (needsReconciliation && !bindingCurrent &&
        pending->second.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol) {
        const auto restored = simStorePort_.RestorePrimaryIfLegacyValid(pending->second.simOldParameters_);
        if (restored.simCallFinished_) {
            for (const auto &slot : simSlotCatalog_.Slots()) {
                if (std::to_string(slot.simSlot_.simLegacySlotId_) ==
                    pending->second.simOldParameters_.simSlotText_) {
                    simAssignmentService_.AcceptPrimaryParameterProjection(slot.simSlot_);
                    break;
                }
            }
        }
    }
    simAssignmentService_.AcceptTransitionPhase(domain, result.simStep_.simRequest_.simValue_,
        SimTransitionPhase::DevicePending, needsReconciliation ? SimTransitionPhase::NeedsReconciliation :
        SimTransitionPhase::Failed);
    const bool usesThreePhaseProtocol = pending->second.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol;
    const bool dedicated = pending->second.simMode_ == SimPrimarySwitchMode::WithoutModemRestart;
    FinishUnsuccessfulPrimaryRadioDevice(pending, result, needsReconciliation, acknowledgement, guard);
    const int32_t legacyResult = result.simEffect_ == SimEffectKnowledge::Unknown ||
        result.simLegacyResult_ == 0 ? 83886087 : result.simLegacyResult_;
    CompleteOnce(result.simStep_.simRequest_, pending->second.simCompletion_, legacyResult,
        needsReconciliation ? SimTerminalState::NeedsReconciliation : SimTerminalState::Failed,
        dedicated || usesThreePhaseProtocol ? &guard : nullptr);
    if (!needsReconciliation) {
        simAssignmentService_.ReleaseRoleWriteSet(result.simStep_.simRequest_.simValue_, kPrimaryRoleWriteSet);
        simPendingPrimarySwitches_.erase(pending);
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(result.simStep_.simRequest_);
    } else {
        // Keep the original SimStepRef/binding/effect qualification for late reconciliation;
        // no new same-domain transition may bypass this record.
    }
}

/** @brief Ends mode-specific device ownership and publishes the legacy phase closure. */
void SimAssignmentService::FinishUnsuccessfulPrimaryRadioDevice(PendingPrimaryIterator pending,
    const SimRadioSwitchResult &result, bool needsReconciliation, const SimRadioProtocolRoundAcknowledgement &acknowledgement,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto domain = pending->second.simTarget_.simRadioDomain_.value();
    const bool usesThreePhaseProtocol = pending->second.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol;
    const bool dedicated = pending->second.simMode_ == SimPrimarySwitchMode::WithoutModemRestart;
    const bool userSet = pending->second.simUserSet_;
    const auto terminal = needsReconciliation ? SimTerminalState::NeedsReconciliation : SimTerminalState::Failed;
    if (dedicated) {
        if (needsReconciliation && result.simEffect_ != SimEffectKnowledge::Unknown && !pending->second.simLateDeviceEffect_) {
            pending->second.simLateDeviceEffect_ = result.simEffect_;
        }
        simRuntimeOperationStore_.MarkTerminal(result.simStep_.simRequest_, terminal);
        guard.unlock();
        simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, userSet);
        guard.lock();
    } else if (usesThreePhaseProtocol) {
        simRuntimeOperationStore_.MarkTerminal(result.simStep_.simRequest_, terminal);
        if (!needsReconciliation) {
            AcknowledgeCompletedRadioProtocolRound(acknowledgement);
        }
        FinishProtocolPhase(result.simStep_, domain, guard);
    } else {
        simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, userSet);
    }
}

/** @brief Acquires commit ownership and forwards late evidence to qualification. */
void SimAssignmentService::AcceptLateRadioEvidence(const SimRadioSwitchResult &result)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    AcceptLateRadioEvidenceLocked(result, guard);
}

/** @brief Accepts complete verified no-effect recovery for an exact original round. */
void SimAssignmentService::ForwardRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &evidence)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto request = evidence.simOriginalCheck_.simRequest_;
    const auto pending = simPendingPrimarySwitches_.find(request.simValue_);
    const auto operation = simRuntimeOperationStore_.Read(request);
    if (pending == simPendingPrimarySwitches_.end() || !operation || !operation->simContext_.simDeviceStepRegistered_ ||
        (operation->simTerminal_ != SimTerminalState::Open && operation->simTerminal_ != SimTerminalState::NeedsReconciliation) ||
        !simAssignmentService_.OwnsRoleWriteSet(request.simValue_, kPrimaryRoleWriteSet)) { return; }
    auto &round = pending->second;
    if (round.simMode_ != SimPrimarySwitchMode::ThreePhaseProtocol ||
        !round.simOriginalProtocolCheck_ ||
        !(*round.simOriginalProtocolCheck_ == evidence.simOriginalCheck_) ||
        round.simProtocolSession_ != evidence.simProtocolSession_ || round.simMembers_.size() != evidence.simMembers_.size() ||
        !std::is_permutation(round.simMembers_.begin(), round.simMembers_.end(), evidence.simMembers_.begin()) ||
        evidence.simEffect_ != SimEffectKnowledge::ConfirmedNotApplied || !evidence.simOldRoundEnded_ ||
        !evidence.simCurrentStateVerified_ || !evidence.simResourcesReusable_) { return; }
    FinishProtocolWithNoDeviceEffect(round, guard, true);
}

/** @brief Qualifies late dedicated/protocol member evidence and stores it by original identity. */
void SimAssignmentService::AcceptLateRadioEvidenceLocked(const SimRadioSwitchResult &result,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto pending = simPendingPrimarySwitches_.find(result.simStep_.simRequest_.simValue_);
    if (pending == simPendingPrimarySwitches_.end() || !(pending->second.simStep_ == result.simStep_)) { return; }
    const auto operation = simRuntimeOperationStore_.Read(result.simStep_.simRequest_);
    if (!simAssignmentService_.OwnsRoleWriteSet(result.simStep_.simRequest_.simValue_, kPrimaryRoleWriteSet) ||
        !operation || !operation->simContext_.simDeviceStepRegistered_ || result.simEffect_ == SimEffectKnowledge::Unknown) { return; }
    const bool earlyHandoffEvidence = operation->simTerminal_ == SimTerminalState::Open &&
        pending->second.simMode_ == SimPrimarySwitchMode::WithoutModemRestart;
    if (!earlyHandoffEvidence && operation->simTerminal_ != SimTerminalState::NeedsReconciliation) { return; }
    auto &round = pending->second;
    if (round.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol) {
        const auto member = std::find_if(round.simMembers_.begin(), round.simMembers_.end(),
            [&](const auto &entry) { return entry.simRoute_ == result.simMemberSlot_; });
        if (member == round.simMembers_.end() || result.simPhase_ != round.simPhase_ ||
            result.simNotify_ != (round.simPhase_ == 2) || result.simProtocolSession_ != round.simProtocolSession_) {
            return;
        }
        const auto &binding = result.simExpectedBinding_;
        const auto &expected = round.simFacts_.simBinding_;
        if (member->simNativeMember_ == round.simTargetMember_ ? (!binding || !(binding->simSubscription_ == expected.simSubscription_) ||
            !(binding->simSlot_ == expected.simSlot_) || binding->simBindingRevision_ != expected.simBindingRevision_) : binding.has_value()) {
            return;
        }
        if (result.simPhase_ == 4 && result.simCompletedProtocolCheck_ && round.simOriginalProtocolCheck_ == result.simCompletedProtocolCheck_) {
            round.simProtocolDeviceEnded_ = true;
        }
        const auto [saved, inserted] = round.simLateProtocolEvidence_.emplace(result.simMemberSlot_, result);
        if (!inserted && result.simRecoveryVerified_ && !saved->second.simRecoveryVerified_) {
            saved->second = result;
        }
        if (round.simPhase_ == 1 && operation->simWait_ == SimWaitState::TimedOut &&
            round.simLateProtocolEvidence_.size() == round.simMembers_.size() &&
            std::all_of(round.simLateProtocolEvidence_.begin(), round.simLateProtocolEvidence_.end(), [](const auto &entry) {
                return entry.second.simRecoveryVerified_ &&
                    entry.second.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied;
            })) {
            FinishProtocolWithNoDeviceEffect(round, guard);
        }
        return;
    }
    if (!result.simExpectedBinding_ ||
        !(result.simExpectedBinding_->simSubscription_ == pending->second.simFacts_.simBinding_.simSubscription_) ||
        !(result.simExpectedBinding_->simSlot_ == pending->second.simFacts_.simBinding_.simSlot_) ||
        result.simExpectedBinding_->simBindingRevision_ != pending->second.simFacts_.simBinding_.simBindingRevision_ ||
        result.simPhase_ != pending->second.simPhase_ || result.simNotify_ != (pending->second.simPhase_ == 2) ||
        result.simProtocolSession_ != pending->second.simProtocolSession_ ||
        std::none_of(pending->second.simMembers_.begin(), pending->second.simMembers_.end(), [&](const auto &member) {
            return member.simNativeMember_ == pending->second.simTargetMember_ &&
                member.simRoute_ == result.simMemberSlot_;
        })) {
        return;
    }
    // The pending original retains the evidence even if R recovered the transport
    // before the original Submit returned. Store and role responsibility remain with A.
    if (!pending->second.simLateDeviceEffect_.has_value()) {
        pending->second.simLateDeviceEffect_ = result.simEffect_;
    }
    if (operation->simWait_ == SimWaitState::TimedOut && pending->second.simMode_ == SimPrimarySwitchMode::WithoutModemRestart &&
        simStorePort_.SupportsTrackedParameterEvidence() && pending->second.simLateDeviceEffect_ == SimEffectKnowledge::ConfirmedNotApplied) {
        FinishPrimaryWithNoDeviceEffect(result.simStep_);
    }
}

/** @brief Reads retained late effect knowledge for the exact pending step. */
std::optional<SimEffectKnowledge> SimAssignmentService::ReadPrimaryDeviceEvidence(const SimStepRef &original) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto pending = simPendingPrimarySwitches_.find(original.simRequest_.simValue_);
    if (pending == simPendingPrimarySwitches_.end() || !(pending->second.simStep_ == original)) { return std::nullopt; }
    return pending->second.simLateDeviceEffect_;
}

/** @brief Revalidates state and starts the next eligible protocol session when due. */
bool SimAssignmentService::AcceptProtocolRetryDue(SimRequestId request)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return AcceptProtocolRetryDue(request, guard);
}

/** @brief Revalidates state and starts the next eligible protocol session when due. */
bool SimAssignmentService::AcceptProtocolRetryDue(SimRequestId request, std::unique_lock<std::recursive_mutex> &guard)
{
    const auto pending = simPendingPrimarySwitches_.find(request.simValue_);
    if (pending == simPendingPrimarySwitches_.end() || !pending->second.simRetryReady_ || pending->second.simPhase_ != 4 ||
        pending->second.simMode_ != SimPrimarySwitchMode::ThreePhaseProtocol) {
        return false;
    }
    const auto operation = simRuntimeOperationStore_.Read(request);
    if (!simAssignmentService_.OwnsRoleWriteSet(request.simValue_, kPrimaryRoleWriteSet) ||
        !operation || operation->simTerminal_ != SimTerminalState::Open || pending->second.simAttemptCount_ > 5) {
        return false;
    }
    if (simRetrySchedulerIsBound_ && pending->second.simRetryScheduled_) { return false; }
    const auto previousStep = pending->second.simStep_;
    const auto target = pending->second.simTarget_;
    const auto facts = pending->second.simFacts_;
    pending->second.simRetryReady_ = false;
    std::optional<SimPrimaryRadioObservation> observed;
    guard.unlock();
    observed = simRadioPort_.ReadPrimaryRadioObservation(target.simSlot_);
    guard.lock();
    const auto original = simPendingPrimarySwitches_.find(request.simValue_);
    if (original == simPendingPrimarySwitches_.end() || !(original->second.simStep_ == previousStep)) { return false; }
    auto &round = original->second;
    const auto stopBeforeNewRound = [&] {
        FailProtocolPreparation(request, *target.simRadioDomain_, SimTransitionPhase::Reconciling, round.simCompletion_, guard);
        simPendingPrimarySwitches_.erase(original);
        return true;
    };
    if (simIsStopping_ || round.ManualPrimaryHasPriority() ||
        !observed || !(observed->simSlot_ == target.simSlot_) || observed->simObservationRevision_ == 0 ||
        !observed->simCurrentModemId_ || *observed->simCurrentModemId_ <= 0 || observed->simVendorMappingRequired_ ||
        !observed->simOrdinarySwitchAllowed_ ||
        !observed->simRouting_ || !simTopologyService_.WithCurrentPrimaryTarget(facts, [] {})) {
        return stopBeforeNewRound();
    }
    const auto &routing = *observed->simRouting_;
    const auto targetMember = std::find_if(routing.simMembers_.begin(), routing.simMembers_.end(),
        [&](const auto &member) { return member.simNativeMember_ == routing.simTargetMember_; });
    if (targetMember == routing.simMembers_.end() || !CanPlanRadioProtocolSwitch(*observed, *targetMember)) {
        return stopBeforeNewRound();
    }

    SimStepRef step {request, previousStep.simStep_ + 1, round.simAttemptCount_};
    if (!simRuntimeOperationStore_.AdvanceStep(previousStep, step.simStep_, step.simAttempt_, std::nullopt)) { return false; }
    if (simStorePort_.SupportsTrackedParameterEvidence()) {
        if (!PrepareTrackedProtocolParameters(
                step, facts, round.simOldParameters_, std::nullopt, guard)) {
            return stopBeforeNewRound();
        }
    } else {
        const auto primary = simStorePort_.WritePrimaryParameters(target.simSlot_, facts.simIccid_);
        if (!primary.simCallFinished_) {
            simAssignmentService_.AcceptTransitionPhase(*target.simRadioDomain_, request.simValue_,
                SimTransitionPhase::Reconciling, SimTransitionPhase::NeedsReconciliation);
            simRuntimeOperationStore_.MarkTerminal(request, SimTerminalState::NeedsReconciliation);
            return true;
        }
    }
    if (!simRuntimeOperationStore_.AdvanceStep(step, step.simStep_ + 1, step.simAttempt_, std::nullopt)) { return false; }
    ++step.simStep_;
    round.simStep_ = step;
    round.simProtocolSession_ = simNextRadioProtocolSession_++;
    round.simTargetMember_ = targetMember->simNativeMember_;
    round.simMembers_ = routing.simMembers_;
    if (!simRuntimeOperationStore_.RecordRadioStep(step) ||
        !simAssignmentService_.AcceptTransitionPhase(*target.simRadioDomain_, request.simValue_,
            SimTransitionPhase::Reconciling, SimTransitionPhase::DevicePending)) {
        return false;
    }
    round.simPhase_ = 1;
    round.simRoundFailed_ = false;
    round.simCompletedMembers_.clear();
    round.simLateDeviceEffect_.reset();
    round.simLateProtocolEvidence_.clear();
    guard.unlock();
    simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::STARTED, false);
    guard.lock();
    return SubmitProtocolCheck(step, guard);
}

/**
 * @brief Runs Radio handoff unlocked, with synchronous qualification under commit ownership.
 * @param[in] device Original, registered device step.
 * @param[in] facts Account facts retained for this attempt.
 * @param[in,out] guard Assignment lock; released across the Radio boundary and reacquired before return.
 * @param[in] firstInAttempt First transmission of a new attempt, where an automatic request may still yield.
 * @return Device handoff evidence, including proven unsent rejection.
 */
SimRadioSubmitDisposition SimAssignmentService::SubmitRadioOutsideCommit(const SimRadioSwitchRequest &device,
    const SimPrimaryTargetFacts &facts, std::unique_lock<std::recursive_mutex> &guard, bool firstInAttempt)
{
    // The original step and its write qualification are already registered.
    guard.unlock();
    const auto handoff = simRadioPort_.SwitchPrimaryRadio(device, [&](const SimRadioPermissionRegistration &registerPermission) {
        std::lock_guard<std::recursive_mutex> commit(simPrimaryCommitMutex_);
        const auto pending = simPendingPrimarySwitches_.find(device.simStep_.simRequest_.simValue_);
        const auto operation = simRuntimeOperationStore_.Read(device.simStep_.simRequest_);
        if (simIsStopping_ || pending == simPendingPrimarySwitches_.end() || !(pending->second.simStep_ == device.simStep_) ||
            pending->second.simProtocolSession_ != device.simProtocolSession_ || pending->second.simPhase_ != device.simPhase_ ||
            (firstInAttempt && pending->second.ManualPrimaryHasPriority()) ||
            !operation || operation->simTerminal_ != SimTerminalState::Open ||
            !simAssignmentService_.OwnsRoleWriteSet(device.simStep_.simRequest_.simValue_, kPrimaryRoleWriteSet)) {
            return false;
        }
        bool permitted = false;
        return simTopologyService_.WithCurrentPrimaryTarget(facts, [&] {
            permitted = registerPermission([this] { return !IsStoppingPrimaryRequests(); });
        }) && permitted;
    });
    guard.lock();
    return handoff;
}

/** @brief Submits all current members while handling synchronous result and first-unsent races. */
bool SimAssignmentService::SubmitProtocolRound(const PendingPrimarySwitch &round,
    std::unique_lock<std::recursive_mutex> &guard)
{
    // A synchronous result may advance or retire this round before Submit returns.
    const SimStepRef step = round.simStep_;
    const auto domain = round.simTarget_.simRadioDomain_.value();
    const auto targetMember = round.simTargetMember_;
    const auto facts = round.simFacts_;
    const uint32_t protocolSession = round.simProtocolSession_;
    const uint32_t phase = round.simPhase_;
    const auto members = round.simMembers_;
    const auto primaryCapability = std::find_if(members.begin(), members.end(),
        [](const SimRadioProtocolMember &member) { return member.simCapability_->simModemId_ == 0; })->simCapability_.value();
    const auto targetCapability = std::find_if(members.begin(), members.end(),
        [&](const SimRadioProtocolMember &member) { return member.simNativeMember_ == targetMember; })->simCapability_.value();
    const auto status = phase == 4 ? (round.simRoundFailed_ ? SimRadioProtocolStatus::Fail :
        SimRadioProtocolStatus::Success) : SimRadioProtocolStatus::None;
    const auto stillCurrent = [&] {
        const auto active = simPendingPrimarySwitches_.find(step.simRequest_.simValue_);
        if (active == simPendingPrimarySwitches_.end() || !(active->second.simStep_ == step)) { return false; }
        const auto operation = simRuntimeOperationStore_.Read(step.simRequest_);
        return operation && operation->simTerminal_ == SimTerminalState::Open;
    };
    bool issued = false;
    for (const auto &member : members) {
        if (!stillCurrent()) { return true; }
        auto capability = *member.simCapability_;
        if (phase == 2 || status == SimRadioProtocolStatus::Success) {
            if (member.simNativeMember_ == targetMember) { capability = primaryCapability; }
            if (member.simCapability_->simModemId_ == 0) { capability = targetCapability; }
        }
        const SimRadioSwitchRequest device {step, member.simRoute_, domain, SimPrimarySwitchMode::ThreePhaseProtocol,
            member.simNativeMember_ == targetMember ? std::optional<SimBindingRef>{facts.simBinding_} : std::nullopt,
            protocolSession, phase, static_cast<uint32_t>(members.size()), member, SimRadioProtocolPayload {capability, status},
            members};
        // Once the first CHECK member is accepted, the remaining members and phases retain the original ownership.
        const auto handoff = SubmitRadioOutsideCommit(device, facts, guard, phase == 1 && !issued);
        if (handoff != SimRadioSubmitDisposition::HandoffAccepted) {
            if (!issued && phase == 1 && handoff == SimRadioSubmitDisposition::ConfirmedNotSent) {
                const auto original = simPendingPrimarySwitches_.find(step.simRequest_.simValue_);
                if (original != simPendingPrimarySwitches_.end() && original->second.simStep_ == step) {
                    FinishProtocolWithNoDeviceEffect(original->second, guard);
                }
                return false;
            }
            if (!stillCurrent()) { return true; }
            simAssignmentService_.AcceptTransitionPhase(domain, step.simRequest_.simValue_, SimTransitionPhase::DevicePending,
                SimTransitionPhase::NeedsReconciliation);
            simRuntimeOperationStore_.MarkTerminal(step.simRequest_, SimTerminalState::NeedsReconciliation);
            return false;
        }
        issued = true;
    }
    return true;
}

/** @brief Records the CHECK identity, arms its deadline, and starts protocol phase one. */
bool SimAssignmentService::SubmitProtocolCheck(const SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard)
{
    const auto pending = simPendingPrimarySwitches_.find(step.simRequest_.simValue_);
    if (pending == simPendingPrimarySwitches_.end() || !(pending->second.simStep_ == step)) { return false; }
    pending->second.simOriginalProtocolCheck_ = step;
    pending->second.simProtocolPhaseEndStarted_ = false;
    pending->second.simProtocolDeviceEnded_ = false;
    const bool armed = ArmProtocolDeadline(step, guard);
    const auto original = simPendingPrimarySwitches_.find(step.simRequest_.simValue_);
    if (original == simPendingPrimarySwitches_.end() || !(original->second.simStep_ == step)) { return false; }
    if (!armed) {
        FinishProtocolWithNoDeviceEffect(original->second, guard);
        return false;
    }
    return SubmitProtocolRound(original->second, guard);
}

/** @brief Settles proven unsent/no-effect work, restores parameters, and retires the original request. */
void SimAssignmentService::FinishProtocolWithNoDeviceEffect(PendingPrimarySwitch &round,
    std::unique_lock<std::recursive_mutex> &guard, bool wholeRoundVerified)
{
    const auto original = round.simStep_;
    const auto request = original.simRequest_;
    const auto domain = *round.simTarget_.simRadioDomain_;
    const auto operation = simRuntimeOperationStore_.Read(request);
    const bool reconciling = operation && operation->simTerminal_ == SimTerminalState::NeedsReconciliation;
    const bool timedOut = reconciling && operation->simWait_ == SimWaitState::TimedOut;
    if (timedOut && round.simTimeoutDeliveryInFlight_) {
        round.simNoDeviceEffect_ = true;
        return;
    }
    if (reconciling && !timedOut) {
        if (!wholeRoundVerified || !simRuntimeOperationStore_.AcceptLateEvidence(original, SimEffectKnowledge::ConfirmedNotApplied)) {
            return;
        }
        simRuntimeOperationStore_.EndWait(request, SimWaitState::Delivered);
    } else if (!reconciling) {
        if (simRuntimeOperationStore_.AcceptResult(round.simStep_, wholeRoundVerified ? SimEffectKnowledge::ConfirmedNotApplied :
            SimEffectKnowledge::NotSent) !=
            SimRuntimeOperationStore::ResultAdmission::Accepted) { return; }
        simRuntimeOperationStore_.EndWait(request, SimWaitState::Delivered);
    }
    const bool restored = RestoreTrackedPrimary(round.simStep_, round.simFacts_, round.simOldParameters_, guard);
    if (restored) { AcceptRestoredPrimaryProjection(round.simOldParameters_); }
    std::optional<SimPrimaryProjectionStage> outstanding;
    if (!restored && simPrimaryProjectionReceipt_ && simPrimaryProjectionReceipt_->simRequest_ == request) {
        outstanding = simPrimaryProjectionReceipt_->simOutstanding_;
        simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::Completion;
    }
    if (!timedOut) { FinishProtocolPhase(original, domain, guard); }
    if (outstanding) { simPrimaryProjectionReceipt_->simOutstanding_ = *outstanding; }
    if (!restored && !simPrimaryProjectionReceipt_) {
        simAssignmentService_.AcceptTransitionPhase(domain, request.simValue_, SimTransitionPhase::DevicePending,
            SimTransitionPhase::NeedsReconciliation);
        CompleteOnce(request, round.simCompletion_, 83886087, SimTerminalState::NeedsReconciliation, &guard);
        return;
    }
    if (reconciling && !timedOut && !simPrimaryProjectionReceipt_) {
        CompleteOnce(request, round.simCompletion_, 83886087, SimTerminalState::NeedsReconciliation, &guard);
    }
    FailProtocolPreparation(request, domain, reconciling ? SimTransitionPhase::NeedsReconciliation :
        SimTransitionPhase::DevicePending, round.simCompletion_, guard);
    simPendingPrimarySwitches_.erase(request.simValue_);
}

/** @brief Returns mode-specific legacy wait milliseconds for a live request. */
std::optional<uint64_t> SimAssignmentService::ReadLegacyPrimaryWaitBudget(SimRequestId request) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto pending = simPendingPrimarySwitches_.find(request.simValue_);
    if (pending == simPendingPrimarySwitches_.end() ||
        !(pending->second.simStep_.simRequest_ == request)) { return std::nullopt; }
    return simPrimarySwitchScope_ == SimPrimarySwitchScope::TrackedHost && pending->second.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol ?
        LEGACY_ORDINARY_PRIMARY_WAIT_MS : LEGACY_DEDICATED_PRIMARY_WAIT_MS;
}

/** @brief Applies a timeout only after the request-specific compatibility budget. */
bool SimAssignmentService::AcceptPrimarySwitchTimeout(SimRequestId request, uint64_t elapsedMilliseconds)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto budget = ReadLegacyPrimaryWaitBudget(request);
    return budget && elapsedMilliseconds >= *budget &&
        ExpirePrimarySwitch(request, PrimarySwitchExpirationSource::LEGACY_WAIT_BUDGET, guard);
}

/** @brief Transitions a waiting request to reconciliation and preserves late evidence responsibility. */
bool SimAssignmentService::ExpirePrimarySwitch(SimRequestId request, PrimarySwitchExpirationSource source,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto pending = simPendingPrimarySwitches_.find(request.simValue_);
    if (pending == simPendingPrimarySwitches_.end()) { return false; }
    const auto operation = simRuntimeOperationStore_.Read(request);
    const auto step = pending->second.simStep_;
    const bool usesThreePhaseProtocol = pending->second.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol;
    const bool retryDeadline = usesThreePhaseProtocol &&
        source == PrimarySwitchExpirationSource::PROTOCOL_DEADLINE && step.simAttempt_ != 0;
    if (!simAssignmentService_.OwnsRoleWriteSet(request.simValue_, kPrimaryRoleWriteSet) ||
        !operation || !operation->simContext_.simDeviceStepRegistered_ || !(step.simRequest_ == request) ||
        (operation->simWait_ != SimWaitState::Waiting && !(retryDeadline && operation->simWait_ == SimWaitState::Delivered))) {
        return false;
    }
    if (operation->simTerminal_ == SimTerminalState::Open) {
        if (simRuntimeOperationStore_.AcceptResult(step, SimEffectKnowledge::Unknown) !=
            SimRuntimeOperationStore::ResultAdmission::Accepted) { return false; }
    } else if (operation->simTerminal_ != SimTerminalState::NeedsReconciliation) {
        return false;
    }
    const auto domain = pending->second.simTarget_.simRadioDomain_.value();
    const auto completion = pending->second.simCompletion_;
    const bool userSet = pending->second.simUserSet_;
    simRuntimeOperationStore_.EndWait(request, SimWaitState::TimedOut);
    simAssignmentService_.AcceptTransitionPhase(domain, request.simValue_,
        SimTransitionPhase::DevicePending, SimTransitionPhase::NeedsReconciliation);
    simRuntimeOperationStore_.MarkTerminal(request, SimTerminalState::NeedsReconciliation);
    const bool deliver = simRuntimeOperationStore_.ClaimCompletion(request);
    pending->second.simTimeoutDeliveryInFlight_ = true;
    if (usesThreePhaseProtocol) { FinishProtocolPhase(step, domain, guard); }
    guard.unlock();
    if (!usesThreePhaseProtocol) {
        simRadioPort_.EndLegacySenseSwitch(step, domain);
        simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, userSet);
    }
    if (deliver) {
        simCompletionPort_.CompleteLegacyInt(completion, 83886087);
    }
    guard.lock();
    const auto original = simPendingPrimarySwitches_.find(request.simValue_);
    if (original != simPendingPrimarySwitches_.end() && original->second.simStep_ == step) {
        original->second.simTimeoutDeliveryInFlight_ = false;
        if (usesThreePhaseProtocol && original->second.simNoDeviceEffect_) {
            FinishProtocolWithNoDeviceEffect(original->second, guard);
            return true;
        }
        const bool verifiedNoEffect = original->second.simMode_ == SimPrimarySwitchMode::WithoutModemRestart &&
            simStorePort_.SupportsTrackedParameterEvidence() && original->second.simLateDeviceEffect_ == SimEffectKnowledge::ConfirmedNotApplied;
        if (original->second.simNoDeviceEffect_ || verifiedNoEffect) { FinishPrimaryWithNoDeviceEffect(step); }
    }
    return true;
}

/** @brief Releases a proven no-effect dedicated request unless timeout delivery is active. */
void SimAssignmentService::FinishPrimaryWithNoDeviceEffect(const SimStepRef &step)
{
    const auto pending = simPendingPrimarySwitches_.find(step.simRequest_.simValue_);
    if (pending == simPendingPrimarySwitches_.end() || !(pending->second.simStep_ == step)) { return; }
    if (pending->second.simTimeoutDeliveryInFlight_) {
        pending->second.simNoDeviceEffect_ = true;
        return;
    }
    simAssignmentService_.AcceptTransitionPhase(pending->second.simTarget_.simRadioDomain_.value(),
        step.simRequest_.simValue_,
        SimTransitionPhase::NeedsReconciliation, SimTransitionPhase::Failed);
    simAssignmentService_.ReleaseRoleWriteSet(step.simRequest_.simValue_, kPrimaryRoleWriteSet);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(step.simRequest_, true);
    simPendingPrimarySwitches_.erase(pending);
}

/** @brief Current placeholder intentionally creates no new Primary retry. */
void SimAssignmentService::RetryPrimaryAfterReconciliation(SimRequestId)
{}
/** @brief Current placeholder reports no in-progress Primary and an expired bounded wait. */
SimLegacyActivationWaitResult SimAssignmentService::WaitForLegacyPrimaryBeforeActivation(SimSlotId)
{ return {false, true}; }
/** @brief Current placeholder admits no Activation/Primary conflict lease. */
std::optional<SimActivationConflictLease> SimAssignmentService::AdmitActivationBeforeDevice(const SimActivationConflictRequest &)
{ return std::nullopt; }
/** @brief Current placeholder rejects release because no activation lease is admitted. */
bool SimAssignmentService::ReleaseActivationConflict(const SimActivationConflictLease &, const SimActivationConflictEndEvidence &)
{ return false; }
/** @brief Current placeholder rejects transfer because no activation lease is admitted. */
bool SimAssignmentService::TransferActivationConflictToReconciliation(const SimActivationConflictLease &, SimEffectKnowledge)
{ return false; }
/** @brief Forwards entry preference directly to the parameter Store. */
void SimAssignmentService::AcceptEntryPrimaryPreference(bool userSet) { simStorePort_.WriteUserPrimaryPreference(userSet); }
/** @brief Current placeholder intentionally performs no Primary reevaluation. */
void SimAssignmentService::RecheckPrimaryAfterAccountChange(const SimPrimaryRecheck &)
{}
/** @brief Writes the user-set preference after the original profile File return. */
void SimAssignmentService::AcceptLocalProfilePreference(const SimStepRef &, SimSlotId)
{
    // Written after the original File return; Store failure must not replace prior roles.
    simStorePort_.WriteUserPrimaryPreference(true);
}
/** @brief Serializes and reserves initial account-role planning. */
std::optional<SimAccountRoleFragment> SimAssignmentService::PrepareAccountRoleFragment(const SimAccountRolePlanningInput &input)
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if ((!input.simExistingSubscription_ || input.simUseLegacySingleSlotRoles_) &&
        (simRoleProviderReceipts_[0] || simRoleProviderReceipts_[1])) { return std::nullopt; }
    return simAccountRoleProtocol_.Prepare(input);
}
/** @brief Serializes binding of a discovered identity to its reservation. */
bool SimAssignmentService::AcceptDiscoveredRoleProjection(const SimAccountRoleFragment &planned, SimSubscriptionId assigned)
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simAccountRoleProtocol_.AcceptDiscovered(planned, assigned);
}
/** @brief Serializes the original reservation ownership check. */
bool SimAssignmentService::StillOwnsInitialRoleReservation(const SimAccountRoleFragment &planned) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simAccountRoleProtocol_.StillOwns(planned);
}
/** @brief Serializes removal of an exact retained role receipt. */
void SimAssignmentService::ConfirmInitialRoleReceipt(const SimAccountRoleFragment &planned,
    const SimInitialRoleFinalizationEvidence &evidence)
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    simAccountRoleProtocol_.ConfirmReceipt(planned, evidence);
}

/** @brief Reads one confirmed persisted discovery role snapshot. */
std::optional<SimConfirmedDiscoveryRoles> SimAssignmentService::ReadConfirmedDiscoveryRoles(SimSubscriptionId id) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simAccountRoleProtocol_.ReadConfirmedDiscoveryRoles(id);
}

/** @brief Counts retained asynchronous discovery reservations. */
size_t SimAssignmentService::PendingDiscoveryRoles() const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simAccountRoleProtocol_.PendingDiscoveryRoles();
}

/** @brief Serializes token and evidence-qualified reservation finalization. */
bool SimAssignmentService::FinalizeInitialRoleReservation(const SimAccountRoleFragment &planned,
    const SimInitialRoleFinalizationEvidence &evidence)
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simAccountRoleProtocol_.Finalize(planned, evidence);
}
/** @brief Reads one sparse-identity row from a Legacy-shaped projection. */
std::optional<SimStoredAccountRoleFragment> SimAssignmentService::ReadStoredAccountRoles(SimSubscriptionId id,
    bool historical) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto &projection = simAccountRoleProtocol_.Projection(historical);
    const auto row = projection.find(id);
    return row == projection.end() ? std::nullopt : std::make_optional(row->second);
}

/** @brief Reads the selected projection revision. */
uint64_t SimAssignmentService::ReadRoleProjectionRevision(bool historicalView) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simAccountRoleProtocol_.Revision(historicalView);
}
/**
 * @brief Accepts a qualified Provider reload and refreshes the Manager's independent Voice/SMS preferences.
 * @param[in] delivery Complete role image with its epoch, revision, and Store coverage evidence.
 * @note Current reloads change preferences without writes or announcements. SMS fallback remains a read projection.
 */
void SimAssignmentService::AcceptReloadedRoleProjectionSet(const SimRoleReloadDelivery &delivery)
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (delivery.simReceipt_.load() != SimRoleReloadDisposition::Available) { return; }
    if (delivery.simEpoch_ != simReloadEpoch_ || simRoleProviderReceipts_[0] || simRoleProviderReceipts_[1] ||
        simAccountRoleProtocol_.HasPendingStorageRoles()) {
        auto expected = SimRoleReloadDisposition::Available;
        (void)delivery.simReceipt_.compare_exchange_strong(expected, SimRoleReloadDisposition::Rejected);
        return;
    }
    simAccountRoleProtocol_.AcceptReloadSet(delivery);
    if (!simHasManagerRoleProjection_ || delivery.simHistorical_ ||
        delivery.simReceipt_.load() != SimRoleReloadDisposition::Accepted) {
        return;
    }
    // Select only persisted marks for current accounts. Slot order breaks ties in a Provider image.
    const auto &rows = simAccountRoleProtocol_.Projection(false);
    std::optional<SimPrimaryTargetFacts> voice;
    std::optional<SimPrimaryTargetFacts> sms;
    const auto preferred = [](const auto &candidate, const auto &current) {
        return !current || (candidate.simActive_ != current->simActive_ ? candidate.simActive_ :
            candidate.simBinding_.simSlot_ < current->simBinding_.simSlot_);
    };
    for (const auto &slot : simSlotCatalog_.Slots()) {
        const auto target = simTopologyService_.ReadPrimaryTarget(slot.simSlot_);
        if (!target || target->simBinding_.simSubscription_.simLegacySimId_ <= 0) { continue; }
        const auto row = rows.find(target->simBinding_.simSubscription_);
        if (row == rows.end()) { continue; }
        if (row->second.simVoice_ && preferred(*target, voice)) { voice = target; }
        if (row->second.simSms_ && preferred(*target, sms)) { sms = target; }
    }
    const auto voicePreference = voice ? std::make_optional(voice->simBinding_.simSubscription_) : std::nullopt;
    const auto smsPreference = sms ? std::make_optional(sms->simBinding_.simSubscription_) : std::nullopt;
    simAssignmentService_.AcceptRoleSelection(
        {SimDefaultRole::Voice, voicePreference, voicePreference}, simAssignmentService_.Revision());
    simAssignmentService_.AcceptRoleSelection(
        {SimDefaultRole::Sms, smsPreference, smsPreference}, simAssignmentService_.Revision());
}


} // namespace OHOS::Telephony::MultiSim
