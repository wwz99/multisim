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
/** @file Exercises local BPP installation over the real channel with independent device-effect evidence. */

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <variant>

#include "../../shared/euicc_bpp_scenario.h"
#include "card/esim/provisioning/euicc_provisioning.h"
#include "device/resource/resource_barrier.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using Row = SimGuard::BppTestScenario;
using Admission = SimProvisioningAdmission;
using Action = SimEuiccAction;
constexpr SimRuntimeEpoch EPOCH {53, 22};
constexpr auto RESPONSE = SimEuiccApduEvent::RESPONSE;
constexpr char MINIMAL[] = "vzYFowOGAVU=";
constexpr bool MEP_DISABLED = false;

/** @brief Records reentrant grant deliveries on one sparse session. The device barrier outlives the file.
 * @note Concurrent cases join all workers before reading the port snapshots or tearing down the route.
 */
class RecordingBppPort final : public SimEuiccChannelPort {
public:
    /** @brief Establishes a synthetic device domain, independent of the application slot. */
    RecordingBppPort()
    {
        EXPECT_TRUE(simBarrier_.RegisterForInitialCheck(simKey_));
        EXPECT_TRUE(simBarrier_.AcceptInitialRecoveryEvidence(simKey_, {EPOCH, true, true}));
    }

    /** @brief Gives each external task an independent waiter, local request and parent.
     * @return Fresh request bound to the original application generation.
     */
    SimDownloadRequest Request()
    {
        const auto id = ++simRequests_;
        const SimStepRef step {{id, EPOCH, SimRequestOwner::LocalCard}, 4, 2};
        const SimStepRef parent {{id + 50, EPOCH, SimRequestOwner::LegacyBridge}, 3, 1};
        return {{step, parent, simSession_.simApplication_, simSession_,
            {SimSynchronousCompletionRoute {{id}}, false}}, 3};
    }

    /** @brief Admits exactly one write-qualified device lease before reporting the channel number inline.
     * @see SimEuiccChannelPort::TryOpen
     */
    bool TryOpen(const SimEuiccOpenCommand &command) override
    {
        ++simOpens_;
        EXPECT_EQ(command.simWaitMilliseconds_, 8000u);
        EXPECT_TRUE(command.simAid_ == u"A0000005591010FFFFFFFF8900000100");
        EXPECT_FALSE(command.simCommandPort_);
        auto acquired = simBarrier_.Acquire({simKey_}, command.simOriginal_.simStep_,
            SimEffectRequirement::VerifyWriteEffect);
        if (!acquired) {
            return false;
        }
        simLease_ = std::move(acquired);
        simOriginal_ = command.simOriginal_;
        EXPECT_TRUE(simBarrier_.MarkSent(*simLease_));
        if (!simDelayOpen_) {
            EXPECT_TRUE(simChannel_.CompleteOpen(simOriginal_, simChannelId_, simSession_));
        }
        return true;
    }

    /** @brief Routes the grant on the original file, including same-AID steps delivered during an APDU reply.
     * @see SimEuiccChannelPort::FinishWait
     */
    void FinishWait(const SimEuiccOpenRef &original, SimEuiccOpenResult result) override
    {
        ++simGrants_;
        if (simExpireOnGrant_) {
            EXPECT_EQ(simCard_.ExpireBppApdu(*simExpireOnGrant_, 20000).simAction_.simAction_, Action::NONE);
        }
        simUpdate_ = simCard_.OnOpen(original, result, simSession_);
    }

    /** @brief Records cleanup of a channel acquired after the waiter left.
     * @see SimEuiccChannelPort::CloseSpare
     */
    void CloseSpare(const SimEuiccOpenRef &original, int32_t channelId) override
    {
        EXPECT_TRUE(original == simOriginal_);
        EXPECT_EQ(channelId, simChannelId_);
        ++simSpares_;
    }

    /** @brief Supplies separate device reconciliation after the local waiter has completed.
     * @param[in] effect Synthetic device observation independent of the public BPP result.
     */
    void End(SimEffectKnowledge effect)
    {
        ASSERT_TRUE(simLease_);
        const auto &step = simOriginal_.simStep_;
        EXPECT_FALSE(simBarrier_.Complete(*simLease_, {step, SimEffectKnowledge::Unknown, true, true}));
        EXPECT_FALSE(simChannel_.ConfirmEnd({simOriginal_, simChannelId_, true, false}));
        ASSERT_TRUE(simBarrier_.Complete(*simLease_, {step, effect, true, true}));
        EXPECT_TRUE(simChannel_.ConfirmEnd({simOriginal_, simChannelId_, true, true}));
        simLease_.reset();
    }

    /** @brief Delivers one synthetic modem event, preserving a continuation handed off inline.
     * @param[in] row Frozen card inputs.
     * @param[in,out] observed Actual wire sequence and counts for the current request.
     */
    void Exchange(const Row &row, SimGuard::BppObservation &observed)
    {
        const auto wire = simUpdate_.simAction_;
        const auto &header = wire.simHeader_;
        EXPECT_TRUE(wire.simRef_.simLease_ == simOriginal_);
        EXPECT_EQ(wire.simRef_.simChannelId_, 7);
        EXPECT_EQ(wire.simWaitMilliseconds_, header.simInstruction_ == 0xC0 ? 0u : 20000u);
        const size_t index = observed.simSends_;
        observed.Record(row, {header.simType_, header.simInstruction_, header.simP1_, header.simP2_, header.simP3_},
            wire.simHex_);
        if (row.simReply_ == Row::Reply::TIMEOUT && index == 1) {
            EXPECT_EQ(simCard_.CompleteBppApdu(wire.simRef_, {SimEuiccApduEvent::SUBMISSION_FAILED},
                simSession_).simAction_.simAction_, Action::NONE);
            EXPECT_EQ(simCard_.ExpireBppApdu(wire.simRef_, 19999).simAction_.simAction_, Action::NONE);
            simUpdate_ = simCard_.ExpireBppApdu(wire.simRef_, 20000);
            return;
        }
        const auto response = row.Respond(index);
        const auto event = row.simReply_ == Row::Reply::MISSING && index == 0 ?
            SimEuiccApduEvent::MISSING_PAYLOAD : RESPONSE;
        auto next = simCard_.CompleteBppApdu(wire.simRef_, {event, response.simSw1_, response.simSw2_,
            response.simBody_}, simSession_);
        if (next.simAction_.simAction_ != Action::NONE) {
            simUpdate_ = std::move(next);
        }
    }

    /** @brief Runs one installation through the original channel, then checks the external task route.
     * @param[in] row Borrowed synthetic package and card replies.
     * @return Observed caller fields and command counts, with the lease reconciled separately.
     */
    SimGuard::BppObservation Run(const Row &row)
    {
        const auto request = Request();
        const auto opens = simOpens_;
        simChannelId_ = row.simReply_ == Row::Reply::OPEN_FAILURE ? 0 : 7;
        EXPECT_EQ(simCard_.LoadBoundProfilePackage(request, row.simPackage_), Admission::ACCEPTED);
        SimGuard::BppObservation observed;
        while (simUpdate_.simAction_.simAction_ == Action::TRANSMIT && observed.simSends_ <= row.simCommands_.size()) {
            Exchange(row, observed);
        }
        EXPECT_EQ(simOpens_, opens + 1);
        if (simUpdate_.simAction_.simAction_ == Action::CLOSE) {
            ++observed.simCloses_;
            const auto close = simUpdate_.simAction_.simRef_;
            simUpdate_ = simCard_.CompleteClose(close, simSession_);
            EXPECT_FALSE(simCard_.CompleteClose(close, simSession_).simCompletion_);
        }
        const auto &completion = simUpdate_.simCompletion_;
        if (completion && completion->simBody_ && completion->simBody_->simNotification_) {
            const auto &route = completion->simOriginal_.simContext_;
            EXPECT_TRUE(route.simStep_ == request.simContext_.simStep_);
            EXPECT_TRUE(route.simParent_ == request.simContext_.simParent_);
            EXPECT_EQ(completion->simOriginal_.simPortIndex_, 3);
            const auto *waiter = std::get_if<SimSynchronousCompletionRoute>(&route.simCompletion_.simRoute_);
            EXPECT_TRUE(waiter && waiter->simWaiter_.simValue_ == request.simContext_.simStep_.simRequest_.simValue_);
            const auto &body = *completion->simBody_;
            const auto &meta = *body.simNotification_;
            observed.simOutput_ = {body.simCode_, body.simResponse_, meta.simSequence_, meta.simOperation_,
                meta.simAddress_, meta.simIccid_};
            EXPECT_EQ(meta.simComplete_, row.simExpected_.simCode_ == 0 && !row.simExpected_.simIccid_.empty());
            if (row.simReply_ == Row::Reply::TIMEOUT) {
                EXPECT_EQ(completion->simLastBppTransfer_, SimEuiccApduStatus::TIMEOUT);
            }
            if (row.simReply_ == Row::Reply::EARLY) {
                EXPECT_EQ(completion->simLastBppTransfer_, SimEuiccApduStatus::CARD_ERROR);
            }
        }
        End(SimEffectKnowledge::ConfirmedNotApplied);
        return observed;
    }

    const SimSessionRef simSession_ {EPOCH, {{41}, "euicc-app"}, 19};
    const SimResourceKey simKey_ {"euicc-device"};
    SimResourceBarrier simBarrier_ {EPOCH};
    std::optional<SimResourceLease> simLease_;
    SimEuiccChannel simChannel_ {simSession_, *this, MEP_DISABLED};
    SimEuiccProvisioning simCard_ {simChannel_, simSession_, SimVerifiedPortRoute {"euicc-device", 3, 5}};
    SimEuiccOpenRef simOriginal_ {};
    SimProvisioningUpdate simUpdate_;
    std::optional<SimEuiccCommandRef> simExpireOnGrant_;
    uint64_t simRequests_ = 0;
    int32_t simChannelId_ = 7;
    int simOpens_ = 0;
    int simSpares_ = 0;
    int simGrants_ = 0;
    bool simDelayOpen_ = false;
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T02.PreservesCharacterizedBehavior
// business: BPP wire and response parity
// preconditions: Sparse Card session and controlled device evidence
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::LoadBoundProfilePackage
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::LoadBoundProfilePackage → Submit → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingBppPort with a real write-qualified barrier
// assertions: Check 24 ordered exchanges and complete or partial outputs
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::LoadBoundProfilePackage
// coverage_boundary: Local Card Host only. External download and native installation remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T02, PreservesCharacterizedBehavior)
{
    RecordingBppPort port;
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    for (const auto &row : SimGuard::BppRows()) {
        port.Run(row).Check(row, trace);
    }
    trace.Publish(0, SimGuard::BPP_INPUT_DIGEST);
    port.simCard_.Stop();
    EXPECT_TRUE(port.simCard_.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T02.StaleWireAndLeaseCannotSettleSuccessor
// business: Repeated channel number and a delayed reply
// preconditions: Sparse Card session and controlled device evidence
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::LoadBoundProfilePackage
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::LoadBoundProfilePackage → Submit → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingBppPort with a real write-qualified barrier
// assertions: Reject incorrect attempts, duplicate fragments and predecessor timers
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::LoadBoundProfilePackage
// coverage_boundary: Local Card Host only. External download and native installation remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T02, StaleWireAndLeaseCannotSettleSuccessor)
{
    RecordingBppPort port;
    auto &card = port.simCard_;
    const auto &session = port.simSession_;
    const auto first = port.Request();
    ASSERT_EQ(card.LoadBoundProfilePackage(first, MINIMAL), Admission::ACCEPTED);
    const auto block = port.simUpdate_.simAction_.simRef_;
    const SimEuiccApduReply ack {RESPONSE, 0x90, 0};
    auto wrong = block;
    ++wrong.simCaller_.simStep_.simAttempt_;
    EXPECT_EQ(card.CompleteBppApdu(wrong, ack, session).simAction_.simAction_, Action::NONE);
    EXPECT_EQ(card.LoadBoundProfilePackage(port.Request(), MINIMAL), Admission::REJECTED);
    EXPECT_EQ(card.CompleteBppApdu(block, ack, session).simAction_.simAction_, Action::NONE);
    const auto second = port.simUpdate_.simAction_.simRef_;
    ASSERT_NE(second.simSequence_, block.simSequence_);
    EXPECT_TRUE(second.simLease_ == block.simLease_);
    EXPECT_EQ(card.ExpireBppApdu(block, 20000).simAction_.simAction_, Action::NONE);
    EXPECT_EQ(card.CompleteBppApdu(block, ack, session).simAction_.simAction_, Action::NONE);
    EXPECT_EQ(port.simGrants_, 2);
    EXPECT_EQ(card.OnOpen(second.simCaller_, {SimEuiccOpenCode::OK, 7}, session).simAction_.simAction_, Action::NONE);
    const auto close = card.CompleteBppApdu(second, ack, session).simAction_;
    ASSERT_EQ(close.simAction_, Action::CLOSE);
    const auto retry = card.ExpireClose(close.simRef_, 4000, SimEuiccCloseRetry::SAFE_ON_ORIGINAL_LEASE, session);
    ASSERT_EQ(retry.simAction_.simAction_, Action::CLOSE);
    EXPECT_FALSE(card.CompleteClose(close.simRef_, session).simCompletion_);
    ASSERT_TRUE(card.CompleteClose(retry.simAction_.simRef_, session).simCompletion_);
    EXPECT_EQ(card.LoadBoundProfilePackage(port.Request(), MINIMAL), Admission::REJECTED);
    port.End(SimEffectKnowledge::ConfirmedApplied);

    const auto successor = port.Request();
    ASSERT_EQ(card.LoadBoundProfilePackage(successor, MINIMAL), Admission::ACCEPTED);
    const auto active = port.simUpdate_.simAction_.simRef_;
    EXPECT_EQ(active.simChannelId_, block.simChannelId_);
    EXPECT_FALSE(card.CompleteClose(retry.simAction_.simRef_, session).simCompletion_);
    EXPECT_EQ(card.CompleteBppApdu(second, ack, session).simAction_.simAction_, Action::NONE);
    EXPECT_EQ(card.ExpireBppApdu(block, 20000).simAction_.simAction_, Action::NONE);
    EXPECT_FALSE(card.OnOpen(block.simLease_, {SimEuiccOpenCode::OPEN_FAILED}, session).simCompletion_);
    const auto cleanup = card.ExpireBppApdu(active, 20000);
    const auto delivered = card.CompleteClose(cleanup.simAction_.simRef_, session);
    ASSERT_TRUE(delivered.simCompletion_ && delivered.simCompletion_->simBody_);
    EXPECT_TRUE(delivered.simCompletion_->simOriginal_.simContext_.simStep_ == successor.simContext_.simStep_);
    EXPECT_TRUE(delivered.simCompletion_->simBody_->simResponse_.empty());
    port.End(SimEffectKnowledge::ConfirmedNotApplied);
    card.Stop();
    EXPECT_TRUE(card.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T02.OriginalDeadlineCoversContinuation
// business: Original block budget across GET RESPONSE
// preconditions: Sparse Card session and controlled device evidence
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::LoadBoundProfilePackage
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::LoadBoundProfilePackage → Submit → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingBppPort with a real write-qualified barrier
// assertions: One close and a silent default even during inline grant reentry
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::LoadBoundProfilePackage
// coverage_boundary: Local Card Host only. External download and native installation remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T02, OriginalDeadlineCoversContinuation)
{
    for (bool duringGrant : {false, true}) {
        RecordingBppPort port;
        auto &card = port.simCard_;
        ASSERT_EQ(card.LoadBoundProfilePackage(port.Request(), MINIMAL), Admission::ACCEPTED);
        const auto block = port.simUpdate_.simAction_.simRef_;
        if (duringGrant) {
            port.simExpireOnGrant_ = block;
        }
        const auto more = card.CompleteBppApdu(block, {RESPONSE, 0x61, 3, "BF3703"}, port.simSession_);
        EXPECT_EQ(more.simAction_.simAction_, Action::NONE);
        auto close = port.simUpdate_.simAction_;
        if (!duringGrant) {
            const auto continuation = close;
            ASSERT_EQ(continuation.simAction_, Action::TRANSMIT);
            EXPECT_EQ(continuation.simWaitMilliseconds_, 0u);
            EXPECT_EQ(card.ExpireBppApdu(continuation.simRef_, 20000).simAction_.simAction_, Action::NONE);
            close = card.ExpireBppApdu(block, 20000).simAction_;
            EXPECT_EQ(card.CompleteBppApdu(continuation.simRef_, {RESPONSE, 0x90, 0, "BF2700"},
                port.simSession_).simAction_.simAction_, Action::NONE);
        }
        ASSERT_EQ(close.simAction_, Action::CLOSE);
        const auto done = card.ExpireClose(close.simRef_, 8000, SimEuiccCloseRetry::UNRESOLVED, port.simSession_);
        ASSERT_TRUE(done.simCompletion_ && done.simCompletion_->simBody_);
        EXPECT_EQ(done.simCompletion_->simLastBppTransfer_, SimEuiccApduStatus::TIMEOUT);
        EXPECT_TRUE(done.simCompletion_->simBody_->simResponse_.empty());
        EXPECT_EQ(done.simCompletion_->simBody_->simCode_, 0);
        card.Stop();
        EXPECT_FALSE(card.IsDrained());
        port.End(SimEffectKnowledge::ConfirmedNotApplied);
        EXPECT_TRUE(card.IsDrained());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T02.CardReplacementAndLateOpen
// business: Replacement and open abandonment
// preconditions: Sparse Card session and controlled device evidence
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::LoadBoundProfilePackage
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::LoadBoundProfilePackage → Submit → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingBppPort with a real write-qualified barrier
// assertions: No invalidated output, one spare close and separate resource drain
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::LoadBoundProfilePackage
// coverage_boundary: Local Card Host only. External download and native installation remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T02, CardReplacementAndLateOpen)
{
    RecordingBppPort port;
    auto &card = port.simCard_;
    auto replaced = port.simSession_;
    ++replaced.simSessionGeneration_;
    auto wrong = port.Request();
    wrong.simContext_.simSentSession_ = replaced;
    EXPECT_EQ(card.LoadBoundProfilePackage(wrong, MINIMAL), Admission::REJECTED);
    wrong = port.Request();
    wrong.simContext_.simStep_.simRequest_.simOwner_ = SimRequestOwner::LegacyBridge;
    EXPECT_EQ(card.LoadBoundProfilePackage(wrong, MINIMAL), Admission::REJECTED);
    EXPECT_EQ(port.simOpens_, 0);

    ASSERT_EQ(card.LoadBoundProfilePackage(port.Request(), MINIMAL), Admission::ACCEPTED);
    const auto wire = port.simUpdate_.simAction_.simRef_;
    const auto closed = card.CompleteBppApdu(wire, {RESPONSE, 0x90, 0, "BF3700"}, replaced);
    ASSERT_EQ(closed.simAction_.simAction_, Action::CLOSE);
    const auto retired = card.CompleteClose(closed.simAction_.simRef_, port.simSession_);
    ASSERT_TRUE(retired.simCompletion_);
    EXPECT_FALSE(retired.simCompletion_->simBody_);
    port.End(SimEffectKnowledge::ConfirmedNotApplied);

    port.simDelayOpen_ = true;
    ASSERT_EQ(card.LoadBoundProfilePackage(port.Request(), MINIMAL), Admission::ACCEPTED);
    card.Stop();
    ASSERT_TRUE(port.simUpdate_.simCompletion_);
    EXPECT_FALSE(port.simUpdate_.simCompletion_->simBody_);
    EXPECT_FALSE(card.IsDrained());
    ASSERT_TRUE(port.simChannel_.CompleteOpen(port.simOriginal_, 7, replaced));
    EXPECT_EQ(port.simSpares_, 1);
    EXPECT_FALSE(port.simChannel_.CompleteOpen(port.simOriginal_, 7, replaced));
    port.End(SimEffectKnowledge::ConfirmedNotApplied);
    EXPECT_TRUE(card.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T02.StopAndDeadlineRaceLastReply
// business: Concurrent Stop and final block settlement
// preconditions: Sparse Card session and controlled device evidence
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::LoadBoundProfilePackage
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::LoadBoundProfilePackage → Submit → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingBppPort with a real write-qualified barrier
// assertions: Exactly one cleanup and no caller data after shutdown
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::LoadBoundProfilePackage
// coverage_boundary: Local Card Host only. External download and native installation remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T02, StopAndDeadlineRaceLastReply)
{
    RecordingBppPort port;
    auto &card = port.simCard_;
    ASSERT_EQ(card.LoadBoundProfilePackage(port.Request(), MINIMAL), Admission::ACCEPTED);
    const auto first = port.simUpdate_.simAction_.simRef_;
    EXPECT_EQ(card.CompleteBppApdu(first, {RESPONSE, 0x90, 0}, port.simSession_).simAction_.simAction_, Action::NONE);
    const auto last = port.simUpdate_.simAction_.simRef_;
    ASSERT_NE(first.simSequence_, last.simSequence_);
    SimProvisioningUpdate deadline;
    // Each worker holds its own wire association. Join before inspecting either outcome or releasing the port.
    std::thread timer([&card, &deadline, last] { deadline = card.ExpireBppApdu(last, 20000); });
    std::thread stop([&card] { card.Stop(); });
    const auto reply = card.CompleteBppApdu(last, {RESPONSE, 0x90, 0, "BF3700"}, port.simSession_);
    timer.join();
    stop.join();
    const bool replyWon = reply.simAction_.simAction_ == Action::CLOSE;
    ASSERT_NE(replyWon, deadline.simAction_.simAction_ == Action::CLOSE);
    const auto close = replyWon ? reply.simAction_.simRef_ : deadline.simAction_.simRef_;
    const auto done = card.CompleteClose(close, port.simSession_);
    ASSERT_TRUE(done.simCompletion_);
    EXPECT_FALSE(done.simCompletion_->simBody_);
    EXPECT_FALSE(card.CompleteClose(close, port.simSession_).simCompletion_);
    EXPECT_EQ(card.LoadBoundProfilePackage(port.Request(), MINIMAL), Admission::REJECTED);
    EXPECT_FALSE(card.IsDrained());
    port.End(SimEffectKnowledge::ConfirmedApplied);
    EXPECT_TRUE(card.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T02.PackageAndMetadataBounds
// business: Package length and metadata boundaries
// preconditions: Synthetic package and response fields
// level: component_integration
// entry_type: direct_component
// production_entry: EncodeBppSegments
// production_source: card/esim/provisioning/provisioning_codec.cpp
// call_chain: EncodeBppSegments → ReadNode
// test_doubles: None
// assertions: Reject excess and truncated ranges while keeping the original response
// breakpoints: card/esim/provisioning/provisioning_codec.cpp#EncodeBppSegments
// coverage_boundary: Local Card Host only. External download and native installation remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T02, PackageAndMetadataBounds)
{
    EXPECT_TRUE(EncodeBppSegments("").empty());
    EXPECT_EQ(EncodeBppSegments("vzYFowOGAVU=\n").size(), 2u);
    EXPECT_TRUE(EncodeBppSegments("vzaE/////w==").empty());
    EXPECT_TRUE(EncodeBppSegments(std::string(327684, 'A')).empty());
    // Exercise minimal length re-encoding on either side of a 255-byte STORE DATA boundary.
    const auto exact = EncodeBppSegments("vzaCAQKjgf+Ggfw" + std::string(336, 'A') + "=");
    ASSERT_EQ(exact.size(), 2u);
    EXPECT_TRUE(exact[0] == "A381FF" && exact[1].size() == 510);
    const auto extra = EncodeBppSegments("vzaCAQSjggEAhoH9" + std::string(338, 'A') + "==");
    ASSERT_EQ(extra.size(), 2u);
    EXPECT_TRUE(extra[0] == "A3820100" && extra[1].size() == 512);
    const auto maximum = EncodeBppSegments("vzaDA7/6o4MDv/WGgwO/8" + std::string(327659, 'A'));
    ASSERT_EQ(maximum.size(), 2u);
    EXPECT_TRUE(maximum[0] == "A38303BFF5" && maximum[1].size() == 491498u);
    const auto receipt = DecodeBppReceipt("BF3709BF2706BF2F03800107");
    ASSERT_TRUE(receipt.simNotification_);
    EXPECT_EQ(receipt.simNotification_->simSequence_, 7);
    EXPECT_FALSE(receipt.simNotification_->simComplete_);
    for (const auto &hex : {"01", "BF37FF", "BF3710", "BF3703BF2701", "BF37F"}) {
        const auto partial = DecodeBppReceipt(hex);
        ASSERT_TRUE(partial.simNotification_);
        EXPECT_FALSE(partial.simNotification_->simComplete_);
        EXPECT_TRUE(partial.simResponse_ == hex);
    }
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
