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
/** @file Exercises Card state and ARA-M replies against a shared physical resource and a controlled clock. */

#include <gtest/gtest.h>

#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <thread>

#include "../../shared/behavior_trace.h"
#include "card/carrier/privilege/aram_session.h"
#include "device/resource/resource_barrier.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using State = SimAramState;
using Status = SimCarrierPrivilegeStatus;
using Action = SimEuiccAction;
constexpr SimRuntimeEpoch EPOCH {4, 12};
constexpr char RULE[] = "E21DE116C114ABCD92CBB156B280FA4E1429A6ECEEB6E5C1BFE4E303DB0101";

/** @brief Issues distinct local requests on a sparse application slot.
 * @param[in] number Request number.
 * @param[in] generation Generation of the application.
 * @return Full original association.
 */
SimEuiccOpenRef Request(uint64_t number, uint64_t generation = 7)
{
    return {{{number, EPOCH, SimRequestOwner::LocalCard}, 1, 1}, {EPOCH, {{43}, "card-app"}, generation}};
}

/** @brief Captures real barrier admission on one physical route shared by ARA-M and ordinary file requests.
 * @note The test owns the route and barrier beyond all callbacks. Only the winning command writes the trace.
 */
class RecordingAramDevice final : public SimEuiccChannelPort {
public:
    /** @brief Qualifies the shared domain before a test can issue its first command. */
    RecordingAramDevice()
    {
        EXPECT_TRUE(simBarrier_.RegisterForInitialCheck(simKey_));
        EXPECT_TRUE(simBarrier_.AcceptInitialRecoveryEvidence(simKey_, {EPOCH, true, true}));
    }

    /** @brief Takes the actual physical lease before optionally reentering Card.
     * @see SimEuiccChannelPort::TryOpen
     */
    bool TryOpen(const SimEuiccOpenCommand &command) override
    {
        auto lease = simBarrier_.Acquire({simKey_}, command.simOriginal_.simStep_,
            SimEffectRequirement::NoBusinessWrite);
        if (!lease) {
            return false;
        }
        EXPECT_TRUE(simBarrier_.MarkSent(*lease));
        simLease_ = lease;
        simOriginal_ = command.simOriginal_;
        simWire_ += 'O';
        if (command.simAid_ == u"A00000015141434C00") {
            EXPECT_EQ(command.simP2_, 0x40);
            EXPECT_EQ(command.simWaitMilliseconds_, 16000U);
            EXPECT_FALSE(command.simCommandPort_);
        } else {
            EXPECT_EQ(command.simAid_, u"other");
        }
        if (simInline_) {
            simInline_();
        }
        return true;
    }

    /** @brief Receives only ordinary file completions. ARA-M consumes its own grant.
     * @see SimEuiccChannelPort::FinishWait
     */
    void FinishWait(const SimEuiccOpenRef &original, SimEuiccOpenResult result) override
    {
        EXPECT_EQ(original, simOriginal_);
        EXPECT_EQ(result.simCode_, SimEuiccOpenCode::OPEN_FAILED);
    }

    /** @brief Records exactly which positive late channel needed cleanup.
     * @see SimEuiccChannelPort::CloseSpare
     */
    void CloseSpare(const SimEuiccOpenRef &original, int32_t channelId) override
    {
        EXPECT_EQ(original, simOriginal_);
        EXPECT_EQ(channelId, 7);
        simWire_ += 'S';
    }

    /** @brief Completes the actual lease before publishing its reuse evidence to Card.
     * @param[in] channelId Confirmed physical selection, zero for no channel.
     * @return Matching proof for the original file.
     */
    SimEuiccChannelEnd End(int32_t channelId)
    {
        if (!simLease_) {
            ADD_FAILURE() << "missing physical lease";
            return {};
        }
        EXPECT_TRUE(simBarrier_.Complete(*simLease_, {simOriginal_.simStep_, SimEffectKnowledge::Unknown, true, true}));
        simLease_.reset();
        return {simOriginal_, channelId, true, true};
    }

    const SimResourceKey simKey_ {"shared-card"};
    SimResourceBarrier simBarrier_ {EPOCH};
    std::optional<SimResourceLease> simLease_;
    SimEuiccOpenRef simOriginal_ {};
    std::string simWire_;
    std::function<void()> simInline_;
};

/** @brief Holds one observer, clock and application until original-route cleanup completes.
 * @note Callbacks borrow this driver. Threads finish before destruction and only issue the documented race.
 */
struct AramTestDriver {
    RecordingAramDevice simDevice_;
    uint64_t simNow_ = 0;
    uint64_t simReads_ = 0;
    uint64_t simGeneration_ = 7;
    State simState_ = State::UNKNOWN;
    int simRemovals_ = 0;
    bool simRegistrationFails_ = false;
    std::function<void()> simOnRegister_;
    std::function<void()> simOnWait_;
    SimAramBindings simBindings_ {
        [this]() -> std::function<void()> {
            if (simOnRegister_) {
                simOnRegister_();
            }
            if (simRegistrationFails_) {
                return {};
            }
            return [this] {
                ++simRemovals_;
                EXPECT_FALSE(simSession_.IsDrained());
                simSession_.ObserveState();
                simSession_.Stop();
            };
        },
        [this] { return SimAramObservation {Request(++simReads_, simGeneration_), simState_}; },
        [this] { return simNow_; },
        [this](uint32_t slice) {
            EXPECT_EQ(slice, 100U);
            simNow_ += slice;
            if (simOnWait_) {
                simOnWait_();
            }
        }
    };
    SimAramSession simSession_ {Request(1).simSession_, simDevice_, simBindings_};
    SimEuiccChannelAction simAction_;

    /** @brief Sends a notification through the registered state reader.
     * @param[in] state Current application state.
     */
    void Notify(State state)
    {
        simState_ = state;
        simSession_.ObserveState();
    }

    /** @brief Checks the original wire identity and GET DATA fields on each returned command.
     * @param[in] action New handoff from the production session.
     */
    void Record(const SimEuiccChannelAction &action)
    {
        if (action.simAction_ == Action::NONE) {
            return;
        }
        EXPECT_EQ(action.simRef_.simLease_, simDevice_.simOriginal_);
        EXPECT_EQ(action.simRef_.simChannelId_, 7);
        if (action.simAction_ == Action::CLOSE) {
            simDevice_.simWire_ += 'C';
        } else {
            ASSERT_EQ(action.simAction_, Action::TRANSMIT);
            EXPECT_EQ(action.simHeader_.simType_, 0x80);
            EXPECT_EQ(action.simHeader_.simInstruction_, 0xCA);
            EXPECT_EQ(action.simHeader_.simP1_, 0xFF);
            EXPECT_EQ(action.simHeader_.simP2_, simAction_.simAction_ == Action::TRANSMIT ? 0x60 : 0x40);
            EXPECT_EQ(action.simHeader_.simP3_, 0);
            EXPECT_TRUE(action.simHex_.empty());
            simDevice_.simWire_ += 'T';
        }
        simAction_ = action;
    }

    /** @brief Delivers one pending selection, including the missing payload case.
     * @param[in] id Optional channel number observed by RIL.
     */
    void Open(std::optional<int32_t> id)
    {
        const auto original = simDevice_.simOriginal_;
        Record(simSession_.CompleteOpen(original, id, original.simSession_));
    }

    /** @brief Delivers a raw reply with a non-success status to detect accidental status filtering.
     * @param[in] text Synthetic response or the missing payload marker.
     */
    void Reply(const std::string &text)
    {
        const auto original = simAction_.simRef_;
        const auto event = text == "no-payload" ? SimEuiccApduEvent::MISSING_PAYLOAD : SimEuiccApduEvent::RESPONSE;
        Record(simSession_.CompleteApdu(original, {event, 0x6A, 0, text}, original.simLease_.simSession_));
    }

    /** @brief Retires a normal close without letting the acknowledgement release the resource.
     * @note Repeated close delivery has no effect.
     */
    void Close()
    {
        ASSERT_EQ(simAction_.simAction_, Action::CLOSE);
        EXPECT_TRUE(simSession_.CompleteClose(simAction_.simRef_));
        EXPECT_FALSE(simSession_.CompleteClose(simAction_.simRef_));
        EXPECT_TRUE(simSession_.ConfirmEnd(simDevice_.End(7)));
        simAction_ = {};
    }

    /** @brief Replays one token of the Legacy input corpus through the actual Card API.
     * @param[in] input State observation, device event or query marker.
     */
    void Deliver(const std::string &input)
    {
        const std::map<std::string, State> states {
            {"unknown", State::UNKNOWN}, {"absent", State::ABSENT}, {"not-ready", State::NOT_READY},
            {"ready", State::READY}, {"loaded", State::LOADED}, {"locked", State::LOCKED}
        };
        const auto it = states.find(input);
        if (it != states.end()) {
            Notify(it->second);
        } else if (input == "no-open-payload") {
            Open(std::nullopt);
        } else if (input.find("open=") == 0) {
            const int id = input == "open=-1" ? -1 : (input == "open=0" ? 0 : 7);
            Open(id);
            if (id <= 0) {
                EXPECT_TRUE(simSession_.ConfirmEnd(simDevice_.End(0)));
            }
        } else if (input != "wait") {
            Reply(input == "default-rule" ? RULE : input);
        }
    }
};

/** @brief Matches the ordered ARA-M state and RIL trace. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T02.PreservesCharacterizedBehavior
// business: Matches the ordered ARA-M state and RIL trace.
// preconditions: One registered session consumes the same fixed input digest as Legacy.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimAramSession::CompleteApdu
// production_source: card/carrier/privilege/aram_session.cpp
// call_chain: SimAramSession::CompleteApdu → SimEuiccChannel
// test_doubles: RecordingAramDevice and controlled Card state and clock
// assertions: Wire order, close count, query status and grants agree including the failed selection wait.
// breakpoints: card/carrier/privilege/aram_session.cpp#SimAramSession::CompleteApdu
// coverage_boundary: Host Card and real barrier, excluding platform registration, RIL and caller certificates.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T02, PreservesCharacterizedBehavior)
{
    AramTestDriver driver;
    ASSERT_TRUE(driver.simSession_.Start());
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    auto check = [&](const char *id, const std::string &sequence, const char *expected) {
        auto &wire = driver.simDevice_.simWire_;
        wire.clear();
        std::istringstream events(sequence);
        std::string input;
        while (std::getline(events, input, ',')) {
            driver.Deliver(input);
        }
        bool granted = true;
        const auto start = driver.simNow_;
        const auto code = driver.simSession_.HasOperatorPrivileges(granted);
        EXPECT_EQ(driver.simNow_ - start, sequence.find("wait") != std::string::npos ? 6000U : 0U);
        trace.Check("AramLifecycle", id, sequence, expected,
            wire + (code == Status::SUCCESS ? "/ok/" : "/absent/") + std::to_string(granted));
        if (wire.find('C') != std::string::npos) {
            driver.Close();
        }
    };
    check("reentry", "ready,loaded,open=7,FF40,1F,default-rule,ready", "OTTTC/ok/1");
    check("locked", "locked", "/ok/1");
    check("removed", "absent", "/absent/0");
    check("bad-header", "loaded,open=7,FFFF00", "OTC/ok/0");
    check("missing", "ready,open=7,no-payload", "OTC/ok/0");
    check("early-end", "ready,open=7,FF400C", "OTC/ok/0");
    check("unknown", "unknown", "/absent/0");
    check("negative", "ready,open=-1,ready,open=7,FF40,1F,default-rule", "OOTTTC/ok/1");
    check("unready", "not-ready", "/absent/0");
    check("zero", "ready,open=0,loaded,absent", "O/absent/0");
    check("null", "ready,no-open-payload,ready,wait", "O/ok/0");
    trace.Publish(0, 0xfd58beb7fd981bbULL);
    driver.simSession_.Stop();
    EXPECT_FALSE(driver.simSession_.IsDrained());
    EXPECT_TRUE(driver.simSession_.ConfirmEnd(driver.simDevice_.End(0)));
    EXPECT_TRUE(driver.simSession_.IsDrained());
    EXPECT_EQ(driver.simRemovals_, 1);
}

/** @brief Keeps failed selections waiting until the Legacy thresholds. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T02.RetryDeadline
// business: Keeps failed selections waiting until the Legacy thresholds.
// preconditions: A zero open reply has already retired physically.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimAramSession::HasOperatorPrivileges
// production_source: card/carrier/privilege/aram_session.cpp
// call_chain: SimAramSession::HasOperatorPrivileges → SimEuiccChannel
// test_doubles: RecordingAramDevice and controlled Card state and clock
// assertions: At 15999 ms no refresh occurs. At 16000 ms one reread occurs without a second wait.
// breakpoints: card/carrier/privilege/aram_session.cpp#SimAramSession::HasOperatorPrivileges
// coverage_boundary: Host Card and real barrier, excluding platform registration, RIL and caller certificates.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T02, RetryDeadline)
{
    AramTestDriver driver;
    driver.simState_ = State::READY;
    auto &session = driver.simSession_;
    ASSERT_TRUE(session.Start());
    driver.Open(0);
    ASSERT_TRUE(session.ConfirmEnd(driver.simDevice_.End(0)));
    bool granted = true;
    driver.simNow_ = 9999;
    EXPECT_EQ(session.HasOperatorPrivileges("AA", "package", granted), Status::SUCCESS);
    EXPECT_FALSE(granted);
    EXPECT_EQ(driver.simNow_, 15999U);
    EXPECT_EQ(driver.simReads_, 1U);
    EXPECT_EQ(driver.simDevice_.simWire_, "O");
    EXPECT_EQ(session.HasOperatorPrivileges(granted), Status::SUCCESS);
    EXPECT_FALSE(granted);
    EXPECT_EQ(driver.simNow_, 21999U);
    EXPECT_EQ(driver.simReads_, 2U);
    EXPECT_EQ(driver.simDevice_.simWire_, "OO");
    driver.Open(-1);
    EXPECT_TRUE(session.ConfirmEnd(driver.simDevice_.End(0)));
    driver.simNow_ += 10000;
    driver.simState_ = State::ABSENT;
    granted = true;
    EXPECT_EQ(session.HasOperatorPrivileges(granted), Status::NO_SIM_CARD);
    EXPECT_FALSE(granted);
    EXPECT_EQ(driver.simReads_, 3U);
    EXPECT_EQ(driver.simNow_, 37999U);
    session.Stop();
    EXPECT_TRUE(session.IsDrained());
}

/** @brief Blocks conflicting file access through physical retirement. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T02.SharedDevice
// business: Blocks conflicting file access through physical retirement.
// preconditions: An ordinary file and ARA-M share one device domain.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimAramSession::ConfirmEnd
// production_source: card/carrier/privilege/aram_session.cpp
// call_chain: SimAramSession::ConfirmEnd → SimEuiccChannel
// test_doubles: RecordingAramDevice and controlled Card state and clock
// assertions: Busy admission sends nothing. Close and partial proof cannot release the domain.
// breakpoints: card/carrier/privilege/aram_session.cpp#SimAramSession::ConfirmEnd
// coverage_boundary: Host Card and real barrier, excluding platform registration, RIL and caller certificates.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T02, SharedDevice)
{
    AramTestDriver driver;
    auto &device = driver.simDevice_;
    auto &session = driver.simSession_;
    SimEuiccChannel other(Request(40).simSession_, device, /* supportsMep = */ false);
    ASSERT_TRUE(other.OpenForAid(Request(40), u"other"));
    driver.simState_ = State::READY;
    ASSERT_TRUE(session.Start());
    EXPECT_EQ(device.simWire_, "O");
    ASSERT_TRUE(other.CompleteOpen(Request(40), 0, Request(40).simSession_));
    ASSERT_TRUE(other.ConfirmEnd(device.End(0)));
    driver.Notify(State::READY);
    driver.Open(7);
    driver.Reply("no-payload");
    ASSERT_EQ(device.simWire_, "OOTC");
    const auto lease = device.simOriginal_;
    EXPECT_FALSE(session.ConfirmEnd({lease, 7, true, true}));
    EXPECT_TRUE(session.CompleteClose(driver.simAction_.simRef_));
    EXPECT_FALSE(session.ConfirmEnd({lease, 7, true, false}));
    EXPECT_FALSE(session.ConfirmEnd({lease, 7, false, true}));
    EXPECT_FALSE(session.ConfirmEnd({Request(52), 7, true, true}));
    EXPECT_FALSE(session.ConfirmEnd({lease, 8, true, true}));
    EXPECT_FALSE(other.OpenForAid(Request(41), u"other"));
    ASSERT_TRUE(session.ConfirmEnd(device.End(7)));
    ASSERT_TRUE(other.OpenForAid(Request(42), u"other"));
    EXPECT_FALSE(session.ConfirmEnd({lease, 7, true, true}));
    other.Stop();
    EXPECT_TRUE(other.ConfirmEnd(device.End(0)));
    session.Stop();
    EXPECT_TRUE(session.IsDrained());
    EXPECT_TRUE(other.IsDrained());
}

/** @brief Prevents an old rule from surviving a remove and insert. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T02.DiscardAfterRemoval
// business: Prevents an old rule from surviving a remove and insert.
// preconditions: A continuation is in flight when availability changes.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimAramSession::CompleteApdu
// production_source: card/carrier/privilege/aram_session.cpp
// call_chain: SimAramSession::CompleteApdu → SimEuiccChannel
// test_doubles: RecordingAramDevice and controlled Card state and clock
// assertions: Old and duplicate callbacks cannot grant or close the successor. A deferred read needs end proof.
// breakpoints: card/carrier/privilege/aram_session.cpp#SimAramSession::CompleteApdu
// coverage_boundary: Host Card and real barrier, excluding platform registration, RIL and caller certificates.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T02, DiscardAfterRemoval)
{
    AramTestDriver driver;
    auto &session = driver.simSession_;
    driver.simState_ = State::READY;
    ASSERT_TRUE(session.Start());
    driver.Open(7);
    const auto first = driver.simAction_.simRef_;
    driver.Reply("FF401F");
    const auto next = driver.simAction_.simRef_;
    ASSERT_FALSE(first == next);
    const SimEuiccApduReply valid {SimEuiccApduEvent::RESPONSE, 0x90, 0, RULE};
    EXPECT_EQ(session.CompleteApdu(first, valid, first.simLease_.simSession_).simAction_, Action::NONE);
    driver.Notify(State::ABSENT);
    driver.Notify(State::READY);
    driver.Reply(RULE);
    EXPECT_EQ(driver.simDevice_.simWire_, "OTTC");
    bool granted = true;
    EXPECT_EQ(session.HasOperatorPrivileges(granted), Status::SUCCESS);
    EXPECT_FALSE(granted);
    driver.Close();
    ASSERT_EQ(driver.simDevice_.simWire_, "OTTCO");
    driver.Open(7);
    EXPECT_EQ(session.CompleteApdu(next, valid, next.simLease_.simSession_).simAction_, Action::NONE);
    driver.Reply("FF400CE20AE103C101AAE303DB0101");
    EXPECT_EQ(session.HasOperatorPrivileges("AA", "x", granted), Status::SUCCESS);
    EXPECT_TRUE(granted);
    driver.Close();
    driver.simGeneration_ = 8;
    driver.Notify(State::LOADED);
    EXPECT_EQ(driver.simRemovals_, 1);
    EXPECT_EQ(session.HasOperatorPrivileges("AA", "x", granted), Status::NO_SIM_CARD);
    EXPECT_FALSE(granted);
    EXPECT_TRUE(session.IsDrained());
}

/** @brief Cleans up late selections on the original device route. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T02.LateOpen
// business: Cleans up late selections on the original device route.
// preconditions: Open is invalidated by a deadline, replacement or Stop.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimAramSession::CompleteOpen
// production_source: card/carrier/privilege/aram_session.cpp
// call_chain: SimAramSession::CompleteOpen → SimEuiccChannel
// test_doubles: RecordingAramDevice and controlled Card state and clock
// assertions: No stale read, one spare close, no premature drain or duplicate cleanup.
// breakpoints: card/carrier/privilege/aram_session.cpp#SimAramSession::CompleteOpen
// coverage_boundary: Host Card and real barrier, excluding platform registration, RIL and caller certificates.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T02, LateOpen)
{
    for (const auto generation : {7U, 8U, 9U}) {
        AramTestDriver driver;
        auto &session = driver.simSession_;
        driver.simState_ = State::READY;
        ASSERT_TRUE(session.Start());
        const auto original = driver.simDevice_.simOriginal_;
        driver.simNow_ = generation == 7 ? 16000 : 15999;
        if (generation == 9) {
            session.Stop();
        }
        const auto current = Request(17, generation).simSession_;
        EXPECT_EQ(session.CompleteOpen(Request(17), 7, current).simAction_, Action::NONE);
        EXPECT_EQ(session.CompleteOpen(original, 7, current).simAction_, Action::NONE);
        EXPECT_EQ(session.CompleteOpen(original, 7, current).simAction_, Action::NONE);
        EXPECT_EQ(driver.simDevice_.simWire_, "OS");
        session.Stop();
        EXPECT_FALSE(session.IsDrained());
        EXPECT_TRUE(session.ConfirmEnd(driver.simDevice_.End(7)));
        EXPECT_TRUE(session.IsDrained());
        EXPECT_EQ(driver.simRemovals_, 1);
    }
}

/** @brief Removes the observer even when shutdown wins registration. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T02.StopDuringRegistration
// business: Removes the observer even when shutdown wins registration.
// preconditions: The binding first fails, then reenters registration and shutdown.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimAramSession::Start
// production_source: card/carrier/privilege/aram_session.cpp
// call_chain: SimAramSession::Start → SimEuiccChannel
// test_doubles: RecordingAramDevice and controlled Card state and clock
// assertions: The successful token is removed exactly once and no device command escapes.
// breakpoints: card/carrier/privilege/aram_session.cpp#SimAramSession::Start
// coverage_boundary: Host Card and real barrier, excluding platform registration, RIL and caller certificates.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T02, StopDuringRegistration)
{
    AramTestDriver driver;
    auto &session = driver.simSession_;
    driver.simRegistrationFails_ = true;
    EXPECT_FALSE(session.Start());
    EXPECT_EQ(driver.simRemovals_, 0);
    driver.simRegistrationFails_ = false;
    driver.simOnRegister_ = [&session] {
        EXPECT_FALSE(session.Start());
        session.Stop();
        EXPECT_FALSE(session.IsDrained());
    };
    EXPECT_FALSE(session.Start());
    EXPECT_TRUE(session.IsDrained());
    EXPECT_FALSE(session.Start());
    EXPECT_EQ(driver.simRemovals_, 1);
    EXPECT_TRUE(driver.simDevice_.simWire_.empty());
}

/** @brief Deals with inline open reentry and unacknowledged cleanup. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T02.InlineAndWireTimeout
// business: Deals with inline open reentry and unacknowledged cleanup.
// preconditions: A ready event reenters during selection and the APDU receives no reply.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimAramSession::ExpireCommand
// production_source: card/carrier/privilege/aram_session.cpp
// call_chain: SimAramSession::ExpireCommand → SimEuiccChannel
// test_doubles: RecordingAramDevice and controlled Card state and clock
// assertions: One open, a close after the block deadline and no release before positive device proof.
// breakpoints: card/carrier/privilege/aram_session.cpp#SimAramSession::ExpireCommand
// coverage_boundary: Host Card and real barrier, excluding platform registration, RIL and caller certificates.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T02, InlineAndWireTimeout)
{
    AramTestDriver driver;
    auto &session = driver.simSession_;
    driver.simState_ = State::READY;
    driver.simDevice_.simInline_ = [&driver] {
        driver.Notify(State::LOADED);
        driver.Open(7);
    };
    ASSERT_TRUE(session.Start());
    EXPECT_FALSE(session.Start());
    EXPECT_EQ(driver.simDevice_.simWire_, "OT");
    const auto wire = driver.simAction_.simRef_;
    EXPECT_EQ(session.ExpireCommand(wire, 19999).simAction_, Action::NONE);
    driver.Record(session.ExpireCommand(wire, 20000));
    ASSERT_EQ(driver.simDevice_.simWire_, "OTC");
    EXPECT_EQ(session.ExpireCommand(wire, 20000).simAction_, Action::NONE);
    session.Stop();
    const auto close = driver.simAction_.simRef_;
    EXPECT_EQ(session.ExpireCommand(close, 4000).simAction_, Action::NONE);
    EXPECT_FALSE(session.ConfirmEnd({wire.simLease_, 7, true, true}));
    EXPECT_EQ(session.ExpireCommand(close, 8000).simAction_, Action::NONE);
    EXPECT_FALSE(session.CompleteClose(close));
    EXPECT_FALSE(session.IsDrained());
    EXPECT_TRUE(session.ConfirmEnd(driver.simDevice_.End(7)));
    EXPECT_TRUE(session.IsDrained());
}

/** @brief Serializes shutdown against an in-flight rule response. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T02.StopRacesReply
// business: Serializes shutdown against an in-flight rule response.
// preconditions: Two threads deliver the same APDU while another stops and unsubscribes.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimAramSession::Stop
// production_source: card/carrier/privilege/aram_session.cpp
// call_chain: SimAramSession::Stop → SimEuiccChannel
// test_doubles: RecordingAramDevice and controlled Card state and clock
// assertions: One close, no surviving permission, no late observer activity and eventual drain.
// breakpoints: card/carrier/privilege/aram_session.cpp#SimAramSession::Stop
// coverage_boundary: Host Card and real barrier, excluding platform registration, RIL and caller certificates.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T02, StopRacesReply)
{
    AramTestDriver driver;
    auto &session = driver.simSession_;
    driver.simState_ = State::READY;
    ASSERT_TRUE(session.Start());
    driver.Open(7);
    const auto wire = driver.simAction_.simRef_;
    const SimEuiccApduReply reply {SimEuiccApduEvent::RESPONSE, 0x90, 0, "FF401F" + std::string(RULE)};
    SimEuiccChannelAction first;
    SimEuiccChannelAction second;
    // The driver and both output slots live until all three workers have joined.
    std::thread a([&] { first = session.CompleteApdu(wire, reply, wire.simLease_.simSession_); });
    std::thread b([&] { second = session.CompleteApdu(wire, reply, wire.simLease_.simSession_); });
    std::thread stop([&session] { session.Stop(); });
    a.join();
    b.join();
    stop.join();
    EXPECT_NE(first.simAction_, second.simAction_);
    driver.Record(first);
    driver.Record(second);
    EXPECT_EQ(driver.simDevice_.simWire_, "OTC");
    bool granted = true;
    EXPECT_EQ(session.HasOperatorPrivileges(granted), Status::NO_SIM_CARD);
    EXPECT_FALSE(granted);
    EXPECT_FALSE(session.IsDrained());
    driver.Close();
    EXPECT_TRUE(session.IsDrained());
    EXPECT_EQ(driver.simRemovals_, 1);
}

/** @brief Limits the entire read to the original selection deadline. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T02.ExpiredReplies
// business: Limits the entire read to the original selection deadline.
// preconditions: A matching reply arrives just before or at expiry, or after replacement.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimAramSession::CompleteApdu
// production_source: card/carrier/privilege/aram_session.cpp
// call_chain: SimAramSession::CompleteApdu → SimEuiccChannel
// test_doubles: RecordingAramDevice and controlled Card state and clock
// assertions: Only a timely response from the same application may grant privileges. Each case closes.
// breakpoints: card/carrier/privilege/aram_session.cpp#SimAramSession::CompleteApdu
// coverage_boundary: Host Card and real barrier, excluding platform registration, RIL and caller certificates.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T02, ExpiredReplies)
{
    for (const auto now : {15999U, 16000U, 16001U}) {
        AramTestDriver driver;
        auto &session = driver.simSession_;
        driver.simState_ = State::READY;
        ASSERT_TRUE(session.Start());
        driver.Open(7);
        driver.Reply("FF401F");
        const auto wire = driver.simAction_.simRef_;
        const bool replaced = now == 16001;
        const auto current = Request(27, replaced ? 8 : 7).simSession_;
        driver.simNow_ = replaced ? 15000 : now;
        driver.Record(session.CompleteApdu(wire, {SimEuiccApduEvent::RESPONSE, 0x90, 0, RULE}, current));
        bool granted = false;
        EXPECT_EQ(session.HasOperatorPrivileges(granted), replaced ? Status::NO_SIM_CARD : Status::SUCCESS);
        EXPECT_EQ(granted, now == 15999);
        EXPECT_EQ(driver.simDevice_.simWire_, "OTTC");
        driver.Close();
        session.Stop();
        EXPECT_TRUE(session.IsDrained());
    }
}

/** @brief Separates an expired empty reply from actual physical end. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T02.MissingOpenAndWaitWake
// business: Separates an expired empty reply from actual physical end.
// preconditions: An empty event expires, a fresh ready notification arrives, then the old channel returns.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimAramSession::CompleteOpen
// production_source: card/carrier/privilege/aram_session.cpp
// call_chain: SimAramSession::CompleteOpen → SimEuiccChannel
// test_doubles: RecordingAramDevice and controlled Card state and clock
// assertions: Only one spare close. The next query wakes on removal during its first wait slice.
// breakpoints: card/carrier/privilege/aram_session.cpp#SimAramSession::CompleteOpen
// coverage_boundary: Host Card and real barrier, excluding platform registration, RIL and caller certificates.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T02, MissingOpenAndWaitWake)
{
    AramTestDriver driver;
    auto &session = driver.simSession_;
    driver.simState_ = State::READY;
    ASSERT_TRUE(session.Start());
    driver.simNow_ = 16000;
    driver.Open(std::nullopt);
    bool granted = true;
    EXPECT_EQ(session.HasOperatorPrivileges(granted), Status::SUCCESS);
    EXPECT_FALSE(granted);
    EXPECT_EQ(driver.simNow_, 16000U);
    driver.Notify(State::READY);
    EXPECT_EQ(driver.simDevice_.simWire_, "O");
    driver.Open(7);
    EXPECT_EQ(driver.simDevice_.simWire_, "OS");
    ASSERT_TRUE(session.ConfirmEnd(driver.simDevice_.End(7)));
    EXPECT_EQ(driver.simDevice_.simWire_, "OSO");
    driver.simOnWait_ = [&driver] { driver.Notify(State::ABSENT); };
    granted = true;
    EXPECT_EQ(session.HasOperatorPrivileges(granted), Status::NO_SIM_CARD);
    EXPECT_FALSE(granted);
    EXPECT_EQ(driver.simNow_, 16100U);
    driver.Open(7);
    EXPECT_EQ(driver.simDevice_.simWire_, "OSOS");
    ASSERT_TRUE(session.ConfirmEnd(driver.simDevice_.End(7)));
    session.Stop();
    EXPECT_TRUE(session.IsDrained());
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
