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
 * Binds the account scenarios to the Target account queries of commit
 * a9bef0350. This file is outside every build list of the current tree;
 * behavior_guardrail.py copies it into an isolated checkout of that commit.
 * It calls the recorded production code and contains no replacement for it.
 */
#include "../account/compatibility/account_test_driver.h"
#include "account/legacy_entry.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/** @brief Accepts the removal update on the Provider port that only the recorded commit declares. */
class RecordedAccountTable final : public FakeAccountTable {
public:
    using FakeAccountTable::FakeAccountTable;

    SimAccountStoreWriteResult WriteRemovalField(std::string_view, const SimAccountRemovalPatch &patch) override
    {
        return WriteRemoval(patch);
    }
};

/** @brief Adds the removal and query entries that only the recorded commit provides. */
class RecordedAccountTestDriver final : public AccountTestDriver<RecordedAccountTable> {
public:
    using AccountTestDriver<RecordedAccountTable>::AccountTestDriver;

    bool Apply(const SimGuard::AccountLifecycleStep &step)
    {
        switch (step.simAction_) {
            case SimGuard::LifecycleAction::Insert:
                return InsertCard(step.simSlot_, step.simCard_);
            case SimGuard::LifecycleAction::Remove:
                // Legacy RefreshData clears the store row and then reads both caches again.
                return simTopology_.ForgetAllData(SimSlotId {step.simSlot_}) && ReloadViews();
            case SimGuard::LifecycleAction::Reload:
                return ReloadViews();
            default:
                return true;
        }
    }
    bool SetPresence(int slot, SimGuard::PresenceState state)
    {
        // Assembly stays true for both slots, as the module factory of the recorded commit leaves it.
        if (state == SimGuard::PresenceState::PresentWithAccount) {
            return InsertCard(slot, SimGuard::g_simFirstCard);
        }
        if (state == SimGuard::PresenceState::Absent && simTopology_.FindBinding({slot})) {
            return simTopology_.ForgetAllData(SimSlotId {slot}) && ReloadViews();
        }
        return true;
    }
    std::string ReadPresence(int slot) const { return simTopology_.IsValidData({slot}) ? "present" : "absent"; }
    std::string ReadSlot(const SimGuard::LifecycleCard &card) const
    {
        const auto *row = simTable_.Find(card.simIccid_);
        return row ? std::to_string(simQuery_.GetSlotId(row->simSubscription_.simLegacySimId_)) : "no-account";
    }
    std::string ReadIdentity(int slot) const { return NameOf(simQuery_.GetSimId({slot})); }
    std::string ReadLookup(int slot) const
    {
        const auto lookup = simQuery_.ReadAccount({slot});
        switch (lookup.simLookup_) {
            case SimLegacyAccountLookup::Success:
                return "success " + NameOf(lookup.simAccount_->simSimId_) + " active=" +
                    std::to_string(lookup.simAccount_->simActive_);
            case SimLegacyAccountLookup::NoCard:
                return "no-card";
            case SimLegacyAccountLookup::NotLoaded:
                return "not-loaded";
            default:
                return "undefined";
        }
    }
    std::string ReadActive() const
    {
        std::string text;
        for (const auto &account : simQuery_.GetActiveSimAccountInfoList(false)) {
            text += (text.empty() ? "" : " ") + NameOf(account.simSimId_) + "@" +
                std::to_string(account.simSlotIndex_);
        }
        // An empty list is how the recorded entry expresses the Legacy "no card" result.
        return text.empty() ? "no-card" : "[" + text + "]";
    }

private:
    std::string NameOf(int32_t identity) const
    {
        for (const auto &card : SimGuard::g_simLifecycleCards) {
            const auto *row = simTable_.Find(card.simIccid_);
            if (row && row->simSubscription_.simLegacySimId_ == identity) {
                return card.simName_;
            }
        }
        return identity == -1 ? "none" : "unknown " + std::to_string(identity);
    }

    SimLegacyAccountQuery simQuery_ {simTopology_};
};
} // namespace

TEST(RecordedAccountCompatibility, RemovalReplacementAndReload)
{
    RecordedAccountTestDriver driver;
    SimGuard::ExerciseAccountLifecycleCompatibility(SimGuard::BehaviorSide::Target, driver);
}

TEST(RecordedAccountCompatibility, PresenceFollowsThePhysicalCard)
{
    RecordedAccountTestDriver driver;
    ASSERT_TRUE(driver.InsertCard(SimGuard::NEIGHBOR_SLOT, SimGuard::g_simNeighborCard));
    SimGuard::ExerciseCardPresenceCompatibility(SimGuard::BehaviorSide::Target, driver);
}

TEST(RecordedAccountCompatibility, ConfirmedNameWriteWithoutHistoricalEntry)
{
    RecordedAccountTestDriver driver(101);
    ASSERT_TRUE(driver.InsertCard(SimGuard::NEIGHBOR_SLOT, SimGuard::g_simNeighborCard));
    ASSERT_TRUE(driver.AcceptCardWithoutHistorical(SimGuard::OBSERVED_SLOT, SimGuard::g_simFirstCard));
    SimGuard::ExerciseAccountMetadataCompatibility(SimGuard::BehaviorSide::Target, driver,
        SimGuard::g_simHistoricalMissingMetadata, SimGuard::BehaviorStatus::DecisionOpen,
        SimGuard::HISTORICAL_MISSING_INPUTS);
}
} // namespace OHOS::Telephony::MultiSim::Test
