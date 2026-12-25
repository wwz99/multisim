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
 * Stateful Account driver shared by the compatibility scenarios. It runs the
 * real SimTopologyService and SimAccountStoreAdapter; only the Provider table
 * and the role, radio and output ports are controlled.
 *
 * This copy matches the store contract of commit a9bef0350. The driver of the
 * current Target follows the current contract and does not build there.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_TEST_RECORDED_ACCOUNT_TEST_DRIVER_H
#define OHOS_TELEPHONY_MULTISIM_TEST_RECORDED_ACCOUNT_TEST_DRIVER_H

#include <map>
#include <string>

#include "../../shared/account_compatibility_scenario.h"
#include "../account/discovery/topology_test_ports.h"
#include "account/account_store_adapter.h"

namespace OHOS::Telephony::MultiSim::Test {
/**
 * @brief In-memory account table behind the discovery store and the metadata Provider port.
 *
 * Both production routes change the same rows, so a later read shows what was
 * stored and not what a cache claims. Writes are confirmed or rejected before a
 * row changes. The table issues no store position, as the Legacy bridge does not.
 */
class FakeAccountTable : public SimAccountStore, public SimAccountMetadataProviderPort {
public:
    /**
     * @brief Creates an empty table.
     * @param[in] firstIdentity Account ID of the first inserted row; later rows count up from it.
     */
    explicit FakeAccountTable(int firstIdentity) : simNextIdentity_(firstIdentity) {}

    /** @brief Returns the row of a card, or null when the card has none. */
    const SimAccountStorageRow *Find(const std::string &iccid) const
    {
        const auto row = simRows_.find(iccid);
        return row == simRows_.end() ? nullptr : &row->second;
    }
    /** @brief Makes later metadata writes fail before they change a row. */
    void RejectWrites(bool enabled) { simRejectWrites_ = enabled; }
    /** @brief Stores a row that an earlier boot has written, and returns its account ID. */
    SimSubscriptionId Seed(const std::string &iccid, SimSlotId slot)
    {
        const SimSubscriptionId identity {simNextIdentity_++};
        simRows_[iccid] = SimAccountStorageRow {identity, iccid, slot, u"", u"", true, std::nullopt, std::nullopt};
        return identity;
    }

    SimAccountIdentityMatch MatchAccountByIccid(const std::string &iccid) override
    {
        const auto *row = Find(iccid);
        return {0, true, row ? std::make_optional(*row) : std::nullopt};
    }
    SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &plan) override
    {
        const auto &fields = plan.simAccountFields_;
        const auto identity = plan.simExistingSubscription_ ? *plan.simExistingSubscription_ :
            Seed(fields.simIccid_, fields.simLegacyPosition_);
        auto &row = simRows_[fields.simIccid_];
        row.simLegacyPosition_ = fields.simLegacyPosition_;
        row.simActive_ = fields.simActive_;
        if (fields.simLegacyLabel_) {
            row.simLegacyLabel_ = fields.simLegacyLabel_;
        }
        return {0, identity, true, true, SimEffectKnowledge::ConfirmedApplied,
            SimDiscoveryWriteEvidence {plan.simCall_, plan.Columns(), 0}};
    }
    SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &patch) override
    {
        for (auto &[iccid, row] : simRows_) {
            if (row.simSubscription_ == patch.simSubscription_) {
                row.simLegacyPosition_ = std::nullopt;
                row.simActive_ = patch.simActive_.value_or(row.simActive_);
                row.simLegacyLabel_ = patch.simLegacyLabel_ ? patch.simLegacyLabel_ : row.simLegacyLabel_;
                return {0, true, true};
            }
        }
        return {0, false, true};
    }
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) override
    {
        SimAccountLoadResult result {request, 0, true, true, {}, {}};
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

    bool HasIndependentMetadataFields() const override { return true; }
    SimAccountMetadataOutcome UpdateAccountField(const SimAccountMetadataOperation &, std::string_view,
        std::string_view selector, const std::string &predicate, std::string_view field,
        const SimAccountMetadataValue &value) override
    {
        EXPECT_EQ(selector, "sim_id");
        EXPECT_EQ(field, "show_name");
        if (simRejectWrites_) {
            return {-1, true, SimEffectKnowledge::Rejected};
        }
        for (auto &[iccid, row] : simRows_) {
            if (std::to_string(row.simSubscription_.simLegacySimId_) == predicate) {
                row.simName_ = std::get<std::u16string>(value);
                return {0, true, SimEffectKnowledge::ConfirmedApplied};
            }
        }
        return {0, true, SimEffectKnowledge::ConfirmedNotApplied};
    }
    std::optional<SimAccountMetadataEvidence> ReadMetadataEvidence(const SimAccountMetadataOperation &) override
    { return std::nullopt; }

private:
    int simNextIdentity_;
    bool simRejectWrites_ {false};
    std::map<std::string, SimAccountStorageRow> simRows_;
};

/**
 * @brief Runs scenario operations through the production Account service and reads its public views.
 * @tparam AccountTable Table behind both store ports; a replay adds the ports of its own commit.
 */
template<class AccountTable = FakeAccountTable>
class AccountTestDriver {
public:
    /**
     * @brief Assembles the Account service with both slots present in the catalog.
     * @param[in] firstIdentity First account ID assigned by the Provider table.
     */
    explicit AccountTestDriver(int firstIdentity = 1) : simTable_(firstIdentity)
    {
        simTopology_.BindRolePlanner(simRoles_);
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({SimGuard::NEIGHBOR_SLOT}, true));
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({SimGuard::OBSERVED_SLOT}, true));
    }

    /** @brief Discovers a verified card through the production discovery and store path. */
    bool InsertCard(int slot, const SimGuard::LifecycleCard &card)
    {
        return simTopology_.DiscoverAccount(Discovery(slot, ++simGeneration_, card.simIccid_)).simBindingAccepted_;
    }
    /**
     * @brief Accepts a stored card whose account has only the Current view.
     *
     * This is the Target state in which a name write cannot update Historical.
     */
    bool AcceptCardWithoutHistorical(int slot, const SimGuard::LifecycleCard &card)
    {
        const auto identity = simTable_.Seed(card.simIccid_, {slot});
        SimAccountProjection current;
        current.simActive_ = true;
        current.simLegacyPosition_ = SimSlotId {slot};
        return simTopology_.AcceptStoredDiscovery(Discovery(slot, ++simGeneration_, card.simIccid_),
            {identity, card.simIccid_, 1, current, std::nullopt}, Stored(identity)).has_value();
    }
    /** @brief Reloads Current and then Historical, in the Legacy order. */
    bool ReloadViews()
    {
        return simTopology_.ReloadAccounts(SimAccountReadView::Current).simLegacyReturn_ &&
            simTopology_.ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_;
    }
    /** @brief Writes a display name and names its result; every settled write must leave nothing pending. */
    std::string WriteName(int slot, const std::string &name)
    {
        const auto result = simTopology_.SetDisplayName({{slot}}, std::u16string(name.begin(), name.end()),
            {SimSynchronousCompletionRoute {SimSynchronousWaitRef {1}}, true});
        EXPECT_EQ(simTopology_.PendingMetadataCount(), 0U);
        switch (result) {
            case SimAccountMetadataResult::Success:
                return "success";
            case SimAccountMetadataResult::DatabaseWriteFailed:
                return "write-failed";
            case SimAccountMetadataResult::HistoricalMissing:
                return "historical-missing";
            default:
                return "result " + std::to_string(static_cast<int>(result));
        }
    }
    void RejectWrites(bool enabled) { simTable_.RejectWrites(enabled); }
    std::string ReadStoredName(const SimGuard::LifecycleCard &card) const
    {
        const auto *row = simTable_.Find(card.simIccid_);
        return row ? std::string(row->simName_.begin(), row->simName_.end()) : "unavailable";
    }
    std::string ReadCurrentName(int slot) const { return NameIn(simTopology_.ReadAccountAtSlot({{slot}})); }
    std::string ReadHistoricalName(const SimGuard::LifecycleCard &card) const
    {
        const auto *row = simTable_.Find(card.simIccid_);
        return row ? NameIn(simTopology_.ReadAccount(row->simSubscription_, SimAccountReadView::Historical)) :
            "unavailable";
    }
    /** @brief Reads the persisted slot, activation and label of a card; an unwritten column reads as 0. */
    std::string ReadStored(const SimGuard::LifecycleCard &card) const
    {
        const auto *row = simTable_.Find(card.simIccid_);
        return !row ? "no-row" : std::to_string(row->simLegacyPosition_ ? row->simLegacyPosition_->simLegacySlotId_ :
            -1) + "/" + std::to_string(row->simActive_) + "/" + std::to_string(row->simLegacyLabel_.value_or(0));
    }

protected:
    static std::string NameIn(const std::optional<SimAccountView> &account)
    {
        return account ? std::string(account->simDisplayName_.begin(), account->simDisplayName_.end()) : "unavailable";
    }

    AccountTable simTable_;
    SimAccountStoreAdapter simStore_ {simTable_, simTable_};
    SimSlotCatalog simCatalog_ {{
        {SimSlotId {0}, SimEndpointKind::Physical, 1, SimRadioDomainId {"modem-1"}, SimVisibilityClass::Ordinary,
            false},
        {SimSlotId {1}, SimEndpointKind::Physical, 0, SimRadioDomainId {"modem-0"}, SimVisibilityClass::Ordinary,
            false}}, {2, 2, 2, 2, 2}};
    SimTopologyService simTopology_ {simCatalog_, simStore_, SimRuntimeEpoch {5, 9}};

private:
    FakeAssignmentParameterPort simParameters_;
    SimAssignmentStoreAdapter simRoleStore_ {simParameters_};
    RecordingRadioExecutionPort simRadio_;
    RecordingAssignmentOutputPort simOutput_;
    RecordingLegacyIntCompletionPort simCompletion_;
    SimAssignmentService simRoles_ {simCatalog_, simRoleStore_, simRadio_, simOutput_, simTopology_, simCompletion_,
        SimRuntimeEpoch {5, 9}, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches};
    uint64_t simGeneration_ {0};
};
} // namespace OHOS::Telephony::MultiSim::Test
#endif // OHOS_TELEPHONY_MULTISIM_TEST_RECORDED_ACCOUNT_TEST_DRIVER_H
