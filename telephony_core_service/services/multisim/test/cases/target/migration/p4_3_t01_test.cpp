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

    bool ForwardUserConfirmation(SimSlotId slot, const std::string &command) override
    {
        ++simExtOffers_;
        simLastOfferSlot_ = slot;
        simLastOffer_ = command;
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
    SimSlotId simLastOfferSlot_ {-1};
    std::string simLastOffer_;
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
    EXPECT_TRUE(submission.simAdmission_ == Outcome::OK || !submission.simSequence_) << "STK_REFUSED_HAS_RECORD";
    if (submission.simAdmission_ != Outcome::OK || !submission.simSequence_) {
        return submission.simAdmission_;
    }
    return runtime.ReadResult(*submission.simSequence_);
}

/**
 * @brief Names the runtime kind of a scenario command.
 * @param[in] command Command of the shared scenario.
 * @return The kind that the modem request has to carry.
 */
Kind KindOf(StkCommand command)
{
    switch (command) {
        case StkCommand::Envelope:
            return Kind::ENVELOPE;
        case StkCommand::TerminalResponse:
            return Kind::TERMINAL_RESPONSE;
        case StkCommand::CallSetup:
            break;
    }
    return Kind::CALL_SETUP;
}

/**
 * @brief Checks that the modem request carries the kind, the bytes and the user answer of the scenario case.
 * @param[in] port Controlled modem that received the request.
 * @param[in] commandCase Case that was submitted.
 */
void VerifyModemRequest(const FakeStkCommandPort &port, const StkCommandCase &commandCase)
{
    EXPECT_EQ(port.simLastKind_, KindOf(commandCase.simCommand_)) << "STK_REQUEST_KIND";
    EXPECT_EQ(port.simLastCommand_, commandCase.simCommandBytes_) << "STK_REQUEST_BYTES";
    EXPECT_EQ(port.simLastAccept_, commandCase.simAccept_) << "STK_REQUEST_ANSWER";
}

/**
 * @brief Checks that a Terminal Response is refused by slot, then by card, before its prefix is read, as Legacy does.
 * @param[in] runtime Runtime under test.
 * @param[in] port Controlled modem and vendor hook, which must see none of the commands.
 */
void VerifyRefusedTerminalResponse(SimStkCommandRuntime &runtime, FakeStkCommandPort &port)
{
    port.Arm(StkReplyMode::Ok);
    const int offers = port.simExtOffers_;
    for (const char *command : {"0100", "0000"}) {
        SCOPED_TRACE(command);
        const auto invalidSlot = runtime.SubmitTerminalResponse(SimSlotId {-1}, command);
        EXPECT_TRUE(invalidSlot.simAdmission_ == Outcome::UNAVAILABLE && !invalidSlot.simSequence_);
        const auto noCard = runtime.SubmitTerminalResponse(SimSlotId {0}, command);
        EXPECT_TRUE(noCard.simAdmission_ == Outcome::NO_CARD && !noCard.simSequence_);
    }
    EXPECT_EQ(port.simSends_, 0);
    EXPECT_EQ(port.simExtOffers_, offers);
}

/**
 * @brief Checks that a reply settles only its own command, once, and that a result is read once.
 * @param[in] runtime Runtime under test; its port holds every reply.
 * @param[in] slot Slot that holds the card.
 */
void VerifyReplyOwnership(SimStkCommandRuntime &runtime, SimSlotId slot)
{
    const auto declined = runtime.SubmitCallSetup(slot, true);
    const auto other = runtime.SubmitEnvelope(slot, "80D20300");
    ASSERT_TRUE(declined.simSequence_ && other.simSequence_);
    EXPECT_TRUE(runtime.HasPending());
    runtime.Complete(SimSlotId {0}, Kind::CALL_SETUP, *declined.simSequence_, true);
    EXPECT_TRUE(runtime.IsWaiting(*declined.simSequence_)) << "STK_OTHER_SLOT_REPLY_SETTLED";
    runtime.Complete(slot, Kind::CALL_SETUP, *declined.simSequence_, false);
    EXPECT_FALSE(runtime.IsWaiting(*declined.simSequence_)) << "STK_SETTLED_COMMAND_STILL_WAITING";
    runtime.Complete(slot, Kind::CALL_SETUP, *declined.simSequence_, true);
    EXPECT_EQ(runtime.ReadResult(*declined.simSequence_), Outcome::REJECTED) << "STK_REPEATED_REPLY_REPLACED_RESULT";
    EXPECT_EQ(runtime.ReadResult(*declined.simSequence_), Outcome::TIMEOUT) << "STK_RESULT_READ_TWICE";
    EXPECT_FALSE(runtime.IsWaiting(*declined.simSequence_));
    EXPECT_TRUE(runtime.IsWaiting(*other.simSequence_)) << "STK_READ_RETIRED_ANOTHER_COMMAND";
    runtime.Complete(slot, Kind::ENVELOPE, *other.simSequence_, true);
    EXPECT_EQ(runtime.ReadResult(*other.simSequence_), Outcome::OK);
    EXPECT_FALSE(runtime.HasPending());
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
// assertions: trace.Check(envelope-ril-error) == "SUCCESS ril=1 ext=0" | trace.Check(call-setup-ril-error) == "FAIL ril=1 ext=0" | EXPECT_TRUE(runtime.IsWaiting(liveSequence)) << "STK_LATE_REPLY_SETTLED_NEXT" | VerifyModemRequest：类型、内容、用户应答 | VerifyRefusedTerminalResponse：先槽后卡，不看前缀 | VerifyReplyOwnership：错误槽、重复应答、只读一次、不影响其他命令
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
        if (port.simSends_ != 0) {
            VerifyModemRequest(port, commandCase);
        }
    }, [&] {
        return std::string(LegacyLabel(outcome, port.simLastKind_)) + " ril=" + std::to_string(port.simSends_) +
            " ext=" + std::to_string(port.simExtCalls_);
    });
    // A user confirmation is offered to the hook even when none is registered, and never to the modem.
    EXPECT_EQ(port.simExtOffers_, 2);
    EXPECT_TRUE(port.simLastOfferSlot_ == slot && port.simLastOffer_ == "0000") << "STK_CONFIRMATION_CHANGED";
    VerifyRefusedTerminalResponse(runtime, port);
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
    VerifyReplyOwnership(runtime, slot);
}
} // namespace OHOS::Telephony::MultiSim
