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

/** @file Exercises Account field effects through real store, topology and completion paths on Host. */

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "../account/compatibility/account_test_driver.h"
#include "account/number/set_show_number_use_case.h"
#include "infrastructure/compatibility/api/legacy_sim_facade.h"
#include "infrastructure/compatibility/events/legacy_completion.h"
#include "telephony_errors.h"

namespace OHOS::Telephony::MultiSim::Test {
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T02.MissingIdentityPrecedesNameStoreCapability
// business: 改名目标的身份检查先于资料存储能力
// preconditions: 已装配槽位，发现端口不提供资料写入能力
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::SetDisplayName
// production_source: account/topology_metadata.cpp
// call_chain: SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore
// assertions: 身份缺失返回 NoAccount，身份恢复后返回数据库写失败，两次均不写资料
// breakpoints: account/topology_metadata.cpp#SimTopologyService::SetDisplayName
// coverage_boundary: 不涉及卡态、权限和产品数据库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T02, MissingIdentityPrecedesNameStoreCapability)
{
    TopologyDiscoveryTestFixture fixture;
    auto &topology = fixture.simTopology_;
    const SimCompletionPlan plan {SimInternalCompletionRoute {{1}}, false};
    EXPECT_EQ(topology.SetDisplayName({{1}}, u"absent", plan), SimAccountMetadataResult::NoAccount);
    EXPECT_EQ(topology.SetSimLabel("absent", 1, plan), SimAccountMetadataResult::DatabaseWriteFailed);
    ASSERT_TRUE(topology.DiscoverAccount(Discovery(1, 1, "recovered")).simBindingAccepted_);
    EXPECT_EQ(topology.SetDisplayName({{1}}, u"present", plan), SimAccountMetadataResult::DatabaseWriteFailed);
    EXPECT_EQ(topology.PendingMetadataCount(), 0u);
    EXPECT_EQ(fixture.simAccountStore_.simOtherWrites_, 0u);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetAccountCompatibility.ConfirmedNameWriteWithoutHistoricalEntry
// business: 历史记录真缺行时核对改名的部分写入
// preconditions: 两槽有独立账户，本槽只绑定 Current，邻槽有两份视图
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::SetDisplayName
// production_source: account/topology_metadata.cpp
// call_chain: SimTopologyService::SetDisplayName → SimAccountStoreAdapter::WriteDisplayName → SimTopologyService::AcceptMetadata
// test_doubles: FakeAccountTable → SimAccountStore / SimAccountMetadataProviderPort
// assertions: 对照连续两次改名和拒写后的返回、存储行、两视图和邻槽，单独断言历史缺行错误
// breakpoints: account/topology_metadata.cpp#SimTopologyService::SetDisplayName | account/topology_metadata.cpp#SimTopologyService::AcceptMetadata
// coverage_boundary: 不把两视图齐全的稀疏账户当作历史缺行
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetAccountCompatibility, ConfirmedNameWriteWithoutHistoricalEntry)
{
    AccountTestDriver<> driver(101);
    ASSERT_TRUE(driver.InsertCard(SimGuard::NEIGHBOR_SLOT, SimGuard::g_simNeighborCard));
    ASSERT_TRUE(driver.AcceptCardWithoutHistorical(SimGuard::OBSERVED_SLOT, SimGuard::g_simFirstCard));
    SimGuard::ExerciseAccountMetadataCompatibility(SimGuard::BehaviorSide::Target, driver,
        SimGuard::g_simHistoricalMissingMetadata, SimGuard::BehaviorStatus::DecisionOpen,
        SimGuard::HISTORICAL_MISSING_INPUTS);
    EXPECT_EQ(driver.ReadStoredName(SimGuard::g_simFirstCard), "beta");
    EXPECT_EQ(driver.ReadCurrentName(SimGuard::OBSERVED_SLOT), "beta");
    EXPECT_EQ(driver.ReadHistoricalName(SimGuard::g_simFirstCard), "unavailable");
    EXPECT_EQ(driver.ReadCurrentName(SimGuard::NEIGHBOR_SLOT), "neighbor name");
    EXPECT_EQ(driver.WriteName(SimGuard::OBSERVED_SLOT, "retry"), "historical-missing") << "HISTORICAL_ERROR_LOST";
}

namespace {
/** @brief Records each one-column update and exposes committed values to subsequent loads. */
class FakeMetadataTable final : public FakeAccountTable {
public:
    using FakeAccountTable::FakeAccountTable;

    /**
     * @brief Captures the operation and applies only confirmed writes to the observed sparse row.
     * @see SimAccountMetadataProviderPort::UpdateAccountField
     */
    SimAccountMetadataOutcome UpdateAccountField(const SimAccountMetadataOperation &operation, std::string_view uri,
        std::string_view selector, const std::string &predicate, std::string_view field,
        const SimAccountMetadataValue &value) override
    {
        simWrites_.push_back(operation);
        EXPECT_EQ(uri, "datashare:///com.ohos.simability/sim/sim_info");
        EXPECT_EQ(operation.simSubscription_.simLegacySimId_, 101);
        const bool label = operation.simField_ == SimAccountMetadataField::Label;
        EXPECT_EQ(selector, label ? "icc_id" : "sim_id");
        EXPECT_EQ(predicate, label ? SimGuard::g_simFirstCard.simIccid_ : "101");
        if (simOutcome_.simEffect_ != SimEffectKnowledge::ConfirmedApplied) {
            return simOutcome_;
        }
        if (label) {
            EXPECT_EQ(field, "sim_label_index");
            const auto *index = std::get_if<int32_t>(&value);
            EXPECT_NE(index, nullptr);
            if (index) {
                simLabel_ = *index;
            }
        } else if (operation.simField_ == SimAccountMetadataField::DisplayNumber) {
            EXPECT_EQ(field, "phone_number");
            const auto *number = std::get_if<std::u16string>(&value);
            EXPECT_NE(number, nullptr);
            if (number) {
                simNumber_ = *number;
            }
        } else {
            EXPECT_EQ(operation.simField_, SimAccountMetadataField::DisplayName);
            const auto result = FakeAccountTable::UpdateAccountField(operation, uri, selector, predicate, field, value);
            EXPECT_EQ(result.simEffect_, SimEffectKnowledge::ConfirmedApplied);
        }
        return simOutcome_;
    }

    /**
     * @brief Includes committed number and label columns in reloads of the observed account.
     * @see SimAccountStore::LoadAccounts
     */
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) override
    {
        auto loaded = FakeAccountTable::LoadAccounts(request);
        for (auto &row : loaded.simRows_) {
            if (row.simSubscription_.simLegacySimId_ == 101) {
                row.simNumber_ = simNumber_;
                if (simLabel_) {
                    row.simLegacyLabel_ = simLabel_;
                }
            }
        }
        return loaded;
    }

    SimAccountMetadataOutcome simOutcome_ {0, true, SimEffectKnowledge::ConfirmedApplied};
    std::vector<SimAccountMetadataOperation> simWrites_;
    std::u16string simNumber_;
    std::optional<int32_t> simLabel_;
};

/** @brief Records the notification count at each callback so reversed delivery is observable. */
class RecordingMetadataHost final : public SimLegacyPrimaryHostPort, public SimLegacyOutputPort {
public:
    /** @brief Callback token, result and number of notifications already delivered. */
    struct Callback {
        uint64_t simToken_;
        int32_t simResult_;
        unsigned simNotifications_;
    };

    /** @brief Admits the controlled system caller. */
    bool IsSystemCaller(SimLegacyCallerRef) override { return true; }
    /** @brief Allows the controlled caller to change state. */
    bool CanSetTelephonyState(SimLegacyCallerRef) override { return true; }
    /** @brief Exposes the observed slot to the name entry. */
    bool SupportsPrimarySlot(SimSlotId slot) override { return slot.simLegacySlotId_ == SimGuard::OBSERVED_SLOT; }

    /**
     * @brief Maps the exercised categories to the original telephony error codes.
     * @see SimLegacyPrimaryHostPort::PrimaryError
     */
    int32_t PrimaryError(SimLegacyPrimaryError error) const override
    {
        switch (error) {
            case SimLegacyPrimaryError::NoCard: return TELEPHONY_ERR_NO_SIM_CARD;
            case SimLegacyPrimaryError::InvalidArgument: return TELEPHONY_ERR_ARGUMENT_INVALID;
            case SimLegacyPrimaryError::HistoricalMissing: return TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS;
            case SimLegacyPrimaryError::DatabaseWriteFailed: return TELEPHONY_ERR_DATABASE_WRITE_FAIL;
            default: return TELEPHONY_ERR_FAIL;
        }
    }

    /** @brief Counts each actual notification. */
    void NotifyOriginalAccountChanged() override { ++simNotifications_; }
    /** @brief Captures the notification count before returning to the caller. */
    void TransferOriginalShowNumberResult(SimCompletionId completion, int32_t result) override
    {
        simCallbacks_.push_back({completion.simValue_, result, simNotifications_});
    }
    /** @brief Rejects unexpected fallback delivery. */
    void DeliverOriginalInt(const SimCompletionRoute &, int32_t) override { ADD_FAILURE() << "Unexpected route"; }

    unsigned simNotifications_ {0};
    std::vector<Callback> simCallbacks_;
};

/** @brief Holds submitted card writes for explicit delivery, duplication and late evidence. */
class RecordingMetadataRuntime final : public SimShowNumberRuntimePort {
public:
    /** @brief Supplies an empty cache for the captured session. */
    std::optional<SimCardNumberView> ReadMsisdnCache(const SimSessionRef &session) const override
    {
        return SimCardNumberView {session, u"", u""};
    }
    /** @brief Keeps the exact submitted step and session for later delivery. */
    void WriteMsisdn(const SimMsisdnWriteRequest &request) override { simRequests_.push_back(request); }

    std::vector<SimMsisdnWriteRequest> simRequests_;
};

/** @brief Exercises the real Account owner with a controlled physical presence predicate and original completion. */
class MetadataTestFixture final : public AccountTestDriver<FakeMetadataTable> {
public:
    /** @brief Starts account allocation at 101 and borrows ports owned by this fixture. */
    MetadataTestFixture() : AccountTestDriver(101) {}
    MetadataTestFixture(const MetadataTestFixture &) = delete;
    MetadataTestFixture &operator=(const MetadataTestFixture &) = delete;
    MetadataTestFixture(MetadataTestFixture &&) = delete;
    MetadataTestFixture &operator=(MetadataTestFixture &&) = delete;
    using AccountTestDriver::simTable_;
    using AccountTestDriver::simTopology_;

    /**
     * @brief Sends a name through synchronous completion and captures the Account result before error mapping.
     * @param[in] name Requested name borrowed until return.
     * @param[in] present Physical card presence independent of account discovery.
     * @return Legacy host result.
     */
    int32_t SetName(const std::u16string &name, bool present = true)
    {
        simAcceptance_.reset();
        const SimSlotId slot {SimGuard::OBSERVED_SLOT};
        return SimLegacyFacade::SetShowName(slot, {1}, simCatalog_, simHost_, simCompletion_,
            [present](SimSlotId) { return present; }, [&](const SimCompletionPlan &plan) {
                simAcceptance_ = simTopology_.SetDisplayName({slot}, name, plan);
                return *simAcceptance_;
            });
    }

    /**
     * @brief Submits a label through the original completion path.
     * @param[in] iccid Card identity borrowed until return.
     * @param[in] label Legacy index supplied by the caller.
     * @return Mapped host result after synchronous completion.
     */
    int32_t SetLabel(const std::string &iccid, int32_t label)
    {
        return SimLegacyFacade::SetSimLabelIndexByIccId(simHost_, simCompletion_, [&](const SimCompletionPlan &plan) {
            return simTopology_.SetSimLabel(iccid, label, plan);
        });
    }

    /**
     * @brief Starts an independent number request.
     * @param[in] token Callback identity retained until completion.
     * @param[in] number Number copied into the pending request.
     */
    void StartNumber(uint64_t token, const std::u16string &number)
    {
        simNumbers_.StartAtExecutionPoint({{{SimGuard::OBSERVED_SLOT}}, number,
            {SimCallbackCompletionRoute {{token}}, true}}, SimLegacyFacade::NumberErrors(simHost_));
    }

    /** @brief Confirms the last card write twice to check that only one store call and callback reach the host. */
    void ConfirmNumberTwice()
    {
        ASSERT_FALSE(simRuntime_.simRequests_.empty());
        const auto &request = simRuntime_.simRequests_.back();
        const SimMsisdnWriteResult result {request.simStep_, request.simSession_, SimEffectKnowledge::ConfirmedApplied,
            true};
        simNumbers_.AcceptMsisdnResult(result);
        simNumbers_.AcceptMsisdnResult(result);
    }

    std::optional<SimAccountMetadataResult> simAcceptance_;
    RecordingMetadataHost simHost_;
    RecordingMetadataRuntime simRuntime_;
    RecordingLegacyIntCompletionPort simFallback_;
    SimLegacyCompletion simCompletion_ {simFallback_, &simHost_, &simHost_};
    SimSetShowNumberUseCase simNumbers_ {simTopology_, simRuntime_, simCompletion_, SimRuntimeEpoch {5, 9}};
};
} // namespace


// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T02.PreservesCharacterizedBehavior
// business: 改名区分无卡、身份未读和恢复后的稀疏账户
// preconditions: 同槽先无卡，再模拟有卡未绑定，随后发现两张卡并重载
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::SetDisplayName
// production_source: account/topology_metadata.cpp
// call_chain: SimTopologyService::SetDisplayName → SimAccountStoreAdapter::WriteDisplayName → SimTopologyService::SettleMetadataWrite → SimLegacyCompletion::CompleteLegacyInt
// test_doubles: FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort
// assertions: 未解析身份零写零通知，恢复后只按 101 更新一列，重复请求各通知一次，邻槽不变
// breakpoints: account/topology_metadata.cpp#SimTopologyService::SetDisplayName | account/topology_metadata.cpp#SimTopologyService::SettleMetadataWrite
// coverage_boundary: 控制物理卡态与 Provider 回执，不验证产品装配、权限或 IPC
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T02, PreservesCharacterizedBehavior)
{
    MetadataTestFixture driver;
    EXPECT_EQ(driver.SetName(u"no card", false), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_FALSE(driver.simAcceptance_);
    EXPECT_NE(driver.SetName(u"no identity"), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(driver.simAcceptance_, SimAccountMetadataResult::NoAccount);
    EXPECT_TRUE(driver.simTable_.simWrites_.empty());
    EXPECT_EQ(driver.simHost_.simNotifications_, 0u);
    EXPECT_EQ(driver.simTopology_.PendingMetadataCount(), 0u);
    EXPECT_FALSE(driver.simTopology_.ReadAccountAtSlot({{1}}));

    ASSERT_TRUE(driver.InsertCard(1, SimGuard::g_simFirstCard));
    ASSERT_TRUE(driver.InsertCard(0, SimGuard::g_simNeighborCard));
    ASSERT_TRUE(driver.ReloadViews());
    const auto neighbor = driver.ReadStored(SimGuard::g_simNeighborCard);
    const auto original = driver.ReadStored(SimGuard::g_simFirstCard);
    for (unsigned attempt = 1; attempt <= 2; ++attempt) {
        driver.simTable_.simOutcome_.simLegacyResult_ = attempt - 1;
        EXPECT_EQ(driver.SetName(u"alpha"), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(driver.simAcceptance_, SimAccountMetadataResult::Success);
        ASSERT_EQ(driver.simTable_.simWrites_.size(), attempt);
        EXPECT_EQ(driver.simTable_.simWrites_.back().simField_, SimAccountMetadataField::DisplayName);
        EXPECT_EQ(driver.simHost_.simNotifications_, attempt);
        EXPECT_EQ(driver.ReadStoredName(SimGuard::g_simFirstCard), "alpha");
        EXPECT_EQ(driver.ReadCurrentName(1), "alpha");
        EXPECT_EQ(driver.ReadHistoricalName(SimGuard::g_simFirstCard), "alpha");
        EXPECT_EQ(driver.ReadStored(SimGuard::g_simFirstCard), original);
        EXPECT_EQ(driver.ReadStored(SimGuard::g_simNeighborCard), neighbor);
        EXPECT_EQ(driver.ReadStoredName(SimGuard::g_simNeighborCard), "");
        EXPECT_EQ(driver.ReadCurrentName(0), "");
        EXPECT_EQ(driver.ReadHistoricalName(SimGuard::g_simNeighborCard), "");
    }
    ASSERT_TRUE(driver.ReloadViews());
    EXPECT_EQ(driver.ReadCurrentName(1), "alpha");
    EXPECT_EQ(driver.ReadHistoricalName(SimGuard::g_simFirstCard), "alpha");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T02.ZeroRowsAndRejectedNamePreserveEveryView
// business: 区分返回零与实际未写行
// preconditions: 账户已在两视图，第一次写入确定成功，随后零行未改和拒绝写入
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::SetDisplayName
// production_source: account/topology_metadata.cpp
// call_chain: SimTopologyService::SetDisplayName → SimAccountStoreAdapter::WriteDisplayName → SimTopologyService::SettleMetadataWrite → SimLegacyCompletion::CompleteLegacyInt
// test_doubles: FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort
// assertions: 每次调用只有一个 Update，失败不更新行和缓存，不追加通知，重载保持原名称
// breakpoints: account/topology_metadata.cpp#SimTopologyService::SetDisplayName | account/topology_metadata.cpp#SimTopologyService::SettleMetadataWrite
// coverage_boundary: 控制物理卡态与 Provider 回执，不验证产品装配、权限或 IPC
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T02, ZeroRowsAndRejectedNamePreserveEveryView)
{
    MetadataTestFixture driver;
    ASSERT_TRUE(driver.InsertCard(1, SimGuard::g_simFirstCard));
    ASSERT_EQ(driver.SetName(u"before"), TELEPHONY_ERR_SUCCESS);
    driver.simTable_.simOutcome_ = {0, true, SimEffectKnowledge::ConfirmedNotApplied};
    EXPECT_EQ(driver.SetName(u"zero"), TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    EXPECT_EQ(driver.simTable_.simWrites_.size(), 2u);
    EXPECT_EQ(driver.ReadCurrentName(1), "before");
    EXPECT_EQ(driver.ReadHistoricalName(SimGuard::g_simFirstCard), "before");
    driver.simTable_.simOutcome_ = {-1, true, SimEffectKnowledge::Rejected};
    EXPECT_EQ(driver.SetName(u"rejected"), TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    EXPECT_EQ(driver.simTable_.simWrites_.size(), 3u);
    EXPECT_EQ(driver.ReadStoredName(SimGuard::g_simFirstCard), "before");
    EXPECT_EQ(driver.ReadCurrentName(1), "before");
    EXPECT_EQ(driver.ReadHistoricalName(SimGuard::g_simFirstCard), "before");
    EXPECT_EQ(driver.simHost_.simNotifications_, 1u);
    EXPECT_EQ(driver.simTopology_.PendingMetadataCount(), 0u);
    ASSERT_TRUE(driver.ReloadViews());
    EXPECT_EQ(driver.ReadCurrentName(1), "before");
    EXPECT_EQ(driver.ReadHistoricalName(SimGuard::g_simFirstCard), "before");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T02.MissingHistoryKeepsNameAndSuppressesNotification
// business: 改名部分成功后的错误和显式重试
// preconditions: 本槽只有 Current，邻槽两视图均存在
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::SetDisplayName
// production_source: account/topology_metadata.cpp
// call_chain: SimTopologyService::SetDisplayName → SimAccountStoreAdapter::WriteDisplayName → SimTopologyService::SettleMetadataWrite → SimLegacyCompletion::CompleteLegacyInt
// test_doubles: FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort
// assertions: 每次独立写入均保留 Current 和行，返回越界，不补历史行，不通知，不重放
// breakpoints: account/topology_metadata.cpp#SimTopologyService::SetDisplayName | account/topology_metadata.cpp#SimTopologyService::SettleMetadataWrite
// coverage_boundary: 控制物理卡态与 Provider 回执，不验证产品装配、权限或 IPC
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T02, MissingHistoryKeepsNameAndSuppressesNotification)
{
    MetadataTestFixture driver;
    ASSERT_TRUE(driver.AcceptCardWithoutHistorical(1, SimGuard::g_simFirstCard));
    ASSERT_TRUE(driver.InsertCard(0, SimGuard::g_simNeighborCard));
    for (unsigned attempt = 1; attempt <= 2; ++attempt) {
        EXPECT_EQ(driver.SetName(u"partial"), TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS);
        EXPECT_EQ(driver.simAcceptance_, SimAccountMetadataResult::HistoricalMissing);
        ASSERT_EQ(driver.simTable_.simWrites_.size(), attempt);
        EXPECT_EQ(driver.simHost_.simNotifications_, 0u);
        EXPECT_EQ(driver.ReadStoredName(SimGuard::g_simFirstCard), "partial");
        EXPECT_EQ(driver.ReadCurrentName(1), "partial");
        EXPECT_EQ(driver.ReadHistoricalName(SimGuard::g_simFirstCard), "unavailable");
        EXPECT_EQ(driver.ReadCurrentName(0), "");
        EXPECT_EQ(driver.ReadStoredName(SimGuard::g_simNeighborCard), "");
        EXPECT_EQ(driver.simTopology_.PendingMetadataCount(), 0u);
    }
    EXPECT_FALSE(driver.simTable_.simWrites_.front() == driver.simTable_.simWrites_.back());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T02.LabelUsesOnlyIccidAndZeroResult
// business: 标签只按 ICCID 单列更新
// preconditions: 稀疏账户和邻账户均可读，标签分别收到零和正数回执
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::SetSimLabel
// production_source: account/topology_metadata.cpp
// call_chain: SimTopologyService::SetSimLabel → SimAccountStoreAdapter::WriteLabel → SimTopologyService::SettleMetadataWrite → SimLegacyCompletion::CompleteLegacyInt
// test_doubles: FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort
// assertions: 无效输入无写，零回执更新两视图并通知，正数保留已写行但不接纳缓存和通知
// breakpoints: account/topology_metadata.cpp#SimTopologyService::SetSimLabel | account/topology_metadata.cpp#SimTopologyService::SettleMetadataWrite
// coverage_boundary: 控制物理卡态与 Provider 回执，不验证产品装配、权限或 IPC
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T02, LabelUsesOnlyIccidAndZeroResult)
{
    MetadataTestFixture driver;
    ASSERT_TRUE(driver.InsertCard(1, SimGuard::g_simFirstCard));
    ASSERT_TRUE(driver.InsertCard(0, SimGuard::g_simNeighborCard));
    const auto &iccid = SimGuard::g_simFirstCard.simIccid_;
    const auto neighbor = driver.ReadStored(SimGuard::g_simNeighborCard);
    EXPECT_EQ(driver.SetLabel(iccid, 0), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_EQ(driver.SetLabel(iccid, 11), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_EQ(driver.SetLabel("unknown", 1), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_TRUE(driver.simTable_.simWrites_.empty());
    EXPECT_EQ(driver.SetLabel(iccid, 1), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(driver.simTable_.simLabel_, 1);
    ASSERT_FALSE(driver.simTable_.simWrites_.empty());
    EXPECT_EQ(driver.simTable_.simWrites_.front().simField_, SimAccountMetadataField::Label);
    EXPECT_EQ(driver.simTable_.simWrites_.size(), 1u);
    EXPECT_EQ(driver.simHost_.simNotifications_, 1u);
    driver.simTable_.simOutcome_.simLegacyResult_ = 1;
    EXPECT_EQ(driver.SetLabel(iccid, 10), TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    EXPECT_EQ(driver.simTable_.simLabel_, 10);
    EXPECT_EQ(driver.simTable_.simWrites_.size(), 2u);
    EXPECT_EQ(driver.simHost_.simNotifications_, 1u);
    for (auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        const auto account = driver.simTopology_.ReadAccount({101}, view);
        ASSERT_TRUE(account);
        EXPECT_EQ(account->simLegacyLabel_, 1);
        EXPECT_TRUE(account->simDisplayName_.empty());
        EXPECT_TRUE(account->simDisplayNumber_.empty());
    }
    EXPECT_EQ(driver.ReadStored(SimGuard::g_simNeighborCard), neighbor);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T02.SparseNumberNotifiesBeforeOneCallback
// business: 稀疏账户写卡成功后单列写号并完成一次
// preconditions: 两张卡已绑定，101 账户两个视图均存在
// level: service_integration
// entry_type: direct_service
// production_entry: SimSetShowNumberUseCase::StartAtExecutionPoint
// production_source: account/number/set_show_number_use_case.cpp
// call_chain: SimSetShowNumberUseCase::StartAtExecutionPoint → SimSetShowNumberUseCase::AcceptMsisdnResult → SimTopologyService::AcceptNumberAfterCardWrite → SimAccountStoreAdapter::WriteDisplayNumber → SimLegacyCompletion::CompleteShowNumber
// test_doubles: FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort，RecordingMetadataRuntime → SimShowNumberRuntimePort
// assertions: 卡回执前零写，确认后按 101 写入号码，先通知后回调，重复回执无副作用，重载隔离邻槽
// breakpoints: account/number/set_show_number_use_case.cpp#SimSetShowNumberUseCase::StartAtExecutionPoint | account/topology_metadata.cpp#SimTopologyService::SettleMetadataWrite
// coverage_boundary: 只注入卡侧回执，不验证真实卡协议及 IPC 传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T02, SparseNumberNotifiesBeforeOneCallback)
{
    MetadataTestFixture driver;
    ASSERT_TRUE(driver.InsertCard(1, SimGuard::g_simFirstCard));
    ASSERT_TRUE(driver.InsertCard(0, SimGuard::g_simNeighborCard));
    driver.StartNumber(31, u"121");
    ASSERT_EQ(driver.simRuntime_.simRequests_.size(), 1u);
    EXPECT_EQ(driver.simRuntime_.simRequests_.front().simNumber_, u"121");
    EXPECT_TRUE(driver.simTable_.simWrites_.empty());
    EXPECT_TRUE(driver.simHost_.simCallbacks_.empty());
    EXPECT_EQ(driver.simHost_.simNotifications_, 0u);
    driver.simTable_.simOutcome_.simLegacyResult_ = 1;
    driver.ConfirmNumberTwice();
    ASSERT_EQ(driver.simTable_.simWrites_.size(), 1u);
    EXPECT_EQ(driver.simTable_.simWrites_.front().simField_, SimAccountMetadataField::DisplayNumber);
    EXPECT_EQ(driver.simTable_.simNumber_, u"121");
    ASSERT_EQ(driver.simHost_.simCallbacks_.size(), 1u);
    const auto &callback = driver.simHost_.simCallbacks_.front();
    EXPECT_EQ(callback.simToken_, 31u);
    EXPECT_EQ(callback.simResult_, TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(callback.simNotifications_, 1u);
    EXPECT_EQ(driver.simHost_.simNotifications_, 1u);
    for (auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        const auto account = driver.simTopology_.ReadAccount({101}, view);
        ASSERT_TRUE(account);
        EXPECT_EQ(account->simDisplayNumber_, u"121");
        EXPECT_TRUE(account->simDisplayName_.empty());
        const auto neighbor = driver.simTopology_.ReadAccount({102}, view);
        ASSERT_TRUE(neighbor);
        EXPECT_TRUE(neighbor->simDisplayNumber_.empty());
    }
    ASSERT_TRUE(driver.ReloadViews());
    const auto current = driver.simTopology_.ReadAccountAtSlot({{1}});
    ASSERT_TRUE(current);
    EXPECT_EQ(current->simDisplayNumber_, u"121");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T02.MissingNumberHistoryRetainsEachPartialWrite
// business: 历史号码缺行保留写卡和库的效果
// preconditions: 本槽只有 Current，第二次由用户主动重试
// level: service_integration
// entry_type: direct_service
// production_entry: SimSetShowNumberUseCase::StartAtExecutionPoint
// production_source: account/number/set_show_number_use_case.cpp
// call_chain: SimSetShowNumberUseCase::StartAtExecutionPoint → SimSetShowNumberUseCase::AcceptMsisdnResult → SimTopologyService::AcceptNumberAfterCardWrite → SimAccountStoreAdapter::WriteDisplayNumber → SimLegacyCompletion::CompleteShowNumber
// test_doubles: FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort，RecordingMetadataRuntime → SimShowNumberRuntimePort
// assertions: 每个新请求各写卡、写库和回调一次，回调越界，Current 保留号码，历史无行，无通知
// breakpoints: account/number/set_show_number_use_case.cpp#SimSetShowNumberUseCase::StartAtExecutionPoint | account/topology_metadata.cpp#SimTopologyService::SettleMetadataWrite
// coverage_boundary: 只注入卡侧回执，不验证真实卡协议及 IPC 传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T02, MissingNumberHistoryRetainsEachPartialWrite)
{
    MetadataTestFixture driver;
    ASSERT_TRUE(driver.AcceptCardWithoutHistorical(1, SimGuard::g_simFirstCard));
    ASSERT_TRUE(driver.InsertCard(0, SimGuard::g_simNeighborCard));
    for (unsigned attempt = 1; attempt <= 2; ++attempt) {
        const std::u16string number = attempt == 1 ? u"121" : u"122";
        driver.StartNumber(attempt, number);
        ASSERT_EQ(driver.simRuntime_.simRequests_.size(), attempt);
        EXPECT_EQ(driver.simRuntime_.simRequests_.back().simNumber_, number);
        EXPECT_EQ(driver.simTable_.simWrites_.size(), attempt - 1);
        driver.ConfirmNumberTwice();
        ASSERT_EQ(driver.simTable_.simWrites_.size(), attempt);
        EXPECT_EQ(driver.simTable_.simNumber_, number);
        ASSERT_EQ(driver.simHost_.simCallbacks_.size(), attempt);
        const auto &callback = driver.simHost_.simCallbacks_.back();
        EXPECT_EQ(callback.simToken_, attempt);
        EXPECT_EQ(callback.simResult_, TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS);
        EXPECT_EQ(callback.simNotifications_, 0u);
        EXPECT_EQ(driver.simHost_.simNotifications_, 0u);
        const auto current = driver.simTopology_.ReadAccountAtSlot({{1}});
        ASSERT_TRUE(current);
        EXPECT_EQ(current->simDisplayNumber_, number);
        EXPECT_FALSE(driver.simTopology_.ReadAccount({101}, SimAccountReadView::Historical));
        const auto neighbor = driver.simTopology_.ReadAccountAtSlot({{0}});
        ASSERT_TRUE(neighbor);
        EXPECT_TRUE(neighbor->simDisplayNumber_.empty());
        EXPECT_EQ(driver.simTopology_.PendingMetadataCount(), 0u);
    }
    EXPECT_FALSE(driver.simTable_.simWrites_.front() == driver.simTable_.simWrites_.back());
    const auto &requests = driver.simRuntime_.simRequests_;
    EXPECT_FALSE(requests.front().simStep_ == requests.back().simStep_);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T02.UnknownCardOrRejectedStoreNeverReplaysNumber
// business: 区分未知卡回执和写卡后拒写
// preconditions: 先收到未知效果及晚回，再发起新请求并拒绝数据库写入
// level: service_integration
// entry_type: direct_service
// production_entry: SimSetShowNumberUseCase::StartAtExecutionPoint
// production_source: account/number/set_show_number_use_case.cpp
// call_chain: SimSetShowNumberUseCase::StartAtExecutionPoint → SimSetShowNumberUseCase::AcceptMsisdnResult → SimTopologyService::AcceptNumberAfterCardWrite → SimAccountStoreAdapter::WriteDisplayNumber → SimLegacyCompletion::CompleteShowNumber
// test_doubles: FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort，RecordingMetadataRuntime → SimShowNumberRuntimePort
// assertions: 晚回不补写，拒写不改缓存，每个回调只返回一次且均不通知
// breakpoints: account/number/set_show_number_use_case.cpp#SimSetShowNumberUseCase::StartAtExecutionPoint | account/topology_metadata.cpp#SimTopologyService::SettleMetadataWrite
// coverage_boundary: 只注入卡侧回执，不验证真实卡协议及 IPC 传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T02, UnknownCardOrRejectedStoreNeverReplaysNumber)
{
    MetadataTestFixture driver;
    ASSERT_TRUE(driver.InsertCard(1, SimGuard::g_simFirstCard));
    driver.StartNumber(41, u"121");
    ASSERT_EQ(driver.simRuntime_.simRequests_.size(), 1u);
    const auto first = driver.simRuntime_.simRequests_.front();
    driver.simNumbers_.AcceptMsisdnResult({first.simStep_, first.simSession_, SimEffectKnowledge::Unknown, false});
    driver.simNumbers_.AcceptLateEvidence({first.simStep_, first.simSession_, SimEffectKnowledge::ConfirmedApplied,
        true});
    EXPECT_TRUE(driver.simTable_.simWrites_.empty());
    ASSERT_EQ(driver.simHost_.simCallbacks_.size(), 1u);
    EXPECT_EQ(driver.simHost_.simCallbacks_.front().simToken_, 41u);
    EXPECT_EQ(driver.simHost_.simCallbacks_.front().simResult_, TELEPHONY_ERR_FAIL);
    driver.simTable_.simOutcome_ = {-1, true, SimEffectKnowledge::Rejected};
    driver.StartNumber(42, u"122");
    ASSERT_EQ(driver.simRuntime_.simRequests_.size(), 2u);
    driver.ConfirmNumberTwice();
    EXPECT_EQ(driver.simTable_.simWrites_.size(), 1u);
    EXPECT_TRUE(driver.simTable_.simNumber_.empty());
    ASSERT_EQ(driver.simHost_.simCallbacks_.size(), 2u);
    EXPECT_EQ(driver.simHost_.simCallbacks_.back().simToken_, 42u);
    EXPECT_EQ(driver.simHost_.simCallbacks_.back().simResult_, TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    EXPECT_EQ(driver.simHost_.simNotifications_, 0u);
    for (auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        const auto account = driver.simTopology_.ReadAccount({101}, view);
        ASSERT_TRUE(account);
        EXPECT_TRUE(account->simDisplayNumber_.empty());
    }
}
} // namespace OHOS::Telephony::MultiSim::Test
