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
 * Shared step order and Legacy-recorded observations for dual-slot three-phase
 * radio protocol mutual exclusion (SIM-029 / P2.2-T01). Each backend supplies
 * a driver around its real production entry (Legacy radio protocol controller
 * or Target radio runtime + resource barrier). This header owns only the step
 * sequence, row names, reviewed corpus digest, and Legacy-observed expectations.
 */
#ifndef SIM_TEST_RADIO_PROTOCOL_MUTEX_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_RADIO_PROTOCOL_MUTEX_COMPATIBILITY_SCENARIO_H

#include <cstddef>
#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Reviewed FNV-1a input digest covering all 12 rows of the dual-slot exclusivity scenario. */
inline constexpr uint64_t DUAL_SLOT_RADIO_PROTOCOL_MUTEX_INPUTS = 0x17D27B9204295CCEULL;

/** @brief Observable state after starting or advancing the first dual-slot protocol round. */
struct RadioProtocolStageObservation {
    /** Total RIL/platform SetRadioProtocol submissions observed so far. */
    size_t simCommandsIssued_ {0};
    /** True while the first dual-slot protocol round still holds exclusive ownership. */
    bool simFirstRoundInFlight_ {false};
};

/** @brief Observable outcome of a competing concurrent switch attempted during an active round. */
struct RadioProtocolContentionObservation {
    /** True when the competing switch was rejected without acquiring exclusivity. */
    bool simCompetingRejected_ {false};
    /** Total RIL/platform submissions observed immediately after the competing attempt. */
    size_t simCommandsIssued_ {0};
    /** True when the original in-flight round remained undisturbed. */
    bool simFirstRoundInFlight_ {false};
};

/** @brief Observable outcome after the first dual-slot protocol round completes. */
struct RadioProtocolFinishObservation {
    /** True when the first round completed with success. */
    bool simRoundSucceeded_ {false};
    /** Total RIL/platform submissions observed after the first round completed. */
    size_t simCommandsIssued_ {0};
};

/** @brief Observable outcome of a subsequent round executed after the first round released exclusivity. */
struct RadioProtocolReentryObservation {
    /** True when the second round completed with success. */
    bool simRoundSucceeded_ {false};
    /** True when the second round used the next consecutive protocol session identifier. */
    bool simSessionAdvancedByOne_ {false};
    /** Total RIL/platform submissions observed after both rounds completed. */
    size_t simCommandsIssued_ {0};
};

/**
 * @brief Backend driver contract connecting the shared exclusivity scenario to real Legacy or Target entries.
 *
 * Implementations adapt real production objects for one test body without
 * introducing duplicate business policy.
 */
class RadioProtocolMutexScenarioDriver {
public:
    /** @brief Destroys the driver through its interface. */
    virtual ~RadioProtocolMutexScenarioDriver() = default;
    /** @brief Starts Round 1 (toward slot 1) and holds it after both CHECK submissions arrive. */
    virtual RadioProtocolStageObservation StartFirstRoundCheck() = 0;
    /** @brief Attempts a concurrent competing switch (slot 1) while Round 1 is held at CHECK. */
    virtual RadioProtocolContentionObservation AttemptCompetingDuringCheck() = 0;
    /** @brief Delivers Round 1 CHECK and UPDATE(+NOTIFY) so both COMPLETE submissions arrive. */
    virtual RadioProtocolStageObservation AdvanceFirstRoundToComplete() = 0;
    /** @brief Attempts a concurrent competing switch (slot 0) while Round 1 is held at COMPLETE. */
    virtual RadioProtocolContentionObservation AttemptCompetingDuringComplete() = 0;
    /** @brief Delivers Round 1 COMPLETE and waits for exclusivity release. */
    virtual RadioProtocolFinishObservation FinishFirstRound() = 0;
    /** @brief Runs a full Round 2 (toward slot 0) after Round 1 released exclusivity. */
    virtual RadioProtocolReentryObservation RunSecondRoundAfterRelease() = 0;

protected:
    RadioProtocolMutexScenarioDriver() = default;
    RadioProtocolMutexScenarioDriver(const RadioProtocolMutexScenarioDriver &) = delete;
    RadioProtocolMutexScenarioDriver &operator=(const RadioProtocolMutexScenarioDriver &) = delete;
    RadioProtocolMutexScenarioDriver(RadioProtocolMutexScenarioDriver &&) = delete;
    RadioProtocolMutexScenarioDriver &operator=(RadioProtocolMutexScenarioDriver &&) = delete;
};

/**
 * @brief Runs the shared dual-slot radio protocol mutual exclusion scenario on either backend.
 *
 * All expected values were recorded directly from real Legacy RadioProtocolController
 * execution (RealSimPrimary.ConcurrentDualSlotRadioProtocolIsMutuallyExclusive).
 *
 * @param[in] side Backend under test (Legacy or Target).
 * @param[in,out] driver Backend driver wired to real production entries.
 */
inline void ExerciseDualSlotRadioProtocolMutexCompatibility(BehaviorSide side,
    RadioProtocolMutexScenarioDriver &driver)
{
    BehaviorTrace trace(side);

    // Stage 1: Round 1 CHECK acquires shared dual-slot exclusivity and emits 2 commands.
    const auto checkStage = driver.StartFirstRoundCheck();
    trace.Check("StartFirstRoundCheck", "round1-check/commands-issued", "start-round1-to-slot1", "2",
        std::to_string(checkStage.simCommandsIssued_));
    trace.Check("StartFirstRoundCheck", "round1-check/first-round-active", "start-round1-to-slot1", "in-flight",
        checkStage.simFirstRoundInFlight_ ? "in-flight" : "idle");

    // Stage 2: Competing switch during CHECK is rejected with zero extra commands.
    const auto checkContention = driver.AttemptCompetingDuringCheck();
    trace.Check("AttemptCompetingDuringCheck", "contention-during-check/competing-rejected",
        "concurrent-switch-slot1-while-check-active",
        "rejected", checkContention.simCompetingRejected_ ? "rejected" : "admitted");
    trace.Check("AttemptCompetingDuringCheck", "contention-during-check/commands-issued",
        "concurrent-switch-slot1-while-check-active",
        "2", std::to_string(checkContention.simCommandsIssued_));
    trace.Check("AttemptCompetingDuringCheck", "contention-during-check/first-round-active",
        "concurrent-switch-slot1-while-check-active",
        "in-flight", checkContention.simFirstRoundInFlight_ ? "in-flight" : "idle");

    // Stage 3: Advance Round 1 through CHECK and UPDATE to COMPLETE (6 commands total).
    const auto completeStage = driver.AdvanceFirstRoundToComplete();
    trace.Check("AdvanceFirstRoundToComplete", "round1-complete-pending/commands-issued",
        "advance-round1-through-check-and-update", "6",
        std::to_string(completeStage.simCommandsIssued_));

    // Stage 4: Competing switch for the opposite slot during COMPLETE is also rejected with zero extra commands.
    const auto completeContention = driver.AttemptCompetingDuringComplete();
    trace.Check("AttemptCompetingDuringComplete", "contention-during-complete/competing-rejected",
        "concurrent-switch-slot0-while-complete-active",
        "rejected", completeContention.simCompetingRejected_ ? "rejected" : "admitted");
    trace.Check("AttemptCompetingDuringComplete", "contention-during-complete/commands-issued",
        "concurrent-switch-slot0-while-complete-active",
        "6", std::to_string(completeContention.simCommandsIssued_));

    // Stage 5: Round 1 finishes COMPLETE and releases exclusivity.
    const auto finished = driver.FinishFirstRound();
    trace.Check("FinishFirstRound", "round1-finished/result", "complete-round1", "success",
        finished.simRoundSucceeded_ ? "success" : "failed");
    trace.Check("FinishFirstRound", "round1-finished/commands-issued", "complete-round1", "6",
        std::to_string(finished.simCommandsIssued_));

    // Stage 6: Round 2 enters after release with the next sessionId and finishes all 6 commands (12 total).
    const auto secondRound = driver.RunSecondRoundAfterRelease();
    const std::string secondSummary = std::string(secondRound.simRoundSucceeded_ ? "success" : "failed") + " " +
        (secondRound.simSessionAdvancedByOne_ ? "session=+1" : "session=unexpected");
    trace.Check("RunSecondRoundAfterRelease", "round2-after-release/result-and-session",
        "start-and-complete-round2-to-slot0",
        "success session=+1", secondSummary);
    trace.Check("RunSecondRoundAfterRelease", "round2-after-release/commands-issued",
        "start-and-complete-round2-to-slot0", "12",
        std::to_string(secondRound.simCommandsIssued_));

    trace.Publish(0, DUAL_SLOT_RADIO_PROTOCOL_MUTEX_INPUTS);
}
} // namespace SimGuard

#endif // SIM_TEST_RADIO_PROTOCOL_MUTEX_COMPATIBILITY_SCENARIO_H
