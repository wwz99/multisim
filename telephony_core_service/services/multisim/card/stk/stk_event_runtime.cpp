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

#include "card/stk/stk_event_runtime.h"

namespace OHOS::Telephony::MultiSim {
namespace {
/**
 * @brief Formats a card state or refresh result the way the Legacy event parameter carries it.
 * @param[in] value Integer payload.
 * @return Decimal text.
 */
std::string PayloadOf(int32_t value)
{
    return std::to_string(value);
}
} // namespace

SimStkDispatch SimStkEventRuntime::OnProactiveCommand(SimSlotId slot, const std::string &command)
{
    std::lock_guard<std::mutex> guard(simQueueMutex_);
    // A non-empty queue means an earlier command is still retrying: join it without a publish attempt.
    if (!simRetryQueue_.empty()) {
        simRetryQueue_.push_back(Pending {slot, command});
        return SimStkDispatch::ENQUEUED;
    }
    if (simPort_.Publish(slot, SimStkEventKind::PROACTIVE_COMMAND, command)) {
        simProactiveSucceeded_ = true;
        simRemainingRetries_ = 0;
        return SimStkDispatch::PUBLISHED;
    }
    simRetryQueue_.push_back(Pending {slot, command});
    simRemainingRetries_ = STK_MAX_RETRY_COUNT;
    return SimStkDispatch::RETRY_SCHEDULED;
}

SimStkDispatch SimStkEventRuntime::RetryTick()
{
    std::lock_guard<std::mutex> guard(simQueueMutex_);
    if (simRetryQueue_.empty()) {
        return SimStkDispatch::IDLE;
    }
    // An exhausted budget stays exhausted on later ticks until the application becomes ready.
    if (simRemainingRetries_ <= 0) {
        return SimStkDispatch::EXHAUSTED;
    }
    const Pending front = simRetryQueue_.front();
    --simRemainingRetries_;
    // The budget counts down per tick; the last tick stops without a publish, as Legacy does.
    if (simRemainingRetries_ <= 0) {
        return SimStkDispatch::EXHAUSTED;
    }
    if (!simPort_.Publish(front.simSlot_, SimStkEventKind::PROACTIVE_COMMAND, front.simCommand_)) {
        return SimStkDispatch::RETRY_SCHEDULED;
    }
    simRetryQueue_.pop_front();
    if (!simRetryQueue_.empty()) {
        simRemainingRetries_ = STK_MAX_RETRY_COUNT;
        return SimStkDispatch::RETRY_SCHEDULED;
    }
    simProactiveSucceeded_ = true;
    simRemainingRetries_ = 0;
    return SimStkDispatch::PUBLISHED;
}

SimStkDispatch SimStkEventRuntime::OnApplicationReady()
{
    std::lock_guard<std::mutex> guard(simQueueMutex_);
    if (simRetryQueue_.empty() || simProactiveSucceeded_) {
        return SimStkDispatch::IDLE;
    }
    // An exhausted budget restarts on the scheduled path; a pending retry only gets its budget back.
    const bool exhausted = simRemainingRetries_ <= 0;
    simRemainingRetries_ = STK_MAX_RETRY_COUNT;
    return exhausted ? SimStkDispatch::RESTART_SCHEDULED : SimStkDispatch::ALREADY_RETRYING;
}

SimStkDispatch SimStkEventRuntime::OnSessionEnd(SimSlotId slot)
{
    return simPort_.Publish(slot, SimStkEventKind::SESSION_END, std::string {}) ? SimStkDispatch::PUBLISHED :
        SimStkDispatch::DROPPED;
}

SimStkDispatch SimStkEventRuntime::OnCardStateChanged(SimSlotId slot, bool present)
{
    if (present) {
        simPort_.NotifyCardReady(slot);
        return SimStkDispatch::PUBLISHED;
    }
    return simPort_.Publish(slot, SimStkEventKind::CARD_STATE_CHANGED, PayloadOf(0)) ? SimStkDispatch::PUBLISHED :
        SimStkDispatch::DROPPED;
}

SimStkDispatch SimStkEventRuntime::OnRefresh(SimSlotId slot, int32_t result)
{
    return simPort_.Publish(slot, SimStkEventKind::REFRESH, PayloadOf(result)) ? SimStkDispatch::PUBLISHED :
        SimStkDispatch::DROPPED;
}

std::size_t SimStkEventRuntime::Drain()
{
    std::lock_guard<std::mutex> guard(simQueueMutex_);
    const std::size_t dropped = simRetryQueue_.size();
    simRetryQueue_.clear();
    simRemainingRetries_ = 0;
    return dropped;
}

std::size_t SimStkEventRuntime::Queued() const
{
    std::lock_guard<std::mutex> guard(simQueueMutex_);
    return simRetryQueue_.size();
}

bool SimStkEventRuntime::ProactiveSucceeded() const
{
    std::lock_guard<std::mutex> guard(simQueueMutex_);
    return simProactiveSucceeded_;
}
} // namespace OHOS::Telephony::MultiSim
