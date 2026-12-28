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

/*
 * Shared step order and Legacy-recorded observations for synchronous/early wait
 * delivery, stale-epoch reply rejection, seconds-budget wait timeout, duplicate
 * and late reply isolation, and post-Stop admission sealing (SIM-058 / P6.5-T01).
 * Each backend supplies a driver for its wait, reply and radio flow. This
 * header owns the step order, row names, reviewed corpus digest and recorded
 * expectations. The Legacy driver and the Target PIN entry driver run the same
 * unlock operation through their backend entry points. Rows whose Target
 * observation differs by design are recorded as DecisionOpen for LD-35: the
 * Target PIN entry owns no wait producer, so an unanswered command is not
 * ended inside the Legacy wait window. The Target request-store driver still
 * characterizes the wait/receipt component alone.
 */
#ifndef SIM_TEST_REQUEST_WAIT_RECEIPT_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_REQUEST_WAIT_RECEIPT_COMPATIBILITY_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Reviewed FNV-1a input digest covering all 10 rows of the wait and receipt scenario. */
inline constexpr uint64_t REQUEST_WAIT_RECEIPT_COMPATIBILITY_INPUTS = 0x64AD2D3A747F65FFULL;

/** @brief Observable outcome of an early or synchronous reply delivered to one waiter. */
struct RequestSyncDeliveryObservation {
    /** True when the original caller received the delivered reply. */
    bool simDelivered_ {false};
    /** PIN outcome from the Legacy controller. A generic integer waiter has no PIN outcome. */
    std::string simStatusLabel_;
    /** Legacy remaining retries or the integer actually taken from the Target waiter. */
    int32_t simRemaining_ {-1};
};

/** @brief Observable outcome after delivering a reply stamped with a previous epoch. */
struct RequestStaleEpochObservation {
    /** True when the stale-epoch reply was rejected rather than accepted as success. */
    bool simStaleRejected_ {false};
    /** True when current state remained untouched by the stale reply. */
    bool simStateUntouched_ {false};
};

/** @brief Observable outcome when a synchronous wait expires without a reply. */
struct RequestWaitTimeoutObservation {
    /** True when the wait ended with its timeout error rather than success. */
    bool simTimedOut_ {false};
    /** True when the wait honored a real seconds-scale budget (not ms/us mis-scaling). */
    bool simSecondsBudget_ {false};
};

/** @brief Observable outcome after delivering duplicate and late replies. */
struct RequestDuplicateAndLateObservation {
    /** True when duplicate delivery was refused without overwriting the first result. */
    bool simDuplicateRejected_ {false};
    /** True when late evidence stayed isolated and did not corrupt or wake subsequent work. */
    bool simLateIsolated_ {false};
};

/** @brief Observable outcome of stopping admission and submitting a new request afterwards. */
struct RequestStopAdmissionObservation {
    /** True when Stop drained cleanly. */
    bool simStoppedDrained_ {false};
    /** True when a new request submitted after Stop was rejected immediately. */
    bool simPostStopRejected_ {false};
};

/**
 * @brief Backend driver contract connecting the wait/receipt scenario to real Legacy or Target entries.
 *
 * Implementations adapt real production objects for one test body without
 * introducing duplicate business policy.
 */
class RequestWaitReceiptScenarioDriver {
public:
    /** @brief Destroys the driver through its interface. */
    virtual ~RequestWaitReceiptScenarioDriver() = default;
    /** @brief Delivers a synchronous or pre-wait reply and verifies single delivery of its payload. */
    virtual RequestSyncDeliveryObservation DeliverEarlyOrSyncReply() = 0;
    /** @brief Advances the epoch and delivers a reply stamped with the previous epoch. */
    virtual RequestStaleEpochObservation DeliverStaleEpochReply() = 0;
    /** @brief Waits without a reply until the configured seconds-scale timeout expires. */
    virtual RequestWaitTimeoutObservation RunWaitTimeout() = 0;
    /** @brief Delivers duplicate and late replies and verifies both remain isolated. */
    virtual RequestDuplicateAndLateObservation DeliverDuplicateAndLateReplies() = 0;
    /** @brief Stops the active runtime and verifies post-Stop admission is rejected. */
    virtual RequestStopAdmissionObservation StopAndRejectNewAdmission() = 0;

    /** True when the driver models a PIN entry whose original caller receives an outcome label. */
    virtual bool ModelsPinOutcomeLabel() const
    {
        return true;
    }

protected:
    RequestWaitReceiptScenarioDriver() = default;
    RequestWaitReceiptScenarioDriver(const RequestWaitReceiptScenarioDriver &) = delete;
    RequestWaitReceiptScenarioDriver &operator=(const RequestWaitReceiptScenarioDriver &) = delete;
    RequestWaitReceiptScenarioDriver(RequestWaitReceiptScenarioDriver &&) = delete;
    RequestWaitReceiptScenarioDriver &operator=(RequestWaitReceiptScenarioDriver &&) = delete;
};

/**
 * @brief Runs the shared request wait and receipt isolation scenario on one backend.
 *
 * DecisionOpen rows are compared but not asserted on the Target side; Legacy expectations stay asserted.
 *
 * @param[in] side Backend under test (Legacy or Target).
 * @param[in,out] driver Backend driver wired to real production entries.
 */
inline void ExerciseRequestWaitReceiptCompatibility(BehaviorSide side,
    RequestWaitReceiptScenarioDriver &driver)
{
    BehaviorTrace trace(side);

    // Stage 1: Early/synchronous completion delivers the original payload once.
    const auto syncDelivery = driver.DeliverEarlyOrSyncReply();
    trace.Check("DeliverEarlyOrSyncReply", "sync-delivery/delivered", "deliver-early-or-sync-reply", "delivered",
        syncDelivery.simDelivered_ ? "delivered" : "missing");
    // Both entries hand the original caller the same outcome label and retry count. A driver that models the
    // generic waiter only transfers the retry count: no PIN outcome label exists at that layer.
    if (driver.ModelsPinOutcomeLabel()) {
        trace.Check("DeliverEarlyOrSyncReply", "sync-delivery/result", "deliver-early-or-sync-reply", "incorrect remain=2",
            syncDelivery.simStatusLabel_ + " remain=" + std::to_string(syncDelivery.simRemaining_));
    } else {
        trace.Check("DeliverEarlyOrSyncReply", "sync-delivery/result", "deliver-early-or-sync-reply", "2",
            std::to_string(syncDelivery.simRemaining_));
    }

    // Stage 2: A reply stamped with a previous epoch is rejected and leaves current state intact.
    const auto staleEpoch = driver.DeliverStaleEpochReply();
    trace.Check("DeliverStaleEpochReply", "stale-epoch-reply/accepted", "deliver-reply-for-previous-epoch", "rejected",
        staleEpoch.simStaleRejected_ ? "rejected" : "accepted");
    trace.Check("DeliverStaleEpochReply", "stale-epoch-reply/state-untouched",
        "deliver-reply-for-previous-epoch", "intact",
        staleEpoch.simStateUntouched_ ? "intact" : "corrupted");

    // Stage 3: Wait timeout reports timed-out and respects the seconds-scale budget.
    // DecisionOpen (LD-35): the Legacy entry times the wait out; the Target PIN entry has no wait producer.
    const auto waitTimeout = driver.RunWaitTimeout();
    trace.Check("RunWaitTimeout", "wait-timeout/outcome", "wait-without-reply-until-timeout", "timed-out",
        waitTimeout.simTimedOut_ ? "timed-out" : "not-ended", BehaviorStatus::DecisionOpen);
    trace.Check("RunWaitTimeout", "wait-timeout/unit-seconds", "wait-without-reply-until-timeout", "seconds-budget",
        waitTimeout.simSecondsBudget_ ? "seconds-budget" : "no-budget", BehaviorStatus::DecisionOpen);

    // Stage 4: Duplicate and late replies are rejected and isolated from subsequent work.
    const auto duplicateAndLate = driver.DeliverDuplicateAndLateReplies();
    trace.Check("DeliverDuplicateAndLateReplies", "duplicate-and-late/duplicate-rejected",
        "deliver-duplicate-and-late-replies", "rejected",
        duplicateAndLate.simDuplicateRejected_ ? "rejected" : "accepted");
    trace.Check("DeliverDuplicateAndLateReplies", "duplicate-and-late/late-isolated",
        "deliver-duplicate-and-late-replies", "isolated",
        duplicateAndLate.simLateIsolated_ ? "isolated" : "corrupted");

    // Stage 5: Stop drains cleanly and seals subsequent new admissions.
    const auto stopAdmission = driver.StopAndRejectNewAdmission();
    trace.Check("StopAndRejectNewAdmission", "stop-seals-admission/stopped", "stop-and-submit-after-seal", "drained",
        stopAdmission.simStoppedDrained_ ? "drained" : "not-drained");
    trace.Check("StopAndRejectNewAdmission", "stop-seals-admission/post-stop-rejected",
        "stop-and-submit-after-seal", "rejected",
        stopAdmission.simPostStopRejected_ ? "rejected" : "admitted");

    trace.Publish(0, REQUEST_WAIT_RECEIPT_COMPATIBILITY_INPUTS);
}
} // namespace SimGuard

#endif // SIM_TEST_REQUEST_WAIT_RECEIPT_COMPATIBILITY_SCENARIO_H
