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

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "../account/compatibility/account_test_driver.h"
#include "../account/discovery/topology_test_ports.h"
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
        // Freeze this call's result before a nested read selects a different ticket.
        const auto proof = simProof_;
        if (auto nested = std::exchange(simBeforeProofReturn_, {})) {
            nested();
        }
        return proof;
    }

    bool simMatchFinished_ {true};
    bool simReturnStoredRow_ {false};
    SimAccountDiscoveryStoreResult simWriteResult_ {-1, {}, false, true, SimEffectKnowledge::Unknown};
    std::optional<SimAccountDiscoveryStoreResult> simProof_;
    std::function<void()> simBeforeProofReturn_;
    std::vector<SimDiscoveryCallRef> simQueries_;
    std::vector<SimDiscoveryCallRef> simMatches_;
    std::vector<SimAccountDiscoveryWritePlan> simWrites_;
};

/**
 * @brief Reenter Account once while its commit lock is released for role acceptance.
 *
 * The test owns both services. Every port call still reaches the real assignment owner.
 */
class FaultInjectingReentrantRolePort final : public SimAccountRolePlanningPort {
public:
    /** @brief Borrow the assignment owner for the synchronous discovery calls. */
    explicit FaultInjectingReentrantRolePort(SimAssignmentService &owner) : simOwner_(owner) {}

    /** @brief Reserve through the owner. @see SimAccountRolePlanningPort::PrepareAccountRoleFragment */
    std::optional<SimAccountRoleFragment> PrepareAccountRoleFragment(const SimAccountRolePlanningInput &input) override
    {
        return simOwner_.PrepareAccountRoleFragment(input);
    }

    /** @brief Check the live token. @see SimAccountRolePlanningPort::StillOwnsInitialRoleReservation */
    bool StillOwnsInitialRoleReservation(const SimAccountRoleFragment &plan) const override
    {
        return simOwner_.StillOwnsInitialRoleReservation(plan);
    }

    /** @brief Count attempts before acceptance. @see SimAccountRolePlanningPort::AcceptDiscoveredRoleProjection */
    bool AcceptDiscoveredRoleProjection(const SimAccountRoleFragment &plan, SimSubscriptionId assigned) override
    {
        simAttempts_.push_back(assigned);
        if (auto nested = std::exchange(simBeforeAccept_, {})) {
            nested();
        }
        return simOwner_.AcceptDiscoveredRoleProjection(plan, assigned);
    }

    /** @brief Settle the original token. @see SimAccountRolePlanningPort::FinalizeInitialRoleReservation */
    bool FinalizeInitialRoleReservation(const SimAccountRoleFragment &plan,
        const SimInitialRoleFinalizationEvidence &evidence) override
    {
        return simOwner_.FinalizeInitialRoleReservation(plan, evidence);
    }

    /** @brief Forward the receipt. @see SimAccountRolePlanningPort::ConfirmInitialRoleReceipt */
    void ConfirmInitialRoleReceipt(const SimAccountRoleFragment &plan,
        const SimInitialRoleFinalizationEvidence &evidence) override
    {
        simOwner_.ConfirmInitialRoleReceipt(plan, evidence);
    }

    /** @brief Read the owner's revision. @see SimAccountRolePlanningPort::ReadRoleProjectionRevision */
    uint64_t ReadRoleProjectionRevision(bool historical) const override
    {
        return simOwner_.ReadRoleProjectionRevision(historical);
    }

    /** @brief Forward reloads unchanged. @see SimAccountRolePlanningPort::AcceptReloadedRoleProjectionSet */
    void AcceptReloadedRoleProjectionSet(const SimRoleReloadDelivery &delivery) override
    {
        simOwner_.AcceptReloadedRoleProjectionSet(delivery);
    }

    std::function<void()> simBeforeAccept_;
    std::vector<SimSubscriptionId> simAttempts_;

private:
    SimAssignmentService &simOwner_;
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

/**
 * @brief Report only the position as applied and the rest of the original plan as unwritten.
 * @param[in] plan Original call and planned columns.
 * @return Complete mixed evidence for subscription 41.
 */
SimAccountDiscoveryStoreResult ProveMixedWrite(const SimAccountDiscoveryWritePlan &plan)
{
    const auto absent = static_cast<uint16_t>(plan.Columns() & ~DiscoveryPosition);
    return {-1, SimSubscriptionId {41}, false, true, SimEffectKnowledge::Unknown,
        SimDiscoveryWriteEvidence {plan.simCall_, DiscoveryPosition, absent}};
}

/**
 * @brief A contradiction must survive Stop and allow only a complete original correction.
 * @param[in,out] fixture Module and provider carrying the disputed result.
 * @param[in] plan Original write plan with the reserved role token.
 */
void CheckConflictRecovery(DiscoveryRecoveryTestFixture &fixture, const SimAccountDiscoveryWritePlan &plan)
{
    auto &module = *fixture.simModule_;
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::ConflictingEvidence);
    EXPECT_FALSE(module.ReadAccount({41}));
    EXPECT_FALSE(module.ReadAccount({41}, SimAccountReadView::Historical));

    fixture.simStore_.simProof_ = ProveApplied(plan);
    ASSERT_TRUE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(module.FindBinding({1}), (SimBindingRef {{41}, {1}, 1}));
    EXPECT_EQ(fixture.simStore_.simWrites_.size(), 1u);
    fixture.ExpectDrained();
}

/**
 * @brief Require a self-contained new ID after an alias, preserving the neighbor's role and binding.
 * @param[in,out] fixture Sealed module with the disputed insertion still pending.
 * @param[in] plan Original plan whose correction must be read.
 * @param[in] neighbor Binding holding the disputed candidate ID.
 */
void CheckNeighborCorrection(DiscoveryRecoveryTestFixture &fixture, const SimAccountDiscoveryWritePlan &plan,
    const SimBindingRef &neighbor)
{
    auto &store = fixture.simStore_;
    auto &module = *fixture.simModule_;
    ASSERT_EQ(store.simWrites_.size(), 2u);
    const auto neighborCall = store.simWrites_.back().simCall_;
    ASSERT_EQ(store.Seed(kRaw1, {1}), SimSubscriptionId {42});
    store.simProof_ = ProveApplied(plan);
    store.simProof_->simAssignedSubscription_ = SimSubscriptionId {42};
    store.simProof_->simEvidence_->simApplied_ = static_cast<uint16_t>(plan.Columns() & ~DiscoveryPosition);
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    EXPECT_FALSE(module.FindBinding({1}));

    store.simProof_->simEvidence_->simApplied_ = plan.Columns();
    store.simProof_->simWriteConfirmed_ = false;
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(module.PendingDiscoveryRoles(), 1u);
    EXPECT_FALSE(module.FindBinding({1}));
    store.simProof_->simWriteConfirmed_ = true;
    ASSERT_TRUE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(module.FindBinding({0}), neighbor);
    EXPECT_EQ(module.FindBinding({1}), (SimBindingRef {{42}, {1}, 1}));
    const auto originalRole = module.ReadConfirmedDiscoveryRoles({42});
    const auto neighborRole = module.ReadConfirmedDiscoveryRoles({41});
    ASSERT_TRUE(originalRole);
    ASSERT_TRUE(neighborRole);
    EXPECT_EQ(originalRole->simCall_, plan.simCall_);
    EXPECT_EQ(neighborRole->simCall_, neighborCall);
    EXPECT_EQ(store.simWrites_.size(), 2u);
    fixture.ExpectDrained();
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
            store.simProof_->simEffect_ = SimEffectKnowledge::Unknown;
            store.simProof_->simWriteConfirmed_ = false;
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
    store.simProof_ = ProveMixedWrite(plan);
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

/** @brief Reject applied columns for an unsent or rejected call without relying on the confirmation bit. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.UnsentAndRejectedWritesCannotProveApplied
// business: 账户发现原票恢复 / 未发和拒绝与全写冲突
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 未发或拒绝时全写证明不发布，不释放预留，独立更正后只绑定一次
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, UnsentAndRejectedWritesCannotProveApplied)
{
    for (const auto effect : {SimEffectKnowledge::NotSent, SimEffectKnowledge::Rejected}) {
        SCOPED_TRACE(static_cast<int>(effect));
        DiscoveryRecoveryTestFixture fixture;
        auto &store = fixture.simStore_;
        ASSERT_TRUE(fixture.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
        ASSERT_EQ(store.simWrites_.size(), 1u);
        const auto plan = store.simWrites_.front();
        store.simProof_ = SimAccountDiscoveryStoreResult {-1, SimSubscriptionId {41}, false, true, effect,
            SimDiscoveryWriteEvidence {plan.simCall_, plan.Columns(), 0}};
        CheckConflictRecovery(fixture, plan);
    }
}

/** @brief Keep the original when a later denial supplies the missing ID but no columns. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.EmptyDenialCannotCompleteEarlierAppliedColumns
// business: 账户发现原票恢复 / 空掩码否认累计全写
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 已写列待身份时，携带身份的空掩码否认不能促成绑定
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, EmptyDenialCannotCompleteEarlierAppliedColumns)
{
    DiscoveryRecoveryTestFixture fixture;
    auto &store = fixture.simStore_;
    ASSERT_TRUE(fixture.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_EQ(store.simWrites_.size(), 1u);
    const auto plan = store.simWrites_.front();
    store.simProof_ = SimAccountDiscoveryStoreResult {-1, {}, false, true, SimEffectKnowledge::Unknown,
        SimDiscoveryWriteEvidence {plan.simCall_, plan.Columns(), 0}};
    ASSERT_FALSE(fixture.simModule_->ReconcileDiscovery(plan.simCall_));
    const auto receipt = fixture.simModule_->ReadDiscoveryReceipt(plan.simCall_);
    ASSERT_TRUE(receipt);
    ASSERT_EQ(receipt->simApplied_, plan.Columns());

    store.simProof_ = SimAccountDiscoveryStoreResult {-1, SimSubscriptionId {41}, false, true,
        SimEffectKnowledge::ConfirmedNotApplied, SimDiscoveryWriteEvidence {plan.simCall_, 0, 0}};
    CheckConflictRecovery(fixture, plan);
}

/** @brief A confirmed write cannot release a reservation as entirely unapplied. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.ConfirmationCannotSettleUnwrittenColumns
// business: 账户发现原票恢复 / 写入确认与未写列冲突
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 同次和跨次全未写遇到写入确认时均保留原票，未伪造全未写处置
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, ConfirmationCannotSettleUnwrittenColumns)
{
    enum class Report { TOGETHER, EARLIER_COLUMNS, EXPLICIT_DENIAL };
    for (const auto report : {Report::TOGETHER, Report::EARLIER_COLUMNS, Report::EXPLICIT_DENIAL}) {
        SCOPED_TRACE(static_cast<int>(report));
        const bool earlierColumns = report == Report::EARLIER_COLUMNS;
        DiscoveryRecoveryTestFixture fixture;
        auto &store = fixture.simStore_;
        ASSERT_TRUE(fixture.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
        ASSERT_EQ(store.simWrites_.size(), 1u);
        const auto plan = store.simWrites_.front();
        if (earlierColumns) {
            store.simProof_ = SimAccountDiscoveryStoreResult {-1, {}, false, false, SimEffectKnowledge::Unknown,
                SimDiscoveryWriteEvidence {plan.simCall_, 0, plan.Columns()}};
            ASSERT_FALSE(fixture.simModule_->ReconcileDiscovery(plan.simCall_));
        }
        const uint16_t unwritten = earlierColumns ? 0 : plan.Columns();
        const auto effect = report == Report::EXPLICIT_DENIAL ? SimEffectKnowledge::ConfirmedNotApplied :
            SimEffectKnowledge::Unknown;
        store.simProof_ = SimAccountDiscoveryStoreResult {1, {}, true, true, effect,
            SimDiscoveryWriteEvidence {plan.simCall_, 0, unwritten}};
        CheckConflictRecovery(fixture, plan);
    }
}

/** @brief Retain explicit effect information even when its fragment did not include any columns. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.EarlierEffectConstrainsLaterColumns
// business: 账户发现原票恢复 / 先收效果后收相反列证据
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 先收到明确效果或写入确认，后续相反计划列必须隔离，Stop 后可纠正
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, EarlierEffectConstrainsLaterColumns)
{
    for (const auto effect : {SimEffectKnowledge::NotSent, SimEffectKnowledge::Rejected,
        SimEffectKnowledge::ConfirmedNotApplied, SimEffectKnowledge::ConfirmedApplied, SimEffectKnowledge::Unknown}) {
        SCOPED_TRACE(static_cast<int>(effect));
        DiscoveryRecoveryTestFixture fixture;
        auto &store = fixture.simStore_;
        ASSERT_TRUE(fixture.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
        ASSERT_EQ(store.simWrites_.size(), 1u);
        const auto plan = store.simWrites_.front();
        const bool confirmed = effect == SimEffectKnowledge::Unknown;
        store.simProof_ = SimAccountDiscoveryStoreResult {-1, {}, confirmed, true, effect,
            SimDiscoveryWriteEvidence {plan.simCall_, 0, 0}};
        ASSERT_FALSE(fixture.simModule_->ReconcileDiscovery(plan.simCall_));
        fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::WaitingEvidence);

        const bool wasApplied = confirmed || effect == SimEffectKnowledge::ConfirmedApplied;
        const uint16_t applied = wasApplied ? 0 : plan.Columns();
        const uint16_t unwritten = wasApplied ? plan.Columns() : 0;
        store.simProof_ = SimAccountDiscoveryStoreResult {-1, SimSubscriptionId {41}, false, true,
            SimEffectKnowledge::Unknown, SimDiscoveryWriteEvidence {plan.simCall_, applied, unwritten}};
        CheckConflictRecovery(fixture, plan);
    }
}

/** @brief Recheck an ID before role acceptance, regardless of when the neighbor occupied it. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.NeighborClaimInvalidatesTentativeIdentity
// business: 账户发现原票恢复 / 邻卡占用与原票片段先后到达
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 暂存 41 后邻卡占用或先占用再来片段，缺身份补证均不能交给角色，42 完整更正后方可排空
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, NeighborClaimInvalidatesTentativeIdentity)
{
    for (const bool fragmentFirst : {true, false}) {
        SCOPED_TRACE(fragmentFirst);
        DiscoveryRecoveryTestFixture fixture;
        auto &store = fixture.simStore_;
        auto &module = *fixture.simModule_;
        ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
        ASSERT_EQ(store.simWrites_.size(), 1u);
        const auto plan = store.simWrites_.front();
        store.simProof_ = SimAccountDiscoveryStoreResult {-1, SimSubscriptionId {41}, false, true,
            SimEffectKnowledge::Unknown, SimDiscoveryWriteEvidence {plan.simCall_, DiscoveryPosition, 0}};
        if (fragmentFirst) {
            ASSERT_FALSE(module.ReconcileDiscovery(plan.simCall_));
            fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::WaitingEvidence);
        }
        store.simReturnStoredRow_ = true;
        ASSERT_TRUE(module.ObserveVerifiedCard({{0}, "USIM"}, 1, kRaw0));
        const auto neighbor = module.FindBinding({0});
        ASSERT_TRUE(neighbor);
        ASSERT_EQ(neighbor->simSubscription_, SimSubscriptionId {41});
        if (!fragmentFirst) {
            ASSERT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        }
        // With no new assignment the complete mask must not carry the old ID into Role Assignment.
        store.simProof_ = ProveApplied(plan);
        store.simProof_->simAssignedSubscription_.reset();
        EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
        const auto close = module.ReadCloseReceipt();
        ASSERT_EQ(close.simDiscoveries_.size(), 1u);
        EXPECT_EQ(close.simDiscoveries_.front().simPhase_, SimTopologyService::DiscoveryPhase::ConflictingEvidence);
        EXPECT_EQ(close.simDiscoveries_.front().simCall_, plan.simCall_);
        EXPECT_EQ(close.simDiscoveries_.front().simRoleToken_, plan.simRoleFields_.simReservation_.simToken_);
        ASSERT_EQ(close.simAssignment_.simDiscoveryRoles_.size(), 1u);
        EXPECT_EQ(close.simAssignment_.simDiscoveryRoles_.front(), plan.simRoleFields_);
        EXPECT_FALSE(module.FindBinding({1}));
        EXPECT_EQ(module.FindBinding({0}), neighbor);
        CheckNeighborCorrection(fixture, plan, *neighbor);
    }
}

/** @brief A complete correction may replace a tentative insert ID only after another card owns it. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.OnlyProvenAliasAllowsIdentityCorrection
// business: 账户发现原票恢复 / 完整更正与暂存身份冲突
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 邻卡占用后直接以 42 更正或先报告旧 ID 均可恢复，无邻卡证据不得替换暂存身份
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, OnlyProvenAliasAllowsIdentityCorrection)
{
    enum class Arrival { DIRECT_CORRECTION, REPEATED_ALIAS, NO_NEIGHBOR };
    for (const auto arrival : {Arrival::DIRECT_CORRECTION, Arrival::REPEATED_ALIAS, Arrival::NO_NEIGHBOR}) {
        SCOPED_TRACE(static_cast<int>(arrival));
        DiscoveryRecoveryTestFixture fixture;
        auto &store = fixture.simStore_;
        auto &module = *fixture.simModule_;
        ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
        ASSERT_EQ(store.simWrites_.size(), 1u);
        const auto plan = store.simWrites_.front();
        store.simProof_ = SimAccountDiscoveryStoreResult {-1, SimSubscriptionId {41}, false, true,
            SimEffectKnowledge::Unknown, SimDiscoveryWriteEvidence {plan.simCall_, DiscoveryPosition, 0}};
        ASSERT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::WaitingEvidence);
        if (arrival == Arrival::NO_NEIGHBOR) {
            store.simProof_ = ProveApplied(plan);
            store.simProof_->simAssignedSubscription_ = SimSubscriptionId {42};
            EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
            CheckConflictRecovery(fixture, plan);
            continue;
        }
        store.simReturnStoredRow_ = true;
        ASSERT_TRUE(module.ObserveVerifiedCard({{0}, "USIM"}, 1, kRaw0));
        const auto neighbor = module.FindBinding({0});
        ASSERT_TRUE(neighbor);
        ASSERT_EQ(neighbor->simSubscription_, SimSubscriptionId {41});
        if (arrival == Arrival::REPEATED_ALIAS) {
            store.simProof_ = ProveApplied(plan);
            EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
            const auto receipt = module.ReadDiscoveryReceipt(plan.simCall_);
            ASSERT_TRUE(receipt);
            EXPECT_EQ(receipt->simPhase_, SimTopologyService::DiscoveryPhase::ConflictingEvidence);
        }
        EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
        ASSERT_EQ(store.Seed(kRaw1, {1}), SimSubscriptionId {42});
        store.simProof_ = ProveApplied(plan);
        store.simProof_->simAssignedSubscription_ = SimSubscriptionId {42};
        ASSERT_TRUE(module.ReconcileDiscovery(plan.simCall_));
        EXPECT_EQ(module.FindBinding({0}), neighbor);
        EXPECT_EQ(module.FindBinding({1}), (SimBindingRef {{42}, {1}, 1}));
        EXPECT_EQ(store.simWrites_.size(), 2u);
        fixture.ExpectDrained();
    }
}

/** @brief A deferred role acceptance cannot keep using proof for an ID later published by another call. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.RoleRetryRechecksCachedIdentity
// business: 账户发现原票恢复 / 角色暂缓后的缓存身份核对
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 另一票预留 41 时暂缓接纳，邻票结束后重查原证据，正确 42 释放原预留且不改邻卡
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, RoleRetryRechecksCachedIdentity)
{
    DiscoveryRecoveryTestFixture fixture;
    auto &store = fixture.simStore_;
    auto &module = *fixture.simModule_;
    ASSERT_EQ(store.Seed(kRaw0, {0}), SimSubscriptionId {41});
    ASSERT_TRUE(module.ObserveVerifiedCard({{0}, "USIM"}, 1, kRaw0));
    ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_EQ(store.simWrites_.size(), 2u);
    const auto neighbor = store.simWrites_.front();
    const auto plan = store.simWrites_.back();
    ASSERT_EQ(neighbor.simExistingSubscription_, SimSubscriptionId {41});
    ASSERT_FALSE(plan.simExistingSubscription_);

    // The neighbor's original reservation already holds 41, but Account has not published its row yet.
    store.simProof_ = ProveApplied(plan);
    EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
    const auto waiting = module.ReadDiscoveryReceipt(plan.simCall_);
    ASSERT_TRUE(waiting);
    EXPECT_EQ(waiting->simApplied_, plan.Columns());
    EXPECT_EQ(waiting->simPhase_, SimTopologyService::DiscoveryPhase::WaitingEvidence);
    EXPECT_EQ(module.PendingDiscoveryRoles(), 2u);
    store.simProof_ = ProveApplied(neighbor);
    ASSERT_TRUE(module.ReconcileDiscovery(neighbor.simCall_));
    const auto binding = module.FindBinding({0});
    ASSERT_TRUE(binding);
    ASSERT_EQ(binding->simSubscription_, SimSubscriptionId {41});
    EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);

    // Re-using the cached full mask would bypass this correction and pin the neighbor's ID in Role Assignment.
    ASSERT_EQ(store.Seed(kRaw1, {1}), SimSubscriptionId {42});
    store.simProof_ = ProveApplied(plan);
    store.simProof_->simAssignedSubscription_ = SimSubscriptionId {42};
    ASSERT_TRUE(module.ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(store.simQueries_, (std::vector<SimDiscoveryCallRef> {plan.simCall_, neighbor.simCall_, plan.simCall_}));
    EXPECT_EQ(module.FindBinding({0}), binding);
    EXPECT_EQ(module.FindBinding({1}), (SimBindingRef {{42}, {1}, 1}));
    EXPECT_EQ(store.simWrites_.size(), 2u);
    fixture.ExpectDrained();
}

/** @brief Keep the direct write effect independent of its absent column proof. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.DirectWriteEffectSurvivesMissingColumns
// business: 账户发现原票恢复 / 原写无列时仍保留明确效果
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 三种未写与随后全写、原写确认与随后全未写均隔离，缺列不推断身份或写入结果
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, DirectWriteEffectSurvivesMissingColumns)
{
    for (const auto effect : {SimEffectKnowledge::NotSent, SimEffectKnowledge::Rejected,
        SimEffectKnowledge::ConfirmedNotApplied, SimEffectKnowledge::ConfirmedApplied}) {
        SCOPED_TRACE(static_cast<int>(effect));
        DiscoveryRecoveryTestFixture fixture;
        auto &store = fixture.simStore_;
        auto &module = *fixture.simModule_;
        const bool confirmed = effect == SimEffectKnowledge::ConfirmedApplied;
        store.simWriteResult_ = SimAccountDiscoveryStoreResult {-1, {}, confirmed, true, effect};
        ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
        ASSERT_EQ(store.simWrites_.size(), 1u);
        const auto plan = store.simWrites_.front();
        fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::WaitingEvidence);
        const auto receipt = module.ReadDiscoveryReceipt(plan.simCall_);
        ASSERT_TRUE(receipt);
        EXPECT_EQ(receipt->simApplied_, 0u);
        EXPECT_EQ(receipt->simNotApplied_, 0u);

        // Only the original return contradicts this otherwise complete, neutral fragment.
        const uint16_t applied = confirmed ? 0 : plan.Columns();
        const uint16_t unwritten = confirmed ? plan.Columns() : 0;
        store.simProof_ = SimAccountDiscoveryStoreResult {0, SimSubscriptionId {41}, false, true,
            SimEffectKnowledge::Unknown, SimDiscoveryWriteEvidence {plan.simCall_, applied, unwritten}};
        CheckConflictRecovery(fixture, plan);
    }
}

/** @brief Check the write confirmation and the applied effect separately, without inferring an identity. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.DirectConfirmationAndEffectEachConstrainEvidence
// business: 账户发现原票恢复 / 确认位与明确已写各自约束后续列
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 原写缺列时确认与拒绝并存立即隔离，单独确认位或明确已写均拒绝后续全未写，错票和无列回读不改变可信状态
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, DirectConfirmationAndEffectEachConstrainEvidence)
{
    for (const auto effect : {SimEffectKnowledge::Unknown, SimEffectKnowledge::ConfirmedApplied}) {
        SCOPED_TRACE(static_cast<int>(effect));
        DiscoveryRecoveryTestFixture fixture;
        auto &store = fixture.simStore_;
        auto &module = *fixture.simModule_;
        const bool confirmationOnly = effect == SimEffectKnowledge::Unknown;
        store.simWriteResult_ = {1, SimSubscriptionId {99}, confirmationOnly, true, effect};
        ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
        ASSERT_EQ(store.simWrites_.size(), 1u);
        const auto plan = store.simWrites_.front();
        store.simProof_ = SimAccountDiscoveryStoreResult {-1, {}, false, true, SimEffectKnowledge::ConfirmedNotApplied};
        EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        store.simProof_->simEvidence_ = SimDiscoveryWriteEvidence {plan.simCall_, 0, plan.Columns()};
        ++store.simProof_->simEvidence_->simCall_.simAdmission_;
        EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::WaitingEvidence);

        store.simProof_ = SimAccountDiscoveryStoreResult {0, {}, false, true, SimEffectKnowledge::Unknown,
            SimDiscoveryWriteEvidence {plan.simCall_, 0, plan.Columns()}};
        CheckConflictRecovery(fixture, plan);
        EXPECT_FALSE(module.ReadAccount({99}));
    }

    // A direct denial with a confirmation bit is disputed before any read-back, even without a mask.
    DiscoveryRecoveryTestFixture fixture;
    auto &store = fixture.simStore_;
    store.simWriteResult_ = {-1, {}, true, true, SimEffectKnowledge::Rejected};
    ASSERT_TRUE(fixture.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_EQ(store.simWrites_.size(), 1u);
    const auto plan = store.simWrites_.front();
    fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::ConflictingEvidence);
    EXPECT_TRUE(store.simQueries_.empty());
    CheckConflictRecovery(fixture, plan);
}

/** @brief Diagnose subsequent contradictions without discarding the original split or reservation. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.PartialWriteStillDetectsContradictions
// business: 账户发现原票恢复 / 部分写入后继续诊断矛盾
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 相反效果、列反转和确认位分别使混合转冲突，可信掩码与原预留保留到完整更正
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, PartialWriteStillDetectsContradictions)
{
    enum class Fault { EFFECT, REVERSED_COLUMN, CONFIRMATION };
    for (const auto fault : {Fault::EFFECT, Fault::REVERSED_COLUMN, Fault::CONFIRMATION}) {
        SCOPED_TRACE(static_cast<int>(fault));
        DiscoveryRecoveryTestFixture fixture;
        auto &module = *fixture.simModule_;
        auto &store = fixture.simStore_;
        ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
        ASSERT_EQ(store.simWrites_.size(), 1u);
        const auto plan = store.simWrites_.front();
        const auto mixed = ProveMixedWrite(plan);
        store.simProof_ = mixed;
        ASSERT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::PartialWrite);

        // An ordinary compatible fragment cannot clear or alter the complete split.
        store.simProof_ = SimAccountDiscoveryStoreResult {0, {}, false, true, SimEffectKnowledge::Unknown,
            SimDiscoveryWriteEvidence {plan.simCall_, DiscoveryPosition, 0}};
        ASSERT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::PartialWrite);
        store.simProof_->simEvidence_->simApplied_ = 0;
        if (fault == Fault::EFFECT) {
            store.simProof_->simEffect_ = SimEffectKnowledge::ConfirmedNotApplied;
        } else if (fault == Fault::REVERSED_COLUMN) {
            store.simProof_->simEvidence_->simNotApplied_ = DiscoveryPosition;
        } else {
            store.simProof_->simWriteConfirmed_ = true;
        }
        EXPECT_FALSE(module.ReconcileDiscovery(plan.simCall_));
        EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
        fixture.ExpectRetained(plan, SimTopologyService::DiscoveryPhase::ConflictingEvidence);
        const auto receipt = module.ReadDiscoveryReceipt(plan.simCall_);
        ASSERT_TRUE(receipt);
        EXPECT_EQ(receipt->simApplied_, mixed.simEvidence_->simApplied_);
        EXPECT_EQ(receipt->simNotApplied_, mixed.simEvidence_->simNotApplied_);

        // Repeating the old split cannot downgrade the dispute. A full correction can settle it.
        store.simProof_ = mixed;
        CheckConflictRecovery(fixture, plan);
    }
}

/** @brief Block a same-ID role transfer during an unlocked handoff, then settle both original tickets. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.SameIdentityCannotOvertakeRoleHandoff
// business: 账户发现原票恢复 / 同 ID 移交时拒绝重入抢占
// preconditions: 两张新卡各持有独立原票，两份完整补证同时声称 ID 41，角色接纳前同步重入
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimTopologyService::ReconcileDiscovery
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FaultInjectingReentrantRolePort → SimAccountRolePlanningPort（委托真实 SimAssignmentService）
// assertions: 同 ID 仅移交一次，第二票保留预留，封口后以 42 更正且两个所有者均无待办
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount
// coverage_boundary: 直接装配的服务与故障注入回执；SimModule、真实 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, SameIdentityCannotOvertakeRoleHandoff)
{
    TopologyDiscoveryTestFixture fixture;
    auto &topology = fixture.simTopology_;
    auto &store = fixture.simAccountStore_;
    auto &owner = fixture.simService_;
    FaultInjectingReentrantRolePort roles(owner);
    topology.BindRolePlanner(roles);
    ASSERT_TRUE(topology.AcceptSlotAssembly({0}, true));
    store.simStored_ = {-1, {}, false, true, SimEffectKnowledge::Unknown};
    ASSERT_TRUE(topology.DiscoverAccount(Discovery(0, 1, kRaw0)).simObservationAdmitted_);
    ASSERT_TRUE(store.simLastPlan_);
    const auto outer = *store.simLastPlan_;
    ASSERT_TRUE(topology.DiscoverAccount(Discovery(1, 1, kRaw1)).simObservationAdmitted_);
    ASSERT_EQ(store.simWrites_, 2u);
    const auto inner = *store.simLastPlan_;
    store.ProveApplied(outer, {41});
    store.ProveApplied(inner, {41});

    // The callback runs inline before the owner can publish the outer subscription.
    roles.simBeforeAccept_ = [&] {
        EXPECT_FALSE(topology.ReconcileDiscovery(inner.simCall_));
        EXPECT_EQ(roles.simAttempts_.size(), 1u);
        EXPECT_EQ(owner.PendingDiscoveryRoles(), 2u);
        EXPECT_FALSE(topology.FindBinding({1}));
    };
    ASSERT_TRUE(topology.ReconcileDiscovery(outer.simCall_));
    EXPECT_EQ(topology.FindBinding({0}), (SimBindingRef {{41}, {0}, 1}));
    const auto waiting = topology.ReadDiscoveryReceipt(inner.simCall_);
    ASSERT_TRUE(waiting);
    EXPECT_EQ(waiting->simPhase_, SimTopologyService::DiscoveryPhase::WaitingEvidence);
    EXPECT_EQ(waiting->simApplied_, inner.Columns());
    EXPECT_EQ(waiting->simRoleToken_, inner.simRoleFields_.simReservation_.simToken_);
    topology.SealDiscovery();
    owner.RequestStopAccepting();
    EXPECT_FALSE(topology.ReconcileDiscovery(inner.simCall_));
    EXPECT_EQ(owner.ReadCloseReceipt().simDiscoveryRoles_.size(), 1u);
    EXPECT_FALSE(topology.FindBinding({1}));

    store.ProveApplied(inner, {42});
    ASSERT_TRUE(topology.ReconcileDiscovery(inner.simCall_));
    EXPECT_FALSE(topology.ReconcileDiscovery(inner.simCall_));
    EXPECT_EQ(roles.simAttempts_, (std::vector<SimSubscriptionId> {{41}, {42}}));
    EXPECT_EQ(topology.FindBinding({0}), (SimBindingRef {{41}, {0}, 1}));
    EXPECT_EQ(topology.FindBinding({1}), (SimBindingRef {{42}, {1}, 1}));
    ASSERT_TRUE(owner.ReadConfirmedDiscoveryRoles({41}));
    ASSERT_TRUE(owner.ReadConfirmedDiscoveryRoles({42}));
    EXPECT_EQ(owner.ReadConfirmedDiscoveryRoles({41})->simCall_, outer.simCall_);
    EXPECT_EQ(owner.ReadConfirmedDiscoveryRoles({42})->simCall_, inner.simCall_);
    EXPECT_EQ(store.simWrites_, 2u);
    EXPECT_TRUE(topology.ReadPendingDiscoveries().empty());
    EXPECT_TRUE(owner.ReadCloseReceipt().simDiscoveryRoles_.empty());
}

/** @brief Hold Drain open through an overlapping evidence read and a neighbor claim. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.OverlappingEvidenceReadsDrainAfterIdentityCorrection
// business: 账户发现原票恢复 / 同 ID 回读重入期间关闭及更正
// preconditions: 双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
// assertions: 回读帧阻止关闭，邻卡先绑定后原票冲突保留，更正为 42 后实际 Drain 成功
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReconcileDiscovery
// coverage_boundary: Host 模块，真实 DataShare 回执、权限和产品通知未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, OverlappingEvidenceReadsDrainAfterIdentityCorrection)
{
    DiscoveryRecoveryTestFixture fixture;
    auto &module = *fixture.simModule_;
    auto &store = fixture.simStore_;
    ASSERT_TRUE(module.ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_TRUE(module.ObserveVerifiedCard({{0}, "USIM"}, 1, kRaw0));
    ASSERT_EQ(store.simWrites_.size(), 2u);
    const auto original = store.simWrites_.front();
    const auto neighbor = store.simWrites_.back();
    ASSERT_EQ(store.Seed(kRaw0, {0}), SimSubscriptionId {41});
    store.simProof_ = ProveApplied(original);
    // The synchronous callback seals the module and lets the neighbor finish first.
    store.simBeforeProofReturn_ = [&] {
        EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
        store.simProof_ = ProveApplied(neighbor);
        EXPECT_TRUE(module.ReconcileDiscovery(neighbor.simCall_));
    };
    EXPECT_FALSE(module.ReconcileDiscovery(original.simCall_));
    EXPECT_EQ(module.StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    const auto binding = module.FindBinding({0});
    ASSERT_TRUE(binding);
    EXPECT_EQ(binding->simSubscription_, SimSubscriptionId {41});
    EXPECT_FALSE(module.FindBinding({1}));
    const auto retained = module.ReadDiscoveryReceipt(original.simCall_);
    ASSERT_TRUE(retained);
    EXPECT_EQ(retained->simPhase_, SimTopologyService::DiscoveryPhase::ConflictingEvidence);
    EXPECT_EQ(retained->simRoleToken_, original.simRoleFields_.simReservation_.simToken_);
    EXPECT_EQ(module.PendingDiscoveryRoles(), 1u);
    CheckNeighborCorrection(fixture, original, *binding);
}

/** @brief Allow an unrelated identity to finish while another handoff is in progress. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T03.IndependentIdentityCanFinishDuringRoleHandoff
// business: 账户发现原票恢复 / 不同 ID 的移交可以独立完成
// preconditions: 两张新卡的写入分别确认 41 和 42，第一张卡接纳角色前同步发现第二张卡
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery → SimAccountRolePlanningPort::AcceptDiscoveredRoleProjection ⇢ 重入：SimTopologyService::DiscoverAccount
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FaultInjectingReentrantRolePort → SimAccountRolePlanningPort（委托真实 SimAssignmentService）
// assertions: 41 交接时仅 42 先完成，返回后各绑定一次且两侧原票清零
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount
// coverage_boundary: 直接装配的服务与故障注入回执；SimModule、真实 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T03, IndependentIdentityCanFinishDuringRoleHandoff)
{
    TopologyDiscoveryTestFixture fixture;
    auto &topology = fixture.simTopology_;
    auto &store = fixture.simAccountStore_;
    FaultInjectingReentrantRolePort roles(fixture.simService_);
    topology.BindRolePlanner(roles);
    ASSERT_TRUE(topology.AcceptSlotAssembly({0}, true));
    store.simStored_ = Stored({41});

    // This call uses another subscription and can finish before the outer role is accepted.
    roles.simBeforeAccept_ = [&] {
        store.simStored_ = Stored({42});
        EXPECT_TRUE(topology.DiscoverAccount(Discovery(1, 1, kRaw1)).simBindingAccepted_);
        EXPECT_FALSE(topology.FindBinding({0}));
        EXPECT_EQ(topology.FindBinding({1}), (SimBindingRef {{42}, {1}, 1}));
        EXPECT_EQ(fixture.simService_.PendingDiscoveryRoles(), 1u);
    };
    ASSERT_TRUE(topology.DiscoverAccount(Discovery(0, 1, kRaw0)).simBindingAccepted_);
    EXPECT_EQ(roles.simAttempts_, (std::vector<SimSubscriptionId> {{41}, {42}}));
    EXPECT_EQ(topology.FindBinding({0}), (SimBindingRef {{41}, {0}, 1}));
    EXPECT_EQ(topology.FindBinding({1}), (SimBindingRef {{42}, {1}, 1}));
    EXPECT_EQ(store.simWrites_, 2u);
    EXPECT_TRUE(topology.ReadPendingDiscoveries().empty());
    EXPECT_TRUE(fixture.simService_.ReadCloseReceipt().simDiscoveryRoles_.empty());
}

} // namespace OHOS::Telephony::MultiSim::Test
