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
 * Shared step order and Legacy-recorded observations for dual-slot radio protocol
 * timeout, stale/late reply isolation, and clean post-isolation re-entry
 * (SIM-029 / SIM-058 / P2.2-T02). Each backend supplies a driver around its real
 * production entry (Legacy RadioProtocolController or Target
 * SimResourceRadioRuntime + SimResourceBarrier). This header owns only the step
 * sequence, row names, reviewed corpus digest, and Legacy-observed expectations.
 */
#ifndef SIM_TEST_RADIO_PROTOCOL_TIMEOUT_ISOLATION_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_RADIO_PROTOCOL_TIMEOUT_ISOLATION_COMPATIBILITY_SCENARIO_H

#include <cstddef>
#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Reviewed FNV-1a input digest covering all 13 rows of the timeout isolation scenario. */
inline constexpr uint64_t RADIO_PROTOCOL_TIMEOUT_ISOLATION_INPUTS = 0x0DBB3C5CA22AC9FAULL;

/** @brief Observable state while Round 1 CHECK is active or resisting stale signals. */
struct RadioProtocolTimeoutStageObservation {
    /** Total RIL/platform SetRadioProtocol submissions observed so far. */
    size_t simCommandsIssued_ {0};
    /** True while Round 1 remains active and undisturbed. */
    bool simFirstRoundInFlight_ {false};
};

/** @brief Observable outcome immediately after Round 1 times out during CHECK. */
struct RadioProtocolTimeoutOutcomeObservation {
    /** True when Round 1 failed as expected upon timeout. */
    bool simRoundFailed_ {false};
    /** Total RIL/platform submissions observed after timeout (no spurious COMPLETE emitted). */
    size_t simCommandsIssued_ {0};
    /** True when observed modem-to-slot mapping remained unchanged after timeout. */
    bool simModemMapUnchanged_ {false};
};

/** @brief Observable outcome after delivering late and duplicate Round 1 replies post-timeout. */
struct RadioProtocolLateReplyObservation {
    /** True when every late/duplicate reply from timed-out Round 1 was isolated without side effects. */
    bool simLateRepliesIsolated_ {false};
    /** Total RIL/platform submissions observed after late/duplicate replies arrived. */
    size_t simCommandsIssued_ {0};
};

/** @brief Observable outcome of Round 2 executed after Round 1 termination/recovery. */
struct RadioProtocolPostIsolationReentryObservation {
    /** True when Round 2 completed cleanly despite an injected late Round 1 reply during CHECK. */
    bool simRoundSucceeded_ {false};
    /** True when Round 2 used a strictly higher protocol session identifier than Round 1. */
    bool simSessionAdvanced_ {false};
    /** Total RIL/platform submissions observed across Round 1 CHECK (2) and Round 2 (6). */
    size_t simCommandsIssued_ {0};
};

/**
 * @brief Backend driver contract connecting the timeout isolation scenario to real Legacy or Target entries.
 *
 * Implementations adapt real production objects for one test body without
 * introducing duplicate business policy.
 */
class RadioProtocolTimeoutIsolationScenarioDriver {
public:
    /** @brief Destroys the driver through its interface. */
    virtual ~RadioProtocolTimeoutIsolationScenarioDriver() = default;
    /** @brief Starts Round 1 (toward slot 1) and holds it after both CHECK submissions arrive. */
    virtual RadioProtocolTimeoutStageObservation StartFirstRoundCheck() = 0;
    /** @brief Delivers a timeout signal for a wrong session while Round 1 is still active. */
    virtual RadioProtocolTimeoutStageObservation DeliverStaleSessionTimeout() = 0;
    /** @brief Delivers wrong-session CHECK replies for both slots while Round 1 is active. */
    virtual RadioProtocolTimeoutStageObservation DeliverStaleCheckRepliesWhileActive() = 0;
    /** @brief Triggers the real timeout for Round 1 during CHECK without issuing spurious commands. */
    virtual RadioProtocolTimeoutOutcomeObservation TriggerFirstRoundTimeout() = 0;
    /** @brief Delivers late and duplicate Round 1 CHECK and NOTIFY replies after timeout. */
    virtual RadioProtocolLateReplyObservation DeliverLateRepliesAfterTimeout() = 0;
    /** @brief Recovers/terminates Round 1, rejects a late Round 1 reply during Round 2 CHECK, and finishes Round 2. */
    virtual RadioProtocolPostIsolationReentryObservation RunSecondRoundAfterIsolation() = 0;

protected:
    RadioProtocolTimeoutIsolationScenarioDriver() = default;
    RadioProtocolTimeoutIsolationScenarioDriver(const RadioProtocolTimeoutIsolationScenarioDriver &) = delete;
    RadioProtocolTimeoutIsolationScenarioDriver &operator=(
        const RadioProtocolTimeoutIsolationScenarioDriver &) = delete;
    RadioProtocolTimeoutIsolationScenarioDriver(RadioProtocolTimeoutIsolationScenarioDriver &&) = delete;
    RadioProtocolTimeoutIsolationScenarioDriver &operator=(RadioProtocolTimeoutIsolationScenarioDriver &&) = delete;
};

/**
 * @brief Runs the shared dual-slot radio protocol timeout and late-reply isolation scenario.
 *
 * Expected values match real Legacy RadioProtocolController execution
 * (RealSimPrimary.TimeoutIsolatesLateAndStaleProtocolReplies).
 *
 * @param[in] side Backend under test (Legacy or Target).
 * @param[in,out] driver Backend driver wired to real production entries.
 */
inline void ExerciseRadioProtocolTimeoutIsolationCompatibility(BehaviorSide side,
    RadioProtocolTimeoutIsolationScenarioDriver &driver)
{
    BehaviorTrace trace(side);

    // Stage 1: Round 1 CHECK starts and emits 2 commands.
    const auto checkStage = driver.StartFirstRoundCheck();
    trace.Check("StartFirstRoundCheck", "round1-check/commands-issued", "start-round1-to-slot1", "2",
        std::to_string(checkStage.simCommandsIssued_));
    trace.Check("StartFirstRoundCheck", "round1-check/first-round-active", "start-round1-to-slot1", "in-flight",
        checkStage.simFirstRoundInFlight_ ? "in-flight" : "idle");

    // Stage 2: A timeout carrying a wrong session does not disturb active Round 1.
    const auto staleTimeout = driver.DeliverStaleSessionTimeout();
    trace.Check("DeliverStaleSessionTimeout", "stale-timeout-ignored/first-round-active",
        "deliver-timeout-for-wrong-session", "in-flight",
        staleTimeout.simFirstRoundInFlight_ ? "in-flight" : "idle");
    trace.Check("DeliverStaleSessionTimeout", "stale-timeout-ignored/commands-issued",
        "deliver-timeout-for-wrong-session", "2",
        std::to_string(staleTimeout.simCommandsIssued_));

    // Stage 3: Wrong-session CHECK replies for both slots are rejected without advancing to UPDATE.
    const auto staleCheck = driver.DeliverStaleCheckRepliesWhileActive();
    trace.Check("DeliverStaleCheckRepliesWhileActive", "stale-check-while-active/commands-issued",
        "deliver-check-replies-for-wrong-session", "2",
        std::to_string(staleCheck.simCommandsIssued_));
    trace.Check("DeliverStaleCheckRepliesWhileActive", "stale-check-while-active/first-round-active",
        "deliver-check-replies-for-wrong-session", "in-flight",
        staleCheck.simFirstRoundInFlight_ ? "in-flight" : "idle");

    // Stage 4: Real timeout closes Round 1 as failed with zero extra commands and unchanged modem mapping.
    const auto timeoutOutcome = driver.TriggerFirstRoundTimeout();
    trace.Check("TriggerFirstRoundTimeout", "round1-timeout/result", "timeout-round1-during-check", "failed",
        timeoutOutcome.simRoundFailed_ ? "failed" : "succeeded");
    trace.Check("TriggerFirstRoundTimeout", "round1-timeout/commands-issued", "timeout-round1-during-check", "2",
        std::to_string(timeoutOutcome.simCommandsIssued_));
    trace.Check("TriggerFirstRoundTimeout", "round1-timeout/modem-map", "timeout-round1-during-check", "unchanged",
        timeoutOutcome.simModemMapUnchanged_ ? "unchanged" : "changed");

    // Stage 5: Late and duplicate Round 1 CHECK/NOTIFY replies after timeout are isolated with zero extra commands.
    const auto lateReplies = driver.DeliverLateRepliesAfterTimeout();
    trace.Check("DeliverLateRepliesAfterTimeout", "late-round1-replies-isolated/status",
        "deliver-late-and-duplicate-round1-replies", "isolated",
        lateReplies.simLateRepliesIsolated_ ? "isolated" : "corrupted");
    trace.Check("DeliverLateRepliesAfterTimeout", "late-round1-replies-isolated/commands-issued",
        "deliver-late-and-duplicate-round1-replies", "2",
        std::to_string(lateReplies.simCommandsIssued_));

    // Stage 6: After termination/recovery, Round 2 advances session, resists late Round 1 reply, and completes 8 total.
    const auto secondRound = driver.RunSecondRoundAfterIsolation();
    const std::string secondSummary = std::string(secondRound.simRoundSucceeded_ ? "success" : "failed") + " " +
        (secondRound.simSessionAdvanced_ ? "session-advanced" : "session-stale");
    trace.Check("RunSecondRoundAfterIsolation", "round2-after-isolation/result-and-session",
        "recover-and-complete-round2-with-late-round1-interference", "success session-advanced", secondSummary);
    trace.Check("RunSecondRoundAfterIsolation", "round2-after-isolation/commands-issued",
        "recover-and-complete-round2-with-late-round1-interference", "8",
        std::to_string(secondRound.simCommandsIssued_));

    trace.Publish(0, RADIO_PROTOCOL_TIMEOUT_ISOLATION_INPUTS);
}
} // namespace SimGuard

#endif // SIM_TEST_RADIO_PROTOCOL_TIMEOUT_ISOLATION_COMPATIBILITY_SCENARIO_H
