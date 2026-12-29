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

/** @brief Reports whether the original caller's wait ended by timeout. */
bool CallerTimedOut(const SimRuntimeOperation &operation)
{
    return operation.simWait_ == SimWaitState::TimedOut;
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

void SetLegacyDefaultCallMessage(SimAssignmentService &entry, const SimSetRoleCommand &command,
    const std::optional<SimBindingRef> &binding, const SimCompletionPlan &completion)
{
    entry.SetDefaultRole(command, binding, completion);
}

void SetLegacyManagerRole(SimAssignmentService &entry, const SimSetRoleCommand &command,
    const std::optional<SimBindingRef> &binding, const SimCompletionPlan &completion)
{
    entry.SetDefaultRole(command, binding, completion, SimRoleIngress::CORE_MANAGER);
}

void SetLegacyDefaultData(SimAssignmentService &entry, const SimBindingRef &binding,
    const SimCompletionPlan &completion)
{
    entry.SetDefaultRole({SimDefaultRole::Data, binding.simSubscription_, binding.simSlot_}, binding, completion);
}

SimAssignmentService::SimAssignmentService(const SimSlotCatalog &catalog, SimAssignmentStore &store,
    SimRadioExecutionPort &radio, SimAssignmentOutputPort &output, SimPrimaryTopologyPort &topology,
    SimLegacyIntCompletionPort &completion, SimRuntimeEpoch epoch, SimPrimarySwitchScope primaryScope)
    : simSupportsRoleProvider_(store.SupportsRoleProvider()),
      simHasIndependentRoleTransactions_(store.HasIndependentRoleTransactions()),
      simSlotCatalog_(catalog),
      simPrimarySwitchScope_(primaryScope),
      simReloadEpoch_(epoch),
      simRuntimeOperationStore_(epoch, SimRequestOwner::Assignment),
      simStorePort_(store),
      simRadioPort_(radio),
      simOutputPort_(output),
      simPrimaryTopologyPort_(topology),
      simCompletionPort_(completion)
{}

SimAssignmentService::PendingPrimarySwitch *SimAssignmentService::FindPendingSwitch(const SimStepRef &step)
{
    auto *pending = FindPendingSwitch(step.simRequest_);
    return pending && pending->simStep_ == step ? pending : nullptr;
}

SimAssignmentService::PendingPrimarySwitch *SimAssignmentService::FindPendingSwitch(SimRequestId request)
{
    const auto found = simPendingPrimarySwitches_.find(request.simValue_);
    return found != simPendingPrimarySwitches_.end() && found->second.simStep_.simRequest_ == request ?
        &found->second : nullptr;
}

void SimAssignmentService::RetainForReconciliation(SimRequestId request, const SimRadioDomainId &domain,
    SimTransitionPhase from, SimTransitionPhase to)
{
    simAssignmentAggregate_.AcceptTransitionPhase(domain, request.simValue_, from, to);
    simRuntimeOperationStore_.MarkTerminal(request, SimTerminalState::NeedsReconciliation);
}

/**
 * @brief Releases a completed projection while keeping any borrowed preference ticket reserved.
 * @param[in] request Original projection owner.
 * @param[in] members Members held by this projection before release.
 * @pre The commit lock protects both the aggregate and the separate hint receipt.
 */
void SimAssignmentService::ReleaseProjectionWriteSet(SimRequestId request, uint32_t members)
{
    if (simPreferenceWrite_ && simPreferenceWrite_->simEvidence_.simOperation_.simOriginal_.simRequest_ == request) {
        members &= ~kUserPreference;
    }
    if (simBorrowedPreferenceStep_ && simBorrowedPreferenceStep_->simRequest_ == request) {
        simBorrowedPreferenceStep_.reset();
    }
    simAssignmentAggregate_.ReleaseRoleWriteSet(request.simValue_, members);
}

/**
 * @brief Retires the Primary operation after its own effects end, independently of any borrowed preference.
 * @param[in] request Original Primary identity.
 * @pre The commit lock is held.
 */
void SimAssignmentService::ReleasePrimaryRequest(SimRequestId request)
{
    ReleaseProjectionWriteSet(request, kPrimaryRoleWriteSet);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(request, true);
    simPendingPrimarySwitches_.erase(request.simValue_);
}

void SimAssignmentService::EndFailedPrimaryRequest(SimRequestId request, const SimRadioDomainId &domain,
    SimTransitionPhase from)
{
    simAssignmentAggregate_.AcceptTransitionPhase(domain, request.simValue_, from, SimTransitionPhase::Failed);
    simRuntimeOperationStore_.MarkTerminal(request, SimTerminalState::Failed);
    ReleasePrimaryRequest(request);
}

/** @brief Claims completion once and invokes the compatibility sink outside the commit lock. */
void SimAssignmentService::CompleteOnce(SimRequestId request, const SimCompletionPlan &plan, int32_t result,
    SimTerminalState terminal, std::unique_lock<std::recursive_mutex> *commit)
{
    if (!simRuntimeOperationStore_.TryMarkTerminal(request, terminal)) {
        return;
    }
    const bool claimed = terminal == SimTerminalState::Open ? simRuntimeOperationStore_.ClaimEarlyCompletion(request) :
        simRuntimeOperationStore_.ClaimCompletion(request);
    if (claimed) {
        if (commit) {
            commit->unlock();
        }
        simCompletionPort_.CompleteLegacyInt(plan, result);
        if (commit) {
            commit->lock();
        }
    }
}

void SimAssignmentService::BindRetryScheduler(const std::shared_ptr<SimRetrySchedulerPort> &scheduler)
{
    simAssignmentRetrySchedulerPort_ = scheduler;
    simRetrySchedulerIsBound_ = static_cast<bool>(scheduler);
}

/** @brief Schedules a generation-qualified retry and revalidates state after scheduler registration. */
bool SimAssignmentService::ScheduleProtocolRetry(SimRequestId request, uint32_t attempt,
    std::unique_lock<std::recursive_mutex> &guard)
{
    auto *pending = FindPendingSwitch(request);
    if (!pending || pending->simRetryScheduled_ || simIsStopping_) {
        return false;
    }
    if (!simRetrySchedulerIsBound_) {
        pending->simRetryReady_ = true;
        return true;
    }
    const auto scheduler = simAssignmentRetrySchedulerPort_.lock();
    const std::weak_ptr<SimAssignmentService> self = weak_from_this();
    const std::weak_ptr<SimScheduledRetrySink> sink(self);
    if (!scheduler || sink.expired()) {
        return false;
    }
    const uint64_t generation = simNextRetryScheduleGeneration_++;
    const SimScheduledRetryEvent event {request, generation, attempt};
    pending->simRetryReady_ = true;
    pending->simRetryScheduled_ = true;
    pending->simRetryScheduleGeneration_ = generation;
    guard.unlock();
    const auto task = scheduler->ScheduleRetry(event, LEGACY_PRIMARY_PROTOCOL_RETRY_MS, sink);
    guard.lock();
    pending = FindPendingSwitch(request);
    if (!pending || !pending->simRetryScheduled_ || pending->simRetryScheduleGeneration_ != generation) {
        // A callback or Stop consumed the original intent while registration was in flight.
        CancelScheduledTask(task, guard);
        return true;
    }
    if (!task) {
        pending->simRetryReady_ = false;
        pending->simRetryScheduled_ = false;
        pending->simRetryScheduleGeneration_ = 0;
        return false;
    }
    pending->simRetrySchedulerTask_ = task;
    return true;
}

/** @brief Cancels a scheduler task outside the commit lock while retaining task ownership semantics. */
void SimAssignmentService::CancelScheduledTask(std::optional<uint64_t> task,
    std::unique_lock<std::recursive_mutex> &guard)
{
    if (!task) {
        return;
    }
    const auto scheduler = simAssignmentRetrySchedulerPort_.lock();
    if (!scheduler) {
        return;
    }
    guard.unlock();
    (void)scheduler->CancelRetry(*task);
    guard.lock();
}

/** @brief Arms a generation-qualified tracked-host deadline after verifying the original step. */
bool SimAssignmentService::ArmProtocolDeadline(const SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard)
{
    if (simPrimarySwitchScope_ != SimPrimarySwitchScope::TrackedHost) {
        return true;
    }
    const auto scheduler = simAssignmentRetrySchedulerPort_.lock();
    const std::weak_ptr<SimScheduledRetrySink> sink(weak_from_this());
    auto *pending = FindPendingSwitch(step);
    if (!scheduler || sink.expired() || simIsStopping_ || !pending) {
        return false;
    }
    const auto generation = simNextRetryScheduleGeneration_++;
    pending->simProtocolDeadlineGeneration_ = generation;
    const SimScheduledRetryEvent event {step.simRequest_, generation, step.simAttempt_,
        SimScheduledRetryEvent::Purpose::ProtocolDeadline};
    guard.unlock();
    const auto task = scheduler->ScheduleRetry(event, LEGACY_PRIMARY_PROTOCOL_DEADLINE_MS, sink);
    guard.lock();
    pending = FindPendingSwitch(step);
    if (!pending || pending->simProtocolDeadlineGeneration_ != generation || simIsStopping_) {
        CancelScheduledTask(task, guard);
        return false;
    }
    pending->simProtocolDeadlineTask_ = task;
    return task.has_value();
}

/** @brief Invalidates and cancels the exact attempt protocol deadline. */
void SimAssignmentService::CancelProtocolDeadline(const SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard)
{
    auto *pending = FindPendingSwitch(step.simRequest_);
    if (!pending || pending->simStep_.simAttempt_ != step.simAttempt_) {
        return;
    }
    pending->simProtocolDeadlineGeneration_ = 0;
    const auto task = std::exchange(pending->simProtocolDeadlineTask_, std::nullopt);
    CancelScheduledTask(task, guard);
}

bool SimAssignmentService::AcceptScheduledProtocolRetry(const SimScheduledRetryEvent &event)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    auto *pending = FindPendingSwitch(event.simRequest_);
    if (simIsStopping_ || !pending) {
        return false;
    }
    if (event.simPurpose_ == SimScheduledRetryEvent::Purpose::ProtocolDeadline) {
        if (event.simScheduleGeneration_ == 0 ||
            pending->simProtocolDeadlineGeneration_ != event.simScheduleGeneration_ ||
            pending->simStep_.simAttempt_ != event.simAttempt_) {
            return false;
        }
        pending->simProtocolDeadlineGeneration_ = 0;
        pending->simProtocolDeadlineTask_.reset();
        return ExpirePrimarySwitch(
            event.simRequest_, PrimarySwitchExpirationSource::PROTOCOL_DEADLINE, guard);
    }
    if (!pending->simRetryScheduled_ || pending->simRetryScheduleGeneration_ != event.simScheduleGeneration_ ||
        pending->simAttemptCount_ != event.simAttempt_) {
        return false;
    }
    pending->simRetryScheduled_ = false;
    pending->simRetrySchedulerTask_.reset();
    return AcceptProtocolRetryDue(event.simRequest_, guard);
}

void SimAssignmentService::RequestStopAccepting()
{
    simIsStopping_.store(true, std::memory_order_release);
}

SimAssignmentService::ScheduledRetryStopResult SimAssignmentService::StopAcceptingAndObserveScheduledRetries()
{
    RequestStopAccepting();
    bool noPending = false;
    {
        // A switch that only waits for its next attempt has no work at the device and can end here. Every other one
        // stays until its device effect is known.
        std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
        for (auto entry = simPendingPrimarySwitches_.begin(); entry != simPendingPrimarySwitches_.end();) {
            const auto &pending = entry->second;
            ++entry; // The current entry may be erased below.
            const auto request = pending.simStep_.simRequest_;
            const auto operation = simRuntimeOperationStore_.Read(request);
            if (pending.simRetryReady_ && pending.simPhase_ == PROTOCOL_PHASE_COMPLETE && operation &&
                operation->simTerminal_ == SimTerminalState::Open) {
                EndFailedPrimaryRequest(request, pending.Domain(), SimTransitionPhase::Reconciling);
            }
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

bool SimAssignmentService::StopAcceptingAndCancelScheduledRetries()
{
    return StopAcceptingAndObserveScheduledRetries().simNoPending_;
}

bool SimAssignmentService::IsStoppingPrimaryRequests() const
{
    return simIsStopping_.load(std::memory_order_acquire);
}

bool SimAssignmentService::HasPendingDeviceEffects() const
{
    return ReadPrimaryCloseEffects().simDevice_;
}

SimAssignmentService::PrimaryCloseEffects SimAssignmentService::ReadPrimaryCloseEffects() const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    PrimaryCloseEffects effects {false,
        simPreferenceWrite_.has_value() || !simPendingPreferences_.empty() ||
            (simPrimaryProjectionReceipt_ && simPrimaryProjectionReceipt_->simWriteSet_ == kPrimaryRoleWriteSet),
        false};
    for (const auto &entry : simPendingPrimarySwitches_) {
        effects.simDevice_ |= !entry.second.simProtocolDeviceEnded_;
        effects.simCompletedDeviceNeedsReconciliation_ |= entry.second.simProtocolDeviceEnded_;
    }
    return effects;
}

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
    receipt.simPreferenceWrite_ = simPreferenceWrite_;
    receipt.simPendingPreferences_ = simPendingPreferences_;
    for (const auto &provider : simRoleProviderReceipts_) {
        if (provider) {
            receipt.simProviderWrites_.push_back(provider->simEvidence_);
        }
    }
    receipt.simDiscoveryRoles_ = simAccountRoleProtocol_.ReadPendingDiscoveryRoles();
    return receipt;
}

std::optional<SimAssignmentService::SimPrimaryProjectionReceipt> SimAssignmentService::ReadPrimaryProjectionReceipt()
    const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simPrimaryProjectionReceipt_ && simPrimaryProjectionReceipt_->simWriteSet_ == kPrimaryRoleWriteSet ?
        simPrimaryProjectionReceipt_ :
        std::nullopt;
}

std::optional<SimTrackedParameterEvidence> SimAssignmentService::ReadDataParameterReceipt() const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (!simPrimaryProjectionReceipt_ || simPrimaryProjectionReceipt_->simWriteSet_ != kDefaultDataWriteSet) {
        return std::nullopt;
    }
    return simPrimaryProjectionReceipt_->simWrites_[static_cast<size_t>(SimTrackedParameterKey::DefaultData)];
}

SimRequestId SimAssignmentService::StartPrimarySwitch(const SimSwitchPrimaryCommand &command)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const SimRequestId request = simRuntimeOperationStore_.Begin(command.simTarget_, command.simCompletion_,
        command.simParent_);
    const bool foreignParent = command.simParent_ &&
        command.simParent_->simRequest_.simEpoch_ != request.simEpoch_;
    // The checks run in this order. Nothing is stored or sent until the radio domain and Primary roles are reserved.
    SimPrimarySwitchStartContext context {command, request};
    const bool admitted = !simIsStopping_ && !foreignParent &&
        simRuntimeOperationStore_.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt) &&
        ReadInitialPrimarySwitchTarget(context) && ReadCurrentPrimarySwitchObservation(context, guard) &&
        PlanPreparedPrimarySwitch(context) && !command.ManualPrimaryHasPriority() &&
        simAssignmentAggregate_.AdmitTransitionWithRoleWriteSet(*context.simTarget_, request.simValue_,
            kPrimaryRoleWriteSet) == SimTransitionAdmission::Admitted;
    if (!admitted) {
        CompleteOnce(request, command.simCompletion_, -1, SimTerminalState::Failed, &guard);
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
        return request;
    }
    ExecutePreparedPrimarySwitch(context, guard);
    return request;
}

/** @brief Resolves a catalog target, active binding, revision, and nonempty ICCID. */
bool SimAssignmentService::ReadInitialPrimarySwitchTarget(SimPrimarySwitchStartContext &context)
{
    const auto *target = simSlotCatalog_.Find(context.simCommand_.simTarget_.simSlot_);
    const auto facts = simPrimaryTopologyPort_.ReadPrimaryTarget(context.simCommand_.simTarget_.simSlot_);
    if (!target || !target->simRadioDomain_ || !facts || !facts->simActive_ || facts->simIccid_.empty() ||
        !(facts->simBinding_.simSlot_ == context.simCommand_.simTarget_.simSlot_) ||
        !(context.simCommand_.simExpectedBinding_ == facts->simBinding_)) {
        return false;
    }
    context.simTarget_ = target;
    context.simFacts_ = facts;
    return true;
}

/** @brief Reads Radio outside the commit lock, then revalidates binding/topology before use. */
bool SimAssignmentService::ReadCurrentPrimarySwitchObservation(SimPrimarySwitchStartContext &context,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto slot = context.simCommand_.simTarget_.simSlot_;
    if (simPrimarySwitchScope_ == SimPrimarySwitchScope::DirectPrimaryUpdateOnly &&
        !simStorePort_.SupportsTrackedParameterEvidence()) {
        return false;
    }
    guard.unlock();
    auto observed = simRadioPort_.ReadPrimaryRadioObservation(slot);
    guard.lock();
    // The card may have been replaced while the lock was released.
    const auto refreshedFacts = simPrimaryTopologyPort_.ReadPrimaryTarget(slot);
    const auto &facts = *context.simFacts_;
    if (simIsStopping_ || !refreshedFacts || !refreshedFacts->SameAccount(facts) ||
        refreshedFacts->simActive_ != facts.simActive_) {
        return false;
    }
    if (!(observed.simSlot_ == slot) || observed.simObservationRevision_ == 0 || !observed.simCurrentModemId_ ||
        *observed.simCurrentModemId_ < 0) {
        return false;
    }
    context.simObservation_ = std::move(observed);
    return true;
}

/** @brief Selects the execution mode and the modem member that the device route must address. */
bool SimAssignmentService::PlanPreparedPrimarySwitch(SimPrimarySwitchStartContext &context)
{
    const auto &observed = *context.simObservation_;
    const bool alreadyOnPrimaryModem = *observed.simCurrentModemId_ == 0;
    const auto plan = PlanPrimarySwitch({*context.simTarget_, context.simCommand_.simUserSet_,
        observed.simDedicatedPrimaryRilSupported_, alreadyOnPrimaryModem, observed.simVendorMappingRequired_});
    if (!plan || plan->simMode_ == SimPrimarySwitchMode::VendorRouteMapping) {
        return false;
    }
    context.simMode_ = plan->simMode_;
    if (context.simMode_ != SimPrimarySwitchMode::WithoutModemRestart && !observed.simOrdinarySwitchAllowed_) {
        return false;
    }
    if (context.simMode_ == SimPrimarySwitchMode::AlreadyPrimary) {
        return true;
    }
    if (simPrimarySwitchScope_ == SimPrimarySwitchScope::DirectPrimaryUpdateOnly || !observed.simRouting_) {
        return false;
    }
    const auto &routing = *observed.simRouting_;
    const auto target = std::find_if(routing.simMembers_.begin(), routing.simMembers_.end(),
        [&](const auto &member) { return member.simNativeMember_ == routing.simTargetMember_; });
    if (target == routing.simMembers_.end() || (context.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol &&
        !CanPlanRadioProtocolSwitch(observed, *target))) {
        return false;
    }
    context.simTargetMember_ = *target;
    return true;
}

/**
 * @brief Dispatches the admitted Primary route while retaining the entire write set.
 * @param[in,out] context Original target, selected mode and device routing facts.
 * @param[in,out] guard Commit lock released for external execution by the selected route.
 */
void SimAssignmentService::ExecutePreparedPrimarySwitch(SimPrimarySwitchStartContext &context,
    std::unique_lock<std::recursive_mutex> &guard)
{
    if (context.simMode_ == SimPrimarySwitchMode::WithoutModemRestart) {
        ExecuteDedicatedPrimarySwitch(context, guard);
    } else if (context.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol) {
        ExecuteThreePhasePrimarySwitch(context, guard);
    } else if (simPrimarySwitchScope_ == SimPrimarySwitchScope::ExistingBranches) {
        ExecuteParameterOnlyPrimarySwitch(context, guard);
    } else {
        RunTrackedPrimaryParameters({{context.simRequest_, 1, 0}, SimTransitionPhase::Admitted, context.simCommand_,
            *context.simTarget_, *context.simFacts_, nullptr}, guard);
    }
}

/**
 * @brief Moves an admitted request to its device step, or fails it while nothing has been sent.
 * @param[in] context Original request and target.
 * @param[in] step Last step used by the preparation.
 * @param[in] from Admitted, or ParametersWritten when the route stores its parameters first.
 * @param[in,out] guard Released while a failed request is completed.
 * @return The registered device step, or no value after the request was completed and released.
 */
std::optional<SimStepRef> SimAssignmentService::BeginDeviceStep(const SimPrimarySwitchStartContext &context,
    const SimStepRef &step, SimTransitionPhase from, std::unique_lock<std::recursive_mutex> &guard)
{
    const SimStepRef deviceStep {context.simRequest_, step.simStep_ + 1, step.simAttempt_};
    if (simRuntimeOperationStore_.AdvanceStep(step, deviceStep.simStep_, deviceStep.simAttempt_, std::nullopt) &&
        simRuntimeOperationStore_.RecordRadioStep(deviceStep) &&
        simAssignmentAggregate_.AcceptTransitionPhase(context.Domain(), context.simRequest_.simValue_, from,
            SimTransitionPhase::DevicePending)) {
        return deviceStep;
    }
    CompleteOnce(context.simRequest_, context.simCommand_.simCompletion_, -1, SimTerminalState::Failed, &guard);
    ReleasePrimaryRequest(context.simRequest_);
    return std::nullopt;
}

/** @brief Records what both device routes must remember about the original request until its effect is known. */
SimAssignmentService::PendingPrimarySwitch SimAssignmentService::MakePendingSwitch(
    const SimPrimarySwitchStartContext &context, const SimStepRef &deviceStep)
{
    PendingPrimarySwitch pending;
    pending.simStep_ = deviceStep;
    pending.simFacts_ = *context.simFacts_;
    pending.simTarget_ = *context.simTarget_;
    pending.simCommand_ = context.simCommand_;
    pending.simMode_ = context.simMode_;
    pending.simProtocolSession_ = simNextRadioProtocolSession_++;
    pending.simTargetMember_ = context.simTargetMember_->simNativeMember_;
    return pending;
}

/** @brief Writes preference, registers the device step, and starts the dedicated handoff. */
void SimAssignmentService::ExecuteDedicatedPrimarySwitch(SimPrimarySwitchStartContext &context,
    std::unique_lock<std::recursive_mutex> &guard)
{
    SimStepRef step {context.simRequest_, 1, 0};
    const auto preferenceSettled = WritePrimaryPreferenceBeforeDedicatedSwitch(context, step, guard);
    if (!preferenceSettled) {
        return;
    }
    const auto deviceStep = BeginDeviceStep(context, step, SimTransitionPhase::Admitted, guard);
    if (!deviceStep) {
        return;
    }
    auto pending = MakePendingSwitch(context, *deviceStep);
    pending.simMembers_ = {*context.simTargetMember_};
    const auto saved = simPendingPrimarySwitches_.emplace(context.simRequest_.simValue_, std::move(pending)).first;
    SubmitDedicatedPrimarySwitch(context, saved->second, *preferenceSettled, guard);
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
        // The full reservation remains visible to independent hints throughout the synchronous call.
        simPrimaryCommitGuard.unlock();
        const auto simPrimaryPreferenceResult =
            simStorePort_.WriteUserPrimaryPreference(simPrimarySwitchContext.simCommand_.simUserSet_);
        simPrimaryCommitGuard.lock();
        if (simPrimaryPreferenceResult.simCallFinished_) {
            return simPrimaryPreferenceResult.simParameterResult_ == 0;
        }
        RetainForReconciliation(simPrimarySwitchContext.simRequest_, simPrimarySwitchContext.Domain(),
            SimTransitionPhase::Admitted, SimTransitionPhase::Reconciling);
        return std::nullopt;
    }
    simPrimaryProjectionReceipt_.emplace(SimPrimaryProjectionReceipt {
        simPrimarySwitchContext.simRequest_, SimPrimaryProjectionStage::Preference,
        simPrimarySwitchContext.simFacts_->simBinding_});
    const bool simTrackedPreferenceWriteReturned = WriteTrackedParameter(SimTrackedParameterKey::Preference,
        simPrimaryPreferenceStep, &*simPrimarySwitchContext.simFacts_, simPrimarySwitchContext.simCommand_.simUserSet_,
        simPrimaryCommitGuard);
    const auto &simPrimaryPreferenceWriteEvidence =
        simPrimaryProjectionReceipt_->simWrites_[static_cast<size_t>(SimTrackedParameterKey::Preference)];
    if (!simPrimaryPreferenceWriteEvidence) {
        simPrimaryProjectionReceipt_.reset();
        simAssignmentAggregate_.AcceptTransitionPhase(simPrimarySwitchContext.Domain(),
            simPrimarySwitchContext.simRequest_.simValue_, SimTransitionPhase::Admitted, SimTransitionPhase::Failed);
        CompleteOnce(simPrimarySwitchContext.simRequest_, simPrimarySwitchContext.simCommand_.simCompletion_, -1,
            SimTerminalState::Failed, &simPrimaryCommitGuard);
        ReleasePrimaryRequest(simPrimarySwitchContext.simRequest_);
        return std::nullopt;
    }
    if (!simTrackedPreferenceWriteReturned ||
        !IsTrackedParameterEffectSettled(simPrimaryPreferenceWriteEvidence->simOutcome_)) {
        RetainForReconciliation(simPrimarySwitchContext.simRequest_, simPrimarySwitchContext.Domain(),
            SimTransitionPhase::Admitted, SimTransitionPhase::Reconciling);
        // Completion releases the lock; this stage keeps reconciliation from settling the receipt meanwhile.
        simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::Completion;
        CompleteOnce(simPrimarySwitchContext.simRequest_, simPrimarySwitchContext.simCommand_.simCompletion_,
            LEGACY_PRIMARY_DEVICE_FAILURE, SimTerminalState::NeedsReconciliation, &simPrimaryCommitGuard);
        simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::Preference;
        return std::nullopt;
    }
    simPrimaryProjectionReceipt_.reset();
    return true;
}

/** @brief Publishes STARTED, performs qualified handoff, and closes only a proven unsent request. */
void SimAssignmentService::SubmitDedicatedPrimarySwitch(const SimPrimarySwitchStartContext &context,
    const PendingPrimarySwitch &pending, bool preferenceSettled, std::unique_lock<std::recursive_mutex> &guard)
{
    const auto request = context.simRequest_;
    const SimStepRef sentStep = pending.simStep_;
    const SimRadioSwitchRequest device {sentStep, context.simTargetMember_->simRoute_, context.Domain(),
        SimPrimarySwitchMode::WithoutModemRestart, context.simFacts_->simBinding_, pending.simProtocolSession_, 0, 1,
        context.simTargetMember_};
    guard.unlock();
    simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::STARTED, context.simCommand_.simUserSet_);
    guard.lock();
    const auto handoff = SubmitRadioOutsideCommit(device, *context.simFacts_, guard, /* firstInAttempt = */ true);
    const auto operation = simRuntimeOperationStore_.Read(request);
    if (handoff == SimRadioSubmitDisposition::HandoffAccepted || !operation || !FindPendingSwitch(sentStep)) {
        return; // The device result, or the timeout, decides the rest.
    }
    const bool waiting = operation->simTerminal_ == SimTerminalState::Open;
    const bool provenUnsent = handoff == SimRadioSubmitDisposition::ConfirmedNotSent && preferenceSettled &&
        (waiting || CallerTimedOut(*operation));
    if (!provenUnsent) {
        if (waiting) {
            RetainForReconciliation(request, context.Domain(), SimTransitionPhase::DevicePending,
                SimTransitionPhase::NeedsReconciliation);
        }
        return;
    }
    if (waiting) {
        simAssignmentAggregate_.AcceptTransitionPhase(context.Domain(), request.simValue_,
            SimTransitionPhase::DevicePending, SimTransitionPhase::Failed);
        simRuntimeOperationStore_.AcceptResult(sentStep, SimEffectKnowledge::NotSent);
        simRuntimeOperationStore_.EndWait(request, SimWaitState::Delivered);
        simRuntimeOperationStore_.MarkTerminal(request, SimTerminalState::Failed);
        guard.unlock();
        simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, context.simCommand_.simUserSet_);
        guard.lock();
        CompleteOnce(request, context.simCommand_.simCompletion_, LEGACY_PRIMARY_DEVICE_FAILURE,
            SimTerminalState::Failed, &guard);
    }
    FinishPrimaryWithNoDeviceEffect(sentStep);
}

/** @brief Saves/prewrites parameters and starts the first protocol CHECK phase. */
void SimAssignmentService::ExecuteThreePhasePrimarySwitch(SimPrimarySwitchStartContext &context,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto request = context.simRequest_;
    guard.unlock();
    const auto oldParameters = simStorePort_.ReadPrimaryParameters();
    guard.lock();
    if (!oldParameters.simConfirmed_ || simIsStopping_ ||
        !simPrimaryTopologyPort_.WithCurrentPrimaryTarget(*context.simFacts_, [] {})) {
        simAssignmentAggregate_.AcceptTransitionPhase(context.Domain(), request.simValue_,
            SimTransitionPhase::Admitted, SimTransitionPhase::Failed);
        CompleteOnce(request, context.simCommand_.simCompletion_, -1, SimTerminalState::Failed, &guard);
        ReleasePrimaryRequest(request);
        return;
    }
    // The new parameters are stored before the first command. The old ones stay with the request for the rollback.
    SimStepRef step {request, 1, 0};
    if (!PrepareThreePhaseParameters(context, step, oldParameters, guard)) {
        return;
    }
    simAssignmentAggregate_.AcceptTransitionPhase(context.Domain(), request.simValue_, SimTransitionPhase::Admitted,
        SimTransitionPhase::ParametersWritten);
    const auto checkStep = BeginDeviceStep(context, step, SimTransitionPhase::ParametersWritten, guard);
    if (!checkStep) {
        return;
    }
    auto pending = MakePendingSwitch(context, *checkStep);
    pending.simPhase_ = PROTOCOL_PHASE_CHECK;
    pending.simMembers_ = context.simObservation_->simRouting_->simMembers_;
    pending.simOldParameters_ = oldParameters;
    simPendingPrimarySwitches_.emplace(request.simValue_, std::move(pending));
    guard.unlock();
    simOutputPort_.PublishPrimaryPhase(
        SimPrimaryPhaseNotification::STARTED, false); // Legacy ignores the user-set flag on the three-phase route.
    guard.lock();
    (void)SubmitProtocolCheck(*checkStep, guard);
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
        FailProtocolPreparation(context.simRequest_, context.Domain(), SimTransitionPhase::Admitted,
            context.simCommand_.simCompletion_, guard);
        return false;
    }
    // Hold the write set rather than the mutex across both synchronous parameter calls.
    guard.unlock();
    const auto preference = writesPreference ?
        simStorePort_.WriteUserPrimaryPreference(context.simCommand_.simUserSet_) :
        SimAssignmentParameterResult {0, true};
    const auto primary = simStorePort_.WritePrimaryParameters(context.simTarget_->simSlot_,
        context.simFacts_->simIccid_);
    guard.lock();
    if (!preference.simCallFinished_ || !primary.simCallFinished_) {
        RetainForReconciliation(context.simRequest_, context.Domain(), SimTransitionPhase::Admitted,
            SimTransitionPhase::Reconciling);
        return false;
    }
    simAssignmentAggregate_.AcceptPrimaryParameterProjection(context.simTarget_->simSlot_);
    return true;
}

/**
 * @brief Projects Primary and Data before each notification on the component-only synchronous route.
 * @param[in] context Admitted switch with the original preference writer and binding.
 * @param[in,out] guard Released for Store, notifications and completion. The request retains the full write set.
 * @pre The caller holds the Primary write set and commit lock.
 */
void SimAssignmentService::ExecuteParameterOnlyPrimarySwitch(const SimPrimarySwitchStartContext &context,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto request = context.simRequest_;
    const auto slot = context.simTarget_->simSlot_;
    const auto subscription = context.simFacts_->simBinding_.simSubscription_;
    const bool writesPreference = context.simCommand_.simPreferenceWrite_ == SimPrimaryPreferenceWrite::ASSIGNMENT;
    const bool userSet = context.simCommand_.simUserSet_;
    // A hint arriving during Store must see this reservation before the switch completes.
    guard.unlock();
    const bool finished = (!writesPreference || simStorePort_.WriteUserPrimaryPreference(userSet).simCallFinished_) &&
        simStorePort_.WritePrimaryParameters(slot, context.simFacts_->simIccid_).simCallFinished_;
    guard.lock();
    if (!finished) {
        RetainForReconciliation(request, context.Domain(), SimTransitionPhase::Admitted,
            SimTransitionPhase::Reconciling);
        return;
    }
    simAssignmentAggregate_.AcceptPrimaryParameterProjection(slot);
    simAssignmentAggregate_.AcceptTransitionPhase(context.Domain(), request.simValue_, SimTransitionPhase::Admitted,
        SimTransitionPhase::ParametersWritten);
    guard.unlock();
    simOutputPort_.PublishMainCardChanged(slot);
    const auto data = simStorePort_.WriteDefaultData(slot);
    guard.lock();
    if (!data.simCallFinished_) {
        RetainForReconciliation(request, context.Domain(), SimTransitionPhase::ParametersWritten,
            SimTransitionPhase::Reconciling);
        return;
    }
    simAssignmentAggregate_.AcceptDataParameterProjection(slot, subscription);
    guard.unlock();
    simOutputPort_.PublishDefaultDataChanged(slot, subscription);
    guard.lock();
    simAssignmentAggregate_.AcceptTransitionPhase(context.Domain(), request.simValue_,
        SimTransitionPhase::ParametersWritten, SimTransitionPhase::Completed);
    CompleteOnce(request, context.simCommand_.simCompletion_, 0, SimTerminalState::Succeeded, &guard);
    ReleasePrimaryRequest(request);
}

namespace {
using SimPrimaryProjectionStage = SimAssignmentService::SimPrimaryProjectionStage;
/** @brief Maps a tracked key to its externally visible receipt stage. */
SimPrimaryProjectionStage ParameterStage(SimTrackedParameterKey key)
{
    if (key == SimTrackedParameterKey::Preference) {
        return SimPrimaryProjectionStage::Preference;
    }
    if (key == SimTrackedParameterKey::DefaultData) {
        return SimPrimaryProjectionStage::DataParameters;
    }
    return SimPrimaryProjectionStage::PrimaryParameters;
}

/** @brief Finds the first tracked write whose effect remains unsettled. */
std::optional<SimPrimaryProjectionStage> FirstUnresolved(
    const SimAssignmentService::SimPrimaryProjectionReceipt &receipt)
{
    for (const auto &write : receipt.simWrites_) {
        if (write && !IsTrackedParameterEffectSettled(write->simOutcome_)) {
            return ParameterStage(write->simOperation_.simKey_);
        }
    }
    return std::nullopt;
}

/** @brief Reports whether either Primary parameter was confirmed applied. */
bool AnyPrimaryParameterApplied(const SimAssignmentService::SimPrimaryProjectionReceipt &receipt)
{
    for (const auto key : {SimTrackedParameterKey::PrimarySlot, SimTrackedParameterKey::PrimaryIccid}) {
        const auto &original = receipt.simWrites_[static_cast<size_t>(key)];
        if (original && original->simOutcome_.simEffect_ == SimEffectKnowledge::ConfirmedApplied) {
            return true;
        }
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
bool SimAssignmentService::WriteTrackedParameter(SimTrackedParameterKey key, SimStepRef &step,
    const SimPrimaryTargetFacts *facts, bool userSet, std::unique_lock<std::recursive_mutex> &guard,
    const SimPrimaryParameterSnapshot *restore, bool requireOpenAdmission, SimRoleIngress ingress,
    std::optional<SimSlotId> unboundDataSlot)
{
    auto &receipt = *simPrimaryProjectionReceipt_;
    auto &original = receipt.simWrites_[static_cast<size_t>(key)];
    const auto registerWrite = [&] {
        if (requireOpenAdmission && simIsStopping_) {
            return;
        }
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
        if (simAssignmentAggregate_.OwnsRoleWriteSet(step.simRequest_.simValue_, kPrimaryRoleWriteSet)) {
            registerWrite();
        }
    } else if (facts && key == SimTrackedParameterKey::DefaultData && ingress == SimRoleIngress::CORE_MANAGER) {
        simPrimaryTopologyPort_.WithCurrentDefaultDataTarget(*facts, registerWrite);
    } else if (facts) {
        simPrimaryTopologyPort_.WithCurrentPrimaryTarget(*facts, registerWrite);
    } else if (unboundDataSlot && key == SimTrackedParameterKey::DefaultData &&
        ingress == SimRoleIngress::CORE_MANAGER) {
        registerWrite();
    }
    if (!original) {
        return false;
    }

    receipt.simStoreCallInFlight_ = true;
    guard.unlock();
    const auto outcome = restore ?
        simStorePort_.RestorePrimaryParameter(original->simOperation_, *restore) :
        simStorePort_.WriteTrackedParameter(original->simOperation_,
            facts ? facts->simBinding_.simSlot_ : *unboundDataSlot, facts ? facts->simIccid_ : std::string {}, userSet);
    guard.lock();
    original->simOutcome_ = outcome;
    receipt.simStoreCallInFlight_ = false;
    return outcome.simCall_.simCallFinished_;
}

/** @brief Restores a valid original Primary snapshot through tracked or Legacy writes. */
bool SimAssignmentService::RestoreTrackedPrimary(SimStepRef &step, const SimPrimaryTargetFacts &facts,
    const SimPrimaryParameterSnapshot &old, std::unique_lock<std::recursive_mutex> &guard)
{
    if (!old.CanRestore()) {
        return true;
    }
    if (!simStorePort_.SupportsTrackedParameterEvidence()) {
        guard.unlock();
        const bool returned = simStorePort_.RestorePrimaryIfLegacyValid(old).simCallFinished_;
        guard.lock();
        return returned;
    }
    simPrimaryProjectionReceipt_.emplace(SimPrimaryProjectionReceipt {step.simRequest_,
        SimPrimaryProjectionStage::PrimaryParameters, facts.simBinding_});
    simPrimaryProjectionReceipt_->simRestore_ = old;
    if (!ContinuePrimaryRestore(step, guard)) {
        return false;
    }
    simPrimaryProjectionReceipt_.reset();
    return true;
}

/** @brief Advances tracked Primary restoration and stops on an unsettled key. */
bool SimAssignmentService::ContinuePrimaryRestore(SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard)
{
    auto &receipt = *simPrimaryProjectionReceipt_;
    for (const auto key : {SimTrackedParameterKey::PrimarySlot, SimTrackedParameterKey::PrimaryIccid}) {
        const auto &write = receipt.simWrites_[static_cast<size_t>(key)];
        if (!write) {
            (void)WriteTrackedParameter(key, step, nullptr, false, guard, &*receipt.simRestore_);
        }
        if (!write || !IsTrackedParameterEffectSettled(write->simOutcome_) ||
            write->simOutcome_.simEffect_ != SimEffectKnowledge::ConfirmedApplied) {
            return false;
        }
    }
    return true;
}

/** @brief Reprojects the saved decimal slot into aggregate state. */
void SimAssignmentService::AcceptRestoredPrimaryProjection(const SimPrimaryParameterSnapshot &old)
{
    for (const auto &slot : simSlotCatalog_.Slots()) {
        if (std::to_string(slot.simSlot_.simLegacySlotId_) == old.simSlotText_) {
            simAssignmentAggregate_.AcceptPrimaryParameterProjection(slot.simSlot_);
            return;
        }
    }
}

/** @brief Tracks protocol prewrites and retains unresolved/restoration evidence. */
bool SimAssignmentService::PrepareTrackedProtocolParameters(SimStepRef &step, const SimPrimaryTargetFacts &facts,
    const SimPrimaryParameterSnapshot &old, std::optional<bool> preference,
    std::unique_lock<std::recursive_mutex> &guard)
{
    simPrimaryProjectionReceipt_.emplace(SimPrimaryProjectionReceipt {step.simRequest_,
        preference ? SimPrimaryProjectionStage::Preference : SimPrimaryProjectionStage::PrimaryParameters,
        facts.simBinding_});
    const auto write = [&](SimTrackedParameterKey key) {
        if (simIsStopping_) {
            return false;
        }
        (void)WriteTrackedParameter(key, step, &facts, preference.value_or(false), guard, nullptr, true);
        const auto &original = simPrimaryProjectionReceipt_->simWrites_[static_cast<size_t>(key)];
        // Legacy SavePrimaryCardInfo ignores the results of its parameter calls. Here an unknown effect stops the
        // preparation.
        return original && IsTrackedParameterEffectSettled(original->simOutcome_);
    };
    const bool ready = (!preference || write(SimTrackedParameterKey::Preference)) &&
        write(SimTrackedParameterKey::PrimarySlot) && write(SimTrackedParameterKey::PrimaryIccid) &&
        !simIsStopping_ && simPrimaryTopologyPort_.WithCurrentPrimaryTarget(facts, [&] {
            simAssignmentAggregate_.AcceptPrimaryParameterProjection(facts.simBinding_.simSlot_);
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
    if (mustRestore && RestoreTrackedPrimary(step, facts, old, guard)) {
        AcceptRestoredPrimaryProjection(old);
    }
    return false;
}

/**
 * @brief Returns a failed preparation while preserving unresolved parameter evidence.
 * @param[in] request Primary write-set owner.
 * @param[in] domain Radio domain reserved for the original transition.
 * @param[in] phase Phase in which preparation failed.
 * @param[in] completion Original caller route.
 * @param[in,out] guard Commit lock released for completion and reacquired before releasing members.
 */
void SimAssignmentService::FailProtocolPreparation(SimRequestId request, const SimRadioDomainId &domain,
    SimTransitionPhase phase, const SimCompletionPlan &completion, std::unique_lock<std::recursive_mutex> &guard)
{
    if (simPrimaryProjectionReceipt_) {
        // A parameter write is still unknown. The caller is answered now, and the receipt stays for the evidence.
        simAssignmentAggregate_.AcceptTransitionPhase(domain, request.simValue_, phase,
            SimTransitionPhase::Reconciling);
        const auto outstanding = simPrimaryProjectionReceipt_->simOutstanding_;
        // Completion releases the lock; this stage keeps reconciliation from settling the receipt meanwhile.
        simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::Completion;
        CompleteOnce(request, completion, LEGACY_PRIMARY_DEVICE_FAILURE, SimTerminalState::NeedsReconciliation,
            &guard);
        simPrimaryProjectionReceipt_->simOutstanding_ = outstanding;
        return;
    }
    simAssignmentAggregate_.AcceptTransitionPhase(domain, request.simValue_, phase, SimTransitionPhase::Failed);
    CompleteOnce(request, completion, LEGACY_PRIMARY_DEVICE_FAILURE, SimTerminalState::Failed, &guard);
    ReleaseProjectionWriteSet(request, kPrimaryRoleWriteSet);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(request, true);
}

/**
 * @brief Stores and publishes the new Primary and default Data slots, then answers the original request.
 *
 * Every write keeps its own evidence in the projection receipt. A write that ends unknown stops the sequence, and the
 * receipt then holds the roles of the request until ReconcileTrackedParameter learns what was stored.
 *
 * @param[in] run Original request with the facts that qualify it; its step and phase advance during the sequence.
 * @param[in,out] guard Released during Store I/O, notifications and completion.
 */
void SimAssignmentService::RunTrackedPrimaryParameters(PrimaryParameterRun run,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto request = run.simStep_.simRequest_;
    const auto &domain = *run.simTarget_.simRadioDomain_;
    simPrimaryProjectionReceipt_.emplace(SimPrimaryProjectionReceipt {request, run.StoresPreference() ?
        SimPrimaryProjectionStage::Preference : SimPrimaryProjectionStage::PrimaryParameters,
        run.simFacts_.simBinding_});
    const bool success = StoreAndPublishPrimary(run, guard) && StoreAndPublishDefaultData(run, guard);
    if (run.simProtocolPrewrite_ && !run.simPrimaryAccepted_) {
        // The account was replaced or became inactive during the round. The parameters stored before CHECK no longer
        // describe a valid Primary, so the old ones are restored.
        simPrimaryProjectionReceipt_.reset();
        if (RestoreTrackedPrimary(run.simStep_, run.simFacts_, *run.simProtocolPrewrite_, guard)) {
            AcceptRestoredPrimaryProjection(*run.simProtocolPrewrite_);
        }
        FinishProtocolPhase(run.simDeviceStep_, domain, guard);
        FailProtocolPreparation(request, domain, run.simPhase_, run.simCommand_.simCompletion_, guard);
        return;
    }
    SettlePrimaryParameters(run, success, guard);
}

/** @brief Writes one parameter of the sequence and reports whether the sequence may continue. */
bool SimAssignmentService::WriteRunParameter(SimTrackedParameterKey key, PrimaryParameterRun &run,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const bool returned = WriteTrackedParameter(key, run.simStep_, &run.simFacts_, run.simCommand_.simUserSet_, guard);
    const auto &registered = simPrimaryProjectionReceipt_->simWrites_[static_cast<size_t>(key)];
    run.simStoreCallUnfinished_ = registered && !returned;
    // As in Legacy, a returned call counts whatever its result code is. After a three-phase switch, a write with an
    // unknown effect also ends the sequence.
    return returned && (!run.simProtocolPrewrite_ || IsTrackedParameterEffectSettled(registered->simOutcome_));
}

/** @brief Stores the preference, slot and ICCID as far as this route still has to, then publishes the Primary slot. */
bool SimAssignmentService::StoreAndPublishPrimary(PrimaryParameterRun &run,
    std::unique_lock<std::recursive_mutex> &guard)
{
    if (run.StoresPreference() && !WriteRunParameter(SimTrackedParameterKey::Preference, run, guard)) {
        return false;
    }
    if (!run.simProtocolPrewrite_ && (!WriteRunParameter(SimTrackedParameterKey::PrimarySlot, run, guard) ||
        !WriteRunParameter(SimTrackedParameterKey::PrimaryIccid, run, guard))) {
        return false;
    }
    const auto slot = run.simTarget_.simSlot_;
    const auto subscription = run.simFacts_.simBinding_.simSubscription_;
    bool announce = false;
    run.simPrimaryAccepted_ = simPrimaryTopologyPort_.WithCurrentPrimaryTarget(run.simFacts_, [&] {
        simAssignmentAggregate_.AcceptPrimaryParameterProjection(slot);
        announce = simAssignmentAggregate_.ClaimPrimaryAnnouncement(slot, subscription);
        simAssignmentAggregate_.AcceptTransitionPhase(*run.simTarget_.simRadioDomain_,
            run.simStep_.simRequest_.simValue_, run.simPhase_, SimTransitionPhase::ParametersWritten);
        run.simPhase_ = SimTransitionPhase::ParametersWritten;
        simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::MainNotification;
    });
    if (!run.simPrimaryAccepted_) {
        return false;
    }
    guard.unlock();
    if (announce) {
        simOutputPort_.PublishMainCardChanged(slot, subscription);
    }
    guard.lock();
    return true;
}

/** @brief Makes the new Primary slot the default Data slot too, as every Legacy Primary switch does. */
bool SimAssignmentService::StoreAndPublishDefaultData(PrimaryParameterRun &run,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto slot = run.simTarget_.simSlot_;
    const auto subscription = run.simFacts_.simBinding_.simSubscription_;
    if (!WriteRunParameter(SimTrackedParameterKey::DefaultData, run, guard)) {
        return false;
    }
    const bool accepted = simPrimaryTopologyPort_.WithCurrentPrimaryTarget(run.simFacts_, [&] {
        simAssignmentAggregate_.AcceptDataParameterProjection(slot, subscription);
        simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::DataNotification;
    });
    if (!accepted) {
        return false;
    }
    guard.unlock();
    simOutputPort_.PublishDefaultDataChanged(slot, subscription);
    // The Manager path retains the Legacy behavior event for all Data changes made by Primary.
    if (run.simProtocolPrewrite_ || run.simCommand_.simPreferenceWrite_ == SimPrimaryPreferenceWrite::CALLER_OWNED) {
        simOutputPort_.ReportDefaultDataSelection(slot);
    }
    guard.lock();
    return true;
}

/** @brief Closes the device phase, answers the caller, and releases the request unless a write is still unknown. */
void SimAssignmentService::SettlePrimaryParameters(const PrimaryParameterRun &run, bool success,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto request = run.simStep_.simRequest_;
    const auto &domain = *run.simTarget_.simRadioDomain_;
    const auto &completion = run.simCommand_.simCompletion_;
    auto &receipt = *simPrimaryProjectionReceipt_;
    receipt.simBusinessSucceeded_ = success;
    const auto unsettled = FirstUnresolved(receipt);
    simAssignmentAggregate_.AcceptTransitionPhase(domain, request.simValue_, run.simPhase_, unsettled ?
        SimTransitionPhase::Reconciling : (success ? SimTransitionPhase::Completed : SimTransitionPhase::Failed));
    const auto terminal = unsettled ? SimTerminalState::NeedsReconciliation :
        (success ? SimTerminalState::Succeeded : SimTerminalState::Failed);
    simRuntimeOperationStore_.MarkTerminal(request, terminal);

    // The lock is released below. The Completion stage keeps reconciliation from settling the receipt meanwhile.
    receipt.simOutstanding_ = SimPrimaryProjectionStage::Completion;
    if (run.simProtocolPrewrite_) {
        FinishProtocolPhase(run.simDeviceStep_, domain, guard);
    } else if (run.simDeviceSwitched_) {
        guard.unlock();
        simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, run.simCommand_.simUserSet_);
        guard.lock();
    }
    // Without a device step, a caller whose Store call never returned keeps waiting, as it would in Legacy. A role
    // waiter of the module is always answered.
    const auto *sync = std::get_if<SimSynchronousCompletionRoute>(&completion.simRoute_);
    const bool isModuleRoleWaiter = sync &&
        sync->simWaiter_.simOrigin_ == SimSynchronousWaitRef::Origin::ModuleRole;
    if (run.simDeviceSwitched_ || !run.simStoreCallUnfinished_ || isModuleRoleWaiter) {
        if (run.simProtocolPrewrite_ && success && run.simDeviceStep_.simAttempt_ != 0 &&
            completion.simAccountNotificationOnWholeSuccess_) {
            guard.unlock();
            simCompletionPort_.NotifyRetriedPrimarySuccess();
            guard.lock();
        }
        const int32_t failure = run.simDeviceSwitched_ ? LEGACY_PRIMARY_DEVICE_FAILURE : -1;
        CompleteOnce(request, completion, success ? 0 : failure, terminal, &guard);
    }
    if (unsettled) {
        receipt.simOutstanding_ = *unsettled;
        return;
    }
    simPrimaryProjectionReceipt_.reset();
    ReleasePrimaryRequest(request);
}

/** @brief Cancels the deadline, publishes FINISHED, and ends original sense-switch ownership once. */
void SimAssignmentService::FinishProtocolPhase(const SimStepRef &step, const SimRadioDomainId &domain,
    std::unique_lock<std::recursive_mutex> &guard)
{
    if (auto *pending = FindPendingSwitch(step.simRequest_);
        pending && pending->simStep_.simAttempt_ == step.simAttempt_) {
        if (pending->simProtocolPhaseEndStarted_) {
            return;
        }
        pending->simProtocolPhaseEndStarted_ = true;
    }
    CancelProtocolDeadline(step, guard);
    guard.unlock();
    simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, false);
    simRadioPort_.EndLegacySenseSwitch(step, domain);
    // A finished three-phase round only starts this card status read. The status never completes the Primary request.
    if (simProtocolRefresh_) {
        simProtocolRefresh_(step);
    }
    guard.lock();
}

/** @brief Finds the write that reconciliation may settle now: registered, still unknown, and not in use elsewhere. */
SimTrackedParameterEvidence *SimAssignmentService::FindUnsettledWrite(const SimTrackedParameterOperation &operation)
{
    const auto index = static_cast<size_t>(operation.simKey_);
    if (!simPrimaryProjectionReceipt_ || simPrimaryProjectionReceipt_->simStoreCallInFlight_ ||
        simPrimaryProjectionReceipt_->simOutstanding_ == SimPrimaryProjectionStage::Completion ||
        index >= simPrimaryProjectionReceipt_->simWrites_.size()) {
        return nullptr;
    }
    auto &write = simPrimaryProjectionReceipt_->simWrites_[index];
    return write && write->simOperation_ == operation && !IsTrackedParameterEffectSettled(write->simOutcome_) ?
        &*write : nullptr;
}

bool SimAssignmentService::ReconcileTrackedParameter(const SimTrackedParameterOperation &operation)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (simPreferenceWrite_ && simPreferenceWrite_->simEvidence_.simOperation_ == operation) {
        return ReconcilePreferenceWrite(operation, guard);
    }
    const auto request = simRuntimeOperationStore_.Read(operation.simOriginal_.simRequest_);
    if (!FindUnsettledWrite(operation) || !request ||
        request->simTerminal_ != SimTerminalState::NeedsReconciliation) {
        return false;
    }
    guard.unlock();
    const auto evidence = simStorePort_.ReadTrackedParameterEvidence(operation);
    guard.lock();
    // Another reconciliation may have settled the write while the lock was released.
    auto *write = FindUnsettledWrite(operation);
    if (!write || !evidence || !(evidence->simOperation_ == operation) ||
        !IsTrackedParameterEffectSettled(evidence->simOutcome_)) {
        return false;
    }
    if (write->simOutcome_.simEffect_ != SimEffectKnowledge::Unknown &&
        write->simOutcome_.simEffect_ != evidence->simOutcome_.simEffect_) {
        return false;
    }
    write->simOutcome_ = evidence->simOutcome_;
    SettleReconciledParameters(request->simContext_.simStep_, guard);
    return true;
}

/**
 * @brief Continues the receipt after one of its writes became known, and releases the request when nothing is left.
 * @param[in] step Step of the original request, from which a restoration registers its next writes.
 * @param[in,out] guard Released during the writes of a restoration.
 */
void SimAssignmentService::SettleReconciledParameters(SimStepRef step, std::unique_lock<std::recursive_mutex> &guard)
{
    auto &receipt = *simPrimaryProjectionReceipt_;
    const auto restore = [&] {
        if (!ContinuePrimaryRestore(step, guard)) {
            return false;
        }
        AcceptRestoredPrimaryProjection(*receipt.simRestore_);
        return true;
    };
    const bool restoring = receipt.simRestore_ && !receipt.simRestoreAfterPrewrite_;
    if (restoring && !restore()) {
        return;
    }
    if (const auto unsettled = FirstUnresolved(receipt)) {
        receipt.simOutstanding_ = *unsettled;
        return;
    }
    if (receipt.simRestoreAfterPrewrite_ && AnyPrimaryParameterApplied(receipt)) {
        // The failed prewrite is fully known now, and it changed something. The postponed restoration can start.
        receipt.simWrites_ = {};
        receipt.simRestoreAfterPrewrite_ = false;
        receipt.simOutstanding_ = SimPrimaryProjectionStage::PrimaryParameters;
        if (!restore()) {
            return;
        }
    }
    const auto request = receipt.simRequest_;
    if (receipt.simWriteSet_ == kPrimaryRoleWriteSet) {
        const auto *target = simSlotCatalog_.Find(receipt.simBinding_->simSlot_);
        simAssignmentAggregate_.AcceptTransitionPhase(*target->simRadioDomain_, request.simValue_,
            SimTransitionPhase::Reconciling,
            receipt.simBusinessSucceeded_ ? SimTransitionPhase::Completed : SimTransitionPhase::Failed);
    }
    ReleaseProjectionWriteSet(request, receipt.simWriteSet_);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
    simPrimaryProjectionReceipt_.reset();
}

SimAssignmentView SimAssignmentService::ReadLegacyAssignment() const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    SimAssignmentView view {};
    const auto &slots = simSlotCatalog_.Slots();
    for (const auto &slot : slots) {
        if (slot.simRadioDomain_ && simAssignmentAggregate_.IsSwitchInProgress(*slot.simRadioDomain_)) {
            view.simPrimarySwitchInProgress_ = true;
        }
    }
    view.simLastPrimary_ = simAssignmentAggregate_.ReadLastPrimary();
    view.simLastData_ = simAssignmentAggregate_.ReadLastData();
    if (const auto data = simAssignmentAggregate_.ReadRoleSelection(SimDefaultRole::Data)) {
        view.simDefaultData_ = data->simEffective_;
    }
    const auto voice = simAssignmentAggregate_.ReadRoleSelection(SimDefaultRole::Voice);
    const auto sms = simAssignmentAggregate_.ReadRoleSelection(SimDefaultRole::Sms);
    if (voice) {
        view.simVoicePreference_ = voice->simPreference_;
    }
    if (sms) {
        view.simSmsPreference_ = sms->simPreference_;
    }
    if (simSupportsRoleProvider_) {
        const auto [voiceBinding, smsBinding] =
            FindEffectiveCallMessageBindings(view.simVoicePreference_, view.simSmsPreference_);
        if (voiceBinding) {
            view.simDefaultVoice_ = voiceBinding->simSubscription_;
        }
        if (smsBinding) {
            view.simDefaultSms_ = smsBinding->simSubscription_;
        }
    } else {
        view.simDefaultVoice_ = view.simVoicePreference_;
        view.simDefaultSms_ = view.simSmsPreference_;
    }
    view.simAssignmentRevision_ = simAssignmentAggregate_.Revision();
    return view;
}

std::array<std::optional<SimBindingRef>, 2> SimAssignmentService::FindEffectiveCallMessageBindings(
    std::optional<SimSubscriptionId> voice, std::optional<SimSubscriptionId> sms) const
{
    std::optional<SimBindingRef> firstActive;
    std::optional<SimBindingRef> voiceBinding;
    std::optional<SimBindingRef> smsBinding;
    for (const auto &slot : simSlotCatalog_.Slots()) {
        const auto target = simPrimaryTopologyPort_.ReadPrimaryTarget(slot.simSlot_);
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
    const auto data = simPrimaryTopologyPort_.ReadPrimaryTarget(slot);
    simAssignmentAggregate_.AcceptDataParameterProjection(slot,
        data ? std::make_optional(data->simBinding_.simSubscription_) : std::nullopt);
    simAssignmentAggregate_.AcceptRoleSelection({SimDefaultRole::Voice, voice, voice},
        simAssignmentAggregate_.Revision());
    simAssignmentAggregate_.AcceptRoleSelection({SimDefaultRole::Sms, sms, sms}, simAssignmentAggregate_.Revision());
    simHasManagerRoleProjection_ = true;
}

SimSlotId SimAssignmentService::ReadManagerRoleSlot(SimDefaultRole role) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (role == SimDefaultRole::Data) {
        return simAssignmentAggregate_.ReadLastData().value_or(SimSlotId {0});
    }
    const auto voice = simAssignmentAggregate_.ReadRoleSelection(SimDefaultRole::Voice);
    const auto sms = simAssignmentAggregate_.ReadRoleSelection(SimDefaultRole::Sms);
    const auto [voiceBinding, smsBinding] =
        FindEffectiveCallMessageBindings(voice ? voice->simPreference_ : std::nullopt,
            sms ? sms->simPreference_ : std::nullopt);
    const auto &selected = role == SimDefaultRole::Voice ? voiceBinding : smsBinding;
    return selected ? selected->simSlot_ : SimSlotId {-1};
}

/** @brief Checks that a Data request names the account in its slot. Only the Manager may select an empty slot. */
bool SimAssignmentService::IsValidDataRoleTarget(const SimSetRoleCommand &command,
    const std::optional<SimBindingRef> &binding, const std::optional<SimPrimaryTargetFacts> &facts,
    SimRoleIngress ingress) const
{
    if (binding) {
        return facts && facts->simBinding_ == *binding && command.simSubscription_ == binding->simSubscription_;
    }
    return ingress == SimRoleIngress::CORE_MANAGER && !command.simSubscription_ &&
        simSlotCatalog_.Find(command.simLegacySlot_);
}

void SimAssignmentService::SetDataRole(const SimSetRoleCommand &command, const std::optional<SimBindingRef> &binding,
    const SimCompletionPlan &completion, SimRoleIngress ingress)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto slot = command.simLegacySlot_;
    const auto request = simRuntimeOperationStore_.Begin(binding ?
            SimResolvedTarget {SimSubscriptionTarget {binding->simSubscription_}} :
            SimResolvedTarget {SimSlotTarget {slot}},
        completion, std::nullopt);
    const auto facts = binding ? simPrimaryTopologyPort_.ReadPrimaryTarget(slot) : std::nullopt;
    if (simIsStopping_ || !simStorePort_.SupportsTrackedParameterEvidence() ||
        !IsValidDataRoleTarget(command, binding, facts, ingress) ||
        !simAssignmentAggregate_.AdmitRoleWriteSet(request.simValue_, kDefaultDataWriteSet)) {
        CompleteOnce(request, completion, -1, SimTerminalState::Failed, &guard);
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
        return;
    }

    simPrimaryProjectionReceipt_.emplace(SimPrimaryProjectionReceipt {request,
        SimPrimaryProjectionStage::DataParameters, binding, {}, false, kDefaultDataWriteSet});
    auto &receipt = *simPrimaryProjectionReceipt_;
    SimStepRef step {request, 0, 0};
    const bool returned = WriteTrackedParameter(SimTrackedParameterKey::DefaultData, step, facts ? &*facts : nullptr,
        false, guard, nullptr, false, ingress, binding ? std::nullopt : std::make_optional(slot));
    const auto unsettled = FirstUnresolved(receipt);
    const auto accept = [&] {
        simAssignmentAggregate_.AcceptDataParameterProjection(slot, command.simSubscription_);
        receipt.simOutstanding_ = SimPrimaryProjectionStage::DataNotification;
    };
    // A completed Legacy parameter error still updates the visible slot; pending effects stay with their request.
    const bool acceptsInactiveAccount = facts && ingress == SimRoleIngress::CORE_MANAGER;
    const bool success = returned && (acceptsInactiveAccount ?
        simPrimaryTopologyPort_.WithCurrentDefaultDataTarget(*facts, accept) : RunWhileTargetCurrent(facts, accept));
    if (success) {
        guard.unlock();
        // Approved difference from Legacy: the subscription event is published only for an identity that was qualified
        // when the request started.
        if (binding) {
            simOutputPort_.PublishDefaultDataChanged(slot, binding->simSubscription_);
        }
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
    simAssignmentAggregate_.ReleaseRoleWriteSet(request.simValue_, kDefaultDataWriteSet);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
    simPrimaryProjectionReceipt_.reset();
}

bool SimAssignmentService::RunWhileTargetCurrent(const std::optional<SimPrimaryTargetFacts> &facts,
    const std::function<void()> &action) const
{
    if (facts) {
        return simPrimaryTopologyPort_.WithCurrentPrimaryTarget(*facts, action);
    }
    action();
    return true;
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
    if (command.simRole_ == SimDefaultRole::Data) {
        SetDataRole(command, binding, completion, ingress);
        return;
    }
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto facts = binding ? simPrimaryTopologyPort_.ReadPrimaryTarget(binding->simSlot_) : std::nullopt;
    const auto request = simRuntimeOperationStore_.Begin(command.simSubscription_ ?
            SimResolvedTarget {SimSubscriptionTarget {*command.simSubscription_}} :
            SimResolvedTarget {SimSlotTarget {command.simLegacySlot_}},
        completion, std::nullopt);
    if (simIsStopping_ || !simSupportsRoleProvider_ || !IsValidProviderRoleTarget(command, binding, facts) ||
        simAccountRoleProtocol_.HasPendingStorageRoles() || !AdmitRoleProviderWrite(request, command, facts)) {
        CompleteOnce(request, completion, static_cast<int32_t>(SimLegacyRoleResult::Failed),
            SimTerminalState::Failed, &guard);
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
        return;
    }

    auto &receipt = simRoleProviderReceipts_[static_cast<size_t>(command.simRole_)];
    const auto original = receipt->simEvidence_.simOperation_;
    guard.unlock();
    const auto outcome = simStorePort_.WriteDefaultRole(original);
    guard.lock();
    receipt->simEvidence_.simOutcome_ = outcome;
    const auto result = AcceptRoleProviderOutcome(command, facts, outcome, ingress, guard);
    if (!outcome.Settled()) {
        // The receipt keeps the role reserved until ReconcileRoleProvider learns what the Provider stored.
        CompleteOnce(request, completion, static_cast<int32_t>(result), SimTerminalState::NeedsReconciliation, &guard);
        receipt->simReconcilable_ = true;
        return;
    }
    CompleteOnce(request, completion, static_cast<int32_t>(result),
        result == SimLegacyRoleResult::Success ? SimTerminalState::Succeeded : SimTerminalState::Failed, &guard);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
    simAssignmentAggregate_.ReleaseRoleWriteSet(request.simValue_, receipt->simWriteSet_);
    receipt.reset();
}

/** @brief Checks that a Voice or SMS request names the account in its slot, or clears the role with neither. */
bool SimAssignmentService::IsValidProviderRoleTarget(const SimSetRoleCommand &command,
    const std::optional<SimBindingRef> &binding, const std::optional<SimPrimaryTargetFacts> &facts)
{
    if (!binding) {
        return !command.simSubscription_ && command.simLegacySlot_.simLegacySlotId_ == -1;
    }
    return facts && facts->simBinding_ == *binding && binding->simSubscription_.simLegacySimId_ > 0 &&
        command.simSubscription_ == binding->simSubscription_ && command.simLegacySlot_ == binding->simSlot_;
}

/** @brief Reserves the role, registers the Provider step and creates its receipt while the account is current. */
bool SimAssignmentService::AdmitRoleProviderWrite(SimRequestId request, const SimSetRoleCommand &command,
    const std::optional<SimPrimaryTargetFacts> &facts)
{
    const auto role = command.simRole_;
    const uint32_t ownMember = role == SimDefaultRole::Voice ? kVoiceParameters : kSmsParameters;
    // A Provider that stores both roles in one transaction cannot run a Voice and an SMS write at the same time.
    const uint32_t members = simHasIndependentRoleTransactions_ ? ownMember : kVoiceParameters | kSmsParameters;
    bool admitted = false;
    (void)RunWhileTargetCurrent(facts, [&] {
        if (!simAssignmentAggregate_.AdmitRoleWriteSet(request.simValue_, members)) {
            return;
        }
        const SimStepRef writeStep {request, 1, 0};
        if (!simRuntimeOperationStore_.AdvanceStep({request, 0, 0}, writeStep.simStep_, 0, std::nullopt)) {
            simAssignmentAggregate_.ReleaseRoleWriteSet(request.simValue_, members);
            return;
        }
        simRoleProviderReceipts_[static_cast<size_t>(role)].emplace(
            RoleProviderReceipt {{{writeStep, role, command.simSubscription_}, {}}, members});
        admitted = true;
    });
    return admitted;
}

/**
 * @brief Accepts a Provider outcome as the new role and publishes it when subscribers do not know it yet.
 * @param[in] command Role and optional subscription selected by the caller.
 * @param[in] facts Account facts captured when the request started, absent when the role is cleared.
 * @param[in] outcome What the Provider reported for the original operation.
 * @param[in] ingress Manager requests compare with the last announcement; other requests compare with the stored
 *                    preference, which may have been loaded at startup without an announcement.
 * @param[in,out] guard Released while the change is published.
 * @return Legacy result for the caller.
 */
SimLegacyRoleResult SimAssignmentService::AcceptRoleProviderOutcome(const SimSetRoleCommand &command,
    const std::optional<SimPrimaryTargetFacts> &facts, const SimRoleProviderOutcome &outcome, SimRoleIngress ingress,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto role = command.simRole_;
    if (outcome.simCallFinished_ && (outcome.simEffect_ == SimRoleProviderEffect::Applied ||
        outcome.simEffect_ == SimRoleProviderEffect::Partial)) {
        simAccountRoleProtocol_.ProtectProviderRole(role, outcome.simPosition_);
    }
    if (!outcome.simCallFinished_ || outcome.simResult_ == -1 ||
        outcome.simEffect_ != SimRoleProviderEffect::Applied) {
        return SimLegacyRoleResult::StoreFailed;
    }
    auto &announced = simAnnouncedRoleSubscriptions_[static_cast<size_t>(role)];
    const auto previous = simAssignmentAggregate_.ReadRoleSelection(role);
    const auto known = ingress == SimRoleIngress::CORE_MANAGER ? announced :
        (previous ? previous->simPreference_ : std::nullopt);
    const bool accepted = RunWhileTargetCurrent(facts, [&] {
        simAssignmentAggregate_.AcceptRoleSelection({role, command.simSubscription_, command.simSubscription_},
            simAssignmentAggregate_.Revision());
        simAccountRoleProtocol_.NoteLocalRoleMutation(role, command.simSubscription_, outcome.simPosition_);
    });
    if (!accepted) {
        return SimLegacyRoleResult::Failed;
    }
    if (known == command.simSubscription_) {
        return SimLegacyRoleResult::Success;
    }
    announced = command.simSubscription_; // Legacy keeps the attempted identity even if the publication fails.
    guard.unlock();
    const bool published = simOutputPort_.PublishDefaultRoleChanged(role, command.simSubscription_);
    guard.lock();
    return published ? SimLegacyRoleResult::Success : SimLegacyRoleResult::PublicationFailed;
}

std::optional<SimRoleProviderEvidence> SimAssignmentService::ReadRoleProviderReceipt(SimDefaultRole role) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (role == SimDefaultRole::Data) {
        return std::nullopt;
    }
    const auto &receipt = simRoleProviderReceipts_[static_cast<size_t>(role)];
    return receipt ? std::make_optional(receipt->simEvidence_) : std::nullopt;
}

bool SimAssignmentService::ReconcileRoleProvider(const SimRoleProviderOperation &operation)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if (operation.simRole_ == SimDefaultRole::Data) {
        return false;
    }
    auto &receipt = simRoleProviderReceipts_[static_cast<size_t>(operation.simRole_)];
    const auto matches = [&] {
        return receipt && receipt->simReconcilable_ && receipt->simEvidence_.simOperation_ == operation;
    };
    if (!matches()) {
        return false;
    }
    guard.unlock();
    const auto evidence = simStorePort_.ReadRoleProviderEvidence(operation);
    guard.lock();
    if (!matches() || !evidence || !(evidence->simOperation_ == operation) ||
        !evidence->simOutcome_.Settled()) {
        return false;
    }
    const auto previousEffect = receipt->simEvidence_.simOutcome_.simEffect_;
    if (previousEffect != SimRoleProviderEffect::Unknown && previousEffect != evidence->simOutcome_.simEffect_) {
        return false;
    }
    if (evidence->simOutcome_.simEffect_ == SimRoleProviderEffect::Applied ||
        evidence->simOutcome_.simEffect_ == SimRoleProviderEffect::Partial) {
        simAccountRoleProtocol_.ProtectProviderRole(operation.simRole_, evidence->simOutcome_.simPosition_);
    }
    simAssignmentAggregate_.ReleaseRoleWriteSet(operation.simOriginal_.simRequest_.simValue_, receipt->simWriteSet_);
    simRuntimeOperationStore_.RetireAfterEvidenceRetention(operation.simOriginal_.simRequest_);
    receipt.reset();
    return true;
}

void SimAssignmentService::AcceptRadioStep(const SimRadioSwitchResult &result)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    auto *pending = FindPendingSwitch(result.simStep_);
    const auto operation = simRuntimeOperationStore_.Read(result.simStep_.simRequest_);
    if (!pending || !operation || !operation->simContext_.simDeviceStepRegistered_ ||
        result.simProtocolSession_ != pending->simProtocolSession_ ||
        !simAssignmentAggregate_.OwnsRoleWriteSet(result.simStep_.simRequest_.simValue_, kPrimaryRoleWriteSet)) {
        return;
    }
    if (CallerTimedOut(*operation) &&
        (!pending->simProtocolUpdatePermitted_ || operation->simTerminal_ != SimTerminalState::Open)) {
        // The verified device result was already queued for delivery when the timeout ended the caller's wait. It is
        // no longer an answer for the caller, but it still settles the device effect.
        AcceptLateRadioEvidenceLocked(result, guard);
        return;
    }
    if (operation->simTerminal_ != SimTerminalState::Open || !MatchesPendingPrimaryRadioResult(*pending, result)) {
        return;
    }
    if (pending->UsesThreePhaseProtocol() && ConsumeProtocolPhaseResult(*pending, result, guard)) {
        return;
    }
    CompleteAcceptedPrimaryRadioResult(*pending, result, guard);
}

/** @brief Matches a result to the original dedicated or protocol request shape. */
bool SimAssignmentService::MatchesPendingPrimaryRadioResult(const PendingPrimarySwitch &pending,
    const SimRadioSwitchResult &result) const
{
    if (!pending.UsesThreePhaseProtocol()) {
        return result.simMemberSlot_ == pending.simMembers_.front().simRoute_ &&
            result.simExpectedBinding_ == pending.simFacts_.simBinding_;
    }
    if (result.simPhase_ != pending.simPhase_ || (pending.simPhase_ == PROTOCOL_PHASE_UPDATE && !result.simNotify_) ||
        (result.simExpectedBinding_ && !(result.simExpectedBinding_ == pending.simFacts_.simBinding_)) ||
        std::none_of(pending.simMembers_.begin(), pending.simMembers_.end(),
            [&](const auto &member) { return member.simRoute_ == result.simMemberSlot_; })) {
        return false;
    }
    return std::find(pending.simCompletedMembers_.begin(), pending.simCompletedMembers_.end(), result.simMemberSlot_) ==
        pending.simCompletedMembers_.end();
}

/**
 * @brief Collects the results of one protocol phase and starts the next phase when every modem has answered.
 * @return False only when COMPLETE has been answered by all modems and the request can be completed.
 */
bool SimAssignmentService::ConsumeProtocolPhaseResult(PendingPrimarySwitch &pending, const SimRadioSwitchResult &result,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto request = result.simStep_.simRequest_;
    const auto domain = pending.Domain();
    if (pending.EndedBy(result)) {
        pending.simProtocolDeviceEnded_ = true;
    }
    // One unknown member makes the whole round unknown. Further phases would act on an unproven modem state.
    if (result.simEffect_ == SimEffectKnowledge::Unknown) {
        if (simRuntimeOperationStore_.AcceptResult(result.simStep_, result.simEffect_) !=
            SimRuntimeOperationStore::ResultAdmission::Accepted) {
            return true;
        }
        simRuntimeOperationStore_.EndWait(request, SimWaitState::Delivered);
        RetainForReconciliation(request, domain, SimTransitionPhase::DevicePending,
            SimTransitionPhase::NeedsReconciliation);
        FinishProtocolPhase(result.simStep_, domain, guard);
        CompleteOnce(request, pending.simCommand_.simCompletion_, LEGACY_PRIMARY_DEVICE_FAILURE,
            SimTerminalState::NeedsReconciliation, &guard);
        return true;
    }

    pending.simRoundFailed_ |= result.simEffect_ != SimEffectKnowledge::ConfirmedApplied ||
        result.simLegacyResult_ != 0;
    pending.simCompletedMembers_.push_back(result.simMemberSlot_);
    if (pending.simCompletedMembers_.size() != pending.simMembers_.size()) {
        return true;
    }
    pending.simCompletedMembers_.clear();
    if (pending.simPhase_ == PROTOCOL_PHASE_COMPLETE) {
        return false;
    }
    if (IsStoppingPrimaryRequests() && pending.simPhase_ == PROTOCOL_PHASE_CHECK) {
        RetainForReconciliation(request, domain, SimTransitionPhase::DevicePending,
            SimTransitionPhase::NeedsReconciliation);
        return true;
    }

    // CHECK leads to UPDATE. A failed CHECK skips UPDATE, because COMPLETE must still tell every modem that it failed.
    const SimStepRef nextStep {request, pending.simStep_.simStep_ + 1, pending.simStep_.simAttempt_};
    if (!simRuntimeOperationStore_.AdvanceStep(pending.simStep_, nextStep.simStep_, nextStep.simAttempt_,
            std::nullopt)) {
        return true;
    }
    pending.simStep_ = nextStep;
    if (!simRuntimeOperationStore_.RecordRadioStep(nextStep)) {
        return true;
    }
    pending.simPhase_ = pending.simPhase_ == PROTOCOL_PHASE_CHECK && !pending.simRoundFailed_ ?
        PROTOCOL_PHASE_UPDATE : PROTOCOL_PHASE_COMPLETE;
    (void)SubmitProtocolRound(pending, guard);
    return true;
}

/** @brief Ends the device part of the request and chooses how its parameters, roles and caller are settled. */
void SimAssignmentService::CompleteAcceptedPrimaryRadioResult(PendingPrimarySwitch &pending,
    const SimRadioSwitchResult &result, std::unique_lock<std::recursive_mutex> &guard)
{
    if (simRuntimeOperationStore_.AcceptResult(result.simStep_, result.simEffect_) !=
        SimRuntimeOperationStore::ResultAdmission::Accepted) {
        return;
    }
    const auto operation = simRuntimeOperationStore_.Read(result.simStep_.simRequest_);
    if (operation && !CallerTimedOut(*operation)) {
        simRuntimeOperationStore_.EndWait(result.simStep_.simRequest_, SimWaitState::Delivered);
    }
    const bool usesThreePhaseProtocol = pending.UsesThreePhaseProtocol();
    const auto endedCheck = usesThreePhaseProtocol && pending.simProtocolDeviceEnded_ ?
        pending.simOriginalProtocolCheck_ : std::nullopt;
    if (usesThreePhaseProtocol) {
        CancelProtocolDeadline(result.simStep_, guard);
        if (pending.simRoundFailed_) {
            CompleteFailedProtocolRadioResult(pending, result, endedCheck, guard);
            return;
        }
    } else {
        const auto domain = pending.Domain();
        guard.unlock();
        simRadioPort_.EndLegacySenseSwitch(result.simStep_, domain);
        guard.lock();
    }

    const bool deviceSucceeded = result.simEffect_ == SimEffectKnowledge::ConfirmedApplied &&
        result.simLegacyResult_ == 0;
    const bool tracksParameters = simStorePort_.SupportsTrackedParameterEvidence();
    if (deviceSucceeded && usesThreePhaseProtocol && tracksParameters) {
        // The parameters were stored before CHECK. This path checks the account itself and restores them if needed.
        CompleteTrackedPrimaryRadioSuccess(pending, result, endedCheck, guard);
        return;
    }
    const auto currentFacts = simPrimaryTopologyPort_.ReadPrimaryTarget(pending.simTarget_.simSlot_);
    const bool bindingCurrent = currentFacts && currentFacts->simActive_ &&
        currentFacts->SameAccount(pending.simFacts_);
    if (!deviceSucceeded || !bindingCurrent) {
        CompleteUnsuccessfulPrimaryRadioResult(pending, result, bindingCurrent, endedCheck, guard);
    } else if (tracksParameters) {
        CompleteTrackedPrimaryRadioSuccess(pending, result, endedCheck, guard);
    } else {
        CompleteLegacyPrimaryRadioSuccess(pending, result, endedCheck, guard);
    }
}

/** @brief Lets Radio forget a round whose end it reported. Without that report its record must stay. */
void SimAssignmentService::AcknowledgeEndedProtocolRound(const std::optional<SimStepRef> &endedCheck,
    uint32_t protocolSession)
{
    if (endedCheck) {
        simRadioPort_.AcknowledgeCompletedProtocolRound(*endedCheck, protocolSession);
    }
}

/** @brief Restores the parameters of a failed round, answers the original caller, and plans the next attempt. */
void SimAssignmentService::CompleteFailedProtocolRadioResult(PendingPrimarySwitch &pending,
    const SimRadioSwitchResult &result, const std::optional<SimStepRef> &endedCheck,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto request = result.simStep_.simRequest_;
    const auto domain = pending.Domain();
    if (!RestoreTrackedPrimary(pending.simStep_, pending.simFacts_, pending.simOldParameters_, guard)) {
        RetainForReconciliation(request, domain, SimTransitionPhase::DevicePending, SimTransitionPhase::Reconciling);
        if (simPrimaryProjectionReceipt_) {
            // As in FailProtocolPreparation, the stage blocks reconciliation while completion releases the lock.
            const auto outstanding = simPrimaryProjectionReceipt_->simOutstanding_;
            simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::Completion;
            AcknowledgeEndedProtocolRound(endedCheck, result.simProtocolSession_);
            FinishProtocolPhase(result.simStep_, domain, guard);
            CompleteOnce(request, pending.simCommand_.simCompletion_, LEGACY_PRIMARY_DEVICE_FAILURE,
                SimTerminalState::NeedsReconciliation, &guard);
            simPrimaryProjectionReceipt_->simOutstanding_ = outstanding;
            simPendingPrimarySwitches_.erase(request.simValue_);
        }
        return;
    }
    AcceptRestoredPrimaryProjection(pending.simOldParameters_);
    AcknowledgeEndedProtocolRound(endedCheck, result.simProtocolSession_);
    FinishProtocolPhase(result.simStep_, domain, guard);
    if (const auto operation = simRuntimeOperationStore_.Read(request); operation && CallerTimedOut(*operation)) {
        EndFailedPrimaryRequest(request, domain, SimTransitionPhase::DevicePending);
        return;
    }
    if (pending.simAttemptCount_ == 0) {
        // As in Legacy, the caller is answered after the first failed round. Later attempts run without a caller.
        CompleteOnce(request, pending.simCommand_.simCompletion_, LEGACY_PRIMARY_DEVICE_FAILURE,
            SimTerminalState::Open, &guard);
        simRuntimeOperationStore_.EndWait(request, SimWaitState::Delivered);
    }
    ScheduleFailedProtocolRadioRetry(pending, request, guard);
}

/** @brief Schedules a bounded retry or retires the failed request. */
void SimAssignmentService::ScheduleFailedProtocolRadioRetry(PendingPrimarySwitch &pending, SimRequestId request,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto domain = pending.Domain();
    // The old attempt has settled its rollback. Manual demand may suppress a retry but never an in-flight round.
    if (pending.simAttemptCount_ >= LEGACY_PRIMARY_PROTOCOL_MAX_RETRIES ||
        pending.simCommand_.ManualPrimaryHasPriority()) {
        EndFailedPrimaryRequest(request, domain, SimTransitionPhase::DevicePending);
        return;
    }
    ++pending.simAttemptCount_;
    simAssignmentAggregate_.AcceptTransitionPhase(domain, request.simValue_, SimTransitionPhase::DevicePending,
        SimTransitionPhase::Reconciling);
    if (!ScheduleProtocolRetry(request, pending.simAttemptCount_, guard)) {
        EndFailedPrimaryRequest(request, domain, SimTransitionPhase::Reconciling);
    }
}

/** @brief Runs tracked post-device projections and retires the pending Radio round. */
void SimAssignmentService::CompleteTrackedPrimaryRadioSuccess(PendingPrimarySwitch &pending,
    const SimRadioSwitchResult &result, const std::optional<SimStepRef> &endedCheck,
    std::unique_lock<std::recursive_mutex> &guard)
{
    AcknowledgeEndedProtocolRound(endedCheck, result.simProtocolSession_);
    RunTrackedPrimaryParameters({result.simStep_, SimTransitionPhase::DevicePending, pending.simCommand_,
        pending.simTarget_, pending.simFacts_,
        pending.UsesThreePhaseProtocol() ? &pending.simOldParameters_ : nullptr}, guard);
    simPendingPrimarySwitches_.erase(result.simStep_.simRequest_.simValue_);
}

/** @brief Runs Legacy post-device Primary/Data writes and notifications. */
void SimAssignmentService::CompleteLegacyPrimaryRadioSuccess(PendingPrimarySwitch &pending,
    const SimRadioSwitchResult &result, const std::optional<SimStepRef> &endedCheck,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto request = result.simStep_.simRequest_;
    const auto domain = pending.Domain();
    const auto slot = pending.simTarget_.simSlot_;
    const auto subscription = pending.simFacts_.simBinding_.simSubscription_;
    const bool usesThreePhaseProtocol = pending.UsesThreePhaseProtocol();
    const auto keepUnknownWrite = [&] {
        RetainForReconciliation(request, domain, SimTransitionPhase::DevicePending, SimTransitionPhase::Reconciling);
        simPendingPrimarySwitches_.erase(request.simValue_);
    };
    AcknowledgeEndedProtocolRound(endedCheck, result.simProtocolSession_);
    // The three-phase route stored the Primary parameters before CHECK.
    if (!usesThreePhaseProtocol &&
        !simStorePort_.WritePrimaryParameters(slot, pending.simFacts_.simIccid_).simCallFinished_) {
        keepUnknownWrite();
        return;
    }
    simAssignmentAggregate_.AcceptPrimaryParameterProjection(slot);
    simOutputPort_.PublishMainCardChanged(slot);
    if (!simStorePort_.WriteDefaultData(slot).simCallFinished_) {
        keepUnknownWrite();
        return;
    }
    simAssignmentAggregate_.AcceptDataParameterProjection(slot, subscription);
    simOutputPort_.PublishDefaultDataChanged(slot, subscription);
    simAssignmentAggregate_.AcceptTransitionPhase(domain, request.simValue_, SimTransitionPhase::DevicePending,
        SimTransitionPhase::Completed);
    if (usesThreePhaseProtocol) {
        FinishProtocolPhase(result.simStep_, domain, guard);
    } else {
        simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, pending.simCommand_.simUserSet_);
    }
    CompleteOnce(request, pending.simCommand_.simCompletion_, 0, SimTerminalState::Succeeded);
    ReleasePrimaryRequest(request);
}

/**
 * @brief Answers a request whose device command failed, or succeeded for an account that has since been replaced.
 * @param[in,out] pending Original request; kept when the device changed without matching roles.
 * @param[in] result Final device result.
 * @param[in] bindingCurrent Whether the original account still occupies the target slot.
 * @param[in] endedCheck Ended protocol round to acknowledge, if any.
 * @param[in,out] guard Released while the outcome is published and delivered.
 */
void SimAssignmentService::CompleteUnsuccessfulPrimaryRadioResult(PendingPrimarySwitch &pending,
    const SimRadioSwitchResult &result, bool bindingCurrent, const std::optional<SimStepRef> &endedCheck,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto request = result.simStep_.simRequest_;
    const auto domain = pending.Domain();
    const bool userSet = pending.simCommand_.simUserSet_;
    // A modem that changed, or may have changed, no longer matches the stored roles. The request then stays pending, so
    // late evidence can still settle it and no other switch can start in the same domain.
    const bool needsReconciliation = result.simEffect_ == SimEffectKnowledge::Unknown ||
        result.simEffect_ == SimEffectKnowledge::ConfirmedApplied;
    const auto terminal = needsReconciliation ? SimTerminalState::NeedsReconciliation : SimTerminalState::Failed;
    if (needsReconciliation && !bindingCurrent && pending.UsesThreePhaseProtocol()) {
        const auto restored = simStorePort_.RestorePrimaryIfLegacyValid(pending.simOldParameters_);
        if (restored.simCallFinished_) {
            AcceptRestoredPrimaryProjection(pending.simOldParameters_);
        }
    }
    simAssignmentAggregate_.AcceptTransitionPhase(domain, request.simValue_, SimTransitionPhase::DevicePending,
        needsReconciliation ? SimTransitionPhase::NeedsReconciliation : SimTransitionPhase::Failed);
    simRuntimeOperationStore_.MarkTerminal(request, terminal);
    if (pending.UsesThreePhaseProtocol()) {
        if (!needsReconciliation) {
            AcknowledgeEndedProtocolRound(endedCheck, result.simProtocolSession_);
        }
        FinishProtocolPhase(result.simStep_, domain, guard);
    } else {
        if (result.simEffect_ == SimEffectKnowledge::ConfirmedApplied && !pending.simLateDeviceEffect_) {
            pending.simLateDeviceEffect_ = result.simEffect_;
        }
        guard.unlock();
        simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, userSet);
        guard.lock();
    }
    const bool hasLegacyError = result.simEffect_ != SimEffectKnowledge::Unknown && result.simLegacyResult_ != 0;
    CompleteOnce(request, pending.simCommand_.simCompletion_,
        hasLegacyError ? result.simLegacyResult_ : LEGACY_PRIMARY_DEVICE_FAILURE, terminal, &guard);
    if (!needsReconciliation) {
        ReleasePrimaryRequest(request);
    }
}

void SimAssignmentService::AcceptLateRadioEvidence(const SimRadioSwitchResult &result)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    AcceptLateRadioEvidenceLocked(result, guard);
}

void SimAssignmentService::ForwardRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &evidence)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto request = evidence.simOriginalCheck_.simRequest_;
    auto *round = FindPendingSwitch(request);
    const auto operation = simRuntimeOperationStore_.Read(request);
    if (!round || !operation || !operation->simContext_.simDeviceStepRegistered_ ||
        (operation->simTerminal_ != SimTerminalState::Open &&
            operation->simTerminal_ != SimTerminalState::NeedsReconciliation) ||
        !simAssignmentAggregate_.OwnsRoleWriteSet(request.simValue_, kPrimaryRoleWriteSet)) {
        return;
    }
    // The evidence must describe this very round and prove all of it: no effect, ended, verified and reusable.
    const bool sameRound = round->UsesThreePhaseProtocol() &&
        round->simOriginalProtocolCheck_ == evidence.simOriginalCheck_ &&
        round->simProtocolSession_ == evidence.simProtocolSession_ &&
        round->simMembers_.size() == evidence.simMembers_.size() &&
        std::is_permutation(round->simMembers_.begin(), round->simMembers_.end(), evidence.simMembers_.begin());
    if (!sameRound || evidence.simEffect_ != SimEffectKnowledge::ConfirmedNotApplied || !evidence.simOldRoundEnded_ ||
        !evidence.simCurrentStateVerified_ || !evidence.simResourcesReusable_) {
        return;
    }
    FinishProtocolWithNoDeviceEffect(*round, guard, true);
}

/** @brief Accepts conclusive evidence that arrives after the caller's wait, or before the submission has returned. */
void SimAssignmentService::AcceptLateRadioEvidenceLocked(const SimRadioSwitchResult &result,
    std::unique_lock<std::recursive_mutex> &guard)
{
    auto *pending = FindPendingSwitch(result.simStep_);
    const auto operation = simRuntimeOperationStore_.Read(result.simStep_.simRequest_);
    if (!pending || !operation || !operation->simContext_.simDeviceStepRegistered_ ||
        result.simEffect_ == SimEffectKnowledge::Unknown ||
        !simAssignmentAggregate_.OwnsRoleWriteSet(result.simStep_.simRequest_.simValue_, kPrimaryRoleWriteSet)) {
        return;
    }
    const bool usesThreePhaseProtocol = pending->UsesThreePhaseProtocol();
    const bool earlyHandoffEvidence = operation->simTerminal_ == SimTerminalState::Open && !usesThreePhaseProtocol;
    if ((!earlyHandoffEvidence && operation->simTerminal_ != SimTerminalState::NeedsReconciliation) ||
        result.simPhase_ != pending->simPhase_ ||
        result.simNotify_ != (pending->simPhase_ == PROTOCOL_PHASE_UPDATE) ||
        result.simProtocolSession_ != pending->simProtocolSession_) {
        return;
    }
    const bool callerTimedOut = operation->simWait_ == SimWaitState::TimedOut;
    if (usesThreePhaseProtocol) {
        RetainLateProtocolEvidence(*pending, result, callerTimedOut, guard);
    } else {
        RetainLateDedicatedEvidence(*pending, result, callerTimedOut);
    }
}

/** @brief Keeps late member evidence and settles a timed-out CHECK once every modem proved that nothing changed. */
void SimAssignmentService::RetainLateProtocolEvidence(PendingPrimarySwitch &round, const SimRadioSwitchResult &result,
    bool callerTimedOut, std::unique_lock<std::recursive_mutex> &guard)
{
    const auto member = std::find_if(round.simMembers_.begin(), round.simMembers_.end(),
        [&](const auto &entry) { return entry.simRoute_ == result.simMemberSlot_; });
    if (member == round.simMembers_.end()) {
        return;
    }
    // Only the target member carries the account; the other modems of the round are addressed without one.
    const auto expectedBinding = member->simNativeMember_ == round.simTargetMember_ ?
        std::make_optional(round.simFacts_.simBinding_) : std::nullopt;
    if (!(result.simExpectedBinding_ == expectedBinding)) {
        return;
    }
    if (round.EndedBy(result)) {
        round.simProtocolDeviceEnded_ = true;
    }
    // Evidence confirmed by a fresh state read replaces an earlier unconfirmed answer of the same member.
    auto &evidence = round.simLateProtocolEvidence_;
    const auto [saved, inserted] = evidence.emplace(result.simMemberSlot_, result);
    if (!inserted && result.simRecoveryVerified_ && !saved->second.simRecoveryVerified_) {
        saved->second = result;
    }
    const bool nothingChanged = evidence.size() == round.simMembers_.size() &&
        std::all_of(evidence.begin(), evidence.end(), [](const auto &entry) {
            return entry.second.simRecoveryVerified_ &&
                entry.second.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied;
        });
    if (round.simPhase_ == PROTOCOL_PHASE_CHECK && callerTimedOut && nothingChanged) {
        FinishProtocolWithNoDeviceEffect(round, guard);
    }
}

/**
 * @brief Keeps the late effect of the dedicated command and settles a timed-out request that changed nothing.
 *
 * The radio runtime may recover the round before the original submission returns. The evidence is kept with the pending
 * request in that case too, because its stored parameters and roles are still to be settled here.
 */
void SimAssignmentService::RetainLateDedicatedEvidence(PendingPrimarySwitch &pending,
    const SimRadioSwitchResult &result, bool callerTimedOut)
{
    if (!MatchesPendingPrimaryRadioResult(pending, result)) {
        return;
    }
    if (!pending.simLateDeviceEffect_) {
        pending.simLateDeviceEffect_ = result.simEffect_;
    }
    if (callerTimedOut && simStorePort_.SupportsTrackedParameterEvidence() &&
        pending.simLateDeviceEffect_ == SimEffectKnowledge::ConfirmedNotApplied) {
        FinishPrimaryWithNoDeviceEffect(result.simStep_);
    }
}

std::optional<SimEffectKnowledge> SimAssignmentService::ReadPrimaryDeviceEvidence(const SimStepRef &original) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto pending = simPendingPrimarySwitches_.find(original.simRequest_.simValue_);
    if (pending == simPendingPrimarySwitches_.end() || !(pending->second.simStep_ == original)) {
        return std::nullopt;
    }
    return pending->second.simLateDeviceEffect_;
}

bool SimAssignmentService::AcceptProtocolRetryDue(SimRequestId request)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return AcceptProtocolRetryDue(request, guard);
}

/**
 * @brief Starts the next attempt of a failed round, or ends the request when the attempt may no longer run.
 * @return True when the event was consumed, whether a new round was sent or the request ended.
 */
bool SimAssignmentService::AcceptProtocolRetryDue(SimRequestId request, std::unique_lock<std::recursive_mutex> &guard)
{
    auto *round = FindPendingSwitch(request);
    const auto operation = simRuntimeOperationStore_.Read(request);
    if (!round || !round->simRetryReady_ || round->simPhase_ != PROTOCOL_PHASE_COMPLETE ||
        !round->UsesThreePhaseProtocol() || round->simAttemptCount_ > LEGACY_PRIMARY_PROTOCOL_MAX_RETRIES ||
        (simRetrySchedulerIsBound_ && round->simRetryScheduled_) || !operation ||
        operation->simTerminal_ != SimTerminalState::Open ||
        !simAssignmentAggregate_.OwnsRoleWriteSet(request.simValue_, kPrimaryRoleWriteSet)) {
        return false;
    }
    round->simRetryReady_ = false;
    const auto previousStep = round->simStep_;
    const auto slot = round->simTarget_.simSlot_;
    guard.unlock();
    const auto observed = simRadioPort_.ReadPrimaryRadioObservation(slot);
    guard.lock();
    round = FindPendingSwitch(previousStep);
    if (!round) {
        return false;
    }
    if (!CanStartRetryRound(*round, observed)) {
        FailProtocolPreparation(request, round->Domain(), SimTransitionPhase::Reconciling,
            round->simCommand_.simCompletion_, guard);
        simPendingPrimarySwitches_.erase(request.simValue_);
        return true;
    }
    SimStepRef step {request, previousStep.simStep_ + 1, round->simAttemptCount_};
    if (!simRuntimeOperationStore_.AdvanceStep(previousStep, step.simStep_, step.simAttempt_, std::nullopt)) {
        return false;
    }
    if (!PrepareRetryParameters(*round, step, guard)) {
        return true;
    }
    return StartRetryRound(*round, step, *observed.simRouting_, guard);
}

/** @brief Checks that the account, the modem routing and the manual priority still allow another automatic attempt. */
bool SimAssignmentService::CanStartRetryRound(const PendingPrimarySwitch &round,
    const SimPrimaryRadioObservation &observed) const
{
    if (simIsStopping_ || round.simCommand_.ManualPrimaryHasPriority() ||
        !(observed.simSlot_ == round.simTarget_.simSlot_) || observed.simObservationRevision_ == 0 ||
        !observed.simCurrentModemId_ || *observed.simCurrentModemId_ <= 0 || observed.simVendorMappingRequired_ ||
        !observed.simOrdinarySwitchAllowed_ || !observed.simRouting_ ||
        !simPrimaryTopologyPort_.WithCurrentPrimaryTarget(round.simFacts_, [] {})) {
        return false;
    }
    const auto &routing = *observed.simRouting_;
    const auto target = std::find_if(routing.simMembers_.begin(), routing.simMembers_.end(),
        [&](const auto &member) { return member.simNativeMember_ == routing.simTargetMember_; });
    return target != routing.simMembers_.end() && CanPlanRadioProtocolSwitch(observed, *target);
}

/**
 * @brief Stores the new Primary parameters again, because the failed attempt restored the old ones.
 * @param[in,out] round Original request; ended or retained here when the write does not settle.
 * @param[in,out] step Current step, advanced by each tracked write.
 * @param[in,out] guard Released during Store I/O and completion.
 * @return True when the next CHECK may be sent.
 */
bool SimAssignmentService::PrepareRetryParameters(PendingPrimarySwitch &round, SimStepRef &step,
    std::unique_lock<std::recursive_mutex> &guard)
{
    const auto request = step.simRequest_;
    const auto domain = round.Domain();
    const auto facts = round.simFacts_;
    if (simStorePort_.SupportsTrackedParameterEvidence()) {
        if (PrepareTrackedProtocolParameters(step, facts, round.simOldParameters_, std::nullopt, guard)) {
            return true;
        }
        FailProtocolPreparation(request, domain, SimTransitionPhase::Reconciling, round.simCommand_.simCompletion_,
            guard);
        simPendingPrimarySwitches_.erase(request.simValue_);
        return false;
    }
    if (simStorePort_.WritePrimaryParameters(round.simTarget_.simSlot_, facts.simIccid_).simCallFinished_) {
        return true;
    }
    RetainForReconciliation(request, domain, SimTransitionPhase::Reconciling,
        SimTransitionPhase::NeedsReconciliation);
    return false;
}

/** @brief Reopens the original request with a new protocol session and the modem routing that was just read. */
bool SimAssignmentService::StartRetryRound(PendingPrimarySwitch &round, const SimStepRef &preparedStep,
    const SimPrimaryProtocolRouting &routing, std::unique_lock<std::recursive_mutex> &guard)
{
    const SimStepRef checkStep {preparedStep.simRequest_, preparedStep.simStep_ + 1, preparedStep.simAttempt_};
    if (!simRuntimeOperationStore_.AdvanceStep(preparedStep, checkStep.simStep_, checkStep.simAttempt_,
            std::nullopt)) {
        return false;
    }
    round.simStep_ = checkStep;
    round.simProtocolSession_ = simNextRadioProtocolSession_++;
    round.simTargetMember_ = routing.simTargetMember_;
    round.simMembers_ = routing.simMembers_;
    if (!simRuntimeOperationStore_.RecordRadioStep(checkStep) ||
        !simAssignmentAggregate_.AcceptTransitionPhase(round.Domain(), checkStep.simRequest_.simValue_,
            SimTransitionPhase::Reconciling, SimTransitionPhase::DevicePending)) {
        return false;
    }
    round.simPhase_ = PROTOCOL_PHASE_CHECK;
    round.simRoundFailed_ = false;
    round.simCompletedMembers_.clear();
    round.simLateDeviceEffect_.reset();
    round.simLateProtocolEvidence_.clear();
    guard.unlock();
    simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::STARTED, false);
    guard.lock();
    return SubmitProtocolCheck(checkStep, guard);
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
    const auto request = device.simStep_.simRequest_;
    // Device owns the UPDATE send boundary and can admit only the original round during Stop.
    const bool mayContinueDuringStop = device.UsesThreePhaseProtocol() &&
        (device.simPhase_ == PROTOCOL_PHASE_UPDATE || device.simPhase_ == PROTOCOL_PHASE_COMPLETE);
    // Radio calls this immediately before the irreversible send. The request lock is held, and the account lock inside
    // it, so that neither can change before the permission is registered.
    const auto qualify = [&](const SimRadioPermissionRegistration &registerPermission) {
        std::lock_guard<std::recursive_mutex> commit(simPrimaryCommitMutex_);
        auto *pending = FindPendingSwitch(device.simStep_);
        const auto operation = simRuntimeOperationStore_.Read(request);
        if ((!mayContinueDuringStop && simIsStopping_) || !pending ||
            pending->simProtocolSession_ != device.simProtocolSession_ ||
            pending->simPhase_ != device.simPhase_ ||
            (firstInAttempt && pending->simCommand_.ManualPrimaryHasPriority()) || !operation ||
            operation->simTerminal_ != SimTerminalState::Open ||
            !simAssignmentAggregate_.OwnsRoleWriteSet(request.simValue_, kPrimaryRoleWriteSet)) {
            return false;
        }
        bool permitted = false;
        return simPrimaryTopologyPort_.WithCurrentPrimaryTarget(facts,
                   [&] {
                       permitted = registerPermission(simIsStopping_);
                       if (permitted && device.simPhase_ == PROTOCOL_PHASE_UPDATE) {
                           pending->simProtocolUpdatePermitted_ = true;
                       }
                   }) &&
            permitted;
    };
    guard.unlock();
    const auto handoff = simRadioPort_.SwitchPrimaryRadio(device, qualify);
    guard.lock();
    return handoff;
}

/**
 * @brief Builds one command per modem for the current phase.
 *
 * UPDATE asks the target and the main modem to exchange their capabilities, and a successful COMPLETE confirms the
 * exchange. Every other command repeats the capability that the modem already has.
 *
 * @param[in] round Round accepted by CanPlanRadioProtocolSwitch: it has one main modem, which is not the target.
 */
std::vector<SimRadioSwitchRequest> SimAssignmentService::BuildProtocolRequests(const PendingPrimarySwitch &round)
{
    SimRadioProtocolCapability mainCapability {};
    SimRadioProtocolCapability targetCapability {};
    for (const auto &member : round.simMembers_) {
        if (member.simCapability_->simModemId_ == 0) {
            mainCapability = *member.simCapability_;
        }
        if (member.simNativeMember_ == round.simTargetMember_) {
            targetCapability = *member.simCapability_;
        }
    }
    auto status = SimRadioProtocolStatus::None;
    if (round.simPhase_ == PROTOCOL_PHASE_COMPLETE) {
        status = round.simRoundFailed_ ? SimRadioProtocolStatus::Fail : SimRadioProtocolStatus::Success;
    }
    const bool exchangesCapabilities = round.simPhase_ == PROTOCOL_PHASE_UPDATE ||
        status == SimRadioProtocolStatus::Success;

    std::vector<SimRadioSwitchRequest> requests;
    for (const auto &member : round.simMembers_) {
        const bool isTarget = member.simNativeMember_ == round.simTargetMember_;
        auto capability = *member.simCapability_;
        if (exchangesCapabilities && isTarget) {
            capability = mainCapability;
        } else if (exchangesCapabilities && capability.simModemId_ == 0) {
            capability = targetCapability;
        }
        requests.push_back({round.simStep_, member.simRoute_, round.Domain(), SimPrimarySwitchMode::ThreePhaseProtocol,
            isTarget ? std::make_optional(round.simFacts_.simBinding_) : std::nullopt, round.simProtocolSession_,
            round.simPhase_, static_cast<uint32_t>(round.simMembers_.size()), member,
            SimRadioProtocolPayload {capability, status}, round.simMembers_});
    }
    return requests;
}

/** @brief Sends the current phase to every modem and stops when a synchronous result has already ended the round. */
bool SimAssignmentService::SubmitProtocolRound(const PendingPrimarySwitch &round,
    std::unique_lock<std::recursive_mutex> &guard)
{
    // Everything is copied first: a synchronous result may advance or erase this round before a send returns.
    const auto requests = BuildProtocolRequests(round);
    const auto facts = round.simFacts_;
    const SimStepRef step = round.simStep_;
    const auto stillOpen = [&] {
        const auto operation = simRuntimeOperationStore_.Read(step.simRequest_);
        return FindPendingSwitch(step) && operation && operation->simTerminal_ == SimTerminalState::Open;
    };
    bool sendsFirstCheck = round.simPhase_ == PROTOCOL_PHASE_CHECK;
    for (const auto &device : requests) {
        if (!stillOpen()) {
            return true;
        }
        // Once the first CHECK is accepted, the remaining members and phases retain the original ownership.
        const auto handoff = SubmitRadioOutsideCommit(device, facts, guard, sendsFirstCheck);
        if (handoff == SimRadioSubmitDisposition::HandoffAccepted) {
            sendsFirstCheck = false;
            continue;
        }
        if (sendsFirstCheck && handoff == SimRadioSubmitDisposition::ConfirmedNotSent) {
            if (auto *original = FindPendingSwitch(step)) {
                FinishProtocolWithNoDeviceEffect(*original, guard);
            }
            return false;
        }
        if (!stillOpen()) {
            return true;
        }
        RetainForReconciliation(step.simRequest_, device.simDomain_, SimTransitionPhase::DevicePending,
            SimTransitionPhase::NeedsReconciliation);
        return false;
    }
    return true;
}

/** @brief Records the CHECK identity, arms its deadline, and starts protocol phase one. */
bool SimAssignmentService::SubmitProtocolCheck(const SimStepRef &step, std::unique_lock<std::recursive_mutex> &guard)
{
    auto *round = FindPendingSwitch(step);
    if (!round) {
        return false;
    }
    round->simOriginalProtocolCheck_ = step;
    round->simProtocolPhaseEndStarted_ = false;
    round->simProtocolDeviceEnded_ = false;
    round->simProtocolUpdatePermitted_ = false;
    const bool armed = ArmProtocolDeadline(step, guard);
    round = FindPendingSwitch(step);
    if (!round) {
        return false;
    }
    if (!armed) {
        FinishProtocolWithNoDeviceEffect(*round, guard);
        return false;
    }
    return SubmitProtocolRound(*round, guard);
}

/** @brief Accepts the proof that a round changed no modem, once for each request, and ends the caller's wait. */
bool SimAssignmentService::AcceptNoDeviceEffect(const SimStepRef &original, bool reconciling, bool wholeRoundVerified)
{
    const bool accepted = reconciling ?
        wholeRoundVerified &&
            simRuntimeOperationStore_.AcceptLateEvidence(original, SimEffectKnowledge::ConfirmedNotApplied) :
        simRuntimeOperationStore_.AcceptResult(original, wholeRoundVerified ?
            SimEffectKnowledge::ConfirmedNotApplied : SimEffectKnowledge::NotSent) ==
            SimRuntimeOperationStore::ResultAdmission::Accepted;
    if (accepted) {
        simRuntimeOperationStore_.EndWait(original.simRequest_, SimWaitState::Delivered);
    }
    return accepted;
}

/** @brief Settles proven unsent/no-effect work, restores parameters, and retires the original request. */
void SimAssignmentService::FinishProtocolWithNoDeviceEffect(PendingPrimarySwitch &round,
    std::unique_lock<std::recursive_mutex> &guard, bool wholeRoundVerified)
{
    const auto original = round.simStep_;
    const auto request = original.simRequest_;
    const auto domain = round.Domain();
    const auto operation = simRuntimeOperationStore_.Read(request);
    const bool reconciling = operation && operation->simTerminal_ == SimTerminalState::NeedsReconciliation;
    const bool timedOut = reconciling && CallerTimedOut(*operation);
    if (timedOut && round.simTimeoutDeliveryInFlight_) {
        round.simNoDeviceEffect_ = true; // ExpirePrimarySwitch settles the round once the caller has its answer.
        return;
    }
    // A timed-out request already recorded its end. Any other one must first accept this evidence exactly once.
    if (!timedOut && !AcceptNoDeviceEffect(original, reconciling, wholeRoundVerified)) {
        return;
    }

    const bool restored = RestoreTrackedPrimary(round.simStep_, round.simFacts_, round.simOldParameters_, guard);
    if (restored) {
        AcceptRestoredPrimaryProjection(round.simOldParameters_);
    }
    std::optional<SimPrimaryProjectionStage> outstanding;
    if (!restored && simPrimaryProjectionReceipt_ && simPrimaryProjectionReceipt_->simRequest_ == request) {
        outstanding = simPrimaryProjectionReceipt_->simOutstanding_;
        simPrimaryProjectionReceipt_->simOutstanding_ = SimPrimaryProjectionStage::Completion;
    }
    if (!timedOut) {
        FinishProtocolPhase(original, domain, guard);
    }
    if (outstanding) {
        simPrimaryProjectionReceipt_->simOutstanding_ = *outstanding;
    }

    const auto &completion = round.simCommand_.simCompletion_;
    if (!restored && !simPrimaryProjectionReceipt_) {
        simAssignmentAggregate_.AcceptTransitionPhase(domain, request.simValue_, SimTransitionPhase::DevicePending,
            SimTransitionPhase::NeedsReconciliation);
        CompleteOnce(request, completion, LEGACY_PRIMARY_DEVICE_FAILURE, SimTerminalState::NeedsReconciliation,
            &guard);
        return;
    }
    if (reconciling && !timedOut && !simPrimaryProjectionReceipt_) {
        CompleteOnce(request, completion, LEGACY_PRIMARY_DEVICE_FAILURE, SimTerminalState::NeedsReconciliation,
            &guard);
    }
    FailProtocolPreparation(request, domain, reconciling ? SimTransitionPhase::NeedsReconciliation :
        SimTransitionPhase::DevicePending, completion, guard);
    simPendingPrimarySwitches_.erase(request.simValue_);
}

std::optional<uint64_t> SimAssignmentService::ReadLegacyPrimaryWaitBudget(SimRequestId request) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto pending = simPendingPrimarySwitches_.find(request.simValue_);
    if (pending == simPendingPrimarySwitches_.end() || !(pending->second.simStep_.simRequest_ == request)) {
        return std::nullopt;
    }
    return simPrimarySwitchScope_ == SimPrimarySwitchScope::TrackedHost && pending->second.UsesThreePhaseProtocol() ?
        LEGACY_ORDINARY_PRIMARY_WAIT_MS : LEGACY_DEDICATED_PRIMARY_WAIT_MS;
}

bool SimAssignmentService::AcceptPrimarySwitchTimeout(SimRequestId request, uint64_t elapsedMilliseconds)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto budget = ReadLegacyPrimaryWaitBudget(request);
    return budget && elapsedMilliseconds >= *budget &&
        ExpirePrimarySwitch(request, PrimarySwitchExpirationSource::LEGACY_WAIT_BUDGET, guard);
}

/** @brief Records an unknown device effect if the request still waits for this deadline. */
bool SimAssignmentService::AcceptExpiration(const PendingPrimarySwitch &pending, const SimRuntimeOperation &operation,
    PrimarySwitchExpirationSource source)
{
    const auto &step = pending.simStep_;
    // The caller of a repeated round was answered after the first one, so only its protocol deadline can expire it.
    const bool retryDeadline = pending.UsesThreePhaseProtocol() &&
        source == PrimarySwitchExpirationSource::PROTOCOL_DEADLINE && step.simAttempt_ != 0;
    if (operation.simWait_ != SimWaitState::Waiting &&
        !(retryDeadline && operation.simWait_ == SimWaitState::Delivered)) {
        return false;
    }
    if (operation.simTerminal_ != SimTerminalState::Open) {
        return operation.simTerminal_ == SimTerminalState::NeedsReconciliation;
    }
    return simRuntimeOperationStore_.AcceptResult(step, SimEffectKnowledge::Unknown) ==
        SimRuntimeOperationStore::ResultAdmission::Accepted;
}

/** @brief Ends the caller's wait with an unknown device effect and keeps the request for late evidence. */
bool SimAssignmentService::ExpirePrimarySwitch(SimRequestId request, PrimarySwitchExpirationSource source,
    std::unique_lock<std::recursive_mutex> &guard)
{
    auto *pending = FindPendingSwitch(request);
    const auto operation = simRuntimeOperationStore_.Read(request);
    if (!pending || !operation || !operation->simContext_.simDeviceStepRegistered_ ||
        !simAssignmentAggregate_.OwnsRoleWriteSet(request.simValue_, kPrimaryRoleWriteSet)) {
        return false;
    }
    if (pending->simPhase_ == PROTOCOL_PHASE_UPDATE && pending->simProtocolUpdatePermitted_ &&
        operation->simTerminal_ == SimTerminalState::Open) {
        if (CallerTimedOut(*operation)) {
            return false;
        }
        // The caller can time out independently of the irreversible modem exchange. Keep the original round
        // open so its UPDATE replies can advance it to COMPLETE without calling the caller twice.
        const auto completion = pending->simCommand_.simCompletion_;
        simRuntimeOperationStore_.EndWait(request, SimWaitState::TimedOut);
        CompleteOnce(request, completion, LEGACY_PRIMARY_DEVICE_FAILURE, SimTerminalState::Open, &guard);
        return true;
    }
    if (!AcceptExpiration(*pending, *operation, source)) {
        return false;
    }
    const auto step = pending->simStep_;
    const auto domain = pending->Domain();
    const auto command = pending->simCommand_;
    const bool usesThreePhaseProtocol = pending->UsesThreePhaseProtocol();
    simRuntimeOperationStore_.EndWait(request, SimWaitState::TimedOut);
    RetainForReconciliation(request, domain, SimTransitionPhase::DevicePending,
        SimTransitionPhase::NeedsReconciliation);

    // Late evidence that arrives while the lock is released only marks the request; it is settled below.
    const bool deliver = simRuntimeOperationStore_.ClaimCompletion(request);
    pending->simTimeoutDeliveryInFlight_ = true;
    if (usesThreePhaseProtocol) {
        FinishProtocolPhase(step, domain, guard);
    }
    guard.unlock();
    if (!usesThreePhaseProtocol) {
        simRadioPort_.EndLegacySenseSwitch(step, domain);
        simOutputPort_.PublishPrimaryPhase(SimPrimaryPhaseNotification::FINISHED, command.simUserSet_);
    }
    if (deliver) {
        simCompletionPort_.CompleteLegacyInt(command.simCompletion_, LEGACY_PRIMARY_DEVICE_FAILURE);
    }
    guard.lock();
    pending = FindPendingSwitch(step);
    if (!pending) {
        return true;
    }
    pending->simTimeoutDeliveryInFlight_ = false;
    if (usesThreePhaseProtocol) {
        if (pending->simNoDeviceEffect_) {
            FinishProtocolWithNoDeviceEffect(*pending, guard);
        }
    } else if (pending->simNoDeviceEffect_ || (simStorePort_.SupportsTrackedParameterEvidence() &&
        pending->simLateDeviceEffect_ == SimEffectKnowledge::ConfirmedNotApplied)) {
        FinishPrimaryWithNoDeviceEffect(step);
    }
    return true;
}

/** @brief Releases a proven no-effect dedicated request unless timeout delivery is active. */
void SimAssignmentService::FinishPrimaryWithNoDeviceEffect(const SimStepRef &step)
{
    auto *pending = FindPendingSwitch(step);
    if (!pending) {
        return;
    }
    if (pending->simTimeoutDeliveryInFlight_) {
        pending->simNoDeviceEffect_ = true; // ExpirePrimarySwitch settles the request once the caller has its answer.
        return;
    }
    EndFailedPrimaryRequest(step.simRequest_, pending->Domain(), SimTransitionPhase::NeedsReconciliation);
}

SimLegacyActivationWaitResult SimAssignmentService::WaitForLegacyPrimaryBeforeActivation(SimSlotId)
{
    return {false, true};
}

std::optional<SimActivationConflictLease> SimAssignmentService::AdmitActivationBeforeDevice(
    const SimActivationConflictRequest &)
{
    return std::nullopt;
}

bool SimAssignmentService::ReleaseActivationConflict(const SimActivationConflictLease &,
    const SimActivationConflictEndEvidence &)
{
    return false;
}

bool SimAssignmentService::TransferActivationConflictToReconciliation(const SimActivationConflictLease &,
    SimEffectKnowledge)
{
    return false;
}

void SimAssignmentService::AcceptEntryPrimaryPreference(bool userSet)
{
    AcceptPreferenceHint({std::nullopt, std::nullopt, userSet});
}

void SimAssignmentService::RecheckPrimaryAfterAccountChange(const SimPrimaryRecheck &)
{}

void SimAssignmentService::AcceptLocalProfilePreference(const SimStepRef &source, SimSlotId slot)
{
    AcceptPreferenceHint({source, slot, true});
}

/**
 * @brief Checks the full originating step before lending a Primary reservation.
 * @param[in] source Profile source borrowed during admission.
 * @return True only for the current step of an open Primary request holding the complete write set.
 * @pre The commit lock is held. Equal numeric tokens from different owners are unrelated.
 */
bool SimAssignmentService::CanBorrowPreference(const SimStepRef &source) const
{
    const auto parent = simRuntimeOperationStore_.Read(source.simRequest_);
    return parent && parent->simTerminal_ == SimTerminalState::Open && parent->simContext_.simStep_ == source &&
        simAssignmentAggregate_.OwnsRoleWriteSet(source.simRequest_.simValue_, kPrimaryRoleWriteSet);
}

/**
 * @brief Lends a live Primary reservation or registers a separate Assignment request for the global key.
 * @param[in] hint Borrowed intent with the original source when available.
 * @param[in] slot Profile route or the absent route for a Core preference.
 * @return The unique step for Store, or no step for a conflict or duplicate.
 * @pre The commit lock protects admission and the registration that immediately follows.
 */
std::optional<SimStepRef> SimAssignmentService::AdmitPreferenceHint(const SimPreferenceHint &hint, SimSlotId slot)
{
    if (simIsStopping_ || simPreferenceWrite_) {
        simPendingPreferences_.push_back(hint);
        return std::nullopt;
    }
    if (hint.simSource_ && CanBorrowPreference(*hint.simSource_)) {
        if (simBorrowedPreferenceStep_ == hint.simSource_) {
            return std::nullopt;
        }
        // Never overlap an unresolved Primary write, even when the caller presents its exact ticket.
        if (simPrimaryProjectionReceipt_) {
            const auto &write = simPrimaryProjectionReceipt_->simWrites_[
                static_cast<size_t>(SimTrackedParameterKey::Preference)];
            if (write && !IsTrackedParameterEffectSettled(write->simOutcome_)) {
                simPendingPreferences_.push_back(hint);
                return std::nullopt;
            }
        }
        simBorrowedPreferenceStep_ = hint.simSource_;
        return hint.simSource_;
    }
    const auto request = simRuntimeOperationStore_.Begin(SimSlotTarget {slot},
        {SimInternalCompletionRoute {}, false}, hint.simSource_);
    if (!simRuntimeOperationStore_.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt) ||
        !simAssignmentAggregate_.AdmitRoleWriteSet(request.simValue_, kUserPreference)) {
        simPendingPreferences_.push_back(hint);
        simRuntimeOperationStore_.MarkTerminal(request, SimTerminalState::Failed);
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
        return std::nullopt;
    }
    return SimStepRef {request, 1, 0};
}

/**
 * @brief Writes one admitted preference without changing the originating result or selecting a role.
 * @param[in] hint Entry value and optional File correlation, copied before leaving the commit lock.
 * @note A parent may finish while Store executes. Its release leaves the borrowed key with this receipt.
 */
void SimAssignmentService::AcceptPreferenceHint(const SimPreferenceHint &hint)
{
    std::unique_lock<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    // The Core port is slotless. The adapter ignores the absent route for the global preference key.
    const auto slot = hint.simSlot_.value_or(SimSlotId {-1});
    const auto admitted = AdmitPreferenceHint(hint, slot);
    if (!admitted) {
        return;
    }
    const auto step = *admitted;
    const bool borrowed = simBorrowedPreferenceStep_ == admitted;
    const SimTrackedParameterOperation ticket {step, SimTrackedParameterKey::Preference};
    simPreferenceWrite_.emplace(SimPreferenceWrite {hint, {ticket, {}}});
    guard.unlock();
    const bool tracked = simStorePort_.SupportsTrackedParameterEvidence();
    SimTrackedParameterOutcome outcome;
    if (tracked) {
        outcome = simStorePort_.WriteTrackedParameter(ticket, slot, {}, hint.simUserSet_);
    } else {
        outcome.simCall_ = simStorePort_.WriteUserPrimaryPreference(hint.simUserSet_);
    }
    guard.lock();
    // The in-flight flag excludes reconciliation until the original outcome has been attached.
    if (!simPreferenceWrite_ || !(simPreferenceWrite_->simEvidence_.simOperation_ == ticket)) {
        return;
    }
    simPreferenceWrite_->simInFlight_ = false;
    simPreferenceWrite_->simEvidence_.simOutcome_ = outcome;
    const bool settled = tracked ? IsTrackedParameterEffectSettled(outcome) : outcome.simCall_.simCallFinished_;
    if (!borrowed) {
        const auto terminal = outcome.simCall_.simParameterResult_ == 0 ?
            SimTerminalState::Succeeded : SimTerminalState::Failed;
        simRuntimeOperationStore_.MarkTerminal(step.simRequest_,
            settled ? terminal : SimTerminalState::NeedsReconciliation);
    }
    if (settled) {
        FinishPreferenceWrite();
    }
}

/**
 * @brief Releases the hint reservation only when no live Primary projection still owns the full set.
 * @pre The commit lock is held and the original parameter effect is settled.
 */
void SimAssignmentService::FinishPreferenceWrite()
{
    const auto request = simPreferenceWrite_->simEvidence_.simOperation_.simOriginal_.simRequest_;
    if (!simAssignmentAggregate_.OwnsRoleWriteSet(request.simValue_, kPrimaryRoleWriteSet)) {
        simAssignmentAggregate_.ReleaseRoleWriteSet(request.simValue_, kUserPreference);
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
    }
    simPreferenceWrite_.reset();
}

/**
 * @brief Settles only the original preference effect, without publishing a role or replaying retained intents.
 * @param[in] operation Exact ticket borrowed for the evidence lookup.
 * @param[in,out] guard Commit lock released for Store I/O and reacquired before comparing the current receipt.
 * @return False for incomplete, foreign, contradictory or already consumed evidence.
 */
bool SimAssignmentService::ReconcilePreferenceWrite(const SimTrackedParameterOperation &operation,
    std::unique_lock<std::recursive_mutex> &guard)
{
    if (simPreferenceWrite_->simInFlight_) {
        return false;
    }
    guard.unlock();
    const auto evidence = simStorePort_.ReadTrackedParameterEvidence(operation);
    guard.lock();
    if (!simPreferenceWrite_ || !(simPreferenceWrite_->simEvidence_.simOperation_ == operation) ||
        !evidence || !(evidence->simOperation_ == operation) ||
        !IsTrackedParameterEffectSettled(evidence->simOutcome_)) {
        return false;
    }
    const auto previous = simPreferenceWrite_->simEvidence_.simOutcome_.simEffect_;
    if (previous != SimEffectKnowledge::Unknown && previous != evidence->simOutcome_.simEffect_) {
        return false;
    }
    FinishPreferenceWrite();
    return true;
}

std::optional<SimAccountRoleFragment> SimAssignmentService::PrepareAccountRoleFragment(
    const SimAccountRolePlanningInput &input)
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    if ((!input.simExistingSubscription_ || input.simUseLegacySingleSlotRoles_) &&
        (simRoleProviderReceipts_[0] || simRoleProviderReceipts_[1])) {
        return std::nullopt;
    }
    return simAccountRoleProtocol_.Prepare(input);
}

bool SimAssignmentService::AcceptDiscoveredRoleProjection(const SimAccountRoleFragment &planned,
    SimSubscriptionId assigned)
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simAccountRoleProtocol_.AcceptDiscovered(planned, assigned);
}

bool SimAssignmentService::StillOwnsInitialRoleReservation(const SimAccountRoleFragment &planned) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simAccountRoleProtocol_.StillOwns(planned);
}

void SimAssignmentService::ConfirmInitialRoleReceipt(const SimAccountRoleFragment &planned,
    const SimInitialRoleFinalizationEvidence &evidence)
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    simAccountRoleProtocol_.ConfirmReceipt(planned, evidence);
}

std::optional<SimConfirmedDiscoveryRoles> SimAssignmentService::ReadConfirmedDiscoveryRoles(SimSubscriptionId id) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simAccountRoleProtocol_.ReadConfirmedDiscoveryRoles(id);
}

size_t SimAssignmentService::PendingDiscoveryRoles() const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simAccountRoleProtocol_.PendingDiscoveryRoles();
}

bool SimAssignmentService::FinalizeInitialRoleReservation(const SimAccountRoleFragment &planned,
    const SimInitialRoleFinalizationEvidence &evidence)
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    return simAccountRoleProtocol_.Finalize(planned, evidence);
}

std::optional<SimStoredAccountRoleFragment> SimAssignmentService::ReadStoredAccountRoles(SimSubscriptionId id,
    bool historical) const
{
    std::lock_guard<std::recursive_mutex> guard(simPrimaryCommitMutex_);
    const auto &projection = simAccountRoleProtocol_.Projection(historical);
    const auto row = projection.find(id);
    return row == projection.end() ? std::nullopt : std::make_optional(row->second);
}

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
    if (delivery.simReceipt_.load() != SimRoleReloadDisposition::Available) {
        return;
    }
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
        const auto target = simPrimaryTopologyPort_.ReadPrimaryTarget(slot.simSlot_);
        if (!target || target->simBinding_.simSubscription_.simLegacySimId_ <= 0) {
            continue;
        }
        const auto row = rows.find(target->simBinding_.simSubscription_);
        if (row == rows.end()) {
            continue;
        }
        if (row->second.simVoice_ && preferred(*target, voice)) {
            voice = target;
        }
        if (row->second.simSms_ && preferred(*target, sms)) {
            sms = target;
        }
    }
    const auto voicePreference = voice ? std::make_optional(voice->simBinding_.simSubscription_) : std::nullopt;
    const auto smsPreference = sms ? std::make_optional(sms->simBinding_.simSubscription_) : std::nullopt;
    simAssignmentAggregate_.AcceptRoleSelection(
        {SimDefaultRole::Voice, voicePreference, voicePreference}, simAssignmentAggregate_.Revision());
    simAssignmentAggregate_.AcceptRoleSelection(
        {SimDefaultRole::Sms, smsPreference, smsPreference}, simAssignmentAggregate_.Revision());
}

} // namespace OHOS::Telephony::MultiSim
