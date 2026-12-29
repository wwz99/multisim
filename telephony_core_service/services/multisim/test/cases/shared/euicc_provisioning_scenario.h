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

#ifndef SIM_TEST_EUICC_PROVISIONING_SCENARIO_H
#define SIM_TEST_EUICC_PROVISIONING_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Synthetic card input and exact response expectation. Only row names and comparisons enter diagnostics. */
struct ProvisioningTestScenario {
    enum class Operation { AUTH, PREPARE, WITH_HASH };
    enum class Reply { BODY, REJECT_OPEN, SILENT, BAD_STATUS };
    const char *simName_;
    Operation simOperation_;
    Reply simReply_;
    std::string simBody_;
    int32_t simCode_;
    std::string simResponse_;

    /** @brief Checks the ordered signed nodes, optional hash and synthetic device fields on the wire.
     * @param[in] wire Borrowed STORE DATA text for this single block.
     * @return True only for the complete expected command.
     */
    bool MatchesCommand(const std::string &wire) const
    {
        if (simOperation_ == Operation::AUTH) {
            return wire == "BF3834020101020102020103020104A02680016DA121800421436587"
                "A10F80030B000081030B000085030B00008208214365870921435F";
        }
        return wire == (simOperation_ == Operation::WITH_HASH ? "BF210D0201010201020402AABB020104" :
            "BF2109020101020102020104");
    }
};

/** @brief Counts observed transfers and closes independently of the caller's default result. */
struct ProvisioningObservation {
    int32_t simSends_ = 0;
    int32_t simCloses_ = 0;
    bool simWireMatches_ = true;
    int32_t simCode_ = -1;
    bool simResponseMatches_ = false;

    /** @brief Reports counts and exact equality without exposing command or response bytes.
     * @return Safe observation for differential comparison.
     */
    std::string Text() const
    {
        return std::to_string(simSends_) + "/" + std::to_string(simCloses_) + "/" + std::to_string(simCode_) +
            (simWireMatches_ ? "/wire-ok" : "/wire-mismatch") + (simResponseMatches_ ? "/body-ok" : "/body-mismatch");
    }
};

/** @brief Runs the same single-endpoint requests with controlled modem events on each backend.
 * @tparam Driver Synchronous observer that joins all work before returning.
 * @param[in] side Backend under test.
 * @param[in] run Real entry driver for one row.
 */
template<class Driver>
void ExerciseProvisioning(BehaviorSide side, Driver run)
{
    using Op = ProvisioningTestScenario::Operation;
    using Reply = ProvisioningTestScenario::Reply;
    const ProvisioningTestScenario rows[] = {
        {"auth-ok", Op::AUTH, Reply::BODY, "bf38030201ab", 0, "BF38030201AB"},
        {"auth-error", Op::AUTH, Reply::BODY, "BF3809A10780014102020102", 258, ""},
        {"auth-no-id", Op::AUTH, Reply::BODY, "BF3805A103020109", 0, ""},
        {"auth-empty-id", Op::AUTH, Reply::BODY, "BF3807A1058000020109", 0, ""},
        {"auth-no-code", Op::AUTH, Reply::BODY, "BF3805A103800141", 0, ""},
        {"auth-zero", Op::AUTH, Reply::BODY, "BF3808A106800141020100", 0, ""},
        {"auth-truncated", Op::AUTH, Reply::BODY, "BF388201", 0, ""},
        {"auth-open", Op::AUTH, Reply::REJECT_OPEN, "", 10002, ""},
        {"prepare-ok", Op::WITH_HASH, Reply::BODY, "BF2103020101", 0, "vyEDAgEB"},
        {"prepare-error", Op::PREPARE, Reply::BODY, "BF2105A103020109", 9, ""},
        {"prepare-zero", Op::PREPARE, Reply::BODY, "BF2105A103020100", 0, "vyEFoQMCAQA="},
        {"prepare-no-code", Op::PREPARE, Reply::BODY, "BF2105A103800100", 0, "vyEFoQOAAQA="},
        {"prepare-truncated", Op::PREPARE, Reply::BODY, "BF21050201", 0, ""},
        {"prepare-status", Op::PREPARE, Reply::BAD_STATUS, "BF2103020101", 0, ""},
        {"prepare-open", Op::PREPARE, Reply::REJECT_OPEN, "", 10002, ""},
        {"auth-timeout", Op::AUTH, Reply::SILENT, "", 0, ""},
        {"prepare-timeout", Op::PREPARE, Reply::SILENT, "", 0, ""}
    };
    BehaviorTrace trace(side);
    for (const auto &row : rows) {
        const std::string counts = row.simReply_ == Reply::REJECT_OPEN ? "0/0/" : "1/1/";
        trace.Check("Provisioning", row.simName_, std::string("single endpoint fixture ") + row.simName_,
            counts + std::to_string(row.simCode_) + "/wire-ok/body-ok", run(row).Text());
    }
    trace.Publish(0, 0x13e9db2b13d0d164ULL);
}
} // namespace SimGuard
#endif // SIM_TEST_EUICC_PROVISIONING_SCENARIO_H
