/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0 (the "License");
 */
#include "infrastructure/assembly/primary_host_lifecycle.h"

#include <tuple>

namespace OHOS::Telephony::MultiSim {
SimPrimaryHostLifecycle::SimPrimaryHostLifecycle(const std::shared_ptr<SimAssignmentService> &assignment,
    SimResourceRadioRuntime &radio, SimRetrySchedulerPort &scheduler,
    const std::shared_ptr<SimRadioOwnerDispatchPort> &ownerDispatch)
    : simAssignmentService_(assignment),
      simRadioRuntime_(radio),
      simRetrySchedulerPort_(scheduler),
      simLifecycleOwnerDispatchPort_(ownerDispatch),
      simLifecycleState_(std::make_shared<State>())
{}

/**
 * @brief Advances Stop/Drain once and latches the stopped state only after a drained observation.
 * @return Current result; repeated calls after a successful stop are idempotent.
 */
SimPrimaryHostLifecycle::DrainResult SimPrimaryHostLifecycle::StopAcceptingAndDrain()
{
    {
        std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
        if (simLifecycleState_->simStopped_) {
            return DrainResult::Drained;
        }
    }
    const auto observation = ObserveClose(SchedulerSeal::NOW);
    if (observation.simResult_ == DrainResult::Drained) {
        std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
        simLifecycleState_->simStopped_ = true;
    }
    return observation.simResult_;
}

bool SimPrimaryHostLifecycle::CloseObservation::SameActivity(const CloseObservation &other) const
{
    return simRadioOwnerActivity_ == other.simRadioOwnerActivity_ &&
        std::tie(simScheduler_.simScheduled_, simScheduler_.simDelivered_, simScheduler_.simCancelled_,
            simScheduler_.simRejected_) ==
        std::tie(other.simScheduler_.simScheduled_, other.simScheduler_.simDelivered_,
            other.simScheduler_.simCancelled_, other.simScheduler_.simRejected_);
}

/**
 * @brief Seals the sources of new Primary work, then reports what earlier work still owes.
 *
 * The order is fixed. New work is refused first. The last seal then runs on the Radio owner thread, behind the results
 * that were queued there before. Only after both can a zero counter mean that nothing will arrive any more.
 *
 * A caller that already waits for the device keeps its wait, as in Legacy. The scheduler then stays open until a later
 * observation finds no such caller. Nothing else can use it: Assignment schedules no work once it is stopping, and the
 * Owner seal cancels what Assignment had scheduled before.
 *
 * No lock is held while the scheduler, the Radio runtime or the dispatcher is called. An incomplete step is repeated
 * by the next observation.
 */
SimPrimaryHostLifecycle::CloseObservation SimPrimaryHostLifecycle::ObserveClose(SchedulerSeal schedulerSeal)
{
    if (!SealGates(schedulerSeal) || !PostOwnerSeal()) {
        return {DrainResult::CallbacksStillInFlight};
    }
    {
        std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
        if (!simLifecycleState_->simSealsComplete_) {
            return {DrainResult::CallbacksStillInFlight};
        }
    }
    return ObserveRemainingWork(schedulerSeal);
}

bool SimPrimaryHostLifecycle::SealGates(SchedulerSeal schedulerSeal)
{
    const bool schedulerStaysOpen = schedulerSeal == SchedulerSeal::AFTER_CALLER_WAIT;
    bool schedulerSealed = false;
    {
        std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
        if (simLifecycleState_->simGatesSealed_ || simLifecycleState_->simGateSealStarted_) {
            return simLifecycleState_->simGatesSealed_;
        }
        simLifecycleState_->simGateSealStarted_ = true;
        schedulerSealed = simLifecycleState_->simSchedulerSealed_;
    }
    // Follow the direction of the work: Assignment starts a switch, the scheduler repeats it, Radio sends it. Each
    // gate closes only after the one that feeds it. A scheduler that has confirmed its stop is not asked again.
    const auto assignment = simAssignmentService_.lock();
    if (assignment) {
        assignment->RequestStopAccepting();
        schedulerSealed = schedulerSealed ||
            (!schedulerStaysOpen && simRetrySchedulerPort_.StopAcceptingAndCancel());
    }
    const bool sealed = assignment && (schedulerSealed || schedulerStaysOpen) &&
        simRadioRuntime_.StopAcceptingAndObserveCloseGate().has_value();
    std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
    simLifecycleState_->simSchedulerSealed_ = schedulerSealed;
    simLifecycleState_->simGateSealStarted_ = false;
    simLifecycleState_->simGatesSealed_ = sealed && schedulerSealed;
    return sealed;
}

bool SimPrimaryHostLifecycle::PostOwnerSeal()
{
    const auto state = simLifecycleState_;
    {
        std::lock_guard<std::mutex> guard(state->simMutex_);
        if (state->simClosePosted_ || state->simSealsComplete_) {
            return true;
        }
        state->simClosePosted_ = true;
    }
    const auto dispatch = simLifecycleOwnerDispatchPort_.lock();
    const auto assignment = simAssignmentService_.lock();
    // The closure owns the callback dependencies only until this posted task executes.
    if (dispatch && assignment &&
        dispatch->PostRadioOwnerTask([assignment, state] { SealOnOwnerThread(*assignment, *state); })
            .ConfirmedQueued()) {
        return true;
    }
    // A task that the dispatcher did not confirm can still run. Allow another attempt only if it has not started.
    std::lock_guard<std::mutex> guard(state->simMutex_);
    if (!state->simOwnerSealRunning_ && !state->simSealsComplete_) {
        state->simClosePosted_ = false;
    }
    return false;
}

void SimPrimaryHostLifecycle::SealOnOwnerThread(SimAssignmentService &assignment, State &state)
{
    {
        std::lock_guard<std::mutex> guard(state.simMutex_);
        if (state.simSealsComplete_ || state.simOwnerSealRunning_) {
            return;
        }
        state.simOwnerSealRunning_ = true;
    }
    const bool complete = assignment.StopAcceptingAndObserveScheduledRetries().simCancellationAcknowledged_;
    std::lock_guard<std::mutex> guard(state.simMutex_);
    state.simOwnerSealRunning_ = false;
    state.simSealsComplete_ = complete;
    if (!complete) {
        state.simClosePosted_ = false;
    }
}

SimPrimaryHostLifecycle::CloseObservation SimPrimaryHostLifecycle::ObserveRemainingWork(
    SchedulerSeal schedulerSeal) const
{
    uint64_t radioOwnerActivity = 0;
    if (!simRadioRuntime_.OwnerCallbacksDrained(&radioOwnerActivity)) {
        return {DrainResult::CallbacksStillInFlight};
    }
    const auto scheduler = simRetrySchedulerPort_.Audit();
    if (schedulerSeal == SchedulerSeal::AFTER_CALLER_WAIT) {
        // The caller waits for the device, so its command is what this stop still depends on.
        return {DrainResult::DeviceEffectsUnresolved, scheduler};
    }
    if (scheduler.simAccepting_ || scheduler.simPending_ != 0 || scheduler.simRunning_ != 0) {
        return {DrainResult::CallbacksStillInFlight, scheduler};
    }
    const auto assignment = simAssignmentService_.lock();
    if (!assignment || !simRadioRuntime_.DeviceResourcesDrained()) {
        return {DrainResult::DeviceEffectsUnresolved, scheduler};
    }
    const auto effects = assignment->ReadPrimaryCloseEffects();
    if (effects.simDevice_) {
        return {DrainResult::DeviceEffectsUnresolved, scheduler};
    }
    if (effects.HasBusinessEffects() || simRadioRuntime_.HasCompletedProtocolReceipts()) {
        return {DrainResult::BusinessEffectsUnresolved, scheduler};
    }
    return {DrainResult::Drained, scheduler, radioOwnerActivity};
}

bool SimPrimaryHostLifecycle::IsStopped() const
{
    std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
    return simLifecycleState_->simStopped_;
}
} // namespace OHOS::Telephony::MultiSim
