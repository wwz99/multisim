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

/*
 * Target characterization and compatibility tests for P1.1-T01
 * (GetSlotId/GetSimId/GetTargetSimId, historical queries, removal/replacement
 * reload, and Card-owned physical presence). Exercises SimTopologyService,
 * SimLegacyAccountQuery, DefaultLegacyPhysicalSlotLabel, ForgetAllData,
 * SimSessionRegistry, and SimCardObservationRuntime directly over a controlled
 * stateful account table.
 */
#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../shared/account_compatibility_scenario.h"
#include "../account/discovery/topology_test_ports.h"
#include "account/account_store_adapter.h"
#include "account/legacy_entry.h"
#include "account/topology_service.h"
#include "card/runtime/card_observation_runtime.h"
#include "card/state/session_registry.h"
#include "role_assignment/assignment_service.h"
#include "role_assignment/assignment_store_adapter.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch P11_T01_RUNTIME_EPOCH {5, 9};
constexpr auto INCLUDE_PRIVATE = SimLegacyAccountPrivacy::INCLUDE_PRIVATE_FIELDS;
constexpr auto HIDE_PRIVATE = SimLegacyAccountPrivacy::HIDE_PRIVATE_FIELDS;
constexpr const char *PHYSICAL_APP_KEY = "app-1";

/** @brief Rejects metadata operations so removal must use the supplied row store. */
class StubRejectingRemovalMetadataPort final : public SimAccountMetadataProviderPort {
public:
    /** @brief Reports that metadata updates are unavailable in removal scenarios. */
    bool HasIndependentMetadataFields() const override { return false; }

    /** @brief Rejects metadata writes without attempting a Provider update. */
    SimAccountMetadataOutcome UpdateAccountField(const SimAccountMetadataOperation &, std::string_view,
        std::string_view, const std::string &, std::string_view, const SimAccountMetadataValue &) override
    {
        ADD_FAILURE() << "Removal must use the row store";
        return {-1, true, SimEffectKnowledge::NotSent};
    }

    /** @brief Returns no evidence because the port executes no metadata operations. */
    std::optional<SimAccountMetadataEvidence> ReadMetadataEvidence(const SimAccountMetadataOperation &) override
    {
        return std::nullopt;
    }
};

/**
 * @brief Stateful in-memory account table backing discovery, removal, and Current/Historical reloads.
 */
class FakeP11T01AccountTable final : public SimAccountStore {
public:
    /**
     * @brief Constructs an empty account table starting identity allocation at @p firstIdentity.
     * @param[in] firstIdentity First provider-assigned subscription identity for newly discovered rows.
     */
    explicit FakeP11T01AccountTable(int32_t firstIdentity = 1) : simNextIdentity_(firstIdentity) {}

    /** @brief Overrides the next provider-assigned subscription identity for sparse-ID tests. */
    void SetNextIdentity(int32_t nextIdentity) { simNextIdentity_ = nextIdentity; }

    /** @brief Runs a one-shot competing operation at the next Provider write boundary. */
    void OnNextWrite(std::function<void()> probe) { simWriteProbe_ = std::move(probe); }

    /** @brief Controls whether the next LoadAccounts call reports a provider read failure. */
    void FailLoads(bool fail) { simFailLoads_ = fail; }

    /** @brief Makes subsequent loads return complete membership and field evidence for each image. */
    void CertifyLoads() { simCertifyLoads_ = true; }

    /** @brief Clears the Provider image without changing any accepted Account projection. */
    void ClearRows() { simRows_.clear(); }

    /** @brief Makes the Provider reject removal writes while this flag is set. */
    void FailRemovals(bool fail) { simFailRemovals_ = fail; }

    /** @brief Seeds a stored row before discovery (such as an existing sparse account with display fields). */
    void SeedRow(const SimAccountStorageRow &row) { simRows_.insert_or_assign(row.simIccid_, row); }

    /** @brief Updates the stored display name of an existing row to simulate external provider edits. */
    void SetStoredName(const std::string &iccid, const std::u16string &name)
    {
        const auto found = simRows_.find(iccid);
        if (found != simRows_.end()) {
            found->second.simName_ = name;
        }
    }

    /** @brief Returns the stored row for @p iccid, or nullptr if no row exists. */
    const SimAccountStorageRow *Find(const std::string &iccid) const
    {
        const auto found = simRows_.find(iccid);
        return found == simRows_.end() ? nullptr : &found->second;
    }

    /** @brief Returns total confirmed/attempted write operations against this store. */
    uint32_t WriteCount() const { return simWriteCount_; }

    /** @brief Returns total LoadAccounts calls executed against this store. */
    uint32_t LoadCount() const { return simLoadCount_; }

    /** @brief Returns the latest discovery column mask sent to the provider. */
    uint16_t LastDiscoveryColumns() const { return simLastDiscoveryColumns_; }

    SimAccountIdentityMatch MatchAccountByIccid(const std::string &iccid) override
    {
        const auto *row = Find(iccid);
        return {0, true, row ? std::make_optional(*row) : std::nullopt};
    }

    SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &plan) override
    {
        ++simWriteCount_;
        if (auto probe = std::exchange(simWriteProbe_, {})) {
            probe();
        }
        simLastDiscoveryColumns_ = plan.Columns();
        const auto &fields = plan.simAccountFields_;
        SimSubscriptionId identity {simNextIdentity_};
        if (plan.simExistingSubscription_) {
            identity = *plan.simExistingSubscription_;
        } else {
            ++simNextIdentity_;
            simRows_.insert_or_assign(fields.simIccid_, SimAccountStorageRow {identity, fields.simIccid_,
                fields.simLegacyPosition_, u"", u"", fields.simActive_, fields.simLegacyLabel_, std::nullopt});
        }
        auto &row = simRows_.at(fields.simIccid_);
        row.simLegacyPosition_ = fields.simLegacyPosition_;
        row.simActive_ = fields.simActive_;
        row.simIsEsim_ = fields.simIsEsim_;
        if (fields.simLegacyLabel_) {
            row.simLegacyLabel_ = fields.simLegacyLabel_;
        }
        return {0, identity, true, true, SimEffectKnowledge::ConfirmedApplied,
            SimDiscoveryWriteEvidence {plan.simCall_, plan.Columns(), 0}};
    }

    SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &patch) override
    {
        ++simWriteCount_;
        if (auto probe = std::exchange(simWriteProbe_, {})) {
            probe();
        }
        if (simFailRemovals_) {
            return {-1, false, true};
        }
        for (auto &[iccid, row] : simRows_) {
            if (row.simLegacyPosition_ == patch.simSlot_) {
                row.simLegacyPosition_ = std::nullopt;
                if (patch.simActive_) {
                    row.simActive_ = *patch.simActive_;
                }
                if (patch.simLegacyLabel_) {
                    row.simLegacyLabel_ = patch.simLegacyLabel_;
                }
            }
        }
        return {0, true, true};
    }

    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) override
    {
        ++simLoadCount_;
        if (simFailLoads_) {
            return {request, -1, false, false, {}, {}};
        }
        SimAccountLoadResult result {request, 0, true, true, {}, {}};
        if (simCertifyLoads_) {
            result.simImage_ = SimAccountLoadImage {request, {1, simLoadCount_}, ReloadAllFields, true, false};
        }
        for (const auto &[iccid, row] : simRows_) {
            if (request.simView_ == SimAccountReadView::Historical || row.simLegacyPosition_) {
                result.simRows_.push_back(row);
            }
        }
        return result;
    }

    SimAccountStoreWriteResult WriteDisplayNumber(const SimAccountNumberPatch &) override { return {-1, false, true}; }
    SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &) override
    { return {-1, false, true}; }
    SimAccountStoreWriteResult WriteDisplayName(const SimAccountNamePatch &) override { return {-1, false, true}; }
    SimAccountStoreWriteResult WriteLabel(const SimAccountLabelPatch &) override { return {-1, false, true}; }

private:
    std::function<void()> simWriteProbe_;
    int32_t simNextIdentity_;
    bool simFailLoads_ {false};
    bool simCertifyLoads_ {false};
    bool simFailRemovals_ {false};
    uint32_t simWriteCount_ {0};
    uint32_t simLoadCount_ {0};
    uint16_t simLastDiscoveryColumns_ {0};
    std::map<std::string, SimAccountStorageRow> simRows_;
};

/** @brief Supplies layout facts for the two physical test slots. Account chooses the actual label column. */
std::optional<SimLegacyAccountSlotFacts> PhysicalPairFacts(SimSlotId slot)
{
    using Position = SimLegacyAccountSlotFacts::Position;
    SimLegacyAccountSlotFacts facts {};
    facts.simLayout_ = SimLegacyAccountSlotFacts::Layout::PhysicalPair;
    facts.simLegacyPosition_ = slot == SimSlotId {0} ? Position::First : Position::Second;
    return facts;
}

/**
 * @brief Drives real Target Card and Account services for P1.1-T01 migration and compatibility scenarios.
 */
class P11T01AccountTestDriver final {
public:
    /**
     * @brief Assembles a two-slot physical catalog, Card runtime, Account topology, and compatibility query.
     * @param[in] firstIdentity Initial provider identity allocated to the first discovered row.
     * @param[in] readSlotFacts Device facts, when the test exercises the production default-label policy.
     */
    explicit P11T01AccountTestDriver(int32_t firstIdentity = 1,
        std::function<std::optional<SimLegacyAccountSlotFacts>(SimSlotId)> readSlotFacts = PhysicalPairFacts)
        : simTable_(firstIdentity),
          simCatalog_({
              {SimSlotId {0}, SimEndpointKind::Physical, 1, SimRadioDomainId {"modem-1"},
                  SimVisibilityClass::Ordinary, false},
              {SimSlotId {1}, SimEndpointKind::Physical, 0, SimRadioDomainId {"modem-0"},
                  SimVisibilityClass::Ordinary, false}},
              {2, 2, 2, 2, 2}),
          simTopology_(simCatalog_, simStore_, P11_T01_RUNTIME_EPOCH, readSlotFacts),
          simSessions_(P11_T01_RUNTIME_EPOCH),
          simCardRuntime_(simCatalog_, simSessions_, simTopology_, P11_T01_RUNTIME_EPOCH),
          simRoles_(simCatalog_, simRoleStore_, simRadio_, simOutput_, simTopology_, simCompletion_,
              P11_T01_RUNTIME_EPOCH, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches),
          simQuery_(simTopology_, simCatalog_, [this](SimSlotId slot) {
              const auto state = simCardRuntime_.ReadPhysicalState(slot);
              return state.has_value() && *state != SimPublicCardState::Absent;
          })
    {
        simTopology_.BindRolePlanner(simRoles_);
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({SimGuard::NEIGHBOR_SLOT}, true));
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({SimGuard::OBSERVED_SLOT}, true));
    }

    /** @brief Applies one shared account lifecycle step through Card and Account production entries. */
    bool Apply(const SimGuard::AccountLifecycleStep &step)
    {
        switch (step.simAction_) {
            case SimGuard::LifecycleAction::None:
                return true;
            case SimGuard::LifecycleAction::Insert:
                return InsertCard(step.simSlot_, step.simCard_.simIccid_);
            case SimGuard::LifecycleAction::Remove:
                return RemoveCard(step.simSlot_);
            case SimGuard::LifecycleAction::Reload:
                return ReloadViews();
        }
        return false;
    }

    /** @brief Inserts a physical card with verified ICCID and records physical Ready state. */
    bool InsertCard(int slot, const std::string &iccid)
    {
        const auto session = simCardRuntime_.ObserveVerifiedCard({SimSlotId {slot}, PHYSICAL_APP_KEY},
            ++simGeneration_, iccid);
        if (!session) {
            return false;
        }
        const auto statusDelivery = simCardRuntime_.PrepareStatusRead(SimSlotId {slot});
        if (!statusDelivery) {
            return false;
        }
        statusDelivery(SimPhysicalIccStatus::Ready, SimPhysicalCardType::Usim);
        return simTopology_.FindBinding(SimSlotId {slot}).has_value();
    }

    /** @brief Drives the external remapping notification before the monitor requests cleanup. */
    std::optional<uint64_t> NotifySimSlotsMapping(int slot)
    {
        return simCardRuntime_.NotifySimSlotsMapping({slot});
    }

    /** @brief Inserts a physical card whose application is present (PIN-locked) without identity discovery. */
    bool InsertCardWithoutIdentity(int slot)
    {
        const auto session = simCardRuntime_.ObserveCardApplication({SimSlotId {slot}, PHYSICAL_APP_KEY},
            ++simGeneration_);
        if (!session) {
            return false;
        }
        const auto statusDelivery = simCardRuntime_.PrepareStatusRead(SimSlotId {slot});
        if (!statusDelivery) {
            return false;
        }
        statusDelivery(SimPhysicalIccStatus::Pin, SimPhysicalCardType::Usim);
        return true;
    }

    /**
     * @brief Removes the account binding before publishing physical absence.
     * @param[in] slot Physical slot being removed.
     * @param[in] options Account columns selected for the removal write.
     * @return True when removal and the subsequent Card observation both succeed.
     */
    bool RemoveCard(int slot, const SimLegacyAccountRemovalOptions &options = {})
    {
        if (!ForgetAllData(simTopology_, simStore_, SimSlotId {slot}, options)) {
            return false;
        }
        const auto statusDelivery = simCardRuntime_.PrepareStatusRead(SimSlotId {slot});
        if (!statusDelivery) {
            return false;
        }
        statusDelivery(SimPhysicalIccStatus::Absent, SimPhysicalCardType::Unknown);
        return true;
    }

    /** @brief Reloads Current and Historical views in Legacy order. */
    bool ReloadViews()
    {
        const auto before = simTable_.LoadCount();
        const bool ok = simTopology_.ReloadAccounts(SimAccountReadView::Current).simLegacyReturn_ &&
            simTopology_.ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_;
        return ok && simTable_.LoadCount() >= before + 2;
    }

    /** @brief Transitions the physical card and identity state of @p slot for presence scenarios. */
    bool SetPresence(int slot, SimGuard::PresenceState state)
    {
        switch (state) {
            case SimGuard::PresenceState::Absent:
                return RemoveCard(slot);
            case SimGuard::PresenceState::PresentWithoutIdentity:
                return InsertCardWithoutIdentity(slot);
            case SimGuard::PresenceState::PresentWithAccount:
                return InsertCard(slot, SimGuard::g_simFirstCard.simIccid_);
        }
        return false;
    }

    /** @brief Reads physical presence through SimLegacyAccountQuery::IsValidData. */
    std::string ReadPresence(int slot) const
    {
        return simQuery_.IsValidData(SimSlotId {slot}) ? "present" : "absent";
    }

    /** @brief Reads the active slot of @p card through SimLegacyAccountQuery::GetSlotId. */
    std::string ReadSlot(const SimGuard::LifecycleCard &card) const
    {
        const auto *row = simTable_.Find(card.simIccid_);
        return row ? std::to_string(simQuery_.GetSlotId(row->simSubscription_.simLegacySimId_)) : "no-account";
    }

    /** @brief Reads the account identity bound to @p slot through SimLegacyAccountQuery::GetSimId. */
    std::string ReadIdentity(int slot) const
    {
        return NameOf(simQuery_.GetSimId(SimSlotId {slot}));
    }

    /** @brief Reads the per-slot account lookup through SimLegacyAccountQuery::GetSimAccountInfo. */
    std::string ReadLookup(int slot) const
    {
        const auto lookup = simQuery_.GetSimAccountInfo(SimSlotId {slot}, INCLUDE_PRIVATE);
        switch (lookup.simLookup_) {
            case SimLegacyAccountLookup::SUCCESS:
                return "success " + NameOf(lookup.simAccount_->simSimId_) + " active=" +
                    std::to_string(lookup.simAccount_->simActive_ ? 1 : 0);
            case SimLegacyAccountLookup::NO_CARD:
                return "no-card";
            case SimLegacyAccountLookup::NOT_LOADED:
                return "not-loaded";
            case SimLegacyAccountLookup::SLOT_INVALID:
                return "slot-invalid";
        }
        return "unknown";
    }

    /** @brief Lists active bound accounts through SimLegacyAccountQuery::GetActiveSimAccountInfoList. */
    std::string ReadActive() const
    {
        const auto accounts = simQuery_.GetActiveSimAccountInfoList(INCLUDE_PRIVATE);
        if (accounts.empty()) {
            return "no-card";
        }
        std::string text;
        for (const auto &account : accounts) {
            text += (text.empty() ? "" : " ") + NameOf(account.simSimId_) + "@" +
                std::to_string(account.simSlotIndex_);
        }
        return "[" + text + "]";
    }

    /** @brief Reads the persisted slot, active flag, and label of @p card from the account table. */
    std::string ReadStored(const SimGuard::LifecycleCard &card) const
    {
        const auto *row = simTable_.Find(card.simIccid_);
        if (!row) {
            return "no-row";
        }
        return std::to_string(row->simLegacyPosition_ ? row->simLegacyPosition_->simLegacySlotId_ : -1) + "/" +
            std::to_string(row->simActive_ ? 1 : 0) + "/" + std::to_string(row->simLegacyLabel_.value_or(0));
    }

    /** @brief Exposes the in-memory table for sparse-ID seeding and side-effect checks. */
    FakeP11T01AccountTable &Table() { return simTable_; }

    /** @brief Exposes the Account topology service for direct projection and reload checks. */
    SimTopologyService &Topology() { return simTopology_; }

    /** @brief Exposes the immutable slot catalog. */
    const SimSlotCatalog &Catalog() const { return simCatalog_; }

    /** @brief Exposes the compatibility query adapter under test. */
    const SimLegacyAccountQuery &Query() const { return simQuery_; }

private:
    std::string NameOf(int32_t simId) const
    {
        for (const auto &card : SimGuard::g_simLifecycleCards) {
            const auto *row = simTable_.Find(card.simIccid_);
            if (row && row->simSubscription_.simLegacySimId_ == simId) {
                return card.simName_;
            }
        }
        return simId == -1 ? "none" : "unknown " + std::to_string(simId);
    }

    FakeP11T01AccountTable simTable_;
    StubRejectingRemovalMetadataPort simMetadata_;
    SimAccountStoreAdapter simStore_ {simTable_, simMetadata_};
    SimSlotCatalog simCatalog_;
    SimTopologyService simTopology_;
    SimSessionRegistry simSessions_;
    SimCardObservationRuntime simCardRuntime_;
    FakeAssignmentParameterPort simParameters_;
    SimAssignmentStoreAdapter simRoleStore_ {simParameters_};
    RecordingRadioExecutionPort simRadio_;
    RecordingAssignmentOutputPort simOutput_;
    RecordingLegacyIntCompletionPort simCompletion_;
    SimAssignmentService simRoles_;
    SimLegacyAccountQuery simQuery_;
    uint64_t simGeneration_ {0};
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.PreservesCharacterizedBehavior
// business: P1.1-T01 稀疏身份 7/101 的活动槽查询、首命中、历史无绑定保留（CD-04）、原槽被占与独立 Reload 视图
// preconditions: 两物理槽装配完成，先验稀疏行 7 与 101 含名称/号码；Card 与 Account 实对象协同运行于受控内存表之上
// level: service_integration
// entry_type: direct_service
// production_entry: SimLegacyAccountQuery::GetSlotId
// production_source: account/topology_service.cpp
// call_chain: SimLegacyAccountQuery::GetSlotId → SimTopologyService::FindBinding → SimTopologyService::ReadAccount → SimLegacyAccountQuery::GetSimId → SimLegacyAccountQuery::GetTargetSimId → SimLegacyAccountQuery::ReadHistoricalAccount → ForgetAllData
// test_doubles: FakeP11T01AccountTable → SimAccountStore；PhysicalPairFacts → 双物理槽 Device 事实；FakeAssignmentParameterPort、RecordingRadioExecutionPort、RecordingAssignmentOutputPort、RecordingLegacyIntCompletionPort → 角色与输出端口
// assertions: 验证无卡优先于账户槽非法，已加载账户列表按缓存判定，denied 脱敏，inactive 拔卡清除槽位并按约定重置存储 active，Historical 保留稀疏账户，读路径零写表
// breakpoints: account/topology_service.cpp#SimLegacyAccountQuery::GetSlotId | account/topology_service.cpp#SimLegacyAccountQuery::GetTargetSimId | account/topology_service.cpp#ForgetAllData
// coverage_boundary: 覆盖 Account/Card 协同查询、解绑与独立重载契约；真实 DataShare Provider 桥接与 IPC 归后续任务
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, PreservesCharacterizedBehavior)
{
    P11T01AccountTestDriver driver(7);
    const std::string iccidSeven = "89860000000000000007";
    const std::string iccidOneOhOne = "89860000000000000101";

    // Seed sparse provider rows (7 and 101) without slot positions; discovery must bind and populate them.
    driver.Table().SeedRow({SimSubscriptionId {7}, iccidSeven, std::nullopt, u"CardSeven", u"13800000007", true,
        std::nullopt, std::nullopt});
    driver.Table().SeedRow({SimSubscriptionId {101}, iccidOneOhOne, std::nullopt, u"CardOneOhOne", u"13800000101",
        true, std::nullopt, std::nullopt});

    // Empty initial state: no card present, no bindings, GetTargetSimId initializes output to 0.
    const auto &query = driver.Query();
    EXPECT_FALSE(query.IsValidData(SimSlotId {0}));
    EXPECT_FALSE(query.IsValidData(SimSlotId {-1}));
    EXPECT_EQ(query.GetSlotId(7), -1);
    EXPECT_EQ(query.GetSlotId(101), -1);
    EXPECT_EQ(query.GetSimId(SimSlotId {0}), -1);
    EXPECT_EQ(query.GetSimAccountInfo(SimSlotId {0}, INCLUDE_PRIVATE).simLookup_, SimLegacyAccountLookup::NO_CARD);
    EXPECT_EQ(query.GetSimAccountInfo(SimSlotId {-1}, INCLUDE_PRIVATE).simLookup_, SimLegacyAccountLookup::NO_CARD);
    EXPECT_EQ(query.GetSimAccountInfo(SimSlotId {9}, INCLUDE_PRIVATE).simLookup_, SimLegacyAccountLookup::NO_CARD);
    const SimLegacyAccountQuery cardWithoutAccountSlot(driver.Topology(), driver.Catalog(), [](SimSlotId slot) {
        return slot == SimSlotId {9};
    });
    const auto unavailable = cardWithoutAccountSlot.GetSimAccountInfo(SimSlotId {9}, INCLUDE_PRIVATE);
    EXPECT_EQ(unavailable.simLookup_, SimLegacyAccountLookup::SLOT_INVALID);
    EXPECT_FALSE(unavailable.simAccount_.has_value());
    EXPECT_TRUE(query.GetActiveSimAccountInfoList(INCLUDE_PRIVATE).empty());
    const auto emptyTarget = query.GetTargetSimId(SimSlotId {0});
    EXPECT_FALSE(emptyTarget.simValid_);
    EXPECT_EQ(emptyTarget.simSimId_, 0);
    const auto invalidTarget = query.GetTargetSimId(SimSlotId {-1});
    EXPECT_FALSE(invalidTarget.simValid_);
    EXPECT_EQ(invalidTarget.simSimId_, 0);
    const auto pastLastSlot = query.GetTargetSimId(SimSlotId {2});
    EXPECT_FALSE(pastLastSlot.simValid_);
    EXPECT_EQ(pastLastSlot.simSimId_, 0);
    EXPECT_EQ(cardWithoutAccountSlot.GetSimId(SimSlotId {9}, INCLUDE_PRIVATE), -1);
    const auto writesWithoutIdentity = driver.Table().WriteCount();
    const auto loadsWithoutIdentity = driver.Table().LoadCount();

    // Physical card present without identity must return NOT_LOADED and zeroed GetTargetSimId.
    ASSERT_TRUE(driver.InsertCardWithoutIdentity(0));
    EXPECT_TRUE(query.IsValidData(SimSlotId {0}));
    EXPECT_EQ(query.GetSimAccountInfo(SimSlotId {0}, INCLUDE_PRIVATE).simLookup_, SimLegacyAccountLookup::NOT_LOADED);
    EXPECT_EQ(query.GetSimId(SimSlotId {0}), -1);
    const auto unloadedTarget = query.GetTargetSimId(SimSlotId {0});
    EXPECT_FALSE(unloadedTarget.simValid_);
    EXPECT_EQ(unloadedTarget.simSimId_, 0);
    ASSERT_TRUE(driver.RemoveCard(0));
    EXPECT_EQ(driver.Table().WriteCount(), writesWithoutIdentity + 1);
    EXPECT_EQ(driver.Table().LoadCount(), loadsWithoutIdentity + 2);
    const auto *unboundSeven = driver.Table().Find(iccidSeven);
    ASSERT_NE(unboundSeven, nullptr);
    EXPECT_FALSE(unboundSeven->simLegacyPosition_);

    // Insert sparse accounts 7@0 and 101@1; verify default physical labels, active slot lookup, and privacy stripping.
    ASSERT_TRUE(driver.InsertCard(0, iccidSeven));
    ASSERT_TRUE(driver.InsertCard(1, iccidOneOhOne));
    EXPECT_EQ(DefaultLegacyPhysicalSlotLabel(driver.Catalog(), SimSlotId {0}), std::optional<int32_t>(1));
    EXPECT_EQ(DefaultLegacyPhysicalSlotLabel(driver.Catalog(), SimSlotId {1}), std::optional<int32_t>(2));
    EXPECT_EQ(DefaultLegacyPhysicalSlotLabel(driver.Catalog(), SimSlotId {99}), std::nullopt);

    const uint32_t writesBeforeReads = driver.Table().WriteCount();
    EXPECT_EQ(query.GetSlotId(7), 0);
    EXPECT_EQ(query.GetSlotId(101), 1);
    EXPECT_EQ(query.GetSlotId(42), -1);
    EXPECT_EQ(query.GetSimId(SimSlotId {0}), 7);
    EXPECT_EQ(query.GetSimId(SimSlotId {0}, SimLegacyAccountPrivacy::INCLUDE_PRIVATE_FIELDS), 7);
    EXPECT_EQ(query.GetSimId(SimSlotId {1}), 101);
    EXPECT_EQ(query.GetTargetSimId(SimSlotId {0}).simSimId_, 7);
    EXPECT_TRUE(query.GetTargetSimId(SimSlotId {0}).simValid_);
    EXPECT_EQ(query.GetTargetSimId(SimSlotId {1}).simSimId_, 101);
    EXPECT_TRUE(query.GetTargetSimId(SimSlotId {1}).simValid_);

    const auto allowedZero = query.GetSimAccountInfo(SimSlotId {0}, INCLUDE_PRIVATE);
    ASSERT_EQ(allowedZero.simLookup_, SimLegacyAccountLookup::SUCCESS);
    ASSERT_TRUE(allowedZero.simAccount_.has_value());
    EXPECT_EQ(allowedZero.simAccount_->simSimId_, 7);
    EXPECT_EQ(allowedZero.simAccount_->simDisplayName_, u"CardSeven");
    EXPECT_EQ(allowedZero.simAccount_->simDisplayNumber_, u"13800000007");
    EXPECT_EQ(allowedZero.simAccount_->simLegacyLabel_, std::optional<int32_t>(1));

    const auto deniedZero = query.GetSimAccountInfo(SimSlotId {0}, HIDE_PRIVATE);
    ASSERT_EQ(deniedZero.simLookup_, SimLegacyAccountLookup::SUCCESS);
    ASSERT_TRUE(deniedZero.simAccount_.has_value());
    EXPECT_EQ(deniedZero.simAccount_->simDisplayName_, u"CardSeven");
    EXPECT_TRUE(deniedZero.simAccount_->simDisplayNumber_.empty());

    const auto activeList = query.GetActiveSimAccountInfoList(HIDE_PRIVATE);
    ASSERT_EQ(activeList.size(), 2U);
    EXPECT_EQ(activeList[0].simSimId_, 7);
    EXPECT_EQ(activeList[0].simSlotIndex_, 0);
    EXPECT_TRUE(activeList[0].simDisplayNumber_.empty());
    EXPECT_EQ(activeList[1].simSimId_, 101);
    EXPECT_EQ(activeList[1].simSlotIndex_, 1);
    EXPECT_TRUE(activeList[1].simDisplayNumber_.empty());
    const SimLegacyAccountQuery absentBeforeReload(driver.Topology(), driver.Catalog(),
        [](SimSlotId) { return false; });
    EXPECT_EQ(absentBeforeReload.GetSimAccountInfo(SimSlotId {0}, INCLUDE_PRIVATE).simLookup_,
        SimLegacyAccountLookup::NO_CARD);
    EXPECT_EQ(absentBeforeReload.GetActiveSimAccountInfoList(HIDE_PRIVATE).size(), activeList.size());
    EXPECT_EQ(driver.Table().WriteCount(), writesBeforeReads);

    // Deactivating 101 excludes it from GetSlotId and active list, while GetSimId and GetTargetSimId still resolve it.
    const auto currentOneOhOne = driver.Topology().ReadAccount(SimSubscriptionId {101}, SimAccountReadView::Current);
    ASSERT_TRUE(currentOneOhOne.has_value());
    ASSERT_EQ(driver.Topology().AcceptActivationProjection(SimSubscriptionId {101}, SimAccountReadView::Current,
        currentOneOhOne->simFields_.simActive_, false), SimAccountAcceptance::Accepted);
    EXPECT_EQ(query.GetSlotId(101), -1);
    EXPECT_EQ(query.GetSimId(SimSlotId {1}), 101);
    const auto inactiveTarget = query.GetTargetSimId(SimSlotId {1});
    EXPECT_TRUE(inactiveTarget.simValid_);
    EXPECT_EQ(inactiveTarget.simSimId_, 101);
    const auto activeAfterDeactivate = query.GetActiveSimAccountInfoList(INCLUDE_PRIVATE);
    ASSERT_EQ(activeAfterDeactivate.size(), 1U);
    EXPECT_EQ(activeAfterDeactivate[0].simSimId_, 7);

    // Removing card 7 clears its binding while Historical retains sparse account 7 unbound (CD-04).
    ASSERT_TRUE(driver.RemoveCard(0));
    EXPECT_EQ(query.GetSlotId(7), -1);
    EXPECT_EQ(query.GetSimId(SimSlotId {0}), -1);
    EXPECT_EQ(query.GetSimAccountInfo(SimSlotId {0}, INCLUDE_PRIVATE).simLookup_, SimLegacyAccountLookup::NO_CARD);
    const auto removedTarget = query.GetTargetSimId(SimSlotId {0});
    EXPECT_FALSE(removedTarget.simValid_);
    EXPECT_EQ(removedTarget.simSimId_, 0);
    const auto histSeven = query.ReadHistoricalAccount(SimSubscriptionId {7}, INCLUDE_PRIVATE);
    ASSERT_TRUE(histSeven.has_value());
    EXPECT_EQ(histSeven->simSimId_, 7);
    EXPECT_EQ(histSeven->simSlotIndex_, -1);
    EXPECT_EQ(histSeven->simDisplayNumber_, u"13800000007");
    const auto histSevenDenied = query.ReadHistoricalAccount(SimSubscriptionId {7}, HIDE_PRIVATE);
    ASSERT_TRUE(histSevenDenied.has_value());
    EXPECT_TRUE(histSevenDenied->simDisplayNumber_.empty());

    // Move card 101 into slot 0 (occupying 7's original slot): 101 is active at slot 0; 7 remains Historical unbound.
    const auto *storedOneOhOne = driver.Table().Find(iccidOneOhOne);
    ASSERT_NE(storedOneOhOne, nullptr);
    auto inactiveRow = *storedOneOhOne;
    inactiveRow.simActive_ = false;
    driver.Table().SeedRow(inactiveRow);
    ASSERT_TRUE(driver.RemoveCard(1));
    const auto *removedOneOhOne = driver.Table().Find(iccidOneOhOne);
    ASSERT_NE(removedOneOhOne, nullptr);
    EXPECT_FALSE(removedOneOhOne->simLegacyPosition_.has_value());
    EXPECT_TRUE(removedOneOhOne->simActive_);
    EXPECT_EQ(removedOneOhOne->simLegacyLabel_, std::optional<int32_t>(-1));
    ASSERT_TRUE(driver.InsertCard(0, iccidOneOhOne));
    EXPECT_EQ(query.GetSlotId(101), 0);
    EXPECT_EQ(query.GetSimId(SimSlotId {0}), 101);
    EXPECT_EQ(query.GetSlotId(7), -1);
    const auto histOneOhOne = query.ReadHistoricalAccount(SimSubscriptionId {101}, INCLUDE_PRIVATE);
    ASSERT_TRUE(histOneOhOne.has_value());
    EXPECT_EQ(histOneOhOne->simSlotIndex_, 0);
    const auto histSevenStillUnbound = query.ReadHistoricalAccount(SimSubscriptionId {7}, INCLUDE_PRIVATE);
    ASSERT_TRUE(histSevenStillUnbound.has_value());
    EXPECT_EQ(histSevenStillUnbound->simSlotIndex_, -1);

    // Current and Historical reloads remain independent; a failed reload preserves both existing views.
    driver.Table().SetStoredName(iccidOneOhOne, u"ReloadedOneOhOne");
    ASSERT_TRUE(driver.Topology().ReloadAccounts(SimAccountReadView::Current).simLegacyReturn_);
    const auto currentAfterReload = query.GetSimAccountInfo(SimSlotId {0}, INCLUDE_PRIVATE);
    ASSERT_EQ(currentAfterReload.simLookup_, SimLegacyAccountLookup::SUCCESS);
    EXPECT_EQ(currentAfterReload.simAccount_->simDisplayName_,
        u"ReloadedOneOhOne");
    const auto histBeforeReload = query.ReadHistoricalAccount(SimSubscriptionId {101}, INCLUDE_PRIVATE);
    ASSERT_TRUE(histBeforeReload.has_value());
    EXPECT_EQ(histBeforeReload->simDisplayName_, u"CardOneOhOne");

    ASSERT_TRUE(driver.Topology().ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    const auto histAfterReload = query.ReadHistoricalAccount(SimSubscriptionId {101}, INCLUDE_PRIVATE);
    ASSERT_TRUE(histAfterReload.has_value());
    EXPECT_EQ(histAfterReload->simDisplayName_, u"ReloadedOneOhOne");

    driver.Table().SetStoredName(iccidOneOhOne, u"FailedReloadShouldNotLeak");
    driver.Table().FailLoads(true);
    EXPECT_FALSE(driver.Topology().ReloadAccounts(SimAccountReadView::Current).simLegacyReturn_);
    EXPECT_FALSE(driver.Topology().ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    EXPECT_EQ(query.GetSimAccountInfo(SimSlotId {0}, INCLUDE_PRIVATE).simAccount_->simDisplayName_,
        u"ReloadedOneOhOne");
    EXPECT_EQ(query.ReadHistoricalAccount(SimSubscriptionId {101}, INCLUDE_PRIVATE)->simDisplayName_,
        u"ReloadedOneOhOne");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.PhysicalLabelFallbackUsesCatalogOrderAcrossSparseSlots
// business: 默认物理标签的本地顺序计算使用配置顺序，跳过非物理端点
// preconditions: 乱序稀疏槽号之间混有物理、受限物理及 eUICC 端点
// level: production_function_unit
// entry_type: direct_function
// production_entry: DefaultLegacyPhysicalSlotLabel
// production_source: account/topology_service.cpp
// call_chain: DefaultLegacyPhysicalSlotLabel → SimSlotCatalog::Slots
// test_doubles: 无
// assertions: 物理槽号 9 和 2 分别得到 1 和 2，eUICC 和未登记槽不生成标签
// breakpoints: account/topology_service.cpp#DefaultLegacyPhysicalSlotLabel
// coverage_boundary: 仅验证现有物理顺序辅助函数，设备配置和真实默认标签策略待生产接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, PhysicalLabelFallbackUsesCatalogOrderAcrossSparseSlots)
{
    const SimSlotCatalog catalog({
        {{9}, SimEndpointKind::Physical, 0, SimRadioDomainId {"modem-0"}, SimVisibilityClass::Ordinary, false},
        {{17}, SimEndpointKind::EuiccCapable, 2, SimRadioDomainId {"modem-2"}, SimVisibilityClass::Ordinary, false},
        {{2}, SimEndpointKind::RestrictedPhysical, 1, SimRadioDomainId {"modem-1"},
            SimVisibilityClass::Ordinary, false}},
        {3, 3, 3, 3, 3});
    EXPECT_EQ(DefaultLegacyPhysicalSlotLabel(catalog, {9}), 1);
    EXPECT_EQ(DefaultLegacyPhysicalSlotLabel(catalog, {2}), 2);
    EXPECT_FALSE(DefaultLegacyPhysicalSlotLabel(catalog, {17}));
    EXPECT_FALSE(DefaultLegacyPhysicalSlotLabel(catalog, {4}));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.DiscoveryOmitsUnspecifiedLabelFromProviderWrite
// business: 账户重插未提供标签时保留已有标签并省略持久化标签列
// preconditions: 账户库含当前 ICCID 的历史行和标签，观察不提供标签
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → SimAccountStore::WriteDiscoveredAccount → SimTopologyService::PublishDiscoveredAccount
// test_doubles: FakeP11T01AccountTable → SimAccountStore；StubRejectingRemovalMetadataPort → SimAccountMetadataProviderPort
// assertions: 重插建立原订阅绑定，写入位置列并省略标签列，库和两个读视图保留已有标签
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::PublishDiscoveredAccount
// coverage_boundary: 覆盖 Host 写计划和读视图，产品参数来源与实际 Provider 留待联验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, DiscoveryOmitsUnspecifiedLabelFromProviderWrite)
{
    const SimSubscriptionId subscription {41};
    const SimSlotId slot {1};
    const std::string iccid = "89860000000000000041";
    P11T01AccountTestDriver driver(1, {});
    driver.Table().SeedRow({subscription, iccid, std::nullopt, u"Reinserted", u"", true, 5, std::nullopt});

    const SimSessionRef session {P11_T01_RUNTIME_EPOCH, {slot, PHYSICAL_APP_KEY}, 1};
    const SimCardDiscoveryObservation observation {session, 1, iccid};
    ASSERT_TRUE(driver.Topology().DiscoverAccount(observation).simBindingAccepted_);
    EXPECT_NE(driver.Table().LastDiscoveryColumns() & DiscoveryPosition, 0u);
    EXPECT_EQ(driver.Table().LastDiscoveryColumns() & DiscoveryLabel, 0u);
    const auto *stored = driver.Table().Find(iccid);
    ASSERT_NE(stored, nullptr);
    EXPECT_EQ(stored->simLegacyPosition_, std::optional<SimSlotId>(slot));
    EXPECT_EQ(stored->simLegacyLabel_, 5);
    for (const auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        const auto account = driver.Topology().ReadAccount(subscription, view);
        ASSERT_TRUE(account);
        EXPECT_EQ(account->simLegacyLabel_, 5);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.DiscoveryReadsStoredLabelWhenHistoryHasNoLabel
// business: 重插已有账户时，历史缓存未知的标签可从本次 Provider 匹配结果读取
// preconditions: 历史先载入无标签行，随后存储端有明确标签，观察仍不要求写标签
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → SimTopologyService::PublishDiscoveredAccount ⇢ 后续输入/回执：SimTopologyService::ReloadAccounts
// test_doubles: FakeP11T01AccountTable → SimAccountStore；StubRejectingRemovalMetadataPort → SimAccountMetadataProviderPort
// assertions: Target 发现写入不带标签列，重新生成的 Current 采用已匹配的存量标签，Historical 独立重载后取得同一标签
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::PublishDiscoveredAccount
// coverage_boundary: Host 账户发现与重载，设备标签事实和真实 Provider 由产品联验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, DiscoveryReadsStoredLabelWhenHistoryHasNoLabel)
{
    const SimSubscriptionId subscription {41};
    const SimSlotId slot {1};
    const std::string iccid = "89860000000000000041";
    P11T01AccountTestDriver driver(1, {});
    SimAccountStorageRow row {subscription, iccid, std::nullopt, u"Reinserted", u"", true,
        std::nullopt, std::nullopt};
    driver.Table().SeedRow(row);
    ASSERT_TRUE(driver.Topology().ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    const auto before = driver.Topology().ReadAccount(subscription, SimAccountReadView::Historical);
    ASSERT_TRUE(before);
    EXPECT_FALSE(before->simLegacyLabel_);

    row.simLegacyLabel_ = 5;
    driver.Table().SeedRow(row);
    const SimSessionRef session {P11_T01_RUNTIME_EPOCH, {slot, PHYSICAL_APP_KEY}, 1};
    ASSERT_TRUE(driver.Topology().DiscoverAccount({session, 1, iccid}).simBindingAccepted_);
    EXPECT_EQ(driver.Table().LastDiscoveryColumns() & DiscoveryLabel, 0u);
    const auto current = driver.Topology().ReadAccount(subscription, SimAccountReadView::Current);
    ASSERT_TRUE(current);
    EXPECT_EQ(current->simLegacyLabel_, 5);

    ASSERT_TRUE(driver.Topology().ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    const auto reloaded = driver.Topology().ReadAccount(subscription, SimAccountReadView::Historical);
    ASSERT_TRUE(reloaded);
    EXPECT_EQ(reloaded->simLegacyLabel_, 5);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.RemovalHonorsIndependentLabelAndActiveOptions
// business: 拔卡写计划独立控制标签列和激活列，同时释放原绑定
// preconditions: 双槽各有一个账户，被拔卡的账户行已设为 inactive 且标签为 5
// level: service_integration
// entry_type: direct_service
// production_entry: ForgetAllData
// production_source: account/topology_service.cpp
// call_chain: ForgetAllData → SimAccountStoreAdapter::WriteRemoval → SimTopologyService::AcceptCardRemoval → SimTopologyService::ReloadAccounts
// test_doubles: FakeP11T01AccountTable → SimAccountStore；StubRejectingRemovalMetadataPort → SimAccountMetadataProviderPort
// assertions: 四种列组合分别保留或重置原值，均只清除原槽绑定并保留历史行，邻槽保持稳定
// breakpoints: account/topology_service.cpp#ForgetAllData | account/account_store_adapter.cpp#SimAccountStoreAdapter::WriteRemoval
// coverage_boundary: Host 验证给定开关的列处理，产品开关计算和按槽谓词由实际 Provider 联验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, RemovalHonorsIndependentLabelAndActiveOptions)
{
    constexpr int32_t originalLabel = 5;
    constexpr int32_t clearedLabel = -1;
    const std::string removedIccid = "89860000000000000007";
    const std::string neighborIccid = "89860000000000000008";
    const SimLegacyAccountRemovalOptions combinations[] = {{false, false}, {true, false}, {false, true}, {true, true}};
    for (const auto &options : combinations) {
        SCOPED_TRACE(::testing::Message()
            << "label=" << options.simUpdateLabel_ << " active=" << options.simUpdateActive_);
        P11T01AccountTestDriver driver(7);
        ASSERT_TRUE(driver.InsertCard(0, removedIccid));
        ASSERT_TRUE(driver.InsertCard(1, neighborIccid));
        const auto *original = driver.Table().Find(removedIccid);
        const auto *neighbor = driver.Table().Find(neighborIccid);
        ASSERT_NE(original, nullptr);
        ASSERT_NE(neighbor, nullptr);
        const auto neighborBefore = *neighbor;
        auto inactive = *original;
        inactive.simActive_ = false;
        inactive.simLegacyLabel_ = originalLabel;
        driver.Table().SeedRow(inactive);

        ASSERT_TRUE(driver.RemoveCard(0, options));
        const auto *stored = driver.Table().Find(removedIccid);
        ASSERT_NE(stored, nullptr);
        EXPECT_FALSE(stored->simLegacyPosition_);
        EXPECT_EQ(stored->simLegacyLabel_, options.simUpdateLabel_ ? clearedLabel : originalLabel);
        EXPECT_EQ(stored->simActive_, options.simUpdateActive_);
        EXPECT_FALSE(driver.Topology().FindBinding({0}));
        const auto history = driver.Query().ReadHistoricalAccount(inactive.simSubscription_, INCLUDE_PRIVATE);
        ASSERT_TRUE(history);
        EXPECT_EQ(history->simSlotIndex_, -1);
        const auto *neighborAfter = driver.Table().Find(neighborIccid);
        ASSERT_NE(neighborAfter, nullptr);
        EXPECT_EQ(neighborAfter->simLegacyLabel_, neighborBefore.simLegacyLabel_);
        EXPECT_EQ(neighborAfter->simActive_, neighborBefore.simActive_);
        EXPECT_EQ(driver.Query().GetSimId({1}), neighborBefore.simSubscription_.simLegacySimId_);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.DeviceFactsDriveLabelsAndSlotWideRemoval
// business: 设备 SIM 布局决定新卡标签；无当前 Binding 时按槽清理陈旧账户
// preconditions: 双槽目录及可控 Device 事实，账户库能保存并区分多个同槽持久行
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → SimAccountStoreAdapter::WriteDiscoveredAccount ⇢ SimTopologyService::ForgetSlotAccounts → SimTopologyService::RemoveSlotAccounts → SimAccountStoreAdapter::WriteRemoval
// test_doubles: FakeP11T01AccountTable → SimAccountStore；受控 Device 事实读取函数
// assertions: 双物理、物理和 eSIM 混合、MEP/TSTS 厂商覆盖及占位标签；同槽所有陈旧行更新，邻槽保留
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ForgetSlotAccounts
// coverage_boundary: Host 的 Account 生产策略和 Provider 写计划，设备事实读取由 Host 提供
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, DeviceFactsDriveLabelsAndSlotWideRemoval)
{
    using Layout = SimLegacyAccountSlotFacts::Layout;
    using Position = SimLegacyAccountSlotFacts::Position;
    SimLegacyAccountSlotFacts facts {Layout::PhysicalPair, Position::First, false, false, false, std::nullopt,
        false, false};
    const auto readFacts = [&](SimSlotId slot) {
        auto snapshot = facts;
        snapshot.simLegacyPosition_ = slot == SimSlotId {0} ? Position::First : Position::Second;
        return std::make_optional(snapshot);
    };
    const auto verifyLabel = [&](int slot, const char *iccid, int expected) {
        P11T01AccountTestDriver driver(7, readFacts);
        ASSERT_TRUE(driver.InsertCard(slot, iccid));
        const auto *row = driver.Table().Find(iccid);
        ASSERT_NE(row, nullptr);
        EXPECT_EQ(row->simLegacyLabel_, expected);
    };
    verifyLabel(1, "89860000000000000007", 2);
    facts.simLayout_ = Layout::SecondPhysicalAndEsim;
    verifyLabel(0, "89860000000000000007", 2);
    verifyLabel(1, "89860000000000000007", 1);
    // A mixed layout omits the second slot's label on update, even when it has a stored value.
    P11T01AccountTestDriver mixed(7, readFacts);
    constexpr auto knownCard = "89860000000000000011";
    mixed.Table().SeedRow({{11}, knownCard, std::nullopt, u"", u"", true, 5, std::nullopt});
    ASSERT_TRUE(mixed.InsertCard(1, knownCard));
    EXPECT_EQ(mixed.Table().LastDiscoveryColumns() & DiscoveryLabel, 0u);
    EXPECT_EQ(mixed.Table().Find(knownCard)->simLegacyLabel_, 5);

    facts.simSupportsMep_ = true;
    verifyLabel(1, "89860000000000000007", 2);
    facts.simTstsMode_ = true;
    facts.simVendorLabel_ = 3;
    verifyLabel(1, "89860000000000000007", 3);
    verifyLabel(1, "emptyiccid1", -1);
    // Legacy UpdateDataByIccId does not use the MEP/TSTS insertion rule.
    P11T01AccountTestDriver reinserted(7, readFacts);
    reinserted.Table().SeedRow({{11}, knownCard, std::nullopt, u"", u"", true, 5, std::nullopt});
    ASSERT_TRUE(reinserted.InsertCard(0, knownCard));
    EXPECT_NE(reinserted.Table().LastDiscoveryColumns() & DiscoveryLabel, 0u);
    EXPECT_EQ(reinserted.Table().Find(knownCard)->simLegacyLabel_, 2);

    constexpr auto removed = "89860000000000000007";
    constexpr auto stale = "89860000000000000008";
    constexpr auto neighbor = "89860000000000000009";
    P11T01AccountTestDriver driver(7, readFacts);
    ASSERT_TRUE(driver.InsertCard(0, removed));
    ASSERT_TRUE(driver.InsertCard(1, neighbor));
    const auto *row = driver.Table().Find(removed);
    ASSERT_NE(row, nullptr);
    auto staleRow = *row;
    staleRow.simSubscription_ = {77};
    staleRow.simIccid_ = stale;
    staleRow.simActive_ = false;
    const auto binding = driver.Topology().FindBinding({0});
    ASSERT_TRUE(binding);
    driver.Topology().AcceptCardRemoval(*binding);
    driver.Table().SeedRow(staleRow);
    facts.simMappingInProgress_ = true;
    EXPECT_TRUE(driver.Topology().ForgetSlotAccounts({0}));
    EXPECT_FALSE(driver.Table().Find(removed)->simLegacyPosition_);
    EXPECT_FALSE(driver.Table().Find(stale)->simLegacyPosition_);
    EXPECT_FALSE(driver.Table().Find(stale)->simActive_);
    EXPECT_EQ(driver.Table().Find(stale)->simLegacyLabel_, 3);
    EXPECT_EQ(driver.Table().Find(neighbor)->simLegacyPosition_, SimSlotId {1});

    facts.simMappingInProgress_ = false;
    for (bool failFirst : {false, true}) {
        P11T01AccountTestDriver remap(7, readFacts);
        ASSERT_TRUE(remap.InsertCard(0, removed));
        ASSERT_TRUE(remap.InsertCard(1, neighbor));
        auto inactive = *remap.Table().Find(removed);
        inactive.simActive_ = false;
        remap.Table().SeedRow(inactive);
        const auto sequence = remap.NotifySimSlotsMapping(0);
        ASSERT_TRUE(sequence);
        EXPECT_FALSE(remap.Topology().ForgetRemappedSlot({0}, *sequence + 1));
        EXPECT_FALSE(remap.NotifySimSlotsMapping(0));
        EXPECT_FALSE(remap.Topology().FindBinding({0}));
        EXPECT_TRUE(remap.Topology().FindBinding({1}));
        ASSERT_TRUE(remap.Topology().ForgetSlotAccounts({1}));
        EXPECT_EQ(remap.Table().Find(neighbor)->simLegacyLabel_, -1);
        if (failFirst) {
            remap.Table().FailRemovals(true);
            EXPECT_FALSE(remap.Topology().ForgetRemappedSlot({0}, *sequence));
            remap.Table().FailRemovals(false);
        }
        ASSERT_TRUE(failFirst ? remap.Topology().ForgetSlotAccounts({0}) :
            remap.Topology().ForgetRemappedSlot({0}, *sequence));
        EXPECT_FALSE(remap.Topology().ForgetRemappedSlot({0}, *sequence));
        EXPECT_EQ(remap.Table().Find(removed)->simLegacyLabel_, failFirst ? -1 : 3);
        EXPECT_TRUE(remap.Table().Find(removed)->simActive_);
    }

    P11T01AccountTestDriver replacement(7, readFacts);
    ASSERT_TRUE(replacement.InsertCard(0, removed));
    const auto obsolete = replacement.NotifySimSlotsMapping(0);
    ASSERT_TRUE(obsolete);
    ASSERT_TRUE(replacement.InsertCard(0, neighbor));
    EXPECT_FALSE(replacement.Topology().ForgetRemappedSlot({0}, *obsolete));
    EXPECT_EQ(replacement.Table().Find(neighbor)->simLegacyPosition_, SimSlotId {0});

    // When MEP is enabled the departing eSIM may no longer have a readable ATR.
    P11T01AccountTestDriver cached(7, readFacts);
    facts.simIsEsim_ = true;
    ASSERT_TRUE(cached.InsertCard(0, removed));
    ASSERT_TRUE(cached.Topology().ReloadAccounts(SimAccountReadView::Current).simLegacyReturn_);
    facts.simIsEsim_ = false;
    ASSERT_TRUE(cached.Topology().ForgetSlotAccounts({0}));
    EXPECT_EQ(cached.Table().Find(removed)->simLegacyLabel_, 1);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.RemovalExcludesOnlySameSlotDiscovery
// business: 拔卡清理与同槽发现互斥，其他槽可独立发现
// preconditions: 注册后尚未入库的发现与已进入 Provider 的发现分别遇到拔卡
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::ForgetSlotAccounts
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::ForgetSlotAccounts → SimTopologyService::RemoveSlotAccounts → SimAccountStoreAdapter::WriteRemoval
// test_doubles: FakeP11T01AccountTable → SimAccountStore
// assertions: 同槽重入被拒绝，旧观察失效，邻槽可写，失败后可以重试
// breakpoints: account/topology_service.cpp#SimTopologyService::ForgetSlotAccounts | account/topology_service.cpp#SimTopologyService::RemoveSlotAccounts | account/topology_service.cpp#SimTopologyService::AdmitDiscovery
// coverage_boundary: Provider 同步交错与原观察失效
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, RemovalExcludesOnlySameSlotDiscovery)
{
    bool available = true;
    P11T01AccountTestDriver driver(7, [&](SimSlotId) -> std::optional<SimLegacyAccountSlotFacts> {
        return available ? std::make_optional(SimLegacyAccountSlotFacts {}) : std::nullopt;
    });
    auto &accounts = driver.Topology();
    const SimSlotId slot {0};
    const SimSessionRef session {P11_T01_RUNTIME_EPOCH, {slot, PHYSICAL_APP_KEY}, 1};
    const SimCardDiscoveryObservation stale {session, 1, "89860000000000000007"};
    ASSERT_TRUE(accounts.RegisterCardDiscoveryObservation(stale));
    driver.Table().OnNextWrite([&] {
        EXPECT_FALSE(accounts.ForgetSlotAccounts(slot));
        EXPECT_FALSE(accounts.DiscoverAccount(stale).simObservationAdmitted_);
        EXPECT_TRUE(driver.InsertCard(1, "89860000000000000008"));
    });
    ASSERT_TRUE(accounts.ForgetSlotAccounts(slot));
    EXPECT_FALSE(accounts.DiscoverAccount(stale).simObservationAdmitted_);
    EXPECT_TRUE(accounts.FindBinding({1}));
    available = false;
    EXPECT_FALSE(accounts.ForgetSlotAccounts(slot));
    EXPECT_FALSE(accounts.DiscoverAccount({session, 2, stale.simIccid_}).simBindingAccepted_);
    EXPECT_EQ(driver.Table().WriteCount(), 2u);
    available = true;
    driver.Table().OnNextWrite([&] { EXPECT_FALSE(accounts.ForgetSlotAccounts(slot)); });
    ASSERT_TRUE(accounts.DiscoverAccount({session, 3, stale.simIccid_}).simBindingAccepted_);
    EXPECT_TRUE(accounts.ForgetSlotAccounts(slot));
    EXPECT_FALSE(accounts.FindBinding(slot));
    EXPECT_TRUE(accounts.FindBinding({1}));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.ProviderRejectionPreservesBindingUntilRetrySucceeds
// business: Provider 拒绝解绑写入后继续保留原绑定，重试成功后才刷新账户
// preconditions: 已发现当前物理卡，底层账户库首次拒绝写入，随后恢复写入
// level: service_integration
// entry_type: direct_service
// production_entry: ForgetAllData
// production_source: account/topology_service.cpp
// call_chain: ForgetAllData → SimAccountStoreAdapter::WriteRemoval → SimTopologyService::AcceptCardRemoval → SimTopologyService::ReloadAccounts
// test_doubles: FakeP11T01AccountTable → SimAccountStore；StubRejectingRemovalMetadataPort → SimAccountMetadataProviderPort
// assertions: 首次写入实际到达账户库；拒绝后绑定、账户数据和重载次数保持；重试成功清除当前绑定并保留历史账户
// breakpoints: account/topology_service.cpp#ForgetAllData | account/account_store_adapter.cpp#SimAccountStoreAdapter::WriteRemoval
// coverage_boundary: 覆盖注入账户库的装配路径；真实 Provider 按槽谓词及产品接入需单独验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, ProviderRejectionPreservesBindingUntilRetrySucceeds)
{
    constexpr int32_t subscription = 7;
    const std::string iccid = "89860000000000000007";
    P11T01AccountTestDriver driver(subscription);
    ASSERT_TRUE(driver.InsertCard(0, iccid));
    const auto writes = driver.Table().WriteCount();
    const auto loads = driver.Table().LoadCount();

    driver.Table().FailRemovals(true);
    EXPECT_FALSE(driver.RemoveCard(0));
    EXPECT_EQ(driver.Table().WriteCount(), writes + 1);
    EXPECT_EQ(driver.Table().LoadCount(), loads);
    EXPECT_EQ(driver.Query().GetSimId(SimSlotId {0}), subscription);
    const auto *stored = driver.Table().Find(iccid);
    ASSERT_NE(stored, nullptr);
    EXPECT_EQ(stored->simLegacyPosition_, std::optional<SimSlotId>(SimSlotId {0}));

    driver.Table().FailRemovals(false);
    ASSERT_TRUE(driver.RemoveCard(0));
    EXPECT_EQ(driver.Table().WriteCount(), writes + 2);
    EXPECT_EQ(driver.Table().LoadCount(), loads + 2);
    EXPECT_FALSE(driver.Topology().FindBinding(SimSlotId {0}).has_value());
    const auto history = driver.Query().ReadHistoricalAccount(SimSubscriptionId {subscription}, INCLUDE_PRIVATE);
    ASSERT_TRUE(history.has_value());
    EXPECT_EQ(history->simSlotIndex_, -1);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.RemovalReplacementAndReload
// business: 拔卡解绑、同槽换卡、旧卡回归与视图重载的 Legacy/Target 行为等价验证（SIM-ACCOUNT-REMOVAL-REPLACEMENT）
// preconditions: 两物理槽装配完成且表为空；依次通过 Card 观察、Account 发现与 ForgetAllData 执行共享生命周期脚本
// level: service_integration
// entry_type: direct_service
// production_entry: ForgetAllData
// production_source: account/topology_service.cpp
// call_chain: ForgetAllData → SimTopologyService::RemoveSlotAccounts → SimAccountStore::WriteRemoval → SimTopologyService::ReloadAccounts → SimLegacyAccountQuery::GetSlotId → SimLegacyAccountQuery::GetSimAccountInfo
// test_doubles: FakeP11T01AccountTable → SimAccountStore；PhysicalPairFacts → 双物理槽 Device 事实；FakeAssignmentParameterPort、RecordingRadioExecutionPort、RecordingAssignmentOutputPort、RecordingLegacyIntCompletionPort → 角色与输出端口
// assertions: 与 LegacyAccountCompatibility.RemovalReplacementAndReload 共享 77 行 BehaviorTrace，逐项核对槽号/身份映射、活动列表、邻槽不变性与落盘 slot/active/label
// breakpoints: account/topology_service.cpp#ForgetAllData | account/topology_service.cpp#SimLegacyAccountQuery::GetSlotId
// coverage_boundary: 覆盖内存持久化端口上的完整拔卡/换卡/回归/重载状态机；真实 DataShare Provider 事务归后续任务
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, RemovalReplacementAndReload)
{
    P11T01AccountTestDriver driver;
    SimGuard::ExerciseAccountLifecycleCompatibility(SimGuard::BehaviorSide::Target, driver);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.PresenceFollowsThePhysicalCard
// business: 物理卡在位与槽位装配分离的 Legacy/Target 行为等价验证（SIM-ACCOUNT-CARD-PRESENCE）
// preconditions: 两物理槽已装配且邻槽已加载账户；观测槽在无卡、无身份有卡、拔出、有账户有卡、再拔出五态间切换
// level: service_integration
// entry_type: direct_service
// production_entry: SimLegacyAccountQuery::IsValidData
// production_source: account/topology_service.cpp
// call_chain: SimLegacyAccountQuery::IsValidData → SimCardObservationRuntime::ReadPhysicalState → SimLegacyAccountQuery::GetSimId → SimLegacyAccountQuery::GetSimAccountInfo
// test_doubles: FakeP11T01AccountTable → SimAccountStore；PhysicalPairFacts → 双物理槽 Device 事实；FakeAssignmentParameterPort、RecordingRadioExecutionPort、RecordingAssignmentOutputPort、RecordingLegacyIntCompletionPort → 角色与输出端口
// assertions: 与 LegacyAccountCompatibility.PresenceFollowsThePhysicalCard 共享 15 行 BehaviorTrace，证明 IsValidData 仅由 Card 物理态决定而非槽位装配，并区分 no-card 与 not-loaded
// breakpoints: account/topology_service.cpp#SimLegacyAccountQuery::IsValidData | account/topology_service.cpp#SimLegacyAccountQuery::GetSimAccountInfo
// coverage_boundary: 覆盖 Card 物理观察与 Account 查询协作；真实 RIL 卡态上报链路归后续任务
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, PresenceFollowsThePhysicalCard)
{
    P11T01AccountTestDriver driver;
    ASSERT_TRUE(driver.InsertCard(SimGuard::NEIGHBOR_SLOT, SimGuard::g_simNeighborCard.simIccid_));
    SimGuard::ExerciseCardPresenceCompatibility(SimGuard::BehaviorSide::Target, driver);
}
// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.HistoricalListPreservesCacheAndRedactsPrivateFields
// business: GET_ALL 从独立历史缓存读取稀疏身份、未绑定行和权限裁剪结果
// preconditions: Provider 有两条不同身份的记录，一条已离槽且 inactive
// level: service_integration
// entry_type: direct_service
// production_entry: SimLegacyAccountQuery::GetAllSimAccountInfoList
// production_source: account/topology_service.cpp
// call_chain: SimLegacyAccountQuery::GetAllSimAccountInfoList → SimTopologyService::ReadHistoricalAccounts → SimAccountRegistry::ReadHistoricalAccounts
// test_doubles: FakeP11T01AccountTable → SimAccountStore
// assertions: Current 单独重载不替换历史；GET_ALL 包含 inactive 行，denied 清除号码和 ICCID；失败读保留缓存，成功空图像清空
// breakpoints: account/topology_service.cpp#SimLegacyAccountQuery::GetAllSimAccountInfoList | account/topology_service.cpp#SimTopologyService::ReadHistoricalAccounts
// coverage_boundary: Host 业务返回和缓存投影；真实权限、Core 槽裁剪与原生 IPC 继续由产品验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, HistoricalListPreservesCacheAndRedactsPrivateFields)
{
    P11T01AccountTestDriver driver;
    auto &table = driver.Table();
    const auto &query = driver.Query();
    using Result = SimLegacyAccountListResult;
    table.CertifyLoads();
    table.SeedRow({{101}, "89860000000000000001", std::nullopt, u"Removed", u"13800000101", false, 2, std::nullopt});
    table.SeedRow({{7}, "89860000000000000007", SimSlotId {1}, u"Active", u"13800000007", true, 1, std::nullopt});

    ASSERT_TRUE(driver.Topology().ReloadAccounts(SimAccountReadView::Current).simLegacyReturn_);
    std::vector<SimLegacyAccountInfo> rows(1);
    rows[0].simSimId_ = 42;
    EXPECT_EQ(query.GetAllSimAccountInfoList(INCLUDE_PRIVATE, rows), Result::NO_SIM_CARD);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].simSimId_, 42);
    ASSERT_TRUE(driver.Topology().ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);

    ASSERT_EQ(query.GetAllSimAccountInfoList(HIDE_PRIVATE, rows), Result::SUCCESS);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].simSimId_, 7);
    EXPECT_EQ(rows[0].simSlotIndex_, 1);
    EXPECT_TRUE(rows[0].simActive_);
    EXPECT_EQ(rows[1].simSimId_, 101);
    EXPECT_EQ(rows[1].simSlotIndex_, -1);
    EXPECT_FALSE(rows[1].simActive_);
    EXPECT_EQ(rows[1].simDisplayName_, u"Removed");
    EXPECT_EQ(rows[1].simLegacyLabel_, 2);
    for (const auto &row : rows) {
        EXPECT_TRUE(row.simIccid_.empty());
        EXPECT_TRUE(row.simDisplayNumber_.empty());
    }
    EXPECT_EQ(table.LoadCount(), 2u);

    table.ClearRows();
    table.FailLoads(true);
    ASSERT_FALSE(driver.Topology().ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    ASSERT_EQ(query.GetAllSimAccountInfoList(INCLUDE_PRIVATE, rows), Result::SUCCESS);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].simIccid_, "89860000000000000007");
    EXPECT_EQ(rows[1].simIccid_, "89860000000000000001");
    EXPECT_EQ(rows[1].simDisplayNumber_, u"13800000101");

    table.FailLoads(false);
    ASSERT_TRUE(driver.Topology().ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    std::vector<SimLegacyAccountInfo> empty;
    EXPECT_EQ(query.GetAllSimAccountInfoList(INCLUDE_PRIVATE, empty), Result::NO_SIM_CARD);
    EXPECT_TRUE(empty.empty());
    ASSERT_EQ(query.GetAllSimAccountInfoList(HIDE_PRIVATE, rows), Result::NO_SIM_CARD);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[1].simSimId_, 101);
    EXPECT_TRUE(driver.Topology().ReadAccount({7}, SimAccountReadView::Current));
    EXPECT_EQ(table.LoadCount(), 4u);
    EXPECT_EQ(table.WriteCount(), 0u);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP11T01.ReinsertionPreservesLabelChangedAfterMatch
// business: 混合布局第二位置回插保留匹配后由 Provider 确认的标签
// preconditions: 已有账户保存在混合布局中，Provider 匹配后、写入前发生标签修改
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → SimAccountStoreAdapter::WriteDiscoveredAccount ⇢ SimTopologyService::ReloadAccounts
// test_doubles: FakeP11T01AccountTable → SimAccountStore；注入混合布局事实
// assertions: 写计划省略标签列，保留 Provider 的并发新标签，重载后历史快照读到新值
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ReloadAccounts
// coverage_boundary: Host 同步交错和列掩码；真实 PROP 与厂商标签另行验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP11T01, ReinsertionPreservesLabelChangedAfterMatch)
{
    P11T01AccountTestDriver driver(1, [](SimSlotId) {
        SimLegacyAccountSlotFacts facts {};
        facts.simLayout_ = SimLegacyAccountSlotFacts::Layout::FirstPhysicalAndEsim;
        facts.simLegacyPosition_ = SimLegacyAccountSlotFacts::Position::Second;
        return std::make_optional(facts);
    });
    SimAccountStorageRow row {{41}, "89860000000000000041", std::nullopt, u"Reinserted", u"", false, 5, std::nullopt};
    auto &table = driver.Table();
    table.SeedRow(row);
    // The fake applies the competing edit synchronously after matching and before updating its row.
    table.OnNextWrite([&] {
        row.simLegacyLabel_ = 8;
        table.SeedRow(row);
    });
    ASSERT_TRUE(driver.InsertCard(1, row.simIccid_));
    EXPECT_EQ(table.LastDiscoveryColumns() & DiscoveryLabel, 0u);
    ASSERT_NE(table.Find(row.simIccid_), nullptr);
    EXPECT_EQ(table.Find(row.simIccid_)->simLegacyLabel_, 8);
    ASSERT_TRUE(driver.Topology().ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    const auto reloaded = driver.Query().ReadHistoricalAccount(row.simSubscription_, INCLUDE_PRIVATE);
    ASSERT_TRUE(reloaded);
    EXPECT_EQ(reloaded->simLegacyLabel_, 8);
}

} // namespace OHOS::Telephony::MultiSim::Test
