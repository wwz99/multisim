/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0 (the "License");
 */
#ifndef OHOS_TELEPHONY_MULTISIM_ASSEMBLY_PRIMARY_HOST_LIFECYCLE_H
#define OHOS_TELEPHONY_MULTISIM_ASSEMBLY_PRIMARY_HOST_LIFECYCLE_H

#include <mutex>
#include "device/resource/resource_radio_runtime.h"
#include "infrastructure/request/runtime_operation_store.h"
#include "role_assignment/assignment_service.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Coordinates Stop and Drain for the assembled Primary Assignment/Radio slice.
 *
 * It seals Assignment, retry scheduling, and Radio admission; posts the final Owner seal onto the Radio owner
 * dispatcher; and observes callbacks, tasks, device resources, and unresolved business effects. It does not own Core,
 * shared RIL, a public Manager API, or physical device shutdown.
 *
 * The last seal runs as a task on the Radio owner thread. Results that were queued there earlier are then processed
 * before it, so the request that a result belongs to is still present when the result arrives.
 */
class SimPrimaryHostLifecycle final {
public:
    /** @brief Distinguishes callback work, device uncertainty, and business reconciliation from full drain. */
    enum class DrainResult { Drained, CallbacksStillInFlight, DeviceEffectsUnresolved, BusinessEffectsUnresolved };
    /**
     * @brief Borrows the Assignment, Radio, retry scheduler, and Owner dispatch dependencies.
     * @note Weak references are retained for asynchronous lifecycle callbacks so completion cannot unconditionally
     *       keep an obsolete Assignment/dispatcher alive. The Radio and scheduler references must outlive this object.
     */
    SimPrimaryHostLifecycle(const std::shared_ptr<SimAssignmentService> &assignment, SimResourceRadioRuntime &radio,
        SimRetrySchedulerPort &scheduler, const std::shared_ptr<SimRadioOwnerDispatchPort> &ownerDispatch);
    /**
     * @brief Observes one Stop/Drain attempt and records the stopped state only after full drain.
     * @return Current drain classification; idempotent after `Drained`.
     */
    DrainResult StopAcceptingAndDrain();
    /** @return True only after a close observation has proven the Primary slice drained. */
    bool IsStopped() const;
private:
    friend class SimModule;
    /** @brief When a close observation seals the retry scheduler. */
    enum class SchedulerSeal {
        /** No caller needs the scheduler any more. */
        NOW,
        /** A caller still waits, and only the scheduler can end that wait. A later observation seals the scheduler. */
        AFTER_CALLER_WAIT
    };
    /**
     * @brief Immutable snapshot used by SimModule to reject a close observation that raced with Owner activity.
     */
    struct CloseObservation {
        DrainResult simResult_;
        SimRetrySchedulerAudit simScheduler_ {};
        uint64_t simRadioOwnerActivity_ {0};
        /** @return True when scheduler counters and Radio Owner activity are unchanged between observations. */
        bool SameActivity(const CloseObservation &other) const;
    };
    /** @brief Shared state captured by the Owner-seal task and protected by simMutex_. */
    struct State {
        std::mutex simMutex_; // Serializes seal-task state; no external callback or I/O is invoked while held.
        bool simSealsComplete_ {false}; // Assignment acknowledged scheduler/retry seal.
        bool simClosePosted_ {false}; // One Owner-close task reservation exists or has been admitted.
        bool simOwnerSealRunning_ {false}; // Owner-close callback currently executes.
        bool simGateSealStarted_ {false}; // One caller owns the synchronous gate-seal attempt.
        bool simSchedulerSealed_ {false}; // Retry scheduler stopped and cancellation was acknowledged.
        bool simGatesSealed_ {false}; // Assignment, scheduler, and Radio gates have all sealed.
        bool simStopped_ {false}; // Latched only after ObserveClose reports Drained.
    };
    /**
     * @brief Performs the multi-stage seal/observe sequence and returns one close snapshot.
     * @param[in] schedulerSeal Whether a caller still needs the scheduler.
     * @return Never `Drained` while the scheduler stays open for a caller.
     */
    CloseObservation ObserveClose(SchedulerSeal schedulerSeal);
    /**
     * @brief Closes Assignment, the retry scheduler and Radio to new work.
     * @param[in] schedulerSeal `AFTER_CALLER_WAIT` leaves the scheduler open and closes the other two.
     * @return Whether every gate that has to close now is closed.
     */
    bool SealGates(SchedulerSeal schedulerSeal);
    /**
     * @brief Reserves and posts the one Owner seal task.
     * @return False if the dispatcher did not take the task, so that the next observation posts it again.
     */
    bool PostOwnerSeal();
    /** @brief Runs on the Radio owner thread and cancels the retries that were scheduled before the gates closed. */
    static void SealOnOwnerThread(SimAssignmentService &assignment, State &state);
    /**
     * @brief Classifies the callbacks, device effects and business effects that are left after the seals.
     * @param[in] schedulerSeal `AFTER_CALLER_WAIT` reports the command of the waiting caller as unresolved.
     * @return Never `Drained` while a caller waits.
     */
    CloseObservation ObserveRemainingWork(SchedulerSeal schedulerSeal) const;

    std::weak_ptr<SimAssignmentService> simAssignmentService_;
    SimResourceRadioRuntime &simRadioRuntime_;
    SimRetrySchedulerPort &simRetrySchedulerPort_;
    std::weak_ptr<SimRadioOwnerDispatchPort> simLifecycleOwnerDispatchPort_;
    // Shared because the posted callback may outlive the lifecycle stack object until the task drains.
    std::shared_ptr<State> simLifecycleState_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSEMBLY_PRIMARY_HOST_LIFECYCLE_H
