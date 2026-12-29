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
/** @file Exercises real Card APDU and close transitions with device evidence and deterministic block timers. */

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <thread>

#include "../../shared/euicc_apdu_compatibility_scenario.h"
#include "card/esim/channel/euicc_channel.h"
#include "device/resource/resource_barrier.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using SimGuard::ApduOperation;
constexpr SimRuntimeEpoch EPOCH {5, 12};
constexpr bool MEP_DISABLED = false;
constexpr auto SAFE = SimEuiccCloseRetry::SAFE_ON_ORIGINAL_LEASE;
constexpr auto UNKNOWN = SimEuiccCloseRetry::UNRESOLVED;
constexpr auto RESPONSE = SimEuiccApduEvent::RESPONSE;
constexpr auto FAILED = SimEuiccApduEvent::SUBMISSION_FAILED;
constexpr auto RAW = SimEuiccApduMode::RAW;
constexpr auto SPLIT = SimEuiccApduMode::SPLIT;
constexpr auto SINGLE = SimEuiccApduMode::SINGLE;

/** @brief Issues a distinct step on a sparse slot without treating the slot as a device domain.
 * @param[in] id Local caller identity.
 * @param[in] generation Application generation under test.
 * @return Full lease or caller association.
 */
SimEuiccOpenRef Request(uint64_t id, uint64_t generation = 9)
{
    return {{{id, EPOCH, SimRequestOwner::LocalCard}, 3, 1}, {EPOCH, {{43}, "card-app"}, generation}};
}

/** @brief Connects one ordinary or notification file to a real shared resource barrier.
 * @note Tests retain the barrier and route through all completions. Worker threads only call the channel.
 */
class RecordingApduPort final : public SimEuiccChannelPort {
public:
    /** @brief Borrows the device domain for the lifetime of this file.
     * @param[in] barrier Shared by all file priorities in this test.
     */
    explicit RecordingApduPort(SimResourceBarrier &barrier) : simBarrier_(barrier) {}

    /** @brief Records only requests admitted by the real barrier.
     * @see SimEuiccChannelPort::TryOpen
     */
    bool TryOpen(const SimEuiccOpenCommand &command) override
    {
        auto lease = simBarrier_.Acquire({simDomain_}, command.simOriginal_.simStep_,
            SimEffectRequirement::NoBusinessWrite);
        if (!lease) {
            return false;
        }
        EXPECT_TRUE(simBarrier_.MarkSent(*lease));
        simLease_ = lease;
        simOwner_ = command.simOriginal_;
        ++simOpens_;
        return true;
    }

    /** @brief Captures the client result independently from the retained lease.
     * @see SimEuiccChannelPort::FinishWait
     */
    void FinishWait(const SimEuiccOpenRef &original, SimEuiccOpenResult result) override
    {
        simWaiter_ = original;
        simResult_ = result;
    }

    /** @brief A normal close must never take the spare path.
     * @see SimEuiccChannelPort::CloseSpare
     */
    void CloseSpare(const SimEuiccOpenRef &, int32_t) override
    {
        ADD_FAILURE() << "unexpected spare close";
    }

    /** @brief Applies independent physical termination and reuse evidence to both owners.
     * @param[in,out] file Channel retaining this lease until confirmation.
     */
    void End(SimEuiccChannel &file)
    {
        ASSERT_TRUE(simLease_);
        ASSERT_TRUE(simBarrier_.Complete(*simLease_, {simOwner_.simStep_, SimEffectKnowledge::Unknown, true, true}));
        ASSERT_TRUE(file.ConfirmEnd({simOwner_, 7, true, true}));
        simLease_.reset();
    }

    SimResourceBarrier &simBarrier_;
    const SimResourceKey simDomain_ {"physical-euicc"};
    std::optional<SimResourceLease> simLease_;
    SimEuiccOpenRef simOwner_ {};
    SimEuiccOpenRef simWaiter_ {};
    SimEuiccOpenResult simResult_ {SimEuiccOpenCode::OPEN_FAILED};
    int simOpens_ = 0;
};

/** @brief Keeps Card, port and barrier alive in dependency order for one isolated row. */
struct ApduTestDriver {
    SimResourceBarrier simBarrier_ {EPOCH};
    RecordingApduPort simPort_ {simBarrier_};
    SimEuiccChannel simFile_ {Request(1).simSession_, simPort_, MEP_DISABLED};
    SimGuard::ApduObservation simObserved_;

    /** @brief Establishes a quiescent physical domain before admitting the first open. */
    ApduTestDriver()
    {
        EXPECT_TRUE(simBarrier_.RegisterForInitialCheck(simPort_.simDomain_));
        EXPECT_TRUE(simBarrier_.AcceptInitialRecoveryEvidence(simPort_.simDomain_, {EPOCH, true, true}));
    }

    /** @brief Opens a real file grant, then supplies the encoded caller command.
     * @param[in] apdu Raw, split or notification operation.
     * @param[in] request First selection on this file.
     * @return First command returned by Card.
     */
    SimEuiccChannelAction Start(const SimEuiccApdu &apdu, const SimEuiccOpenRef &request = Request(1))
    {
        EXPECT_TRUE(apdu.simMode_ == RAW ? simFile_.OpenForAid(request, u"A000") : simFile_.OpenExclusive(request));
        EXPECT_TRUE(simFile_.CompleteOpen(request, 7, request.simSession_));
        EXPECT_EQ(simPort_.simResult_.simCode_, SimEuiccOpenCode::OK);
        EXPECT_EQ(simPort_.simWaiter_, request);
        return simFile_.StartApdu(request, apdu);
    }

    /** @brief Captures the command that would go to RIL, including the actual lease association.
     * @param[in] action Card handoff before returning a controlled response.
     */
    void Observe(const SimEuiccChannelAction &action)
    {
        EXPECT_EQ(action.simRef_.simLease_, simPort_.simOwner_);
        EXPECT_EQ(action.simRef_.simChannelId_, 7);
        if (action.simAction_ == SimEuiccAction::CLOSE) {
            EXPECT_EQ(action.simWaitMilliseconds_, 4000U);
            ++simObserved_.simCloses_;
            return;
        }
        ASSERT_EQ(action.simAction_, SimEuiccAction::TRANSMIT);
        const auto &header = action.simHeader_;
        simObserved_.Record(header.simInstruction_, header.simP1_, header.simP2_, header.simP3_);
    }

    /** @brief Supplies raw status bytes and exercises wrong-AID, timed-out and late closes.
     * @param[in] operation Direct success or immediate RIL failure.
     */
    void RunDirect(ApduOperation operation)
    {
        SimEuiccApdu apdu {RAW, "0102"};
        if (operation == ApduOperation::RAW) {
            apdu.simOverride_ = SimEuiccApduHeader {0x81, 0xCA, 4, 5, 2};
        }
        auto action = Start(apdu);
        Observe(action);
        EXPECT_EQ(action.simHex_, "0102");
        EXPECT_EQ(action.simHeader_.simType_, apdu.simOverride_ ? 0x81 : 0x80);
        if (operation == ApduOperation::REJECT) {
            action = simFile_.CompleteApdu(action.simRef_, {FAILED}, Request(1).simSession_);
            Observe(action);
            auto finish = simFile_.CompleteClose(action.simRef_);
            EXPECT_EQ(finish.simAction_, SimEuiccAction::FINISH);
            simObserved_.simCode_ = finish.simResult_.simCode_;
            return;
        }
        const auto raw = simFile_.CompleteApdu(action.simRef_, {RESPONSE, 0x61, 3, "AB"}, Request(1).simSession_);
        EXPECT_EQ(raw.simAction_, SimEuiccAction::FINISH);
        EXPECT_EQ(raw.simResult_.simHex_, "AB");
        simObserved_.simCode_ = raw.simResult_.simCode_;
        const auto wrong = simFile_.CloseChannel(Request(2), u"B000");
        const auto first = simFile_.CloseChannel(Request(3), u"A000");
        Observe(first);
        const auto second = simFile_.ExpireClose(first.simRef_, 4000, SAFE);
        Observe(second);
        const auto closed = simFile_.ExpireClose(second.simRef_, 4000, UNKNOWN);
        EXPECT_EQ(closed.simAction_, SimEuiccAction::FINISH);
        const auto again = simFile_.CloseChannel(Request(4), u"A000");
        EXPECT_EQ(simFile_.CompleteClose(second.simRef_).simAction_, SimEuiccAction::NONE);
        simObserved_.simDetails_ = " sw=" + std::to_string(raw.simResult_.simSw1_) + "/" +
            std::to_string(raw.simResult_.simSw2_) + " bytes=" + std::to_string(raw.simResult_.simHex_.size()) +
            " wrong=" + std::to_string(wrong.simResult_.simCode_) + " close=" +
            std::to_string(closed.simResult_.simCode_) + " again=" + std::to_string(again.simResult_.simCode_);
    }

    /** @brief Drives the same encoded blocks and response bytes observed through PrepareDownload.
     * @param[in] operation Selects silence, error status or GET RESPONSE.
     */
    void RunBlocks(ApduOperation operation)
    {
        const std::string encoded = "BF2182010F02010102010104820102" + std::string(516, '0') + "020101";
        const auto first = Start({SPLIT, encoded});
        Observe(first);
        EXPECT_EQ(first.simHex_, encoded.substr(0, 510));
        EXPECT_EQ(first.simWaitMilliseconds_, 20000U);
        auto action = first;
        const auto current = Request(1).simSession_;
        if (operation == ApduOperation::SILENT) {
            action = simFile_.ExpireApdu(first.simRef_, 20000);
        } else {
            action = simFile_.CompleteApdu(first.simRef_, {RESPONSE, 0x90, 0}, current);
            Observe(action);
            EXPECT_EQ(action.simHex_, encoded.substr(510));
            EXPECT_EQ(simFile_.ExpireApdu(first.simRef_, 20000).simAction_, SimEuiccAction::NONE);
            if (operation == ApduOperation::MORE) {
                action = simFile_.CompleteApdu(action.simRef_, {RESPONSE, 0x61, 3, "BF2103"}, current);
                Observe(action);
                EXPECT_TRUE(action.simHex_.empty());
                EXPECT_EQ(action.simHeader_.simType_, 0);
                action = simFile_.CompleteApdu(action.simRef_, {RESPONSE, 0x90, 0, "020101"}, current);
            } else {
                action = simFile_.CompleteApdu(action.simRef_, {RESPONSE, 0x90, 1, "AB"}, current);
            }
        }
        Observe(action);
        const auto finish = simFile_.CompleteClose(action.simRef_);
        EXPECT_EQ(finish.simAction_, SimEuiccAction::FINISH);
        const auto &result = finish.simResult_;
        EXPECT_EQ(result.simHex_, operation == ApduOperation::MORE ? "BF2103020101" : "");
        simObserved_.simCode_ = result.simCode_;
        simObserved_.simDetails_ = " merged=" + std::to_string(!result.simHex_.empty());
    }

    /** @brief Completes the original physical lease separately from the observed operation.
     * @param[in] operation One fixed Legacy input row.
     * @return Observations from the real protocol after independent drain verification.
     */
    std::string Run(ApduOperation operation)
    {
        if (operation == ApduOperation::RAW || operation == ApduOperation::REJECT) {
            RunDirect(operation);
        } else {
            RunBlocks(operation);
        }
        simFile_.Stop();
        EXPECT_FALSE(simFile_.IsDrained());
        simPort_.End(simFile_);
        EXPECT_TRUE(simFile_.IsDrained());
        return simObserved_.Text();
    }
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP51T02.PreservesCharacterizedBehavior
// business: Raw APDU, long data and unconfirmed close
// preconditions: Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccChannel::StartApdu
// production_source: card/esim/channel/euicc_channel.cpp
// call_chain: SimEuiccChannel::StartApdu → SimEuiccChannel::CompleteApdu
// test_doubles: RecordingApduPort observes grants from a real SimResourceBarrier
// assertions: Compare five actual traces of wire commands, response data, failure and close effects
// breakpoints: card/esim/channel/euicc_channel.cpp#SimEuiccChannel::StartApdu | card/esim/channel/euicc_channel.cpp#SimEuiccChannel::CompleteApdu
// coverage_boundary: Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP51T02, PreservesCharacterizedBehavior)
{
    SimGuard::ExerciseApdu(SimGuard::BehaviorSide::Target, [](ApduOperation operation) {
        return ApduTestDriver().Run(operation);
    });
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP51T02.SharedLeaseSurvivesLocalClose
// business: Shared domain under close timeout and repeated Stop
// preconditions: Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccChannel::ExpireClose
// production_source: card/esim/channel/euicc_channel.cpp
// call_chain: SimEuiccChannel::ExpireClose → SimEuiccChannel::ConfirmEnd
// test_doubles: RecordingApduPort observes grants from a real SimResourceBarrier
// assertions: Do not reopen or drain until original device evidence, then admit low priority only once
// breakpoints: card/esim/channel/euicc_channel.cpp#SimEuiccChannel::ExpireClose | card/esim/channel/euicc_channel.cpp#SimEuiccChannel::ConfirmEnd
// coverage_boundary: Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP51T02, SharedLeaseSurvivesLocalClose)
{
    ApduTestDriver driver;
    auto &file = driver.simFile_;
    RecordingApduPort lowPort(driver.simBarrier_);
    const auto notification = Request(2);
    SimEuiccChannel low(notification.simSession_, lowPort, MEP_DISABLED);
    const auto raw = driver.Start({RAW, ""});
    EXPECT_EQ(raw.simHeader_.simP3_, 0);
    EXPECT_FALSE(low.OpenExclusive(notification));
    EXPECT_FALSE(file.ConfirmEnd({Request(1), 7, true, true}));
    EXPECT_EQ(file.ExpireApdu(raw.simRef_, 19999).simAction_, SimEuiccAction::NONE);
    const auto close = file.ExpireApdu(raw.simRef_, 20000);
    ASSERT_EQ(close.simAction_, SimEuiccAction::CLOSE);
    file.Stop();
    file.Stop();
    EXPECT_FALSE(file.OpenForAid(Request(3), u"A000"));
    EXPECT_EQ(file.ExpireClose(close.simRef_, 3999, SAFE).simAction_, SimEuiccAction::NONE);
    EXPECT_EQ(file.ExpireClose(close.simRef_, 4000, UNKNOWN).simAction_, SimEuiccAction::NONE);
    EXPECT_EQ(file.ExpireClose(close.simRef_, 7999, UNKNOWN).simAction_, SimEuiccAction::NONE);
    const auto result = file.ExpireClose(close.simRef_, 8000, UNKNOWN);
    EXPECT_EQ(result.simAction_, SimEuiccAction::FINISH);
    EXPECT_EQ(result.simResult_.simCode_, 10007);
    EXPECT_FALSE(file.IsDrained());
    EXPECT_FALSE(low.OpenExclusive(notification));
    EXPECT_FALSE(file.ConfirmEnd({Request(1), 7, false, true}));
    EXPECT_FALSE(file.ConfirmEnd({Request(1), 7, true, false}));
    EXPECT_FALSE(file.ConfirmEnd({notification, 7, true, true}));
    driver.simPort_.End(file);
    EXPECT_TRUE(file.IsDrained());
    ASSERT_TRUE(low.OpenExclusive(notification));
    ASSERT_TRUE(low.CompleteOpen(notification, 7, notification.simSession_));
    const auto read = low.StartApdu(notification, {SINGLE, "BF2800"});
    EXPECT_EQ(read.simHex_, "BF2800");
    EXPECT_EQ(low.CompleteClose(close.simRef_).simAction_, SimEuiccAction::NONE);
    const auto cleanup = low.CompleteApdu(read.simRef_, {RESPONSE, 0x6A, 0x82}, notification.simSession_);
    const auto error = low.CompleteClose(cleanup.simRef_);
    EXPECT_EQ(error.simRef_.simCaller_, notification);
    EXPECT_EQ(error.simResult_.simStatus_, SimEuiccApduStatus::CARD_ERROR);
    EXPECT_EQ(error.simResult_.simSw2_, 0x82);
    low.Stop();
    lowPort.End(low);
    EXPECT_TRUE(low.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP51T02.OneDeadlineAcrossReads
// business: Nested GET RESPONSE and swapped session
// preconditions: Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccChannel::CompleteApdu
// production_source: card/esim/channel/euicc_channel.cpp
// call_chain: SimEuiccChannel::CompleteApdu → SimEuiccChannel::ExpireApdu
// test_doubles: RecordingApduPort observes grants from a real SimResourceBarrier
// assertions: Only the current wire reply advances and the initial timer still expires the entire block
// breakpoints: card/esim/channel/euicc_channel.cpp#SimEuiccChannel::CompleteApdu | card/esim/channel/euicc_channel.cpp#SimEuiccChannel::ExpireApdu
// coverage_boundary: Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP51T02, OneDeadlineAcrossReads)
{
    ApduTestDriver driver;
    auto &file = driver.simFile_;
    const auto first = driver.Start({SPLIT, std::string(510, 'A')});
    EXPECT_EQ(first.simHeader_.simP1_, 0x91);
    const auto current = Request(1).simSession_;
    const SimEuiccApduReply partial {RESPONSE, 0x61, 0, "01"};
    auto stale = first.simRef_;
    ++stale.simCaller_.simStep_.simAttempt_;
    EXPECT_EQ(file.CompleteApdu(stale, partial, current).simAction_, SimEuiccAction::NONE);
    const auto next = file.CompleteApdu(first.simRef_, partial, current);
    EXPECT_EQ(next.simHeader_.simP3_, 0);
    EXPECT_EQ(next.simWaitMilliseconds_, 0U);
    EXPECT_EQ(file.CompleteApdu(first.simRef_, partial, current).simAction_, SimEuiccAction::NONE);
    const auto again = file.CompleteApdu(next.simRef_, partial, current);
    ASSERT_EQ(again.simAction_, SimEuiccAction::TRANSMIT);
    EXPECT_EQ(file.CompleteApdu(again.simRef_, {FAILED}, current).simAction_, SimEuiccAction::NONE);
    EXPECT_EQ(file.ExpireApdu(again.simRef_, 20000).simAction_, SimEuiccAction::NONE);
    const auto close = file.ExpireApdu(first.simRef_, 20000);
    ASSERT_EQ(close.simAction_, SimEuiccAction::CLOSE);
    EXPECT_EQ(file.CompleteApdu(again.simRef_, partial, current).simAction_, SimEuiccAction::NONE);
    const auto retry = file.ExpireClose(close.simRef_, 4000, SAFE);
    ASSERT_EQ(retry.simAction_, SimEuiccAction::CLOSE);
    EXPECT_EQ(file.CompleteClose(close.simRef_).simAction_, SimEuiccAction::NONE);
    const auto result = file.CompleteClose(retry.simRef_);
    EXPECT_EQ(result.simResult_.simStatus_, SimEuiccApduStatus::TIMEOUT);
    EXPECT_TRUE(result.simResult_.simHex_.empty());
    EXPECT_EQ(file.CompleteClose(retry.simRef_).simAction_, SimEuiccAction::NONE);
    driver.simPort_.End(file);

    const auto reused = driver.Start({SPLIT, "AB"}, Request(2));
    EXPECT_EQ(file.CompleteClose(retry.simRef_).simAction_, SimEuiccAction::NONE);
    const auto invalidated = file.CompleteApdu(reused.simRef_, partial, Request(2, 10).simSession_);
    EXPECT_EQ(invalidated.simAction_, SimEuiccAction::CLOSE);
    EXPECT_EQ(invalidated.simRef_.simLease_, Request(2));
    EXPECT_EQ(file.CompleteClose(invalidated.simRef_).simResult_.simStatus_, SimEuiccApduStatus::INVALIDATED);
    file.Stop();
    driver.simPort_.End(file);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP51T02.SameAidKeepsOriginalRoute
// business: Single grant per raw caller and failure ordering
// preconditions: Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccChannel::OpenForAid
// production_source: card/esim/channel/euicc_channel.cpp
// call_chain: SimEuiccChannel::OpenForAid → SimEuiccChannel::StartApdu
// test_doubles: RecordingApduPort observes grants from a real SimResourceBarrier
// assertions: Reject stale grants, retain the open lease on reuse and close the selected AID exactly once
// breakpoints: card/esim/channel/euicc_channel.cpp#SimEuiccChannel::OpenForAid | card/esim/channel/euicc_channel.cpp#SimEuiccChannel::StartApdu
// coverage_boundary: Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP51T02, SameAidKeepsOriginalRoute)
{
    ApduTestDriver driver;
    auto &file = driver.simFile_;
    const auto first = driver.Start({RAW, std::string(512, 'B')});
    EXPECT_EQ(first.simHex_.size(), 510U);
    EXPECT_EQ(first.simHeader_.simP1_, 0x11);
    const auto current = Request(1).simSession_;
    const auto empty = file.CompleteApdu(first.simRef_, {SimEuiccApduEvent::MISSING_PAYLOAD}, current);
    EXPECT_EQ(empty.simResult_.simStatus_, SimEuiccApduStatus::NO_PAYLOAD);
    EXPECT_EQ(empty.simResult_.simCode_, 0);
    ASSERT_TRUE(file.OpenForAid(Request(2), u"A000"));
    EXPECT_EQ(file.StartApdu(Request(1), {RAW, ""}).simAction_, SimEuiccAction::NONE);
    const auto second = file.StartApdu(Request(2), {RAW, "02"});
    EXPECT_EQ(second.simRef_.simLease_, Request(1));
    EXPECT_EQ(second.simRef_.simCaller_, Request(2));
    EXPECT_EQ(driver.simPort_.simOpens_, 1);
    EXPECT_EQ(file.ExpireApdu(first.simRef_, 20000).simAction_, SimEuiccAction::NONE);
    const auto raw = file.CompleteApdu(second.simRef_, {RESPONSE, 0x6A, 0x82, "AA"}, current);
    EXPECT_EQ(raw.simResult_.simCode_, 0);
    EXPECT_EQ(raw.simResult_.simSw1_, 0x6A);
    EXPECT_EQ(raw.simResult_.simHex_, "AA");
    EXPECT_EQ(file.CloseChannel(Request(3), u"").simResult_.simCode_, 10005);
    file.Stop();
    EXPECT_EQ(file.CloseChannel(Request(4), u"A000").simAction_, SimEuiccAction::NONE);
    const auto close = file.CloseChannel(Request(1), u"A000");
    ASSERT_EQ(close.simAction_, SimEuiccAction::CLOSE);
    EXPECT_EQ(file.CloseChannel(Request(1), u"A000").simAction_, SimEuiccAction::NONE);
    EXPECT_EQ(file.CompleteClose(first.simRef_).simAction_, SimEuiccAction::NONE);
    EXPECT_EQ(file.CompleteClose(close.simRef_).simAction_, SimEuiccAction::FINISH);
    driver.simPort_.End(file);
    EXPECT_TRUE(file.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP51T02.DeadlineAndStopRaceReply
// business: Stop and APDU deadline race a final reply
// preconditions: Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccChannel::ExpireApdu
// production_source: card/esim/channel/euicc_channel.cpp
// call_chain: SimEuiccChannel::ExpireApdu → SimEuiccChannel::CompleteClose
// test_doubles: RecordingApduPort observes grants from a real SimResourceBarrier
// assertions: Exactly one wire cleanup and one client outcome survive each race
// breakpoints: card/esim/channel/euicc_channel.cpp#SimEuiccChannel::ExpireApdu | card/esim/channel/euicc_channel.cpp#SimEuiccChannel::CompleteClose
// coverage_boundary: Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP51T02, DeadlineAndStopRaceReply)
{
    ApduTestDriver driver;
    auto &file = driver.simFile_;
    const auto first = driver.Start({SPLIT, "01"});
    SimEuiccChannelAction timeout;
    SimEuiccChannelAction reply;
    // Workers borrow the same file and immutable association until both joins. Each writes its own result.
    std::thread timer([&file, &first, &timeout] { timeout = file.ExpireApdu(first.simRef_, 20000); });
    std::thread modem([&file, &first, &reply] {
        reply = file.CompleteApdu(first.simRef_, {RESPONSE, 0x90, 0, "01"}, Request(1).simSession_);
    });
    file.Stop();
    file.Stop();
    timer.join();
    modem.join();
    ASSERT_NE(timeout.simAction_ == SimEuiccAction::CLOSE, reply.simAction_ == SimEuiccAction::CLOSE);
    const auto close = timeout.simAction_ == SimEuiccAction::CLOSE ? timeout : reply;
    EXPECT_FALSE(file.IsDrained());
    // A local deadline and the original acknowledgement compete for the same pending outcome.
    std::thread expire([&file, &close, &timeout] { timeout = file.ExpireClose(close.simRef_, 8000, UNKNOWN); });
    reply = file.CompleteClose(close.simRef_);
    expire.join();
    EXPECT_NE(reply.simAction_ == SimEuiccAction::FINISH, timeout.simAction_ == SimEuiccAction::FINISH);
    EXPECT_FALSE(file.IsDrained());
    driver.simPort_.End(file);
    EXPECT_TRUE(file.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP51T02.FileWakeupsPreserveBlockOrder
// business: File submission failure and wakeup distinctions
// preconditions: Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccChannel::CompleteApdu
// production_source: card/esim/channel/euicc_channel.cpp
// call_chain: SimEuiccChannel::CompleteApdu → SimEuiccChannel::CompleteClose
// test_doubles: RecordingApduPort observes grants from a real SimResourceBarrier
// assertions: An immediate split return keeps the timer, a missing payload advances one block, and Stop seals the next read
// breakpoints: card/esim/channel/euicc_channel.cpp#SimEuiccChannel::CompleteApdu | card/esim/channel/euicc_channel.cpp#SimEuiccChannel::CompleteClose
// coverage_boundary: Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP51T02, FileWakeupsPreserveBlockOrder)
{
    ApduTestDriver driver;
    auto &file = driver.simFile_;
    const auto current = Request(1).simSession_;
    const auto first = driver.Start({SPLIT, std::string(512, '0')});
    EXPECT_EQ(file.CompleteApdu(first.simRef_, {FAILED}, current).simAction_, SimEuiccAction::NONE);
    const auto next = file.CompleteApdu(first.simRef_, {SimEuiccApduEvent::MISSING_PAYLOAD}, current);
    ASSERT_EQ(next.simAction_, SimEuiccAction::TRANSMIT);
    EXPECT_EQ(next.simHeader_.simP2_, 1);
    EXPECT_EQ(next.simHex_, "00");
    file.Stop();
    file.Stop();
    const auto cleanup = file.CompleteApdu(next.simRef_, {RESPONSE, 0x61, 8, "AA"}, current);
    ASSERT_EQ(cleanup.simAction_, SimEuiccAction::CLOSE);
    EXPECT_FALSE(file.IsDrained());
    const auto result = file.CompleteClose(cleanup.simRef_);
    EXPECT_EQ(result.simResult_.simStatus_, SimEuiccApduStatus::INVALIDATED);
    EXPECT_TRUE(result.simResult_.simHex_.empty());
    driver.simPort_.End(file);
    EXPECT_TRUE(file.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP51T02.NotificationReadPreservesPayload
// business: Low-priority notification response remains opaque to the channel
// preconditions: Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccChannel::StartApdu
// production_source: card/esim/channel/euicc_channel.cpp
// call_chain: SimEuiccChannel::StartApdu → SimEuiccChannel::CompleteApdu
// test_doubles: RecordingApduPort observes grants from a real SimResourceBarrier
// assertions: Keep encoded sequence and protocol error bytes with the original caller and retire failed single sends
// breakpoints: card/esim/channel/euicc_channel.cpp#SimEuiccChannel::StartApdu | card/esim/channel/euicc_channel.cpp#SimEuiccChannel::CompleteApdu
// coverage_boundary: Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP51T02, NotificationReadPreservesPayload)
{
    ApduTestDriver driver;
    auto &file = driver.simFile_;
    const auto first = driver.Start({SINGLE, "BF2B03800117"});
    EXPECT_EQ(first.simHex_, "BF2B03800117");
    const auto current = Request(1).simSession_;
    const auto next = file.CompleteApdu(first.simRef_, {RESPONSE, 0x61, 3, "BF2B03"}, current);
    ASSERT_EQ(next.simAction_, SimEuiccAction::TRANSMIT);
    const auto cleanup = file.CompleteApdu(next.simRef_, {RESPONSE, 0x90, 0, "80010B"}, current);
    ASSERT_EQ(cleanup.simAction_, SimEuiccAction::CLOSE);
    const auto result = file.CompleteClose(cleanup.simRef_);
    EXPECT_EQ(result.simResult_.simHex_, "BF2B0380010B");
    EXPECT_EQ(result.simRef_.simCaller_, Request(1));
    driver.simPort_.End(file);

    const auto second = driver.Start({SINGLE, "BF2800"}, Request(2));
    const auto failed = file.CompleteApdu(second.simRef_, {FAILED}, current);
    EXPECT_EQ(failed.simAction_, SimEuiccAction::CLOSE);
    EXPECT_EQ(file.CompleteClose(failed.simRef_).simResult_.simCode_, 10006);
    file.Stop();
    driver.simPort_.End(file);
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
