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
 * Shared steps and Legacy-recorded observations for the wait of UnlockPin and
 * UnlockPuk (SIM-058 / P6.5-T01, LD-35). Two cards get one command each and no
 * reply. Both callers wait 20 seconds. Later replies to both commands neither
 * unlock a card nor reach the next command. Legacy runs in real time, the
 * Target with a clock that the test moves.
 */
#ifndef SIM_TEST_PIN_UNLOCK_WAIT_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_PIN_UNLOCK_WAIT_COMPATIBILITY_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Reviewed FNV-1a input digest covering all 6 rows of the PIN and PUK wait scenario. */
inline constexpr uint64_t PIN_UNLOCK_WAIT_COMPATIBILITY_INPUTS = 0x05E4F54C0699123DULL;

/** @brief How the wait of one caller ended. */
struct PinUnlockWaitObservation {
    /** True when the caller got the timeout error of its entry. */
    bool simTimedOut_ {false};
    /** Time from the call to its result. */
    int64_t simElapsedMs_ {0};
};

/** @brief How both waits ended. */
struct PinUnlockWaitPairObservation {
    PinUnlockWaitObservation simPin_;
    PinUnlockWaitObservation simPuk_;
};

/** @brief State after the replies to both ended commands, and the result of the next command. */
struct PinUnlockLateReplyObservation {
    /** True when the card of the PIN command is still locked. */
    bool simLocked_ {false};
    /** Outcome label and retry count that the next caller got. */
    std::string simNextResult_;
};

/** @brief Connects the wait scenario to the real entries of one backend. */
class PinUnlockWaitScenarioDriver {
public:
    /** @brief Destroys the driver through its interface. */
    virtual ~PinUnlockWaitScenarioDriver() = default;
    /** @brief Calls UnlockPin for one card and UnlockPuk for the other, and lets both waits end without a reply. */
    virtual PinUnlockWaitPairObservation RunUnansweredUnlocks() = 0;
    /** @brief Reports success for both ended commands, then unlocks again with a wrong PIN and 2 attempts left. */
    virtual PinUnlockLateReplyObservation ReplyLateAndUnlockAgain() = 0;

protected:
    PinUnlockWaitScenarioDriver() = default;
    PinUnlockWaitScenarioDriver(const PinUnlockWaitScenarioDriver &) = delete;
    PinUnlockWaitScenarioDriver &operator=(const PinUnlockWaitScenarioDriver &) = delete;
    PinUnlockWaitScenarioDriver(PinUnlockWaitScenarioDriver &&) = delete;
    PinUnlockWaitScenarioDriver &operator=(PinUnlockWaitScenarioDriver &&) = delete;
};

/**
 * @brief Names the wait in seconds.
 *
 * A busy host may wake a real caller late, so up to 5 seconds more still count as 20. A shorter wait never does; the
 * 100 milliseconds only cover the rounding of the clocks.
 */
inline std::string PinUnlockWaitSeconds(int64_t elapsedMs)
{
    return elapsedMs >= 19900 && elapsedMs < 25000 ? "20" : std::to_string(elapsedMs / 1000);
}

/**
 * @brief Runs the PIN and PUK wait scenario on one backend.
 * @param[in] side Backend under test (Legacy or Target).
 * @param[in,out] driver Backend driver wired to real production entries.
 */
inline void ExercisePinUnlockWaitCompatibility(BehaviorSide side, PinUnlockWaitScenarioDriver &driver)
{
    BehaviorTrace trace(side);
    const auto waits = driver.RunUnansweredUnlocks();
    trace.Check("RunUnansweredUnlocks", "pin-wait/outcome", "unlock-pin-without-reply", "timed-out",
        waits.simPin_.simTimedOut_ ? "timed-out" : "other");
    trace.Check("RunUnansweredUnlocks", "pin-wait/seconds", "unlock-pin-without-reply", "20",
        PinUnlockWaitSeconds(waits.simPin_.simElapsedMs_));
    trace.Check("RunUnansweredUnlocks", "puk-wait/outcome", "unlock-puk-without-reply", "timed-out",
        waits.simPuk_.simTimedOut_ ? "timed-out" : "other");
    trace.Check("RunUnansweredUnlocks", "puk-wait/seconds", "unlock-puk-without-reply", "20",
        PinUnlockWaitSeconds(waits.simPuk_.simElapsedMs_));

    const auto late = driver.ReplyLateAndUnlockAgain();
    trace.Check("ReplyLateAndUnlockAgain", "late-reply/card-state", "report-late-success", "locked",
        late.simLocked_ ? "locked" : "changed");
    trace.Check("ReplyLateAndUnlockAgain", "late-reply/next-result", "unlock-pin-after-late-success",
        "incorrect remain=2", late.simNextResult_);
    trace.Publish(0, PIN_UNLOCK_WAIT_COMPATIBILITY_INPUTS);
}
} // namespace SimGuard

#endif // SIM_TEST_PIN_UNLOCK_WAIT_COMPATIBILITY_SCENARIO_H
