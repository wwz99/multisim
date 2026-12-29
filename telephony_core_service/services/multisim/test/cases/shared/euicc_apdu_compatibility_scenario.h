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

#ifndef SIM_TEST_EUICC_APDU_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_EUICC_APDU_COMPATIBILITY_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Each row starts on a fresh file. RAW delays the second close acknowledgement past both waits. */
enum class ApduOperation { RAW, REJECT, MORE, SILENT, ERROR };

/** @brief Captures the actual wire headers, result and close count without logging application payloads. */
struct ApduObservation {
    std::string simCommands_;
    int32_t simCode_ = -1;
    int32_t simCloses_ = 0;
    std::string simDetails_;

    /** @brief Appends one observed command in submission order.
     * @param[in] instruction RIL instruction byte.
     * @param[in] p1 First header parameter.
     * @param[in] p2 Block index or custom parameter.
     * @param[in] p3 Payload or requested response length.
     */
    void Record(int32_t instruction, int32_t p1, int32_t p2, int32_t p3)
    {
        simCommands_ += std::to_string(instruction) + "/" + std::to_string(p1) + "/" +
            std::to_string(p2) + "/" + std::to_string(p3) + " ";
    }

    /** @brief Serializes only observations made by the corresponding backend.
     * @return Commands, caller result, number of close submissions and case-specific output.
     */
    std::string Text() const
    {
        return simCommands_ + "code=" + std::to_string(simCode_) + " closes=" + std::to_string(simCloses_) +
            simDetails_;
    }
};

/** @brief Exercises raw APDU and the split sender independently with controlled RIL results.
 * @tparam Driver Synchronous adapter that joins all modem callbacks before returning.
 * @param[in] side Backend producing the observations.
 * @param[in] run Executes one operation on channel 7.
 */
template<class Driver>
void ExerciseApdu(BehaviorSide side, Driver run)
{
    BehaviorTrace trace(side);
    trace.Check("ApduClose", "raw-close", "custom 0102 reply AB 6103 wrong close rejected then late",
        "202/4/5/2 code=0 closes=2 sw=97/3 bytes=2 wrong=10004 close=0 again=10004", run(ApduOperation::RAW));
    trace.Check("ApduClose", "send-failed", "0102 transmit FAIL close ack",
        "226/145/0/2 code=10006 closes=1", run(ApduOperation::REJECT));
    trace.Check("ApduClose", "read-more", "276 bytes 9000 BF2103:6103 020101:9000",
        "226/17/0/255 226/145/1/21 192/0/0/3 code=0 closes=1 merged=1", run(ApduOperation::MORE));
    trace.Check("ApduClose", "fragment-error", "276 bytes 9000 AB:9001",
        "226/17/0/255 226/145/1/21 code=0 closes=1 merged=0", run(ApduOperation::ERROR));
    trace.Check("ApduClose", "fragment-timeout", "276 bytes silence on first fragment for 20 seconds",
        "226/17/0/255 code=0 closes=1 merged=0", run(ApduOperation::SILENT));
    trace.Publish(0, 0x90347e9f1a3ce93fULL);
}
} // namespace SimGuard
#endif // SIM_TEST_EUICC_APDU_COMPATIBILITY_SCENARIO_H
