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
/** @file Compares Card outputs and actual channel commands with the legacy ordinary-file observations. */
#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "../../shared/behavior_trace.h"
#include "card/esim/legacy_profile_result.h"
#include "card/esim/profile/euicc_profile.h"
#include "device/resource/activation_capacity_admission.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using Operation = SimProfileOperation;
using Action = SimEuiccAction;
using Event = SimEuiccApduEvent;
constexpr SimRuntimeEpoch EPOCH {5, 22};
constexpr SimEuiccAccess ORDINARY {true, true, false, false};
constexpr SimEuiccAccess MEP {true, true, false, true};
constexpr int32_t UNAVAILABLE = 83886087;
constexpr int32_t FAILURE = 83886080;

/** @brief Captures each real key and looks up a synthetic subscription at the instant of the callback. */
struct RecordingRecoveryObserver final : SimProfileRecoveryObserver {
    std::string simEvents_;
    int32_t simBase_ = 401;
    std::optional<int32_t> simCode_;

    /** @brief The simulated subscription changes during open, including on channel failure.
     * @see SimProfileRecoveryObserver::OnDisableHint
     */
    void OnDisableHint(const SimEuiccOpenRef &original, const char *key, std::optional<int32_t> cardCode) override
    {
        const auto slot = original.simSession_.simApplication_.simSlot_.simLegacySlotId_;
        simEvents_ += simEvents_.empty() ? "" : " ";
        simEvents_ += std::string(key) + "=" + std::to_string(simBase_ + slot);
        simCode_ = cardCode;
    }
};

/** @brief One ordinary file with inline open completion and independently controlled close and release.
 * @note This driver and observer outlive all borrowed routes. Join racing calls before reading their observations.
 */
struct RecordingProfileChannel final : SimEuiccChannelPort {
    SimSessionRef simSession_;
    RecordingRecoveryObserver simObserver_;
    SimEuiccProfile simProfile_;
    SimProfileChangeStep simStep_;
    uint64_t simNext_ = 0;
    int32_t simChannel_ = 7;
    int32_t simSpare_ = 0;
    bool simDefer_ = false;
    bool simUseMep_;

    /** @brief Binds one application to its product capability without consulting any subscription or port cache.
     * @param[in] slot Explicit endpoint.
     * @param[in] access File support and MEP settings.
     */
    explicit RecordingProfileChannel(int32_t slot, SimEuiccAccess access = ORDINARY)
        : simSession_ {EPOCH, {{slot}, "euicc"}, 8}, simProfile_(simSession_, access, *this, *this),
          simUseMep_(access.simSupportsMep_)
    {}

    /** @brief No device lease can escape a test even after a timeout. */
    ~RecordingProfileChannel() override
    {
        simProfile_.Stop();
        EXPECT_TRUE(simProfile_.IsDrained());
    }

    /** @brief Returns a unique caller on the same application.
     * @return Local request step and generation.
     */
    SimEuiccOpenRef Next()
    {
        return {{{++simNext_, EPOCH, SimRequestOwner::LocalCard}, 1, 1}, simSession_};
    }

    /** @brief Records open after any early recovery hint. The modem may reply before this call returns.
     * @see SimEuiccChannelPort::TryOpen
     */
    bool TryOpen(const SimEuiccOpenCommand &command) override
    {
        EXPECT_EQ(command.simCommandPort_, simUseMep_ ? std::optional<int32_t>(0) : std::nullopt);
        EXPECT_EQ(command.simP2_, -1);
        EXPECT_TRUE(command.simAid_ == u"A0000005591010FFFFFFFF8900000100");
        simObserver_.simEvents_ += simObserver_.simEvents_.empty() ? "open" : " open";
        simObserver_.simBase_ = 901;
        if (!simDefer_) {
            EXPECT_TRUE(simProfile_.ChangeChannel().CompleteOpen(command.simOriginal_, simChannel_, simSession_));
        }
        return true;
    }

    /** @brief Resumes the real file on its original association.
     * @see SimEuiccChannelPort::FinishWait
     */
    void FinishWait(const SimEuiccOpenRef &original, SimEuiccOpenResult result) override
    {
        simStep_ = simProfile_.ChangeOpened(original, result, simSession_);
    }

    /** @brief Captures a late device obligation without pretending it is reusable.
     * @see SimEuiccChannelPort::CloseSpare
     */
    void CloseSpare(const SimEuiccOpenRef &, int32_t channelId) override
    {
        simSpare_ = channelId;
    }

    /** @brief Submits the real APDU reply or fires its original deadline.
     * @param[in] wire Command captured at the channel boundary.
     * @param[in] reply Synthetic body, immediate refusal or timer.
     * @return First closure requested by the file.
     */
    SimEuiccChannelAction Respond(const SimEuiccChannelAction &wire, const std::string &reply)
    {
        EXPECT_EQ(wire.simAction_, Action::TRANSMIT);
        EXPECT_EQ(wire.simHeader_.simInstruction_, 0xE2);
        EXPECT_EQ(wire.simRef_.simChannelId_, 7);
        simObserver_.simEvents_ += " " + wire.simHex_;
        if (reply == "timeout") {
            return simProfile_.ChangeChannel().ExpireApdu(wire.simRef_, 20000);
        }
        const auto event = reply == "rejected" ? Event::SUBMISSION_FAILED : Event::RESPONSE;
        return simProfile_.Reply(wire.simRef_, {event, 0x61, 1, reply}, simSession_);
    }

    /** @brief Completes one original waiter and independently confirms the lease.
     * @param[in] request Original step for release.
     * @param[in] command Actual file inputs.
     * @param[in] reply Simulated modem response.
     * @return File outputs, including readback and the switch preference continuation.
     */
    SimProfileChangeResult Execute(const SimEuiccOpenRef &request, const SimProfileCommand &command,
        const std::string &reply)
    {
        simObserver_.simEvents_.clear();
        simObserver_.simCode_.reset();
        simObserver_.simBase_ = 401;
        simStep_ = {};
        simChannel_ = reply == "refused" ? 0 : 7;
        if (auto immediate = simProfile_.BeginChange(request, command, simObserver_)) {
            return *immediate;
        }
        auto &file = simProfile_.ChangeChannel();
        auto result = simStep_.simResult_;
        if (!result) {
            const auto close = Respond(simStep_.simAction_, reply);
            EXPECT_EQ(close.simAction_, Action::CLOSE);
            simObserver_.simEvents_ += " close";
            const auto finish = file.CompleteClose(close.simRef_);
            result = simProfile_.FinishChange(finish, simSession_);
            EXPECT_FALSE(simProfile_.FinishChange(finish, simSession_));
        }
        EXPECT_TRUE(result);
        EXPECT_FALSE(file.ConfirmEnd({request, simChannel_, true, false}));
        EXPECT_TRUE(file.ConfirmEnd({request, simChannel_, true, true}));
        const auto output = result.value_or(SimProfileChangeResult {{UNAVAILABLE, std::nullopt}});
        if (command.simOperation_ == Operation::DISABLE) {
            EXPECT_EQ(simObserver_.simCode_, output.simLegacy_.simCardEnumResult_);
        }
        return output;
    }
};

/** @brief Maps synthetic trace arguments to the corresponding Card request without supplying expected outputs.
 * @param[in] operation Manager entry selected by the scenario.
 * @param[in] flag Alternate caller flag for the MEP rows.
 * @return Complete ordinary-file command.
 */
SimProfileCommand Command(const std::string &operation, bool flag)
{
    if (operation == "switch" || operation == "disable") {
        SimProfileCommand command {operation == "switch" ? Operation::SWITCH : Operation::DISABLE, 3, "1234"};
        command.simRefresh_ = flag;
        command.simForceDisableProfile_ = flag;
        return command;
    }
    if (operation == "delete") {
        return {Operation::DELETE_PROFILE, 0, "1234"};
    }
    if (operation == "nickname") {
        return {Operation::NICKNAME, 0, "1234", "A"};
    }
    if (operation == "reset") {
        return {Operation::RESET_MEMORY, 0, {}, {}, 4};
    }
    if (operation == "set") {
        return {Operation::SET_SMDP, 0, {}, "B"};
    }
    if (operation == "cancel") {
        return {Operation::CANCEL_SESSION, 0, {}, "ABCD", 2};
    }
    return operation == "dp" ? SimProfileCommand {Operation::GET_SMDP} : SimProfileCommand {Operation::GET_SMDS, 9};
}

/** @brief Retains independent application caches for the two enabled slots and a reserved route. */
struct ProfileTraceTestDriver {
    RecordingProfileChannel simPlain_ {0};
    RecordingProfileChannel simMep_ {1, MEP};
    RecordingProfileChannel simReserved_ {2, {true, true, true, false}};

    /** @brief Records observable outputs in manager order. The preference owner is represented at its input.
     * @param[in] operation Manager command.
     * @param[in] slot Explicit route key.
     * @param[in] reply Command response.
     * @return Outer result, caller output, cached port and observed external effects.
     */
    std::string Run(const std::string &operation, int32_t slot, const std::string &reply)
    {
        auto &driver = slot == 0 ? simPlain_ : (slot == 1 ? simMep_ : simReserved_);
        const auto command = Command(operation, /* flag = */ slot == 1);
        const auto output = driver.Execute(driver.Next(), command, reply);
        int32_t code = 89;
        const auto outer = AssignLocalProfileLegacyResult(output.simLegacy_, code);
        auto value = std::to_string(code);
        if (operation == "dp" || operation == "ds") {
            EXPECT_FALSE(output.simLegacy_.simCardEnumResult_);
            value = output.simResponse_;
        } else if (operation == "cancel") {
            value += "/" + output.simResponse_;
        }
        if (output.simReachedLegacyPreferenceNode_) {
            driver.simObserver_.simEvents_ += " persist.telephony.userPreferPrimarySlot=true";
        }
        int32_t port = -1;
        EXPECT_EQ(driver.simProfile_.GetEsimPortIndex(driver.simSession_, port), slot == 2 ? UNAVAILABLE : 0);
        return std::to_string(outer) + " " + value + " " + std::to_string(port) + " " + driver.simObserver_.simEvents_;
    }
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T02.PreservesCharacterizedBehavior
// business: Change eUICC profiles and observe both recovery nodes
// preconditions: Explicit application generation and ordinary file route with synthetic modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::BeginChange
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfileChannel supplies channel events and observes subscription reads
// assertions: Compare wire commands, dual results, address cache and output order across twenty rows
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::BeginChange
// coverage_boundary: Host Card commands only. No parameter persistence or product routing.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T02, PreservesCharacterizedBehavior)
{
    ProfileTraceTestDriver driver;
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    auto check = [&](const char *id, const std::string &operation, int32_t slot, const std::string &reply,
        const std::string &arguments, const std::string &expected) {
        const auto input = operation + " " + std::to_string(slot) + " " + reply + " " + arguments;
        trace.Check("ProfileChange", id, input, expected, driver.Run(operation, slot, reply));
    };
    check("disabled0", "disable", 0, "BF3203800107", "1234/3 plain false",
        "0 7 3 persist.telephony.last_deactive_profile_slot0=401 open BF3209A0045A0221438101FF close "
        "persist.telephony.last_deactive_profile=901");
    check("disabled1", "disable", 1, "refused", "1234/3 mep true",
        "0 10002 3 persist.telephony.last_deactive_profile_slot1=402 open "
        "persist.telephony.last_deactive_profile=902");
    check("mep-disable", "disable", 1, "BF3203800100", "1234/3 mep true",
        "0 0 3 persist.telephony.last_deactive_profile_slot1=402 open BF3209A0045A022143810100 close "
        "persist.telephony.last_deactive_profile=902");
    check("switch", "switch", 1, "BF3103800104", "1234/3 mep true",
        "0 4 3 open BF310CA0045A022143810100820103 close "
        "persist.telephony.userPreferPrimarySlot=true");
    check("switch-open", "switch", 0, "refused", "1234/3 plain false",
        "0 10002 3 open persist.telephony.userPreferPrimarySlot=true");
    check("switch-ok", "switch", 0, "BF3103800100", "1234/3 plain false",
        "0 0 3 open BF3109A0045A0221438101FF close persist.telephony.userPreferPrimarySlot=true");
    check("delete", "delete", 0, "BF3303800102", "1234 plain",
        "0 2 3 open BF33045A022143 close");
    check("nickname", "nickname", 0, "BF2903800100", "1234/A plain",
        "0 0 3 open BF29075A022143900141 close");
    check("nickname-missing", "nickname", 0, "BF2903810101", "1234/A plain",
        "0 10000 3 open BF29075A022143900141 close");
    check("reset", "reset", 0, "BF3403800105", "4 plain",
        "0 5 3 open BF3404820205A0 close");
    check("set", "set", 0, "BF3F03800103", "B plain",
        "0 3 3 open BF3F030C0142 close");
    check("empty", "dp", 0, "BF3C00", "- plain",
        "83886080  3 open BF3C00 close");
    check("dp", "dp", 0, "BF3C06800141810142", "- plain",
        "0 41 3 open BF3C00 close");
    check("dp-retain", "dp", 0, "BF3C03810142", "- plain",
        "0 41 3 open BF3C00 close");
    check("ds", "ds", 0, "BF3C06800141810142", "9 plain",
        "0 B 9 open BF3C00 close");
    check("ds-open", "ds", 0, "refused", "9 plain",
        "0  9 open");
    check("cancel", "cancel", 0, "BF4103800103", "ABCD/2 plain",
        "0 0/BF4103800103 9 open BF41078002ABCD810102 close");
    check("cancel-refused", "cancel", 0, "refused", "ABCD/2 plain",
        "83886080 10002/ 9 open");
    check("cancel-send", "cancel", 0, "rejected", "ABCD/2 plain",
        "83886080 10006/ 9 open BF41078002ABCD810102 close");
    check("invalid", "disable", 2, "absent", "1234/3 plain false",
        "83886087 89 -1 ");
    trace.Publish(0, 0xe75d7e69ceb640f7ULL);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T02.TimeoutAndSubmissionResults
// business: Separate card cancellation from local timeout and submission failure
// preconditions: Explicit application generation and ordinary file route with synthetic modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::BeginChange
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfileChannel supplies channel events and observes subscription reads
// assertions: Only cancellation reports 10007 on expiry. The address setter waits after refusal.
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::BeginChange
// coverage_boundary: Host Card commands only. No parameter persistence or product routing.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T02, TimeoutAndSubmissionResults)
{
    RecordingProfileChannel driver(43);
    for (const auto &name : {"switch", "disable", "delete", "nickname", "reset", "set", "cancel", "dp", "ds"}) {
        SCOPED_TRACE(name);
        const auto command = Command(name, /* flag = */ false);
        const auto result = driver.Execute(driver.Next(), command, "timeout");
        const auto op = command.simOperation_;
        const bool cancel = op == Operation::CANCEL_SESSION;
        EXPECT_EQ(result.simLegacy_.simOuterLegacyResult_, cancel || op == Operation::GET_SMDP ? FAILURE : 0);
        if (op == Operation::GET_SMDP || op == Operation::GET_SMDS) {
            EXPECT_FALSE(result.simLegacy_.simCardEnumResult_);
        } else {
            EXPECT_EQ(result.simLegacy_.simCardEnumResult_, cancel ? 10007 : 10000);
        }
        EXPECT_TRUE(result.simResponse_.empty());
        EXPECT_EQ(result.simReachedLegacyPreferenceNode_, op == Operation::SWITCH);
        if (op == Operation::DISABLE) {
            EXPECT_EQ(driver.simObserver_.simEvents_,
                "open BF3209A0045A0221438101FF close persist.telephony.last_deactive_profile=944");
        }
    }
    const auto request = driver.Next();
    auto &profile = driver.simProfile_;
    auto &file = profile.ChangeChannel();
    EXPECT_FALSE(profile.BeginChange(request, Command("set", /* caller flag = */ false), driver.simObserver_));
    const auto wire = driver.simStep_.simAction_.simRef_;
    EXPECT_EQ(profile.Reply(wire, {Event::SUBMISSION_FAILED}, driver.simSession_).simAction_, Action::NONE);
    EXPECT_EQ(file.ExpireApdu(wire, 19999).simAction_, Action::NONE);
    const auto close = file.ExpireApdu(wire, 20000);
    ASSERT_EQ(close.simAction_, Action::CLOSE);
    EXPECT_EQ(profile.Reply(wire, {Event::RESPONSE, 0x90, 0, "BF3F03800100"}, driver.simSession_).simAction_,
        Action::NONE);
    const auto finish = file.CompleteClose(close.simRef_);
    const auto result = profile.FinishChange(finish, driver.simSession_);
    ASSERT_TRUE(result);
    EXPECT_EQ(result->simLegacy_.simCardEnumResult_, 10000);
    EXPECT_TRUE(file.ConfirmEnd({request, 7, true, true}));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T02.GenerationAndAccess
// business: Reject invalid callers and stale completions
// preconditions: Explicit application generation and ordinary file route with synthetic modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::BeginChange
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfileChannel supplies channel events and observes subscription reads
// assertions: No new output on stale, repeated, wrong-step or stopped requests. Only the original lease can drain.
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::BeginChange
// coverage_boundary: Host Card commands only. No parameter persistence or product routing.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T02, GenerationAndAccess)
{
    RecordingProfileChannel disabled(0, {});
    const auto command = Command("disable", /* caller flag = */ false);
    auto failure = disabled.Execute(disabled.Next(), command, "absent");
    EXPECT_EQ(failure.simLegacy_.simOuterLegacyResult_, 83886123);
    EXPECT_FALSE(failure.simLegacy_.simCardEnumResult_);
    EXPECT_TRUE(disabled.simObserver_.simEvents_.empty());
    RecordingProfileChannel driver(0);
    auto &profile = driver.simProfile_;
    auto &file = profile.ChangeChannel();
    auto replacement = driver.Next();
    ++replacement.simSession_.simSessionGeneration_;
    EXPECT_EQ(driver.Execute(replacement, command, "absent").simLegacy_.simOuterLegacyResult_, UNAVAILABLE);
    auto wrong = driver.Next();
    wrong.simStep_.simRequest_.simOwner_ = SimRequestOwner::LegacyBridge;
    EXPECT_EQ(driver.Execute(wrong, command, "absent").simLegacy_.simOuterLegacyResult_, UNAVAILABLE);
    EXPECT_TRUE(driver.simObserver_.simEvents_.empty());

    const auto original = driver.Next();
    EXPECT_FALSE(profile.BeginChange(original, command, driver.simObserver_));
    const auto wire = driver.simStep_.simAction_.simRef_;
    ASSERT_EQ(driver.simStep_.simAction_.simAction_, Action::TRANSMIT);
    EXPECT_EQ(profile.ChangeOpened(original, {SimEuiccOpenCode::OK, 7}, driver.simSession_).simAction_.simAction_,
        Action::NONE);
    EXPECT_TRUE(profile.BeginChange(original, command, driver.simObserver_));
    auto other = wire;
    ++other.simCaller_.simStep_.simAttempt_;
    const SimEuiccApduReply reply {Event::RESPONSE, 0x90, 0, "BF3203800100"};
    EXPECT_EQ(profile.Reply(other, reply, driver.simSession_).simAction_, Action::NONE);
    const auto close = profile.Reply(wire, reply, driver.simSession_);
    ASSERT_EQ(close.simAction_, Action::CLOSE);
    const auto finish = file.CompleteClose(close.simRef_);
    auto stale = finish;
    stale.simRef_.simCaller_ = replacement;
    EXPECT_FALSE(profile.FinishChange(stale, driver.simSession_));
    const auto result = profile.FinishChange(finish, replacement.simSession_);
    ASSERT_TRUE(result);
    EXPECT_EQ(result->simLegacy_.simOuterLegacyResult_, UNAVAILABLE);
    EXPECT_FALSE(result->simLegacy_.simCardEnumResult_);
    EXPECT_EQ(driver.simObserver_.simEvents_, "persist.telephony.last_deactive_profile_slot0=401 open");
    EXPECT_FALSE(profile.FinishChange(finish, driver.simSession_));
    EXPECT_FALSE(file.ConfirmEnd({replacement, 7, true, true}));
    EXPECT_TRUE(file.ConfirmEnd({original, 7, true, true}));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T02.StopAndLateGrant
// business: Keep an abandoned selection alive until the device returns
// preconditions: Explicit application generation and ordinary file route with synthetic modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::BeginChange
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfileChannel supplies channel events and observes subscription reads
// assertions: Stop seals admission. A late positive grant is closed as a spare without a successor command.
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::BeginChange
// coverage_boundary: Host Card commands only. No parameter persistence or product routing.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T02, StopAndLateGrant)
{
    RecordingProfileChannel driver(1, MEP);
    driver.simDefer_ = true;
    const auto request = driver.Next();
    auto &profile = driver.simProfile_;
    auto &file = profile.ChangeChannel();
    const auto command = Command("disable", /* caller flag = */ true);
    EXPECT_FALSE(profile.BeginChange(request, command, driver.simObserver_));
    profile.Stop();
    ASSERT_TRUE(driver.simStep_.simResult_);
    EXPECT_EQ(driver.simStep_.simResult_->simLegacy_.simOuterLegacyResult_, UNAVAILABLE);
    EXPECT_FALSE(profile.IsDrained());
    EXPECT_TRUE(file.CompleteOpen(request, 9, driver.simSession_));
    EXPECT_EQ(driver.simSpare_, 9);
    EXPECT_FALSE(file.CompleteOpen(request, 9, driver.simSession_));
    EXPECT_FALSE(file.ConfirmEnd({request, 9, false, true}));
    EXPECT_EQ(driver.simObserver_.simEvents_, "persist.telephony.last_deactive_profile_slot1=402 open");
    EXPECT_TRUE(file.ConfirmEnd({request, 9, true, true}));
    EXPECT_TRUE(profile.IsDrained());
    EXPECT_EQ(driver.Execute(driver.Next(), command, "absent").simLegacy_.simOuterLegacyResult_, UNAVAILABLE);
    EXPECT_TRUE(driver.simObserver_.simEvents_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T02.RaceDeadlineAndReply
// business: Resolve a single ordinary operation while the file is shared
// preconditions: Explicit application generation and ordinary file route with synthetic modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::BeginChange
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfileChannel supplies channel events and observes subscription reads
// assertions: Only one close wins. A late response cannot change a new command with the same channel number.
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::BeginChange
// coverage_boundary: Host Card commands only. No parameter persistence or product routing.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T02, RaceDeadlineAndReply)
{
    RecordingProfileChannel driver(0);
    auto &profile = driver.simProfile_;
    auto &file = profile.ChangeChannel();
    const auto request = driver.Next();
    EXPECT_FALSE(profile.BeginChange(request, Command("switch", /* caller flag = */ true), driver.simObserver_));
    const auto wire = driver.simStep_.simAction_.simRef_;
    auto busy = profile.Begin(driver.Next(), {SimEuiccRead::INVENTORY});
    ASSERT_TRUE(busy);
    EXPECT_EQ(busy->simCardCode_, 10001);
    const auto deletion = Command("delete", /* caller flag = */ false);
    const auto rejected = profile.BeginChange(driver.Next(), deletion, driver.simObserver_);
    ASSERT_TRUE(rejected);
    EXPECT_EQ(rejected->simLegacy_.simCardEnumResult_, 10001);
    SimEuiccChannelAction timer;
    // Both workers borrow the same file through join. The channel arbitrates the only legal close.
    std::thread deadline([&file, &timer, wire] { timer = file.ExpireApdu(wire, 20000); });
    const SimEuiccApduReply reply {Event::RESPONSE, 0x90, 0, "BF3103800107"};
    const auto response = profile.Reply(wire, reply, driver.simSession_);
    deadline.join();
    EXPECT_NE(response.simAction_, timer.simAction_);
    const auto close = response.simAction_ == Action::CLOSE ? response : timer;
    ASSERT_EQ(close.simAction_, Action::CLOSE);
    const auto finish = file.CompleteClose(close.simRef_);
    const auto result = profile.FinishChange(finish, driver.simSession_);
    ASSERT_TRUE(result);
    EXPECT_TRUE(result->simReachedLegacyPreferenceNode_);
    EXPECT_EQ(result->simLegacy_.simCardEnumResult_, response.simAction_ == Action::CLOSE ? 7 : 10000);
    EXPECT_TRUE(file.ConfirmEnd({request, 7, true, true}));

    const auto next = driver.Next();
    EXPECT_FALSE(profile.BeginChange(next, Command("switch", /* caller flag = */ false), driver.simObserver_));
    EXPECT_EQ(profile.Reply(wire, reply, driver.simSession_).simAction_, Action::NONE);
    EXPECT_FALSE(profile.FinishChange(finish, driver.simSession_));
    const auto second = driver.Respond(driver.simStep_.simAction_, "BF3103800100");
    profile.Stop();
    const auto stopped = profile.FinishChange(file.CompleteClose(second.simRef_), driver.simSession_);
    ASSERT_TRUE(stopped);
    EXPECT_FALSE(stopped->simReachedLegacyPreferenceNode_);
    EXPECT_FALSE(profile.IsDrained());
    EXPECT_TRUE(file.ConfirmEnd({next, 7, true, true}));
    EXPECT_TRUE(profile.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T02.PortCapacityAndDisable
// business: Qualify switch and disable on a sparse endpoint using the same occupancy fence
// preconditions: Explicit application generation and ordinary file route with synthetic modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::BeginChange
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
// test_doubles: RecordingProfileChannel supplies channel events and observes subscription reads
// assertions: Reject a stale route and retain capacity until independent device effect evidence arrives.
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::BeginChange
// coverage_boundary: Host Card commands only. No parameter persistence or product routing.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T02, PortCapacityAndDisable)
{
    RecordingProfileChannel driver(43, MEP);
    const auto original = driver.Next();
    const SimSlotId slot {43};
    SimSlotCatalog catalog({{slot, SimEndpointKind::EuiccCapable, 43, SimRadioDomainId {"radio"},
        SimVisibilityClass::Ordinary, false}}, {9, 1, 1, 1, 1});
    SimResourceBarrier barrier(EPOCH);
    SimActivationCapability capability;
    capability.simPools_ = {{{"active"}, SimActivationPoolKind::ACTIVE_SUBSCRIPTIONS, 1},
        {{"port"}, SimActivationPoolKind::EUICC_PORT, 1}};
    capability.simEndpoints_ = {{slot, {{"active"}}, true}};
    capability.simPorts_ = {{"euicc-a", 3, 17, {slot}, {{"port"}}}};
    SimActivationCapacityAdmission admission(barrier, catalog, capability);
    ASSERT_TRUE(admission.RegisterCapability());
    ASSERT_TRUE(admission.AcceptInitialOccupancy({EPOCH, true, {}}));
    const auto stale = admission.Admit({slot, SimVerifiedPortRoute {"euicc-a", 3, 16}}, original.simStep_);
    EXPECT_EQ(stale.simReason_, SimActivationAdmissionReason::PORT_ROUTE_STALE);
    EXPECT_FALSE(stale.simLease_);
    EXPECT_TRUE(driver.simObserver_.simEvents_.empty());
    const auto accepted = admission.Admit({slot, SimVerifiedPortRoute {"euicc-a", 3, 17}}, original.simStep_);
    ASSERT_TRUE(accepted.simLease_);
    ASSERT_TRUE(barrier.MarkCapacitySent(*accepted.simLease_));
    const auto result = driver.Execute(original, Command("switch", /* caller flag = */ true), "BF3103800100");
    ASSERT_EQ(result.simLegacy_.simCardEnumResult_, 0);
    EXPECT_TRUE(admission.HasUnsettledAdmissions());
    EXPECT_EQ(barrier.SettleCapacity(*accepted.simLease_,
        {original.simStep_, SimEffectKnowledge::ConfirmedApplied, true}), SimCapacitySettlement::HELD);
    const auto fence = barrier.ReadCapacityOccupant(slot);
    ASSERT_TRUE(fence);
    const auto failed = driver.Execute(driver.Next(), Command("disable", /* caller flag = */ true), "BF3203800107");
    EXPECT_EQ(failed.simLegacy_.simCardEnumResult_, 7);
    EXPECT_FALSE(barrier.ReleaseCapacityOccupancy({EPOCH, slot, *fence, false}));
    EXPECT_EQ(barrier.ReadCapacityOccupant(slot), fence);
    const auto disabled = driver.Execute(driver.Next(), Command("disable", /* caller flag = */ true), "BF3203800100");
    EXPECT_EQ(disabled.simLegacy_.simCardEnumResult_, 0);
    EXPECT_FALSE(barrier.ReleaseCapacityOccupancy({EPOCH, slot, *fence + 1, true}));
    EXPECT_TRUE(barrier.ReleaseCapacityOccupancy({EPOCH, slot, *fence, true}));
    EXPECT_FALSE(barrier.ReadCapacityOccupant(slot));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP52T02.EncodingAndWakeup
// business: Preserve file defaults and MEP encoding at boundary values
// preconditions: Explicit application generation and ordinary file route with synthetic modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::BeginChange
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
// test_doubles: ProfileChangeTestDriver supplies channel events and observes subscription reads
// assertions: Check odd BCD, unsigned port, long BER length, missing payload and malformed response.
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::BeginChange
// coverage_boundary: Host Card commands only. No parameter persistence or product routing.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP52T02, EncodingAndWakeup)
{

    RecordingProfileChannel driver(43, {true, true, false, false, false, true});
    const SimProfileCommand enable {Operation::SWITCH, 128, "123"};
    const auto malformed = driver.Execute(driver.Next(), enable, "BF3103800201");
    EXPECT_EQ(malformed.simLegacy_.simCardEnumResult_, 10000);
    EXPECT_EQ(driver.simObserver_.simEvents_, "open BF310CA0045A022103810100820180 close");
    const auto disable = driver.Execute(driver.Next(), {Operation::DISABLE, 128, "123"}, "BF3203800100");
    EXPECT_EQ(disable.simLegacy_.simCardEnumResult_, 0);
    EXPECT_EQ(driver.simObserver_.simEvents_,
        "open BF3209A0045A0221038101FF close persist.telephony.last_deactive_profile=944");
    const SimProfileCommand set {Operation::SET_SMDP, 0, {}, std::string(128, 'D')};
    EXPECT_EQ(driver.Execute(driver.Next(), set, "BF3F03800100").simLegacy_.simCardEnumResult_, 0);
    EXPECT_EQ(driver.simObserver_.simEvents_, "open BF3F81830C8180" + std::string(256, '4') + " close");

    auto &profile = driver.simProfile_;
    const auto request = driver.Next();
    const auto cancel = Command("cancel", /* caller flag = */ false);
    EXPECT_FALSE(profile.BeginChange(request, cancel, driver.simObserver_));
    const auto wire = driver.simStep_.simAction_.simRef_;
    const auto close = profile.Reply(wire, {Event::MISSING_PAYLOAD}, driver.simSession_);
    ASSERT_EQ(close.simAction_, Action::CLOSE);
    const auto finish = profile.ChangeChannel().CompleteClose(close.simRef_);
    const auto result = profile.FinishChange(finish, driver.simSession_);
    ASSERT_TRUE(result);
    EXPECT_EQ(result->simLegacy_.simOuterLegacyResult_, 0);
    EXPECT_EQ(result->simLegacy_.simCardEnumResult_, 0);
    EXPECT_TRUE(result->simResponse_.empty());
    EXPECT_TRUE(profile.ChangeChannel().ConfirmEnd({request, 7, true, true}));
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
