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

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "account/account_store_adapter.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimSubscriptionId kOriginalAccount {101};
constexpr SimSubscriptionId kNeighborAccount {7};
constexpr SimSlotId kOriginalSlot {1};
constexpr SimSlotId kNeighborSlot {0};
constexpr auto kOriginalIccid = "8900000000000000101";
constexpr auto kNeighborIccid = "8900000000000000007";

/** @brief Records tracked metadata writes and returns a controllable provider outcome. */
class FakeLegacyMetadataProvider final : public SimAccountMetadataProviderPort {
public:
    /** @brief One observed provider call with its original operation correlation. */
    struct WriteRecord {
        SimAccountMetadataOperation simOperation_;
        std::string simPredicateColumn_;
        std::string simPredicateValue_;
        std::string simField_;
        SimAccountMetadataValue simValue_;
    };
    std::vector<WriteRecord> simWrites_;
    std::function<SimAccountMetadataOutcome(const WriteRecord &)> simRespond_;

    /** @brief Reports independent field effects so Account can isolate name/label writes. */
    bool HasIndependentMetadataFields() const override { return true; }
    /** @brief Records one write and returns the configured or confirmed-applied outcome. */
    SimAccountMetadataOutcome UpdateAccountField(const SimAccountMetadataOperation &operation, std::string_view,
        std::string_view predicateColumn, const std::string &predicateValue, std::string_view field,
        const SimAccountMetadataValue &value) override
    {
        simWrites_.push_back({operation, std::string(predicateColumn), predicateValue, std::string(field), value});
        return simRespond_ ? simRespond_(simWrites_.back()) :
            SimAccountMetadataOutcome {0, true, SimEffectKnowledge::ConfirmedApplied};
    }
    /** @brief Returns no retained evidence; Unresolved stays pending in this test. */
    std::optional<SimAccountMetadataEvidence> ReadMetadataEvidence(const SimAccountMetadataOperation &) override
    {
        return std::nullopt;
    }
    /** @brief One observed untracked single-field write without operation correlation. */
    struct UntrackedWriteRecord {
        std::string simPredicateColumn_;
        std::string simPredicateValue_;
        std::string simField_;
        SimAccountMetadataValue simValue_;
    };
    std::vector<UntrackedWriteRecord> simUntrackedWrites_;
    std::vector<SimAccountRemovalPatch> simRemovalWrites_;
    int simRemovalAllCount_ {0};
    int simClearCount_ {0};
    std::function<SimAccountStoreWriteResult(const UntrackedWriteRecord &)> simUntrackedRespond_;
    /** @brief Records an untracked single-field write and returns a controllable result. */
    SimAccountStoreWriteResult WriteUntrackedField(std::string_view, std::string_view predicateColumn,
        const std::string &predicateValue, std::string_view field, const SimAccountMetadataValue &value) override
    {
        simUntrackedWrites_.push_back({std::string(predicateColumn), predicateValue, std::string(field), value});
        return simUntrackedRespond_ ? simUntrackedRespond_(simUntrackedWrites_.back()) :
            SimAccountStoreWriteResult {1, true, true};
    }
    /** @brief Records one ForgetAllData removal update. */
    SimAccountStoreWriteResult WriteRemovalField(std::string_view, const SimAccountRemovalPatch &patch) override
    {
        simRemovalWrites_.push_back(patch);
        return {1, true, true};
    }
    /** @brief Records one full ForgetAllData unbind. */
    SimAccountStoreWriteResult WriteRemovalAllField(std::string_view) override
    {
        ++simRemovalAllCount_;
        return {1, true, true};
    }
    /** @brief Records one legacy ClearData delete. */
    SimAccountStoreWriteResult ClearData(std::string_view) override
    {
        ++simClearCount_;
        return {1, true, true};
    }
};

/** @brief Assembles Account metadata over a controllable discovery store and provider. */
struct MetadataQueryTestFixture {
    SimSlotCatalog simCatalog_ {{
        {kNeighborSlot, SimEndpointKind::Physical, 1, SimRadioDomainId {"modem-1"},
            SimVisibilityClass::Ordinary, false},
        {kOriginalSlot, SimEndpointKind::Physical, 0, SimRadioDomainId {"modem-0"},
            SimVisibilityClass::Ordinary, false}},
        {2, 2, 2, 2, 2}};
    FakeDiscoveryAccountStore simDiscovery_;
    FakeLegacyMetadataProvider simMetadata_;
    SimAccountStoreAdapter simStore_ {simDiscovery_, simMetadata_};
    SimTopologyService simTopology_ {simCatalog_, simStore_, SimRuntimeEpoch {5, 9}};

    MetadataQueryTestFixture()
    {
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly(kNeighborSlot, true));
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly(kOriginalSlot, true));
    }

    /** @brief Seeds one account through the production stored-discovery entry. */
    std::optional<SimBindingRef> Seed(SimSubscriptionId subscription, const std::string &iccid, SimSlotId slot,
        bool active, std::u16string name, bool withHistorical = true)
    {
        SimAccountProjection current;
        current.simActive_ = active;
        current.simLegacyPosition_ = slot;
        current.simDisplayName_ = name;
        current.simDisplayNumber_ = u"100";
        SimAccountProjection historical = current;
        historical.simActive_ = false;
        historical.simLegacyPosition_ = std::nullopt;
        historical.simDisplayName_ = std::move(name);
        SimAccountRecord account {subscription, iccid, 2, current,
            withHistorical ? std::make_optional(historical) : std::nullopt};
        return simTopology_.AcceptStoredDiscovery(Discovery(slot.simLegacySlotId_,
            static_cast<uint64_t>(subscription.simLegacySimId_), iccid), account, Stored(subscription));
    }
};

const SimCompletionPlan kPlan {SimSynchronousCompletionRoute {SimSynchronousWaitRef {1}}, true};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T02.PreservesCharacterizedBehavior
// business: 单字段 Store CRUD / Preserves Characterized Behavior
// preconditions: 通过生产发现入口接纳 101/7，使用受控 metadata provider
// level: component_integration
// entry_type: direct_component
// production_entry: SimTopologyService::SetDisplayName
// production_source: account/topology_metadata.cpp
// call_chain: SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata → SimAccountStoreAdapter::WriteDisplayName
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeLegacyMetadataProvider → SimAccountMetadataProviderPort
// assertions: EXPECT_EQ(f.simMetadata_.simWrites_.size(), 1u) | EXPECT_EQ(result, SimAccountMetadataResult::Success) | EXPECT_EQ(f.simTopology_.ReadAccount({101})->simDisplayName_, u"new") | CD-05 无 Historical 写后错误整体回滚：EXPECT_EQ(result, HistoricalMissing) 且 Current 保持 u"old" | Store CRUD：WriteDisplayName/Number/Label(untracked)、WriteRemoval(ForgetAllData)、ClearData 经 metadata port 落账
// breakpoints: account/topology_metadata.cpp#SimTopologyService::SetDisplayName | account/topology_metadata.cpp#SimTopologyService::UpdateMetadata | account/account_store_adapter.cpp#SimAccountStoreAdapter::WriteDisplayName
// coverage_boundary: 真实 Provider、Caller 权限、SA/IPC、JS/ANI、产品通知
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T02, PreservesCharacterizedBehavior)
{
    {
        MetadataQueryTestFixture fixture;
        ASSERT_TRUE(fixture.Seed(kOriginalAccount, kOriginalIccid, kOriginalSlot, true, u"old"));
        ASSERT_TRUE(fixture.Seed(kNeighborAccount, kNeighborIccid, kNeighborSlot, true, u"neighbor"));
        const auto result = fixture.simTopology_.SetDisplayName({kOriginalSlot}, u"new", kPlan);
        EXPECT_EQ(result, SimAccountMetadataResult::Success);
        ASSERT_EQ(fixture.simMetadata_.simWrites_.size(), 1u);
        EXPECT_EQ(fixture.simMetadata_.simWrites_[0].simPredicateColumn_, "sim_id");
        EXPECT_EQ(fixture.simMetadata_.simWrites_[0].simPredicateValue_, "101");
        EXPECT_EQ(fixture.simMetadata_.simWrites_[0].simField_, "show_name");
        EXPECT_EQ(std::get<std::u16string>(fixture.simMetadata_.simWrites_[0].simValue_), u"new");
        EXPECT_EQ(fixture.simTopology_.ReadAccount(kOriginalAccount)->simDisplayName_, u"new");
        EXPECT_EQ(fixture.simTopology_.ReadAccount(kOriginalAccount, SimAccountReadView::Historical)->simDisplayName_,
            u"new");
        EXPECT_EQ(fixture.simTopology_.ReadAccount(kNeighborAccount)->simDisplayName_, u"neighbor");
        EXPECT_EQ(fixture.simTopology_.PendingMetadataCount(), 0u);
    }
    {
        MetadataQueryTestFixture fixture;
        ASSERT_TRUE(fixture.Seed(kOriginalAccount, kOriginalIccid, kOriginalSlot, true, u"old"));
        fixture.simMetadata_.simRespond_ = [](const auto &) {
            return SimAccountMetadataOutcome {-1, true, SimEffectKnowledge::Rejected};
        };
        EXPECT_EQ(fixture.simTopology_.SetDisplayName({kOriginalSlot}, u"failed", kPlan),
            SimAccountMetadataResult::DatabaseWriteFailed);
        ASSERT_EQ(fixture.simMetadata_.simWrites_.size(), 1u);
        EXPECT_EQ(fixture.simTopology_.ReadAccount(kOriginalAccount)->simDisplayName_, u"old");
        EXPECT_EQ(fixture.simTopology_.PendingMetadataCount(), 0u);
    }
    {
        // CD-05 写后错误原子化：稀疏 101 仅 Current 无 Historical，Provider 已写
        // 但 Historical 无法接纳。整体回滚，不得留下 Current 半写（不复刻 Legacy
        // 先写 Current 再越界返回 ARRAY_OUT_OF_BOUNDS 的部分效果）。
        MetadataQueryTestFixture fixture;
        ASSERT_TRUE(fixture.Seed(kOriginalAccount, kOriginalIccid, kOriginalSlot, true, u"old", false));
        const auto result = fixture.simTopology_.SetDisplayName({kOriginalSlot}, u"current-only", kPlan);
        EXPECT_EQ(result, SimAccountMetadataResult::HistoricalMissing);
        EXPECT_FALSE(fixture.simTopology_.ReadAccount(kOriginalAccount, SimAccountReadView::Historical));
        EXPECT_EQ(fixture.simTopology_.ReadAccount(kOriginalAccount)->simDisplayName_, u"old");
        EXPECT_EQ(fixture.simTopology_.PendingMetadataCount(), 0u);
        ASSERT_EQ(fixture.simMetadata_.simWrites_.size(), 1u);
    }
    {
        MetadataQueryTestFixture fixture;
        ASSERT_TRUE(fixture.Seed(kOriginalAccount, kOriginalIccid, kOriginalSlot, true, u"old"));
        fixture.simMetadata_.simRespond_ = [](const auto &) {
            return SimAccountMetadataOutcome {0, true, SimEffectKnowledge::Unknown};
        };
        EXPECT_EQ(fixture.simTopology_.SetDisplayName({kOriginalSlot}, u"unknown", kPlan),
            SimAccountMetadataResult::DatabaseWriteFailed);
        EXPECT_EQ(fixture.simTopology_.ReadAccount(kOriginalAccount)->simDisplayName_, u"old");
        EXPECT_EQ(fixture.simTopology_.PendingMetadataCount(), 1u);
    }
    {
        MetadataQueryTestFixture fixture;
        ASSERT_TRUE(fixture.Seed(kOriginalAccount, kOriginalIccid, kOriginalSlot, true, u"old"));
        EXPECT_EQ(fixture.simTopology_.SetSimLabel(kOriginalIccid, 11, kPlan), SimAccountMetadataResult::InvalidLabel);
        EXPECT_EQ(fixture.simTopology_.SetSimLabel("missing", 3, kPlan), SimAccountMetadataResult::NoAccount);
        EXPECT_TRUE(fixture.simMetadata_.simWrites_.empty());
        EXPECT_EQ(fixture.simTopology_.SetSimLabel(kOriginalIccid, 3, kPlan), SimAccountMetadataResult::Success);
        ASSERT_EQ(fixture.simMetadata_.simWrites_.size(), 1u);
        EXPECT_EQ(fixture.simMetadata_.simWrites_[0].simPredicateColumn_, "icc_id");
        EXPECT_EQ(fixture.simMetadata_.simWrites_[0].simPredicateValue_, kOriginalIccid);
        EXPECT_EQ(fixture.simMetadata_.simWrites_[0].simField_, "sim_label_index");
        EXPECT_EQ(std::get<int32_t>(fixture.simMetadata_.simWrites_[0].simValue_), 3);
        EXPECT_EQ(fixture.simTopology_.ReadAccount(kOriginalAccount)->simLegacyLabel_, 3);
    }
    {
        // Store CRUD：SetShowName/SetShowNumber/SetSimLabelIndex 的未跟踪单列写、
        // ForgetAllData 解绑与 ClearData Delete 边界均经 metadata port 逐字段落账。
        MetadataQueryTestFixture fixture;
        ASSERT_TRUE(fixture.Seed(kOriginalAccount, kOriginalIccid, kOriginalSlot, true, u"old"));

        EXPECT_EQ(fixture.simStore_.WriteDisplayName(SimAccountNamePatch {kOriginalAccount, u"raw"}).simLegacyResult_, 1);
        ASSERT_EQ(fixture.simMetadata_.simUntrackedWrites_.size(), 1u);
        EXPECT_EQ(fixture.simMetadata_.simUntrackedWrites_[0].simPredicateColumn_, "sim_id");
        EXPECT_EQ(fixture.simMetadata_.simUntrackedWrites_[0].simPredicateValue_, "101");
        EXPECT_EQ(fixture.simMetadata_.simUntrackedWrites_[0].simField_, "show_name");
        EXPECT_EQ(std::get<std::u16string>(fixture.simMetadata_.simUntrackedWrites_[0].simValue_), u"raw");

        EXPECT_EQ(fixture.simStore_.WriteDisplayNumber(SimAccountNumberPatch {kOriginalAccount, u"100"}).simLegacyResult_, 1);
        ASSERT_EQ(fixture.simMetadata_.simUntrackedWrites_.size(), 2u);
        EXPECT_EQ(fixture.simMetadata_.simUntrackedWrites_[1].simField_, "phone_number");

        EXPECT_EQ(fixture.simStore_.WriteLabel(SimAccountLabelPatch {kOriginalAccount, 3, kOriginalIccid}).simLegacyResult_, 1);
        ASSERT_EQ(fixture.simMetadata_.simUntrackedWrites_.size(), 3u);
        EXPECT_EQ(fixture.simMetadata_.simUntrackedWrites_[2].simPredicateColumn_, "icc_id");
        EXPECT_EQ(fixture.simMetadata_.simUntrackedWrites_[2].simField_, "sim_label_index");
        EXPECT_EQ(std::get<int32_t>(fixture.simMetadata_.simUntrackedWrites_[2].simValue_), 3);

        const SimAccountRemovalPatch removal {kOriginalAccount, std::make_optional<int32_t>(-1),
            std::make_optional<bool>(true)};
        EXPECT_EQ(fixture.simStore_.WriteRemoval(removal).simLegacyResult_, 1);
        ASSERT_EQ(fixture.simMetadata_.simRemovalWrites_.size(), 1u);
        EXPECT_EQ(fixture.simMetadata_.simRemovalWrites_[0].simSubscription_.simLegacySimId_, 101);
        EXPECT_EQ(*fixture.simMetadata_.simRemovalWrites_[0].simLegacyLabel_, -1);

        EXPECT_EQ(fixture.simStore_.ClearData().simLegacyResult_, 1);
        EXPECT_EQ(fixture.simMetadata_.simClearCount_, 1);

        EXPECT_EQ(fixture.simStore_.WriteRemovalAll().simLegacyResult_, 1);
        EXPECT_EQ(fixture.simMetadata_.simRemovalAllCount_, 1);
    }
}
} // namespace OHOS::Telephony::MultiSim::Test
