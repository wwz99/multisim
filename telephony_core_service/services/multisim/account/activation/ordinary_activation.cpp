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

#include <utility>

namespace OHOS::Telephony::MultiSim {
SimActivateUseCase::SimActivateUseCase(SimTopologyService &topology, SimActivationAssignmentPort &assignment,
    SimActivationRuntimePort &runtime, SimActivationHookPort &hooks, SimLegacyIntCompletionPort &completion,
    SimRuntimeEpoch epoch, SimActivationEnvironment environment)
    : simTopologyService_(topology), simAssignmentService_(assignment), simRuntimePort_(runtime), simHooks_(hooks),
      simCompletionPort_(completion), simEnvironment_(std::move(environment)),
      simRuntimeOperationStore_(epoch, SimRequestOwner::Activation)
{}

SimRequestId SimActivateUseCase::StartForceActivation(const SimActivateCommand &command)
{
    auto forced = command;
    if (forced.simKind_ == SimActivationKind::Ordinary) {
        forced.simKind_ = SimActivationKind::Force;
    }
    return StartOrdinaryActivation(forced);
}

SimRequestId SimActivateUseCase::StartOrdinaryActivation(const SimActivateCommand &command)
{
    return Start(command, Route::ORDINARY);
}

/**
 * @brief Counts both routes through synchronous completion so Stop cannot drain a returning frame.
 * @param[in] command Original slot, kind and completion route.
 * @param[in] route Entry selected by the caller, independent of the command kind.
 * @return Identity of this request, including synchronous rejection.
 */
SimRequestId SimActivateUseCase::Start(const SimActivateCommand &command, Route route)
{
    SimRequestId request;
    bool stopped;
    {
        // Count the start frame through inline completion and the return of the runtime call.
        std::lock_guard<std::mutex> guard(simRequestsMutex_);
        ++simStarting_;
        stopped = simStopped_;
        // CoreManagerInner also goes through Manager. Its notification plan is independent of public entry.
        request = simRuntimeOperationStore_.Begin(command.simOrigin_, command.simCompletion_);
    }
    const auto code = stopped ? simEnvironment_.simErrors_.simUnavailable_ : Prepare(command, request, route);
    if (code != 0) {
        Complete(request, code, nullptr);
    }
    std::lock_guard<std::mutex> guard(simRequestsMutex_);
    --simStarting_;
    return request;
}

/**
 * @brief Qualifies the account and reserves progress before either route can publish effects.
 * @param[in] command Original entry facts, borrowed for the call.
 * @param[in] request Owner-issued correlation.
 * @param[in] route Selects the ordinary device path or satellite account-only path.
 * @return Zero when the result path owns completion, otherwise the immediate legacy failure.
 */
int32_t SimActivateUseCase::Prepare(const SimActivateCommand &command, SimRequestId request, Route route)
{
    const auto slot = command.simOrigin_.simSlot_;
    const auto &errors = simEnvironment_.simErrors_;
    const bool satellite = route == Route::SATELLITE;
    const bool force = command.simKind_ == (satellite ? SimActivationKind::SatelliteForce : SimActivationKind::Force);
    if (!force && command.simKind_ != (satellite ? SimActivationKind::Satellite : SimActivationKind::Ordinary)) {
        return errors.simInvalidArgument_;
    }
    // Public callers have passed the Core capability gate. The preference precedes Manager slot validation.
    if (!satellite && command.simFromPublicEntry_ && !force) {
        simAssignmentService_.AcceptEntryPrimaryPreference(true);
    }
    if (!simEnvironment_.simReadPresence_ || (!satellite && !simEnvironment_.simSampleDeviceEnd_)) {
        return errors.simUnavailable_;
    }
    if (!simEnvironment_.simCatalog_.Find(slot)) {
        // Both public routes validate in Manager. Internal force enters Controller directly.
        return force ? errors.simNoCard_ : errors.simUnavailable_;
    }
    const auto presence = simEnvironment_.simReadPresence_(slot);
    if (!presence.simHasCard_ && (satellite || !presence.simIsEsim_)) {
        return errors.simNoCard_;
    }
    const auto target = simTopologyService_.ReadPrimaryTarget(slot);
    const auto session = simTopologyService_.ReadNumberSession(slot);
    if (!target || target->simBinding_.simSubscription_.simLegacySimId_ <= 0 || !session) {
        return errors.simInvalidArgument_;
    }
    const auto subscription = target->simBinding_.simSubscription_;
    const auto current = simTopologyService_.ReadAccount(subscription);
    const auto history = simTopologyService_.ReadAccount(subscription, SimAccountReadView::Historical);
    if (!current) {
        return errors.simInvalidArgument_;
    }
    const SimStepRef step {request, 1, 1};
    Pending pending {{step, *session, command.simEnable_}, *target, current->simFields_.simActive_,
        history ? std::make_optional(history->simFields_.simActive_) : std::nullopt, force, route};
    if (!BeginProgress(pending)) {
        return errors.simRefused_;
    }
    if (!satellite) {
        return Dispatch(pending);
    }
    RunSatellite(pending);
    return 0;
}

/**
 * @brief Excludes unfinished operations even after the user-visible progress flag clears.
 * @param[in] pending Original step, subscription, session and slot.
 * @return True when this step owns progress and may proceed outside the admission lock.
 */
bool SimActivateUseCase::BeginProgress(const Pending &pending)
{
    const auto &device = pending.simDevice_;
    const auto &binding = pending.simTarget_.simBinding_;
    // Serialize the conflict check with publication. Only local progress and request state are touched here.
    std::lock_guard<std::mutex> guard(simRequestsMutex_);
    for (const auto &entry : simOperations_) {
        const auto &held = entry.second.simPending_.simTarget_.simBinding_;
        if (held.simSlot_ == binding.simSlot_ || held.simSubscription_ == binding.simSubscription_) {
            return false;
        }
    }
    const auto transition = simTopologyService_.PrepareActivationProgress(
        {device.simStep_, binding.simSlot_, device.simSession_, binding.simSubscription_, true});
    if (!transition || !simTopologyService_.BeginActivationProgress(*transition)) {
        return false;
    }
    if (pending.simRoute_ == Route::SATELLITE) {
        // Reserve the original write through reentrant effects without registering a fictitious device step.
        const auto &step = device.simStep_;
        if (!simRuntimeOperationStore_.AdvanceStep({step.simRequest_, 0, 0}, step.simStep_, step.simAttempt_,
            std::nullopt)) {
            constexpr bool finished = false;
            simTopologyService_.AcceptActivationProgress(step, device.simSession_, finished);
            return false;
        }
        auto &operation = simOperations_.emplace(step.simRequest_, Operation {pending}).first->second;
        operation.simProcessing_ = true;
    }
    return true;
}

/**
 * @brief Waits for Primary and acquires the ordinary conflict lease before device submission.
 * @param[in,out] pending Qualified account with visible progress reserved.
 * @return Zero after handing off completion, otherwise the pre-dispatch failure.
 */
int32_t SimActivateUseCase::Dispatch(Pending &pending)
{
    const auto &device = pending.simDevice_;
    const auto &binding = pending.simTarget_.simBinding_;
    const auto refused = simEnvironment_.simErrors_.simRefused_;
    const auto wait = simAssignmentService_.WaitForLegacyPrimaryBeforeActivation(binding.simSlot_);
    const auto &domain = simEnvironment_.simCatalog_.Find(binding.simSlot_)->simRadioDomain_;
    if (!domain || domain->simKey_.empty() || wait.simPrimaryStillInProgress_ || !Current(pending)) {
        ClearProgress(pending);
        return refused;
    }
    pending.simLease_ = simAssignmentService_.AdmitActivationBeforeDevice({device.simStep_, device.simSession_});
    if (!pending.simLease_ || !(pending.simLease_->simOwner_ == device.simStep_)) {
        // A foreign step grants no authority to send, release or transfer its lease.
        ClearProgress(pending);
        return refused;
    }
    // Keep the returned lease intact. Any failure after acquisition must settle this step as not sent.
    const auto &lease = *pending.simLease_;
    const bool canSend = lease.simToken_ != 0 && lease.simDomain_.simKey_ == domain->simKey_ &&
        lease.simSentSession_ == device.simSession_ && Current(pending);
    // Publish the original step and session before allowing even an inline reply.
    const auto request = device.simStep_.simRequest_;
    {
        std::lock_guard<std::mutex> guard(simRequestsMutex_);
        simRuntimeOperationStore_.AdvanceStep({request, 0, 0}, device.simStep_.simStep_,
            device.simStep_.simAttempt_, device.simSession_);
        auto &operation = simOperations_.emplace(request, Operation {pending}).first->second;
        if (!canSend) {
            operation.simKnown_ = SimEffectKnowledge::NotSent;
        }
    }
    if (canSend) {
        simRuntimePort_.SetOrdinarySimActive(device);
    } else {
        AcceptDeviceResult({device.simStep_, device.simSession_, SimEffectKnowledge::NotSent, refused});
    }
    return 0;
}

/**
 * @brief Rechecks the captured relation and accepted card source after an external call.
 * @param[in] pending Snapshot from before the Primary wait.
 * @return False when the slot changed binding or session.
 */
bool SimActivateUseCase::Current(const Pending &pending) const
{
    bool matches = false;
    // Read all three facts under the same commit lock. The callback cannot escape this call.
    simTopologyService_.WithCurrentDefaultDataTarget(pending.simTarget_, [this, &pending, &matches] {
        const auto &binding = pending.simTarget_.simBinding_;
        const auto current = simTopologyService_.ReadAccount(binding.simSubscription_);
        matches = current && current->simFields_.simActive_ == pending.simCurrentRevision_ &&
            simTopologyService_.ReadNumberSession(binding.simSlot_) == pending.simDevice_.simSession_;
    });
    return matches;
}

/**
 * @brief Commits Current first and then Historical at each legacy cache node.
 * @param[in,out] pending Advances only the accepted revisions for the second pass.
 * @return Zero on acceptance, the missing-row error after a partial write, or refusal for stale data.
 */
int32_t SimActivateUseCase::Project(Pending &pending)
{
    const auto &errors = simEnvironment_.simErrors_;
    int32_t code = errors.simRefused_;
    // The existing inactive-capable relation guard holds the topology commit lock. The synchronous
    // callback borrows only this stack and performs local Account updates, never hooks or I/O.
    simTopologyService_.WithCurrentDefaultDataTarget(pending.simTarget_, [this, &pending, &code, &errors] {
        const auto &binding = pending.simTarget_.simBinding_;
        const auto &device = pending.simDevice_;
        if (!(simTopologyService_.ReadNumberSession(binding.simSlot_) == device.simSession_)) {
            return;
        }
        if (simTopologyService_.AcceptActivationProjection(binding.simSubscription_, SimAccountReadView::Current,
            pending.simCurrentRevision_, device.simEnable_) != SimAccountAcceptance::Accepted) {
            return;
        }
        ++pending.simCurrentRevision_;
        const auto history = simTopologyService_.ReadAccount(binding.simSubscription_, SimAccountReadView::Historical);
        if (!history) {
            code = errors.simMissingHistory_;
            return;
        }
        if (pending.simHistoryRevision_ && simTopologyService_.AcceptActivationProjection(binding.simSubscription_,
            SimAccountReadView::Historical, *pending.simHistoryRevision_, device.simEnable_) ==
            SimAccountAcceptance::Accepted) {
            ++*pending.simHistoryRevision_;
            code = 0;
        }
    });
    return code;
}

/**
 * @brief Writes only active, before satellite projection or after the first ordinary hook.
 * @param[in,out] pending Retains the account reservation if the original call is unfinished.
 * @return Zero for a confirmed write, or a legacy write or stale-target error.
 */
int32_t SimActivateUseCase::PersistActive(Pending &pending)
{
    const auto &errors = simEnvironment_.simErrors_;
    const auto subscription = pending.simTarget_.simBinding_.simSubscription_;
    if (!Current(pending)) {
        return errors.simRefused_;
    }
    if (!simEnvironment_.simStore_) {
        return errors.simUnavailable_;
    }
    const auto stored = simEnvironment_.simStore_->WriteActiveProjection({subscription, pending.simDevice_.simEnable_});
    pending.simStorePending_ = !stored.simCallFinished_;
    if (stored.simLegacyResult_ == -1 || !stored.simWriteConfirmed_) {
        return errors.simDatabaseFailure_;
    }
    return pending.simStorePending_ ? errors.simDatabaseFailure_ : 0;
}

/**
 * @brief Clears only the original progress flag, independently of conflict ownership.
 * @param[in,out] pending Activation whose visible progress is ending.
 */
void SimActivateUseCase::ClearProgress(Pending &pending)
{
    if (pending.simProgressCleared_) {
        return;
    }
    pending.simProgressCleared_ = true;
    const auto &device = pending.simDevice_;
    constexpr bool finished = false;
    simTopologyService_.AcceptActivationProgress(device.simStep_, device.simSession_, finished);
}

/**
 * @brief Preserves the two ordinary substate hooks and the single force hook.
 * @param[in,out] pending Original account and evolving cache and storage evidence.
 * @return Legacy result. Previously accepted effects survive every later failure.
 */
int32_t SimActivateUseCase::ApplyDeviceSuccess(Pending &pending)
{
    const auto slot = pending.simTarget_.simBinding_.simSlot_;
    const auto enabled = pending.simDevice_.simEnable_;
    const auto refused = simEnvironment_.simErrors_.simRefused_;
    if (!Current(pending)) {
        return refused;
    }
    if (pending.simForce_) {
        simHooks_.ApplyLegacySubStateHook(slot, enabled);
        ClearProgress(pending);
    } else {
        auto code = Project(pending);
        if (code != 0) {
            return code;
        }
        simHooks_.ApplyLegacySubStateHook(slot, enabled);
        ClearProgress(pending);
        code = PersistActive(pending);
        if (code != 0) {
            return code;
        }
        // Recheck after the lock-external Provider call. It may have replaced either view.
        code = Project(pending);
        if (code != 0) {
            return code;
        }
        simHooks_.ApplyLegacySubStateHook(slot, enabled);
        if (!Current(pending)) {
            return refused;
        }
        simAssignmentService_.RecheckPrimaryAfterAccountChange({slot, true});
    }
    if (!Current(pending)) {
        return refused;
    }
    simHooks_.ApplyLegacyActiveCompleteHook(slot, enabled);
    return Current(pending) ? 0 : refused;
}

/**
 * @brief Uses separate runtime end proof to settle the Assignment lease.
 * @param[in,out] pending Retains the lease until Assignment acknowledges its release.
 * @param[in] effect Knowledge for this device step only.
 * @param[in] allowTransfer Only the first pass may call the potentially reentrant transfer port.
 */
void SimActivateUseCase::SettleConflict(Pending &pending, SimEffectKnowledge effect, bool allowTransfer)
{
    const SimActivationConflictEndEvidence evidence {effect, pending.simEndProven_};
    if (MayReleaseActivationConflict(evidence) &&
        simAssignmentService_.ReleaseActivationConflict(*pending.simLease_, evidence)) {
        pending.simLease_.reset();
    } else if (allowTransfer && !pending.simTransferred_) {
        pending.simTransferred_ =
            simAssignmentService_.TransferActivationConflictToReconciliation(*pending.simLease_, effect);
    }
}

/**
 * @brief Claims the reply once before invoking reentrant notifications or completion.
 * @param[in] request Issued operation.
 * @param[in] code Original legacy result.
 * @param[in] pending Borrowed device context, absent on pre-dispatch rejection.
 */
void SimActivateUseCase::Complete(SimRequestId request, int32_t code, const Pending *pending)
{
    SimCompletionPlan plan;
    {
        // Keep unresolved evidence addressable while delivering the caller's final answer.
        std::lock_guard<std::mutex> guard(simRequestsMutex_);
        const bool unresolved = pending && (pending->simLease_ || pending->simStorePending_);
        simRuntimeOperationStore_.MarkTerminal(request, unresolved ? SimTerminalState::NeedsReconciliation :
            (code == 0 ? SimTerminalState::Succeeded : SimTerminalState::Failed));
        if (!simRuntimeOperationStore_.ClaimCompletion(request)) {
            return;
        }
        plan = simRuntimeOperationStore_.Read(request)->simContext_.simCompletion_;
        if (!pending) {
            simRuntimeOperationStore_.RetireAfterEvidenceRetention(request);
        }
    }
    // Satellite success delivers only the account event. The completion port must never duplicate it.
    const bool notify = code == 0 && pending && !pending->simForce_ && plan.simAccountNotificationOnWholeSuccess_;
    plan.simAccountNotificationOnWholeSuccess_ = false;
    const bool satellite = pending && pending->simRoute_ == Route::SATELLITE;
    if (notify && simEnvironment_.simNotifyAccounts_ && (satellite || simEnvironment_.simNotifyActive_)) {
        simEnvironment_.simNotifyAccounts_();
        if (!satellite && Current(*pending)) {
            simEnvironment_.simNotifyActive_(pending->simTarget_.simBinding_.simSlot_, pending->simDevice_.simEnable_);
        }
    }
    simCompletionPort_.CompleteLegacyInt(plan, code);
}

/**
 * @brief Grants exclusive processing and separates effect advances from duplicate end hints.
 * @param[in] result Original device identity, effect and caller result.
 * @param[out] late True if only settlement is still allowed on the returned operation.
 * @return A working copy for the callback, or no value for foreign, contradictory or coalesced results.
 */
std::optional<SimActivateUseCase::Pending> SimActivateUseCase::ClaimResult(
    const SimActivationDeviceResult &result, bool &late)
{
    const auto request = result.simStep_.simRequest_;
    // Only one callback can drive effects. Preserve a definitive late result racing the first delivery.
    std::lock_guard<std::mutex> guard(simRequestsMutex_);
    const auto entry = simOperations_.find(request);
    if (entry == simOperations_.end()) {
        return std::nullopt;
    }
    auto &operation = entry->second;
    const auto &device = operation.simPending_.simDevice_;
    if (!(device.simStep_ == result.simStep_) || !(device.simSession_ == result.simSentSession_) ||
        !operation.simPending_.simLease_) {
        return std::nullopt;
    }
    if (operation.simKnown_ != SimEffectKnowledge::Unknown && operation.simKnown_ != result.simEffect_) {
        return std::nullopt;
    }
    operation.simKnown_ = result.simEffect_;
    if (operation.simProcessing_) {
        operation.simReplyPending_ = true;
        return std::nullopt;
    }
    late = operation.simCompleted_;
    if (!late && simRuntimeOperationStore_.AcceptResult(result.simStep_, result.simEffect_) !=
        SimRuntimeOperationStore::ResultAdmission::Accepted) {
        return std::nullopt;
    }
    operation.simProcessing_ = true;
    return operation.simPending_;
}

void SimActivateUseCase::AcceptDeviceResult(const SimActivationDeviceResult &result)
{
    bool late = false;
    auto pending = ClaimResult(result, late);
    if (!pending) {
        return;
    }
    // Release the state lock before any external effects. Late results can only settle the original lease.
    if (late) {
        Finish(*pending, result.simEffect_);
        return;
    }
    int32_t code = result.simLegacyResult_;
    if (code == 0 && result.simEffect_ == SimEffectKnowledge::ConfirmedApplied) {
        code = ApplyDeviceSuccess(*pending);
    } else {
        if (code == 0) {
            code = simEnvironment_.simErrors_.simRadioFailure_;
        }
        if (code == simEnvironment_.simErrors_.simRadioFailure_ && simEnvironment_.simReportRadioFault_) {
            simEnvironment_.simReportRadioFault_(pending->simTarget_.simBinding_.simSlot_);
        }
    }
    ClearProgress(*pending);
    Complete(result.simStep_.simRequest_, code, &*pending);
    Finish(*pending, result.simEffect_);
}

/**
 * @brief Settles only the original lease, including evidence received during callback delivery.
 * @param[in,out] pending Private copy owned by the active callback.
 * @param[in] effect Device knowledge for this step.
 * @note Duplicate replies may race any sample. Only a new effect or end publication restarts
 *       verification. All port calls run outside the lock and unresolved leases remain isolated.
 */
void SimActivateUseCase::Finish(Pending &pending, SimEffectKnowledge effect)
{
    const auto &step = pending.simDevice_.simStep_;
    bool allowTransfer = true;
    bool verifyingDuplicate = false;
    bool publicationSeen = false;
    for (;;) {
        std::optional<SimActivationEndSample> sample;
        pending.simEndProven_ = pending.simEndProven_ || effect == SimEffectKnowledge::NotSent;
        if (!pending.simEndProven_) {
            sample = simEnvironment_.simSampleDeviceEnd_(pending.simDevice_);
            pending.simEndProven_ = sample->simEnded_;
        }
        SettleConflict(pending, effect, allowTransfer);
        std::lock_guard<std::mutex> guard(simRequestsMutex_);
        auto entry = simOperations_.find(step.simRequest_);
        auto &operation = entry->second;
        if (operation.simCompleted_) {
            simRuntimeOperationStore_.AcceptLateEvidence(step, effect);
        }
        operation.simCompleted_ = true;
        if (!pending.simLease_ && !pending.simStorePending_) {
            simRuntimeOperationStore_.RetireAfterEvidenceRetention(step.simRequest_, true);
            simOperations_.erase(entry);
            return;
        }
        // Check the live publication under the same lock used by ClaimResult. A racing end is
        // either visible here or delivered to the next driver after we publish the working copy.
        const bool published = !pending.simEndProven_ && sample && !publicationSeen &&
            sample->simPublished_.get().load(std::memory_order_acquire);
        const bool advanced = operation.simKnown_ != effect;
        const bool signalled = std::exchange(operation.simReplyPending_, false);
        // Recheck the handoff and verify an interrupted observation once. Repeated callbacks on
        // any thread cannot renew verification. Both the effect and publication advance at most once.
        const bool recheck = signalled && !pending.simEndProven_ && !verifyingDuplicate;
        if (pending.simLease_ && (advanced || published || recheck)) {
            publicationSeen = publicationSeen || published;
            verifyingDuplicate = !allowTransfer && !advanced;
            allowTransfer = false;
            effect = operation.simKnown_;
            continue;
        }
        operation.simPending_ = pending;
        operation.simProcessing_ = false;
        return;
    }
}

bool SimActivateUseCase::ConfirmStoreEnd(SimStepRef step, SimSubscriptionId subscription)
{
    // Store end never releases a device obligation and never causes a replay.
    std::lock_guard<std::mutex> guard(simRequestsMutex_);
    const auto entry = simOperations_.find(step.simRequest_);
    if (entry == simOperations_.end() || entry->second.simProcessing_) {
        return false;
    }
    auto &pending = entry->second.simPending_;
    if (!pending.simStorePending_ || !(pending.simDevice_.simStep_ == step) ||
        !(pending.simTarget_.simBinding_.simSubscription_ == subscription)) {
        return false;
    }
    pending.simStorePending_ = false;
    if (!pending.simLease_) {
        simRuntimeOperationStore_.RetireAfterEvidenceRetention(step.simRequest_, true);
        simOperations_.erase(entry);
    }
    return true;
}

bool SimActivateUseCase::StopAndDrain()
{
    // Serialize the ingress seal and snapshot with start frames and completion retirement.
    std::lock_guard<std::mutex> guard(simRequestsMutex_);
    simStopped_ = true;
    return simStarting_ == 0 && simOperations_.empty();
}
} // namespace OHOS::Telephony::MultiSim
