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
 * Legacy side of the account compatibility scenarios. Card status arrives as
 * RIL events, so SimManager, MultiSimMonitor, MultiSimController and
 * SimRdbHelper run their original order. Only RIL replies and the Provider
 * table are controlled.
 */
#include <gmock/gmock.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <type_traits>

#include "../shared/account_compatibility_scenario.h"
#include "../shared/identity_compatibility_scenario.h"
#include "../shared/mapping_compatibility_scenario.h"
#include "../shared/output_compatibility_scenario.h"
#include "ffrt_runtime.h"
#include "internal/host/primary/primary_environment.h"
#include "multi_sim_monitor.h"
#include "sim_account_callback.h"
#include "str_convert.h"

namespace {
/**
 * @brief In-process callback with one Binder identity and one death notification.
 *
 * The original registration code sees the object through IRemoteBroker and
 * IRemoteObject. Real Binder transport and process death stay outside Host.
 */
class FakeAccountCallback final : public OHOS::Telephony::SimAccountCallback, public OHOS::IRemoteObject,
    public std::enable_shared_from_this<FakeAccountCallback> {
public:
    /** @brief Records the notification and runs an optional test action within the delivery. */
    void OnSimAccountChanged() override
    {
        ++simCalls_;
        if (simOnAccountChanged_) {
            simOnAccountChanged_();
        }
    }
    /** @brief Delivers the death notification that the original code registered. */
    void Die()
    {
        const auto recipient = simRecipient_;
        if (recipient) {
            recipient->OnRemoteDied(OHOS::wptr<OHOS::IRemoteObject>(OHOS::sptr<OHOS::IRemoteObject>(
                std::static_pointer_cast<OHOS::IRemoteObject>(shared_from_this()))));
        }
    }

    std::atomic<unsigned> simCalls_ {0};
    OHOS::sptr<OHOS::IRemoteObject::DeathRecipient> simRecipient_;
    // Tests configure these controls before registration and leave them fixed during delivery.
    bool simRejectDeathRecipient_ {false};
    std::function<void()> simOnAccountChanged_;
};
} // namespace

namespace OHOS {
// Host declares these Binder members without a runtime; this executable has local callbacks only.
sptr<IRemoteObject> IRemoteBroker::AsObject()
{
    auto *callback = dynamic_cast<FakeAccountCallback *>(this);
    return callback ? sptr<IRemoteObject>(std::static_pointer_cast<IRemoteObject>(callback->shared_from_this())) :
        sptr<IRemoteObject>(nullptr);
}
bool IRemoteObject::AddDeathRecipient(const sptr<DeathRecipient> &recipient)
{
    auto *callback = dynamic_cast<FakeAccountCallback *>(this);
    if (callback == nullptr || callback->simRejectDeathRecipient_) {
        return false;
    }
    callback->simRecipient_ = recipient;
    return true;
}
} // namespace OHOS

namespace {
using namespace OHOS::Telephony;
using Sim028Host::ProviderRow;
constexpr const char *ACCOUNT_TABLE_URI = "datashare:///com.ohos.simability/sim/sim_info";

/**
 * @brief Keeps Provider rows across inserts and updates of one test.
 *
 * Predicates and columns come from the original SimRdbHelper calls. Access uses
 * the rig mutex because production tasks reach the Provider from several threads.
 */
class FakeAccountTable {
public:
    /**
     * @brief Replaces the account expectations of @p rig with this table.
     * @param[in] rig Environment whose Provider mock delegates here.
     * @param[in] firstIdentity Account ID of the first inserted row; later rows count up from it.
     */
    FakeAccountTable(Sim028Host::PrimaryEnvironment &rig, int firstIdentity)
        : simRig_(rig), simFirstIdentity_(firstIdentity)
    {
        using testing::_;
        EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillRepeatedly(
            [this](auto &uri, const auto &where, auto &, auto *) {
                EXPECT_EQ(uri.ToString(), ACCOUNT_TABLE_URI);
                std::lock_guard<std::mutex> lock(simRig_.simMutex_);
                ++simQueries_;
                return Select(where);
            });
        EXPECT_CALL(*rig.simProvider_, Insert(_, _)).WillRepeatedly([this](auto &uri, const auto &values) {
            EXPECT_EQ(uri.ToString(), ACCOUNT_TABLE_URI);
            std::lock_guard<std::mutex> lock(simRig_.simMutex_);
            ProviderRow row;
            Assign(row, values);
            row.simCells_[SimData::SIM_ID] = static_cast<int64_t>(simRows_.size() + simFirstIdentity_);
            simRows_.push_back(row);
            return static_cast<int>(simRows_.size());
        });
        EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillRepeatedly(
            [this](auto &uri, const auto &where, const auto &values) -> int {
                EXPECT_EQ(uri.ToString(), ACCOUNT_TABLE_URI);
                std::lock_guard<std::mutex> lock(simRig_.simMutex_);
                if (simRejectWrites_) {
                    return INVALID_VALUE;
                }
                for (auto &row : simRows_) {
                    if (row.Matches(where)) {
                        Assign(row, values);
                    }
                }
                return 0;
            });
    }

    /**
     * @brief Reads one persisted column by card identity.
     * @param[in] iccid Card identity.
     * @param[in] column Provider column.
     * @return Column text, or an empty string when the card has no row.
     */
    std::string Read(const std::string &iccid, const std::string &column)
    {
        std::lock_guard<std::mutex> lock(simRig_.simMutex_);
        for (const auto &row : simRows_) {
            if (ProviderRow::Text(row.simCells_.at(SimData::ICC_ID)) == iccid) {
                return ProviderRow::Text(row.simCells_.at(column));
            }
        }
        return "";
    }

    /** @brief Makes later updates fail before they change a row. */
    void RejectWrites(bool enabled)
    {
        std::lock_guard<std::mutex> lock(simRig_.simMutex_);
        simRejectWrites_ = enabled;
    }

    /** @brief Counts Provider reads, so a reload that reads nothing cannot pass as a reload. */
    unsigned QueryCount()
    {
        std::lock_guard<std::mutex> lock(simRig_.simMutex_);
        return simQueries_;
    }

private:
    static void Assign(ProviderRow &row, const OHOS::DataShare::DataShareValuesBucket &values)
    {
        for (const auto &[column, value] : values.valuesMap) {
            row.simCells_[column] = value;
        }
    }

    std::shared_ptr<OHOS::DataShare::DataShareResultSet> Select(const OHOS::DataShare::DataSharePredicates &where) const
    {
        std::vector<std::string> columns;
        std::vector<OHOS::DataShare::DataShareResultSet::Row> rows;
        const ProviderRow layout;
        for (const auto &cell : layout.simCells_) {
            columns.push_back(cell.first);
        }
        for (const auto &row : simRows_) {
            if (!row.Matches(where)) {
                continue;
            }
            OHOS::DataShare::DataShareResultSet::Row selected;
            for (const auto &column : columns) {
                selected.push_back(row.simCells_.at(column));
            }
            rows.push_back(std::move(selected));
        }
        return std::make_shared<OHOS::DataShare::DataShareResultSet>(columns, rows);
    }

    Sim028Host::PrimaryEnvironment &simRig_;
    std::vector<ProviderRow> simRows_;
    const int simFirstIdentity_;
    unsigned simQueries_ {0};
    bool simRejectWrites_ {false};
};

/**
 * @brief Drives the original Legacy object graph through card status changes.
 *
 * The driver owns the graph and waits for the production scheduler to become
 * idle after each operation, so a checkpoint never observes a partial refresh.
 */
class LegacyAccountTestDriver {
public:
    /**
     * @brief Starts the original managers with absent cards and an empty account table.
     * @param[in] firstIdentity First account ID assigned by the Provider table.
     */
    explicit LegacyAccountTestDriver(int firstIdentity = 1)
        : simRig_(true, nullptr, true), simTable_(simRig_, firstIdentity)
    {
        using testing::_;
        simRig_.ArmDualBootstrapExpectations();
        EXPECT_CALL(*simRig_.simRil_, SetPrimarySlot(_, _)).WillRepeatedly([this](int slot, const auto &event) {
            // This original request is owned by the controller that also owns the cache reload events.
            simRig_.TrackBootstrapRequest();
            simController_ = event->GetOwner();
            auto accepted = std::make_shared<RadioResponseInfo>();
            accepted->error = ErrType::NONE;
            Sim028Host::PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId()}, accepted);
            return 0;
        });
        EXPECT_CALL(*simRig_.simRil_, GetSimStatus(_, _)).WillRepeatedly([this](int slot, const auto &event) {
            const Sim028Host::PrimaryEnvironment::Pending request {
                slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()};
            std::lock_guard<std::mutex> lock(simCardsMutex_);
            if (simManagerReady_) {
                ReplyCardStatus(request);
            } else {
                simHeldRequests_.push_back(request);
            }
            return 0;
        });
        simRig_.simManager_ = std::make_shared<SimManager>(simRig_.simRil_);
        CoreManagerInner::GetInstance().OnInit(nullptr, simRig_.simManager_, simRig_.simRil_);
        simRig_.simCoreRilAttached_ = true;
        simRig_.simCore_.SetSimManager(simRig_.simManager_);
        EXPECT_TRUE(simRig_.simManager_->OnInit(SIM_SLOT_COUNT_MD + 1));
        AnswerHeldRequests();
        EXPECT_TRUE(Settle());
    }

    /**
     * @brief Applies one scenario operation through its original trigger.
     * @param[in] step Operation, slot and card.
     * @return True when the operation was delivered and all production work finished.
     */
    bool Apply(const SimGuard::AccountLifecycleStep &step)
    {
        if (step.simAction_ == SimGuard::LifecycleAction::None) {
            return true;
        }
        if (step.simAction_ == SimGuard::LifecycleAction::Reload) {
            return ReloadViews();
        }
        return ChangeCard(step.simSlot_, step.simAction_ == SimGuard::LifecycleAction::Insert ?
            std::make_optional<std::string>(step.simCard_.simIccid_) : std::nullopt);
    }

    /** @brief Reads the Current cache and then the Historical cache through the original retry event. */
    bool ReloadViews()
    {
        const auto queries = simTable_.QueryCount();
        return Deliver(simController_.lock(), MultiSimController::REFRESH_LOCAL_CACHE_RETRY) &&
            simTable_.QueryCount() >= queries + 2;
    }

    /** @brief Applies a physical card state; a card without identity answers with an empty ICCID. */
    bool SetPresence(int slot, SimGuard::PresenceState state)
    {
        if (state == SimGuard::PresenceState::Absent) {
            return ChangeCard(slot, std::nullopt);
        }
        return ChangeCard(slot, state == SimGuard::PresenceState::PresentWithAccount ?
            SimGuard::g_simFirstCard.simIccid_ : "");
    }

    /** @brief Reads the original card presence query. */
    std::string ReadPresence(int slot)
    {
        bool present = false;
        const int32_t result = simRig_.simManager_->HasSimCard(slot, present);
        return result == TELEPHONY_ERR_SUCCESS ? (present ? "present" : "absent") : "error " + std::to_string(result);
    }

    /** @brief Writes a display name through the original manager and names its result code. */
    std::string WriteName(int slot, const std::string &name)
    {
        const int32_t result = simRig_.simManager_->SetShowName(slot, OHOS::Str8ToStr16(name));
        EXPECT_TRUE(Settle());
        switch (result) {
            case TELEPHONY_ERR_SUCCESS:
                return "success";
            case TELEPHONY_ERR_DATABASE_WRITE_FAIL:
                return "write-failed";
            case TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS:
                return "historical-missing";
            default:
                return "error " + std::to_string(result);
        }
    }

    /** @brief Makes later Provider updates fail without changing a row. */
    void RejectWrites(bool enabled) { simTable_.RejectWrites(enabled); }

    /** @brief Reads the persisted display name of a card. */
    std::string ReadStoredName(const SimGuard::LifecycleCard &card)
    {
        return simTable_.Read(card.simIccid_, SimData::SHOW_NAME);
    }

    /** @brief Reads the display name that public callers receive for @p slot. */
    std::string ReadCurrentName(int slot)
    {
        IccAccountInfo info;
        return simRig_.simManager_->GetSimAccountInfo(slot, false, info) == TELEPHONY_ERR_SUCCESS ?
            OHOS::Str16ToStr8(info.showName) : "unavailable";
    }

    /** @brief Reads the display name of a card from the list of all known accounts. */
    std::string ReadHistoricalName(const SimGuard::LifecycleCard &card)
    {
        std::vector<IccAccountInfo> accounts;
        simRig_.simManager_->GetAllSimAccountInfoList(false, accounts);
        for (const auto &account : accounts) {
            if (OHOS::Str16ToStr8(account.iccId) == card.simIccid_) {
                return OHOS::Str16ToStr8(account.showName);
            }
        }
        return "unavailable";
    }

    /** @brief Queries the slot of a card's persisted account ID, or "-1" when the card has no account. */
    std::string ReadSlot(const SimGuard::LifecycleCard &card)
    {
        const auto identity = simTable_.Read(card.simIccid_, SimData::SIM_ID);
        return identity.empty() ? "no-account" : std::to_string(simRig_.simManager_->GetSlotId(std::stoi(identity)));
    }

    /** @brief Queries the account ID of @p slot and translates it to the card name. */
    std::string ReadIdentity(int slot) { return NameOf(simRig_.simManager_->GetSimId(slot)); }

    /** @brief Queries the account of @p slot and names the original result code. */
    std::string ReadLookup(int slot)
    {
        IccAccountInfo info;
        const int32_t result = simRig_.simManager_->GetSimAccountInfo(slot, false, info);
        switch (result) {
            case TELEPHONY_ERR_SUCCESS:
                return "success " + NameOf(info.simId) + " active=" + std::to_string(info.isActive);
            case TELEPHONY_ERR_NO_SIM_CARD:
                return "no-card";
            case CORE_ERR_SIM_CARD_LOAD_FAILED:
                return "not-loaded";
            case TELEPHONY_ERR_SLOTID_INVALID:
                return "slot-invalid";
            default:
                return "error " + std::to_string(result);
        }
    }

    /** @brief Lists active accounts as card name and slot, in the original order. */
    std::string ReadActive()
    {
        std::vector<IccAccountInfo> accounts;
        const int32_t result = simRig_.simManager_->GetActiveSimAccountInfoList(false, accounts);
        std::string text;
        for (const auto &account : accounts) {
            text += (text.empty() ? "" : " ") + NameOf(account.simId) + "@" + std::to_string(account.slotIndex);
        }
        return result == TELEPHONY_ERR_SUCCESS ? "[" + text + "]" : "no-card";
    }

    /** @brief Reads the persisted slot, activation and label written by the production code. */
    std::string ReadStored(const SimGuard::LifecycleCard &card)
    {
        const auto slot = simTable_.Read(card.simIccid_, SimData::SLOT_INDEX);
        return slot.empty() ? "no-row" : slot + "/" + simTable_.Read(card.simIccid_, SimData::IS_ACTIVE) + "/" +
            simTable_.Read(card.simIccid_, SimData::SIM_LABEL_INDEX);
    }

    /**
     * @brief Returns the receiver of card reports of @p slot, as the RIL holds it for a report on its way.
     * @param[in] slot Slot with at least one earlier card change.
     * @return Shared ownership that outlives Stop, or null before the first card change.
     */
    std::shared_ptr<OHOS::AppExecFwk::EventHandler> HoldReceiver(int slot) { return simReceivers_[slot].lock(); }

    /**
     * @brief Sends one card report to a receiver that may belong to a stopped manager.
     * @param[in] receiver Receiver returned by HoldReceiver().
     * @return True when the receiver accepted the report for processing.
     */
    static bool SendLateReport(const std::shared_ptr<OHOS::AppExecFwk::EventHandler> &receiver)
    {
        const auto handler = std::dynamic_pointer_cast<TelEventHandler>(receiver);
        const bool accepted = handler && handler->SendEvent(RADIO_SIM_STATE_CHANGE);
        EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
        return accepted;
    }

    /** @brief Gives callback tests the original manager; the driver keeps ownership. */
    SimManager &Manager() { return *simRig_.simManager_; }

private:
    /**
     * @brief Answers one card status request with the simulated card of its slot. The caller holds simCardsMutex_.
     * @param[in] request Original RIL request.
     */
    void ReplyCardStatus(const Sim028Host::PrimaryEnvironment::Pending &request)
    {
        auto status = std::make_shared<SimCardStatusInfo>();
        status->index = request.simSlot_;
        status->simType = ICC_USIM_TYPE;
        const auto card = simCards_.find(request.simSlot_);
        status->simState = card == simCards_.end() ? ICC_CARD_ABSENT : ICC_CONTENT_PIN;
        status->iccid = card == simCards_.end() ? "" : card->second;
        Sim028Host::PrimaryEnvironment::Reply(request, status);
    }

    /**
     * @brief Answers the card status requests that arrived while the original manager was starting.
     *
     * SimManager::OnInit requests the card status before MultiSimMonitor::Init has sized its arrays. A real modem
     * answers later; an immediate "card absent" would write into the empty arrays. StartLockedCard() holds its
     * replies in the same way.
     */
    void AnswerHeldRequests()
    {
        std::lock_guard<std::mutex> lock(simCardsMutex_);
        simManagerReady_ = true;
        for (const auto &request : simHeldRequests_) {
            ReplyCardStatus(request);
        }
        simHeldRequests_.clear();
    }

    bool ChangeCard(int slot, const std::optional<std::string> &iccid)
    {
        {
            std::lock_guard<std::mutex> lock(simCardsMutex_);
            if (iccid) {
                simCards_[slot] = *iccid;
            } else {
                simCards_.erase(slot);
            }
        }
        {
            std::lock_guard<std::mutex> lock(simRig_.simMutex_);
            const auto registration = simRig_.simNotifications_.find({slot, RADIO_SIM_STATE_CHANGE});
            if (registration != simRig_.simNotifications_.end()) {
                simReceivers_[slot] = registration->second;
            }
        }
        return Deliver(simReceivers_[slot].lock(), RADIO_SIM_STATE_CHANGE);
    }

    bool Settle() { return SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)) && simRig_.AwaitBootstrap(); }

    bool Deliver(const std::shared_ptr<OHOS::AppExecFwk::EventHandler> &receiver, int eventId)
    {
        const auto handler = std::dynamic_pointer_cast<TelEventHandler>(receiver);
        return handler && handler->SendEvent(eventId) && Settle();
    }

    std::string NameOf(int32_t identity)
    {
        for (const auto &card : SimGuard::g_simLifecycleCards) {
            if (simTable_.Read(card.simIccid_, SimData::SIM_ID) == std::to_string(identity)) {
                return card.simName_;
            }
        }
        return identity == INVALID_VALUE ? "none" : "unknown " + std::to_string(identity);
    }

    std::mutex simCardsMutex_;
    std::map<int, std::string> simCards_;
    /** Guarded by simCardsMutex_, like the requests that wait for it. */
    bool simManagerReady_ = false;
    std::vector<Sim028Host::PrimaryEnvironment::Pending> simHeldRequests_;
    /** Set by the RIL boundary; the production graph keeps ownership of the controller. */
    std::weak_ptr<OHOS::AppExecFwk::EventHandler> simController_;
    std::map<int, std::weak_ptr<OHOS::AppExecFwk::EventHandler>> simReceivers_;
    Sim028Host::PrimaryEnvironment simRig_;
    FakeAccountTable simTable_;
};

/** @brief Registers local callbacks with the original manager and changes accounts by moving a card. */
class LegacyCallbackTestDriver {
public:
    std::string Operate(SimGuard::CallbackAction action, int index)
    {
        const OHOS::sptr<SimAccountCallback> callback(
            std::static_pointer_cast<SimAccountCallback>(simCallbacks_.at(index)));
        switch (action) {
            case SimGuard::CallbackAction::RegisterNull:
                return NameOf(simAccounts_.Manager().RegisterSimAccountCallback(0, nullptr));
            case SimGuard::CallbackAction::Register:
                return NameOf(simAccounts_.Manager().RegisterSimAccountCallback(0, callback));
            case SimGuard::CallbackAction::Unregister:
                return NameOf(simAccounts_.Manager().UnregisterSimAccountCallback(callback));
            case SimGuard::CallbackAction::Die:
                simCallbacks_.at(index)->Die();
                return "died";
            default:
                simLateReceiver_ = simAccounts_.HoldReceiver(SimGuard::OBSERVED_SLOT);
                return simAccounts_.Manager().Stop() ? "stopped" : "stop-failed";
        }
    }

    void ChangeAccounts()
    {
        simInserted_ = !simInserted_;
        EXPECT_TRUE(simAccounts_.Apply({"change", simInserted_ ? SimGuard::LifecycleAction::Insert :
            SimGuard::LifecycleAction::Remove, SimGuard::OBSERVED_SLOT, SimGuard::g_simFirstCard, {}}));
    }

    /** @brief Sends a card report that was already on its way when Stop completed. */
    std::string SendLateReport()
    {
        if (!simLateReceiver_) {
            return "receiver-missing";
        }
        return LegacyAccountTestDriver::SendLateReport(simLateReceiver_) ? "accepted" : "refused";
    }

    unsigned CallCount(int index) const { return simCallbacks_.at(index)->simCalls_; }

private:
    static std::string NameOf(int32_t result)
    {
        switch (result) {
            case TELEPHONY_SUCCESS:
                return "success";
            case TELEPHONY_ERR_ARGUMENT_NULL:
                return "argument-null";
            case TELEPHONY_ERROR:
                return "missing";
            default:
                return "error " + std::to_string(result);
        }
    }

    std::array<std::shared_ptr<FakeAccountCallback>, 2> simCallbacks_ {std::make_shared<FakeAccountCallback>(),
        std::make_shared<FakeAccountCallback>()};
    LegacyAccountTestDriver simAccounts_;
    bool simInserted_ {false};
    /** Keeps the card report receiver alive for one late report. */
    std::shared_ptr<OHOS::AppExecFwk::EventHandler> simLateReceiver_;
};

// Compile the exact signed member signatures consumed by Core and its manager interface.
static_assert(std::is_same_v<decltype(&ISimManager::GetSlotId), int32_t (ISimManager::*)(int32_t)>);
static_assert(std::is_same_v<decltype(&ISimManager::GetSimId), int32_t (ISimManager::*)(int32_t)>);
static_assert(std::is_same_v<decltype(&CoreServiceSim::GetSlotId), int32_t (CoreServiceSim::*)(int32_t)>);
static_assert(std::is_same_v<decltype(&CoreServiceSim::GetSimId), int32_t (CoreServiceSim::*)(int32_t)>);

TEST(LegacyAccountCompatibility, SparseAccountReturnsSlot)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, false);
    rig.simRow_.simCells_[SimData::SIM_ID] = int64_t {SimGuard::SPARSE_ACCOUNT_ID};
    ASSERT_TRUE(rig.StartLockedCard());
    SimGuard::CheckSparseSlotLookup(SimGuard::BehaviorSide::Legacy,
        [&rig](int32_t simId) { return rig.simCore_.GetSlotId(simId); });
}

TEST(LegacyAccountCompatibility, SignedSlotReturnsAccount)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, false);
    rig.simRow_.simCells_[SimData::SIM_ID] = int64_t {SimGuard::SPARSE_ACCOUNT_ID};
    ASSERT_TRUE(rig.StartLockedCard());
    SimGuard::CheckSignedSlotLookup(SimGuard::BehaviorSide::Legacy,
        [&rig](int32_t slotId) { return rig.simCore_.GetSimId(slotId); });
}

TEST(LegacyAccountCompatibility, RemovalReplacementAndReload)
{
    LegacyAccountTestDriver driver;
    SimGuard::ExerciseAccountLifecycleCompatibility(SimGuard::BehaviorSide::Legacy, driver);
}

void InsertNeighborAndFirst(LegacyAccountTestDriver &driver)
{
    ASSERT_TRUE(driver.Apply({"neighbor", SimGuard::LifecycleAction::Insert, SimGuard::NEIGHBOR_SLOT,
        SimGuard::g_simNeighborCard, {}}));
    ASSERT_TRUE(driver.Apply({"first", SimGuard::LifecycleAction::Insert, SimGuard::OBSERVED_SLOT,
        SimGuard::g_simFirstCard, {}}));
}

TEST(LegacyAccountCompatibility, ConfirmedNameWriteReachesEveryView)
{
    LegacyAccountTestDriver driver;
    ASSERT_NO_FATAL_FAILURE(InsertNeighborAndFirst(driver));
    SimGuard::ExerciseAccountMetadataCompatibility(SimGuard::BehaviorSide::Legacy, driver, SimGuard::g_simDenseMetadata,
        SimGuard::BehaviorStatus::Defined, SimGuard::DENSE_METADATA_INPUTS);
}

TEST(LegacyAccountCompatibility, ConfirmedNameWriteWithoutHistoricalEntry)
{
    LegacyAccountTestDriver driver(101);
    ASSERT_NO_FATAL_FAILURE(InsertNeighborAndFirst(driver));
    SimGuard::ExerciseAccountMetadataCompatibility(SimGuard::BehaviorSide::Legacy, driver,
        SimGuard::g_simHistoricalMissingMetadata, SimGuard::BehaviorStatus::DecisionOpen,
        SimGuard::HISTORICAL_MISSING_INPUTS);
}

/**
 * @brief Writes a display name and reports every view together with the account-change notifications it caused.
 * @param[in,out] driver Legacy graph with the neighbor account and any observed account already inserted.
 * @param[in] callback Callback registered with the original manager.
 * @param[in] name Name to write into the observed slot.
 * @return "result | stored | current | historical | neighbor | notifications".
 */
std::string WriteNameAndObserve(LegacyAccountTestDriver &driver, const FakeAccountCallback &callback,
    const std::string &name)
{
    const unsigned before = callback.simCalls_;
    const std::string result = driver.WriteName(SimGuard::OBSERVED_SLOT, name);
    return result + " | " + driver.ReadStoredName(SimGuard::g_simFirstCard) + " | " +
        driver.ReadCurrentName(SimGuard::OBSERVED_SLOT) + " | " + driver.ReadHistoricalName(SimGuard::g_simFirstCard) +
        " | " + driver.ReadStoredName(SimGuard::g_simNeighborCard) + " | " +
        std::to_string(callback.simCalls_ - before);
}

/**
 * @brief Registers one local account callback with the original manager.
 * @param[in,out] driver Legacy graph.
 * @return The registered callback.
 */
std::shared_ptr<FakeAccountCallback> ObserveAccountChanges(LegacyAccountTestDriver &driver)
{
    auto callback = std::make_shared<FakeAccountCallback>();
    EXPECT_EQ(driver.Manager().RegisterSimAccountCallback(0,
        OHOS::sptr<SimAccountCallback>(std::static_pointer_cast<SimAccountCallback>(callback))), TELEPHONY_SUCCESS);
    return callback;
}

// The original manager notifies account listeners only when every view accepted the name. Evidence for LD-01.
TEST(LegacyAccountCompatibility, NameWriteNotifiesOnlyWholeSuccess)
{
    LegacyAccountTestDriver dense;
    ASSERT_NO_FATAL_FAILURE(InsertNeighborAndFirst(dense));
    ASSERT_EQ(dense.WriteName(SimGuard::NEIGHBOR_SLOT, "neighbor name"), "success");
    const auto denseCallback = ObserveAccountChanges(dense);
    EXPECT_EQ(WriteNameAndObserve(dense, *denseCallback, "alpha"),
        "success | alpha | alpha | alpha | neighbor name | 1");
    EXPECT_EQ(WriteNameAndObserve(dense, *denseCallback, "alpha"),
        "success | alpha | alpha | alpha | neighbor name | 1");
    dense.RejectWrites(true);
    EXPECT_EQ(WriteNameAndObserve(dense, *denseCallback, "beta"),
        "write-failed | alpha | alpha | alpha | neighbor name | 0");
    dense.RejectWrites(false);
}

// A sparse account ID keeps the new name in Provider and Current, misses Historical, and notifies nobody.
// Evidence for LD-01.
TEST(LegacyAccountCompatibility, NameWriteBeyondHistoricalRowsDoesNotNotify)
{
    // Account IDs 101 and 102 lie beyond the two Historical rows that SortAllCache can place.
    LegacyAccountTestDriver sparse(101);
    ASSERT_NO_FATAL_FAILURE(InsertNeighborAndFirst(sparse));
    // The neighbor write misses Historical as well; its stored name is what the observation below compares.
    ASSERT_EQ(sparse.WriteName(SimGuard::NEIGHBOR_SLOT, "neighbor name"), "historical-missing");
    const auto sparseCallback = ObserveAccountChanges(sparse);
    EXPECT_EQ(WriteNameAndObserve(sparse, *sparseCallback, "alpha"),
        "historical-missing | alpha | alpha | unavailable | neighbor name | 0");
}

TEST(LegacyAccountCompatibility, PresenceFollowsThePhysicalCard)
{
    LegacyAccountTestDriver driver;
    ASSERT_TRUE(driver.Apply({"neighbor", SimGuard::LifecycleAction::Insert, SimGuard::NEIGHBOR_SLOT,
        SimGuard::g_simNeighborCard, {}}));
    SimGuard::ExerciseCardPresenceCompatibility(SimGuard::BehaviorSide::Legacy, driver);
}

TEST(LegacyAccountCompatibility, AccountCallbacksFollowRegistrationAndStop)
{
    LegacyCallbackTestDriver driver;
    SimGuard::ExerciseAccountCallbackCompatibility(SimGuard::BehaviorSide::Legacy, driver);
}

TEST(LegacyAccountCompatibility, FailedDeathSubscriptionStillRegistersCallback)
{
    LegacyAccountTestDriver driver;
    ASSERT_NO_FATAL_FAILURE(InsertNeighborAndFirst(driver));
    auto callback = std::make_shared<FakeAccountCallback>();
    callback->simRejectDeathRecipient_ = true;
    const OHOS::sptr<SimAccountCallback> registered(std::static_pointer_cast<SimAccountCallback>(callback));

    ASSERT_EQ(driver.Manager().RegisterSimAccountCallback(0, registered), TELEPHONY_SUCCESS);
    EXPECT_EQ(callback->simRecipient_, nullptr);
    ASSERT_EQ(driver.WriteName(SimGuard::OBSERVED_SLOT, "changed"), "success");
    EXPECT_EQ(callback->simCalls_.load(), 1u);
    EXPECT_EQ(driver.Manager().UnregisterSimAccountCallback(registered), TELEPHONY_SUCCESS);
    ASSERT_EQ(driver.WriteName(SimGuard::OBSERVED_SLOT, "changed again"), "success");
    EXPECT_EQ(callback->simCalls_.load(), 1u);
}

TEST(LegacyAccountCompatibility, UnregisterDuringNotificationKeepsCurrentSnapshot)
{
    LegacyAccountTestDriver driver;
    ASSERT_NO_FATAL_FAILURE(InsertNeighborAndFirst(driver));
    auto first = std::make_shared<FakeAccountCallback>();
    auto second = std::make_shared<FakeAccountCallback>();
    const OHOS::sptr<SimAccountCallback> firstRegistration(std::static_pointer_cast<SimAccountCallback>(first));
    const OHOS::sptr<SimAccountCallback> secondRegistration(std::static_pointer_cast<SimAccountCallback>(second));
    // Remove the second callback during the first delivery, before the snapshot reaches it.
    first->simOnAccountChanged_ = [&driver, secondRegistration] {
        EXPECT_EQ(driver.Manager().UnregisterSimAccountCallback(secondRegistration), TELEPHONY_SUCCESS);
    };
    ASSERT_EQ(driver.Manager().RegisterSimAccountCallback(0, firstRegistration), TELEPHONY_SUCCESS);
    ASSERT_EQ(driver.Manager().RegisterSimAccountCallback(0, secondRegistration), TELEPHONY_SUCCESS);

    ASSERT_EQ(driver.WriteName(SimGuard::OBSERVED_SLOT, "changed"), "success");
    EXPECT_EQ(first->simCalls_.load(), 1u);
    EXPECT_EQ(second->simCalls_.load(), 1u);
    EXPECT_EQ(driver.Manager().UnregisterSimAccountCallback(firstRegistration), TELEPHONY_SUCCESS);
    ASSERT_EQ(driver.WriteName(SimGuard::OBSERVED_SLOT, "changed again"), "success");
    EXPECT_EQ(second->simCalls_.load(), 1u);
}

TEST(LegacyAccountCompatibility, InternalSubscriptionsKeepRoutingAndFirstReplay)
{
    /** @brief Collects event IDs and slot payloads from the original observer queues. */
    struct Observer final : TelEventHandler {
        /** @brief Creates an independent Host receiver for one registration identity. */
        Observer() : TelEventHandler("notification-characterization") {}
        /** @brief Captures the dispatched event so the test can read it after the scheduler drains. */
        void ProcessEvent(const OHOS::AppExecFwk::InnerEvent::Pointer &event) override
        {
            simEvents_.emplace_back(event->GetInnerEventId(), event->GetParam());
        }
        std::vector<std::pair<int, int64_t>> simEvents_;
    };

    LegacyAccountTestDriver driver;
    ASSERT_NO_FATAL_FAILURE(InsertNeighborAndFirst(driver));
    auto &manager = driver.Manager();
    const int slot = SimGuard::OBSERVED_SLOT;
    auto observer = std::make_shared<Observer>();
    auto invalid = std::make_shared<Observer>();
    auto records = std::make_shared<Observer>();
    std::weak_ptr<Observer> recordRegistration = records;

    manager.RegisterCoreNotify(slot, records, RadioEvent::RADIO_IMSI_LOADED_READY);
    records.reset();
    EXPECT_FALSE(recordRegistration.expired());
    manager.UnRegisterCoreNotify(slot, recordRegistration.lock(), RadioEvent::RADIO_IMSI_LOADED_READY);
    EXPECT_TRUE(recordRegistration.expired());

    manager.RegisterCoreNotify(slot, observer, RadioEvent::RADIO_SIM_STATE_LOCKED);
    manager.RegisterCoreNotify(slot, observer, RadioEvent::RADIO_SIM_STATE_LOCKED);
    manager.RegisterCoreNotify(slot, observer, RadioEvent::RADIO_SIM_ACCOUNT_LOADED);
    manager.RegisterCoreNotify(slot, observer, RadioEvent::RADIO_SIM_STATE_CHANGE);
    manager.RegisterCoreNotify(slot, observer, RadioEvent::RADIO_SIM_STATE_CHANGE);
    manager.RegisterCoreNotify(-1, invalid, RadioEvent::RADIO_SIM_STATE_LOCKED);
    manager.RegisterCoreNotify(-1, invalid, RadioEvent::RADIO_SIM_ACCOUNT_LOADED);
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
    EXPECT_THAT(observer->simEvents_, testing::ElementsAre(
        testing::Pair(RadioEvent::RADIO_SIM_STATE_LOCKED, slot),
        testing::Pair(RadioEvent::RADIO_SIM_STATE_LOCKED, slot),
        testing::Pair(RadioEvent::RADIO_SIM_ACCOUNT_LOADED, slot)));
    EXPECT_TRUE(invalid->simEvents_.empty());

    observer->simEvents_.clear();
    ASSERT_TRUE(driver.SetPresence(slot, SimGuard::PresenceState::Absent));
    EXPECT_THAT(observer->simEvents_, testing::ElementsAre(testing::Pair(RadioEvent::RADIO_SIM_STATE_CHANGE, slot)));
    EXPECT_TRUE(invalid->simEvents_.empty());
    manager.UnRegisterCoreNotify(slot, observer, RadioEvent::RADIO_SIM_STATE_LOCKED);
    manager.UnRegisterCoreNotify(slot, observer, RadioEvent::RADIO_SIM_ACCOUNT_LOADED);
    manager.UnRegisterCoreNotify(slot, observer, RadioEvent::RADIO_SIM_STATE_CHANGE);
}

TEST(LegacyAccountCompatibility, DataShareReconnectReplacesQueuedRegistrationRetry)
{
    using testing::_;
    Sim028Host::PrimaryEnvironment environment;
    std::atomic<bool> providerReady {false};
    std::atomic<unsigned> registrationWrites {0};
    EXPECT_CALL(*environment.simProvider_, Update(_, _, _)).WillRepeatedly(
        [&](const auto &, const auto &, const auto &values) {
            if (values.valuesMap.count(SimData::SIM_LABEL_INDEX)) {
                ++registrationWrites;
            }
            return providerReady.load() ? 0 : -1;
        });
    auto controller = std::make_shared<MultiSimController>(nullptr,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::shared_ptr<SimFileManager>> {});
    controller->Init();
    auto monitor = std::make_shared<MultiSimMonitor>(controller,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::weak_ptr<SimFileManager>> {});
    monitor->Init();
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
    EXPECT_EQ(registrationWrites.load(), 1u);
    EXPECT_TRUE(monitor->HasInnerEvent(MultiSimMonitor::REGISTER_SIM_NOTIFY_RETRY_EVENT));

    providerReady = true;
    monitor->OnDataShareReady(100);
    EXPECT_FALSE(monitor->HasInnerEvent(MultiSimMonitor::REGISTER_SIM_NOTIFY_RETRY_EVENT));
    EXPECT_EQ(registrationWrites.load(), 2u);
    monitor->OnDataShareReady(100);
    EXPECT_EQ(registrationWrites.load(), 2u);
    EXPECT_TRUE(monitor->Shutdown());
    EXPECT_TRUE(controller->Shutdown());
}

TEST(LegacyAccountCompatibility, StopRejectsNewRegistrationWhileNotificationDrains)
{
    const auto budget = std::chrono::seconds(5);
    LegacyAccountTestDriver driver;
    ASSERT_NO_FATAL_FAILURE(InsertNeighborAndFirst(driver));
    auto &manager = driver.Manager();
    auto original = std::make_shared<FakeAccountCallback>();
    auto late = std::make_shared<FakeAccountCallback>();
    const OHOS::sptr<SimAccountCallback> registered(std::static_pointer_cast<SimAccountCallback>(original));
    const OHOS::sptr<SimAccountCallback> lateRegistration(std::static_pointer_cast<SimAccountCallback>(late));
    std::promise<void> delivering;
    std::promise<void> release;
    auto entered = delivering.get_future();
    auto released = release.get_future();
    // Hold the admitted notification so that Stop is observably in progress during the new registration.
    original->simOnAccountChanged_ = [&] {
        delivering.set_value();
        EXPECT_EQ(released.wait_for(budget), std::future_status::ready);
    };
    ASSERT_EQ(manager.RegisterSimAccountCallback(0, registered), TELEPHONY_SUCCESS);
    auto notification = std::async(std::launch::async, [&] {
        return driver.WriteName(SimGuard::OBSERVED_SLOT, "change during stop");
    });
    EXPECT_EQ(entered.wait_for(budget), std::future_status::ready);
    auto stopper = std::async(std::launch::async, [&] { return manager.Stop(); });
    const auto deadline = std::chrono::steady_clock::now() + budget;
    while (!manager.IsStopping() && !manager.IsStopped() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    EXPECT_TRUE(manager.IsStopping());
    EXPECT_EQ(manager.RegisterSimAccountCallback(0, lateRegistration), TELEPHONY_ERR_LOCAL_PTR_NULL);
    release.set_value();
    EXPECT_EQ(notification.get(), "success");
    EXPECT_TRUE(stopper.get());
    EXPECT_EQ(manager.RegisterSimAccountCallback(0, lateRegistration), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(original->simCalls_.load(), 1u);
    EXPECT_EQ(late->simCalls_.load(), 0u);
}

/** @brief Measures both stored rows independently of the mapping flag test's controller cache checks. */
class LegacyMappingTestDriver final {
public:
    /**
     * @brief Starts counting account notifications after initialization of the locked pair.
     * @param[in,out] rig Borrowed, initialized environment whose Provider expectations and rows the driver updates.
     * @note The caller keeps the environment alive beyond the driver. The environment stops and drains
     *     scheduler callbacks before releasing its Provider and rows, including on early driver exit.
     */
    explicit LegacyMappingTestDriver(Sim028Host::PrimaryEnvironment &rig) : simRig_(rig)
    {
        // The scheduler may already own a copy when the probe is detached.
        Sim028Host::SetInitializationAccountProbe([audit = simAudit_] {
            audit->Record("notify");
            ++audit->simAttempts_;
        });
    }

    /** @brief Detaches the probe while the Provider and its scheduler are still alive. */
    ~LegacyMappingTestDriver() { Sim028Host::SetInitializationAccountProbe({}); }
    LegacyMappingTestDriver(const LegacyMappingTestDriver &) = delete;
    LegacyMappingTestDriver &operator=(const LegacyMappingTestDriver &) = delete;

    /**
     * @brief Drives the real manager with one failed write and one confirmed write.
     * @param[in] action Reviewed mapping operation.
     * @return Stored position and label changes, write counts and account notification attempts.
     */
    std::string CleanupPhase(SimGuard::MappingCleanupAction action)
    {
        using Step = SimGuard::MappingCleanupAction;
        const auto main = Column(simRig_.simRow_, SimData::SLOT_INDEX);
        const auto neighbor = Column(*simRig_.simCompanionRow_, SimData::SLOT_INDEX);
        const auto label = Column(simRig_.simRow_, SimData::SIM_LABEL_INDEX);
        if (action == Step::LockCard) {
            simMainId_ = simRig_.simManager_->GetSimId(1);
            simNeighborId_ = simRig_.simManager_->GetSimId(0);
            return "main-slot=" + main + " neighbor-slot=" + neighbor;
        }
        if (action == Step::ReenterBoth) {
            const auto writes = simAudit_->simWrites_.load();
            const auto attempts = simAudit_->simAttempts_.load();
            const auto first = simRig_.simManager_->NotifySimSlotsMapping(1);
            const auto second = simRig_.simManager_->NotifySimSlotsMapping(0);
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
            return "reentry=" + std::string(first == TELEPHONY_ERR_NO_SIM_CARD &&
                second == TELEPHONY_ERR_NO_SIM_CARD ? "no-sim-card" : "accepted") +
                " writes=+" + std::to_string(simAudit_->simWrites_.load() - writes) +
                " attempts=+" + std::to_string(simAudit_->simAttempts_.load() - attempts);
        }
        const bool fail = action == Step::FailSlot1Write;
        const int slot = fail ? 1 : 0;
        ExpectRemoval(slot, fail);
        EXPECT_EQ(simRig_.simManager_->NotifySimSlotsMapping(slot), TELEPHONY_ERR_SUCCESS);
        if (!SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5))) {
            ADD_FAILURE() << "Mapping did not drain";
            return "mapping still pending";
        }
        const auto original = Column(simRig_.simRow_, SimData::SLOT_INDEX);
        const auto adjacent = Column(*simRig_.simCompanionRow_, SimData::SLOT_INDEX);
        const auto info = "writes=" + std::to_string(simAudit_->simWrites_.load()) +
            " attempts=" + std::to_string(simAudit_->simAttempts_.load());
        EXPECT_EQ(Column(simRig_.simRow_, SimData::SIM_LABEL_INDEX), label);
        if (fail) {
            return info + " row=" + (original == main ? "untouched" : "changed") +
                " label=" + (Column(simRig_.simRow_, SimData::SIM_LABEL_INDEX) == label ? "kept" : "changed") +
                " neighbor=" + (adjacent == neighbor ? "kept" : "changed");
        }
        return info + " row=" + (adjacent == "-1" ? "cleared" : "kept") +
            " other=" + (original == main ? "untouched" : "changed");
    }

    /**
     * @brief Arms a per-slot Provider operation whose callbacks may outlive this driver.
     * @param[in] slot Physical slot whose mapping is changing.
     * @param[in] fail Reject this write before either stored row changes.
     */
    void ExpectRemoval(int slot, bool fail)
    {
        using testing::_;
        simAudit_->ClearOrder();
        // The environment owns the mock and drains workers before releasing its rows.
        // Capture it directly and keep the counters alive independently of this driver.
        EXPECT_CALL(*simRig_.simProvider_, Update(_, _, _)).WillOnce(
            [&rig = simRig_, audit = simAudit_, slot, fail](auto &uri, const auto &where, const auto &bucket) {
                EXPECT_EQ(uri.ToString(), ACCOUNT_TABLE_URI);
                EXPECT_EQ(bucket.valuesMap.count(SimData::SIM_LABEL_INDEX), 0u);
                audit->Record("write");
                std::lock_guard<std::mutex> lock(rig.simMutex_);
                ++audit->simWrites_;
                for (auto *row : {&rig.simRow_, &*rig.simCompanionRow_}) {
                    const bool selected = row->Matches(where);
                    EXPECT_EQ(selected, (row == &rig.simRow_ ? 1 : 0) == slot)
                        << "BEHAVIOR_MISMATCH row=mapping-cleanup-targets-mapped-slot ";
                    if (selected && !fail) {
                        for (const auto &[key, value] : bucket.valuesMap) {
                            row->simCells_[key] = value;
                        }
                    }
                }
                return fail ? -1 : 0;
            }).RetiresOnSaturation();
        EXPECT_CALL(*simRig_.simProvider_, Query(_, _, _, _)).Times(2)
            .WillRepeatedly([audit = simAudit_](auto &, const auto &where, auto &, auto *) {
                const auto &ops = where.Requests();
                const bool current = ops.size() == 1 && ops.front().kind == "GreaterThan" &&
                    ops.front().field == SimData::SLOT_INDEX && ProviderRow::Text(ops.front().value.value) == "-1";
                EXPECT_TRUE(current || ops.empty());
                audit->Record(current ? "current" : "historical");
                return std::shared_ptr<OHOS::DataShare::DataShareResultSet>();
            }).RetiresOnSaturation();
    }

    /**
     * @brief Checks the two cache views after both Provider queries returned no result.
     * @return Observed call order and Historical positions of the original and adjacent accounts.
     */
    std::string RefreshTrace() const
    {
        EXPECT_EQ(simRig_.simManager_->GetSlotId(simMainId_), 1);
        EXPECT_EQ(simRig_.simManager_->GetSlotId(simNeighborId_), 0);
        std::vector<IccAccountInfo> history;
        EXPECT_EQ(simRig_.simManager_->GetAllSimAccountInfoList(false, history), TELEPHONY_ERR_SUCCESS);
        const auto position = [&history](int id) {
            const auto found = std::find_if(history.begin(), history.end(),
                [id](const auto &item) { return item.simId == id; });
            return found == history.end() ? "missing" : std::to_string(found->slotIndex);
        };
        return " order=" + simAudit_->ReadOrder() + " history=" + position(simMainId_) + "," + position(simNeighborId_);
    }

private:
    /**
     * @brief Reads a column under the same lock as Provider writes.
     * @param[in] row Original or adjacent account.
     * @param[in] key Provider column name.
     * @return Stored value or an explicit missing-column marker.
     */
    std::string Column(const ProviderRow &row, const std::string &key)
    {
        std::lock_guard<std::mutex> lock(simRig_.simMutex_);
        const auto cell = row.simCells_.find(key);
        return cell == row.simCells_.end() ? "missing" : ProviderRow::Text(cell->second);
    }

    /** @brief Callback-owned evidence shared with the asynchronous Provider and notification probe. */
    struct Audit {
        /** @brief Starts one operation after the preceding scheduler drain. */
        void ClearOrder()
        {
            std::lock_guard<std::mutex> lock(simOrderMutex_);
            simOrder_.clear();
        }

        /**
         * @brief Serializes evidence across both callback sources.
         * @param[in] event Provider or notification operation observed at this checkpoint.
         */
        void Record(const std::string &event)
        {
            std::lock_guard<std::mutex> lock(simOrderMutex_);
            simOrder_ += (simOrder_.empty() ? "" : ",") + event;
        }

        /** @brief Copies the callback history under lock. @return Ordered events for this attempt. */
        std::string ReadOrder() const
        {
            std::lock_guard<std::mutex> lock(simOrderMutex_);
            return simOrder_;
        }

        mutable std::mutex simOrderMutex_;
        std::string simOrder_;
        std::atomic<unsigned> simAttempts_ {0};
        std::atomic<unsigned> simWrites_ {0};
    };
    Sim028Host::PrimaryEnvironment &simRig_;
    std::shared_ptr<Audit> simAudit_ {std::make_shared<Audit>()};
    int simMainId_ {-1};
    int simNeighborId_ {-1};
};

TEST(LegacyAccountCompatibility, MappingCleanupIsSlotScoped)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, true);
    // Boot cleanup uses the same predicate. Losing it may unbind the locked pair before the first map.
    ASSERT_TRUE(rig.StartLockedCard()) << "BEHAVIOR_MISMATCH row=mapping-cleanup-targets-mapped-slot ";
    ASSERT_TRUE(rig.simCompanionRow_);
    LegacyMappingTestDriver driver(rig);
    SimGuard::ExerciseMappingCleanupCompatibility<SimGuard::MappingChecks::STORE>(
        SimGuard::BehaviorSide::Legacy, driver);
}

TEST(LegacyAccountCompatibility, MappingProviderDrainsAfterDriverExit)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, true);
    ASSERT_TRUE(rig.StartLockedCard());
    ASSERT_TRUE(rig.simCompanionRow_);
    {
        LegacyMappingTestDriver driver(rig);
        // Force the early-return lifetime ordering without relying on a scheduler timeout.
        driver.ExpectRemoval(0, false);
    }
    ASSERT_EQ(rig.simManager_->NotifySimSlotsMapping(0), TELEPHONY_ERR_SUCCESS);
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
    std::lock_guard<std::mutex> lock(rig.simMutex_);
    EXPECT_EQ(ProviderRow::Text(rig.simCompanionRow_->simCells_.at(SimData::SLOT_INDEX)), "-1");
    EXPECT_EQ(ProviderRow::Text(rig.simRow_.simCells_.at(SimData::SLOT_INDEX)), "1");
}
} // namespace

#include "ability_observer.h"
#include "core_service_dump_helper.h"
#include "hisysevent.h"
#include "i_core_service_common_event_hub.h"
#include "operator_config_hisysevent.h"
#include "sim_file.h"
#include "sim_state_tracker.h"
#include "telephony_data_helper.h"

namespace {
/** @brief Records the real Monitor's two subscriptions without delivering background system events. */
class RecordingEventHub final : public ICoreServiceCommonEventHub {
public:
    /**
     * @brief Retain each callback until Monitor unregisters it.
     * @param[in] cb Shared event sink retained by this hub.
     * @param[in] events Event types borrowed only during registration.
     */
    void RegisterCallback(const std::shared_ptr<CoreServiceCommonEventCallback> &cb,
        const std::vector<TelCommonEvent> &events) override
    {
        for (const auto event : events) {
            simSubscribers_[event] = cb;
            ++simRegistrations_;
        }
    }

    /**
     * @brief Remove only the identity passed by the production unsubscribe path.
     * @param[in] cb Borrowed callback identity to release from all matching events.
     */
    void UnregisterCallback(const std::shared_ptr<CoreServiceCommonEventCallback> &cb) override
    {
        for (auto it = simSubscribers_.begin(); it != simSubscribers_.end();) {
            if (it->second == cb) {
                it = simSubscribers_.erase(it);
            } else {
                ++it;
            }
        }
    }

    unsigned simRegistrations_ = 0;
    std::map<TelCommonEvent, std::shared_ptr<CoreServiceCommonEventCallback>> simSubscribers_;
};

/** @brief Count asynchronous RESET_OPKEY_CONFIG deliveries while retaining the real statistic. */
class SpyOperatorStatistics final : public OperatorConfigHisysevent {
public:
    /**
     * @brief Count queued resets and forward each stage to the original writer.
     * @param[in] stage Monitor stage to record.
     * @param[in] slot Recipient slot or the monitor broadcast sentinel.
     */
    void SetMatchSimStateTracker(MatchSimState stage, int32_t slot) override
    {
        if (stage == MatchSimState::RESET_DATASHARE_ERROR) {
            ++simResets_;
        }
        OperatorConfigHisysevent::SetMatchSimStateTracker(stage, slot);
    }

    std::atomic<unsigned> simResets_ {0};
};

/** @brief Keep the Host hub installed through Monitor shutdown even after a fatal test assertion. */
class SubscriptionLifetime final {
public:
    /**
     * @brief Start the isolated Monitor against the supplied Host event hub.
     * @param[in] hub Test-owned hub installed in the otherwise empty Host singleton for this scope.
     */
    explicit SubscriptionLifetime(const std::shared_ptr<RecordingEventHub> &hub)
    {
        simController_->Init();
        CoreManagerInner::GetInstance().SetCommonEventHubObj(hub);
        simMonitor_->Init();
    }

    /** @brief Drain callbacks before releasing the hub and the controller they may still use. */
    ~SubscriptionLifetime()
    {
        EXPECT_TRUE(simMonitor_->Shutdown());
        CoreManagerInner::GetInstance().SetCommonEventHubObj(nullptr);
        EXPECT_TRUE(simController_->Shutdown());
    }

    SubscriptionLifetime(const SubscriptionLifetime &) = delete;
    SubscriptionLifetime &operator=(const SubscriptionLifetime &) = delete;

    /**
     * @brief Access the Monitor under test.
     * @return Reference borrowed until this guard drains the Monitor.
     */
    MultiSimMonitor &Monitor() const
    {
        return *simMonitor_;
    }

private:
    std::shared_ptr<MultiSimController> simController_ = std::make_shared<MultiSimController>(nullptr,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::shared_ptr<SimFileManager>> {});
    std::shared_ptr<MultiSimMonitor> simMonitor_ = std::make_shared<MultiSimMonitor>(simController_,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::weak_ptr<SimFileManager>> {});
};

/**
 * @brief Drive the real scheduled check without advancing wall time.
 * @param[in,out] monitor Live Monitor borrowed from the subscription guard.
 * @param[in] attempts Counter retained by the boot provider through shutdown.
 * @param[in,out] trace Current Legacy subscription observations.
 */
void CheckRegistrationTimeout(MultiSimMonitor &monitor, const std::atomic<unsigned> &attempts,
    SimGuard::BehaviorTrace &trace)
{
    ASSERT_TRUE(monitor.HasInnerEvent(MultiSimMonitor::RETRY_RESET_OPKEY_CONFIG));
    ASSERT_TRUE(monitor.HasInnerEvent(MultiSimMonitor::REGISTER_SIM_NOTIFY_RETRY_EVENT));
    // Deliver the scheduled check now. The real handler removes its delayed copy and replaces the boot retry.
    monitor.SendEvent(MultiSimMonitor::RETRY_RESET_OPKEY_CONFIG);
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
    trace.Check("Subscribe", "timeout", "delayed check before ready", "2/0/0",
        std::to_string(attempts.load()) + "/" +
        std::to_string(monitor.HasInnerEvent(MultiSimMonitor::RETRY_RESET_OPKEY_CONFIG)) + "/" +
        std::to_string(monitor.HasInnerEvent(MultiSimMonitor::REGISTER_SIM_NOTIFY_RETRY_EVENT)));
}

TEST(LegacyAccountCompatibility, MigrationP64Subscriptions)
{
    std::atomic<unsigned> attempts {0};
    Sim028Host::PrimaryEnvironment rig;
    using testing::_;
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillRepeatedly(
        [&attempts](const auto &, const auto &, const auto &values) {
            if (values.valuesMap.count(SimData::SIM_LABEL_INDEX)) {
                return ++attempts > 1 ? 0 : -1;
            }
            return 0;
        });
    Sim028Host::RecordingAbilityManager abilities;
    auto hub = std::make_shared<RecordingEventHub>();
    SubscriptionLifetime subscription(hub);
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Legacy);
    const auto snapshot = [&abilities, &hub] {
        return std::to_string(abilities.simListeners_.size()) + "/" + std::to_string(hub->simRegistrations_) +
            "/" + std::to_string(hub->simSubscribers_.size());
    };
    trace.Check("Subscribe", "init", "init", "2/0/0", snapshot());
    abilities.Notify(OHOS::TELEPHONY_STATE_REGISTRY_SYS_ABILITY_ID, true);
    abilities.Notify(OHOS::COMMON_EVENT_SERVICE_ID, true);
    abilities.Notify(OHOS::COMMON_EVENT_SERVICE_ID, true);
    EXPECT_EQ(hub->simSubscribers_.count(TelCommonEvent::DATA_SHARE_READY), 1u);
    EXPECT_EQ(hub->simSubscribers_.count(TelCommonEvent::USER_SWITCHED), 1u);
    trace.Check("Subscribe", "repeat", "registry+ ces+ ces+", "2/2/2", snapshot());
    ASSERT_NO_FATAL_FAILURE(CheckRegistrationTimeout(subscription.Monitor(), attempts, trace));
    abilities.Notify(OHOS::TELEPHONY_STATE_REGISTRY_SYS_ABILITY_ID, false);
    trace.Check("Subscribe", "registry-down", "registry-", "2/2/2", snapshot());
    abilities.Notify(OHOS::COMMON_EVENT_SERVICE_ID, false);
    trace.Check("Subscribe", "removed", "ces-", "0/2/0", snapshot());
    abilities.Notify(OHOS::COMMON_EVENT_SERVICE_ID, true);
    abilities.Notify(OHOS::TELEPHONY_STATE_REGISTRY_SYS_ABILITY_ID, true);
    trace.Check("Subscribe", "restarted", "ces+ registry+", "0/2/0", snapshot());
    trace.Publish(0, 748959862723453663ULL);
}

TEST(LegacyAccountCompatibility, MigrationP64Users)
{
    using testing::_;
    Sim028Host::PrimaryEnvironment rig;
    std::atomic<unsigned> attempts {0};
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillRepeatedly(
        [&attempts](const auto &, const auto &, const auto &values) {
            if (values.valuesMap.count(SimData::SIM_LABEL_INDEX)) {
                return ++attempts > 1 ? 0 : -1;
            }
            return 0;
        });
    auto controller = std::make_shared<MultiSimController>(nullptr,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::shared_ptr<SimFileManager>> {});
    controller->Init();
    auto monitor = std::make_shared<MultiSimMonitor>(controller,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::weak_ptr<SimFileManager>> {});
    auto statistics = std::make_shared<SpyOperatorStatistics>();
    monitor->SetOperatorConfigHisysevent(statistics);
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Legacy);
    const auto observe = [&] {
        EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
        return std::to_string(attempts.load()) + "/" + std::to_string(statistics->simResets_.load()) + "/" +
            std::to_string(monitor->HasInnerEvent(MultiSimMonitor::REGISTER_SIM_NOTIFY_RETRY_EVENT));
    };
    monitor->OnUserSwitched(101);
    trace.Check("Switch", "early", "switch 101", "0/0/0", observe());
    monitor->OnDataShareReady(-1);
    trace.Check("Switch", "retry", "ready -1 after 101", "1/0/1", observe());
    monitor->OnUserSwitched(0);
    trace.Check("Switch", "zero", "switch 0", "2/0/0", observe());
    monitor->OnDataShareReady(100);
    monitor->OnUserSwitched(100);
    trace.Check("Switch", "normal", "ready 100 switch 100", "2/0/0", observe());
    monitor->OnUserSwitched(-1);
    trace.Check("Switch", "negative", "switch -1", "2/1/0", observe());
    for (int user : {101, 101, 102, 103, 101}) {
        monitor->OnUserSwitched(user);
        EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
    }
    trace.Check("Switch", "evicted", "101 101 102 103 101", "2/5/0", observe());
    monitor->ClearUserId();
    monitor->OnUserSwitched(101);
    trace.Check("Switch", "cleared", "clear 101", "2/6/0", observe());
    EXPECT_TRUE(monitor->Shutdown());
    EXPECT_TRUE(controller->Shutdown());
    trace.Publish(0, 3963478606192343065ULL);
}

TEST(LegacyAccountCompatibility, MigrationP64Provider)
{
    using testing::_;
    Sim028Host::PrimaryEnvironment rig;
    auto helper = OHOS::DelayedSingleton<TelephonyDataHelper>::GetInstance();
    helper->ResetDataShareError();
    std::string requests;
    EXPECT_CALL(rig.simServices_, CreateDataShare(_, _, _, _, _)).WillRepeatedly(
        [&requests](const auto &token, const auto &uri, const auto &extension, int wait, bool) {
            EXPECT_NE(token, nullptr);
            EXPECT_TRUE(extension.empty());
            requests += uri + ":" + std::to_string(wait) + "/";
            return nullptr;
        });
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Legacy);
    EXPECT_EQ(helper->CreateSimHelper(), nullptr);
    EXPECT_EQ(helper->CreateSimHelper(7), nullptr);
    EXPECT_FALSE(helper->IsDataShareError());
    EXPECT_EQ(helper->CreateOpKeyHelper(8), nullptr);
    trace.Check("Create", "routes", "sim default sim 7 opkey 8",
        "datashare:///com.ohos.simability?user=100:2/datashare:///com.ohos.simability?user=100:7/"
        "datashare:///com.ohos.opkeyability?user=100:8/", requests);
    trace.Check("Create", "failure", "creator null", "1", std::to_string(helper->IsDataShareError()));
    helper->ResetDataShareError();
    trace.Check("Create", "queries", "sim opkey query",
        "datashare:///com.ohos.simability/sim/sim_info datashare:///com.ohos.opkeyability/opkey/opkey_info",
        SIM_INFO_URI + " " + OPKEY_INFO_URI);
    trace.Publish(0, 10057780264107770340ULL);
}

/**
 * @brief Capture the payload of a real synchronous HiSysEvent report on this thread.
 * @param[in,out] statistics Original per-slot match writer, borrowed through report completion.
 * @param[in] slot Slot to report.
 * @return File mask, first reason, stages, failure mask and allowed matching fields.
 */
std::string ReadMatchReport(OperatorConfigHisysevent &statistics, int32_t slot)
{
    std::string report;
    Sim028Host::g_simMatchObserver = [&report, slot](int32_t actual, unsigned files, int reason, uint32_t stages,
        uint32_t failures, const std::string &fields) {
        EXPECT_EQ(actual, slot);
        report = std::to_string(files) + ":" + std::to_string(reason) + ":" + std::to_string(stages) + ":" +
            std::to_string(failures) + ":" + fields;
    };
    statistics.ReportMatchSimChr(slot);
    Sim028Host::g_simMatchObserver = nullptr;
    return report;
}

/** @brief A controllable SIM file routes the Monitor reset through the real IccFile observer. */
class HostConfigFile final : public SimFile {
public:
    /**
     * @brief Supply the file state without starting a second radio stack.
     * @param[in] ril Non-null fixture radio retained until Shutdown reads the last serial number.
     * @param[in] loaded Whether Records completed before this reset.
     */
    HostConfigFile(const std::shared_ptr<ITelRilManager> &ril, bool loaded) : SimFile(nullptr)
    {
        telRilManager_ = ril;
        slotId_ = 1;
        isSimRecordLoaded_ = loaded;
    }
};

/** @brief Own a SIM file so Monitor and Tracker use the same production notification path. */
class HostConfigManager final : public SimFileManager {
public:
    /**
     * @brief Bind a SIM file to slot one with no radio subscriptions.
     * @param[in] ril Non-null fixture radio shared with the owned file until its shutdown.
     * @param[in] loaded Whether Records completed before this reset.
     */
    HostConfigManager(const std::shared_ptr<ITelRilManager> &ril, bool loaded) : SimFileManager({}, {})
    {
        slotId_ = 1;
        simFile_ = std::make_shared<HostConfigFile>(ril, loaded);
    }
};

/** @brief Own the slot-one file, cache and tracker through a single reset sequence. */
struct ConfigSession final {
    /**
     * @brief Assemble the real file observer and tracker on the fixture radio.
     * @param[in] ril Radio retained until file shutdown.
     * @param[in] loaded Initial Records completion flag.
     */
    ConfigSession(const std::shared_ptr<ITelRilManager> &ril, bool loaded)
        : simFiles_(std::make_shared<HostConfigManager>(ril, loaded))
    {
        simTracker_->SetOperatorConfigHisysevent(simStatistics_);
    }

    /** @brief Detach the observer before ending the lifetime of the cache and file. */
    ~ConfigSession()
    {
        if (simRegistered_) {
            EXPECT_TRUE(simTracker_->UnRegisterOperatorConfigUpdate());
        }
        EXPECT_TRUE(simCache_->Shutdown());
        EXPECT_TRUE(simFiles_->Shutdown());
    }

    ConfigSession(const ConfigSession &) = delete;
    ConfigSession &operator=(const ConfigSession &) = delete;

    std::shared_ptr<HostConfigManager> simFiles_;
    std::shared_ptr<OperatorConfigCache> simCache_ = std::make_shared<OperatorConfigCache>(simFiles_, nullptr, 1);
    std::shared_ptr<SimStateTracker> simTracker_ = std::make_shared<SimStateTracker>(simFiles_, simCache_, 1);
    std::shared_ptr<OperatorConfigHisysevent> simStatistics_ = std::make_shared<OperatorConfigHisysevent>();
    bool simRegistered_ = false;
};

/**
 * @brief Drive both user switches and their actual file notifications in one Monitor lifetime.
 * @param[in,out] rig Host parameters shared with the file and tracker.
 * @param[in,out] session Slot owners kept alive until Monitor shutdown.
 * @param[in,out] monitor Live Monitor with a scheduled check.
 * @param[in] resets Monitor stage counter retained by the caller.
 * @param[in,out] trace Current Legacy tracker observations.
 */
void CheckLoadedSwitch(Sim028Host::PrimaryEnvironment &rig, ConfigSession &session, MultiSimMonitor &monitor,
    const SpyOperatorStatistics &resets, SimGuard::BehaviorTrace &trace)
{
    const auto &tracker = session.simTracker_;
    const auto &statistics = session.simStatistics_;
    const auto &files = session.simFiles_;
    monitor.OnDataShareReady(100);
    rig.simParametersDb_["telephony.is_block_load_operatorconfig1"] = "true";
    rig.simParametersDb_["telephony.is_block_load_operatorconfig0"] = "true";
    monitor.SendEvent(MultiSimMonitor::RETRY_RESET_OPKEY_CONFIG, 0, 180000);
    ASSERT_TRUE(monitor.HasInnerEvent(MultiSimMonitor::RETRY_RESET_OPKEY_CONFIG));
    monitor.OnUserSwitched(101);
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
    using OHOS::AppExecFwk::InnerEvent;
    tracker->ProcessEvent(InnerEvent::Get(RadioEvent::RADIO_SIM_RECORDS_LOADED, 0));
    trace.Check("Tracker", "neighbor", "slot 1 receives slot 0", "0:0:0:0:///", ReadMatchReport(*statistics, 1));
    tracker->ProcessEvent(InnerEvent::Get(RadioEvent::RADIO_SIM_RECORDS_LOADED, 1));
    auto opkey = std::make_shared<std::vector<std::string>>(std::initializer_list<std::string> {"1", "test", "net"});
    tracker->ProcessEvent(InnerEvent::Get(RadioEvent::RADIO_SIM_OPKEY_LOADED, opkey));
    trace.Check("Tracker", "blocked", "block 1 switch 101 records opkey", "0:0:6400:0:///",
        ReadMatchReport(*statistics, 1));
    trace.Check("Tracker", "cancel", "switch before delayed check", "1/0",
        std::to_string(resets.simResets_.load()) + "/" +
        std::to_string(monitor.HasInnerEvent(MultiSimMonitor::RETRY_RESET_OPKEY_CONFIG)));
    // This switch must cause the load through the registered observer, without injecting a tracker update.
    session.simRegistered_ = tracker->RegisterOperatorConfigUpdate();
    ASSERT_TRUE(session.simRegistered_);
    files->SetOpKey("old");
    monitor.OnUserSwitched(102);
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
    trace.Check("Tracker", "switched-load", "switch 102 loaded slot 1", "2/1/false/true/0:3:6400:0:///",
        std::to_string(resets.simResets_.load()) + "/" + std::to_string(files->GetOpKey().empty()) + "/" +
        rig.simParametersDb_["telephony.is_block_load_operatorconfig1"] + "/" +
        rig.simParametersDb_["telephony.is_block_load_operatorconfig0"] + "/" + ReadMatchReport(*statistics, 1));
    EXPECT_EQ(rig.simParametersDb_["telephony.is_block_load_operatorconfig1"], "false");
    tracker->ProcessEvent(InnerEvent::Get(RadioEvent::RADIO_SIM_RECORDS_LOADED, 1));
    trace.Check("Tracker", "update", "config update then records", "0:3:6400:0:///", ReadMatchReport(*statistics, 1));
}

/**
 * @brief Verify the cache and loader branches after detaching the switch listener.
 * @param[in,out] rig Host parameters used by both slots.
 * @param[in,out] session Slot-one file, tracker and match writer.
 * @param[in,out] trace Current Legacy tracker observations.
 */
void CheckOpKeyResults(Sim028Host::PrimaryEnvironment &rig, ConfigSession &session, SimGuard::BehaviorTrace &trace)
{
    const auto &tracker = session.simTracker_;
    const auto &statistics = session.simStatistics_;
    const auto &files = session.simFiles_;
    // The loaded slot consumes its pending update even if the Host has no operator file on disk.
    using OHOS::AppExecFwk::InnerEvent;
    auto opkey = std::make_shared<std::vector<std::string>>(std::initializer_list<std::string> {"1", "test", "net"});
    const std::string pending = "telephony.is_update_operatorconfig1";
    rig.simParametersDb_[pending] = "true";
    statistics->InitOperatorConfigHisysevent(1, 2);
    tracker->ProcessEvent(InnerEvent::Get(RadioEvent::RADIO_SIM_OPKEY_LOADED, opkey));
    trace.Check("Tracker", "valid", "key and name cache update", "test/net/false/0:1:512:0:///",
        OHOS::Str16ToStr8(files->GetOpKey()) + "/" + OHOS::Str16ToStr8(files->GetOpName()) + "/" +
        rig.simParametersDb_[pending] + "/" + ReadMatchReport(*statistics, 1));
    rig.simParametersDb_[pending] = "true";
    opkey->at(2).clear();
    tracker->ProcessEvent(InnerEvent::Get(RadioEvent::RADIO_SIM_OPKEY_LOADED, opkey));
    trace.Check("Tracker", "invalid", "missing name card present", "1/1/false/0:1:1536:0:///",
        std::to_string(files->GetOpKey().empty()) + "/" + std::to_string(files->GetOpName().empty()) + "/" +
        rig.simParametersDb_[pending] + "/" + ReadMatchReport(*statistics, 1));
    auto absent = std::make_shared<SimFileManager>(std::weak_ptr<ITelRilManager> {}, std::weak_ptr<SimStateManager> {});
    auto other = std::make_shared<SimStateTracker>(absent, nullptr, 0);
    other->SetOperatorConfigHisysevent(statistics);
    absent->SetOpKey("old");
    absent->SetOpName("old");
    rig.simParametersDb_["telephony.is_block_load_operatorconfig0"] = "false";
    rig.simParametersDb_["telephony.is_update_operatorconfig0"] = "true";
    *opkey = {"0", "", "net"};
    other->ProcessEvent(InnerEvent::Get(RadioEvent::RADIO_SIM_OPKEY_LOADED, opkey));
    trace.Check("Tracker", "absent", "missing key card absent", "1/1/true/0:1:0:0:///",
        std::to_string(absent->GetOpKey().empty()) + "/" + std::to_string(absent->GetOpName().empty()) + "/" +
        rig.simParametersDb_["telephony.is_update_operatorconfig0"] + "/" + ReadMatchReport(*statistics, 0));
    EXPECT_TRUE(absent->Shutdown());
}

/**
 * @brief Capture a real file reset with no completed reads, then load Records on that slot.
 * @param[in,out] rig Host parameters and DataShare service used by the original owners.
 * @param[in] blocked Initial block parameter. Seed the opposite update value to expose missed writes.
 * @param[in,out] trace Current Legacy tracker observations.
 */
void CheckUnloadedReset(Sim028Host::PrimaryEnvironment &rig, bool blocked, SimGuard::BehaviorTrace &trace)
{
    using OHOS::AppExecFwk::InnerEvent;
    ConfigSession session(rig.simRil_, false);
    session.simRegistered_ = session.simTracker_->RegisterOperatorConfigUpdate();
    ASSERT_TRUE(session.simRegistered_);
    const std::string pending = "telephony.is_update_operatorconfig1";
    const std::string block = "telephony.is_block_load_operatorconfig1";
    rig.simParametersDb_[pending] = blocked ? "false" : "true";
    rig.simParametersDb_[block] = blocked ? "true" : "false";
    auto helper = OHOS::DelayedSingleton<TelephonyDataHelper>::GetInstance();
    EXPECT_EQ(helper->CreateOpKeyHelper(8), nullptr);
    EXPECT_TRUE(helper->IsDataShareError());
    const auto start = rig.simWrites_.size();
    session.simFiles_->UpdateOpkeyConfig();
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
    std::vector<std::pair<std::string, std::string>> writes {{pending, blocked ? "true" : "false"}};
    if (blocked) {
        writes.emplace_back(block, "false");
    }
    const std::vector<std::pair<std::string, std::string>> actual(
        rig.simWrites_.begin() + start, rig.simWrites_.end());
    EXPECT_EQ(actual, writes);
    const auto before = rig.simParametersDb_[pending] + "/" + rig.simParametersDb_[block] + "/" +
        std::to_string(helper->IsDataShareError()) + "/" + ReadMatchReport(*session.simStatistics_, 1);
    session.simTracker_->ProcessEvent(InnerEvent::Get(RadioEvent::RADIO_SIM_RECORDS_LOADED, 1));
    const auto result = before + "/" + rig.simParametersDb_[pending] + "/" +
        ReadMatchReport(*session.simStatistics_, 1);
    if (blocked) {
        trace.Check("Tracker", "unloaded-blocked", "blocked file reset then records",
            "true/false/0/0:0:0:0:////false/0:2:2048:0:///", result);
    } else {
        trace.Check("Tracker", "unloaded-open", "open file reset then records",
            "false/false/0/0:0:0:0:////false/0:2:2048:0:///", result);
    }
    helper->ResetDataShareError();
}

TEST(LegacyAccountCompatibility, MigrationP64Config)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, false);
    ASSERT_TRUE(rig.StartLockedCard());
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Legacy);
    {
        ConfigSession session(rig.simRil_, true);
        auto resets = std::make_shared<SpyOperatorStatistics>();
        // Shutdown walks state and file entries at the same slot, including an absent state manager.
        std::vector<std::weak_ptr<SimFileManager>> fileSlots {{}, session.simFiles_};
        auto monitor = std::make_shared<MultiSimMonitor>(nullptr,
            std::vector<std::shared_ptr<SimStateManager>>(fileSlots.size()), fileSlots);
        monitor->SetOperatorConfigHisysevent(resets);
        CheckLoadedSwitch(rig, session, *monitor, *resets, trace);
        EXPECT_TRUE(monitor->Shutdown());
        if (testing::Test::HasFatalFailure()) {
            return;
        }
        EXPECT_TRUE(session.simTracker_->UnRegisterOperatorConfigUpdate());
        session.simRegistered_ = false;
        CheckOpKeyResults(rig, session, trace);
    }
    ASSERT_NO_FATAL_FAILURE(CheckUnloadedReset(rig, true, trace));
    ASSERT_NO_FATAL_FAILURE(CheckUnloadedReset(rig, false, trace));
    trace.Publish(0, 13778688941050746037ULL);
}

TEST(LegacyAccountCompatibility, MigrationP64Match)
{
    OperatorConfigHisysevent statistics;
    statistics.InitOperatorConfigHisysevent(1, 2);
    statistics.SetMatchSimFile(1, MatchSimFileType::MATCH_SPN, "test");
    statistics.SetMatchSimFile(1, MatchSimFileType::MATCH_GID1, "a");
    statistics.SetMatchSimFile(1, MatchSimFileType::MATCH_GID2, "b");
    statistics.SetMatchSimFile(1, MatchSimFileType::MATCH_MCCMNC, "00101");
    statistics.SetMatchSimStateTracker(MatchSimState::CREATE_SIM_HELPER_FAIL, 1);
    statistics.SetMatchSimStateTracker(MatchSimState::GET_OPKEY_FROM_SIM_FAIL, 1);
    statistics.SetMatchSimStateTracker(MatchSimState::SEND_OPC_FAIL, 0);
    statistics.SetMatchSimStateTracker(static_cast<int8_t>(32), 1);
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Legacy);
    trace.Check("Report", "failures", "slot 1 spn gid1 gid2 mccmnc stages 1 3 32",
        "60:0:10:10:test/a/b/00101", ReadMatchReport(statistics, 1));
    statistics.SetMatchSimStateTracker(MatchSimState::SEND_OPC_FAIL, 1);
    trace.Check("Report", "send-failed", "send failed 1", "60:0:2097162:2097152:test/a/b/00101",
        ReadMatchReport(statistics, 1));
    statistics.SetMatchSimStateTracker(MatchSimState::SEND_OPC_SUCC, 1);
    trace.Check("Report", "sent", "send success 1", "60:0:3145738:0:test/a/b/00101", ReadMatchReport(statistics, 1));
    trace.Check("Report", "other", "read slot 0", "0:0:2097152:2097152:///", ReadMatchReport(statistics, 0));
    trace.Publish(0, 3983821326645107968ULL);
}

TEST(LegacyAccountCompatibility, MigrationP64Dump)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, false);
    ASSERT_TRUE(rig.StartLockedCard());
    std::string result = "stale-iccid-imsi-number";
    ASSERT_TRUE(CoreServiceDumpHelper().Dump({"-core_service_info"}, result));
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Legacy);
    const auto time = result.find("Ohos core_service");
    ASSERT_NE(time, std::string::npos);
    trace.Observe("Dump", "help", "core info", result.substr(0, time));
    trace.Check("Dump", "fields", "absent 0 locked 1 empty signal",
        "Ohos core_service service:\nBindTime = 20\nEndTime = 32\nSpendTime = 12\n"
        "SlotId = 1\nIsSimActive = TRUE\nIsNrSupported = TRUE\nSignalLevel = \nCardType = SINGLE_MODE_USIM_CARD\n"
        "SimState = SIM_STATE_LOCKED\nSpn = 测试\nOperatorName = TestNet\nPsRadioTech = RADIO_TECHNOLOGY_LTE\n"
        "CsRadioTech = RADIO_TECHNOLOGY_GSM\n\n", result.substr(time));
    for (const auto *hidden : {"ICCID", "IMSI", "MSISDN", "Number", "stale-", "SlotId = 0"}) {
        EXPECT_EQ(result.find(hidden), std::string::npos);
    }
    trace.Publish(0, 1975518351883368787ULL);
}
} // namespace
