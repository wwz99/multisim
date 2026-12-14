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
#include "../account/discovery/topology_test_ports.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "account/legacy_entry.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimSubscriptionId kCurrentAccount {101};
constexpr SimSubscriptionId kHistoricalAccount {7};
constexpr SimSlotId kFirstSlot {1};
constexpr SimSlotId kSecondSlot {0};
constexpr auto kCurrentIccid = "8900000000000000101";
constexpr auto kHistoricalIccid = "8900000000000000007";

/** @brief Builds one sparse account with independent Current and Historical projections. */
SimAccountRecord SparseRecord(SimSubscriptionId subscription, const std::string &iccid, SimSlotId slot, bool active,
    std::u16string currentName, std::u16string historicalName)
{
    SimAccountProjection current;
    current.simActive_ = active;
    current.simLegacyPosition_ = slot;
    current.simDisplayName_ = std::move(currentName);
    current.simDisplayNumber_ = u"100";
    SimAccountProjection historical = current;
    historical.simActive_ = false;
    historical.simLegacyPosition_ = std::nullopt;
    historical.simDisplayName_ = std::move(historicalName);
    return {subscription, iccid, 2, current, historical};
}

/** @brief Seeds one sparse account through the production stored-discovery entry. */
std::optional<SimBindingRef> SeedAccount(PrimaryTopologyTestFixture &fixture, SimSubscriptionId subscription,
    const std::string &iccid, SimSlotId slot, bool active, std::u16string currentName, std::u16string historicalName)
{
    EXPECT_TRUE(fixture.simTopology_.AcceptSlotAssembly(slot, true));
    const auto generation = static_cast<uint64_t>(subscription.simLegacySimId_) +
        static_cast<uint64_t>(slot.simLegacySlotId_) * 1000u;
    return fixture.simTopology_.AcceptStoredDiscovery(Discovery(slot.simLegacySlotId_, generation, iccid),
        SparseRecord(subscription, iccid, slot, active, std::move(currentName), std::move(historicalName)),
        Stored(subscription));
}

/** @brief Store stub that confirms the ForgetAllData removal/clear boundaries as successful. */
class ForgetAllDataStore final : public SimAccountStore {
public:
    SimAccountStoreWriteResult WriteDisplayNumber(const SimAccountNumberPatch &) override { return {-1, false, true}; }
    SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &) override { return {-1, false, true}; }
    SimAccountStoreWriteResult WriteDisplayName(const SimAccountNamePatch &) override { return {-1, false, true}; }
    SimAccountStoreWriteResult WriteLabel(const SimAccountLabelPatch &) override { return {-1, false, true}; }
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &r) override { return {r, -1, false, false, {}, {}}; }
    SimAccountIdentityMatch MatchAccountByIccid(const std::string &) override { return {-1, true, std::nullopt}; }
    SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &) override
    { return {-1, std::nullopt, false, true, SimEffectKnowledge::Rejected}; }
    SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &) override { return {0, true, true}; }
    SimAccountStoreWriteResult WriteRemovalAll() override { ++simRemovalAllCount_; return {0, true, true}; }
    SimAccountStoreWriteResult ClearData() override { return {0, true, true}; }
    int simRemovalAllCount_ {0};
};

/** @brief Owns a store that confirms ForgetAllData so the in-memory unbind is observable. */
struct ForgetAllDataFixture {
    SimSlotCatalog simCatalog_ {{
        {kSecondSlot, SimEndpointKind::Physical, 1, SimRadioDomainId {"modem-1"}, SimVisibilityClass::Ordinary, false},
        {kFirstSlot, SimEndpointKind::Physical, 0, SimRadioDomainId {"modem-0"}, SimVisibilityClass::Ordinary, false}},
        {2, 2, 2, 2, 2}};
    ForgetAllDataStore simStore_;
    SimTopologyService simTopology_ {simCatalog_, simStore_, SimRuntimeEpoch {5, 9}};
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.PreservesCharacterizedBehavior
// business: 账户查询与历史身份 / Preserves Characterized Behavior
// preconditions: 通过生产发现入口接纳 7/101 稀疏账户与绑定，未注入私有账户容器
// level: component_integration
// entry_type: direct_component
// production_entry: SimLegacyAccountQuery::GetSlotId
// production_source: account/legacy_entry.h
// call_chain: SimLegacyAccountQuery::GetSlotId → SimTopologyService::FindLegacyActiveSlot → SimAccountRegistry::ReadAll
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(query.GetSlotId(101), 1) | EXPECT_EQ(query.GetSlotId(7), -1) | EXPECT_EQ(currentLookup.simAccount_->simSimId_, 101) | EXPECT_EQ(query.GetTargetSimId({1}, target), SimLegacyTargetSimIdStatus::Success)
// breakpoints: account/legacy_entry.h#SimLegacyAccountQuery::GetSlotId | account/topology_service.cpp#SimTopologyService::FindLegacyActiveSlot | account/topology_service.cpp#SimTopologyService::ReadLegacyAccountAtSlot
// coverage_boundary: 真实 Provider、Caller 权限、SA/IPC、产品 DTO 传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, PreservesCharacterizedBehavior)
{
    PrimaryTopologyTestFixture fixture;
    const SimLegacyAccountQuery query(fixture.simTopology_);

    ASSERT_TRUE(SeedAccount(fixture, kHistoricalAccount, kHistoricalIccid, kSecondSlot, false, u"Historical 7",
        u"Old 7"));
    ASSERT_TRUE(SeedAccount(fixture, kCurrentAccount, kCurrentIccid, kFirstSlot, true, u"Current 101", u"Old 101"));

    EXPECT_EQ(query.GetSlotId(kCurrentAccount.simLegacySimId_), kFirstSlot.simLegacySlotId_);
    EXPECT_EQ(query.GetSlotId(kHistoricalAccount.simLegacySimId_), -1);
    EXPECT_EQ(query.GetSlotId(42), -1);
    EXPECT_EQ(query.GetSimId(kFirstSlot), kCurrentAccount.simLegacySimId_);
    EXPECT_EQ(query.GetSimId(kSecondSlot), kHistoricalAccount.simLegacySimId_);

    const auto currentLookup = query.ReadAccount(kFirstSlot);
    ASSERT_EQ(currentLookup.simLookup_, SimLegacyAccountLookup::Success);
    ASSERT_TRUE(currentLookup.simAccount_);
    EXPECT_EQ(currentLookup.simAccount_->simSimId_, kCurrentAccount.simLegacySimId_);
    EXPECT_EQ(currentLookup.simAccount_->simSlotIndex_, kFirstSlot.simLegacySlotId_);
    EXPECT_EQ(currentLookup.simAccount_->simShowName_, u"Current 101");
    EXPECT_TRUE(currentLookup.simAccount_->simActive_);

    const auto inactiveLookup = query.ReadAccount(kSecondSlot);
    ASSERT_EQ(inactiveLookup.simLookup_, SimLegacyAccountLookup::Success);
    ASSERT_TRUE(inactiveLookup.simAccount_);
    EXPECT_EQ(inactiveLookup.simAccount_->simSimId_, kHistoricalAccount.simLegacySimId_);
    EXPECT_FALSE(inactiveLookup.simAccount_->simActive_);

    const auto historical = fixture.simTopology_.ReadAccount(kCurrentAccount, SimAccountReadView::Historical);
    ASSERT_TRUE(historical);
    EXPECT_EQ(historical->simDisplayName_, u"Old 101");

    int32_t targetSimId = -1;
    EXPECT_EQ(query.GetTargetSimId(kFirstSlot, targetSimId), SimLegacyTargetSimIdStatus::Success);
    EXPECT_EQ(targetSimId, kCurrentAccount.simLegacySimId_);
    targetSimId = -1;
    EXPECT_EQ(query.GetTargetSimId(kSecondSlot, targetSimId), SimLegacyTargetSimIdStatus::Success);
    EXPECT_EQ(targetSimId, kHistoricalAccount.simLegacySimId_);
    targetSimId = -1;
    EXPECT_EQ(query.GetTargetSimId(SimSlotId {2}, targetSimId), SimLegacyTargetSimIdStatus::ArgumentInvalid);
    EXPECT_EQ(targetSimId, 0);

    const auto all = query.GetAllSimAccountInfoList(false);
    ASSERT_EQ(all.size(), 2u);
    // CD-08: the all-list is ordered by simId value (7 before 101); sparse simId is never a dense index.
    EXPECT_EQ(all[0].simSimId_, kHistoricalAccount.simLegacySimId_);
    EXPECT_EQ(all[1].simSimId_, kCurrentAccount.simLegacySimId_);
    const auto active = query.GetActiveSimAccountInfoList(false);
    ASSERT_EQ(active.size(), 1u);
    EXPECT_EQ(active[0].simSimId_, kCurrentAccount.simLegacySimId_);
    const auto denied = query.GetAllSimAccountInfoList(true);
    ASSERT_EQ(denied.size(), 2u);
    for (const auto &account : denied) {
        EXPECT_TRUE(account.simIccId_.empty());
        EXPECT_TRUE(account.simShowNumber_.empty());
    }

    EXPECT_EQ(query.ReadAccount(SimSlotId {2}).simLookup_, SimLegacyAccountLookup::NoCard);
    PrimaryTopologyTestFixture notLoaded;
    ASSERT_TRUE(notLoaded.simTopology_.AcceptSlotAssembly(kFirstSlot, true));
    SimAccountProjection notLoadedHistorical;
    notLoadedHistorical.simLegacyPosition_ = kFirstSlot;
    notLoadedHistorical.simActive_ = false;
    notLoadedHistorical.simDisplayName_ = u"historical only";
    SimAccountRecord notLoadedRecord {{55}, "8900000000000000055", 1, std::nullopt, notLoadedHistorical};
    ASSERT_TRUE(notLoaded.simTopology_.AcceptStoredDiscovery(
        Discovery(kFirstSlot.simLegacySlotId_, 55, "8900000000000000055"), notLoadedRecord, Stored({55})));
    const SimLegacyAccountQuery notLoadedQuery(notLoaded.simTopology_);
    EXPECT_EQ(notLoadedQuery.ReadAccount(kFirstSlot).simLookup_, SimLegacyAccountLookup::NotLoaded);

    PrimaryTopologyTestFixture empty;
    const SimLegacyAccountQuery emptyQuery(empty.simTopology_);
    EXPECT_EQ(emptyQuery.ReadAccount(kFirstSlot).simLookup_, SimLegacyAccountLookup::NoCard);
    EXPECT_EQ(emptyQuery.GetSimId(kFirstSlot), -1);
    EXPECT_TRUE(emptyQuery.GetAllSimAccountInfoList(false).empty());
    int32_t emptyTarget = -1;
    EXPECT_EQ(emptyQuery.GetTargetSimId(kFirstSlot, emptyTarget), SimLegacyTargetSimIdStatus::Success);
    EXPECT_EQ(emptyTarget, 0);

    // CD-07: a negative slot overflows the unsigned dense bound and rejects without a row read.
    int32_t negativeTarget = -1;
    EXPECT_EQ(query.GetTargetSimId(SimSlotId {-1}, negativeTarget), SimLegacyTargetSimIdStatus::ArgumentInvalid);
    EXPECT_EQ(negativeTarget, 0);

    // CD-06: physical card presence (assembly) without a Binding is still "has card" -> NotLoaded.
    PrimaryTopologyTestFixture assembledNoBinding;
    ASSERT_TRUE(assembledNoBinding.simTopology_.AcceptSlotAssembly(kFirstSlot, true));
    const SimLegacyAccountQuery assembledNoBindingQuery(assembledNoBinding.simTopology_);
    EXPECT_EQ(assembledNoBindingQuery.ReadAccount(kFirstSlot).simLookup_, SimLegacyAccountLookup::NotLoaded);

    // CD-09: a sealed facade rejects reads with the legacy stopped sentinels.
    PrimaryTopologyTestFixture sealed;
    ASSERT_TRUE(SeedAccount(sealed, kCurrentAccount, kCurrentIccid, kFirstSlot, true, u"Current 101", u"Old 101"));
    sealed.simTopology_.SealDiscovery();
    const SimLegacyAccountQuery sealedQuery(sealed.simTopology_);
    EXPECT_EQ(sealedQuery.GetSlotId(kCurrentAccount.simLegacySimId_), -1);
    EXPECT_EQ(sealedQuery.GetSimId(kFirstSlot), -1);
    EXPECT_EQ(sealedQuery.ReadAccount(kFirstSlot).simLookup_, SimLegacyAccountLookup::NoCard);
    EXPECT_TRUE(sealedQuery.GetAllSimAccountInfoList(false).empty());
    EXPECT_TRUE(sealedQuery.GetActiveSimAccountInfoList(false).empty());
    int32_t sealedTarget = -1;
    EXPECT_EQ(sealedQuery.GetTargetSimId(kFirstSlot, sealedTarget), SimLegacyTargetSimIdStatus::ArgumentInvalid);
    EXPECT_EQ(sealedTarget, 0);

}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.ForgetAllDataAndIsValidData
// business: 账户查询与历史身份 / ForgetAllData + IsValidData boundaries
// preconditions: 通过生产发现入口接纳 101 稀疏账户与绑定；store 确认 ForgetAllData 成功
// level: component_integration
// entry_type: direct_component
// production_entry: SimTopologyService::ForgetAllData / IsValidData
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::ForgetAllData → SimAccountStore::ClearData/WriteRemoval → SimAccountRegistry::Clear / SimBindingIndex::RemoveBinding
// test_doubles: ForgetAllDataStore → SimAccountStore
// assertions: EXPECT_TRUE(IsValidData(1)) | EXPECT_FALSE(IsValidData(2)) | EXPECT_TRUE(ForgetAllData(1)) 解绑保留账户 | EXPECT_TRUE(ForgetAllData()) 保留账户+解绑全部槽（非 Delete）
// breakpoints: account/topology_service.cpp#SimTopologyService::ForgetAllData | account/topology_service.cpp#SimTopologyService::IsValidData
// coverage_boundary: 真实 Provider DataShare/SimRdbHelper、eSIM/MEP/simLabel 产品路由
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, ForgetAllDataAndIsValidData)
{
    ForgetAllDataFixture fixture;
    ASSERT_TRUE(fixture.simTopology_.AcceptSlotAssembly(kFirstSlot, true));
    const auto binding = fixture.simTopology_.AcceptStoredDiscovery(
        Discovery(kFirstSlot.simLegacySlotId_, 1001, kCurrentIccid),
        SparseRecord(kCurrentAccount, kCurrentIccid, kFirstSlot, true, u"Current 101", u"Old 101"),
        Stored(kCurrentAccount));
    ASSERT_TRUE(binding.has_value());

    // IsValidData: assembled + dense in-range → true; negative/out-of-range → false.
    EXPECT_TRUE(fixture.simTopology_.IsValidData(kFirstSlot));
    EXPECT_FALSE(fixture.simTopology_.IsValidData(SimSlotId {2}));
    EXPECT_FALSE(fixture.simTopology_.IsValidData(SimSlotId {-1}));

    // ForgetAllData(slot): unbinds the exact slot while the account row survives.
    EXPECT_TRUE(fixture.simTopology_.ForgetAllData(kFirstSlot));
    EXPECT_FALSE(fixture.simTopology_.FindBinding(kFirstSlot).has_value());
    EXPECT_TRUE(fixture.simTopology_.ReadAccount(kCurrentAccount).has_value());

    // ForgetAllData(): full unbind persists via WriteRemovalAll and retains the
    // account row (SLOT_INDEX=-1 Update, not Delete).
    EXPECT_EQ(fixture.simStore_.simRemovalAllCount_, 0);
    EXPECT_TRUE(fixture.simTopology_.ForgetAllData());
    EXPECT_EQ(fixture.simStore_.simRemovalAllCount_, 1);
    EXPECT_TRUE(fixture.simTopology_.ReadAccount(kCurrentAccount).has_value());
    EXPECT_FALSE(fixture.simTopology_.FindBinding(kFirstSlot).has_value());
}
} // namespace OHOS::Telephony::MultiSim::Test
