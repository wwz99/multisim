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
/** @file Host Card provisioning over the real channel and resource barrier with controlled modem evidence. */

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../../shared/euicc_provisioning_scenario.h"
#include "card/esim/provisioning/euicc_provisioning.h"
#include "device/resource/resource_barrier.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using Row = SimGuard::ProvisioningTestScenario;
using Admission = SimProvisioningAdmission;
using Action = SimEuiccAction;
constexpr SimRuntimeEpoch EPOCH {53, 11};
constexpr bool MEP_DISABLED = false;
constexpr auto RESPONSE = SimEuiccApduEvent::RESPONSE;

/** @brief Binds one sparse application and its original external waiter to a fresh local step.
 * @param[in] id Request and waiter value within the test epoch.
 * @param[in] session Application generation selected by the host.
 * @return A download request with an independently identified parent.
 */
SimDownloadRequest Download(uint64_t id, const SimSessionRef &session)
{
    const SimStepRef step {{id, EPOCH, SimRequestOwner::LocalCard}, 4, 2};
    const SimStepRef parent {{id + 50, EPOCH, SimRequestOwner::LegacyBridge}, 3, 1};
    return {{step, parent, session.simApplication_, session, {SimSynchronousCompletionRoute {{id}}, false}}, 3};
}

/** @brief Isolates a verified endpoint, delivering the open receipt inline through the real channel.
 * @note All port actions run synchronously. Each test joins its workers before destroying the file or barrier.
 */
class RecordingProvisioningPort final : public SimEuiccChannelPort {
public:
    /** @brief Selects a distinct product route for this application.
     * @param[in] slot Sparse slot supplied by the test topology.
     * @param[in] domain Verified device key independent of the slot number.
     */
    explicit RecordingProvisioningPort(int32_t slot = 41, const std::string &domain = "device-b")
        : simSession_ {EPOCH, {{slot}, "euicc-app"}, 19}, simRoute_ {domain, 3, 5}
    {
        const SimResourceKey key {domain};
        EXPECT_TRUE(simBarrier_.RegisterForInitialCheck(key));
        EXPECT_TRUE(simBarrier_.AcceptInitialRecoveryEvidence(key, {EPOCH, true, true}));
    }

    /** @brief Registers the original device obligation before any immediate reply.
     * @see SimEuiccChannelPort::TryOpen
     */
    bool TryOpen(const SimEuiccOpenCommand &command) override
    {
        ++simOpens_;
        if (simRefuse_) {
            return false;
        }
        simOriginal_ = command.simOriginal_;
        simLease_ = simBarrier_.Acquire({SimResourceKey {simRoute_.simPhysicalEuiccDomain_}}, simOriginal_.simStep_,
            SimEffectRequirement::NoBusinessWrite);
        if (!simLease_) {
            return false;
        }
        EXPECT_TRUE(simBarrier_.MarkSent(*simLease_));
        EXPECT_EQ(command.simWaitMilliseconds_, 8000u);
        EXPECT_FALSE(command.simCommandPort_);
        EXPECT_TRUE(command.simAid_ == u"A0000005591010FFFFFFFF8900000100");
        if (!simDelayOpen_) {
            EXPECT_TRUE(simChannel_.CompleteOpen(simOriginal_, simChannelId_, simSession_));
        }
        return true;
    }

    /** @brief Forwards the original open association even when Stop settles the wait.
     * @see SimEuiccChannelPort::FinishWait
     */
    void FinishWait(const SimEuiccOpenRef &original, SimEuiccOpenResult result) override
    {
        ++simWaits_;
        simUpdate_ = simCard_.OnOpen(original, result, simSession_);
    }

    /** @brief Accounts for a channel acquired after the waiter left.
     * @see SimEuiccChannelPort::CloseSpare
     */
    void CloseSpare(const SimEuiccOpenRef &original, int32_t channelId) override
    {
        EXPECT_TRUE(original == simOriginal_);
        EXPECT_EQ(channelId, simChannelId_);
        ++simSpares_;
    }

    /** @brief Confirms termination separately from close acknowledgement, then drains on the original lease. */
    void End()
    {
        ASSERT_TRUE(simLease_);
        EXPECT_TRUE(simBarrier_.Complete(*simLease_, {simOriginal_.simStep_, SimEffectKnowledge::Unknown, true, true}));
        EXPECT_TRUE(simChannel_.ConfirmEnd({simOriginal_, simChannelId_, true, true}));
        simLease_.reset();
    }

    /** @brief Supplies the same ordered synthetic fields as the Legacy manager driver.
     * @param[in] row Shared card response and input selection.
     * @return Observed wire and result checks without copying sensitive fields to the report.
     */
    SimGuard::ProvisioningObservation Run(const Row &row)
    {
        const auto request = Download(7, simSession_);
        simChannelId_ = row.simReply_ == Row::Reply::REJECT_OPEN ? 0 : 7;
        const SimPrepareConfig prepare {"AgEB", "AgEC", row.simOperation_ == Row::Operation::WITH_HASH ?
            "qrs=" : "", "AgEE"};
        const auto admitted = row.simOperation_ == Row::Operation::AUTH ?
            simCard_.AuthenticateServer(request, simAuth_, {simMapping_}) : simCard_.PrepareDownload(request, prepare);
        EXPECT_EQ(admitted, Admission::ACCEPTED);
        EXPECT_EQ(simOpens_, 1);
        EXPECT_EQ(simWaits_, 1);
        SimGuard::ProvisioningObservation observed;
        const auto &block = simUpdate_.simAction_;
        if (block.simAction_ == Action::TRANSMIT) {
            ++observed.simSends_;
            const auto &header = block.simHeader_;
            observed.simWireMatches_ = block.simRef_.simChannelId_ == 7 && header.simInstruction_ == 0xE2 &&
                header.simP1_ == 0x91 && header.simP2_ == 0 && row.MatchesCommand(block.simHex_);
            const int32_t sw2 = row.simReply_ == Row::Reply::BAD_STATUS ? 1 : 0;
            const auto close = row.simReply_ == Row::Reply::SILENT ?
                simChannel_.ExpireApdu(block.simRef_, 20000) :
                simChannel_.CompleteApdu(block.simRef_, {RESPONSE, 0x90, sw2, row.simBody_}, simSession_);
            if (close.simAction_ == Action::CLOSE) {
                ++observed.simCloses_;
                simUpdate_ = simCard_.CompleteClose(close.simRef_, simSession_);
            }
        }
        if (simUpdate_.simCompletion_ && simUpdate_.simCompletion_->simBody_) {
            const auto &result = *simUpdate_.simCompletion_;
            EXPECT_TRUE(result.simOriginal_.simContext_.simStep_ == request.simContext_.simStep_);
            EXPECT_EQ(result.simOriginal_.simPortIndex_, 3);
            observed.simCode_ = result.simBody_->simCode_;
            observed.simResponseMatches_ = result.simBody_->simResponse_ == row.simResponse_;
        }
        End();
        simCard_.Stop();
        EXPECT_TRUE(simCard_.IsDrained());
        return observed;
    }

    const SimSessionRef simSession_;
    const SimVerifiedPortRoute simRoute_;
    const SimEuiccImei simMapping_ {simSession_, simRoute_, "123456789012345"};
    const SimAuthenticateConfig simAuth_ {"m", "AgEB", "AgEC", "AgED", "AgEE"};
    const SimPrepareConfig simPrepare_ {"AgEB", "AgEC", "", "AgEE"};
    SimResourceBarrier simBarrier_ {EPOCH};
    std::optional<SimResourceLease> simLease_;
    SimEuiccChannel simChannel_ {simSession_, *this, MEP_DISABLED};
    SimEuiccProvisioning simCard_ {simChannel_, simSession_, simRoute_};
    SimEuiccOpenRef simOriginal_ {};
    SimProvisioningUpdate simUpdate_;
    int32_t simChannelId_ = 7;
    int simOpens_ = 0;
    int simWaits_ = 0;
    int simSpares_ = 0;
    bool simDelayOpen_ = false;
    bool simRefuse_ = false;
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T01.PreservesCharacterizedBehavior
// business: Single endpoint server authentication and Prepare
// preconditions: Verified sparse Card session and controlled modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::AuthenticateServer
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::AuthenticateServer → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingProvisioningPort with a real device barrier
// assertions: Compare 17 command, response, deadline and close observations
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::AuthenticateServer
// coverage_boundary: Local Card Host steps only. Native mapping and remote download remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T01, PreservesCharacterizedBehavior)
{
    SimGuard::ExerciseProvisioning(SimGuard::BehaviorSide::Target, [](const Row &row) {
        return RecordingProvisioningPort().Run(row);
    });
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T01.MissingAmbiguousAndStaleMappingsSendNothing
// business: Require a unique current product IMEI
// preconditions: Verified sparse Card session and controlled modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::AuthenticateServer
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::AuthenticateServer → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingProvisioningPort with a real device barrier
// assertions: No opens or completions for stale, invalid or ambiguous mappings
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::AuthenticateServer
// coverage_boundary: Local Card Host steps only. Native mapping and remote download remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T01, MissingAmbiguousAndStaleMappingsSendNothing)
{
    RecordingProvisioningPort port;
    const auto request = Download(11, port.simSession_);
    auto stale = port.simMapping_;
    ++stale.simSession_.simSessionGeneration_;
    auto oldRoute = port.simMapping_;
    --oldRoute.simRoute_.simRouteRevision_;
    auto wrongPort = port.simMapping_;
    ++wrongPort.simRoute_.simPortIndex_;
    auto neighbor = port.simMapping_;
    neighbor.simRoute_.simPhysicalEuiccDomain_ = "device-a";
    auto invalid = port.simMapping_;
    invalid.simImei_ = "invalid";
    const std::vector<std::vector<SimEuiccImei>> rejected {
        {}, {stale}, {neighbor}, {oldRoute}, {wrongPort}, {invalid}, {port.simMapping_, port.simMapping_},
        {port.simMapping_, invalid}};
    for (const auto &mapping : rejected) {
        EXPECT_EQ(port.simCard_.AuthenticateServer(request, port.simAuth_, mapping), Admission::UNMAPPED);
    }
    SimEuiccProvisioning absent(port.simChannel_, port.simSession_, std::nullopt);
    EXPECT_EQ(absent.AuthenticateServer(request, port.simAuth_, {port.simMapping_}), Admission::UNMAPPED);
    EXPECT_EQ(port.simOpens_, 0);
    EXPECT_EQ(port.simWaits_, 0);
    port.simCard_.Stop();
    EXPECT_TRUE(port.simCard_.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T01.CrossMappedEndpointsAndStaleReplies
// business: Isolate simultaneous endpoints across card replacement
// preconditions: Verified sparse Card session and controlled modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::AuthenticateServer
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::AuthenticateServer → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingProvisioningPort with a real device barrier
// assertions: Verify TAC, IMEI, stale cleanup and current result
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::AuthenticateServer
// coverage_boundary: Local Card Host steps only. Native mapping and remote download remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T01, CrossMappedEndpointsAndStaleReplies)
{
    RecordingProvisioningPort first(91, "euicc-b");
    RecordingProvisioningPort second(7, "euicc-a");
    auto secondIdentity = second.simMapping_;
    secondIdentity.simImei_ = "9876543210987654";
    const std::vector<SimEuiccImei> mappings {secondIdentity, first.simMapping_};
    for (auto *port : {&first, &second}) {
        const auto request = Download(12, port->simSession_);
        ASSERT_EQ(port->simCard_.AuthenticateServer(request, port->simAuth_, mappings), Admission::ACCEPTED);
        ASSERT_EQ(port->simUpdate_.simAction_.simAction_, Action::TRANSMIT);
    }
    const auto &left = first.simUpdate_.simAction_;
    const auto &right = second.simUpdate_.simAction_;
    EXPECT_TRUE(left.simHex_.find("8208214365870921435F") != std::string::npos);
    EXPECT_TRUE(right.simHex_.find("800489674523") != std::string::npos);
    EXPECT_TRUE(right.simHex_.find("82088967452301896745") != std::string::npos);
    const SimEuiccApduReply reply {RESPONSE, 0x90, 0, "BF3803020101"};
    EXPECT_EQ(second.simChannel_.CompleteApdu(left.simRef_, reply, second.simSession_).simAction_, Action::NONE);
    auto changed = first.simSession_;
    ++changed.simSessionGeneration_;
    const auto oldClose = first.simChannel_.CompleteApdu(left.simRef_, reply, changed);
    const auto close = second.simChannel_.CompleteApdu(right.simRef_, reply, second.simSession_);
    EXPECT_FALSE(first.simCard_.CompleteClose(close.simRef_, first.simSession_).simCompletion_);
    const auto old = first.simCard_.CompleteClose(oldClose.simRef_, changed);
    ASSERT_TRUE(old.simCompletion_);
    EXPECT_FALSE(old.simCompletion_->simBody_);
    const auto result = second.simCard_.CompleteClose(close.simRef_, second.simSession_);
    ASSERT_TRUE(result.simCompletion_ && result.simCompletion_->simBody_);
    EXPECT_TRUE(result.simCompletion_->simBody_->simResponse_ == reply.simHex_);
    first.End();
    second.End();
    first.simCard_.Stop();
    second.simCard_.Stop();
    EXPECT_TRUE(first.simCard_.IsDrained() && second.simCard_.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T01.ParentAndWaiterSurviveFragmentAndRetry
// business: Preserve parent and waiter through GET RESPONSE and close retry
// preconditions: Verified sparse Card session and controlled modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::PrepareDownload
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::PrepareDownload → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingProvisioningPort with a real device barrier
// assertions: Only the current attempt returns the original result and route
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::PrepareDownload
// coverage_boundary: Local Card Host steps only. Native mapping and remote download remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T01, ParentAndWaiterSurviveFragmentAndRetry)
{
    RecordingProvisioningPort port;
    auto request = Download(81, port.simSession_);
    auto wrong = request;
    wrong.simContext_.simStep_.simRequest_.simOwner_ = SimRequestOwner::Assignment;
    EXPECT_EQ(port.simCard_.PrepareDownload(wrong, port.simPrepare_), Admission::REJECTED);
    wrong = request;
    ++wrong.simContext_.simSentSession_->simSessionGeneration_;
    EXPECT_EQ(port.simCard_.PrepareDownload(wrong, port.simPrepare_), Admission::REJECTED);
    EXPECT_EQ(port.simOpens_, 0);
    auto prepare = port.simPrepare_;
    prepare.simHashCc_ = std::string(344, 'A');
    ASSERT_EQ(port.simCard_.PrepareDownload(request, prepare), Admission::ACCEPTED);
    EXPECT_EQ(port.simCard_.PrepareDownload(Download(82, port.simSession_), prepare), Admission::REJECTED);
    const auto &block = port.simUpdate_.simAction_;
    ASSERT_EQ(block.simHeader_.simP3_, 255);
    EXPECT_EQ(block.simHeader_.simP1_, 0x11);
    auto &file = port.simChannel_;
    const auto tail = file.CompleteApdu(block.simRef_, {RESPONSE, 0x90}, port.simSession_);
    EXPECT_EQ(tail.simHeader_.simP3_, 21);
    const auto read = file.CompleteApdu(tail.simRef_, {RESPONSE, 0x61, 3, "BF2103"}, port.simSession_);
    EXPECT_EQ(read.simHeader_.simInstruction_, 0xC0);
    auto stale = read.simRef_;
    ++stale.simCaller_.simStep_.simAttempt_;
    EXPECT_EQ(file.CompleteApdu(stale, {RESPONSE, 0x90}, port.simSession_).simAction_, Action::NONE);
    const auto close = file.CompleteApdu(read.simRef_, {RESPONSE, 0x90, 0, "020101"}, port.simSession_);
    auto &card = port.simCard_;
    const auto retry = card.ExpireClose(close.simRef_, 4000, SimEuiccCloseRetry::SAFE_ON_ORIGINAL_LEASE,
        port.simSession_);
    ASSERT_EQ(retry.simAction_.simAction_, Action::CLOSE);
    EXPECT_FALSE(card.CompleteClose(close.simRef_, port.simSession_).simCompletion_);
    const auto result = card.CompleteClose(retry.simAction_.simRef_, port.simSession_);
    ASSERT_TRUE(result.simCompletion_ && result.simCompletion_->simBody_);
    EXPECT_TRUE(result.simCompletion_->simBody_->simResponse_ == "vyEDAgEB");
    const auto &origin = result.simCompletion_->simOriginal_.simContext_;
    EXPECT_TRUE(origin.simStep_ == request.simContext_.simStep_);
    EXPECT_TRUE(origin.simParent_ == request.simContext_.simParent_);
    const auto *wait = std::get_if<SimSynchronousCompletionRoute>(&origin.simCompletion_.simRoute_);
    ASSERT_NE(wait, nullptr);
    EXPECT_EQ(wait->simWaiter_.simValue_, 81u);
    EXPECT_FALSE(card.CompleteClose(retry.simAction_.simRef_, port.simSession_).simCompletion_);
    card.Stop();
    EXPECT_FALSE(card.IsDrained());
    port.End();
    EXPECT_TRUE(card.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T01.RefusedLeaseAndLateOpen
// business: Handle refusal, timeout and late open
// preconditions: Verified sparse Card session and controlled modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::PrepareDownload
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::PrepareDownload → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingProvisioningPort with a real device barrier
// assertions: One waiter, one spare close and explicit device end
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::PrepareDownload
// coverage_boundary: Local Card Host steps only. Native mapping and remote download remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T01, RefusedLeaseAndLateOpen)
{
    RecordingProvisioningPort port;
    port.simRefuse_ = true;
    auto &card = port.simCard_;
    EXPECT_EQ(card.PrepareDownload(Download(40, port.simSession_), port.simPrepare_), Admission::REJECTED);
    port.simRefuse_ = false;
    port.simDelayOpen_ = true;
    ASSERT_EQ(card.PrepareDownload(Download(41, port.simSession_), port.simPrepare_), Admission::ACCEPTED);
    auto stale = port.simOriginal_;
    --stale.simStep_.simRequest_.simValue_;
    EXPECT_FALSE(card.OnOpen(stale, {SimEuiccOpenCode::OPEN_FAILED}, port.simSession_).simCompletion_);
    EXPECT_TRUE(port.simChannel_.ExpireWait(port.simOriginal_, 8000));
    ASSERT_TRUE(port.simUpdate_.simCompletion_ && port.simUpdate_.simCompletion_->simBody_);
    EXPECT_EQ(port.simUpdate_.simCompletion_->simBody_->simCode_, 10002);
    card.Stop();
    card.Stop();
    EXPECT_EQ(card.PrepareDownload(Download(42, port.simSession_), port.simPrepare_), Admission::REJECTED);
    EXPECT_FALSE(card.IsDrained());
    EXPECT_TRUE(port.simChannel_.CompleteOpen(port.simOriginal_, 7, port.simSession_));
    EXPECT_EQ(port.simSpares_, 1);
    EXPECT_EQ(port.simWaits_, 1);
    EXPECT_FALSE(card.IsDrained());
    port.End();
    EXPECT_TRUE(card.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T01.StopRacesOpenAndClose
// business: Race shutdown with open completion
// preconditions: Verified sparse Card session and controlled modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::Stop
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::Stop → SimEuiccChannel::Stop
// test_doubles: RecordingProvisioningPort with a real device barrier
// assertions: Complete only original cleanup and drain after device end
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::Stop
// coverage_boundary: Local Card Host steps only. Native mapping and remote download remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T01, StopRacesOpenAndClose)
{
    for (int i = 0; i < 12; ++i) {
        RecordingProvisioningPort port;
        port.simDelayOpen_ = true;
        ASSERT_EQ(port.simCard_.PrepareDownload(Download(77, port.simSession_), port.simPrepare_), Admission::ACCEPTED);
        // Both workers borrow the file through join. Only the wait winner calls FinishWait.
        std::thread stop([&port] { port.simCard_.Stop(); });
        std::thread reply([&port] {
            EXPECT_TRUE(port.simChannel_.CompleteOpen(port.simOriginal_, 7, port.simSession_));
        });
        stop.join();
        reply.join();
        EXPECT_EQ(port.simWaits_, 1);
        auto action = port.simUpdate_.simAction_;
        if (action.simAction_ == Action::TRANSMIT) {
            action = port.simChannel_.CompleteApdu(action.simRef_, {RESPONSE, 0x90, 0, "BF2103020101"},
                port.simSession_);
        }
        if (action.simAction_ == Action::CLOSE) {
            port.simUpdate_ = port.simCard_.CompleteClose(action.simRef_, port.simSession_);
        } else {
            EXPECT_EQ(port.simSpares_, 1);
        }
        ASSERT_TRUE(port.simUpdate_.simCompletion_);
        EXPECT_FALSE(port.simUpdate_.simCompletion_->simBody_);
        EXPECT_FALSE(port.simCard_.IsDrained());
        port.End();
        EXPECT_TRUE(port.simCard_.IsDrained());
    }
}

/** @brief Checks the first channel action and settles the original authentication after close.
 * @param[in] config Synthetic server fields and matching identifier.
 * @param[in] expectedCommand No value requires immediate close. An empty string requires one empty STORE DATA.
 */
void CheckAuthenticationBoundary(const SimAuthenticateConfig &config, const std::optional<std::string> &expectedCommand)
{
    SCOPED_TRACE(config.simMatchingId_.size());
    SCOPED_TRACE(config.simServerSigned1_.size());
    RecordingProvisioningPort port;
    const auto request = Download(34, port.simSession_);
    auto &card = port.simCard_;
    ASSERT_EQ(card.AuthenticateServer(request, config, {port.simMapping_}), Admission::ACCEPTED);
    EXPECT_EQ(port.simOpens_, 1);
    EXPECT_EQ(port.simWaits_, 1);
    EXPECT_FALSE(port.simUpdate_.simCompletion_);
    auto action = port.simUpdate_.simAction_;
    EXPECT_EQ(action.simAction_, expectedCommand ? Action::TRANSMIT : Action::CLOSE);
    if (action.simAction_ == Action::TRANSMIT) {
        EXPECT_EQ(action.simHeader_.simInstruction_, 0xE2);
        EXPECT_EQ(action.simHeader_.simP1_, 0x91);
        EXPECT_TRUE(expectedCommand && action.simHex_ == *expectedCommand);
        action = port.simChannel_.CompleteApdu(action.simRef_, {RESPONSE, 0x90, 0, "BF3800"}, port.simSession_);
    }
    ASSERT_EQ(action.simAction_, Action::CLOSE);
    const auto result = card.CompleteClose(action.simRef_, port.simSession_);
    ASSERT_TRUE(result.simCompletion_ && result.simCompletion_->simBody_);
    EXPECT_TRUE(result.simCompletion_->simOriginal_.simContext_.simStep_ == request.simContext_.simStep_);
    const auto &body = *result.simCompletion_->simBody_;
    EXPECT_EQ(body.simCode_, expectedCommand ? 0 : 10006);
    EXPECT_TRUE(body.simResponse_ == (expectedCommand ? "BF3800" : ""));
    port.End();
    card.Stop();
    EXPECT_TRUE(card.IsDrained());
}

/** @brief Exercises both encoded child limits, prefix termination and channel error precedence. */
void CheckAuthenticationBuilders()
{
    RecordingProvisioningPort port;
    auto auth = port.simAuth_;
    // The complete context first exceeds the outer limit at 10198 bytes of matching ID.
    auth.simMatchingId_.assign(10197, 'm');
    const auto command = EncodeAuthentication(auth, port.simMapping_.simImei_);
    EXPECT_TRUE(command && !command->empty());
    auth.simMatchingId_ += 'm';
    CheckAuthenticationBoundary(auth, "");
    auth.simMatchingId_.assign(10236, 'm');
    CheckAuthenticationBoundary(auth, "");
    auth.simMatchingId_ += 'm';
    CheckAuthenticationBoundary(auth, std::nullopt);

    // Even with a failed context, an open rejection reaches the caller before any encoding error.
    port.simChannelId_ = 0;
    auto &card = port.simCard_;
    ASSERT_EQ(card.AuthenticateServer(Download(35, port.simSession_), auth, {port.simMapping_}), Admission::ACCEPTED);
    ASSERT_TRUE(port.simUpdate_.simCompletion_ && port.simUpdate_.simCompletion_->simBody_);
    EXPECT_EQ(port.simUpdate_.simCompletion_->simBody_->simCode_, 10002);
    EXPECT_EQ(port.simUpdate_.simAction_.simAction_, Action::NONE);
    port.End();
    card.Stop();
    EXPECT_TRUE(card.IsDrained());

    // A missing first server child stops the outer prefix but cannot mask a failed context.
    auth.simServerSigned1_.clear();
    CheckAuthenticationBoundary(auth, std::nullopt);
    auth.simMatchingId_.pop_back();
    CheckAuthenticationBoundary(auth, "BF3800");
    auth = port.simAuth_;
    // Base64 of an OCTET STRING with 10238 zero bytes and a four-byte header.
    auth.simServerSigned1_ = "BIIn/gAA" + std::string(13648, 'A');
    CheckAuthenticationBoundary(auth, "");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T01.BuilderAndResponseBoundaries
// business: Bound the ASN.1 child and response fields
// preconditions: Verified sparse Card session and controlled modem replies
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::PrepareDownload
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::PrepareDownload → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingProvisioningPort with a real device barrier
// assertions: Distinguish context failure from empty STORE DATA, close on oversized hash and reject truncated fields
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::PrepareDownload | card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::AuthenticateServer
// coverage_boundary: Local Card Host steps only. Native mapping and remote download remain external.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T01, BuilderAndResponseBoundaries)
{
    CheckAuthenticationBuilders();
    RecordingProvisioningPort port;
    auto prepare = port.simPrepare_;
    prepare.simHashCc_ = std::string(13648, 'A');
    EXPECT_FALSE(EncodePrepare(prepare).empty());
    prepare.simHashCc_ += "AAAA";
    EXPECT_TRUE(EncodePrepare(prepare).empty());
    auto &card = port.simCard_;
    ASSERT_EQ(card.PrepareDownload(Download(33, port.simSession_), prepare), Admission::ACCEPTED);
    const auto &close = port.simUpdate_.simAction_;
    ASSERT_EQ(close.simAction_, Action::CLOSE);
    const auto result = card.ExpireClose(close.simRef_, 8000, SimEuiccCloseRetry::UNRESOLVED, port.simSession_);
    ASSERT_TRUE(result.simCompletion_ && result.simCompletion_->simBody_);
    EXPECT_EQ(result.simCompletion_->simBody_->simCode_, 10006);
    card.Stop();
    EXPECT_FALSE(card.IsDrained());
    port.End();
    EXPECT_TRUE(card.IsDrained());
    for (const std::string input : {"", "F", "BF", "BF21FF", "BF2184FFFFFFFF", "BF2102", "ZZ"}) {
        EXPECT_TRUE(DecodePrepare(input).simResponse_.empty());
        EXPECT_TRUE(DecodeAuthentication(input).simResponse_.empty());
    }
    EXPECT_TRUE(DecodePrepare("BF2104A1020200").simResponse_ == "vyEEoQICAA==");
    EXPECT_EQ(DecodeAuthentication("BF3807A1058001410200").simCode_, -1);
    EXPECT_EQ(DecodeAuthentication("BF3808A1068001410201FF").simCode_, 255);
    prepare = port.simPrepare_;
    prepare.simSmdpSigned2_ = "Ag\nEB";
    EXPECT_TRUE(EncodePrepare(prepare) == "BF2109020101020102020104");
    prepare.simSmdpSignature2_.clear();
    EXPECT_TRUE(EncodePrepare(prepare) == "BF2103020101");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP53T01.SuccessorRejectsOldDeadlineAndClose
// business: Reuse a channel number only after device end
// preconditions: Two consecutive downloads on one live session with distinct original waiters
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProvisioning::CompleteClose
// production_source: card/esim/provisioning/euicc_provisioning.cpp
// call_chain: SimEuiccProvisioning::CompleteClose → SimEuiccChannel::CompleteClose
// test_doubles: RecordingProvisioningPort supplies the same channel number twice
// assertions: Duplicate open, timer and close cannot consume a successor or restore its prior output
// breakpoints: card/esim/provisioning/euicc_provisioning.cpp#SimEuiccProvisioning::CompleteClose
// coverage_boundary: Local file and device barrier only. No physical modem or remote service.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP53T01, SuccessorRejectsOldDeadlineAndClose)
{
    RecordingProvisioningPort port;
    auto &card = port.simCard_;
    auto &file = port.simChannel_;
    const auto first = Download(92, port.simSession_);
    ASSERT_EQ(card.AuthenticateServer(first, port.simAuth_, {port.simMapping_}), Admission::ACCEPTED);
    const auto oldBlock = port.simUpdate_.simAction_.simRef_;
    const auto oldClose = file.CompleteApdu(oldBlock, {RESPONSE, 0x90, 0, "BF3803020101"}, port.simSession_);
    const auto delivered = card.CompleteClose(oldClose.simRef_, port.simSession_);
    ASSERT_TRUE(delivered.simCompletion_ && delivered.simCompletion_->simBody_);
    EXPECT_TRUE(delivered.simCompletion_->simBody_->simResponse_ == "BF3803020101");
    EXPECT_EQ(card.PrepareDownload(Download(93, port.simSession_), port.simPrepare_), Admission::REJECTED);
    port.End();

    const auto next = Download(94, port.simSession_);
    ASSERT_EQ(card.PrepareDownload(next, port.simPrepare_), Admission::ACCEPTED);
    const auto block = port.simUpdate_.simAction_.simRef_;
    EXPECT_EQ(block.simChannelId_, oldBlock.simChannelId_);
    EXPECT_FALSE(card.OnOpen(oldBlock.simCaller_, {SimEuiccOpenCode::OPEN_FAILED}, port.simSession_).simCompletion_);
    EXPECT_EQ(file.ExpireApdu(oldBlock, 20000).simAction_, Action::NONE);
    EXPECT_EQ(file.CompleteApdu(block, {SimEuiccApduEvent::SUBMISSION_FAILED}, port.simSession_).simAction_,
        Action::NONE);
    const auto close = file.CompleteApdu(block, {SimEuiccApduEvent::MISSING_PAYLOAD}, port.simSession_);
    EXPECT_FALSE(card.CompleteClose(oldClose.simRef_, port.simSession_).simCompletion_);
    const auto result = card.CompleteClose(close.simRef_, port.simSession_);
    ASSERT_TRUE(result.simCompletion_ && result.simCompletion_->simBody_);
    EXPECT_TRUE(result.simCompletion_->simOriginal_.simContext_.simStep_ == next.simContext_.simStep_);
    EXPECT_TRUE(result.simCompletion_->simBody_->simResponse_.empty());
    EXPECT_EQ(result.simCompletion_->simBody_->simCode_, 0);
    port.End();
    card.Stop();
    EXPECT_TRUE(card.IsDrained());
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
