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
 * Shared steps and Legacy-recorded observations for a stop while UnlockPin and
 * UnlockPuk wait for the device (SIM-058 / P6.5-T01). The stop refuses new
 * calls at once. The accepted callers still get their results: the PUK caller
 * its reply, the PIN caller the timeout after 20 seconds without a reply.
 */
#ifndef SIM_TEST_PIN_UNLOCK_STOP_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_PIN_UNLOCK_STOP_COMPATIBILITY_SCENARIO_H

#include "pin_unlock_wait_compatibility_scenario.h"

namespace SimGuard {
/** @brief Reviewed FNV-1a input digest covering all 5 rows of the stop scenario. */
inline constexpr uint64_t PIN_UNLOCK_STOP_COMPATIBILITY_INPUTS = 0xEF53D6367F2ADCAAULL;

/** @brief Connects the stop scenario to the real entries of one backend. */
class PinUnlockStopScenarioDriver {
public:
    /** @brief Destroys the driver through its interface. */
    virtual ~PinUnlockStopScenarioDriver() = default;
    /** @brief Calls UnlockPin for one card and UnlockPuk for the other, then stops the backend while both wait. */
    virtual void StopWhileBothWait() = 0;
    /** @brief Reports a wrong PUK with 2 attempts left. @return Outcome label and retry count of the PUK caller. */
    virtual std::string ReplyToPuk() = 0;
    /** @return Whether the stop has finished. */
    virtual bool HasStopFinished() = 0;
    /** @brief Unlocks the free card of the PUK command. @return Outcome label and number of commands sent for it. */
    virtual std::string UnlockAgain() = 0;
    /** @brief Lets the PIN wait end without a reply. @return How it ended, measured from the call. */
    virtual PinUnlockWaitObservation EndPinWait() = 0;

protected:
    PinUnlockStopScenarioDriver() = default;
    PinUnlockStopScenarioDriver(const PinUnlockStopScenarioDriver &) = delete;
    PinUnlockStopScenarioDriver &operator=(const PinUnlockStopScenarioDriver &) = delete;
    PinUnlockStopScenarioDriver(PinUnlockStopScenarioDriver &&) = delete;
    PinUnlockStopScenarioDriver &operator=(PinUnlockStopScenarioDriver &&) = delete;
};

/**
 * @brief Runs the stop scenario on one backend.
 * @param[in] side Backend under test (Legacy or Target).
 * @param[in,out] driver Backend driver wired to real production entries.
 */
inline void ExercisePinUnlockStopCompatibility(BehaviorSide side, PinUnlockStopScenarioDriver &driver)
{
    BehaviorTrace trace(side);
    driver.StopWhileBothWait();
    trace.Check("ReplyToPuk", "puk-reply/result", "report-wrong-puk-during-stop", "incorrect remain=2",
        driver.ReplyToPuk());
    trace.Check("HasStopFinished", "stop/state", "stop-while-pin-caller-waits", "unfinished",
        driver.HasStopFinished() ? "finished" : "unfinished");
    trace.Check("UnlockAgain", "new-call/outcome", "unlock-free-card-during-stop", "refused commands=0",
        driver.UnlockAgain());
    const auto wait = driver.EndPinWait();
    trace.Check("EndPinWait", "pin-wait/outcome", "stop-while-pin-caller-waits", "timed-out",
        wait.simTimedOut_ ? "timed-out" : "other");
    trace.Check("EndPinWait", "pin-wait/seconds", "stop-while-pin-caller-waits", "20",
        PinUnlockWaitSeconds(wait.simElapsedMs_));
    trace.Publish(0, PIN_UNLOCK_STOP_COMPATIBILITY_INPUTS);
}
} // namespace SimGuard

#endif // SIM_TEST_PIN_UNLOCK_STOP_COMPATIBILITY_SCENARIO_H
