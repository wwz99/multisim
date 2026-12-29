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
/** @file Synthetic BPP exchanges shared by the real file and the Card provisioning driver. */

#ifndef SIM_TEST_EUICC_BPP_SCENARIO_H
#define SIM_TEST_EUICC_BPP_SCENARIO_H

#include <cstdint>
#include <string>
#include <vector>

#include "behavior_trace.h"

namespace SimGuard {
constexpr uint64_t BPP_INPUT_DIGEST = 0x3e65708a64ee50a9ULL;

/** @brief One install on a reused file. Missing fields have the initial values of the public response. */
struct BppTestScenario {
    enum class Reply { NORMAL, OPEN_FAILURE, STATUS, TIMEOUT, MORE, MISSING, EARLY };
    struct Output {
        int32_t simCode_ = 0;
        std::string simResponse_ {};
        int32_t simSequence_ = 0;
        int32_t simOperation_ = 0;
        std::string simAddress_ {};
        std::string simIccid_ {};
    };

    const char *simName_;
    std::string simPackage_;
    std::vector<std::string> simCommands_;
    Reply simReply_;
    Output simExpected_;

    /** @brief Synthetic status and data for one wire reply. */
    struct Response {
        int32_t simSw1_ = 0x90;
        int32_t simSw2_ = 0;
        std::string simBody_ {};
    };

    /** @brief Splits a response at the BER header or injects an intermediate error.
     * @param[in] index Zero-based wire command number.
     * @return Controlled modem response for this command.
     */
    Response Respond(size_t index) const
    {
        if (simReply_ == Reply::MORE && index == 1) {
            return {0x61, 21, simExpected_.simResponse_.substr(0, 6)};
        }
        if (simReply_ == Reply::STATUS && index == 0) {
            return {0x6A, 0x82, "FFFF"};
        }
        if (simReply_ == Reply::EARLY) {
            return index == 0 ? Response {0x90, 0, simExpected_.simResponse_} : Response {0x69, 1, "FF"};
        }
        if (index + 1 != simCommands_.size()) {
            return {};
        }
        return {0x90, 0, simExpected_.simResponse_.substr(simReply_ == Reply::MORE ? 6 : 0)};
    }
};

/** @brief Fixed ES10b fixtures. Each STORE DATA segment restarts its block number. The empty wire is GET RESPONSE.
 * @return Ordered requests. The rejected open deliberately follows an installation on the same file.
 */
inline std::vector<BppTestScenario> BppRows()
{
    using Reply = BppTestScenario::Reply;
    const std::string minimal = "vzYFowOGAVU=";
    const std::vector<std::string> pair {"A303", "860155"};
    const std::string full = "vzYgvyMDgAEAoAOHARGhBogBIogBM6IDhwFEowaGAVWGAWY=";
    const std::vector<std::string> ordered {"BF3620BF2303800100", "A003870111", "A106", "880122", "880133",
        "A203870144", "A306", "860155", "860166"};
    const BppTestScenario::Output installed {0, "BF3715BF2712BF2F0F800201028101000C0261625A0221F3",
        258, 1152, "ab", "123F"};
    return {
        {"ordered", full, ordered, Reply::NORMAL, installed},
        {"open-after-install", "!", {}, Reply::OPEN_FAILURE, {10002, installed.simResponse_, 258, 1152, "ab", "123F"}},
        {"bad-base64", "!", {}, Reply::NORMAL, {10006}},
        {"truncated", "vzYGowOGAVU=", {}, Reply::NORMAL, {10006}},
        {"unknown", "vzYHowOGAVXJAA==", {}, Reply::NORMAL, {10006}},
        {"missing-sequence", "vzYFoAOHARE=", {}, Reply::NORMAL, {10006}},
        {"empty-sequence", "vzYCowA=", {}, Reply::NORMAL, {10006}},
        {"other-child", "vzYFowOHAVU=", {"A303"}, Reply::NORMAL, {}},
        {"short-child", "vzYFowOGAlU=", {"A303"}, Reply::NORMAL, {}},
        {"reordered", "vzYNowaGAVWGAWagA4cBEQ==", {"A003870111", "A306", "860155", "860166"}, Reply::NORMAL, {}},
        {"long", "vzaCAQajggEChoH/" + std::string(340, 'A'),
            {"A3820102", "8681FF" + std::string(504, '0'), "000000"}, Reply::NORMAL, installed},
        {"more", minimal, {"A303", "860155", ""}, Reply::MORE, installed},
        {"status", minimal, pair, Reply::STATUS, installed},
        {"missing-payload", minimal, pair, Reply::MISSING, installed},
        {"early-body", minimal, pair, Reply::EARLY, installed},
        {"timeout", full, {ordered[0], ordered[1]}, Reply::TIMEOUT, {}},
        {"error-first", minimal, pair, Reply::NORMAL,
            {9, "BF371CBF2719A205A103810109BF2F0F800201028101000C0261625A0221F3"}},
        {"bad-result", minimal, pair, Reply::NORMAL, {0, "bf3705"}},
        {"no-result", minimal, pair, Reply::NORMAL, {0, "BF3700"}},
        {"no-metadata", minimal, pair, Reply::NORMAL, {0, "BF3703BF2700"}},
        {"no-sequence", minimal, pair, Reply::NORMAL, {0, "BF3709BF2706BF2F03810100"}},
        {"no-operation", minimal, pair, Reply::NORMAL, {0, "BF3709BF2706BF2F03800107", 7}},
        {"no-address", minimal, pair, Reply::NORMAL, {0, "BF370CBF2709BF2F06800107810100", 7, 1152}},
        {"no-iccid", minimal, pair, Reply::NORMAL, {0, "BF3710BF270DBF2F0A8001078101000C026162", 7, 1152, "ab"}}
    };
}

/** @brief Checks wire bytes and response fields locally. Only counts, codes and equality reach the report. */
struct BppObservation {
    size_t simSends_ = 0;
    int32_t simCloses_ = 0;
    bool simWireMatches_ = true;
    BppTestScenario::Output simOutput_ {-1};

    /** @brief Records one real handoff including the distinct header of a continuation.
     * @param[in] row Borrowed fixed expectations.
     * @param[in] header Observed class, instruction, P1, P2 and P3.
     * @param[in] hex Actual command, borrowed for comparison only.
     */
    void Record(const BppTestScenario &row, const std::vector<int32_t> &header, const std::string &hex)
    {
        const size_t index = simSends_++;
        if (index >= row.simCommands_.size()) {
            simWireMatches_ = false;
            return;
        }
        const auto &expected = row.simCommands_[index];
        const bool longBlock = expected.size() == 510;
        const bool secondBlock = index > 0 && row.simCommands_[index - 1].size() == 510;
        const std::vector<int32_t> store {0x80, 0xE2, longBlock ? 0x11 : 0x91, secondBlock ? 1 : 0,
            static_cast<int32_t>(expected.size() / 2)};
        const std::vector<int32_t> more {0, 0xC0, 0, 0, 21};
        simWireMatches_ = simWireMatches_ && expected == hex && header == (expected.empty() ? more : store);
    }

    /** @brief Asserts the fixed output and records the observation for Both.
     * @param[in] row Scenario executed on this backend.
     * @param[in,out] trace Per-test accumulator receiving a redacted row.
     */
    void Check(const BppTestScenario &row, BehaviorTrace &trace) const
    {
        const auto &expected = row.simExpected_;
        const bool matches = simOutput_.simResponse_ == expected.simResponse_ &&
            simOutput_.simSequence_ == expected.simSequence_ && simOutput_.simOperation_ == expected.simOperation_ &&
            simOutput_.simAddress_ == expected.simAddress_ && simOutput_.simIccid_ == expected.simIccid_;
        const int32_t closes = row.simReply_ == BppTestScenario::Reply::OPEN_FAILURE ? 0 : 1;
        trace.Check("Bpp", row.simName_, std::string("synthetic install ") + row.simName_,
            std::to_string(row.simCommands_.size()) + "/" + std::to_string(closes) + "/" +
            std::to_string(expected.simCode_) + "/wire-ok/body-ok",
            std::to_string(simSends_) + "/" + std::to_string(simCloses_) + "/" + std::to_string(simOutput_.simCode_) +
            (simWireMatches_ ? "/wire-ok" : "/wire-error") + (matches ? "/body-ok" : "/body-error"));
    }
};
} // namespace SimGuard
#endif // SIM_TEST_EUICC_BPP_SCENARIO_H
