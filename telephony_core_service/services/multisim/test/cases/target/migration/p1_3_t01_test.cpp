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

/** @file Exercise Account profile persistence with real role reservations, Card disable hints and sparse identities. */

#include <gtest/gtest.h>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "../../shared/behavior_trace.h"
#include "../account/compatibility/account_test_driver.h"
#include "account/profile/profile_account.h"
#include "account/topology_service.h"
#include "card/esim/profile/euicc_profile.h"
#include "telephony_errors.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch EPOCH {5, 9};
constexpr SimProfileErrors ERRORS {TELEPHONY_ERR_ARGUMENT_INVALID, TELEPHONY_ERR_NO_SIM_CARD,
    TELEPHONY_ERR_DATABASE_WRITE_FAIL, TELEPHONY_ERR_FAIL};
constexpr char FIRST_KEY[] = "persist.telephony.last_deactive_profile_slot0";
constexpr char SECOND_KEY[] = "persist.telephony.last_deactive_profile_slot1";
constexpr char RESULT_KEY[] = "persist.telephony.last_deactive_profile";

/** @brief One local Provider image shared by the real Account adapter, reload and profile writes. */
class FakeProfileProvider final : public FakeAccountTable, public SimProfileProvider {
public:
    /** @brief Keep the table independent of any bootstrap subscription. */
    FakeProfileProvider() : FakeAccountTable(1) {}

    /** @brief Read the exact predicate, including unmounted rows. @see SimAccountStore::MatchAccountByIccid */
    SimAccountIdentityMatch MatchAccountByIccid(const std::string &iccid) override
    {
        const auto found = simRows_.find(iccid);
        return {0, true, found == simRows_.end() ? std::nullopt : std::make_optional(found->second)};
    }

    /** @brief Count discovery writes independently of profile inserts. @see SimAccountStore::WriteDiscoveredAccount */
    SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &plan) override
    {
        ++simDiscoveries_;
        const auto &fields = plan.simAccountFields_;
        auto &row = simRows_.at(fields.simIccid_);
        row.simLegacyPosition_ = fields.simLegacyPosition_;
        row.simActive_ = fields.simActive_;
        row.simIsEsim_ = fields.simIsEsim_;
        if (fields.simLegacyLabel_) {
            row.simLegacyLabel_ = fields.simLegacyLabel_;
        }
        return {0, row.simSubscription_, true, true, SimEffectKnowledge::ConfirmedApplied,
            SimDiscoveryWriteEvidence {plan.simCall_, plan.Columns(), 0}, SimStorePosition {1, ++simVersion_}};
    }

    /** @brief Return account and role columns from the same generation. @see SimAccountStore::LoadAccounts */
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) override
    {
        simCalls_.push_back(request.simView_ == SimAccountReadView::Historical ? "history" : "current");
        SimAccountLoadResult read {request, simFailRead_ ? -1 : 0, !simFailRead_, !simFailRead_, {}, {},
            SimAccountLoadImage {request, {1, simVersion_}, ReloadAllFields, true, true}};
        for (const auto &[iccid, row] : simRows_) {
            if (!simFailRead_ && (request.simView_ == SimAccountReadView::Historical || row.simLegacyPosition_)) {
                read.simRows_.push_back(row);
                read.simStoredRoles_.push_back(simRoles_.at(iccid));
            }
        }
        return read;
    }

    /** @brief Materialize the exact given fields with an independent Provider ID. @see SimProfileProvider */
    int32_t InsertProfile(const SimProfileInsert &row) override
    {
        simCalls_.push_back("insert");
        const auto &fields = row.simFields_;
        EXPECT_EQ(fields.simLegacyPosition_, SimSlotId {-1});
        EXPECT_EQ(row.simCardId_, fields.simIccid_);
        EXPECT_TRUE(row.simRoles_.simIncludeInStorage_);
        if (simInsertStatus_ > 0) {
            simRows_[fields.simIccid_] = {simNext_, fields.simIccid_, std::nullopt, {}, {}, fields.simActive_,
                fields.simLegacyLabel_, {}, ReloadAllFields, fields.simIsEsim_, row.simOperatorName_};
            simRoles_[fields.simIccid_] = {simNext_, row.simRoles_.simVoice_, row.simRoles_.simSms_,
                row.simRoles_.simMainCardColumn_, row.simRoles_.simDataCardColumn_};
            ++simVersion_;
        }
        return simInsertStatus_;
    }

    /** @brief Preserve every column outside the selected operator. @see SimProfileProvider::UpdateOperatorName */
    int32_t UpdateOperatorName(const std::string &iccid, const std::string &name) override
    {
        simCalls_.push_back("operator");
        if (simOperatorStatus_ == 0 && simRows_.count(iccid)) {
            simRows_.at(iccid).simOperatorName_ = name;
            ++simVersion_;
        }
        return simOperatorStatus_;
    }

    /** @brief Check the selector before applying a label. @see SimAccountMetadataProviderPort */
    SimAccountMetadataOutcome UpdateAccountField(const SimAccountMetadataOperation &operation, std::string_view,
        std::string_view selector, const std::string &predicate, std::string_view field,
        const SimAccountMetadataValue &value) override
    {
        simCalls_.push_back("label");
        EXPECT_EQ(selector, "icc_id");
        EXPECT_EQ(field, "sim_label_index");
        EXPECT_EQ(operation.simSubscription_, simRows_.at(predicate).simSubscription_);
        if (simLabelStatus_ != 0) {
            return {simLabelStatus_, true, SimEffectKnowledge::Rejected};
        }
        simRows_.at(predicate).simLegacyLabel_ = std::get<int32_t>(value);
        return {0, true, SimEffectKnowledge::ConfirmedApplied, SimStorePosition {1, ++simVersion_}};
    }

    std::map<std::string, SimAccountStorageRow> simRows_;
    std::map<std::string, SimStoredAccountRoleFragment> simRoles_;
    std::vector<std::string> simCalls_;
    SimSubscriptionId simNext_ {2};
    int32_t simInsertStatus_ {17};
    int32_t simOperatorStatus_ {0};
    int32_t simLabelStatus_ {0};
    bool simFailRead_ {false};
    unsigned simDiscoveries_ {0};
    uint64_t simVersion_ {1};
};

/** @brief Each case owns its graph and parameter image. All callbacks complete before the fixture is released. */
struct ProfileAccountTestFixture {
    using Facts = SimLegacyAccountSlotFacts;
    SimSlotCatalog simCatalog_;
    FakeProfileProvider simProvider_;
    SimAccountStoreAdapter simStore_ {simProvider_, simProvider_};
    Facts simFacts_ {Facts::Layout::PhysicalPair, Facts::Position::First, false, true, false, {}, false, false};
    SimTopologyService simTopology_ {simCatalog_, simStore_, EPOCH, [this](SimSlotId) { return simFacts_; }};
    bool simPresent_ {true};
    SimLegacyAccountQuery simQuery_ {simTopology_, simCatalog_, [this](SimSlotId) { return simPresent_; }};
    FakeAssignmentParameterPort simParameters_;
    SimAssignmentStoreAdapter simRoleStore_ {simParameters_};
    RecordingRadioExecutionPort simRadio_;
    RecordingAssignmentOutputPort simOutput_;
    RecordingLegacyIntCompletionPort simCompletion_;
    SimAssignmentService simRoles_ {simCatalog_, simRoleStore_, simRadio_, simOutput_, simTopology_, simCompletion_,
        EPOCH, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches};
    unsigned simNotifications_ {0};
    std::function<void()> simNotify_ = [this] {
        simProvider_.simCalls_.push_back("notify");
        ++simNotifications_;
    };
    SimCompletionPlan simPlan_ {SimSynchronousCompletionRoute {SimSynchronousWaitRef {9}}, true};
    std::map<std::string, std::string> simKeys_;
    std::vector<std::string> simReads_;
    SimProfileParameterRead simRead_ = [this](std::string_view key) {
        simReads_.emplace_back(key);
        const auto found = simKeys_.find(std::string(key));
        return found == simKeys_.end() ? std::string {} : found->second;
    };

    /** @brief Supply the configuration separately from routable positions and modem capacity.
     * @param[in] configured Legacy role mode input, never a limit for valid slot identifiers.
     */
    explicit ProfileAccountTestFixture(uint32_t configured = 2)
        : simCatalog_({{{0}, SimEndpointKind::EuiccCapable, {}, {}, SimVisibilityClass::Ordinary, false},
              {{1}, SimEndpointKind::EuiccCapable, {}, {}, SimVisibilityClass::Ordinary, false},
              {{17}, SimEndpointKind::EuiccCapable, {}, {}, SimVisibilityClass::Ordinary, false}},
              {configured, 3, 3, 3, 2})
    {
        simTopology_.BindRolePlanner(simRoles_);
        for (const auto &slot : simCatalog_.Slots()) {
            EXPECT_TRUE(simTopology_.AcceptSlotAssembly(slot.simSlot_, true));
        }
    }

    /** @brief Insert through Account without publishing a card or a binding.
     * @param[in] status Raw Provider result, independent of the assigned identity.
     * @return Account result after the original completion path.
     */
    int32_t Insert(int32_t status)
    {
        simProvider_.simInsertStatus_ = status;
        return simTopology_.InsertEsimData({"profile", 5, "alpha"}, simProvider_, simNotify_);
    }

    /**
     * @brief Read an expected label through the Host parameter callback.
     * @param[in] slot Known, assembled logical slot.
     * @return The index or a failing sentinel when the query unexpectedly has no value.
     */
    int32_t LabelIndex(SimSlotId slot)
    {
        const auto label = simTopology_.GetSimLabel(slot, simRead_);
        EXPECT_TRUE(label);
        return label ? label->simIndex_ : -1;
    }

    /** @brief Query the real historical list and reverse lookup after each Manager-equivalent action.
     * @param[in] result Original service status.
     * @return Status, notifications and visible historical fields.
     */
    std::string ReadProfile(int32_t result)
    {
        std::vector<SimLegacyAccountInfo> history;
        EXPECT_EQ(simQuery_.GetAllSimAccountInfoList(SimLegacyAccountPrivacy::INCLUDE_PRIVATE_FIELDS, history),
            SimLegacyAccountListResult::SUCCESS);
        std::string text = std::to_string(result) + "/" + std::to_string(simNotifications_);
        if (history.size() == 1) {
            return text + "/absent";
        }
        if (history.size() != 2 || history.back().simIccid_ != "profile") {
            return "wrong history";
        }
        const auto &row = history.back();
        EXPECT_EQ(row.simSimId_, 2);
        EXPECT_EQ(simQuery_.GetSlotId(row.simSimId_), -1);
        return text + "/" + std::to_string(row.simSlotIndex_) + "/" + std::to_string(row.simIsEsim_) + "/" +
            std::to_string(row.simActive_) + "/" + std::to_string(row.simLegacyLabel_.value_or(-1)) + "/" +
            row.simOperatorName_;
    }
};

/** @brief Deliver both real Card observations around a refused open, changing presence between observations. */
struct RecordingDisablePort final : SimEuiccChannelPort, SimProfileRecoveryObserver {
    ProfileAccountTestFixture &simRig_;
    std::vector<std::string> simOrder_;

    /** @brief Borrow the graph until the eUICC file drains. @param[in] rig Isolated host graph. */
    explicit RecordingDisablePort(ProfileAccountTestFixture &rig) : simRig_(rig) {}

    /** @brief Remove physical visibility after the first observation. @see SimEuiccChannelPort::TryOpen */
    bool TryOpen(const SimEuiccOpenCommand &) override
    {
        simOrder_.push_back("open");
        simRig_.simPresent_ = false;
        return false;
    }

    /** @brief A refused open cannot produce a later completion. @see SimEuiccChannelPort::FinishWait */
    void FinishWait(const SimEuiccOpenRef &, SimEuiccOpenResult) override
    {
        ADD_FAILURE() << "Unexpected channel reply";
    }

    /** @brief There is no spare channel to release. @see SimEuiccChannelPort::CloseSpare */
    void CloseSpare(const SimEuiccOpenRef &, int32_t) override
    {
        ADD_FAILURE() << "Unexpected spare channel";
    }

    /** @brief Forward Card's actual endpoint, phase and unmodified key. @see SimProfileRecoveryObserver */
    void OnDisableHint(const SimEuiccOpenRef &original, const char *key, std::optional<int32_t> cardCode) override
    {
        EXPECT_TRUE(WriteProfileDisableHint(simRig_.simQuery_, original.simSession_.simApplication_.simSlot_,
            key, cardCode, [this](std::string_view name, const std::string &value) {
                simOrder_.emplace_back(name);
                simRig_.simKeys_[std::string(name)] = value;
                return true;
            }));
    }
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP13T01.ProfileHistory
// business: P1.3-T01 未挂槽 eSIM 建行与历史资料
// preconditions: 一条在用物理卡记录，插入返回与身份不同
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::InsertEsimData
// production_source: account/profile/profile_account.cpp
// call_chain: SimTopologyService::InsertEsimData → ReloadAccounts → SetSimLabelIndex → UpdateEsimOpName
// test_doubles: FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
// assertions: 双端比较返回、通知、缓存、角色列与邻卡
// breakpoints: account/profile/profile_account.cpp#SimTopologyService::InsertEsimData
// coverage_boundary: 仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP13T01, ProfileHistory)
{
    ProfileAccountTestFixture rig;
    auto &store = rig.simProvider_;
    store.simRows_["physical"] = {{1}, "physical", SimSlotId {1}, {}, {}, true, 2, {}};
    store.simRoles_["physical"] = {{1}, true, false, false, true};
    ASSERT_TRUE(rig.simTopology_.ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    store.simCalls_.clear();
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    trace.Check("ReadProfile", "failed", "insert=-1", "-1/0/absent", rig.ReadProfile(rig.Insert(-1)));
    trace.Check("ReadProfile", "zero", "insert=0", "-1/0/absent", rig.ReadProfile(rig.Insert(0)));
    trace.Check("ReadProfile", "created", "insert=17 id=2", "0/1/-1/1/1/5/alpha", rig.ReadProfile(rig.Insert(17)));
    EXPECT_EQ(store.simCalls_, (std::vector<std::string> {"insert", "insert", "insert", "history", "notify"}));
    const SimStoredAccountRoleFragment neutral {{2}, false, false, false, false};
    EXPECT_EQ(rig.simRoles_.ReadStoredAccountRoles({2}, true), neutral);
    EXPECT_FALSE(rig.simRoles_.ReadStoredAccountRoles({2}, false));
    EXPECT_FALSE(rig.simTopology_.ReadAccount({2}));
    const SimStoredAccountRoleFragment marked {{2}, false, true, true, false};
    store.simRoles_["profile"] = marked;
    ++store.simVersion_;
    const auto label = [&rig](int32_t id, int32_t index) {
        return rig.ReadProfile(rig.simTopology_.SetSimLabelIndex({id}, index, rig.simPlan_, ERRORS, rig.simNotify_));
    };
    const auto invalid = std::to_string(TELEPHONY_ERR_ARGUMENT_INVALID);
    store.simCalls_.clear();
    trace.Check("ReadProfile", "physical", "id=1 label=4", invalid + "/1/-1/1/1/5/alpha", label(1, 4));
    trace.Check("ReadProfile", "range", "id=2 label=11", invalid + "/1/-1/1/1/5/alpha", label(2, 11));
    EXPECT_TRUE(store.simCalls_.empty());
    trace.Check("ReadProfile", "label", "id=2 label=10", "0/2/-1/1/1/10/alpha", label(2, 10));
    store.simLabelStatus_ = 1;
    trace.Check("ReadProfile", "refused", "id=2 label=1 update=1", std::to_string(TELEPHONY_ERR_DATABASE_WRITE_FAIL) +
        "/2/-1/1/1/10/alpha", label(2, 1));
    trace.Check("ReadProfile", "operator", "name=beta", "0/2/-1/1/1/10/beta",
        rig.ReadProfile(rig.simTopology_.UpdateEsimOpName("profile", "beta", store)));
    EXPECT_EQ(store.simCalls_, (std::vector<std::string> {"label", "notify", "label", "operator", "history"}));
    EXPECT_EQ(rig.simRoles_.ReadStoredAccountRoles({2}, true), marked);
    EXPECT_EQ(rig.simRoles_.ReadStoredAccountRoles({1}, true), store.simRoles_.at("physical"));
    EXPECT_EQ(store.simRows_.at("physical").simLegacyLabel_, 2);
    EXPECT_TRUE(store.simRows_.at("physical").simOperatorName_.empty());
    trace.Publish(0, 0xb921d0e76289d732ULL);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP13T01.RoleColumnsAndReloadFailure
// business: P1.3-T01 单槽角色与失败刷新
// preconditions: 单槽配置和稀疏身份 101
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::InsertEsimData
// production_source: account/profile/profile_account.cpp
// call_chain: SimTopologyService::InsertEsimData → ReloadAccounts → UpdateEsimOpName → SetSimLabelIndex
// test_doubles: FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
// assertions: 插入成功刷新失败仍通知，拒绝改名后重载，角色不变，关闭后零写
// breakpoints: account/profile/profile_account.cpp#SimTopologyService::InsertEsimData
// coverage_boundary: 仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP13T01, RoleColumnsAndReloadFailure)
{
    ProfileAccountTestFixture rig(1);
    auto &service = rig.simTopology_;
    auto &store = rig.simProvider_;
    EXPECT_EQ(service.SetSimLabelIndex({2}, 0, rig.simPlan_, ERRORS, rig.simNotify_), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_EQ(service.SetSimLabelIndex({2}, 9, rig.simPlan_, ERRORS, rig.simNotify_), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_TRUE(store.simCalls_.empty());
    store.simNext_ = {101};
    store.simFailRead_ = true;
    EXPECT_EQ(rig.Insert(1), 0);
    EXPECT_TRUE(service.ReadHistoricalAccounts().empty());
    EXPECT_EQ(rig.simNotifications_, 1u);
    const SimStoredAccountRoleFragment all {{101}, true, true, true, true};
    EXPECT_EQ(store.simRoles_.at("profile"), all);
    store.simFailRead_ = false;
    store.simOperatorStatus_ = -1;
    EXPECT_EQ(service.UpdateEsimOpName("profile", "refused", store), -1);
    EXPECT_EQ(store.simCalls_, (std::vector<std::string> {"insert", "history", "notify", "operator", "history"}));
    EXPECT_EQ(rig.simRoles_.ReadStoredAccountRoles({101}, true), all);
    EXPECT_EQ(service.SetSimLabelIndex({7}, 1, rig.simPlan_, ERRORS, rig.simNotify_), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_EQ(service.SetSimLabelIndex({101}, 1, rig.simPlan_, ERRORS, rig.simNotify_), 0);
    EXPECT_EQ(service.SetSimLabel("absent", 7, rig.simPlan_), SimAccountMetadataResult::NoAccount);
    EXPECT_EQ(service.SetSimLabel("profile", 7, rig.simPlan_), SimAccountMetadataResult::Success);
    EXPECT_EQ(store.simRows_.at("profile").simLegacyLabel_, 7);
    EXPECT_EQ(store.simRows_.at("profile").simOperatorName_, "alpha");
    EXPECT_EQ(store.simRoles_.at("profile"), all);
    EXPECT_EQ(rig.simNotifications_, 2u);
    service.SealDiscovery();
    const auto before = store.simCalls_;
    EXPECT_EQ(rig.Insert(1), -1);
    EXPECT_EQ(service.UpdateEsimOpName("profile", "late", store), -1);
    EXPECT_EQ(service.SetSimLabelIndex({101}, 1, rig.simPlan_, ERRORS, rig.simNotify_), TELEPHONY_ERR_FAIL);
    EXPECT_EQ(store.simCalls_, before);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP13T01.RecoveryKeysAndSparseHistory
// business: P1.3-T01 双槽原标签键与稀疏身份
// preconditions: 两条无当前绑定的历史记录与额外槽 17
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::GetSimLabel
// production_source: account/profile/profile_account.cpp
// call_chain: SimTopologyService::GetSimLabel → ReadAccountAtSlot → ReadProjection
// test_doubles: FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
// assertions: 两个原键隔离，未知或非正标签回退，额外槽无拼接键
// breakpoints: account/profile/profile_account.cpp#SimTopologyService::GetSimLabel
// coverage_boundary: 仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP13T01, RecoveryKeysAndSparseHistory)
{
    ProfileAccountTestFixture rig;
    auto &service = rig.simTopology_;
    auto &store = rig.simProvider_;
    store.simNext_ = {101};
    ASSERT_EQ(rig.Insert(17), 0);
    store.simNext_ = {7};
    ASSERT_EQ(service.InsertEsimData({"other", 8, "second"}, store, rig.simNotify_), 0);
    rig.simKeys_ = {{FIRST_KEY, "101"}, {SECOND_KEY, "7"}, {RESULT_KEY, "101"}};
    EXPECT_EQ(rig.LabelIndex({1}), 8);
    EXPECT_EQ(rig.LabelIndex({0}), 5);
    EXPECT_EQ(rig.LabelIndex({17}), 1);
    EXPECT_FALSE(service.GetSimLabel({9}, rig.simRead_));
    EXPECT_EQ(rig.simReads_, (std::vector<std::string> {"const.ril.esim_type", SECOND_KEY, "const.ril.esim_type",
        FIRST_KEY, "const.ril.esim_type"}));
    for (const auto *invalid : {"", "-7", "0", "3", "invalid", "9999999999999999"}) {
        rig.simKeys_[SECOND_KEY] = invalid;
        EXPECT_EQ(rig.LabelIndex({1}), 1);
    }
    rig.simKeys_[SECOND_KEY] = " +7suffix";
    EXPECT_EQ(rig.LabelIndex({1}), 8);
    store.simRows_.at("other").simLegacyLabel_ = -1;
    ++store.simVersion_;
    ASSERT_TRUE(service.ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    EXPECT_EQ(rig.LabelIndex({1}), 1);
    rig.simKeys_["const.ril.esim_type"] = "6";
    rig.simReads_.clear();
    EXPECT_EQ(rig.LabelIndex({0}), 1);
    EXPECT_EQ(rig.simReads_, (std::vector<std::string> {"const.ril.esim_type"}));
    EXPECT_FALSE(WriteProfileDisableHint(rig.simQuery_, {17}, FIRST_KEY, {}, [](auto, auto) {
        ADD_FAILURE() << "Extra endpoints must not overwrite the first slot hint";
        return true;
    }));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP13T01.DisableSamplesBeforeAndAfterOpen
// business: P1.3-T01 停用前后订阅变化
// preconditions: MEP 开通道失败前改变物理在位状态
// level: service_integration
// entry_type: direct_service
// production_entry: WriteProfileDisableHint
// production_source: account/profile/profile_account.cpp
// call_chain: WriteProfileDisableHint → GetSimId → GetSimAccountInfo
// test_doubles: FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
// assertions: 槽键与无后缀输出分别取值，卡失败仍保留原标签
// breakpoints: account/profile/profile_account.cpp#WriteProfileDisableHint
// coverage_boundary: 仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP13T01, DisableSamplesBeforeAndAfterOpen)
{
    ProfileAccountTestFixture rig;
    auto &service = rig.simTopology_;
    rig.simProvider_.simNext_ = {101};
    ASSERT_EQ(rig.Insert(17), 0);
    auto discovery = Discovery(1, 8, "profile");
    discovery.simLegacyLabel_ = 6;
    ASSERT_TRUE(service.DiscoverAccount(discovery).simBindingAccepted_);
    rig.simKeys_[FIRST_KEY] = "7";
    RecordingDisablePort port(rig);
    SimEuiccProfile file(discovery.simSession_, {true, true, false, true}, port, port);
    const SimEuiccOpenRef request {{{1, EPOCH, SimRequestOwner::LocalCard}, 1, 1}, discovery.simSession_};
    const auto result = file.BeginChange(request, {SimProfileOperation::DISABLE, 3, "1234"}, port);
    ASSERT_TRUE(result);
    EXPECT_EQ(result->simLegacy_.simCardEnumResult_, static_cast<int32_t>(SimEuiccOpenCode::OPEN_FAILED));
    EXPECT_EQ(port.simOrder_, (std::vector<std::string> {SECOND_KEY, "open", RESULT_KEY}));
    EXPECT_EQ(rig.simKeys_.at(SECOND_KEY), "101");
    EXPECT_EQ(rig.simKeys_.at(RESULT_KEY), "-1");
    EXPECT_EQ(rig.simKeys_.at(FIRST_KEY), "7");
    file.Stop();
    EXPECT_TRUE(file.IsDrained());
    EXPECT_EQ(rig.LabelIndex({1}), 6);
    EXPECT_EQ(rig.simReads_, (std::vector<std::string> {"const.ril.esim_type"}));
    rig.simFacts_.simSupportsMep_ = true;
    rig.simFacts_.simIsEsim_ = false;
    const auto last = service.GetSimLabel({1}, rig.simRead_);
    ASSERT_TRUE(last);
    EXPECT_TRUE(last->simIsEsim_);
    EXPECT_EQ(last->simIndex_, 6);

    // An earlier nonpositive label stops the MEP scan before the otherwise matching subscription.
    rig.simProvider_.simNext_ = {7};
    ASSERT_EQ(service.InsertEsimData({"earlier", -1, "other"}, rig.simProvider_, rig.simNotify_), 0);
    rig.simFacts_.simLegacyPosition_ = SimLegacyAccountSlotFacts::Position::Second;
    const auto stopped = service.GetSimLabel({1}, rig.simRead_);
    ASSERT_TRUE(stopped);
    EXPECT_FALSE(stopped->simIsEsim_);
    EXPECT_EQ(stopped->simIndex_, 2);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP13T01.RejectsWrongSlotBeforeStore
// business: P1.3-T01 已有 eSIM 行在非 eSIM 槽重插
// preconditions: 邻卡有绑定，槽 17 与已保存卡型不符
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → AcceptDiscoveryMatch → FinishWithoutWrite
// test_doubles: FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
// assertions: 拒绝时无写入与绑定，邻卡不变，正确卡型可重试
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount
// coverage_boundary: 仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP13T01, RejectsWrongSlotBeforeStore)
{
    ProfileAccountTestFixture rig;
    auto &service = rig.simTopology_;
    auto &store = rig.simProvider_;
    store.simNext_ = {7};
    ASSERT_EQ(service.InsertEsimData({"neighbor", 4, "second"}, store, rig.simNotify_), 0);
    ASSERT_TRUE(service.DiscoverAccount(Discovery(1, 1, "neighbor")).simBindingAccepted_);
    const auto neighbor = service.FindBinding({1});
    store.simNext_ = {101};
    ASSERT_EQ(rig.Insert(17), 0);
    rig.simFacts_.simIsEsim_ = false;
    auto discovery = Discovery(17, 2, "profile");
    discovery.simIsEsim_ = true;
    const auto calls = store.simDiscoveries_;
    EXPECT_FALSE(service.DiscoverAccount(discovery).simBindingAccepted_);
    EXPECT_EQ(store.simDiscoveries_, calls);
    EXPECT_FALSE(service.FindBinding({17}));
    EXPECT_EQ(service.FindBinding({1}), neighbor);
    EXPECT_EQ(service.PendingDiscoveryCount(), 0u);
    EXPECT_EQ(store.simRows_.at("profile").simLegacyLabel_, 5);
    EXPECT_FALSE(store.simRows_.at("profile").simLegacyPosition_);
    rig.simFacts_.simIsEsim_ = true;
    ASSERT_TRUE(service.DiscoverAccount(Discovery(17, 3, "profile")).simBindingAccepted_);
    EXPECT_EQ(store.simDiscoveries_, calls + 1);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP13T01.StaleReloadCannotReplaceNewFields
// business: P1.3-T01 历史重载后到
// preconditions: 旧查询在改标签和运营商名前已采样
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::UpdateEsimOpName
// production_source: account/profile/profile_account.cpp
// call_chain: SimTopologyService::UpdateEsimOpName → ReloadAccounts → AcceptAccountReload
// test_doubles: FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
// assertions: 旧重载不覆盖已接纳的标签和运营商名
// breakpoints: account/profile/profile_account.cpp#SimTopologyService::UpdateEsimOpName
// coverage_boundary: 仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP13T01, StaleReloadCannotReplaceNewFields)
{
    ProfileAccountTestFixture rig;
    auto &service = rig.simTopology_;
    auto &store = rig.simProvider_;
    ASSERT_EQ(rig.Insert(17), 0);
    const auto ticket = service.PrepareAccountReload(SimAccountReadView::Historical);
    const auto stale = store.LoadAccounts(ticket.simStoreRequest_);
    EXPECT_EQ(service.SetSimLabelIndex({2}, 9, rig.simPlan_, ERRORS, rig.simNotify_), 0);
    EXPECT_EQ(service.UpdateEsimOpName("profile", "new", store), 0);
    static_cast<void>(service.AcceptAccountReload(ticket, stale));
    const auto row = service.ReadAccount({2}, SimAccountReadView::Historical);
    ASSERT_TRUE(row);
    EXPECT_EQ(row->simLegacyLabel_, 9);
    EXPECT_EQ(row->simOperatorName_, "new");
    EXPECT_EQ(service.PendingMetadataCount(), 0u);

    // A partial Provider row that omits the slot and profile cannot erase an accepted operator name.
    const auto next = service.PrepareAccountReload(SimAccountReadView::Historical);
    auto partial = store.LoadAccounts(next.simStoreRequest_);
    ASSERT_EQ(partial.simRows_.size(), 1u);
    partial.simRows_.front().simValidReloadFields_ &= ~ReloadPosition;
    partial.simRows_.front().simOperatorName_.clear();
    ASSERT_TRUE(service.AcceptAccountReload(next, partial).simAccounts_.simAcceptedAttempt_);
    const auto retained = service.ReadAccount({2}, SimAccountReadView::Historical);
    ASSERT_TRUE(retained);
    EXPECT_EQ(retained->simOperatorName_, "new");
    EXPECT_EQ(service.UpdateEsimOpName("profile", "", store), 0);
    const auto cleared = service.ReadAccount({2}, SimAccountReadView::Historical);
    ASSERT_TRUE(cleared);
    EXPECT_TRUE(cleared->simOperatorName_.empty());
    EXPECT_EQ(cleared->simLegacyLabel_, 9);
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
