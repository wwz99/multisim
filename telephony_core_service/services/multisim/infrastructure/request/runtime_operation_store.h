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

#ifndef OHOS_TELEPHONY_MULTISIM_FOUNDATION_ORCHESTRATION_RUNTIME_OPERATION_STORE_H
#define OHOS_TELEPHONY_MULTISIM_FOUNDATION_ORCHESTRATION_RUNTIME_OPERATION_STORE_H

#include <map>
#include <memory>
#include <optional>
#include <utility>
#include "infrastructure/request/request_context.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Describes one immutable retry event scheduled by a retry-capable Owner.
 */
struct SimScheduledRetryEvent {
    /** @brief Distinguishes ordinary retry from a protocol deadline callback. */
    enum class Purpose { Retry, ProtocolDeadline };
    SimRequestId simRequest_;
    uint64_t simScheduleGeneration_;
    uint32_t simAttempt_;
    Purpose simPurpose_ {Purpose::Retry};
};
/** @brief Snapshots scheduler admission, queue, delivery, cancellation, and execution counters. */
struct SimRetrySchedulerAudit {
    uint64_t simScheduled_ {0};
    uint64_t simDelivered_ {0};
    uint64_t simCancelled_ {0};
    uint64_t simRejected_ {0};
    size_t simPending_ {0};
    size_t simRunning_ {0};
    bool simAccepting_ {true};
};
/** @brief Receives retry events previously admitted for an Owner. */
class SimScheduledRetrySink {
public:
    virtual ~SimScheduledRetrySink() = default;
    /**
     * @brief Accepts a scheduled event if its owner and generation still match.
     * @param[in] event Original request, generation, attempt, and purpose captured at scheduling.
     * @return True when the Owner accepts the event.
     */
    virtual bool AcceptScheduledProtocolRetry(const SimScheduledRetryEvent &event) = 0;
};
/**
 * @brief Host-owned retry queue contract; business policy and operation identity remain with the Owner.
 *
 * The scheduler owns queueing, execution, cancellation, and drain. A weak sink avoids retaining an expired Owner;
 * the scheduler must treat lock failure as an obsolete event rather than reconstructing business state.
 */
class SimRetrySchedulerPort {
public:
    virtual ~SimRetrySchedulerPort() = default;
    /**
     * @brief Schedules an immutable retry event after the supplied delay.
     * @param[in] event Original operation identity and retry purpose.
     * @param[in] delayMilliseconds Delay in milliseconds.
     * @param[in] sink Weak owner sink; execution promotes it only for the callback access interval.
     * @return Scheduler task identity, or no value when admission is sealed or the event cannot be scheduled.
     */
    virtual std::optional<uint64_t> ScheduleRetry(const SimScheduledRetryEvent &event,
        uint64_t delayMilliseconds, const std::weak_ptr<SimScheduledRetrySink> &sink) = 0;
    /**
     * @brief Cancels one previously admitted scheduler task.
     * @param[in] schedulerTask Scheduler-issued task identity.
     * @return True when the cancellation is acknowledged by the scheduler.
     */
    virtual bool CancelRetry(uint64_t schedulerTask) = 0;
    /**
     * @brief Cancels retry work belonging to one module epoch and Owner.
     * @param[in] epoch Module generation used to isolate old work.
     * @param[in] owner Business Owner namespace to cancel.
     * @return True when cancellation was accepted.
     */
    virtual bool CancelAllForOwner(SimRuntimeEpoch epoch, SimRequestOwner owner) = 0;
    /**
     * @brief Seals new scheduler admissions and cancels pending work.
     * @return True when the scheduler accepts the stop request.
     */
    virtual bool StopAcceptingAndCancel() = 0;
    /** @return Snapshot of scheduler admission, pending/running work, and delivery/cancellation counters. */
    virtual SimRetrySchedulerAudit Audit() const = 0;
};
/**
 * @brief Remembers the original requests of one business Owner until their results and effects are settled.
 *
 * A legacy call can return before the device or the Store has answered, and the same answer can arrive twice or after a
 * timeout. The store keeps the identity of every request so that its Owner can tell these cases apart:
 * - Begin issues the identity and captures the original target and completion route.
 * - AdvanceStep and RecordSent name the step that is about to leave the module, before it is sent.
 * - AcceptResult admits the first result of exactly that step; duplicates and other steps are refused.
 * - ClaimCompletion lets one caller answer the original API, however many paths reach the end.
 * - AcceptLateEvidence settles a request that was answered while its effect was still unknown.
 *
 * Show-number writes, account metadata writes, role assignment and local card commands each hold a private instance.
 * The store keeps no account or role facts, schedules no retry, calls no port and is not a persistent log.
 *
 * @note Not internally synchronized: the Owner calls it inside its own short commit domain and never holds that domain
 *       across I/O. Identities are not recovered after a restart; the module epoch rejects older ones.
 */
class SimRuntimeOperationStore final {
public:
    /** @brief Classifies acceptance of evidence for the expected current request step. */
    enum class ResultAdmission { Accepted, Duplicate, WrongStep, AlreadyTerminal, UnknownRequest };
    /**
     * @brief Binds this store to one epoch and business Owner.
     * @param[in] epoch Module instance identity.
     * @param[in] owner Business namespace whose operations may be recorded here.
     */
    SimRuntimeOperationStore(SimRuntimeEpoch epoch, SimRequestOwner owner)
        : simRuntimeEpoch_(epoch),
          simRuntimeOwner_(owner)
    {}
    /** @return Runtime epoch that qualifies every request stored in this instance. */
    SimRuntimeEpoch ReadRuntimeEpoch() const { return simRuntimeEpoch_; }
    /**
     * @brief Creates an open operation at step zero and captures its original routing target.
     * @param[in] origin Original slot, application, or subscription target.
     * @param[in] completion Original legacy completion route and notification policy.
     * @param[in] parent Optional original step whose parent relationship is preserved for cross-Owner work.
     * @return Request identity qualified by this store's epoch and Owner.
     */
    SimRequestId Begin(SimResolvedTarget origin, SimCompletionPlan completion,
        std::optional<SimStepRef> parent = std::nullopt);
    /**
     * @brief Advances an open operation from the exact expected step.
     * @param[in] expected Current step and attempt.
     * @param[in] nextStep New step number, which must increase.
     * @param[in] attempt Attempt associated with the new step.
     * @param[in] sentSession Original session used by a card-device step, if any.
     * @return True when the expected step is still current and was advanced.
     */
    bool AdvanceStep(SimStepRef expected, uint32_t nextStep, uint32_t attempt,
        std::optional<SimSessionRef> sentSession);
    /**
     * @brief Advances a terminal operation awaiting reconciliation.
     * @param[in] expected Current terminal step.
     * @param[in] nextStep New reconciliation step.
     * @return True when the exact expected step is awaiting reconciliation and was advanced.
     */
    bool AdvanceReconciliationStep(SimStepRef expected, uint32_t nextStep)
    {
        return AdvanceStepAtTerminal(expected, nextStep, expected.simAttempt_, std::nullopt,
            SimTerminalState::NeedsReconciliation);
    }
    /** @brief Registers the original card session for an already-issued device step. */
    bool RecordSent(SimStepRef expected, const SimSessionRef &sentSession)
    { return RegisterDeviceStep(expected, sentSession); }
    /** @brief Marks the expected step as having issued a radio operation without a card session. */
    bool RecordRadioStep(SimStepRef expected)
    { return RegisterDeviceStep(expected, std::nullopt); }
    /**
     * @brief Reads a snapshot when the request belongs to this epoch and Owner.
     * @param[in] request Qualified request identity.
     * @return A copy of the operation, or no value for a stale, foreign, or retired request.
     */
    std::optional<SimRuntimeOperation> Read(SimRequestId request) const;
    /**
     * @brief Consumes primary evidence once for the exact current step.
     * @param[in] step Original step and attempt expected to produce the result.
     * @param[in] evidence Observed transport/device effect.
     * @return Admission classification; only `Accepted` mutates the current step.
     */
    ResultAdmission AcceptResult(SimStepRef step, SimEffectKnowledge evidence);
    /**
     * @brief Accepts one conclusive late result for a step awaiting reconciliation.
     * @param[in] step Original step whose initial effect remained unknown.
     * @param[in] evidence Conclusive late effect; `Unknown` is rejected.
     * @return True only once for a matching reconciliation step.
     */
    bool AcceptLateEvidence(SimStepRef step, SimEffectKnowledge evidence);
    /**
     * @brief Reads retained conclusive late evidence for one operation.
     * @return Evidence if retained, otherwise no value for missing, stale, or foreign requests.
     */
    std::optional<SimEffectKnowledge> ReadLateEvidence(SimRequestId request) const;
    /**
     * @brief Claims final completion for a terminal operation exactly once.
     * @return True when this caller acquired the completion responsibility.
     */
    bool ClaimCompletion(SimRequestId request);
    /**
     * @brief Claims an allowed early completion while the operation remains open.
     * @return True when this caller acquired the completion responsibility.
     */
    bool ClaimEarlyCompletion(SimRequestId request);
    /**
     * @brief Records the legacy wait termination without changing business terminal state.
     * @param[in] request Qualified request identity.
     * @param[in] reason Final wait state.
     */
    void EndWait(SimRequestId request, SimWaitState reason)
    {
        if (request.simEpoch_ != simRuntimeEpoch_ || request.simOwner_ != simRuntimeOwner_) {
            return;
        }
        const auto found = simRuntimeOperationStore_.find(request.simValue_);
        if (found != simRuntimeOperationStore_.end()) {
            found->second.simWait_ = reason;
        }
    }
    /** @brief Attempts to mark an operation terminal, ignoring a failed transition. */
    void MarkTerminal(SimRequestId request, SimTerminalState terminal) { (void)TryMarkTerminal(request, terminal); }
    /**
     * @brief Transitions an open operation to a terminal state or confirms an idempotent terminal state.
     * @return True for a successful transition or the same existing terminal state.
     */
    bool TryMarkTerminal(SimRequestId request, SimTerminalState terminal);
    /**
     * @brief Retires a terminal operation after its external effect is known or transport end is verified.
     * @param[in] request Qualified request identity.
     * @param[in] verifiedTransportEnd Whether the transport owner confirmed that no delayed evidence remains.
     */
    void RetireAfterEvidenceRetention(SimRequestId request, bool verifiedTransportEnd = false)
    {
        if (request.simEpoch_ != simRuntimeEpoch_ || request.simOwner_ != simRuntimeOwner_) {
            return;
        }
        const auto found = simRuntimeOperationStore_.find(request.simValue_);
        if (found != simRuntimeOperationStore_.end() && found->second.simTerminal_ != SimTerminalState::Open &&
            (verifiedTransportEnd || found->second.simDeviceEffect_ != SimEffectKnowledge::Unknown ||
             simLateEffects_.find(request.simValue_) != simLateEffects_.end())) {
            simStepConsumed_.erase(request.simValue_);
            simCompletionClaimed_.erase(request.simValue_);
            simLateEffects_.erase(request.simValue_);
            simRuntimeOperationStore_.erase(found);
        }
    }
private:
    /** @brief Advances an operation to a new step only from the specified terminal state. */
    bool AdvanceStepAtTerminal(SimStepRef expected, uint32_t nextStep, uint32_t attempt,
        std::optional<SimSessionRef> sentSession, SimTerminalState terminal);
    /** @brief Registers one device step while preserving the current request and step identity. */
    bool RegisterDeviceStep(SimStepRef expected, std::optional<SimSessionRef> sentSession)
    {
        const auto found = simRuntimeOperationStore_.find(expected.simRequest_.simValue_);
        if (expected.simRequest_.simEpoch_ != simRuntimeEpoch_ || expected.simRequest_.simOwner_ != simRuntimeOwner_ ||
            found == simRuntimeOperationStore_.end() || !(found->second.simContext_.simStep_ == expected) ||
            found->second.simTerminal_ != SimTerminalState::Open ||
            found->second.simContext_.simDeviceStepRegistered_) {
            return false;
        }
        found->second.simContext_.simSentSession_ = std::move(sentSession);
        found->second.simContext_.simDeviceStepRegistered_ = true;
        return true;
    }
    SimRuntimeEpoch simRuntimeEpoch_;
    SimRequestOwner simRuntimeOwner_;
    std::map<uint64_t, SimRuntimeOperation> simRuntimeOperationStore_;
    std::map<uint64_t, bool> simStepConsumed_;
    std::map<uint64_t, bool> simCompletionClaimed_;
    std::map<uint64_t, SimEffectKnowledge> simLateEffects_;
    uint64_t simNextRuntimeOperationId_ {1};
};

inline SimRequestId SimRuntimeOperationStore::Begin(SimResolvedTarget origin, SimCompletionPlan completion,
    std::optional<SimStepRef> parent)
{
    const SimRequestId request {simNextRuntimeOperationId_++, simRuntimeEpoch_, simRuntimeOwner_};
    simRuntimeOperationStore_[request.simValue_] = {{SimStepRef {request, 0, 0}, parent, std::move(origin),
                                                        std::nullopt, std::move(completion)},
        SimEffectKnowledge::NotSent, SimWaitState::Waiting, SimTerminalState::Open};
    return request;
}

inline bool SimRuntimeOperationStore::AdvanceStep(SimStepRef expected, uint32_t nextStep, uint32_t attempt,
    std::optional<SimSessionRef> sentSession)
{
    return AdvanceStepAtTerminal(expected, nextStep, attempt, std::move(sentSession), SimTerminalState::Open);
}

inline bool SimRuntimeOperationStore::AdvanceStepAtTerminal(SimStepRef expected, uint32_t nextStep, uint32_t attempt,
    std::optional<SimSessionRef> sentSession, SimTerminalState terminal)
{
    if (expected.simRequest_.simEpoch_ != simRuntimeEpoch_ || expected.simRequest_.simOwner_ != simRuntimeOwner_ ||
        nextStep <= expected.simStep_) {
        return false;
    }
    const auto found = simRuntimeOperationStore_.find(expected.simRequest_.simValue_);
    if (found == simRuntimeOperationStore_.end() || !(found->second.simContext_.simStep_ == expected) ||
        found->second.simTerminal_ != terminal) {
        return false;
    }
    found->second.simContext_.simStep_ = SimStepRef {expected.simRequest_, nextStep, attempt};
    found->second.simContext_.simDeviceStepRegistered_ = sentSession.has_value();
    found->second.simContext_.simSentSession_ = std::move(sentSession);
    found->second.simDeviceEffect_ = SimEffectKnowledge::NotSent;
    simStepConsumed_[expected.simRequest_.simValue_] = false;
    return true;
}

inline std::optional<SimRuntimeOperation> SimRuntimeOperationStore::Read(SimRequestId request) const
{
    if (request.simEpoch_ != simRuntimeEpoch_ || request.simOwner_ != simRuntimeOwner_) {
        return std::nullopt;
    }
    const auto found = simRuntimeOperationStore_.find(request.simValue_);
    return found == simRuntimeOperationStore_.end() ? std::nullopt : std::make_optional(found->second);
}

} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_FOUNDATION_ORCHESTRATION_RUNTIME_OPERATION_STORE_H
