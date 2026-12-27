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

/** @file Exercises Account and Role Assignment across independent provider reads and live discovery writes. */

#include <chrono>
#include <future>
#include <string>

#include "../../shared/behavior_trace.h"
#include "../account/discovery/topology_test_ports.h"
#include "account/legacy_entry.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr auto CURRENT = SimAccountReadView::Current;
constexpr auto HISTORY = SimAccountReadView::Historical;
constexpr SimSubscriptionId CARD {41};
constexpr SimSubscriptionId NEIGHBOR {101};

/**
 * @brief Read the real Current and Historical caches after a pair of ordered Provider calls.
 * @param[in] rig Owns both services until the synchronous reads return.
 * @param[in] version Position of the supplied Provider image in one lineage.
 * @param[in] label Stored label, retained by Historical even without a position.
 * @param[in] failure View with a null cursor, or no failure.
 * @param[in] slot A missing slot excludes this account from the Current query.
 * @return Legacy return flags, both visible labels and active reverse lookup in trace order.
 */
std::string ReadViews(TopologyDiscoveryTestFixture &rig, uint64_t version, int32_t label,
    std::optional<SimAccountReadView> failure, std::optional<SimSlotId> slot)
{
    rig.simAccountStore_.simLoad_ = [version, label, failure, slot](const SimAccountLoadRequest &request) {
        if (request.simView_ == failure) {
            return SimAccountLoadResult {request, -1, false, false, {}, {}};
        }
        SimAccountLoadResult image {request, 0, true, true, {}, {},
            SimAccountLoadImage {request, {1, version}, ReloadAllFields, true, true}};
        if (slot || request.simView_ == HISTORY) {
            image.simRows_.push_back({{1}, kRaw1, slot, {}, {}, true, label, {}});
            image.simStoredRoles_.push_back({{1}, false, false, false, false});
        }
        return image;
    };
    // Read Current first, then try Historical even when Current fails. Neither call retries here.
    const auto current = rig.simTopology_.ReloadAccounts(CURRENT);
    const auto history = rig.simTopology_.ReloadAccounts(HISTORY);
    EXPECT_EQ(current.simAccounts_.simAcceptedAttempt_, failure != CURRENT);
    EXPECT_EQ(history.simAccounts_.simAcceptedAttempt_, failure != HISTORY);
    const SimLegacyAccountQuery query(rig.simTopology_, rig.simCatalog_, [](SimSlotId slotId) {
        return slotId == SimSlotId {1};
    });
    const auto visible = [&rig](SimAccountReadView view) {
        const auto account = rig.simTopology_.ReadAccount({1}, view);
        return account ? std::to_string(account->simLegacyLabel_.value_or(-1)) : std::string("-");
    };
    return std::to_string(current.simLegacyReturn_) + "/" + std::to_string(history.simLegacyReturn_) + "/" +
        visible(CURRENT) + "/" + visible(HISTORY) + "/" + std::to_string(query.GetSlotId(1));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T02.PartialViews
// business: P1.2-T02 当前与历史重载部分失败、恢复和空表
// preconditions: 槽 1 有已确认的绑定，按顺序独立注入空游标和空结果
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::ReloadAccounts
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::ReloadAccounts → AcceptAccountReload → AcceptReload
// test_doubles: FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
// assertions: 比较独立返回、标签与反查，失败保留原视图，发现、其他账户写和角色参数写均为零
// breakpoints: account/topology_service.cpp#SimTopologyService::ReloadAccounts
// coverage_boundary: Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T02, PartialViews)
{
    TopologyDiscoveryTestFixture rig;
    const SimSlotId slot {1};
    auto stored = Stored({1});
    stored.simPosition_ = SimStorePosition {1, 1};
    ASSERT_TRUE(rig.simTopology_.AcceptStoredDiscovery(Discovery(1, 1, kRaw1), Account({1}, kRaw1), stored));

    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    trace.Check("ReadViews", "seed", "both label=2", "1/1/2/2/1", ReadViews(rig, 2, 2, {}, slot));
    trace.Check("ReadViews", "history-error", "current=3 history=null", "1/0/3/2/1",
        ReadViews(rig, 3, 3, HISTORY, slot));
    trace.Check("ReadViews", "current-error", "current=null history=4", "0/1/3/4/1",
        ReadViews(rig, 4, 4, CURRENT, slot));
    trace.Check("ReadViews", "recover", "both label=5", "1/1/5/5/1", ReadViews(rig, 5, 5, {}, slot));
    trace.Check("ReadViews", "empty", "current empty history=5", "1/1/-/5/-1", ReadViews(rig, 6, 5, {}, {}));
    trace.Publish(0, 0x20E4DBD2C629DBEDULL);
    EXPECT_EQ(rig.simAccountStore_.simLoads_, 10u);
    EXPECT_EQ(rig.simAccountStore_.simWrites_, 0u);
    EXPECT_EQ(rig.simAccountStore_.simOtherWrites_.load(), 0u);
    EXPECT_TRUE(rig.simParameters_.simWrites_.empty());
    EXPECT_TRUE(rig.simParameters_.simOriginals_.empty());
}

/**
 * @brief Supply two sparse identities with different role columns in the same sampled image.
 * @param[in] request Exact Store ticket captured before the simulated delay.
 * @param[in] version Monotonic position within the test Provider.
 * @param[in] name Display name of the account that will compete with discovery.
 * @return A complete image. Individual tests damage only the input being challenged.
 */
SimAccountLoadResult MakeImage(const SimReloadRequest &request, uint64_t version, const std::u16string &name)
{
    const auto &ticket = request.simStoreRequest_;
    return {ticket, 0, true, true,
        {{CARD, kRaw1, SimSlotId {1}, name, u"10", true, 2, {}},
            {NEIGHBOR, kRaw0, SimSlotId {0}, u"neighbor", u"20", true, 1, {}}},
        {{NEIGHBOR, false, true, true, false}, {CARD, true, false, false, true}},
        SimAccountLoadImage {ticket, {1, version}, ReloadAllFields, true, true}};
}

/**
 * @brief Verify account fields and all four role columns by identity, independent of row order.
 * @param[in] rig Owns the services and their read projections.
 * @param[in] view Selects the independent Account and Assignment projections.
 * @param[in] name Expected name of the first subscription.
 * @param[in] label Expected label of the first subscription.
 * @param[in] roles Expected stored marks for that subscription.
 */
void ExpectViews(const TopologyDiscoveryTestFixture &rig, SimAccountReadView view, const std::u16string &name,
    int32_t label, const SimStoredAccountRoleFragment &roles)
{
    const auto account = rig.simTopology_.ReadAccount(CARD, view);
    ASSERT_TRUE(account);
    EXPECT_EQ(account->simDisplayName_, name);
    EXPECT_EQ(account->simLegacyLabel_, label);
    EXPECT_TRUE(account->simActiveProjection_);
    const bool historical = view == HISTORY;
    EXPECT_EQ(rig.simService_.ReadStoredAccountRoles(CARD, historical), roles);
    EXPECT_EQ(rig.simService_.ReadStoredAccountRoles(NEIGHBOR, historical),
        (SimStoredAccountRoleFragment {NEIGHBOR, false, true, true, false}));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T02.LaterAttemptWinsInEachView
// business: P1.2-T02 同视图后发先到与跨视图交错
// preconditions: 两侧持有相同序号的独立读取票，先交付每侧较新票
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::PrepareAccountReload
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::PrepareAccountReload → AcceptAccountReload → AcceptReload
// test_doubles: FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
// assertions: 另一侧仍可发布，重复与迟到旧票不能变更名称和四列角色
// breakpoints: account/topology_service.cpp#SimTopologyService::PrepareAccountReload
// coverage_boundary: Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T02, LaterAttemptWinsInEachView)
{
    TopologyDiscoveryTestFixture rig;
    auto &topology = rig.simTopology_;
    const auto oldCurrent = topology.PrepareAccountReload(CURRENT);
    const auto oldHistory = topology.PrepareAccountReload(HISTORY);
    const auto current = topology.PrepareAccountReload(CURRENT);
    const auto history = topology.PrepareAccountReload(HISTORY);
    auto latest = MakeImage(current, 5, u"new current");
    latest.simStoredRoles_.back() = {CARD, false, true, false, false};
    const auto archived = MakeImage(history, 6, u"new history");
    ASSERT_EQ(topology.AcceptAccountReload(history, archived).simRoles_, SimRoleReloadDisposition::Accepted);
    EXPECT_FALSE(topology.ReadAccount(CARD, CURRENT));
    ASSERT_EQ(topology.AcceptAccountReload(current, latest).simRoles_, SimRoleReloadDisposition::Accepted);

    // Even an apparently later Store position cannot restore a superseded ticket.
    for (const auto &ticket : {oldCurrent, oldHistory, current, history}) {
        auto stale = MakeImage(ticket, 9, u"late");
        stale.simStoredRoles_.back() = {CARD, false, false, true, false};
        const auto rejected = topology.AcceptAccountReload(ticket, stale);
        EXPECT_FALSE(rejected.simAccounts_.simAcceptedAttempt_);
        EXPECT_EQ(rejected.simRoles_, SimRoleReloadDisposition::Rejected);
    }
    ExpectViews(rig, CURRENT, u"new current", 2, latest.simStoredRoles_.back());
    ExpectViews(rig, HISTORY, u"new history", 2, archived.simStoredRoles_.back());
}

/**
 * @brief Check both projections after a damaged sample and again after a complete replay on the same ticket.
 * @param[in,out] rig Owns the seeded accounts and role projections throughout both synchronous deliveries.
 * @param[in] ticket Fresh attempt that the first rejection must consume.
 * @param[in] image Copy of the damaged sample with at least the first account still present.
 */
void CheckRejectedReload(TopologyDiscoveryTestFixture &rig, const SimReloadRequest &ticket, SimAccountLoadResult image)
{
    SCOPED_TRACE(::testing::PrintToString(image.simRows_.front().simName_));
    const auto &roles = rig.simService_;
    const auto currentRevision = roles.ReadRoleProjectionRevision(false);
    const auto historyRevision = roles.ReadRoleProjectionRevision(true);

    // Give each candidate distinct role marks. A partial cursor still carries matching role rows for its prefix.
    image.simStoredRoles_ = {{CARD, false, true, true, false}};
    if (image.simRows_.size() > 1) {
        image.simStoredRoles_.push_back({NEIGHBOR, true, false, false, true});
    }
    auto replay = MakeImage(ticket, 4, u"replay");
    replay.simStoredRoles_ = {{NEIGHBOR, true, false, true, false}, {CARD, false, true, false, true}};
    for (const auto *candidate : {&image, &replay}) {
        SCOPED_TRACE(candidate == &image ? "invalid image" : "ticket replay");
        const auto rejected = rig.simTopology_.AcceptAccountReload(ticket, *candidate);
        EXPECT_FALSE(rejected.simAccounts_.simAcceptedAttempt_);
        EXPECT_FALSE(rejected.simAccounts_.simRoleMembershipEligible_);
        EXPECT_EQ(rejected.simRoles_, SimRoleReloadDisposition::Rejected);
        // Check both views immediately so a replay cannot hide an earlier publication to the wrong view.
        for (const auto view : {CURRENT, HISTORY}) {
            ExpectViews(rig, view, u"base", 2, {CARD, true, false, false, true});
        }
        EXPECT_EQ(roles.ReadRoleProjectionRevision(false), currentRevision);
        EXPECT_EQ(roles.ReadRoleProjectionRevision(true), historyRevision);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T02.IncompleteAndForeignImagesConsumeOnlyTheirTicket
// business: P1.2-T02 部分读取与错源结果的整批拒收
// preconditions: 已接纳双账户，破坏后行、完整标志、运行代次或采样票
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::AcceptAccountReload
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::AcceptAccountReload → IsCompleteLoad → AcceptReload
// test_doubles: FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
// assertions: 非法图像和原票重放分别拒收，均不发布首行或变更两侧角色值及版本
// breakpoints: account/topology_service.cpp#SimTopologyService::AcceptAccountReload
// coverage_boundary: Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T02, IncompleteAndForeignImagesConsumeOnlyTheirTicket)
{
    TopologyDiscoveryTestFixture rig;
    auto &topology = rig.simTopology_;
    for (const auto view : {CURRENT, HISTORY}) {
        const auto seed = topology.PrepareAccountReload(view);
        const auto baseline = MakeImage(seed, 2, u"base");
        ASSERT_EQ(topology.AcceptAccountReload(seed, baseline).simRoles_, SimRoleReloadDisposition::Accepted);
    }
    // Damage one sample at a time. Even a complete, newer image cannot reuse the consumed ticket.
    for (const auto view : {CURRENT, HISTORY}) {
        SCOPED_TRACE(view == CURRENT ? "Current" : "Historical");
        auto ticket = topology.PrepareAccountReload(view);
        auto image = MakeImage(ticket, 3, u"partial");
        image.simRows_.pop_back();
        image.simComplete_ = false;
        CheckRejectedReload(rig, ticket, image);
        ticket = topology.PrepareAccountReload(view);
        image = MakeImage(ticket, 3, u"identity collision");
        image.simRows_.back().simIccid_ = kRaw1;
        CheckRejectedReload(rig, ticket, image);
        ticket = topology.PrepareAccountReload(view);
        image = MakeImage(ticket, 3, u"foreign runtime");
        image.simRequest_.simEpoch_ = {5, 8};
        image.simImage_->simSample_ = image.simRequest_;
        CheckRejectedReload(rig, ticket, image);
        ticket = topology.PrepareAccountReload(view);
        image = MakeImage(ticket, 3, u"other view");
        image.simImage_->simSample_.simView_ = view == CURRENT ? HISTORY : CURRENT;
        CheckRejectedReload(rig, ticket, image);
    }
}

/**
 * @brief Challenge both views while the discovery write has no receipt.
 * @param[in,out] rig The caller keeps the Store write blocked until both reads finish.
 * @param[in] view Projection to challenge.
 */
void CheckPendingWrite(TopologyDiscoveryTestFixture &rig, SimAccountReadView view)
{
    auto &topology = rig.simTopology_;
    const auto ticket = topology.PrepareAccountReload(view);
    auto image = MakeImage(ticket, 3, u"parallel edit");
    image.simRows_.front().simLegacyLabel_ = 9;
    image.simRows_.front().simActive_ = false;
    image.simRows_.back().simLegacyLabel_ = 8;
    image.simStoredRoles_.back() = {CARD, false, false, true, false};
    const auto result = topology.AcceptAccountReload(ticket, image);
    ASSERT_TRUE(result.simAccounts_.simAcceptedAttempt_);
    EXPECT_FALSE(result.simAccounts_.simRoleMembershipEligible_);
    EXPECT_EQ(result.simRoles_, SimRoleReloadDisposition::Rejected);
    const auto &rows = result.simAccounts_.simRows_;
    const auto card = rows.find(CARD);
    ASSERT_NE(card, rows.end());
    EXPECT_EQ(card->second.simUnresolved_, ReloadPosition | ReloadActive | ReloadLabel);
    EXPECT_EQ(card->second.simAccepted_, ReloadName | ReloadNumber | ReloadIms);
    const auto neighbor = topology.ReadAccount(NEIGHBOR, view);
    ASSERT_TRUE(neighbor);
    EXPECT_EQ(neighbor->simLegacyLabel_, 8);
    ExpectViews(rig, view, u"parallel edit", 2, {CARD, true, false, false, true});
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T02.DiscoveryCompetesWithBothSnapshots
// business: P1.2-T02 探测写入与双视图快照竞争
// preconditions: 两个稀疏账户已有独立角色。写库已送达但尚未返回，随后确认位置 5
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → WriteDiscoveredAccount → ContinueDiscovery → PublishDiscovery
// test_doubles: FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
// assertions: 只隔离写集及角色。非冲突编辑与邻卡保留，旧镜像不能覆盖写或提交角色
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount
// coverage_boundary: Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T02, DiscoveryCompetesWithBothSnapshots)
{
    TopologyDiscoveryTestFixture rig;
    auto &topology = rig.simTopology_;
    auto &store = rig.simAccountStore_;
    for (const auto view : {CURRENT, HISTORY}) {
        const auto seed = topology.PrepareAccountReload(view);
        const auto baseline = MakeImage(seed, 2, u"original");
        ASSERT_EQ(topology.AcceptAccountReload(seed, baseline).simRoles_, SimRoleReloadDisposition::Accepted);
        store.simMatched_ = baseline.simRows_.front();
    }
    auto observation = Discovery(1, 1, kRaw1);
    observation.simLegacyLabel_ = 7;
    store.simStored_.simPosition_ = SimStorePosition {1, 5};
    std::promise<void> writing;
    auto entered = writing.get_future();
    std::promise<void> release;
    // The Store borrows the rendezvous only for this worker. Always release it before joining or returning.
    const auto resume = release.get_future().share();
    store.simBeforeStoreReturn_ = [&writing, resume](const SimAccountDiscoveryWritePlan &) {
        writing.set_value();
        resume.wait();
    };
    // The worker owns the observation and borrows the topology through worker.get() below.
    auto worker = std::async(std::launch::async, [&topology, observation] {
        return topology.DiscoverAccount(observation);
    });
    const auto ready = entered.wait_for(std::chrono::seconds(5));
    EXPECT_EQ(ready, std::future_status::ready);
    if (ready == std::future_status::ready) {
        CheckPendingWrite(rig, CURRENT);
        CheckPendingWrite(rig, HISTORY);
        EXPECT_FALSE(topology.FindBinding({1}));
    }
    release.set_value();
    const auto discovered = worker.get();
    store.simBeforeStoreReturn_ = {};
    ASSERT_TRUE(discovered.simBindingAccepted_);
    EXPECT_EQ(discovered.simStoredSubscription_, CARD);
    EXPECT_EQ(store.simWrites_, 1u);
    for (const auto view : {CURRENT, HISTORY}) {
        ExpectViews(rig, view, u"parallel edit", 7, {CARD, true, false, false, true});
        const auto ticket = topology.PrepareAccountReload(view);
        auto older = MakeImage(ticket, 4, u"valid edit");
        older.simStoredRoles_.back() = {CARD, false, false, true, false};
        const auto result = topology.AcceptAccountReload(ticket, older);
        EXPECT_TRUE(result.simAccounts_.simAcceptedAttempt_);
        EXPECT_FALSE(result.simAccounts_.simRoleMembershipEligible_);
        ExpectViews(rig, view, u"valid edit", 7, {CARD, true, false, false, true});
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T02.FieldAndRoleCoverageAreIndependent
// business: P1.2-T02 字段和角色分开核验覆盖范围
// preconditions: 已提交双视图，部分字段无效或角色图像缺失，随后收到覆盖完整的新图像
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::AcceptAccountReload
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::AcceptAccountReload → AcceptReload → AcceptReloadedRoleProjectionSet
// test_doubles: FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
// assertions: 新角色不能被旧读回滚，缺失字段保留，合法更新逐列接纳
// breakpoints: account/topology_service.cpp#SimTopologyService::AcceptAccountReload
// coverage_boundary: Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T02, FieldAndRoleCoverageAreIndependent)
{
    TopologyDiscoveryTestFixture rig;
    auto &topology = rig.simTopology_;
    for (const auto view : {CURRENT, HISTORY}) {
        const auto seed = topology.PrepareAccountReload(view);
        const auto baseline = MakeImage(seed, 2, u"original");
        ASSERT_EQ(topology.AcceptAccountReload(seed, baseline).simRoles_, SimRoleReloadDisposition::Accepted);
        const auto next = topology.PrepareAccountReload(view);
        auto partial = MakeImage(next, 4, u"updated");
        partial.simRows_.front().simValidReloadFields_ &= ~ReloadLabel;
        partial.simRows_.front().simLegacyLabel_ = 9;
        partial.simStoredRoles_.back() = {CARD, false, true, false, false};
        const auto updated = topology.AcceptAccountReload(next, partial);
        EXPECT_EQ(updated.simRoles_, SimRoleReloadDisposition::Accepted);
        ExpectViews(rig, view, u"updated", 2, partial.simStoredRoles_.back());

        // Position 3 is newer for the omitted label only. The name and role images already reached 4.
        const auto late = topology.PrepareAccountReload(view);
        auto older = MakeImage(late, 3, u"outdated");
        older.simRows_.front().simLegacyLabel_ = 6;
        const auto result = topology.AcceptAccountReload(late, older);
        const auto &rows = result.simAccounts_.simRows_;
        const auto card = rows.find(CARD);
        ASSERT_NE(card, rows.end());
        EXPECT_EQ(card->second.simAccepted_, ReloadLabel);
        EXPECT_FALSE(result.simAccounts_.simRoleMembershipEligible_);
        ExpectViews(rig, view, u"updated", 6, partial.simStoredRoles_.back());

        const auto uncovered = topology.PrepareAccountReload(view);
        auto accountOnly = MakeImage(uncovered, 5, u"account only");
        accountOnly.simImage_->simCoversRoles_ = false;
        EXPECT_EQ(topology.AcceptAccountReload(uncovered, accountOnly).simRoles_,
            SimRoleReloadDisposition::InsufficientCoverage);
        ExpectViews(rig, view, u"account only", 2, partial.simStoredRoles_.back());
        const auto fresh = topology.PrepareAccountReload(view);
        const auto complete = MakeImage(fresh, 6, u"final");
        EXPECT_EQ(topology.AcceptAccountReload(fresh, complete).simRoles_, SimRoleReloadDisposition::Accepted);
        ExpectViews(rig, view, u"final", 2, complete.simStoredRoles_.back());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T02.IncomparableStoreAndFailedSuccessor
// business: P1.2-T02 跨来源位置不可比较，后发失败仍隔离前票
// preconditions: 两侧都有来源 1 的已接纳镜像，另一来源沿用相同账户标识
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::AcceptAccountReload
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::AcceptAccountReload → IsCompleteLoad → AcceptReload
// test_doubles: FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
// assertions: 不同来源的较大位置不能覆盖原列或角色，后发不完整时前票不能补位，新票可恢复
// breakpoints: account/topology_service.cpp#SimTopologyService::AcceptAccountReload
// coverage_boundary: Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T02, IncomparableStoreAndFailedSuccessor)
{
    TopologyDiscoveryTestFixture rig;
    auto &topology = rig.simTopology_;
    for (const auto view : {CURRENT, HISTORY}) {
        const auto seed = topology.PrepareAccountReload(view);
        const auto baseline = MakeImage(seed, 2, u"retained");
        ASSERT_EQ(topology.AcceptAccountReload(seed, baseline).simRoles_, SimRoleReloadDisposition::Accepted);

        // Store lineage qualifies a position. It supplies no user identity or switch event.
        const auto foreignTicket = topology.PrepareAccountReload(view);
        auto foreign = MakeImage(foreignTicket, 99, u"foreign");
        foreign.simImage_->simPosition_.simLineage_ = 2;
        foreign.simStoredRoles_.back() = {CARD, false, false, false, false};
        const auto result = topology.AcceptAccountReload(foreignTicket, foreign);
        ASSERT_TRUE(result.simAccounts_.simAcceptedAttempt_);
        EXPECT_EQ(result.simAccounts_.simAcceptedFields_, 0u);
        EXPECT_FALSE(result.simAccounts_.simRoleMembershipEligible_);
        ExpectViews(rig, view, u"retained", 2, baseline.simStoredRoles_.back());

        const auto early = topology.PrepareAccountReload(view);
        const auto later = topology.PrepareAccountReload(view);
        auto failed = MakeImage(later, 4, u"failed");
        failed.simLegacyResult_ = -2;
        failed.simComplete_ = false;
        const auto failure = topology.AcceptAccountReload(later, failed);
        EXPECT_EQ(failure.simLegacyResult_, -2);
        EXPECT_TRUE(failure.simLegacyReturn_);
        EXPECT_FALSE(failure.simAccounts_.simAcceptedAttempt_);
        const auto late = topology.AcceptAccountReload(early, MakeImage(early, 3, u"late"));
        EXPECT_FALSE(late.simAccounts_.simAcceptedAttempt_);
        ExpectViews(rig, view, u"retained", 2, baseline.simStoredRoles_.back());
        const auto retry = topology.PrepareAccountReload(view);
        const auto fresh = MakeImage(retry, 5, u"recovered");
        ASSERT_EQ(topology.AcceptAccountReload(retry, fresh).simRoles_, SimRoleReloadDisposition::Accepted);
        ExpectViews(rig, view, u"recovered", 2, fresh.simStoredRoles_.back());
    }
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
