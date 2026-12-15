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

#include "infrastructure/compatibility/events/legacy_completion.h"
#include <limits>

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Allocates a module-role waiter cell under the completion mutex.
 * @return A unique waiter token, or no value when tokens are exhausted.
 */
std::optional<SimSynchronousWaitRef> SimLegacyCompletion::RetainRoleWaiter()
{
    std::lock_guard<std::mutex> guard(simCompletionWaitersMutex_);
    if (simNextCompletionWaiterToken_ == std::numeric_limits<uint64_t>::max()) {
        return std::nullopt;
    }
    const auto waiter = simNextCompletionWaiterToken_;
    simRoleWaiters_.try_emplace(waiter);
    ++simNextCompletionWaiterToken_;
    return SimSynchronousWaitRef {waiter, SimSynchronousWaitRef::Origin::ModuleRole};
}

/**
 * @brief Consumes the ready result and removes its one-time waiter cell.
 * @note The mutex serializes delivery and consumption so completion-before-wait cannot lose a result.
 */
std::optional<int32_t> SimLegacyCompletion::TakeRoleResult(SimSynchronousWaitRef waiter)
{
    if (waiter.simOrigin_ != SimSynchronousWaitRef::Origin::ModuleRole) {
        return std::nullopt;
    }
    std::lock_guard<std::mutex> guard(simCompletionWaitersMutex_);
    const auto found = simRoleWaiters_.find(waiter.simValue_);
    if (found == simRoleWaiters_.end()) {
        return std::nullopt;
    }
    const auto result = found->second.simReady_ ? found->second.simCell_.Result() : std::nullopt;
    simRoleWaiters_.erase(found);
    return result;
}

/**
 * @brief Marks a valid waiter as awaiting and delegates clock/thread waiting to the host.
 * @param[in] waiter Original module-role waiter.
 * @param[in] budgetMilliseconds Platform wait budget; no value requests an unbounded wait.
 * @return True when ready was already true or the host observed readiness before its deadline.
 * @note The waiter mutex is released before the host wait, allowing completion to publish readiness concurrently.
 */
bool SimLegacyCompletion::AwaitPrimaryResult(SimSynchronousWaitRef waiter, std::optional<uint64_t> budgetMilliseconds)
{
    if (waiter.simOrigin_ != SimSynchronousWaitRef::Origin::ModuleRole) {
        return false;
    }
    {
        std::lock_guard<std::mutex> guard(simCompletionWaitersMutex_);
        const auto original = simRoleWaiters_.find(waiter.simValue_);
        if (original == simRoleWaiters_.end()) {
            return false;
        }
        if (original->second.simReady_) {
            return true;
        }
        if (!simPrimaryWaitPort_) {
            return false;
        }
        original->second.simAwaitingPrimary_ = true;
    }
    const auto ready = [&] {
        std::lock_guard<std::mutex> guard(simCompletionWaitersMutex_);
        const auto original = simRoleWaiters_.find(waiter.simValue_);
        return original != simRoleWaiters_.end() && original->second.simReady_;
    };
    return simPrimaryWaitPort_->AwaitPrimaryResult(waiter, budgetMilliseconds, ready);
}

/**
 * @brief Completes a module-role waiter or forwards another route to the configured compatibility sink.
 *
 * For module waiters, notification is published only after the first successful whole-operation result is stored.
 * Delivery marks readiness while still serialized; the host notification predicate rechecks that state after the lock.
 */
void SimLegacyCompletion::CompleteLegacyInt(const SimCompletionPlan &plan, int32_t legacyResult)
{
    const auto *route = std::get_if<SimSynchronousCompletionRoute>(&plan.simRoute_);
    const bool notifyAccountChange = legacyResult == 0 && plan.simAccountNotificationOnWholeSuccess_;
    if (route && route->simWaiter_.simOrigin_ == SimSynchronousWaitRef::Origin::ModuleRole) {
        CompleteRoleWaiter(route->simWaiter_, legacyResult, notifyAccountChange);
        return;
    }
    if (simLegacyCompletionFallback_) {
        simLegacyCompletionFallback_->CompleteLegacyInt(plan, legacyResult);
        return;
    }
    if (notifyAccountChange) {
        simOutputPort_->NotifyOriginalAccountChanged();
    }
    simOutputPort_->DeliverOriginalInt(plan.simRoute_, legacyResult);
}

void SimLegacyCompletion::CompleteRoleWaiter(SimSynchronousWaitRef waiter, int32_t legacyResult,
    bool notifyAccountChange)
{
    {
        std::lock_guard<std::mutex> guard(simCompletionWaitersMutex_);
        const auto found = simRoleWaiters_.find(waiter.simValue_);
        if (found == simRoleWaiters_.end() || !found->second.simCell_.Deliver(legacyResult)) {
            return;
        }
    }
    // The caller continues only after the notification was sent, as in Legacy. The result is therefore fixed first,
    // which rejects a second one, and made ready last.
    if (notifyAccountChange && simPrimaryHostPort_) {
        simPrimaryHostPort_->NotifyOriginalAccountChanged();
    }
    bool wakeCaller = false;
    {
        std::lock_guard<std::mutex> guard(simCompletionWaitersMutex_);
        const auto found = simRoleWaiters_.find(waiter.simValue_);
        if (found == simRoleWaiters_.end()) {
            return;
        }
        found->second.simReady_ = true;
        wakeCaller = found->second.simAwaitingPrimary_;
    }
    if (wakeCaller) {
        simPrimaryWaitPort_->NotifyPrimaryResult(waiter);
    }
}

void SimLegacyCompletion::NotifyRetriedPrimarySuccess()
{
    if (simPrimaryHostPort_) {
        simPrimaryHostPort_->NotifyOriginalAccountChanged();
    } else if (simLegacyCompletionFallback_) {
        simLegacyCompletionFallback_->NotifyRetriedPrimarySuccess();
    } else if (simOutputPort_) {
        simOutputPort_->NotifyOriginalAccountChanged();
    }
}

/**
 * @brief Converts Target PIN status knowledge into the original callback's optional unlock result.
 * @note Only API-success statuses carry `UNLOCK_OK`/`UNLOCK_INCORRECT`; all other replies map to legacy errors.
 */
void SimLegacyCompletion::CompletePin(SimCompletionId callback, const SimPinReply &result)
{
    if (!simPinHostPort_) {
        return;
    }
    auto error = SimLegacyPinError::RilFailure;
    switch (result.simStatus_) {
        // The legacy callback carries UNLOCK_OK (0) or UNLOCK_INCORRECT (-1) only when API status is success.
        case SimPinReplyStatus::Unlocked:
            simPinHostPort_->TransferOriginalPinResult(callback, 0, 0, result.simRemaining_);
            return;
        case SimPinReplyStatus::Incorrect:
            simPinHostPort_->TransferOriginalPinResult(callback, 0, -1, result.simRemaining_);
            return;
        case SimPinReplyStatus::TimedOut: error = SimLegacyPinError::WaitExpired; break;
        case SimPinReplyStatus::Unavailable: error = SimLegacyPinError::Unavailable; break;
        case SimPinReplyStatus::NoCard: error = SimLegacyPinError::NoCard; break;
        case SimPinReplyStatus::Failed: break;
    }
    simPinHostPort_->TransferOriginalPinResult(callback, simPinHostPort_->PinError(error), std::nullopt, 0);
}

void SimLegacyCompletion::PublishSuccessfulPinCredential(
    const SimSessionRef &session, SimPinCredentialKind kind, const std::u16string &credential)
{
    if (simPinHostPort_) {
        simPinHostPort_->CacheSuccessfulPinCredential(session, kind, credential);
    }
}

void SimLegacyCompletion::NotifyImsiLoaded(const SimSessionRef &session)
{
    if (simOutputPort_) {
        simOutputPort_->NotifyOriginalImsiLoaded(session);
    }
}

void SimLegacyCompletion::PublishPinStateChange(const SimSessionRef &session)
{
    if (simPinHostPort_) {
        simPinHostPort_->NotifyPinStateChanged(session);
    }
}

/**
 * @brief Routes show-number callback completions to the specialized number output.
 * @note Non-callback routes retain the generic legacy completion semantics.
 */
void SimLegacyCompletion::CompleteShowNumber(const SimShowNumberCompletion &completion)
{
    if (simOutputPort_) {
        if (const auto *route = std::get_if<SimCallbackCompletionRoute>(&completion.simPlan_.simRoute_)) {
            if (completion.simLegacyResult_ == 0 && completion.simPlan_.simAccountNotificationOnWholeSuccess_) {
                simOutputPort_->NotifyOriginalAccountChanged();
            }
            simOutputPort_->TransferOriginalShowNumberResult(route->simCallback_, completion.simLegacyResult_);
            return;
        }
    }
    CompleteLegacyInt(completion.simPlan_, completion.simLegacyResult_);
}
} // namespace OHOS::Telephony::MultiSim
