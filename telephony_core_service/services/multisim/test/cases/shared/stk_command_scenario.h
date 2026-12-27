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
 * Shared STK command scenario for Legacy and Target (P4.3-T01).
 * Every row is one Envelope / Terminal Response / Call Setup command with a fixed
 * modem reply mode, slot and vendor-hook state; the compared text is the Legacy
 * result label, the number of modem sends and the number of vendor-hook calls.
 * Expectations were recorded from the real StkManager/StkController on the Host.
 */
#ifndef SIM_TEST_STK_COMMAND_SCENARIO_H
#define SIM_TEST_STK_COMMAND_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Client command under test. */
enum class StkCommand { Envelope, TerminalResponse, CallSetup };
/** @brief Modem reply the controlled RIL produces for one command. */
enum class StkReplyMode { Ok, RilError, None };

/** @brief One named STK command case with its Legacy-measured observation. */
struct StkCommandCase {
    const char *simName_;
    StkCommand simCommand_;
    const char *simCommandBytes_;
    bool simAccept_;
    StkReplyMode simReply_;
    int simSlot_;
    bool simWithExtHook_;
    const char *simExpected_;
};

/**
 * @brief Legacy-measured cases. Slot 1 holds the card, slot 0 is empty and slot -1 is invalid,
 * matching the single-card bootstrap of the real graph and the Target fake port.
 */
inline constexpr StkCommandCase kStkCommandCases[] = {
    {"envelope-ok", StkCommand::Envelope, "80D20100", false, StkReplyMode::Ok, 1, false, "SUCCESS ril=1 ext=0"},
    {"envelope-ril-error", StkCommand::Envelope, "80D20100", false, StkReplyMode::RilError, 1, false,
     "SUCCESS ril=1 ext=0"},
    {"envelope-timeout", StkCommand::Envelope, "80D20100", false, StkReplyMode::None, 1, false,
     "RIL_CMD_FAIL ril=1 ext=0"},
    {"envelope-no-card", StkCommand::Envelope, "80D20100", false, StkReplyMode::Ok, 0, false,
     "NO_SIM_CARD ril=0 ext=0"},
    {"envelope-invalid-slot", StkCommand::Envelope, "80D20100", false, StkReplyMode::Ok, -1, false,
     "LOCAL_PTR_NULL ril=0 ext=0"},
    {"terminal-ok", StkCommand::TerminalResponse, "0100", false, StkReplyMode::Ok, 1, false, "SUCCESS ril=1 ext=0"},
    {"terminal-ril-error", StkCommand::TerminalResponse, "0100", false, StkReplyMode::RilError, 1, false,
     "SUCCESS ril=1 ext=0"},
    {"terminal-timeout", StkCommand::TerminalResponse, "0100", false, StkReplyMode::None, 1, false,
     "RIL_CMD_FAIL ril=1 ext=0"},
    {"terminal-user-confirm-no-hook", StkCommand::TerminalResponse, "0000", false, StkReplyMode::Ok, 1, false,
     "SUCCESS ril=0 ext=0"},
    {"terminal-user-confirm-hook", StkCommand::TerminalResponse, "0000", false, StkReplyMode::Ok, 1, true,
     "SUCCESS ril=0 ext=1"},
    {"call-setup-accept", StkCommand::CallSetup, "", true, StkReplyMode::Ok, 1, false, "SUCCESS ril=1 ext=0"},
    {"call-setup-decline", StkCommand::CallSetup, "", false, StkReplyMode::Ok, 1, false, "SUCCESS ril=1 ext=0"},
    {"call-setup-ril-error", StkCommand::CallSetup, "", true, StkReplyMode::RilError, 1, false, "FAIL ril=1 ext=0"},
    {"call-setup-timeout", StkCommand::CallSetup, "", true, StkReplyMode::None, 1, false, "FAIL ril=1 ext=0"},
    {"call-setup-no-card", StkCommand::CallSetup, "", true, StkReplyMode::Ok, 0, false, "NO_SIM_CARD ril=0 ext=0"},
    {"call-setup-invalid-slot", StkCommand::CallSetup, "", true, StkReplyMode::Ok, -1, false,
     "SLOTID_INVALID ril=0 ext=0"},
};

/** @brief Source label of every row; backend_capabilities.json row_sources binds it to this scenario. */
inline constexpr const char *STK_ROW_SOURCE = "SendStkCommand";
/** @brief Digest of the reviewed STK command cases (row names, inputs and states). */
inline constexpr uint64_t STK_COMMAND_INPUTS = 0xC5FB268B96AB2504ULL;

/**
 * @brief Runs the shared STK command trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Sends one case through the real backend entry.
 * @param[in] read Returns "LABEL ril=N ext=M" after the case ran.
 */
template<class Act, class Read>
void ExerciseStkCommands(BehaviorSide side, Act act, Read read)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &commandCase : kStkCommandCases) {
        act(commandCase);
        operations += std::string(operations.empty() ? "" : " > ") + commandCase.simName_;
        trace.Check(STK_ROW_SOURCE, commandCase.simName_, operations, commandCase.simExpected_, read());
    }
    trace.Publish(0, STK_COMMAND_INPUTS);
}
} // namespace SimGuard
#endif
