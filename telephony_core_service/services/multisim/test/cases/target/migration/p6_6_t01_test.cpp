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

#include "infrastructure/sim_identity.h"

#include <cstdint>
#include <type_traits>

#include <gtest/gtest.h>

#include "../../shared/identity_compatibility_scenario.h"
#include "../account/discovery/topology_test_ports.h"
#include "account/legacy_entry.h"
#include "infrastructure/compatibility/api/real_sim_count_query.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
// Keep conversions explicit at the compatibility boundary, including the two fields returned to callers.
static_assert(std::is_same_v<decltype(SimLegacyAccountInfo::simSimId_), int32_t>);
static_assert(std::is_same_v<decltype(SimLegacyAccountInfo::simSlotIndex_), int32_t>);
static_assert(std::is_same_v<decltype(SimSubscriptionId::simLegacySimId_), int32_t>);
static_assert(std::is_same_v<decltype(SimSlotId::simLegacySlotId_), int32_t>);
static_assert(!std::is_convertible_v<SimSlotId, SimSubscriptionId>);
static_assert(!std::is_convertible_v<SimSubscriptionId, SimSlotId>);
static_assert(!std::is_convertible_v<SimSlotId, int32_t>);
static_assert(!std::is_convertible_v<SimSubscriptionId, int32_t>);
static_assert(!std::is_convertible_v<SimSessionRef, int32_t>);
static_assert(!std::is_convertible_v<SimBindingRef, int32_t>);

/** @brief Supplies one signed Manager result per read and counts requests for each caller. */
class RecordingIdentityCountHostPort final : public SimRealCountHostPort {
public:
    /**
     * @brief Records the read before caller-specific projection.
     * @return Original signed Manager result, including errors.
     */
    int32_t ReadLegacyRealSimCount() override
    {
        ++simReads_;
        return simRawCount_;
    }

    int32_t simRawCount_ {0};
    unsigned simReads_ {0};
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP66T01.SparseAccountReturnsSlot
// business: 按稀疏账户号查槽位
// preconditions: 槽 1 绑定已激活的账户 100003
// level: component_integration
// entry_type: direct_component
// production_entry: SimLegacyAccountQuery::GetSlotId
// production_source: account/topology_service.cpp
// call_chain: SimLegacyAccountQuery::GetSlotId → SimTopologyService::FindBinding → SimTopologyService::ReadAccount
// test_doubles: StubRejectingAccountStore 和固定在位条件
// assertions: 完整账户号命中，截断值、槽号和负数均不命中，失败后重查仍正确
// breakpoints: account/topology_service.cpp#SimLegacyAccountQuery::GetSlotId
// coverage_boundary: 已装载账户，不含 EXT 和跨进程调用
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP66T01, SparseAccountReturnsSlot)
{
    PrimaryTopologyTestFixture fixture;
    fixture.seed(1, SimSubscriptionId {SimGuard::SPARSE_ACCOUNT_ID}, kRaw1);
    const SimLegacyAccountQuery query(fixture.simTopology_, fixture.simCatalog_,
        [](SimSlotId slot) { return slot == SimSlotId {1}; });
    SimGuard::CheckSparseSlotLookup(SimGuard::BehaviorSide::Target,
        [&query](int32_t simId) { return query.GetSlotId(simId); });
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP66T01.SignedSlotReturnsAccount
// business: 有符号槽位输入和账户号输出
// preconditions: 仅槽 1 有卡且已绑定稀疏账户，其余槽为空或无效
// level: component_integration
// entry_type: direct_component
// production_entry: SimLegacyAccountQuery::GetSimId
// production_source: account/topology_service.cpp
// call_chain: SimLegacyAccountQuery::GetSimId → SimLegacyAccountQuery::GetSimAccountInfo
// test_doubles: StubRejectingAccountStore 和固定在位条件
// assertions: 负槽、空槽和越界槽返回 -1，有效槽返回完整账户号，内部目标失败以 0 为空值
// breakpoints: account/topology_service.cpp#SimLegacyAccountQuery::GetSimId
// coverage_boundary: 公开查询与内部解析，不含平台 Parcel 和 EXT
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP66T01, SignedSlotReturnsAccount)
{
    PrimaryTopologyTestFixture fixture;
    fixture.seed(1, SimSubscriptionId {SimGuard::SPARSE_ACCOUNT_ID}, kRaw1);
    const SimLegacyAccountQuery query(fixture.simTopology_, fixture.simCatalog_,
        [](SimSlotId slot) { return slot == SimSlotId {1}; });
    SimGuard::CheckSignedSlotLookup(SimGuard::BehaviorSide::Target, [&query](int32_t slotId) {
        return query.GetSimId(SimSlotId {slotId}, SimLegacyAccountPrivacy::INCLUDE_PRIVATE_FIELDS);
    });

    // Internal resolution clears its output on failure even though public lookups return -1.
    for (const auto slot : {SimSlotId {-1}, SimSlotId {INT32_MIN}, SimSlotId {99}}) {
        const auto target = query.GetTargetSimId(slot);
        EXPECT_FALSE(target.simValid_);
        EXPECT_EQ(target.simSimId_, 0);
    }
    const auto target = query.GetTargetSimId(SimSlotId {1});
    ASSERT_TRUE(target.simValid_);
    EXPECT_EQ(target.simSimId_, SimGuard::SPARSE_ACCOUNT_ID);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP66T01.SignedCountIsProjectedPerCaller
// business: 调用者可见槽数与原始容量分离
// preconditions: 连续切换第三槽权限并注入厂商槽数和负错误值
// level: component_integration
// entry_type: direct_component
// production_entry: SimRealCountQuery::ReadForCaller
// production_source: infrastructure/compatibility/api/real_sim_count_query.cpp
// call_chain: SimRealCountQuery::ReadForCaller → SimRealCountQuery::Read
// test_doubles: RecordingIdentityCountHostPort 提供 Manager 原值
// assertions: 每次读取一次，仅原值 3 受权限影响，其他值原样返回
// breakpoints: infrastructure/compatibility/api/real_sim_count_query.cpp#SimRealCountQuery::ReadForCaller
// coverage_boundary: 不含原生调用者鉴权和厂商扩展
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP66T01, SignedCountIsProjectedPerCaller)
{
    RecordingIdentityCountHostPort host;
    SimRealCountQuery query(host);
    SimGuard::CheckVisibleCount(SimGuard::BehaviorSide::Target,
        [&host, &query](int32_t count, bool mayAccessThirdSlot) {
            host.simRawCount_ = count;
            const auto before = host.simReads_;
            const auto visible = query.ReadForCaller(mayAccessThirdSlot);
            EXPECT_EQ(host.simReads_, before + 1);
            return visible;
        });
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP66T01.SparseRoutesKeepBindingAndSessionVersions
// business: 稀疏端点、绑定修订与卡会话隔离
// preconditions: 五个非连续端点含三个 eUICC，配置、可见和无线资源数不同
// level: component_integration
// entry_type: direct_component
// production_entry: SimSlotCatalog::Find
// production_source: infrastructure/assembly/slot_catalog.cpp
// call_chain: SimSlotCatalog::Find → SimLegacyAccountQuery::GetSimAccountInfo
// test_doubles: StubRejectingAccountStore 和已确认的发现结果
// assertions: 高槽号可查询，目录空洞和负值不可用，旧绑定与旧会话不能等同当前引用
// breakpoints: infrastructure/assembly/slot_catalog.cpp#SimSlotCatalog::Find
// coverage_boundary: 静态目录和已确认的身份，不涉及设备切换或资源准入
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP66T01, SparseRoutesKeepBindingAndSessionVersions)
{
    const SimSlotId route {37};
    const SimSubscriptionId subscription {SimGuard::SPARSE_ACCOUNT_ID};
    const SimSlotCatalog catalog {{
        {{7}, SimEndpointKind::Physical, 0, {}, SimVisibilityClass::Ordinary, false},
        {{11}, SimEndpointKind::EuiccCapable, 1, {}, SimVisibilityClass::Ordinary, false},
        {{19}, SimEndpointKind::Physical, 0, {}, SimVisibilityClass::Ordinary, false},
        {{23}, SimEndpointKind::EuiccCapable, 1, {}, SimVisibilityClass::Ordinary, false},
        {route, SimEndpointKind::EuiccCapable, 1, {}, SimVisibilityClass::Ordinary, false}},
        {5, 5, 5, 3, 2}};
    ASSERT_NE(catalog.Find(route), nullptr);
    EXPECT_EQ(catalog.Find(SimSlotId {1}), nullptr);
    EXPECT_EQ(catalog.Find(SimSlotId {-1}), nullptr);

    StubRejectingAccountStore store;
    SimTopologyService topology(catalog, store, SimRuntimeEpoch {5, 9});
    ASSERT_TRUE(topology.AcceptSlotAssembly(route, true));
    const auto discovery = Discovery(route.simLegacySlotId_, 2, kRaw1);
    const auto binding = topology.AcceptStoredDiscovery(discovery, Account(subscription, kRaw1), Stored(subscription));
    ASSERT_TRUE(binding.has_value());
    const SimLegacyAccountQuery query(topology, catalog, [route](SimSlotId slot) { return slot == route; });
    const auto lookup = query.GetSimAccountInfo(route, SimLegacyAccountPrivacy::HIDE_PRIVATE_FIELDS);
    ASSERT_EQ(lookup.simLookup_, SimLegacyAccountLookup::SUCCESS);
    ASSERT_TRUE(lookup.simAccount_);
    EXPECT_EQ(lookup.simAccount_->simSlotIndex_, 37);
    EXPECT_EQ(lookup.simAccount_->simSimId_, SimGuard::SPARSE_ACCOUNT_ID);
    EXPECT_EQ(query.GetSlotId(SimGuard::SPARSE_ACCOUNT_ID), 37);

    // Equality must retain the owner's version even if a card returns to its previous slot.
    auto nextBinding = *binding;
    ++nextBinding.simBindingRevision_;
    EXPECT_FALSE(nextBinding == *binding);
    const SimSessionRef session {{5, 9}, {route, "USIM"}, 2};
    auto previousSession = session;
    --previousSession.simSessionGeneration_;
    EXPECT_FALSE(previousSession == session);
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
