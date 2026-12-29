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

/** @file Exercises preference admission through Assignment with real topology and parameter encoding. */

#include <gtest/gtest.h>
#include <chrono>
#include <future>
#include <string>
#include <vector>
#include "../account/discovery/topology_test_ports.h"
#include "../../shared/behavior_trace.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimStepRef PROFILE_STEP {{1, {5, 9}, SimRequestOwner::LocalCard}, 7, 2};
constexpr SimTrackedParameterOutcome APPLIED {{0, true}, SimEffectKnowledge::ConfirmedApplied};
constexpr SimTrackedParameterOutcome REJECTED {{-1, true}, SimEffectKnowledge::ConfirmedNotApplied};

/** @brief Reads Assignment synchronously from each output method, before the publisher can advance.
 * The fixture installs a borrowed service for the duration of the switch and never queues a callback.
 */
class RecordingProjectionOutput final : public SimAssignmentOutputPort {
public:
    SimAssignmentService *simService_ {nullptr};
    std::vector<std::string> simEvents_;

    /** @brief A parameter-only switch needs no protocol phase. @see SimAssignmentOutputPort::PublishPrimaryPhase */
    void PublishPrimaryPhase(SimPrimaryPhaseNotification, bool) override
    {
        ADD_FAILURE() << "Unexpected protocol phase";
    }

    /** @brief Samples Primary before Data. @see SimAssignmentOutputPort::PublishMainCardChanged */
    void PublishMainCardChanged(SimSlotId slot) override
    {
        const auto view = simService_->ReadLegacyAssignment();
        EXPECT_EQ(view.simLastPrimary_, slot);
        EXPECT_FALSE(view.simLastData_);
        simEvents_.push_back("primary");
    }

    /** @brief Checks both slot and sparse subscription. @see SimAssignmentOutputPort::PublishDefaultDataChanged */
    void PublishDefaultDataChanged(SimSlotId slot, SimSubscriptionId subscription) override
    {
        const auto view = simService_->ReadLegacyAssignment();
        EXPECT_EQ(view.simLastPrimary_, slot);
        EXPECT_EQ(view.simLastData_, slot);
        EXPECT_EQ(view.simDefaultData_, subscription);
        EXPECT_EQ(subscription, SimSubscriptionId {811});
        simEvents_.push_back("data");
    }

    /** @brief The behavior event is independent of subscription delivery. @see SimAssignmentOutputPort */
    void ReportDefaultDataSelection(SimSlotId) override {}
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP32T02.CoreAndProfilePreferenceOrder
// business: 主卡偏好 / 前置偏好与 File 返回提示
// preconditions: Core 写成功，File 返回卡错误，其后两次参数写明确未生效
// level: component_integration
// entry_type: direct_component
// production_entry: SimAssignmentService::AcceptEntryPrimaryPreference
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::AcceptEntryPrimaryPreference ⇢ SimAssignmentService::AcceptLocalProfilePreference
// test_doubles: FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
// assertions: 三个原节点均尝试写入同一键，提示不发布主卡
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::AcceptEntryPrimaryPreference
// coverage_boundary: Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP32T02, CoreAndProfilePreferenceOrder)
{
    PrimaryTopologyTestFixture f;
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    std::string writes;
    // Each parameter action runs inside its synchronous call. Only the first attempt changes the stored value.
    f.simParameters_.simWriteResult_ = [&](const std::string &key) {
        EXPECT_EQ(key, kPreference);
        const bool first = writes.empty();
        writes += f.simParameters_.simWrites_.back().second;
        return first ? APPLIED.simCall_ : REJECTED.simCall_;
    };
    f.simParameters_.simClassify_ = [](const auto &, SimAssignmentParameterResult call) {
        return call.simParameterResult_ == 0 ? APPLIED : REJECTED;
    };
    f.simService_.AcceptEntryPrimaryPreference(/* userSet = */ true);
    trace.Check("Core", "core-first", "Core(true),write=0", "true", writes);
    f.simService_.AcceptLocalProfilePreference(PROFILE_STEP, {0});
    trace.Check("Profile", "profile", "File returned channel failure,write=-1", "truetrue", writes);
    f.simService_.AcceptEntryPrimaryPreference(/* userSet = */ true);
    trace.Check("Core", "core-last", "Core(true),write=-1", "truetruetrue", writes);
    trace.Publish(0, 0x1F29F8AC397EB4A1ULL);
    const auto &tickets = f.simParameters_.simOriginals_;
    ASSERT_EQ(tickets.size(), 3u);
    EXPECT_FALSE(tickets[0] == tickets[1]);
    EXPECT_FALSE(tickets[1] == tickets[2]);
    EXPECT_EQ(tickets[1].simOriginal_.simRequest_.simOwner_, SimRequestOwner::Assignment);
    EXPECT_TRUE(f.simOutput_.simEvents_.empty());
    EXPECT_TRUE(f.simCompletion_.simResults_.empty());
    EXPECT_FALSE(f.simService_.ReadPrimaryCloseEffects().HasBusinessEffects());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP32T02.OnlyCurrentPrimaryStepBorrowsPreference
// business: 主卡偏好 / 三阶段主卡切换中的父资格
// preconditions: 主卡已发 CHECK，调用者持有前置写责任
// level: component_integration
// entry_type: direct_component
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ SimAssignmentService::AcceptLocalProfilePreference
// test_doubles: FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
// assertions: 原步骤只写一次，同号异源、过期步骤及独立提示均保留
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP32T02, OnlyCurrentPrimaryStepBorrowsPreference)
{
    PrimaryTopologyTestFixture f;
    auto command = Command(f.seed(0, {811}, kRaw0));
    command.simPreferenceWrite_ = SimPrimaryPreferenceWrite::CALLER_OWNED;
    const auto owner = f.simService_.StartPrimarySwitch(command);
    const auto pending = f.simService_.ReadCloseReceipt().simPrimary_;
    ASSERT_EQ(pending.size(), 1u);
    const auto original = pending.front().simCurrent_;
    EXPECT_EQ(original.simRequest_, owner);
    const auto before = f.simParameters_.simWrites_.size();
    std::vector<SimStepRef> foreign(4, original);
    foreign[0].simRequest_.simOwner_ = SimRequestOwner::LocalCard;
    foreign[1].simRequest_.simEpoch_ = {5, 10};
    ++foreign[2].simStep_;
    ++foreign[3].simAttempt_;
    for (const auto &source : foreign) {
        f.simService_.AcceptLocalProfilePreference(source, {37});
    }
    EXPECT_EQ(f.simParameters_.simWrites_.size(), before);
    f.simService_.AcceptLocalProfilePreference(original, {0});
    f.simService_.AcceptLocalProfilePreference(original, {0});
    ASSERT_EQ(f.simParameters_.simWrites_.size(), before + 1);
    EXPECT_EQ(f.simParameters_.simOriginals_.back().simOriginal_, original);
    EXPECT_EQ(f.simParameters_.simWrites_.back().first, kPreference);
    // Releasing the borrowed write cannot release the parent's key or truncate its other members.
    f.simService_.AcceptEntryPrimaryPreference(/* userSet = */ false);
    f.simService_.SetDefaultRole({SimDefaultRole::Data, command.simExpectedBinding_->simSubscription_, {0}},
        command.simExpectedBinding_, command.simCompletion_);
    EXPECT_EQ(f.simParameters_.simWrites_.size(), before + 1);
    const auto receipt = f.simService_.ReadCloseReceipt();
    ASSERT_EQ(receipt.simPendingPreferences_.size(), foreign.size() + 1);
    for (size_t i = 0; i < foreign.size(); ++i) {
        EXPECT_EQ(receipt.simPendingPreferences_[i].simSource_, foreign[i]);
        EXPECT_EQ(receipt.simPendingPreferences_[i].simSlot_, SimSlotId {37});
        EXPECT_TRUE(receipt.simPendingPreferences_[i].simUserSet_);
    }
    EXPECT_FALSE(receipt.simPendingPreferences_.back().simUserSet_);
    EXPECT_TRUE(f.simService_.ReadPrimaryCloseEffects().simStore_);
    EXPECT_TRUE(f.simOutput_.simEvents_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP32T02.BorrowedTicketOutlivesPrimary
// business: 主卡偏好 / 父请求结束后的原写责任
// preconditions: 主卡已是目标，参数写入时收到父步骤提示，偏好效果未知
// level: component_integration
// entry_type: direct_component
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ SimAssignmentService::AcceptLocalProfilePreference ⇢ SimAssignmentService::ReconcileTrackedParameter
// test_doubles: FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
// assertions: 主卡与 Data 通知内可读投影，父先结束仍不能旁路偏好
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP32T02, BorrowedTicketOutlivesPrimary)
{
    PrimaryTopologyTestFixture f;
    auto command = Command(f.seed(1, {811}, kRaw1));
    command.simPreferenceWrite_ = SimPrimaryPreferenceWrite::CALLER_OWNED;
    RecordingProjectionOutput output;
    SimAssignmentService service(f.simCatalog_, f.simStore_, f.simRadio_, output, f.simTopology_, f.simCompletion_,
        {5, 9}, SimAssignmentService::SimPrimarySwitchScope::DirectPrimaryUpdateOnly);
    output.simService_ = &service;
    // Reenter at the parent's registered slot step. The nested preference alone needs later evidence.
    f.simParameters_.simClassify_ = [&](const auto &operation, SimAssignmentParameterResult call) {
        if (operation.simKey_ == SimTrackedParameterKey::PrimarySlot) {
            service.AcceptLocalProfilePreference(operation.simOriginal_, {1});
        }
        return operation.simKey_ == SimTrackedParameterKey::Preference ?
            SimTrackedParameterOutcome {call, SimEffectKnowledge::Unknown} : APPLIED;
    };
    const auto request = service.StartPrimarySwitch(command);
    ASSERT_EQ(f.simParameters_.simOriginals_.size(), 4u);
    const auto ticket = f.simParameters_.simOriginals_[1];
    EXPECT_EQ(ticket.simOriginal_.simRequest_, request);
    EXPECT_EQ(ticket.simOriginal_, f.simParameters_.simOriginals_.front().simOriginal_);
    EXPECT_EQ(ticket.simKey_, SimTrackedParameterKey::Preference);
    EXPECT_EQ(output.simEvents_, (std::vector<std::string> {"primary", "data"}));
    EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {0}));
    EXPECT_FALSE(service.ReadPrimaryProjectionReceipt());
    service.AcceptEntryPrimaryPreference(/* userSet = */ false);
    ASSERT_EQ(service.ReadCloseReceipt().simPendingPreferences_.size(), 1u);
    f.simParameters_.simEvidence_ = SimTrackedParameterEvidence {ticket, APPLIED};
    EXPECT_TRUE(service.ReconcileTrackedParameter(ticket));
    EXPECT_FALSE(service.ReconcileTrackedParameter(ticket));
    EXPECT_FALSE(service.ReadCloseReceipt().simPreferenceWrite_);
    EXPECT_EQ(f.simParameters_.simWrites_.size(), 4u);
    EXPECT_EQ(output.simEvents_.size(), 2u);
    EXPECT_EQ(service.ReadCloseReceipt().simPendingPreferences_.size(), 1u);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP32T02.UnsettledPreferenceAllowsOtherRoles
// business: 主卡偏好 / 偏好未结期间的独立角色
// preconditions: 稀疏订阅已绑定，偏好效果未知，Provider 独立事务
// level: component_integration
// entry_type: direct_component
// production_entry: SimAssignmentService::AcceptLocalProfilePreference
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::AcceptLocalProfilePreference ⇢ SimAssignmentService::SetDefaultRole
// test_doubles: FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
// assertions: Voice、SMS 和 Data 仍可写且偏好票据不变
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::AcceptLocalProfilePreference
// coverage_boundary: Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP32T02, UnsettledPreferenceAllowsOtherRoles)
{
    PrimaryTopologyTestFixture f;
    const auto binding = f.seed(1, {811}, kRaw1);
    FakeAssignmentRoleProviderPort provider;
    SimAssignmentStoreAdapter store(f.simParameters_, &provider);
    SimAssignmentService service(f.simCatalog_, store, f.simRadio_, f.simOutput_, f.simTopology_, f.simCompletion_,
        {5, 9}, SimAssignmentService::SimPrimarySwitchScope::TrackedHost);
    f.simParameters_.simWriteResult_ = [](const std::string &key) {
        return key == kPreference ? SimAssignmentParameterResult {-1, true} : APPLIED.simCall_;
    };
    service.AcceptLocalProfilePreference(PROFILE_STEP, {37});
    const auto first = service.ReadCloseReceipt().simPreferenceWrite_;
    ASSERT_TRUE(first);
    EXPECT_EQ(first->simHint_.simSource_, PROFILE_STEP);
    EXPECT_EQ(first->simHint_.simSlot_, SimSlotId {37});
    const auto completion = Command(binding).simCompletion_;
    for (auto role : {SimDefaultRole::Voice, SimDefaultRole::Sms, SimDefaultRole::Data}) {
        service.SetDefaultRole({role, binding.simSubscription_, binding.simSlot_}, binding, completion);
    }
    EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {0, 0, 0}));
    const auto view = service.ReadLegacyAssignment();
    EXPECT_EQ(view.simDefaultData_, binding.simSubscription_);
    EXPECT_EQ(view.simDefaultVoice_, binding.simSubscription_);
    EXPECT_EQ(view.simDefaultSms_, binding.simSubscription_);
    EXPECT_FALSE(view.simLastPrimary_);
    const auto after = service.ReadCloseReceipt().simPreferenceWrite_;
    ASSERT_TRUE(after);
    EXPECT_EQ(after->simEvidence_.simOperation_, first->simEvidence_.simOperation_);
    EXPECT_EQ(f.simParameters_.simWrites_.size(), 2u);
    EXPECT_EQ(provider.simWrites_.size(), 2u);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP32T02.LateReceiptCannotSettleSuccessor
// business: 主卡偏好 / 迟到回执与关闭
// preconditions: 先后两个偏好写入均缺原效果证明
// level: component_integration
// entry_type: direct_component
// production_entry: SimAssignmentService::AcceptEntryPrimaryPreference
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::AcceptEntryPrimaryPreference ⇢ SimAssignmentService::ReconcileTrackedParameter
// test_doubles: FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
// assertions: 异票、旧回执和重复回执均不结清后继，Stop 仍可对账
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::AcceptEntryPrimaryPreference
// coverage_boundary: Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP32T02, LateReceiptCannotSettleSuccessor)
{
    PrimaryTopologyTestFixture f;
    f.simParameters_.simWriteResult_ = [](const std::string &) {
        return SimAssignmentParameterResult {0, false};
    };
    auto &service = f.simService_;
    service.AcceptEntryPrimaryPreference(/* userSet = */ false);
    ASSERT_EQ(f.simParameters_.simOriginals_.size(), 1u);
    const auto first = f.simParameters_.simOriginals_.front();
    auto wrong = first;
    ++wrong.simOriginal_.simAttempt_;
    f.simParameters_.simEvidence_ = SimTrackedParameterEvidence {wrong, APPLIED};
    EXPECT_FALSE(service.ReconcileTrackedParameter(first));
    f.simParameters_.simEvidence_ = SimTrackedParameterEvidence {first, REJECTED};
    ASSERT_TRUE(service.ReconcileTrackedParameter(first));
    EXPECT_FALSE(service.ReadPrimaryCloseEffects().HasBusinessEffects());
    service.AcceptLocalProfilePreference(PROFILE_STEP, {37});
    ASSERT_EQ(f.simParameters_.simOriginals_.size(), 2u);
    const auto next = f.simParameters_.simOriginals_.back();
    EXPECT_FALSE(first == next);
    EXPECT_FALSE(service.ReconcileTrackedParameter(first));
    EXPECT_FALSE(service.ReconcileTrackedParameter(next));
    service.RequestStopAccepting();
    service.AcceptLocalProfilePreference(PROFILE_STEP, {53});
    const auto close = service.ReadCloseReceipt();
    ASSERT_TRUE(close.simPreferenceWrite_);
    EXPECT_EQ(close.simPreferenceWrite_->simEvidence_.simOperation_, next);
    ASSERT_EQ(close.simPendingPreferences_.size(), 1u);
    EXPECT_EQ(close.simPendingPreferences_.front().simSlot_, SimSlotId {53});
    f.simParameters_.simEvidence_ = SimTrackedParameterEvidence {next, APPLIED};
    EXPECT_TRUE(service.ReconcileTrackedParameter(next));
    EXPECT_FALSE(service.ReconcileTrackedParameter(next));
    EXPECT_FALSE(service.ReadCloseReceipt().simPreferenceWrite_);
    EXPECT_TRUE(service.ReadPrimaryCloseEffects().HasBusinessEffects());
    EXPECT_TRUE(f.simOutput_.simEvents_.empty());
    EXPECT_EQ(f.simParameters_.simWrites_.size(), 2u);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP32T02.ConflictReturnsDuringStoreCall
// business: 主卡偏好 / 参数回调与独立提示交错
// preconditions: 原参数调用已登记但仍阻塞在受控端口
// level: component_integration
// entry_type: direct_component
// production_entry: SimAssignmentService::AcceptEntryPrimaryPreference
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::AcceptEntryPrimaryPreference ⇢ SimAssignmentService::AcceptLocalProfilePreference
// test_doubles: FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
// assertions: 并发提示无需等待 Store，保留原步骤和值，原调用返回不触发补写
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::AcceptEntryPrimaryPreference
// coverage_boundary: Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP32T02, ConflictReturnsDuringStoreCall)
{
    PrimaryTopologyTestFixture f;
    std::promise<void> entered;
    std::promise<void> release;
    auto permit = release.get_future();
    // Both workers borrow the fixture until joined. Always release Store before waiting for their destruction.
    f.simParameters_.simWriteResult_ = [&](const std::string &) {
        entered.set_value();
        permit.wait();
        return APPLIED.simCall_;
    };
    auto writer = std::async(std::launch::async, [&] {
        f.simService_.AcceptEntryPrimaryPreference(/* userSet = */ false);
    });
    const auto budget = std::chrono::seconds(5);
    if (entered.get_future().wait_for(budget) != std::future_status::ready) {
        release.set_value();
        writer.get();
        FAIL() << "Preference Store was never entered";
    }
    auto hint = std::async(std::launch::async, [&] {
        f.simService_.AcceptLocalProfilePreference(PROFILE_STEP, {37});
        const auto close = f.simService_.ReadCloseReceipt();
        ASSERT_TRUE(close.simPreferenceWrite_);
        EXPECT_TRUE(close.simPreferenceWrite_->simInFlight_);
        EXPECT_FALSE(f.simService_.ReconcileTrackedParameter(close.simPreferenceWrite_->simEvidence_.simOperation_));
        EXPECT_TRUE(f.simService_.ReadPrimaryCloseEffects().simStore_);
    });
    EXPECT_EQ(hint.wait_for(budget), std::future_status::ready);
    release.set_value();
    writer.get();
    hint.get();
    const auto close = f.simService_.ReadCloseReceipt();
    EXPECT_FALSE(close.simPreferenceWrite_);
    ASSERT_EQ(close.simPendingPreferences_.size(), 1u);
    EXPECT_EQ(close.simPendingPreferences_.front().simSource_, PROFILE_STEP);
    EXPECT_EQ(close.simPendingPreferences_.front().simSlot_, SimSlotId {37});
    EXPECT_TRUE(close.simPendingPreferences_.front().simUserSet_);
    EXPECT_EQ(f.simParameters_.simWrites_.size(), 1u);
    EXPECT_EQ(f.simParameters_.simWrites_.front().second, "false");
    EXPECT_EQ(f.simParameters_.simEvidenceReads_, 0u);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP32T02.CallerOwnedPrimaryKeepsEntryWrite
// business: 主卡偏好 / 同步主卡的独立前写
// preconditions: 调用方已写偏好，同步主卡槽位写入尚未返回
// level: component_integration
// entry_type: direct_component
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ SimAssignmentService::AcceptLocalProfilePreference
// test_doubles: FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
// assertions: 冲突提示先返回且未落盘，主卡只写自己的参数并完成一次
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP32T02, CallerOwnedPrimaryKeepsEntryWrite)
{
    PrimaryTopologyTestFixture f;
    auto command = Command(f.seed(1, {811}, kRaw1));
    command.simPreferenceWrite_ = SimPrimaryPreferenceWrite::CALLER_OWNED;
    f.simService_.AcceptEntryPrimaryPreference(/* userSet = */ true);
    std::promise<void> entered;
    std::promise<void> release;
    auto permit = release.get_future();
    // Hold the actual slot write, with both future lifetimes bounded by the local fixture.
    f.simParameters_.simWriteResult_ = [&](const std::string &key) {
        if (key == kPrimary) {
            entered.set_value();
            permit.wait();
        }
        return APPLIED.simCall_;
    };
    auto primary = std::async(std::launch::async, [&] { f.simService_.StartPrimarySwitch(command); });
    const auto budget = std::chrono::seconds(5);
    if (entered.get_future().wait_for(budget) != std::future_status::ready) {
        release.set_value();
        primary.get();
        FAIL() << "Primary slot write was never entered";
    }
    auto hint = std::async(std::launch::async, [&] {
        f.simService_.AcceptLocalProfilePreference(PROFILE_STEP, {37});
    });
    EXPECT_EQ(hint.wait_for(budget), std::future_status::ready);
    release.set_value();
    primary.get();
    hint.get();
    EXPECT_EQ(f.simParameters_.simWrites_, (std::vector<std::pair<std::string, std::string>> {
        {kPreference, "true"}, {kPrimary, "1"}, {kIccid, kEncoded1}, {kData, "1"}}));
    const auto close = f.simService_.ReadCloseReceipt();
    ASSERT_EQ(close.simPendingPreferences_.size(), 1u);
    EXPECT_EQ(close.simPendingPreferences_.front().simSource_, PROFILE_STEP);
    EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {0}));
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
