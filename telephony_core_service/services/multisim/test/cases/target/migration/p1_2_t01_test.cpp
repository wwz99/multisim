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

/** @file Exercises real Account projection, discovery and Card session invalidation over a versioned Provider. */

#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "../../shared/behavior_trace.h"
#include "../account/compatibility/account_test_driver.h"
#include "../account/discovery/topology_test_ports.h"
#include "account/account_store_adapter.h"
#include "account/discovery/discovery_projection.h"
#include "account/legacy_entry.h"
#include "card/runtime/card_observation_runtime.h"
#include "card/state/session_registry.h"
#include "telephony_errors.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch EPOCH {5, 9};
constexpr SimDiscoveryErrors ERRORS {TELEPHONY_ERR_ARGUMENT_INVALID, TELEPHONY_ERR_DATABASE_WRITE_FAIL};
constexpr SimSlotId NEIGHBOR {1};
constexpr SimSlotId DISPLAY {0};
constexpr SimSlotId SPARSE {17};
constexpr SimSubscriptionId ORIGINAL {101};

/**
 * @brief One synchronous Provider for discovery, display and detection, local to a single test thread.
 * Each successful write advances the image returned with a subsequent account reload.
 */
class FakeProjectionProvider final : public SimAccountStore, public SimDiscoveryProvider {
public:
    /** @brief Look up the stored row, including rows without a position. @see SimAccountStore::MatchAccountByIccid */
    SimAccountIdentityMatch MatchAccountByIccid(const std::string &iccid) override
    {
        simCalls_.push_back("match/" + iccid);
        if (simMatchOverride_) {
            return *simMatchOverride_;
        }
        const auto row = simRows_.find(iccid);
        return {0, true, row == simRows_.end() ? std::nullopt : std::make_optional(row->second)};
    }

    /** @brief Return evidence for this discovery plan. @see SimAccountStore::WriteDiscoveredAccount */
    SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &plan) override
    {
        const auto &fields = plan.simAccountFields_;
        const auto id = plan.simExistingSubscription_.value_or(simNext_);
        simPlans_.push_back(plan);
        if (simWriteResult_ == -1) {
            return {-1, std::nullopt, false, true, SimEffectKnowledge::Rejected,
                SimDiscoveryWriteEvidence {plan.simCall_, 0, plan.Columns()}};
        }
        auto &row = simRows_[fields.simIccid_];
        row.simIccid_ = fields.simIccid_;
        row.simSubscription_ = id;
        row.simLegacyPosition_ = fields.simLegacyPosition_;
        row.simActive_ = fields.simActive_;
        row.simIsEsim_ = fields.simIsEsim_;
        if (fields.simLegacyLabel_) {
            row.simLegacyLabel_ = fields.simLegacyLabel_;
        }
        return {0, id, true, true, SimEffectKnowledge::ConfirmedApplied,
            SimDiscoveryWriteEvidence {plan.simCall_, plan.Columns(), 0}, SimStorePosition {1, ++simVersion_}};
    }

    /** @brief Return the selected view at this write position. @see SimAccountStore::LoadAccounts */
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) override
    {
        const bool historical = request.simView_ == SimAccountReadView::Historical;
        simCalls_.push_back(historical ? "history" : "current");
        SimAccountLoadResult read {request, 0, true, true, {}, {},
            SimAccountLoadImage {request, {1, simVersion_}, ReloadAllFields, true, true}};
        for (const auto &[key, row] : simRows_) {
            if (historical || row.simLegacyPosition_) {
                read.simRows_.push_back(row);
            }
        }
        return read;
    }

    /** @brief Apply only columns requested for this slot. @see SimAccountStore::WriteRemoval */
    SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &patch) override
    {
        simCalls_.push_back("remove");
        for (auto &[key, row] : simRows_) {
            if (row.simLegacyPosition_ == patch.simSlot_) {
                row.simLegacyPosition_.reset();
                row.simActive_ = patch.simActive_.value_or(row.simActive_);
                if (patch.simLegacyLabel_) {
                    row.simLegacyLabel_ = patch.simLegacyLabel_;
                }
            }
        }
        ++simVersion_;
        return {0, true, true};
    }

    /** @brief Preserve raw match fields. @see SimDiscoveryProvider::QueryDetectionByIccid */
    SimDetectionLookup QueryDetectionByIccid(const std::string &iccid) override
    {
        return {simDetectionCompletion_, simAdapter_.MatchAccountByIccid(iccid)};
    }

    /** @brief Keep the exact patch even on a rejected call. @see SimDiscoveryProvider::WriteDetection */
    int32_t WriteDetection(const SimDetectionPatch &patch) override
    {
        simDetections_.push_back(patch);
        if (simWriteResult_ == -1) {
            return -1;
        }
        auto &row = simRows_[patch.simIccid_];
        if (patch.simWrite_ == SimDetectionWrite::INSERT) {
            row.simSubscription_ = simNext_;
            row.simIccid_ = patch.simIccid_;
        }
        if (patch.simLabel_) {
            row.simLegacyLabel_ = patch.simLabel_;
        }
        row.simIsEsim_ = patch.simIsEsim_;
        auto &card = simCards_[patch.simIccid_];
        card.simPhysicalCard_ = patch.simPhysicalCard_;
        card.simSpn_ = patch.simSpn_.value_or(card.simSpn_);
        card.simEfust_ = patch.simEfust_.value_or(card.simEfust_);
        ++simVersion_;
        return simWriteResult_;
    }

    /**
     * @brief Count stored detection records independently of the account table.
     * @return Number of ICCIDs with a detection entry, including an accidentally defaulted record.
     */
    size_t DetectionRowCount() const
    {
        return simCards_.size();
    }

    /** @brief Allow partial data on error. @see SimDiscoveryProvider::ReadDetectedCards */
    int32_t ReadDetectedCards(std::vector<SimDetectedCard> &cards) override
    {
        for (const auto &[key, row] : simRows_) {
            const auto stored = simCards_.find(key);
            auto card = stored == simCards_.end() ? SimDetectedCard {} : stored->second;
            card.simIccid_ = key;
            card.simLabel_ = row.simLegacyLabel_.value_or(-1);
            card.simIsEsim_ = row.simIsEsim_;
            cards.push_back(card);
        }
        return simQueryResult_;
    }

    /** @brief Apply the actual predicate and column mask. @see SimDiscoveryProvider::WriteDisplay */
    int32_t WriteDisplay(const SimDisplayPatch &patch) override
    {
        simCalls_.push_back("display");
        simDisplays_.push_back(patch);
        if (simWriteResult_ == -1) {
            return -1;
        }
        if (patch.simWrite_ == SimDisplayWrite::INSERT) {
            if (!patch.simInsert_ || simInsertResult_ <= 0) {
                return simInsertResult_;
            }
            const auto &fields = patch.simInsert_->simFields_;
            simRows_[fields.simIccid_] = {SimSubscriptionId {simInsertResult_}, fields.simIccid_, std::nullopt,
                {}, {}, fields.simActive_, fields.simLegacyLabel_, std::nullopt, ReloadAllFields, fields.simIsEsim_};
            ++simVersion_;
            return simInsertResult_;
        }
        for (auto &[key, row] : simRows_) {
            if (patch.simWrite_ == SimDisplayWrite::LABEL_EXACT ? key == patch.simIccidPredicate_ :
                key.find(patch.simIccidPredicate_) != std::string::npos) {
                row.simLegacyLabel_ = patch.simLabel_;
            }
        }
        ++simVersion_;
        return simWriteResult_;
    }

    /** @brief Reject unexpected number writes. @see SimAccountStore::WriteDisplayNumber */
    SimAccountStoreWriteResult WriteDisplayNumber(const SimAccountNumberPatch &) override
    {
        return UnexpectedWrite();
    }
    /** @brief Reject unexpected activation writes. @see SimAccountStore::WriteActiveProjection */
    SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &) override
    {
        return UnexpectedWrite();
    }
    /** @brief Reject unexpected name writes. @see SimAccountStore::WriteDisplayName */
    SimAccountStoreWriteResult WriteDisplayName(const SimAccountNamePatch &) override
    {
        return UnexpectedWrite();
    }
    /** @brief Reject indirect label mutations. @see SimAccountStore::WriteLabel */
    SimAccountStoreWriteResult WriteLabel(const SimAccountLabelPatch &) override
    {
        return UnexpectedWrite();
    }

    std::map<std::string, SimAccountStorageRow> simRows_;
    std::vector<SimAccountDiscoveryWritePlan> simPlans_;
    std::vector<SimDetectionPatch> simDetections_;
    std::vector<SimDisplayPatch> simDisplays_;
    std::vector<std::string> simCalls_;
    SimSubscriptionId simNext_ {ORIGINAL};
    int32_t simInsertResult_ {203};
    int32_t simWriteResult_ {0};
    int32_t simQueryResult_ {0};
    std::optional<SimAccountIdentityMatch> simMatchOverride_;
    SimDetectionCompletion simDetectionCompletion_ {SimDetectionCompletion::RETURNED};
    // The adapter borrows this row source and an unused metadata port for the lifetime of the fixture.
    FakeAccountTable simMetadata_ {1};
    SimAccountStoreAdapter simAdapter_ {*this, simMetadata_};

private:
    SimAccountStoreWriteResult UnexpectedWrite()
    {
        ADD_FAILURE() << "Unexpected metadata write";
        return {-1, false, true};
    }
    std::map<std::string, SimDetectedCard> simCards_;
    uint64_t simVersion_ {1};
};

/**
 * @brief Own the test graph, forwarding display refresh to the real Historical owner.
 * Ports outlive their synchronous consumers. Status callbacks are consumed before the fixture leaves scope.
 */
struct ProjectionTestFixture final : public SimDisplayEffects {
    SimSlotCatalog simCatalog_ {{
        {DISPLAY, SimEndpointKind::Physical, 1, SimRadioDomainId {"first"}, SimVisibilityClass::Ordinary, false},
        {NEIGHBOR, SimEndpointKind::Physical, 0, SimRadioDomainId {"other"}, SimVisibilityClass::Ordinary, false},
        {SPARSE, SimEndpointKind::EuiccCapable, {}, {}, SimVisibilityClass::Ordinary, false}}, {3, 2, 2, 3, 2}};
    FakeProjectionProvider simStore_;
    SimTopologyService simTopology_ {simCatalog_, simStore_, EPOCH, [](SimSlotId slot) {
        using Facts = SimLegacyAccountSlotFacts;
        return Facts {Facts::Layout::PhysicalPair, slot == NEIGHBOR ? Facts::Position::Second :
            Facts::Position::First, false, false, false, {}, false, false};
    }};
    SimSessionRegistry simSessions_ {EPOCH};
    SimCardObservationRuntime simCards_ {simCatalog_, simSessions_, simTopology_, EPOCH};
    FakeAssignmentParameterPort simParameters_;
    SimAssignmentStoreAdapter simRoleStore_ {simParameters_};
    RecordingRadioExecutionPort simRadio_;
    RecordingAssignmentOutputPort simOutput_;
    RecordingLegacyIntCompletionPort simCompletion_;
    SimAssignmentService simRoles_ {simCatalog_, simRoleStore_, simRadio_, simOutput_, simTopology_, simCompletion_,
        EPOCH, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches};
    SimDiscoveryProjection simProjection_ {simCatalog_, simStore_.simAdapter_, simStore_, ERRORS};
    // The query borrows this fixture only while the Card runtime is alive.
    SimLegacyAccountQuery simQuery_ {simTopology_, simCatalog_, [this](SimSlotId slot) {
        const auto state = simCards_.ReadPhysicalState(slot);
        return state && *state != SimPublicCardState::Absent;
    }};
    unsigned simNotifications_ {0};

    /** @brief Assemble the two physical positions without assuming that either has a card. */
    ProjectionTestFixture()
    {
        simTopology_.BindRolePlanner(simRoles_);
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly(DISPLAY, true));
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly(NEIGHBOR, true));
    }

    /** @brief Publish a verified card and physical status through independent production entries.
     * @param[in] slot Physical application route.
     * @param[in] generation Card session generation on that route.
     * @param[in] iccid Card identity supplied by the external observation.
     */
    void Insert(SimSlotId slot, uint64_t generation, const std::string &iccid)
    {
        ASSERT_TRUE(simCards_.ObserveVerifiedCard({slot, "USIM"}, generation, iccid));
        const auto deliver = simCards_.PrepareStatusRead(slot);
        ASSERT_TRUE(deliver);
        deliver(SimPhysicalIccStatus::Ready, SimPhysicalCardType::Usim);
        ASSERT_TRUE(simTopology_.FindBinding(slot));
    }

    /** @brief Exercise actual reload admission and registry publication. @see SimDisplayEffects::ReloadHistorical */
    void ReloadHistorical() override
    {
        EXPECT_TRUE(simTopology_.ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    }

    /** @brief Count attempts only. @see SimDisplayEffects::NotifyAccountChanged */
    void NotifyAccountChanged() override
    {
        simStore_.simCalls_.push_back("notify");
        ++simNotifications_;
    }

    /**
     * @brief Read the visible list row, reverse lookup and cumulative notifications after a display action.
     * @param[in] action Show or hide the placeholder on the empty slot.
     * @return Result, stored position, label, bound position and notification count.
     */
    std::string ReadPlaceholder(SimDisplayAction action)
    {
        const int result = simProjection_.UpdateSimPresent(DISPLAY, action, *this);
        std::vector<SimLegacyAccountInfo> history;
        EXPECT_EQ(simQuery_.GetAllSimAccountInfoList(SimLegacyAccountPrivacy::INCLUDE_PRIVATE_FIELDS, history),
            SimLegacyAccountListResult::SUCCESS);
        if (history.size() != 2 || history.back().simIccid_ != "INVALID_ICCID0") {
            return "missing placeholder";
        }
        const auto &row = history.back();
        EXPECT_TRUE(row.simActive_);
        return std::to_string(result) + "/" + std::to_string(row.simSlotIndex_) + "/" +
            std::to_string(row.simLegacyLabel_.value_or(-1)) + "/" +
            std::to_string(simQuery_.GetSlotId(row.simSimId_)) + "/" + std::to_string(simNotifications_);
    }
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T01.PlaceholderVisibility
// business: P1.2-T01 缺卡占位行插入、隐藏、重显和拒写
// preconditions: 双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
// level: service_integration
// entry_type: direct_service
// production_entry: SimDiscoveryProjection::UpdateSimPresent
// production_source: account/discovery/discovery_projection.cpp
// call_chain: SimDiscoveryProjection::UpdateSimPresent → ReloadAccounts → GetSlotId
// test_doubles: FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
// assertions: 逐行比较返回码、槽、标签、反查和通知，拒写仍触发双读
// breakpoints: account/discovery/discovery_projection.cpp#SimDiscoveryProjection::UpdateSimPresent
// coverage_boundary: 仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T01, PlaceholderVisibility)
{
    ProjectionTestFixture rig;
    rig.Insert(NEIGHBOR, 1, "known");
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    trace.Check("ReadPlaceholder", "invalid", "show slot=-1", std::to_string(TELEPHONY_ERR_ARGUMENT_INVALID),
        std::to_string(rig.simProjection_.UpdateSimPresent({-1}, SimDisplayAction::SHOW, rig)));
    rig.simStore_.simCalls_.clear();
    trace.Check("ReadPlaceholder", "insert", "show slot=0", "0/-1/1/-1/1", rig.ReadPlaceholder(SimDisplayAction::SHOW));
    EXPECT_EQ(rig.simStore_.simCalls_, (std::vector<std::string> {"match/INVALID_ICCID0", "display", "history",
        "match/INVALID_ICCID0", "notify"}));
    ASSERT_EQ(rig.simStore_.simDisplays_.size(), 1U);
    const auto insert = rig.simStore_.simDisplays_.front().simInsert_;
    ASSERT_TRUE(insert);
    EXPECT_EQ(insert->simFields_.simLegacyPosition_, SimSlotId {-1});
    EXPECT_FALSE(insert->simFields_.simIsEsim_);
    EXPECT_EQ(insert->simCardId_, insert->simFields_.simIccid_);
    EXPECT_FALSE(insert->simMain_ || insert->simVoice_ || insert->simSms_ || insert->simData_);
    trace.Check("ReadPlaceholder", "hide", "hide slot=0", "0/-1/-1/-1/2", rig.ReadPlaceholder(SimDisplayAction::HIDE));
    trace.Check("ReadPlaceholder", "existing", "show slot=0 again", "0/-1/1/-1/3",
        rig.ReadPlaceholder(SimDisplayAction::SHOW));
    ASSERT_EQ(rig.simStore_.simDisplays_.size(), 3U);
    EXPECT_EQ(rig.simStore_.simDisplays_.back().simWrite_, SimDisplayWrite::LABEL_EXACT);
    EXPECT_FALSE(rig.simStore_.simDisplays_.back().simInsert_);
    rig.simStore_.simWriteResult_ = -1;
    rig.simStore_.simCalls_.clear();
    trace.Check("ReadPlaceholder", "rejected", "hide slot=0 write=-1", "-1/-1/1/-1/3",
        rig.ReadPlaceholder(SimDisplayAction::HIDE));
    EXPECT_EQ(rig.simStore_.simCalls_, (std::vector<std::string> {"display", "history", "match/INVALID_ICCID0"}));
    EXPECT_FALSE(rig.simTopology_.FindBinding(DISPLAY));
    EXPECT_EQ(rig.simQuery_.GetSlotId(101), 1);
    trace.Publish(0, 0xF7DDDCBA931C22EBULL);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T01.DetectionVisibility
// business: P1.2-T01 LD-13 探测保存与账户刷新时序
// preconditions: 双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
// level: service_integration
// entry_type: direct_service
// production_entry: SimDiscoveryProjection::SaveCardFileDetectData
// production_source: account/discovery/discovery_projection.cpp
// call_chain: SimDiscoveryProjection::SaveCardFileDetectData → GetAllSimCardInfo → ReadAccount → UpdateSimPresent
// test_doubles: FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
// assertions: 探测直读立即可见，账户双视图保留旧值，后续展示写仅刷新历史
// breakpoints: account/discovery/discovery_projection.cpp#SimDiscoveryProjection::SaveCardFileDetectData
// coverage_boundary: 仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T01, DetectionVisibility)
{
    ProjectionTestFixture rig;
    rig.Insert(NEIGHBOR, 1, "known");
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    SimCardFileObservation data {};
    trace.Check("ReadDetection", "empty", "ICCID empty", std::to_string(TELEPHONY_ERR_ARGUMENT_INVALID),
        std::to_string(rig.simProjection_.SaveCardFileDetectData(data)));
    EXPECT_TRUE(rig.simStore_.simDetections_.empty());
    data.simIccid_ = "known";
    data.simPhysicalCard_ = 0;
    data.simLsi_ = 0;
    data.simSpn_ = "test-network";
    data.simEfust_ = "ABC";
    rig.simStore_.simCalls_.clear();
    trace.Check("ReadDetection", "save", "known card phy=0", "0",
        std::to_string(rig.simProjection_.SaveCardFileDetectData(data)));
    EXPECT_EQ(rig.simStore_.simCalls_, (std::vector<std::string> {"match/known"}));
    std::vector<SimDetectedCard> direct(1);
    ASSERT_EQ(rig.simProjection_.GetAllSimCardInfo(direct), 0);
    ASSERT_EQ(direct.size(), 2U);
    EXPECT_EQ(direct.back().simSpn_, data.simSpn_);
    EXPECT_TRUE(direct.back().simEfust_.empty());
    const auto labels = [&rig]() {
        auto current = rig.simTopology_.ReadAccount(ORIGINAL);
        auto history = rig.simTopology_.ReadAccount(ORIGINAL, SimAccountReadView::Historical);
        return current && history ? std::to_string(current->simLegacyLabel_.value_or(-1)) + "/" +
            std::to_string(history->simLegacyLabel_.value_or(-1)) : "missing";
    };
    trace.Check("ReadDetection", "immediate", "direct/current/historical/notifications", "1/2/2/0",
        std::to_string(direct.back().simLabel_) + "/" + labels() + "/" + std::to_string(rig.simNotifications_));
    EXPECT_EQ(rig.simProjection_.UpdateSimPresent(DISPLAY, SimDisplayAction::HIDE, rig), 0);
    trace.Check("ReadDetection", "reload", "refresh history via hide slot=0", "2/1", labels());
    trace.Publish(0, 0xB6BC2F0EDA330C08ULL);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T01.PreservesCharacterizedBehavior
// business: P1.2-T01 可信缺卡、同槽换卡与按行恢复
// preconditions: 双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → FindBinding → ForgetSlotAccounts → GetSlotId
// test_doubles: FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
// assertions: 解绑早于持久清理，历史可查，旧回包不影响新卡，邻卡不变，重插沿用原标识
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount
// coverage_boundary: 仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T01, PreservesCharacterizedBehavior)
{
    ProjectionTestFixture rig;
    rig.Insert(DISPLAY, 1, "first");
    ASSERT_EQ(rig.simStore_.simPlans_.size(), 1U);
    EXPECT_FALSE(rig.simStore_.simPlans_.front().simExistingSubscription_);
    EXPECT_EQ(rig.simStore_.simPlans_.front().simAccountFields_.simLegacyLabel_, 1);
    rig.simStore_.simNext_ = {7};
    rig.Insert(NEIGHBOR, 1, "neighbor");
    const auto other = rig.simTopology_.FindBinding(NEIGHBOR);
    const auto late = rig.simCards_.PrepareStatusRead(DISPLAY);
    const auto absent = rig.simCards_.PrepareStatusRead(DISPLAY);
    ASSERT_TRUE(late && absent && other);
    absent(SimPhysicalIccStatus::Absent, SimPhysicalCardType::Unknown);
    EXPECT_FALSE(rig.simTopology_.FindBinding(DISPLAY));
    EXPECT_EQ(rig.simQuery_.GetSlotId(101), -1);
    ASSERT_TRUE(rig.simTopology_.ForgetSlotAccounts(DISPLAY));
    EXPECT_FALSE(rig.simStore_.simRows_.at("first").simLegacyPosition_);
    EXPECT_FALSE(rig.simTopology_.ReadAccount(ORIGINAL));
    EXPECT_TRUE(rig.simTopology_.ReadAccount(ORIGINAL, SimAccountReadView::Historical));
    rig.simStore_.simNext_ = {411};
    rig.Insert(DISPLAY, 2, "next");
    late(SimPhysicalIccStatus::Absent, SimPhysicalCardType::Unknown);
    EXPECT_EQ(rig.simQuery_.GetSlotId(411), 0);
    EXPECT_EQ(rig.simQuery_.GetSlotId(101), -1);
    SimCardFileObservation data {};
    data.simIccid_ = "first";
    data.simPhysicalCard_ = 1;
    EXPECT_EQ(rig.simProjection_.SaveCardFileDetectData(data), 0);
    EXPECT_EQ(rig.simStore_.simRows_.at("first").simLegacyLabel_, 2);
    EXPECT_EQ(rig.simStore_.simRows_.at("next").simLegacyLabel_, 1);
    ASSERT_TRUE(rig.simTopology_.ForgetSlotAccounts(DISPLAY));
    rig.Insert(DISPLAY, 3, "first");
    ASSERT_EQ(rig.simStore_.simPlans_.size(), 4U);
    EXPECT_EQ(rig.simStore_.simPlans_.back().simExistingSubscription_, ORIGINAL);
    EXPECT_EQ(rig.simQuery_.GetSlotId(101), 0);
    EXPECT_EQ(rig.simQuery_.GetSlotId(411), -1);
    EXPECT_EQ(rig.simQuery_.GetSlotId(7), 1);
    EXPECT_EQ(rig.simTopology_.FindBinding(NEIGHBOR), other);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T01.DetectionColumnMaskAndFailure
// business: P1.2-T01 新建和已知探测行的列掩码与错误折叠
// preconditions: 双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
// level: service_integration
// entry_type: direct_service
// production_entry: SimDiscoveryProjection::SaveCardFileDetectData
// production_source: account/discovery/discovery_projection.cpp
// call_chain: SimDiscoveryProjection::SaveCardFileDetectData → GetAllSimCardInfo → FindBinding
// test_doubles: FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
// assertions: 空列保留，物理卡写标签，eSIM 更新不写标签，失败查询不暴露部分结果
// breakpoints: account/discovery/discovery_projection.cpp#SimDiscoveryProjection::SaveCardFileDetectData
// coverage_boundary: 仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T01, DetectionColumnMaskAndFailure)
{
    ProjectionTestFixture rig;
    SimCardFileObservation data {"detected", 8, 7, 3, "ef", "imsi", "gid1", "gid2", "spn", "ehplmn"};
    rig.simStore_.simMatchOverride_ = SimAccountIdentityMatch {-1, false, std::nullopt};
    rig.simStore_.simWriteResult_ = 101;
    EXPECT_EQ(rig.simProjection_.SaveCardFileDetectData(data), 0);
    ASSERT_EQ(rig.simStore_.simDetections_.size(), 1U);
    const auto insert = rig.simStore_.simDetections_.front();
    EXPECT_EQ(insert.simWrite_, SimDetectionWrite::INSERT);
    EXPECT_TRUE(insert.simIsEsim_);
    EXPECT_EQ(insert.simLabel_, -1);
    EXPECT_EQ(insert.simCardId_, data.simIccid_);
    EXPECT_EQ(insert.simLsi_, 7);
    EXPECT_EQ(insert.simMncLength_, 3);
    EXPECT_EQ(insert.simEfust_, data.simEfust_);
    EXPECT_EQ(insert.simImsi_, data.simImsi_);
    EXPECT_EQ(insert.simGid1_, data.simGid1_);
    EXPECT_EQ(insert.simGid2_, data.simGid2_);
    EXPECT_EQ(insert.simEhplmn_, data.simEhplmn_);
    rig.simStore_.simMatchOverride_.reset();
    rig.simStore_.simWriteResult_ = 0;
    data = {};
    data.simIccid_ = "detected";
    data.simPhysicalCard_ = 1;
    EXPECT_EQ(rig.simProjection_.SaveCardFileDetectData(data), 0);
    EXPECT_EQ(rig.simStore_.simRows_.at("detected").simLegacyLabel_, 2);
    data.simPhysicalCard_ = -1;
    EXPECT_EQ(rig.simProjection_.SaveCardFileDetectData(data), 0);
    const auto update = rig.simStore_.simDetections_.back();
    EXPECT_EQ(update.simWrite_, SimDetectionWrite::UPDATE);
    EXPECT_TRUE(update.simIsEsim_);
    EXPECT_FALSE(update.simLabel_ || update.simMncLength_ || update.simEfust_ || update.simImsi_ ||
        update.simGid1_ || update.simGid2_ || update.simSpn_ || update.simEhplmn_);
    rig.simStore_.simWriteResult_ = -1;
    data.simPhysicalCard_ = 0;
    EXPECT_EQ(rig.simProjection_.SaveCardFileDetectData(data), TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    std::vector<SimDetectedCard> cards;
    EXPECT_EQ(rig.simProjection_.GetAllSimCardInfo(cards), 0);
    ASSERT_EQ(cards.size(), 1U);
    EXPECT_EQ(cards.front().simLabel_, 2);
    EXPECT_EQ(cards.front().simSpn_, "spn");
    rig.simStore_.simQueryResult_ = -33;
    EXPECT_EQ(rig.simProjection_.GetAllSimCardInfo(cards), -33);
    EXPECT_EQ(cards.size(), 1U);
    EXPECT_FALSE(rig.simTopology_.FindBinding(DISPLAY));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T01.DisplayKeysNeverGrantBinding
// business: P1.2-T01 稀疏展示键、全族隐藏和入口隔离
// preconditions: 双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
// level: service_integration
// entry_type: direct_service
// production_entry: SimDiscoveryProjection::UpdateSimPresent
// production_source: account/discovery/discovery_projection.cpp
// call_chain: SimDiscoveryProjection::UpdateSimPresent → DiscoverAccount → AcceptStoredDiscovery
// test_doubles: FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
// assertions: 槽洞和失败不通知，占位无法经普通发现或持久回执形成绑定，隐藏清除所有匹配标签
// breakpoints: account/discovery/discovery_projection.cpp#SimDiscoveryProjection::UpdateSimPresent
// coverage_boundary: 仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T01, DisplayKeysNeverGrantBinding)
{
    ProjectionTestFixture rig;
    EXPECT_EQ(rig.simProjection_.UpdateSimPresent({2}, SimDisplayAction::SHOW, rig), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_EQ(rig.simProjection_.UpdateSimPresent(DISPLAY, static_cast<SimDisplayAction>(9), rig),
        TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_TRUE(rig.simStore_.simCalls_.empty());
    rig.simStore_.simMatchOverride_ = SimAccountIdentityMatch {-1, true, std::nullopt};
    EXPECT_EQ(rig.simProjection_.UpdateSimPresent(DISPLAY, SimDisplayAction::SHOW, rig), -1);
    EXPECT_TRUE(rig.simStore_.simDisplays_.empty());
    rig.simStore_.simMatchOverride_ = SimAccountIdentityMatch {0, false, std::nullopt};
    EXPECT_EQ(rig.simProjection_.UpdateSimPresent(DISPLAY, SimDisplayAction::SHOW, rig), -1);
    EXPECT_TRUE(rig.simStore_.simDisplays_.empty());
    rig.simStore_.simMatchOverride_.reset();
    rig.simStore_.simInsertResult_ = 0;
    EXPECT_EQ(rig.simProjection_.UpdateSimPresent(DISPLAY, SimDisplayAction::SHOW, rig), -1);
    EXPECT_EQ(rig.simNotifications_, 0U);
    rig.simStore_.simInsertResult_ = 101;
    ASSERT_EQ(rig.simProjection_.UpdateSimPresent(DISPLAY, SimDisplayAction::SHOW, rig), 0);
    rig.simStore_.simInsertResult_ = 7;
    ASSERT_EQ(rig.simProjection_.UpdateSimPresent(SPARSE, SimDisplayAction::SHOW, rig), 0);
    EXPECT_EQ(rig.simStore_.simRows_.at("INVALID_ICCID17").simLegacyLabel_, 18);
    const auto observation = Discovery(0, 1, "INVALID_ICCID0");
    EXPECT_FALSE(rig.simTopology_.DiscoverAccount(observation).simObservationAdmitted_);
    EXPECT_FALSE(rig.simTopology_.AcceptStoredDiscovery(observation, Account(ORIGINAL, observation.simIccid_),
        Stored(ORIGINAL)));
    EXPECT_TRUE(rig.simStore_.simPlans_.empty());
    EXPECT_FALSE(rig.simTopology_.FindBinding(DISPLAY));
    EXPECT_FALSE(rig.simTopology_.FindBinding(SPARSE));
    ASSERT_EQ(rig.simProjection_.UpdateSimPresent(DISPLAY, SimDisplayAction::HIDE, rig), 0);
    EXPECT_EQ(rig.simStore_.simRows_.at("INVALID_ICCID0").simLegacyLabel_, -1);
    EXPECT_EQ(rig.simStore_.simRows_.at("INVALID_ICCID17").simLegacyLabel_, -1);
    EXPECT_EQ(rig.simNotifications_, 3U);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T01.UnconfirmedRowsNeverGrantBinding
// business: P1.2-T01 无行插入和有行更新未获存储确认
// preconditions: 双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → FindBinding → SealDiscovery
// test_doubles: FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
// assertions: 两条路径均写无默认标签，拒写后无绑定且可排空，封口后不再写表
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount
// coverage_boundary: 仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T01, UnconfirmedRowsNeverGrantBinding)
{
    for (const bool existing : {false, true}) {
        ProjectionTestFixture rig;
        const auto observation = Discovery(1, 1, "emptyiccid1");
        if (existing) {
            rig.simStore_.simRows_["emptyiccid1"] = {ORIGINAL, "emptyiccid1", std::nullopt, {}, {}, true, 4,
                std::nullopt, ReloadAllFields, false};
        }
        rig.simStore_.simWriteResult_ = -1;
        const auto rejected = rig.simTopology_.DiscoverAccount(observation);
        EXPECT_TRUE(rejected.simObservationAdmitted_);
        EXPECT_FALSE(rejected.simBindingAccepted_);
        ASSERT_EQ(rig.simStore_.simPlans_.size(), 1U);
        const auto &plan = rig.simStore_.simPlans_.front();
        EXPECT_EQ(plan.simExistingSubscription_.has_value(), existing);
        EXPECT_EQ(plan.simAccountFields_.simLegacyLabel_, -1);
        EXPECT_EQ(plan.simAccountFields_.simLegacyPosition_, NEIGHBOR);
        EXPECT_TRUE(plan.simAccountFields_.simActive_);
        EXPECT_FALSE(rig.simTopology_.FindBinding(NEIGHBOR));
        EXPECT_EQ(rig.simTopology_.PendingDiscoveryCount(), 0U);
        rig.simTopology_.SealDiscovery();
        EXPECT_FALSE(rig.simTopology_.DiscoverAccount(Discovery(1, 2, "other")).simObservationAdmitted_);
        EXPECT_EQ(rig.simStore_.simPlans_.size(), 1U);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T01.ReturnedAdapterFailureAttemptsOneInsert
// business: P1.2-T01 探测查询已返回失败时沿用插入路径
// preconditions: Host 同步查询失败返回的账户匹配标记为 false，插入分别成功和被拒
// level: service_integration
// entry_type: direct_service
// production_entry: SimDiscoveryProjection::SaveCardFileDetectData
// production_source: account/discovery/discovery_projection.cpp
// call_chain: SimDiscoveryProjection::SaveCardFileDetectData → QueryDetectionByIccid → WriteDetection
// test_doubles: FakeProjectionProvider 通过真实账户适配器透传 Host 桥的错误三元组并记录每次写入
// assertions: 同步失败时只匹配一次并插入一次，拒写返回数据库失败，无重试、重载或通知
// breakpoints: account/discovery/discovery_projection.cpp#SimDiscoveryProjection::SaveCardFileDetectData
// coverage_boundary: Host 桥的实际返回由独立 Legacy 用例验证，Target 复用适配器的委托入口
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T01, ReturnedAdapterFailureAttemptsOneInsert)
{
    SimCardFileObservation data {};
    data.simIccid_ = "failure";
    for (const auto &failure : std::vector<SimAccountIdentityMatch> {
        {-1, false, std::nullopt}, {-1, true, std::nullopt}, {-33, false, std::nullopt}}) {
        for (int result : {101, -1}) {
            SCOPED_TRACE(testing::Message() << failure.simLegacyResult_ << "/" << failure.simCallFinished_ << "/"
                                            << result);
            ProjectionTestFixture rig;
            auto &store = rig.simStore_;
            store.simMatchOverride_ = failure;
            store.simWriteResult_ = result;
            const auto expected = result == -1 ? TELEPHONY_ERR_DATABASE_WRITE_FAIL : 0;
            EXPECT_EQ(rig.simProjection_.SaveCardFileDetectData(data), expected);
            EXPECT_EQ(store.simCalls_, (std::vector<std::string> {"match/failure"}));
            ASSERT_EQ(store.simDetections_.size(), 1U);
            EXPECT_EQ(store.simDetections_.front().simWrite_, SimDetectionWrite::INSERT);
            EXPECT_EQ(store.simDetections_.front().simIccid_, data.simIccid_);
            EXPECT_EQ(store.DetectionRowCount(), result == -1 ? 0U : 1U);
            EXPECT_TRUE(store.simPlans_.empty());
            EXPECT_TRUE(store.simDisplays_.empty());
            EXPECT_EQ(rig.simNotifications_, 0U);
        }
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T01.PendingLookupCannotAuthorizeDetection
// business: P1.2-T01 区分尚未结束的匹配与已完成失败
// preconditions: 实际存储只有邻卡，查询端口分别给出未决错误、未决空行和未决已知行
// level: service_integration
// entry_type: direct_service
// production_entry: SimDiscoveryProjection::SaveCardFileDetectData
// production_source: account/discovery/discovery_projection.cpp
// call_chain: SimDiscoveryProjection::SaveCardFileDetectData → QueryDetectionByIccid → MatchAccountByIccid
// test_doubles: FakeProjectionProvider 独立控制查询结束标记、原始返回和暂存行
// assertions: 未决查询返回失败，既不插入也不更新，不重载或通知，原行和绑定保持
// breakpoints: account/discovery/discovery_projection.cpp#SimDiscoveryProjection::SaveCardFileDetectData
// coverage_boundary: Host 合成尚未结束的查询，真实 Provider 生命周期留产品验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T01, PendingLookupCannotAuthorizeDetection)
{
    ProjectionTestFixture rig;
    rig.Insert(NEIGHBOR, 1, "known");
    auto &store = rig.simStore_;
    const auto binding = rig.simTopology_.FindBinding(NEIGHBOR);
    const auto row = store.simRows_.at("known");
    SimCardFileObservation data {};
    data.simPhysicalCard_ = 0;
    store.simDetectionCompletion_ = SimDetectionCompletion::PENDING;
    for (const auto &match : std::vector<SimAccountIdentityMatch> {
        {-1, false, std::nullopt}, {0, false, std::nullopt}, {0, false, row}, {-1, true, std::nullopt},
        {0, true, std::nullopt}, {0, true, row}}) {
        data.simIccid_ = match.simExisting_ ? "known" : "new";
        SCOPED_TRACE(testing::Message() << data.simIccid_ << "/" << match.simLegacyResult_ << "/"
                                        << match.simCallFinished_);
        store.simMatchOverride_ = match;
        store.simCalls_.clear();
        EXPECT_EQ(rig.simProjection_.SaveCardFileDetectData(data), TELEPHONY_ERR_DATABASE_WRITE_FAIL);
        EXPECT_EQ(store.simCalls_, (std::vector<std::string> {"match/" + data.simIccid_}));
        EXPECT_TRUE(store.simDetections_.empty());
        EXPECT_EQ(store.DetectionRowCount(), 0U);
        EXPECT_EQ(store.simRows_.size(), 1U);
        EXPECT_EQ(store.simRows_.at("known").simLegacyLabel_, row.simLegacyLabel_);
        EXPECT_EQ(rig.simTopology_.FindBinding(NEIGHBOR), binding);
        EXPECT_EQ(rig.simNotifications_, 0U);
    }
    // A successful return still needs a confirmed account match before the projection can use its row.
    data.simIccid_ = "known";
    store.simDetectionCompletion_ = SimDetectionCompletion::RETURNED;
    store.simMatchOverride_ = SimAccountIdentityMatch {0, false, row};
    EXPECT_EQ(rig.simProjection_.SaveCardFileDetectData(data), TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    EXPECT_TRUE(store.simDetections_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP12T01.DirectReadsNeverCreateDetectionRows
// business: P1.2-T01 无探测列时全查不补写记录
// preconditions: 发现一张有账户行但未写探测数据的卡，调用方列表已有一项
// level: service_integration
// entry_type: direct_service
// production_entry: SimDiscoveryProjection::GetAllSimCardInfo
// production_source: account/discovery/discovery_projection.cpp
// call_chain: SimDiscoveryProjection::GetAllSimCardInfo → ReadDetectedCards
// test_doubles: FakeProjectionProvider 可在交付部分结果后报告失败，能观察探测表大小与写入请求
// assertions: 失败不暴露局部结果，成功追加，无论返回值均不新增探测记录或触发写入
// breakpoints: account/discovery/discovery_projection.cpp#SimDiscoveryProjection::GetAllSimCardInfo
// coverage_boundary: Host 实测读路径，真实存储游标留产品验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP12T01, DirectReadsNeverCreateDetectionRows)
{
    ProjectionTestFixture rig;
    rig.Insert(NEIGHBOR, 1, "known");
    auto &store = rig.simStore_;
    std::vector<SimDetectedCard> cards(1);
    cards.front().simIccid_ = "prior";
    for (int result : {-33, 0, -33}) {
        SCOPED_TRACE(result);
        store.simQueryResult_ = result;
        const auto count = cards.size();
        ASSERT_EQ(store.DetectionRowCount(), 0U);
        ASSERT_TRUE(store.simDetections_.empty());
        EXPECT_EQ(rig.simProjection_.GetAllSimCardInfo(cards), result);
        EXPECT_EQ(store.DetectionRowCount(), 0U);
        EXPECT_TRUE(store.simDetections_.empty());
        EXPECT_EQ(store.simRows_.size(), 1U);
        EXPECT_EQ(store.simPlans_.size(), 1U);
        EXPECT_TRUE(store.simDisplays_.empty());
        ASSERT_EQ(cards.size(), count + (result == 0 ? 1U : 0U));
        EXPECT_EQ(cards.front().simIccid_, "prior");
    }
    EXPECT_EQ(cards.back().simIccid_, "known");
    EXPECT_EQ(cards.back().simLabel_, 2);
    EXPECT_TRUE(cards.back().simSpn_.empty());
}

} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
