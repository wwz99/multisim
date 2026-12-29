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
/** @file Exercises Card-owned profile reads with synthetic modem events and independent physical end evidence. */

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <thread>
#include "../../shared/euicc_profile_compatibility_scenario.h"
#include "card/esim/profile/euicc_profile.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using SimGuard::ProfileRead;
using SimGuard::ProfileReadTestScenario;
constexpr SimRuntimeEpoch EPOCH {5, 21};
constexpr SimEuiccAccess ENABLED {true, true, false, false};
constexpr auto RESPONSE = SimEuiccApduEvent::RESPONSE;
constexpr int32_t UNAVAILABLE = 83886087;
constexpr int32_t DISABLED = 83886123;

/** @brief Creates a fresh LocalCard association on an explicitly supplied sparse application route.
 * @param[in] id Client request number.
 * @param[in] generation Application generation.
 * @param[in] slot Verified slot identifier.
 * @return Complete request association.
 */
SimEuiccOpenRef Request(uint64_t id, uint64_t generation = 8, int32_t slot = 43)
{
    return {{{id, EPOCH, SimRequestOwner::LocalCard}, 1, 1}, {EPOCH, {{slot}, "euicc"}, generation}};
}

/** @brief Captures device handoffs and immediately resumes the registered waiter, including inline rejection. */
class RecordingProfilePort final : public SimEuiccChannelPort {
public:
    /** @brief Records an exclusive open on this isolated device route.
     * @see SimEuiccChannelPort::TryOpen
     */
    bool TryOpen(const SimEuiccOpenCommand &command) override
    {
        simOpen_ = command;
        ++simOpens_;
        if (simInline_) {
            EXPECT_TRUE(simInline_->CompleteOpen(command.simOriginal_, 7, command.simOriginal_.simSession_));
        }
        return true;
    }

    /** @brief Consumes the actual channel callback before returning to the submitter.
     * @see SimEuiccChannelPort::FinishWait
     */
    void FinishWait(const SimEuiccOpenRef &original, SimEuiccOpenResult result) override
    {
        ASSERT_NE(simProfile_, nullptr);
        simStep_ = simProfile_->Opened(original, result);
    }

    /** @brief Counts only late positive grants.
     * @see SimEuiccChannelPort::CloseSpare
     */
    void CloseSpare(const SimEuiccOpenRef &, int32_t channelId) override
    {
        simSpare_ = channelId;
    }

    // Both pointers borrow the fixture. Inline dispatch is disabled until a test supplies its channel.
    SimEuiccProfile *simProfile_ = nullptr;
    SimEuiccChannel *simInline_ = nullptr;
    SimEuiccOpenCommand simOpen_ {};
    SimEuiccReadStep simStep_;
    int32_t simOpens_ = 0;
    int32_t simSpare_ = 0;
};

/** @brief Maps test operations to their public Card commands without predicting which file is selected.
 * @param[in] read Shared input operation.
 * @return Card command under test.
 */
SimEuiccRead Operation(ProfileRead read)
{
    switch (read) {
        case ProfileRead::EID:
            return SimEuiccRead::EID;
        case ProfileRead::INVENTORY:
            return SimEuiccRead::INVENTORY;
        case ProfileRead::INFO:
            return SimEuiccRead::INFO2;
        case ProfileRead::LIST:
            return SimEuiccRead::LIST;
        case ProfileRead::RETRIEVE_LIST:
            return SimEuiccRead::RETRIEVE_LIST;
        case ProfileRead::RETRIEVE:
            return SimEuiccRead::RETRIEVE;
        case ProfileRead::REMOVE:
            return SimEuiccRead::REMOVE;
        default:
            ADD_FAILURE() << "Unknown operation";
            return SimEuiccRead::EID;
    }
}

/** @brief Formats synthetic notification fields in the manager observation order.
 * @param[in] item Card metadata and encoded node.
 * @return Sequence, address, event and signed node.
 */
std::string NoticeText(const SimEuiccNotice &item)
{
    return std::to_string(item.simSequence_) + "/" + item.simAddress_ + "/" + std::to_string(item.simEvent_) +
        "/" + item.simData_;
}

/** @brief Serializes the same public fields observed on the manager side, using synthetic identifiers only.
 * @param[in] read Caller operation.
 * @param[in] result Delivered Card result.
 * @return Trace text before the independent port read.
 */
std::string Observe(ProfileRead read, const SimEuiccReadResult &result)
{
    auto text = std::to_string(result.simOuter_) + " ";
    if (result.simCardCode_) {
        text += std::to_string(*result.simCardCode_);
    }
    if (read == ProfileRead::EID) {
        text += result.simEid_;
    } else if (read == ProfileRead::INFO) {
        text += " " + result.simInfo2_;
    } else if (read == ProfileRead::INVENTORY) {
        text += " " + std::to_string(result.simInventory_.size());
        for (const auto &item : result.simInventory_) {
            text += " " + item.simIccid_ + "/" + std::to_string(item.simPort_);
        }
    } else if (read == ProfileRead::RETRIEVE) {
        text += NoticeText(result.simNotice_);
    } else if (read != ProfileRead::REMOVE) {
        text += std::to_string(result.simNotices_.size());
        for (const auto &item : result.simNotices_) {
            text += " " + NoticeText(item);
        }
    }
    return text;
}

/** @brief Keeps both device routes alive until the profile owner and all worker calls are drained. */
struct ProfileTestDriver {
    RecordingProfilePort simNormal_;
    RecordingProfilePort simLow_;
    SimEuiccProfile simProfile_;
    uint64_t simNext_ = 0;

    /** @brief Binds the two callback routes before submitting any operation.
     * @param[in] access Product capability snapshot.
     * @param[in] session Original application.
     */
    explicit ProfileTestDriver(SimEuiccAccess access = ENABLED, const SimSessionRef &session = Request(1).simSession_)
        : simProfile_(session, access, simNormal_, simLow_)
    {
        simNormal_.simProfile_ = &simProfile_;
        simLow_.simProfile_ = &simProfile_;
    }

    /** @brief Checks both device obligations after the last worker joins. */
    ~ProfileTestDriver()
    {
        simProfile_.Stop();
        EXPECT_TRUE(simProfile_.IsDrained());
    }

    /** @brief Checks that a fresh selection produces a command on the expected file.
     * @param[in] request Request under test.
     * @param[in] query Caller inputs.
     * @param[in,out] port Expected device route receiving the inline wait result.
     * @return First real transmit action.
     */
    SimEuiccChannelAction Start(const SimEuiccOpenRef &request, SimEuiccQuery query, RecordingProfilePort &port)
    {
        EXPECT_FALSE(simProfile_.Begin(request, query));
        EXPECT_EQ(port.simOpen_.simOriginal_, request);
        auto &file = simProfile_.Channel(query.simRead_);
        EXPECT_TRUE(file.CompleteOpen(request, 7, request.simSession_));
        EXPECT_EQ(port.simStep_.simAction_.simAction_, SimEuiccAction::TRANSMIT);
        EXPECT_EQ(port.simStep_.simAction_.simWaitMilliseconds_, 20000U);
        return port.simStep_.simAction_;
    }

    /** @brief Completes a real close, verifies one delivery and supplies separate device end evidence.
     * @param[in] read Operation whose route is retained.
     * @param[in] close Actual close action.
     * @param[in] session Current application when the result is published.
     * @return Original caller's output.
     */
    SimEuiccReadResult Close(SimEuiccRead read, const SimEuiccChannelAction &close, const SimSessionRef &session)
    {
        auto &file = simProfile_.Channel(read);
        EXPECT_EQ(close.simAction_, SimEuiccAction::CLOSE);
        const auto finish = file.CompleteClose(close.simRef_);
        EXPECT_EQ(finish.simAction_, SimEuiccAction::FINISH);
        const auto result = simProfile_.Finish(finish, session);
        EXPECT_TRUE(result);
        EXPECT_FALSE(simProfile_.Finish(finish, session));
        EXPECT_FALSE(file.ConfirmEnd({close.simRef_.simLease_, 7, true, false}));
        EXPECT_TRUE(file.ConfirmEnd({close.simRef_.simLease_, 7, true, true}));
        return result.value_or(SimEuiccReadResult {UNAVAILABLE});
    }

    /** @brief Exercises the registered manager-equivalent entry, independent of the expected output column.
     * @param[in] row Only the operation, requested arguments and external modem events.
     * @return Actual caller fields and independent port readback.
     */
    std::string Run(const ProfileReadTestScenario &row)
    {
        const auto original = Request(++simNext_);
        const auto read = Operation(row.simRead_);
        auto &file = simProfile_.Channel(read);
        const auto opens = simNormal_.simOpens_ + simLow_.simOpens_;
        auto result = simProfile_.Begin(original, {read, row.simPort_, row.simArgument_});
        if (!result) {
            const bool ordinary = row.simRead_ == ProfileRead::EID || row.simRead_ == ProfileRead::INVENTORY ||
                row.simRead_ == ProfileRead::INFO;
            auto &port = ordinary ? simNormal_ : simLow_;
            EXPECT_EQ(port.simOpen_.simOriginal_, original);
            const bool refused = row.simResponse_ == "refused";
            EXPECT_TRUE(file.CompleteOpen(original, refused ? 0 : 7, original.simSession_));
            if (refused) {
                result = port.simStep_.simResult_;
                EXPECT_TRUE(file.ConfirmEnd({original, 0, true, true}));
            } else {
                const auto &send = port.simStep_.simAction_;
                EXPECT_EQ(send.simHex_, row.simCommand_);
                EXPECT_EQ(send.simAction_, SimEuiccAction::TRANSMIT);
                const auto close = simProfile_.Reply(send.simRef_, {RESPONSE, 0x90, 0, row.simResponse_},
                    original.simSession_);
                result = Close(read, close, original.simSession_);
            }
        } else {
            EXPECT_EQ(simNormal_.simOpens_ + simLow_.simOpens_, opens);
            EXPECT_TRUE(row.simCommand_.empty());
        }
        int32_t port = -1;
        EXPECT_EQ(simProfile_.GetEsimPortIndex(original.simSession_, port), 0);
        return result ? Observe(row.simRead_, *result) + " " + std::to_string(port) : "no completion";
    }
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T01.PreservesCharacterizedBehavior
// business: Read two independent files on one application
// preconditions: Explicit capability and sparse application session with two controlled device routes
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::Begin
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfilePort controls external replies and observes the actual file
// assertions: Verify wire bytes, inventory, cached port, metadata and removal errors in thirteen rows
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::Begin
// coverage_boundary: Host Card protocol. Product wiring, chip and physical domain mapping remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T01, PreservesCharacterizedBehavior)
{
    ProfileTestDriver driver;
    SimGuard::ExerciseProfileReads(SimGuard::BehaviorSide::Target,
        [&driver](const ProfileReadTestScenario &row) { return driver.Run(row); });
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T01.FeatureAndSlotChecks
// business: Resolve disabled, unsupported and reserved access
// preconditions: Explicit capability and sparse application session with two controlled device routes
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::Begin
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfilePort controls external replies and observes the actual file
// assertions: Preserve output sentinels and suppress commands before admission
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::Begin
// coverage_boundary: Host Card protocol. Product wiring, chip and physical domain mapping remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T01, FeatureAndSlotChecks)
{
    for (const auto &access : {SimEuiccAccess {}, SimEuiccAccess {false, true, false, false},
        SimEuiccAccess {true, false, false, false}, SimEuiccAccess {true, true, true, false}}) {
        const auto original = Request(1, 4, access.simReserved_ ? 2 : 43);
        ProfileTestDriver driver(access, original.simSession_);
        const auto expected = access.simFeatureEnabled_ ? UNAVAILABLE : DISABLED;
        int32_t port = 47;
        EXPECT_EQ(driver.simProfile_.GetEsimPortIndex(original.simSession_, port), expected);
        EXPECT_EQ(port, 47);
        for (auto read : {SimEuiccRead::EID, SimEuiccRead::INVENTORY, SimEuiccRead::INFO2, SimEuiccRead::LIST,
            SimEuiccRead::RETRIEVE_LIST, SimEuiccRead::RETRIEVE, SimEuiccRead::REMOVE}) {
            const auto result = driver.simProfile_.Begin(original, {read, 7, 37});
            ASSERT_TRUE(result);
            EXPECT_EQ(result->simOuter_, expected);
            EXPECT_FALSE(result->simCardCode_);
        }
        EXPECT_EQ(driver.simNormal_.simOpens_ + driver.simLow_.simOpens_, 0);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T01.BothFileDeadlines
// business: Expire two independent file reads and a removal
// preconditions: Explicit capability and sparse application session with two controlled device routes
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::Begin
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfilePort controls external replies and observes the actual file
// assertions: Verify deadline, close, empty responses and distinct nested timeout codes
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::Begin
// coverage_boundary: Host Card protocol. Product wiring, chip and physical domain mapping remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T01, BothFileDeadlines)
{
    ProfileTestDriver driver;
    auto &profile = driver.simProfile_;
    const auto normal = Request(1);
    const auto low = Request(2);
    const auto stock = driver.Start(normal, {SimEuiccRead::INVENTORY}, driver.simNormal_);
    const auto list = driver.Start(low, {SimEuiccRead::LIST, 8, 1}, driver.simLow_);
    EXPECT_EQ(profile.Reply(stock.simRef_, {SimEuiccApduEvent::SUBMISSION_FAILED},
        normal.simSession_).simAction_, SimEuiccAction::NONE);
    auto &file = profile.Channel(SimEuiccRead::INVENTORY);
    EXPECT_EQ(file.ExpireApdu(stock.simRef_, 19999).simAction_, SimEuiccAction::NONE);
    auto close = file.ExpireApdu(stock.simRef_, 20000);
    auto result = driver.Close(SimEuiccRead::INVENTORY, close, normal.simSession_);
    EXPECT_EQ(result.simOuter_, 0);
    EXPECT_EQ(result.simCardCode_, 10007);
    EXPECT_TRUE(result.simInventory_.empty());
    close = profile.Channel(SimEuiccRead::LIST).ExpireApdu(list.simRef_, 20000);
    result = driver.Close(SimEuiccRead::LIST, close, low.simSession_);
    EXPECT_TRUE(result.simNotices_.empty());
    EXPECT_EQ(result.simOuter_, 0);
    EXPECT_FALSE(result.simCardCode_);
    const auto remove = driver.Start(Request(3), {SimEuiccRead::REMOVE, 1, 128}, driver.simLow_);
    EXPECT_EQ(remove.simHex_, "BF300480020080");
    close = profile.Channel(SimEuiccRead::REMOVE).ExpireApdu(remove.simRef_, 20000);
    EXPECT_EQ(driver.Close(SimEuiccRead::REMOVE, close, low.simSession_).simCardCode_, 10000);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T01.EarlyAndReplacedSession
// business: Handle inline open and replacement before publication
// preconditions: Explicit capability and sparse application session with two controlled device routes
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::Begin
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfilePort controls external replies and observes the actual file
// assertions: Reject duplicate open, wrong attempt and prior generation data
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::Begin
// coverage_boundary: Host Card protocol. Product wiring, chip and physical domain mapping remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T01, EarlyAndReplacedSession)
{
    ProfileTestDriver driver;
    auto &profile = driver.simProfile_;
    const auto original = Request(1);
    auto &file = profile.Channel(SimEuiccRead::EID);
    driver.simNormal_.simInline_ = &file;
    EXPECT_FALSE(profile.Begin(original, {SimEuiccRead::EID}));
    const auto send = driver.simNormal_.simStep_.simAction_;
    EXPECT_EQ(send.simAction_, SimEuiccAction::TRANSMIT);
    EXPECT_EQ(profile.Opened(original, {SimEuiccOpenCode::OK, 7}).simAction_.simAction_, SimEuiccAction::NONE);
    auto wrong = send.simRef_;
    ++wrong.simCaller_.simStep_.simAttempt_;
    const SimEuiccApduReply reply {RESPONSE, 0x90, 0, "BF3E045A028901"};
    EXPECT_EQ(profile.Reply(wrong, reply, original.simSession_).simAction_, SimEuiccAction::NONE);
    const auto close = profile.Reply(send.simRef_, reply, original.simSession_);
    const auto replacement = Request(2, 9);
    EXPECT_EQ(driver.Close(SimEuiccRead::EID, close, replacement.simSession_).simOuter_, UNAVAILABLE);
    const auto rejected = profile.Begin(replacement, {SimEuiccRead::EID});
    ASSERT_TRUE(rejected);
    EXPECT_EQ(rejected->simOuter_, UNAVAILABLE);
    ProfileTestDriver fresh(ENABLED, replacement.simSession_);
    const auto next = fresh.Start(replacement, {SimEuiccRead::LIST, 9, 1}, fresh.simLow_);
    const auto error = fresh.simProfile_.Reply(next.simRef_, {RESPONSE, 0x90, 0, "BF2803810101"},
        replacement.simSession_);
    EXPECT_TRUE(fresh.Close(SimEuiccRead::LIST, error, replacement.simSession_).simNotices_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T01.StopAndLateResponse
// business: Race the notification reply with expiry and seal admission
// preconditions: Explicit capability and sparse application session with two controlled device routes
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::Begin
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfilePort controls external replies and observes the actual file
// assertions: Close once and await device evidence after Stop
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::Begin
// coverage_boundary: Host Card protocol. Product wiring, chip and physical domain mapping remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T01, StopAndLateResponse)
{
    ProfileTestDriver driver;
    auto &profile = driver.simProfile_;
    auto &file = profile.Channel(SimEuiccRead::LIST);
    const auto original = Request(1);
    const auto send = driver.Start(original, {SimEuiccRead::LIST, 9, 1}, driver.simLow_);
    SimEuiccChannelAction reply;
    // Both workers borrow the original route until join. Exactly one may register the close.
    std::thread modem([&profile, &send, &reply, &original] {
        reply = profile.Reply(send.simRef_, {RESPONSE, 0x90, 0, "BF2802A000"}, original.simSession_);
    });
    const auto timeout = file.ExpireApdu(send.simRef_, 20000);
    profile.Stop();
    modem.join();
    EXPECT_FALSE(profile.IsDrained());
    EXPECT_NE(timeout.simAction_ == SimEuiccAction::CLOSE, reply.simAction_ == SimEuiccAction::CLOSE);
    const auto &close = reply.simAction_ == SimEuiccAction::CLOSE ? reply : timeout;
    EXPECT_EQ(driver.Close(SimEuiccRead::LIST, close, original.simSession_).simOuter_, UNAVAILABLE);
    EXPECT_TRUE(profile.IsDrained());
    const auto rejected = profile.Begin(Request(2), {SimEuiccRead::LIST});
    ASSERT_TRUE(rejected);
    EXPECT_EQ(rejected->simOuter_, UNAVAILABLE);
    EXPECT_EQ(driver.simLow_.simOpens_, 1);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T01.MepAndResponseBoundaries
// business: Read MEP inventory, continuations and installation results
// preconditions: Explicit capability and sparse application session with two controlled device routes
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::Begin
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfilePort controls external replies and observes the actual file
// assertions: Verify requested tags, bounded length handling and signed notification fallback
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::Begin
// coverage_boundary: Host Card protocol. Product wiring, chip and physical domain mapping remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T01, MepAndResponseBoundaries)
{
    ProfileTestDriver driver({true, true, false, true});
    auto &profile = driver.simProfile_;
    const auto original = Request(1);
    auto send = driver.Start(original, {SimEuiccRead::INVENTORY}, driver.simNormal_);
    EXPECT_EQ(driver.simNormal_.simOpen_.simCommandPort_, 0);
    EXPECT_EQ(send.simHex_, "BF2D0F5C0D5A909192B79F709599BF769F24");
    send = profile.Reply(send.simRef_, {RESPONSE, 0x61, 2, "BF2D02"}, original.simSession_);
    EXPECT_EQ(send.simHeader_.simInstruction_, 0xC0);
    auto close = profile.Reply(send.simRef_, {RESPONSE, 0x90, 0, "A000"}, original.simSession_);
    EXPECT_EQ(driver.Close(SimEuiccRead::INVENTORY, close, original.simSession_).simCardCode_, 0);
    uint64_t id = 2;
    for (const std::string bad : {"BF", "BF2D80", "BF2D84FFFFFFFF", "BF2D02A0", "BF2D0X", "F"}) {
        send = driver.Start(Request(id++), {SimEuiccRead::INVENTORY}, driver.simNormal_);
        close = profile.Reply(send.simRef_, {RESPONSE, 0x90, 0, bad}, original.simSession_);
        EXPECT_EQ(driver.Close(SimEuiccRead::INVENTORY, close, original.simSession_).simCardCode_, 10000);
    }
    send = driver.Start(Request(id), {SimEuiccRead::RETRIEVE, 3, 42}, driver.simLow_);
    close = profile.Reply(send.simRef_, {RESPONSE, 0x90, 0, "BF2B15A013BF3710BF270DBF2F0A80012A0C014181020780"},
        original.simSession_);
    const auto item = driver.Close(SimEuiccRead::RETRIEVE, close, original.simSession_);
    EXPECT_EQ(item.simNotice_.simSequence_, 42);
    EXPECT_EQ(item.simNotice_.simAddress_, "A");
    EXPECT_EQ(item.simNotice_.simEvent_, 1);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T01.CacheAndFailedReadbacks
// business: Separate timeouts from malformed replies
// preconditions: Explicit capability and sparse application session with two controlled device routes
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::Begin
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfilePort controls external replies and observes the actual file
// assertions: Keep notification cache on errors but suppress it on timeout
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::Begin
// coverage_boundary: Host Card protocol. Product wiring, chip and physical domain mapping remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T01, CacheAndFailedReadbacks)
{
    ProfileTestDriver driver;
    auto &profile = driver.simProfile_;
    const auto original = Request(1);
    auto send = driver.Start(original, {SimEuiccRead::LIST, 4, 1}, driver.simLow_);
    auto close = profile.Reply(send.simRef_, {RESPONSE, 0x90, 0, "BF280FA00DBF2F0A8001250C014181020780"},
        original.simSession_);
    auto result = driver.Close(SimEuiccRead::LIST, close, original.simSession_);
    ASSERT_EQ(result.simNotices_.size(), 1U);
    send = driver.Start(Request(2), {SimEuiccRead::LIST, 4, 1}, driver.simLow_);
    close = profile.Channel(SimEuiccRead::LIST).ExpireApdu(send.simRef_, 20000);
    EXPECT_TRUE(driver.Close(SimEuiccRead::LIST, close, original.simSession_).simNotices_.empty());
    send = driver.Start(Request(3), {SimEuiccRead::LIST, 4, 1}, driver.simLow_);
    close = profile.Reply(send.simRef_, {RESPONSE, 0x6A, 0x82}, original.simSession_);
    result = driver.Close(SimEuiccRead::LIST, close, original.simSession_);
    ASSERT_EQ(result.simNotices_.size(), 1U);
    EXPECT_EQ(result.simNotices_.front().simSequence_, 37);
    send = driver.Start(Request(4), {SimEuiccRead::INFO2, 11}, driver.simNormal_);
    close = profile.Reply(send.simRef_, {SimEuiccApduEvent::SUBMISSION_FAILED}, original.simSession_);
    EXPECT_EQ(driver.Close(SimEuiccRead::INFO2, close, original.simSession_).simCardCode_, 10006);
    send = driver.Start(Request(5), {SimEuiccRead::INFO2, 12}, driver.simNormal_);
    close = profile.Channel(SimEuiccRead::INFO2).ExpireApdu(send.simRef_, 20000);
    EXPECT_EQ(driver.Close(SimEuiccRead::INFO2, close, original.simSession_).simCardCode_, 10007);
    send = driver.Start(Request(6), {SimEuiccRead::EID}, driver.simNormal_);
    close = profile.Channel(SimEuiccRead::EID).ExpireApdu(send.simRef_, 20000);
    EXPECT_TRUE(driver.Close(SimEuiccRead::EID, close, original.simSession_).simEid_.empty());
    int32_t port = -1;
    ASSERT_EQ(profile.GetEsimPortIndex(original.simSession_, port), 0);
    EXPECT_EQ(port, 12);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T01.SparseAndAbandonedOpens
// business: Expire opens across sparse application routes
// preconditions: Explicit capability and sparse application session with two controlled device routes
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::Begin
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfilePort controls external replies and observes the actual file
// assertions: Hold every abandoned channel through its original spare close
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::Begin
// coverage_boundary: Host Card protocol. Product wiring, chip and physical domain mapping remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T01, SparseAndAbandonedOpens)
{
    for (int32_t slot : {0, 7, 19, 36, 58}) {
        const auto original = Request(1, 7, slot);
        ProfileTestDriver driver(ENABLED, original.simSession_);
        auto &profile = driver.simProfile_;
        EXPECT_FALSE(profile.Begin(original, {SimEuiccRead::INVENTORY}));
        auto &file = profile.Channel(SimEuiccRead::INVENTORY);
        EXPECT_FALSE(file.ExpireWait(original, 7999));
        EXPECT_TRUE(file.ExpireWait(original, 8000));
        ASSERT_TRUE(driver.simNormal_.simStep_.simResult_);
        EXPECT_EQ(driver.simNormal_.simStep_.simResult_->simCardCode_, 10002);
        profile.Stop();
        EXPECT_FALSE(profile.IsDrained());
        EXPECT_TRUE(file.CompleteOpen(original, 13, std::nullopt));
        EXPECT_EQ(driver.simNormal_.simSpare_, 13);
        EXPECT_FALSE(file.ConfirmEnd({original, 7, true, true}));
        EXPECT_TRUE(file.ConfirmEnd({original, 13, true, true}));
        EXPECT_TRUE(profile.IsDrained());
    }
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
