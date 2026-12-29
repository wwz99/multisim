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

/**
 * @file Card-side STK event runtime: proactive commands, session end, card state and refresh.
 *
 * Keeps the observable contract of StkController's event side on the Host: a proactive command
 * that the STK extension does not accept is queued and retried on scheduled ticks until the
 * retry budget is exhausted, a later application-ready signal restarts an exhausted queue, and
 * the first accepted command latches success. The runtime never sleeps: the module schedules
 * RetryTick(), and the extension publish path stays behind SimStkEventPort.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_STK_STK_EVENT_RUNTIME_H
#define OHOS_TELEPHONY_MULTISIM_CARD_STK_STK_EVENT_RUNTIME_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>

#include "infrastructure/sim_identity.h"

namespace OHOS::Telephony::MultiSim {
/** @brief STK event the card application or the system has to receive. */
enum class SimStkEventKind { PROACTIVE_COMMAND, SESSION_END, CARD_STATE_CHANGED, REFRESH };

/**
 * @brief What the runtime did with one event or tick.
 *
 * PUBLISHED means the extension accepted the event (or the modem was told the card is ready).
 * ENQUEUED means a proactive command joined a non-empty queue without a publish attempt.
 * RETRY_SCHEDULED means the front command failed and a retry is pending. EXHAUSTED means the
 * retry budget ran out and nothing is scheduled until the application becomes ready.
 * RESTART_SCHEDULED and ALREADY_RETRYING report what an application-ready signal did.
 * DROPPED means a single-shot event was not accepted; Legacy does not retry those. IDLE means
 * there was nothing to do.
 */
enum class SimStkDispatch {
    PUBLISHED,
    ENQUEUED,
    RETRY_SCHEDULED,
    EXHAUSTED,
    RESTART_SCHEDULED,
    ALREADY_RETRYING,
    DROPPED,
    IDLE
};

/** @brief Retry budget Legacy grants to each queued proactive command. */
inline constexpr int32_t STK_MAX_RETRY_COUNT = 10;

/**
 * @brief Narrow publish path the STK event runtime depends on.
 *
 * The implementing port owns the extension publish and the modem readiness notification;
 * the runtime never reaches the ability manager or the RIL directly.
 */
class SimStkEventPort {
public:
    virtual ~SimStkEventPort() = default;

    /**
     * @brief Publishes one STK event to the extension.
     * @param[in] slot Slot the event belongs to.
     * @param[in] kind Event kind.
     * @param[in] payload Command text, card state or refresh result as text.
     * @return true when the extension accepted the event.
     */
    virtual bool Publish(SimSlotId slot, SimStkEventKind kind, const std::string &payload) = 0;

    /** @brief Tells the modem the STK application is ready for the slot (SimStkIsReady). */
    virtual void NotifyCardReady(SimSlotId slot) = 0;
};

/**
 * @brief Owns the proactive-command retry queue of one slot and the single-shot STK events.
 *
 * The queue mutex protects the queue, the remaining budget and the success latch; the port is
 * called while it is held so a publish and the queue it reports stay consistent, as Legacy does.
 */
class SimStkEventRuntime final {
public:
    /**
     * @brief Binds the runtime to @p port.
     * @param[in] port Publish path; must outlive the runtime.
     */
    explicit SimStkEventRuntime(SimStkEventPort &port) : simPort_(port) {}

    /**
     * @brief Handles a proactive command from the modem.
     * @param[in] slot Slot that owns the card.
     * @param[in] command Proactive command text.
     * @return PUBLISHED, ENQUEUED when a queue already exists, or RETRY_SCHEDULED after a failed first publish.
     */
    SimStkDispatch OnProactiveCommand(SimSlotId slot, const std::string &command);

    /**
     * @brief Runs one retry tick for the front command.
     * @return PUBLISHED when the queue drained, RETRY_SCHEDULED, EXHAUSTED, or IDLE when nothing is queued.
     */
    SimStkDispatch RetryTick();

    /**
     * @brief Handles the STK application becoming ready.
     * @return RESTART_SCHEDULED when the budget was exhausted, ALREADY_RETRYING while a retry is pending, else IDLE.
     */
    SimStkDispatch OnApplicationReady();

    /** @brief Publishes the session-end event once; never retried. */
    SimStkDispatch OnSessionEnd(SimSlotId slot);

    /**
     * @brief Handles a card state change for the slot.
     * @param[in] slot Slot that owns the card.
     * @param[in] present True when a card became present, false when it was removed.
     * @return PUBLISHED when the modem was told the application is ready or the state event was accepted, else DROPPED.
     */
    SimStkDispatch OnCardStateChanged(SimSlotId slot, bool present);

    /** @brief Publishes the refresh result once; never retried. */
    SimStkDispatch OnRefresh(SimSlotId slot, int32_t result);

    /** @brief Drops every queued command and the retry budget; returns how many commands were dropped. */
    std::size_t Drain();

    /** @brief Returns how many proactive commands wait in the queue. */
    std::size_t Queued() const;

    /** @brief Returns whether any proactive command was ever accepted; Legacy never resets this latch. */
    bool ProactiveSucceeded() const;

private:
    /** @brief One proactive command waiting for the extension. */
    struct Pending {
        SimSlotId simSlot_;
        std::string simCommand_;
    };

    SimStkEventPort &simPort_;
    mutable std::mutex simQueueMutex_;
    std::deque<Pending> simRetryQueue_;
    int32_t simRemainingRetries_ {0};
    bool simProactiveSucceeded_ {false};
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_STK_STK_EVENT_RUNTIME_H
