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
    const auto observation = ObserveClose();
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
 * @brief Seals Primary work, posts one Owner close step, and observes remaining resources and effects.
 *
 * Locks cover only state transitions and are never held across scheduler, Radio, or dispatcher calls. The posted lambda
 * captures the Assignment and lifecycle `State` strongly, runs the Owner seal off the caller path, and retries posting
 * after rejection or unacknowledged cancellation. Two observations are used by SimModule to detect callbacks that enter
 * and finish between checks.
 */
SimPrimaryHostLifecycle::CloseObservation SimPrimaryHostLifecycle::ObserveClose()
{
    bool sealGates = false;
    bool sealScheduler = false;
    // A single close attempt owns gate sealing; concurrent attempts only report work still in flight.
    {
        std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
        if (simLifecycleState_->simGateSealStarted_) {
            return {DrainResult::CallbacksStillInFlight};
        }
        if (!simLifecycleState_->simGatesSealed_) {
            simLifecycleState_->simGateSealStarted_ = true;
            sealGates = true;
            sealScheduler = !simLifecycleState_->simSchedulerSealed_;
        }
    }
    if (sealGates) {
        bool sealed = false;
        if (const auto assignment = simAssignmentService_.lock()) {
            assignment->RequestStopAccepting();
            bool schedulerSealed = !sealScheduler;
            if (sealScheduler) {
                if (simRetrySchedulerPort_.StopAcceptingAndCancel()) {
                    std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
                    simLifecycleState_->simSchedulerSealed_ = true;
                    schedulerSealed = true;
                }
            }
            if (schedulerSealed) {
                sealed = simRadioRuntime_.StopAcceptingAndObserveCloseGate().has_value();
            }
        }
        std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
        simLifecycleState_->simGateSealStarted_ = false;
        simLifecycleState_->simGatesSealed_ = sealed;
        if (!sealed) {
            return {DrainResult::CallbacksStillInFlight};
        }
    }

    bool postClose = false;
    // Reserve the one asynchronous Owner-close task before releasing the state lock.
    {
        std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
        if (!simLifecycleState_->simClosePosted_ && !simLifecycleState_->simSealsComplete_) {
            simLifecycleState_->simClosePosted_ = true;
            postClose = true;
        }
    }
    if (postClose) {
        const auto dispatch = simLifecycleOwnerDispatchPort_.lock();
        const auto assignment = simAssignmentService_.lock();
        const auto state = simLifecycleState_;
        bool posted = false;
        if (dispatch && assignment) {
            // The closure owns the callback dependencies only until this posted task executes.
            const auto submitted = dispatch->PostRadioOwnerTask([assignment, state] {
                {
                    std::lock_guard<std::mutex> guard(state->simMutex_);
                    if (state->simSealsComplete_ || state->simOwnerSealRunning_) {
                        return;
                    }
                    state->simOwnerSealRunning_ = true;
                }
                const bool complete =
                    assignment->StopAcceptingAndObserveScheduledRetries().simCancellationAcknowledged_;
                std::lock_guard<std::mutex> guard(state->simMutex_);
                state->simOwnerSealRunning_ = false;
                state->simSealsComplete_ = complete;
                if (!complete) {
                    state->simClosePosted_ = false;
                }
            });
            posted = submitted.ConfirmedQueued();
        }
        if (!posted) {
            std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
            if (!simLifecycleState_->simOwnerSealRunning_ && !simLifecycleState_->simSealsComplete_) {
                simLifecycleState_->simClosePosted_ = false;
            }
            return {DrainResult::CallbacksStillInFlight};
        }
    }
    {
        std::lock_guard<std::mutex> guard(simLifecycleState_->simMutex_);
        if (!simLifecycleState_->simGatesSealed_ || !simLifecycleState_->simSealsComplete_) {
            return {DrainResult::CallbacksStillInFlight};
        }
    }
    uint64_t radioOwnerActivity = 0;
    if (!simRadioRuntime_.OwnerCallbacksDrained(&radioOwnerActivity)) {
        return {DrainResult::CallbacksStillInFlight};
    }
    const auto scheduler = simRetrySchedulerPort_.Audit();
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
