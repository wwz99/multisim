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

/** @file Verifies original discovery evidence and role receipts across session changes and shutdown. */

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "../account/compatibility/account_test_driver.h"
#include "../blackbox_learning/two_card_discovery_test_ports.h"
#include "infrastructure/assembly/sim_module.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/**
 * @brief Separates the visible Provider row from the evidence for a specific call.
 *
 * The test thread controls both results. Only explicitly enabled writes use
 * the table's normal success path, so a missing bridge proof stays absent.
 */
class FaultInjectingDiscoveryTable final : public FakeAccountTable {
public:
    /** @brief Give the first persisted card a sparse identity. */
    FaultInjectingDiscoveryTable() : FakeAccountTable(41) {}

    /** @brief Count the original lookup and allow its completion to be delayed.
     * @see SimAccountStore::MatchDiscoveryAccount
     */
    SimAccountIdentityMatch MatchDiscoveryAccount(SimDiscoveryCallRef call, const std::string &iccid) override
    {
        simMatches_.push_back(call);
        return simMatchFinished_ ? MatchAccountByIccid(iccid) : SimAccountIdentityMatch {-1, false, {}};
    }

    /** @brief Only the original lookup can report completion. @see SimAccountStore::DiscoveryMatchReturned */
    bool DiscoveryMatchReturned(SimDiscoveryCallRef call) override
    {
        return simMatchFinished_ && call == simMatches_.back();
    }

    /** @brief Record the plan once and forward the configured result verbatim.
     * @see SimAccountStore::WriteDiscoveredAccount
     */
    SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &plan) override
    {
        simWrites_.push_back(plan);
        return simReturnStoredRow_ ? FakeAccountTable::WriteDiscoveredAccount(plan) : simWriteResult_;
    }

    /** @brief Return the injected proof, including deliberately mismatched calls.
     * @see SimAccountStore::ReadDiscoveryEvidence
     */
    std::optional<SimAccountDiscoveryStoreResult> ReadDiscoveryEvidence(SimDiscoveryCallRef call) override
    {
        simQueries_.push_back(call);
        return simProof_;
    }

    bool simMatchFinished_ {true};
    bool simReturnStoredRow_ {false};
    SimAccountDiscoveryStoreResult simWriteResult_ {-1, {}, false, true, SimEffectKnowledge::Unknown};
    std::optional<SimAccountDiscoveryStoreResult> simProof_;
    std::vector<SimDiscoveryCallRef> simQueries_;
    std::vector<SimDiscoveryCallRef> simMatches_;
    std::vector<SimAccountDiscoveryWritePlan> simWrites_;
};

/** @brief Keep each production adapter and its borrowed backends alive through module drain. */
struct DiscoveryRecoveryTestPorts {
    FaultInjectingDiscoveryTable simTable_;
    SimAccountStoreAdapter simAccount_ {simTable_, simTable_};
    FakeBlackBoxParameterPort simParameters_;
    SimAssignmentStoreAdapter simAssignment_ {simParameters_};
};

/** @brief Assemble an empty two-card graph with a controllable Provider and real Account and Role owners. */
struct DiscoveryRecoveryTestFixture {
    std::shared_ptr<DiscoveryRecoveryTestPorts> simPorts_ = std::make_shared<DiscoveryRecoveryTestPorts>();
    FaultInjectingDiscoveryTable &simStore_ = simPorts_->simTable_;
    std::shared_ptr<RecordingBlackBoxOutputPort> simOutput_ = std::make_shared<RecordingBlackBoxOutputPort>();
    SimCoreModuleHandle simModule_;

    /** @brief Each test owns a fresh runtime epoch and a separate Provider table. */
    DiscoveryRecoveryTestFixture()
    {
        const auto catalog = std::make_shared<SimSlotCatalog>(MakeTwoCardTestSlots(),
            SimLegacyCapacityMeasures {2, 2, 2, 2, 2});
        const auto scheduler = std::make_shared<FakeBlackBoxScheduler>();
        SimCoreModulePorts ports;
        // Aliasing pointers retain the whole port bundle until the graph releases both adapters.
        ports.simAccountStore_ = std::shared_ptr<SimAccountStore>(simPorts_, &simPorts_->simAccount_);
        ports.simAssignmentStore_ = std::shared_ptr<SimAssignmentStore>(simPorts_, &simPorts_->simAssignment_);
        ports.simOutput_ = simOutput_;
        ports.simCompletion_ = std::make_shared<RecordingBlackBoxCompletionPort>();
        ports.simRadio_ = std::make_shared<FakeBlackBoxRadioPlatformPort>();
        ports.simScheduler_ = scheduler;
        ports.simOwnerDispatch_ = scheduler;
        ports.simPrimaryResources_ = {{"primary-shared"}};
        ports.simInitialEvidence_ = MakeTwoCardTestInitialEvidence;
        simModule_ = std::get<SimCoreModuleHandle>(CreateCoreSimModule(std::move(ports), catalog, {}));
    }

    /**
     * @brief Check both owners still report the same pending call before any binding appears.
     * @param[in] plan Original plan borrowed for the check.
     * @param[in] phase Expected Account disposition.
     */
    void ExpectRetained(const SimAccountDiscoveryWritePlan &plan, SimTopologyService::DiscoveryPhase phase) const
    {
        const auto close = simModule_->ReadCloseReceipt();
        EXPECT_FALSE(close.simDrained_);
        EXPECT_TRUE(close.simModuleFrames_.empty());
        ASSERT_EQ(close.simDiscoveries_.size(), 1u);
        const auto &receipt = close.simDiscoveries_.front();
        EXPECT_EQ(receipt.simPhase_, phase);
        EXPECT_EQ(receipt.simCall_, plan.simCall_);
        EXPECT_EQ(receipt.simRoleToken_, plan.simRoleFields_.simReservation_.simToken_);
        EXPECT_FALSE(receipt.simExecuting_);
        EXPECT_FALSE(receipt.simPublished_);
        ASSERT_EQ(close.simAssignment_.simDiscoveryRoles_.size(), 1u);
        EXPECT_EQ(close.simAssignment_.simDiscoveryRoles_.front(), plan.simRoleFields_);
        EXPECT_EQ(simModule_->PendingDiscoveryRoles(), 1u);
        EXPECT_FALSE(simModule_->FindBinding({1}));
        EXPECT_FALSE(simModule_->ReadConfirmedDiscoveryRoles({41}));
        EXPECT_TRUE(simOutput_->simEvents_.empty());
    }

    /** @brief Verify actual drain after Account and Role Assignment have both released the original call. */
    void ExpectDrained() const
    {
        EXPECT_EQ(simModule_->PendingDiscoveryRoles(), 0u);
        EXPECT_EQ(simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
        const auto close = simModule_->ReadCloseReceipt();
        EXPECT_TRUE(close.simSealed_);
        EXPECT_TRUE(close.simDrained_);
        EXPECT_TRUE(close.simDiscoveries_.empty());
        EXPECT_TRUE(close.simAssignment_.simDiscoveryRoles_.empty());
    }
};

/**
 * @brief Supply a complete attributed result independently of any row read.
 * @param[in] plan Original plan borrowed for its call and exact column mask.
 * @return Terminal proof for subscription 41.
 */
SimAccountDiscoveryStoreResult ProveApplied(const SimAccountDiscoveryWritePlan &plan)
{
    return {1, SimSubscriptionId {41}, true, true, SimEffectKnowledge::ConfirmedApplied,
        SimDiscoveryWriteEvidence {plan.simCall_, plan.Columns(), 0}};
}
} // namespace

/** @brief Reject repeated observations and wrong calls until the exact original proves every column. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.PreservesCharacterizedBehavior
// business: 账户发现原票恢复 / 重复观察与错票隔离
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 同一观察只有一次匹配和写入，错票不能绑定，原票成功后仅绑定一次
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, PreservesCharacterizedBehavior)
{
    DiscoveryRecoveryTestFixture fixture;
    auto &module = *fixture.simModule_;
    auto &store = fixture.simStore_;
    ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_EQ(store.simWrites_.size(), 1u);
    const auto plan = store.simWrites_.front();
    EXPECT_FALSE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    EXPECT_EQ(store.simMatches_.size(), 1u);
    fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::WaitingEvidence);

    EXPECT_EQ(store.Seed(kRaw1, {1}), SimSubscriptionId {41});
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    store.simProof_ = ProveApplied(plan);
    ++store.simProof_->simEvidence_->simCall_.simAdmission_;
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    store.simProof_ = ProveApplied(plan);
    ++store.simProof_->simEvidence_->simCall_.simEpoch_[1];
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::WaitingEvidence);

    store.simProof_ = ProveApplied(plan);
    ASSERT_TRUE(module.ReconcileDiscovery(plan.simCall_));
    const SimBindingRef expected {{41}, {1}, 1};
    EXPECT_EQ(module.FindBinding({1}), expected);
    EXPECT_TRUE(module.ReadAccount({41}));
    EXPECT_FALSE(module.ReadDiscoveryReceipt(plan.simCall_));
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_FALSE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    EXPECT_EQ(module.FindBinding({1}), expected);
    EXPECT_EQ(store.simWrites_.size(), 1u);
    EXPECT_EQ(store.simQueries_, std::vector<SimDiscoveryCallRef>(4, plan.simCall_));
    fixture.ExpectDrained();
}

/** @brief Keep the next verified generation retryable until the original ICCID reservation is released. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.SameIccidNewGenerationResumesAfterOldReceipt
// business: 账户发现原票恢复 / 同卡新代重报
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 旧代仅入历史，新代重新匹配 41 后更新一次，旧票与新观察均不重复写
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, SameIccidNewGenerationResumesAfterOldReceipt)
{
    DiscoveryRecoveryTestFixture fixture;
    auto &module = *fixture.simModule_;
    auto &store = fixture.simStore_;
    ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_EQ(store.simWrites_.size(), 1u);
    const auto first = store.simWrites_.front();
    EXPECT_FALSE(module.ObserveVerifiedCard({{1}, "USIM"}, 2, kRaw1));
    EXPECT_EQ(store.simMatches_.size(), 1u);
    EXPECT_EQ(store.simWrites_.size(), 1u);
    fixture.ExpectRetained(first, SimTopologyService::DiscoveryPhase::WaitingEvidence);

    // The retired session may establish the durable identity only in history.
    EXPECT_EQ(store.Seed(kRaw1, {1}), SimSubscriptionId {41});
    store.simProof_ = ProveApplied(first);
    ASSERT_TRUE(module.ReconcileDiscovery(first.simCall_));
    EXPECT_FALSE(module.FindBinding({1}));
    EXPECT_FALSE(module.ReadAccount({41}));
    EXPECT_TRUE(module.ReadAccount({41}, SimAccountReadView::Historical));
    const auto roles = module.ReadConfirmedDiscoveryRoles({41});
    ASSERT_TRUE(roles);
    EXPECT_TRUE(roles->simHistoricalOnly_);
    EXPECT_EQ(roles->simCall_, first.simCall_);
    EXPECT_EQ(module.PendingDiscoveryRoles(), 0u);

    // The same new generation must acquire a fresh update plan after matching the persisted row.
    store.simReturnStoredRow_ = true;
    const auto next = module.ObserveVerifiedCard({{1}, "USIM"}, 2, kRaw1);
    ASSERT_TRUE(next);
    EXPECT_EQ(next->simSessionGeneration_, 2u);
    ASSERT_EQ(store.simWrites_.size(), 2u);
    const auto &second = store.simWrites_.back();
    EXPECT_NE(second.simCall_, first.simCall_);
    EXPECT_EQ(second.simObservation_.simSession_, *next);
    EXPECT_EQ(second.simExistingSubscription_, SimSubscriptionId {41});
    EXPECT_EQ(module.FindBinding({1}), (SimBindingRef {{41}, {1}, 1}));
    EXPECT_FALSE(module.ReconcileDiscovery(first.simCall_));
    EXPECT_FALSE(module.ObserveVerifiedCard({{1}, "USIM"}, 2, kRaw1));
    EXPECT_EQ(store.simMatches_.size(), 2u);
    EXPECT_EQ(store.simWrites_.size(), 2u);
    fixture.ExpectDrained();
}

/** @brief Keep the bridge-shaped result unresolved through reload and shutdown. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.RequireCausalStoreEvidenceForDiscoveryAdapter
// business: 账户发现原票恢复 / 旧桥返回与原票归因
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 桥返回成功且同值回读仍保留原票，两视图均不能建立新账户，Stop 后凭原票恢复
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, RequireCausalStoreEvidenceForDiscoveryAdapter)
{
    DiscoveryRecoveryTestFixture fixture;
    auto &store = fixture.simStore_;
    auto &module = *fixture.simModule_;
    store.simWriteResult_ = {41, SimSubscriptionId {41}, true, true, SimEffectKnowledge::ConfirmedApplied};
    ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_EQ(store.simWrites_.size(), 1u);
    const auto plan = store.simWrites_.front();
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(store.Seed(kRaw1, {1}), SimSubscriptionId {41});
    for (const auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        const auto reload = module.ReloadAccounts(view);
        EXPECT_TRUE(reload.simAdmitted_);
        EXPECT_TRUE(reload.simLegacyReturn_);
        EXPECT_TRUE(reload.simAccounts_.simAcceptedAttempt_);
        EXPECT_FALSE(reload.simAccounts_.simRoleMembershipEligible_);
        EXPECT_FALSE(module.ReadAccount({41}, view));
        EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    }
    EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    EXPECT_FALSE(module.ObserveVerifiedCard({{0}, "USIM"}, 1, kRaw0));
    fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::WaitingEvidence);

    // The bridge's assigned ID cannot supply a missing identity on the original proof.
    store.simProof_ = ProveApplied(plan);
    store.simProof_->simAssignedSubscription_.reset();
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::WaitingEvidence);
    store.simProof_ = ProveApplied(plan);
    EXPECT_TRUE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(module.FindBinding({1}), (SimBindingRef {{41}, {1}, 1}));
    EXPECT_EQ(store.simWrites_.size(), 1u);
    fixture.ExpectDrained();
}

/** @brief Distinguish an unfinished match from an unfinished write during drain. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.ReloadAndStopRetainOriginalProofDuty
// business: 账户发现原票恢复 / 未返回的匹配与全未写证明
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 等待匹配没有角色预留，写未返回不得提前结清，确认全未写不绑定
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, ReloadAndStopRetainOriginalProofDuty)
{
    DiscoveryRecoveryTestFixture matching;
    matching.simStore_.simMatchFinished_ = false;
    auto &reader = *matching.simModule_;
    ASSERT_TRUE(reader.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_EQ(matching.simStore_.simMatches_.size(), 1u);
    const auto original = matching.simStore_.simMatches_.front();
    const auto receipt = reader.ReadDiscoveryReceipt(original);
    ASSERT_TRUE(receipt);
    EXPECT_EQ(receipt->simPhase_, SimTopologyService::DiscoveryPhase::WaitingMatch);
    EXPECT_FALSE(receipt->simRoleToken_);
    EXPECT_EQ(reader.PendingDiscoveryRoles(), 0u);
    EXPECT_EQ(reader.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    EXPECT_FALSE(reader.ReconcileDiscovery(original));
    matching.simStore_.simMatchFinished_ = true;
    EXPECT_TRUE(reader.ReconcileDiscovery(original));
    EXPECT_TRUE(matching.simStore_.simWrites_.empty());
    matching.ExpectDrained();

    DiscoveryRecoveryTestFixture writing;
    auto &module = *writing.simModule_;
    auto &store = writing.simStore_;
    store.simWriteResult_.simCallFinished_ = false;
    ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_EQ(store.simWrites_.size(), 1u);
    const auto plan = store.simWrites_.front();
    store.simProof_ = SimAccountDiscoveryStoreResult {-1, {}, false, false, SimEffectKnowledge::ConfirmedNotApplied,
        SimDiscoveryWriteEvidence {plan.simCall_, 0, plan.Columns()}};
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    writing.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::WaitingEvidence);
    store.simProof_->simCallFinished_ = true;
    EXPECT_TRUE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_FALSE(module.FindBinding({1}));
    EXPECT_FALSE(module.ReadAccount({41}, SimAccountReadView::Historical));
    EXPECT_EQ(store.simWrites_.size(), 1u);
    writing.ExpectDrained();
}

/** @brief Quarantine contradictory evidence until one original, finished result resolves the full plan. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.ConflictNeedsOneCompleteOriginalDisposition
// business: 账户发现原票恢复 / 冲突隔离及调查更正
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 交叠、越计划、异身份不释放预留，缺证和错票不解除隔离，同票更正只发布一次
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, ConflictNeedsOneCompleteOriginalDisposition)
{
    // Each input disputes a different part of the original attribution.
    enum class Fault { OVERLAP, OUTSIDE_PLAN, OTHER_ACCOUNT, INCONSISTENT_EFFECT };
    for (const auto fault : {Fault::OVERLAP, Fault::OUTSIDE_PLAN, Fault::OTHER_ACCOUNT, Fault::INCONSISTENT_EFFECT}) {
        SCOPED_TRACE(static_cast<int>(fault));
        DiscoveryRecoveryTestFixture fixture;
        auto &module = *fixture.simModule_;
        auto &store = fixture.simStore_;
        ASSERT_EQ(store.Seed(kRaw1, {1}), SimSubscriptionId {41});
        ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
        ASSERT_EQ(store.simWrites_.size(), 1u);
        const auto plan = store.simWrites_.front();
        ASSERT_EQ(plan.simExistingSubscription_, SimSubscriptionId {41});
        store.simProof_ = ProveApplied(plan);
        if (fault == Fault::OVERLAP) {
            store.simProof_->simEvidence_->simNotApplied_ = DiscoveryPosition;
        } else if (fault == Fault::OUTSIDE_PLAN) {
            store.simProof_->simEvidence_->simApplied_ |= DiscoveryIccid;
        } else if (fault == Fault::OTHER_ACCOUNT) {
            store.simProof_->simAssignedSubscription_ = SimSubscriptionId {99};
        } else {
            store.simProof_->simEffect_ = SimEffectKnowledge::ConfirmedNotApplied;
        }
        EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
        fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::ConflictingEvidence);
        store.simProof_ = ProveApplied(plan);
        store.simProof_->simEvidence_->simApplied_ = DiscoveryPosition;
        EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        store.simProof_ = ProveApplied(plan);
        store.simProof_->simCallFinished_ = false;
        EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        store.simProof_ = ProveApplied(plan);
        ++store.simProof_->simEvidence_->simCall_.simAdmission_;
        EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::ConflictingEvidence);

        store.simProof_ = ProveApplied(plan);
        EXPECT_TRUE(module.ReconcileDiscovery(plan.simCall_));
        EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        EXPECT_FALSE(module.ReadAccount({99}));
        EXPECT_EQ(module.FindBinding({1}), (SimBindingRef {{41}, {1}, 1}));
        EXPECT_EQ(store.simWrites_.size(), 1u);
        fixture.ExpectDrained();
    }
}

/** @brief Keep both masks and the role token through a complete mixed result and a card replacement. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.ExpiredOriginalNeverBinds
// business: 账户发现原票恢复 / 完整混合、换卡与旧代晚回
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 确认部分写入的列和 token 可追踪，另一账户独立发布，调查更正仅入历史
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, ExpiredOriginalNeverBinds)
{
    DiscoveryRecoveryTestFixture fixture;
    auto &module = *fixture.simModule_;
    auto &store = fixture.simStore_;
    ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_EQ(store.simWrites_.size(), 1u);
    const auto plan = store.simWrites_.front();
    const auto absent = static_cast<uint16_t>(plan.Columns() & ~DiscoveryPosition);
    store.simProof_ = SimAccountDiscoveryStoreResult {-1, SimSubscriptionId {41}, false, true,
        SimEffectKnowledge::Unknown, SimDiscoveryWriteEvidence {plan.simCall_, DiscoveryPosition, absent}};
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::PartialWrite);

    // Complete a separate discovery while the first reservation remains under investigation.
    EXPECT_EQ(store.Seed(kRaw1, {1}), SimSubscriptionId {41});
    store.simReturnStoredRow_ = true;
    ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 2, kRaw0));
    const auto replacement = module.FindBinding({1});
    ASSERT_TRUE(replacement);
    EXPECT_EQ(replacement->simSubscription_, SimSubscriptionId {42});
    EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    const auto close = module.ReadCloseReceipt();
    ASSERT_EQ(close.simDiscoveries_.size(), 1u);
    const auto &receipt = close.simDiscoveries_.front();
    EXPECT_EQ(receipt.simCall_, plan.simCall_);
    EXPECT_EQ(receipt.simApplied_, DiscoveryPosition);
    EXPECT_EQ(receipt.simNotApplied_, absent);
    EXPECT_EQ(receipt.simRoleToken_, plan.simRoleFields_.simReservation_.simToken_);
    EXPECT_EQ(receipt.simPhase_, SimTopologyService::DiscoveryPhase::PartialWrite);
    EXPECT_EQ(module.PendingDiscoveryRoles(), 1u);

    store.simProof_ = ProveApplied(plan);
    EXPECT_TRUE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(module.FindBinding({1}), replacement);
    EXPECT_FALSE(module.ReadAccount({41}));
    EXPECT_TRUE(module.ReadAccount({41}, SimAccountReadView::Historical));
    const auto roles = module.ReadConfirmedDiscoveryRoles({41});
    ASSERT_TRUE(roles);
    EXPECT_TRUE(roles->simHistoricalOnly_);
    EXPECT_EQ(roles->simCall_, plan.simCall_);
    EXPECT_EQ(store.simWrites_.size(), 2u);
    fixture.ExpectDrained();
}


/** @brief Refuse a new assignment that aliases a different card before giving the ID to Role Assignment. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.AssignedNeighborCannotCaptureOriginalReservation
// business: 账户发现原票恢复 / 邻卡 ID 冲突
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 邻卡 ID 不能占用本次角色预留，同票纠正身份后不改邻卡绑定
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, AssignedNeighborCannotCaptureOriginalReservation)
{
    DiscoveryRecoveryTestFixture fixture;
    auto &store = fixture.simStore_;
    auto &module = *fixture.simModule_;
    store.simReturnStoredRow_ = true;
    ASSERT_TRUE(module.ObserveVerifiedCard({{0}, "USIM"}, 1, kRaw0));
    const auto neighbor = module.FindBinding({0});
    ASSERT_TRUE(neighbor);
    ASSERT_EQ(neighbor->simSubscription_, SimSubscriptionId {41});
    store.simReturnStoredRow_ = false;
    ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_EQ(store.simWrites_.size(), 2u);
    const auto plan = store.simWrites_.back();
    store.simProof_ = ProveApplied(plan);
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    const auto receipt = module.ReadDiscoveryReceipt(plan.simCall_);
    ASSERT_TRUE(receipt);
    EXPECT_EQ(receipt->simPhase_, SimTopologyService::DiscoveryPhase::ConflictingEvidence);
    EXPECT_EQ(receipt->simRoleToken_, plan.simRoleFields_.simReservation_.simToken_);
    EXPECT_EQ(module.FindBinding({0}), neighbor);
    EXPECT_FALSE(module.FindBinding({1}));
    EXPECT_EQ(store.Seed(kRaw1, {1}), SimSubscriptionId {42});
    store.simProof_->simAssignedSubscription_ = SimSubscriptionId {42};
    EXPECT_TRUE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(module.FindBinding({1}), (SimBindingRef {{42}, {1}, 1}));
    EXPECT_EQ(module.FindBinding({0}), neighbor);
    EXPECT_EQ(store.simWrites_.size(), 2u);
    fixture.ExpectDrained();
}

/** @brief Protect the prior mask across contradictory reads and verify the no-effect disposition. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.FragmentConflictRequiresExplicitFinalNonApplication
// business: 账户发现原票恢复 / 跨次证据冲突与全未写处置
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 先确认位置列，后续反向证明被隔离，普通零行和异身份不结清，明确全未写后只释放一次
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, FragmentConflictRequiresExplicitFinalNonApplication)
{
    DiscoveryRecoveryTestFixture fixture;
    auto &module = *fixture.simModule_;
    auto &store = fixture.simStore_;
    ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_EQ(store.simWrites_.size(), 1u);
    const auto plan = store.simWrites_.front();
    store.simProof_ = SimAccountDiscoveryStoreResult {0, SimSubscriptionId {41}, false, true,
        SimEffectKnowledge::Unknown, SimDiscoveryWriteEvidence {plan.simCall_, DiscoveryPosition, 0}};
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::WaitingEvidence);
    store.simProof_->simEvidence_ = SimDiscoveryWriteEvidence {plan.simCall_, 0, plan.Columns()};
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::ConflictingEvidence);
    const auto receipt = module.ReadDiscoveryReceipt(plan.simCall_);
    ASSERT_TRUE(receipt);
    EXPECT_EQ(receipt->simApplied_, DiscoveryPosition);
    EXPECT_EQ(receipt->simNotApplied_, 0u);

    store.simProof_->simEffect_ = SimEffectKnowledge::ConfirmedNotApplied;
    store.simProof_->simAssignedSubscription_ = SimSubscriptionId {42};
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::ConflictingEvidence);
    store.simProof_->simAssignedSubscription_ = SimSubscriptionId {41};
    EXPECT_TRUE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_FALSE(module.FindBinding({1}));
    EXPECT_FALSE(module.ReadAccount({41}, SimAccountReadView::Historical));
    EXPECT_FALSE(module.ReadConfirmedDiscoveryRoles({41}));
    EXPECT_EQ(store.simWrites_.size(), 1u);
    fixture.ExpectDrained();
}

} // namespace OHOS::Telephony::MultiSim::Test
