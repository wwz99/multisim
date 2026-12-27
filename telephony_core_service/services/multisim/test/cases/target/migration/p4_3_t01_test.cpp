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

/** @file Drives the Card STK command runtime against the shared STK command scenario and the late-reply contract. */
#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>

#include "../../shared/stk_command_scenario.h"
#include "card/stk/stk_command_runtime.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using namespace SimGuard;
using Outcome = SimStkCommandOutcome;
using Kind = SimStkCommandKind;

/**
 * @brief Controlled modem, card presence and vendor hook behind SimStkCommandPort.
 *
 * Slot 1 holds the card, slot 0 is empty and slot -1 is invalid, matching the Legacy driver
 * after it made slot 0 cardless. Replies are settled synchronously from Send() unless the
 * scenario holds them.
 */
class FakeStkCommandPort final : public SimStkCommandPort {
public:
    bool IsValidSlot(SimSlotId slot) const override
    {
        return slot.simLegacySlotId_ == 0 || slot.simLegacySlotId_ == 1;
    }

    bool HasCard(SimSlotId slot) const override
    {
        return slot.simLegacySlotId_ == 1;
    }

    void Send(SimSlotId slot, Kind kind, const std::string &command, bool accept, uint64_t sequence) override
    {
        ++simSends_;
        simLastKind_ = kind;
        simLastCommand_ = command;
        simLastAccept_ = accept;
        simLastSequence_ = sequence;
        if (simHoldReplies_ || simReplyMode_ == StkReplyMode::None) {
            return;
        }
        simOwner_->Complete(slot, kind, sequence, simReplyMode_ == StkReplyMode::Ok);
    }

    bool ForwardUserConfirmation(SimSlotId, const std::string &) override
    {
        ++simExtOffers_;
        if (!simExtHookRegistered_) {
            return false;
        }
        ++simExtCalls_;
        return true;
    }

    /** @brief Arms the reply mode of the next case and resets its counters. */
    void Arm(StkReplyMode mode)
    {
        simReplyMode_ = mode;
        simSends_ = 0;
        simExtCalls_ = 0;
    }

    SimStkCommandRuntime *simOwner_ {nullptr};
    bool simHoldReplies_ {false};
    bool simExtHookRegistered_ {false};
    int simSends_ {0};
    int simExtCalls_ {0};
    int simExtOffers_ {0};
    Kind simLastKind_ {Kind::ENVELOPE};
    std::string simLastCommand_;
    bool simLastAccept_ {false};
    uint64_t simLastSequence_ {0};

private:
    StkReplyMode simReplyMode_ {StkReplyMode::Ok};
};

/** @brief Formats the runtime outcome with the Legacy result label of the command kind. */
const char *LegacyLabel(Outcome outcome, Kind kind)
{
    switch (outcome) {
        case Outcome::OK:
            return "SUCCESS";
        case Outcome::REJECTED:
            return "FAIL";
        case Outcome::TIMEOUT:
            return kind == Kind::CALL_SETUP ? "FAIL" : "RIL_CMD_FAIL";
        case Outcome::NO_CARD:
            return "NO_SIM_CARD";
        case Outcome::INVALID_SLOT:
            return "SLOTID_INVALID";
        case Outcome::UNAVAILABLE:
            return "LOCAL_PTR_NULL";
    }
    return "UNKNOWN";
}

/**
 * @brief Runs one scenario case the way the module ingress will: submit, then read the record.
 * @return The admission failure, or the record's outcome once the controlled modem settled it or stayed silent.
 */
Outcome RunCase(SimStkCommandRuntime &runtime, const StkCommandCase &commandCase)
{
    const SimSlotId slot {commandCase.simSlot_};
    SimStkCommandSubmission submission {Outcome::UNAVAILABLE, std::nullopt};
    switch (commandCase.simCommand_) {
        case StkCommand::Envelope:
            submission = runtime.SubmitEnvelope(slot, commandCase.simCommandBytes_);
            break;
        case StkCommand::TerminalResponse:
            submission = runtime.SubmitTerminalResponse(slot, commandCase.simCommandBytes_);
            break;
        case StkCommand::CallSetup:
            submission = runtime.SubmitCallSetup(slot, commandCase.simAccept_);
            break;
    }
    if (submission.simAdmission_ != Outcome::OK || !submission.simSequence_) {
        return submission.simAdmission_;
    }
    return runtime.ReadResult(*submission.simSequence_);
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP43T01.StkCommandResults
// business: STK 命令结果契约 / STK Command Result Contract
// preconditions: 受控调制解调器、在位卡与厂商钩子的 SimStkCommandPort
// level: component_integration
// entry_type: direct_component
// production_entry: SimStkCommandRuntime::SubmitEnvelope
// production_source: card/stk/stk_command_runtime.cpp
// call_chain: SimStkCommandRuntime::SubmitEnvelope → SimStkCommandRuntime::Submit → SimStkCommandRuntime::Complete → SimStkCommandRuntime::ReadResult
// test_doubles: FakeStkCommandPort（同步回包、错误应答、无应答、钩子计数）
// assertions: trace.Check(envelope-ril-error) == "SUCCESS ril=1 ext=0" | trace.Check(call-setup-ril-error) == "FAIL ril=1 ext=0" | EXPECT_TRUE(runtime.IsWaiting(liveSequence)) << "STK_LATE_REPLY_SETTLED_NEXT"
// breakpoints: card/stk/stk_command_runtime.cpp#SimStkCommandRuntime::SubmitEnvelope
// coverage_boundary: 真实 RIL 路径、阻塞等待与公开 API 接线（P6.3-T02、P6.5）、厂商 EXT 实现、主动命令（P4.3-T02）
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP43T01, StkCommandResults)
{
    FakeStkCommandPort port;
    SimStkCommandRuntime runtime(port);
    port.simOwner_ = &runtime;
    constexpr SimSlotId slot {1};
    Outcome outcome = Outcome::OK;
    ExerciseStkCommands(BehaviorSide::Target, [&](const StkCommandCase &commandCase) {
        SCOPED_TRACE(commandCase.simName_);
        port.Arm(commandCase.simReply_);
        port.simExtHookRegistered_ = commandCase.simWithExtHook_;
        outcome = RunCase(runtime, commandCase);
    }, [&] {
        return std::string(LegacyLabel(outcome, port.simLastKind_)) + " ril=" + std::to_string(port.simSends_) +
            " ext=" + std::to_string(port.simExtCalls_);
    });
    // A user confirmation is offered to the hook even when none is registered, and never to the modem.
    EXPECT_EQ(port.simExtOffers_, 2);
    EXPECT_FALSE(runtime.HasPending());
    // A late reply for a retired command never settles the command waiting now (LD-20).
    port.Arm(StkReplyMode::None);
    const auto first = runtime.SubmitEnvelope(slot, "80D20100");
    ASSERT_TRUE(first.simSequence_);
    EXPECT_EQ(runtime.ReadResult(*first.simSequence_), Outcome::TIMEOUT);
    const uint64_t staleSequence = *first.simSequence_;
    port.Arm(StkReplyMode::Ok);
    port.simHoldReplies_ = true;
    const auto second = runtime.SubmitEnvelope(slot, "80D20200");
    ASSERT_TRUE(second.simSequence_);
    const uint64_t liveSequence = *second.simSequence_;
    EXPECT_NE(liveSequence, staleSequence);
    EXPECT_TRUE(runtime.IsWaiting(liveSequence));
    runtime.Complete(slot, Kind::ENVELOPE, staleSequence, true);
    EXPECT_TRUE(runtime.IsWaiting(liveSequence)) << "STK_LATE_REPLY_SETTLED_NEXT";
    runtime.Complete(slot, Kind::ENVELOPE, liveSequence, true);
    EXPECT_EQ(runtime.ReadResult(liveSequence), Outcome::OK);
    runtime.Complete(slot, Kind::ENVELOPE, liveSequence, true);
    EXPECT_FALSE(runtime.HasPending());
    // A reply of the wrong kind is stale as well.
    const auto third = runtime.SubmitCallSetup(slot, true);
    ASSERT_TRUE(third.simSequence_);
    runtime.Complete(slot, Kind::ENVELOPE, *third.simSequence_, true);
    EXPECT_TRUE(runtime.IsWaiting(*third.simSequence_));
    EXPECT_EQ(runtime.ReadResult(*third.simSequence_), Outcome::TIMEOUT);
}
} // namespace OHOS::Telephony::MultiSim
