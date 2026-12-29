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
/** @file Drives the Card protocol with controlled device replies and real shared-domain admission. */
#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../../shared/euicc_channel_compatibility_scenario.h"
#include "card/esim/channel/euicc_channel.h"
#include "device/resource/resource_barrier.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch EPOCH {3, 41};
constexpr bool MEP_DISABLED = false;

/** @brief Issues distinct local steps for a sparse slot without deriving a physical domain from the slot.
 * @param[in] number Local request number.
 * @param[in] generation Current application generation.
 * @return Original step and session retained by the device driver.
 */
SimEuiccOpenRef MakeRequest(uint64_t number, uint64_t generation = 6)
{
    return {{{number, EPOCH, SimRequestOwner::LocalCard}, 1, 1}, {EPOCH, {{37}, "euicc-app"}, generation}};
}

/** @brief Observes the original file's port. Only the RIL handoff and terminal evidence are controlled.
 * @note The fixture owns the barrier until both files drain. Race probes inspect separate output vectors after join.
 */
class RecordingChannelPort final : public SimEuiccChannelPort {
public:
    /** @brief Borrows the device barrier for the entire file lifetime.
     * @param[in] barrier Device admission shared with every priority on this domain.
     */
    explicit RecordingChannelPort(SimResourceBarrier &barrier) : simBarrier_(barrier) {}

    /** @brief Reserves the actual domain before recording a device send.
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
        simSends_.push_back(command);
        if (simInlineReply_) {
            simInlineReply_(command);
        }
        return true;
    }

    /** @brief Captures both association and outcome so duplicate or cross-file completions fail the test.
     * @see SimEuiccChannelPort::FinishWait
     */
    void FinishWait(const SimEuiccOpenRef &original, SimEuiccOpenResult result) override
    {
        simWaiters_.push_back(original);
        simResults_.push_back(result);
    }

    /** @brief Leaves the original lease held through spare cleanup.
     * @see SimEuiccChannelPort::CloseSpare
     */
    void CloseSpare(const SimEuiccOpenRef &original, int32_t channelId) override
    {
        simSpareOwners_.push_back(original);
        simSpareIds_.push_back(channelId);
    }

    /** @brief Provides real barrier completion separately from a card response or local close.
     * @param[in] file Owner that must accept this same end evidence.
     * @param[in] id Original channel, zero for rejection.
     */
    void End(SimEuiccChannel &file, int32_t id)
    {
        ASSERT_TRUE(simLease_);
        const auto original = simSends_.back().simOriginal_;
        ASSERT_TRUE(simBarrier_.Complete(*simLease_, {original.simStep_, SimEffectKnowledge::Unknown, true, true}));
        ASSERT_TRUE(file.ConfirmEnd({original, id, true, true}));
        simLease_.reset();
    }

    SimResourceBarrier &simBarrier_;
    const SimResourceKey simDomain_ {"shared-euicc"};
    std::optional<SimResourceLease> simLease_;
    std::vector<SimEuiccOpenCommand> simSends_;
    std::vector<SimEuiccOpenRef> simWaiters_;
    std::vector<SimEuiccOpenResult> simResults_;
    std::vector<SimEuiccOpenRef> simSpareOwners_;
    std::vector<int32_t> simSpareIds_;
    std::function<void(const SimEuiccOpenCommand &)> simInlineReply_;
};

/** @brief Runs each file against the same initially verified physical eUICC domain. */
class ChannelOpenTestDriver final {
public:
    /** @brief Establishes startup evidence before either file may submit. */
    ChannelOpenTestDriver()
    {
        EXPECT_TRUE(simBarrier_.RegisterForInitialCheck(simPort_.simDomain_));
        EXPECT_TRUE(simBarrier_.AcceptInitialRecoveryEvidence(simPort_.simDomain_, {EPOCH, true, true}));
    }

    /** @brief Exercises a shared trace step, observing the result and actual device operations.
     * @param[in] step Client operation and controlled open response.
     * @return Same observable columns as the Legacy manager.
     */
    std::string Run(const SimGuard::ChannelOpenCase &step)
    {
        using SimGuard::ChannelOperation;
        const auto original = MakeRequest(++simSequence_);
        const auto sends = simPort_.simSends_.size();
        const auto closes = simPort_.simSpareIds_.size();
        const auto waits = simPort_.simResults_.size();
        const bool exclusive = step.simOperation_ == ChannelOperation::EXCLUSIVE;
        EXPECT_TRUE(exclusive ? simFile_.OpenExclusive(original) : simFile_.OpenForAid(original, step.simAid_));
        if (simPort_.simSends_.size() > sends) {
            const auto &command = simPort_.simSends_.back();
            EXPECT_EQ(command.simOriginal_, original);
            EXPECT_EQ(command.simWaitMilliseconds_, exclusive ? 8000U : 5000U);
            EXPECT_EQ(command.simAid_, exclusive ? u"A0000005591010FFFFFFFF8900000100" : step.simAid_);
            EXPECT_EQ(command.simP2_, -1);
            EXPECT_FALSE(command.simCommandPort_);
            if (step.simOperation_ == ChannelOperation::LATE) {
                EXPECT_FALSE(simFile_.ExpireWait(original, 4999));
                EXPECT_TRUE(simFile_.ExpireWait(original, 5000));
                EXPECT_EQ(simPort_.simResults_.size(), waits + 1);
                EXPECT_FALSE(simFile_.OpenForAid(MakeRequest(90), step.simAid_));
            }
            EXPECT_TRUE(simFile_.CompleteOpen(original, step.simReplyId_, original.simSession_));
            EXPECT_FALSE(simFile_.CompleteOpen(original, step.simReplyId_, original.simSession_));
            if (step.simReplyId_ <= 0 || step.simOperation_ == ChannelOperation::LATE) {
                simPort_.End(simFile_, step.simReplyId_ > 0 ? step.simReplyId_ : 0);
            }
        }
        if (simPort_.simResults_.size() != waits + 1) {
            ADD_FAILURE() << "OPEN_WAIT_NOT_SETTLED_ONCE";
            return "missing or duplicate wait";
        }
        EXPECT_EQ(simPort_.simWaiters_.back(), original);
        const auto result = simPort_.simResults_.back();
        const auto spare = simPort_.simSpareIds_.size() == closes ? 0 : simPort_.simSpareIds_.back();
        return std::to_string(static_cast<int32_t>(result.simCode_)) + " " + std::to_string(simPort_.simSends_.size()) +
            " " + std::to_string(result.simChannelId_) + " " + std::to_string(spare);
    }

    SimResourceBarrier simBarrier_ {EPOCH};
    RecordingChannelPort simPort_ {simBarrier_};
    SimEuiccChannel simFile_ {MakeRequest(1).simSession_, simPort_, MEP_DISABLED};
    uint64_t simSequence_ = 0;
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP51T01.PreservesCharacterizedBehavior
// business: eUICC 独占开通、同 AID 复用及迟到清理
// preconditions: 原卡应用会话、共享物理域、可控开通回包
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccChannel::OpenForAid
// production_source: card/esim/channel/euicc_channel.cpp
// call_chain: SimEuiccChannel::OpenForAid → SimEuiccChannel::Submit → SimEuiccChannel::CompleteOpen
// test_doubles: RecordingChannelPort 记录开通、结清与多余通道关闭
// assertions: 九步原返回值、发送次数、通道号与多余关闭目标逐行一致，非正 ID 也结清且无重复交付
// breakpoints: card/esim/channel/euicc_channel.cpp#SimEuiccChannel::OpenForAid | card/esim/channel/euicc_channel.cpp#SimEuiccChannel::CompleteOpen
// coverage_boundary: Host 通道协议。普通关闭与 APDU 分片、真实 RIL 接线由后续任务验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP51T01, PreservesCharacterizedBehavior)
{
    ChannelOpenTestDriver driver;
    SimGuard::ExerciseChannelOpen(SimGuard::BehaviorSide::Target,
        [&driver](const SimGuard::ChannelOpenCase &step) { return driver.Run(step); });
    EXPECT_EQ(driver.simPort_.simSpareOwners_, std::vector<SimEuiccOpenRef> {MakeRequest(3)});
    EXPECT_EQ(driver.simPort_.simSpareIds_, std::vector<int32_t> {13});
    driver.simFile_.Stop();
    EXPECT_FALSE(driver.simFile_.IsDrained());
    driver.simPort_.End(driver.simFile_, 7);
    EXPECT_TRUE(driver.simFile_.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP51T01.SharedDomainStaysHeldThroughSpareClose
// business: 普通和通知路径共用物理资源，超时和本地关闭不证明可复用
// preconditions: 两个独立通道对象、同一个设备域、通知走 MEP
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccChannel::OpenExclusive
// production_source: card/esim/channel/euicc_channel.cpp
// call_chain: SimEuiccChannel::OpenExclusive → SimEuiccChannel::ExpireWait → SimEuiccChannel::ConfirmEnd
// test_doubles: RecordingChannelPort 分别记录普通和低优先级请求，使用真实 SimResourceBarrier
// assertions: 8 秒前不超时，迟到成功只关闭一次，证据不全时低优先级不得发令，原通道结清后内联回包可唤醒
// breakpoints: card/esim/channel/euicc_channel.cpp#SimEuiccChannel::OpenExclusive
// coverage_boundary: 物理域由 Host 明确提供，产品映射留待 RIL 与 HDI 联验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP51T01, SharedDomainStaysHeldThroughSpareClose)
{
    ChannelOpenTestDriver driver;
    auto &ordinary = driver.simFile_;
    const auto original = MakeRequest(1);
    RecordingChannelPort lowPort(driver.simBarrier_);
    constexpr bool supportsMep = true;
    SimEuiccChannel notifications(original.simSession_, lowPort, supportsMep);
    ASSERT_TRUE(ordinary.OpenExclusive(original));
    EXPECT_FALSE(ordinary.CompleteOpen(original, std::nullopt, original.simSession_));
    EXPECT_FALSE(ordinary.ExpireWait(original, 7999));
    EXPECT_TRUE(driver.simPort_.simResults_.empty());
    ASSERT_TRUE(ordinary.ExpireWait(original, 8000));
    EXPECT_FALSE(notifications.OpenExclusive(MakeRequest(2)));
    EXPECT_TRUE(ordinary.CompleteOpen(original, 17, original.simSession_));
    EXPECT_FALSE(ordinary.CompleteOpen(original, 18, original.simSession_));
    EXPECT_EQ(driver.simPort_.simSpareIds_, std::vector<int32_t> {17});
    EXPECT_EQ(driver.simPort_.simSpareOwners_, std::vector<SimEuiccOpenRef> {original});
    ASSERT_EQ(driver.simPort_.simResults_.size(), 1U);
    EXPECT_EQ(driver.simPort_.simResults_.front().simCode_, SimEuiccOpenCode::OPEN_FAILED);
    EXPECT_FALSE(ordinary.ConfirmEnd({original, 17, false, true}));
    EXPECT_FALSE(ordinary.ConfirmEnd({original, 17, true, false}));
    EXPECT_FALSE(ordinary.ConfirmEnd({original, 18, true, true}));
    EXPECT_FALSE(ordinary.OpenForAid(MakeRequest(3), u"A000"));
    EXPECT_FALSE(notifications.OpenExclusive(MakeRequest(4)));
    EXPECT_TRUE(lowPort.simSends_.empty());
    EXPECT_TRUE(lowPort.simResults_.empty());
    driver.simPort_.End(ordinary, 17);

    // The notification file receives an inline reply before TryOpen returns. It owns a separate completion route.
    lowPort.simInlineReply_ = [&notifications](const SimEuiccOpenCommand &command) {
        EXPECT_EQ(command.simCommandPort_, 0);
        EXPECT_TRUE(notifications.CompleteOpen(command.simOriginal_, 5, command.simOriginal_.simSession_));
    };
    ASSERT_TRUE(notifications.OpenExclusive(MakeRequest(5)));
    ASSERT_EQ(lowPort.simResults_.size(), 1U);
    EXPECT_EQ(lowPort.simResults_.front().simChannelId_, 5);
    EXPECT_EQ(lowPort.simWaiters_.front(), MakeRequest(5));
    EXPECT_TRUE(notifications.OpenForAid(MakeRequest(7), u"A0000005591010FFFFFFFF8900000100"));
    ASSERT_EQ(lowPort.simResults_.size(), 2U);
    EXPECT_EQ(lowPort.simResults_.back().simChannelId_, 5);
    EXPECT_EQ(lowPort.simSends_.size(), 1U);
    EXPECT_FALSE(ordinary.ConfirmEnd({original, 17, true, true}));
    EXPECT_FALSE(ordinary.OpenExclusive(MakeRequest(6)));
    lowPort.End(notifications, 5);
    notifications.Stop();
    ordinary.Stop();
    EXPECT_TRUE(notifications.IsDrained());
    EXPECT_TRUE(ordinary.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP51T01.SessionChangeAndStopPreserveOriginalRoute
// business: 换卡、过期票据和停止后保留原清理责任
// preconditions: 稀疏槽位卡应用换代，旧请求仍有设备回执
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccChannel::CompleteOpen
// production_source: card/esim/channel/euicc_channel.cpp
// call_chain: SimEuiccChannel::CompleteOpen → SimEuiccChannel::Stop → SimEuiccChannel::ConfirmEnd
// test_doubles: RecordingChannelPort 交错原会话和后继会话的回包
// assertions: 错误票不唤醒，换卡成功仅清原通道，停止后迟到拒绝不重复通知，真实结束前不排空
// breakpoints: card/esim/channel/euicc_channel.cpp#SimEuiccChannel::CompleteOpen
// coverage_boundary: 会话代次由驱动提供，产品换卡观察另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP51T01, SessionChangeAndStopPreserveOriginalRoute)
{
    ChannelOpenTestDriver driver;
    auto &file = driver.simFile_;
    auto &port = driver.simPort_;
    const auto original = MakeRequest(1);
    const auto replacement = MakeRequest(1, 7);
    auto wrong = original;
    ++wrong.simStep_.simAttempt_;
    EXPECT_FALSE(file.OpenExclusive(replacement));
    EXPECT_FALSE(file.OpenExclusive(MakeRequest(0)));
    auto foreign = original;
    foreign.simStep_.simRequest_.simOwner_ = SimRequestOwner::Assignment;
    EXPECT_FALSE(file.OpenForAid(foreign, u"A000"));
    foreign.simStep_.simRequest_.simOwner_ = SimRequestOwner::LocalCard;
    ++foreign.simStep_.simRequest_.simEpoch_[0];
    EXPECT_FALSE(file.OpenExclusive(foreign));
    EXPECT_TRUE(port.simSends_.empty());
    ASSERT_TRUE(file.OpenForAid(original, u"A000"));
    EXPECT_FALSE(file.CompleteOpen(wrong, 8, original.simSession_));
    EXPECT_FALSE(file.ExpireWait(wrong, 5000));
    EXPECT_FALSE(file.CompleteOpen(replacement, 9, replacement.simSession_));
    EXPECT_TRUE(port.simResults_.empty());
    ASSERT_TRUE(file.CompleteOpen(original, 11, replacement.simSession_));
    ASSERT_EQ(port.simResults_.size(), 1U);
    EXPECT_EQ(port.simResults_.front().simCode_, SimEuiccOpenCode::OPEN_FAILED);
    EXPECT_EQ(port.simSpareOwners_, std::vector<SimEuiccOpenRef> {original});
    EXPECT_EQ(port.simSpareIds_, std::vector<int32_t> {11});
    file.Stop();
    EXPECT_FALSE(file.ConfirmEnd({replacement, 11, true, true}));
    EXPECT_FALSE(file.IsDrained());
    port.End(file, 11);
    EXPECT_TRUE(file.IsDrained());

    SimEuiccChannel next(replacement.simSession_, port, MEP_DISABLED);
    ASSERT_TRUE(next.OpenExclusive(replacement));
    EXPECT_FALSE(next.CompleteOpen(original, 12, replacement.simSession_));
    EXPECT_FALSE(next.ConfirmEnd({original, 0, true, true}));
    next.Stop();
    next.Stop();
    EXPECT_FALSE(next.OpenExclusive(MakeRequest(2, 7)));
    EXPECT_FALSE(next.IsDrained());
    EXPECT_TRUE(next.CompleteOpen(replacement, -1, std::nullopt));
    EXPECT_EQ(port.simSpareIds_.size(), 1U);
    ASSERT_EQ(port.simResults_.size(), 2U);
    EXPECT_EQ(port.simResults_.back().simCode_, SimEuiccOpenCode::OPEN_FAILED);
    EXPECT_EQ(port.simWaiters_.back(), replacement);
    port.End(next, 0);
    EXPECT_TRUE(next.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP51T01.DeadlineRacesDeviceReply
// business: 开通成功与超时并发时只结清一个等待
// preconditions: 新请求已取得物理租约，两个线程分别递交超时和成功
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccChannel::ExpireWait
// production_source: card/esim/channel/euicc_channel.cpp
// call_chain: SimEuiccChannel::ExpireWait → SimEuiccChannel::CompleteOpen
// test_doubles: RecordingChannelPort 在两线程汇合后读取结果
// assertions: 客户端仅收到一次结果，超时胜出才关闭多余通道，旧回包与计时器不能结清下一票
// breakpoints: card/esim/channel/euicc_channel.cpp#SimEuiccChannel::ExpireWait
// coverage_boundary: 使用 Host 线程和显式截止时间，未测平台定时器
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP51T01, DeadlineRacesDeviceReply)
{
    ChannelOpenTestDriver driver;
    auto &file = driver.simFile_;
    auto &port = driver.simPort_;
    for (uint64_t sequence = 1; sequence <= 32; ++sequence) {
        const auto original = MakeRequest(sequence);
        ASSERT_TRUE(file.OpenExclusive(original));
        EXPECT_FALSE(file.CompleteOpen(MakeRequest(sequence - 1), 8, original.simSession_));
        EXPECT_FALSE(file.ExpireWait(MakeRequest(sequence - 1), 8000));
        const auto closed = port.simSpareIds_.size();
        // Both threads use a copied association and join before reading any callback outputs or destroying the file.
        std::thread reply([&file, original] {
            EXPECT_TRUE(file.CompleteOpen(original, 9, original.simSession_));
        });
        const bool expired = file.ExpireWait(original, 8000);
        reply.join();
        ASSERT_EQ(port.simResults_.size(), sequence);
        EXPECT_EQ(port.simWaiters_.back(), original);
        const auto result = port.simResults_.back();
        EXPECT_EQ(result.simCode_, expired ? SimEuiccOpenCode::OPEN_FAILED : SimEuiccOpenCode::OK);
        EXPECT_EQ(result.simChannelId_, expired ? 0 : 9);
        EXPECT_EQ(port.simSpareIds_.size(), closed + (expired ? 1 : 0));
        port.End(file, 9);
    }
    file.Stop();
    EXPECT_TRUE(file.IsDrained());
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
