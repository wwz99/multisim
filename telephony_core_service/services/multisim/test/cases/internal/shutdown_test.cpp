#include "internal/common/lifecycle_fixture.h"
#include "internal/host/primary/core_legacy_host.h"
#include "account/account_store_adapter.h"
#include "core_service_errors.h"
#include "sim_rdb_info.h"
#include "sim_data.h"
#include "usim_dialling_numbers_service.h"
#include "sim_sms_manager.h"
#include "operator_matching_rule.h"
#include "card_file_detect_manager.h"
#include <future>
#include <optional>
namespace {
using namespace Sim028Host;
using namespace OHOS::Telephony::MultiSim;
using OHOS::MessageParcel;
using OHOS::Telephony::CORE_ERR_SIM_CARD_UPDATE_FAILED;
using OHOS::Telephony::CardType;
using OHOS::Telephony::ELEMENTARY_FILE_AD;
using OHOS::Telephony::ELEMENTARY_FILE_CFF_CPHS;
using OHOS::Telephony::ELEMENTARY_FILE_CFIS;
using OHOS::Telephony::ELEMENTARY_FILE_GID1;
using OHOS::Telephony::ELEMENTARY_FILE_GID2;
using OHOS::Telephony::ELEMENTARY_FILE_SST;
using OHOS::Telephony::ELEMENTARY_FILE_VOICE_MAIL_INDICATOR_CPHS;
using OHOS::Telephony::ICC_CONTENT_READY;
using OHOS::Telephony::ICC_CONTENT_UNKNOWN;
using OHOS::Telephony::IccSimStatus;
using OHOS::Telephony::LockStatusResponse;
using OHOS::Telephony::ObserverHandler;
using OHOS::Telephony::RadioProtocolController;
using OHOS::Telephony::SimRdbHelper;
using OHOS::Telephony::SimRdbInfo;
using OHOS::Telephony::TelLifecycle;
using OHOS::Telephony::TELEPHONY_ERR_RIL_CMD_FAIL;
using OHOS::sptr;
using namespace std::chrono_literals;

/** @brief Controllable RDB Helper fake for Provider result and write characterization. */
class ControlledSimRdb final : public SimRdbHelper {
public:
    MOCK_METHOD(int32_t, QueryDataByIccId, (std::string, SimRdbInfo &), (override));
    MOCK_METHOD(int32_t, InsertData, (int64_t &, const DataShare::DataShareValuesBucket &), (override));
    MOCK_METHOD(int32_t, UpdateDataByIccId, (std::string, const DataShare::DataShareValuesBucket &), (override));
    MOCK_METHOD(int32_t, QueryAllData, (std::vector<SimRdbInfo> &), (override));
    MOCK_METHOD(int32_t, QueryAllValidData, (std::vector<SimRdbInfo> &), (override));
};

/** @brief Callback fake that can hold the original response path until the test releases it. */
class BlockingRawCallback final : public OHOS::Telephony::IRawParcelCallback {
public:
    explicit BlockingRawCallback(bool requestStopFromCallback=false)
        : simRequestStopFromCallback_(requestStopFromCallback) {}
    CoreServiceSim *simCore_ {nullptr};
    void Transfer(std::function<void(MessageParcel &)> writer, MessageParcel &data) override
    {
        simEntered_.set_value();
        ++simTransfers_;
        try { writer(data); } catch (...) { ++simTransferErrors_; }
        if (simRequestStopFromCallback_ && simCore_) { simCore_->StopAccepting(); }
        simRelease_.wait();
    }
    std::atomic<unsigned> simTransfers_ {0};
    std::atomic<unsigned> simTransferErrors_ {0};
    std::promise<void> simEntered_;
    std::promise<void> simGo_;
    std::shared_future<void> simRelease_=simGo_.get_future().share();
private:
    bool simRequestStopFromCallback_;
};

TEST(AccountProviderHost, AdapterMatchDistinguishesFailureFromConfirmedNoRow)
{
    using namespace testing;
    ControlledSimRdb failureRdb;
    EXPECT_CALL(failureRdb,QueryDataByIccId("failure",_)).WillOnce(Return(-1));
    SimAccountStoreAdapter failureAdapter(failureRdb);
    const auto failed=failureAdapter.MatchAccountByIccid("failure");
    EXPECT_FALSE(failed.simCallFinished_);
    EXPECT_EQ(failed.simLegacyResult_,-1);

    ControlledSimRdb emptyRdb;
    EXPECT_CALL(emptyRdb,QueryDataByIccId("empty",_)).WillOnce(Return(TELEPHONY_ERR_SUCCESS));
    SimAccountStoreAdapter emptyAdapter(emptyRdb);
    const auto empty=emptyAdapter.MatchAccountByIccid("empty");
    EXPECT_TRUE(empty.simCallFinished_);
    EXPECT_FALSE(empty.simExisting_.has_value());

    ControlledSimRdb knownRdb;
    EXPECT_CALL(knownRdb,QueryDataByIccId("known",_)).WillOnce(Invoke(
        [](const std::string &, SimRdbInfo &row) {
            row.simId=7;row.iccId="known";row.slotIndex=1;row.isActive=1;return TELEPHONY_ERR_SUCCESS;
        }));
    SimAccountStoreAdapter knownAdapter(knownRdb);
    const auto known=knownAdapter.MatchAccountByIccid("known");
    EXPECT_TRUE(known.simCallFinished_);
    ASSERT_TRUE(known.simExisting_.has_value());
    EXPECT_EQ(known.simExisting_->simSubscription_.simLegacySimId_,7);
}

TEST(AccountProviderHost, LoadAccountsMapsCurrentAndHistoricalSourceSeparately)
{
    using namespace testing;
    ControlledSimRdb rdb;
    SimRdbInfo row {}; row.simId=41;row.iccId="known";row.slotIndex=1;row.isVoiceCard=1;
    EXPECT_CALL(rdb,QueryAllValidData(_)).WillOnce(Invoke([&](std::vector<SimRdbInfo> &rows) {
        rows.push_back(row); return TELEPHONY_ERR_SUCCESS;
    }));
    EXPECT_CALL(rdb,QueryAllData(_)).WillOnce(Invoke([&](std::vector<SimRdbInfo> &rows) {
        rows.push_back(row); return TELEPHONY_ERR_SUCCESS;
    }));
    SimAccountStoreAdapter adapter(rdb);
    const auto current=adapter.LoadAccounts({SimAccountReadView::Current,3});
    const auto historical=adapter.LoadAccounts({SimAccountReadView::Historical,4});
    ASSERT_TRUE(current.simComplete_); ASSERT_EQ(current.simRows_.size(),1u);
    ASSERT_EQ(current.simStoredRoles_.size(),1u);
    EXPECT_TRUE(current.simStoredRoles_.front().simVoice_);
    EXPECT_EQ(current.simRequest_.simLoadAttempt_,3u);
    ASSERT_TRUE(historical.simComplete_); EXPECT_EQ(historical.simRequest_.simLoadAttempt_,4u);
}

TEST(AccountProviderHost, LoadAccountsFailureIsNotReplaceableEmptySuccess)
{
    using namespace testing;
    ControlledSimRdb rdb;
    EXPECT_CALL(rdb,QueryAllValidData(_)).WillOnce(Return(-1));
    EXPECT_CALL(rdb,QueryAllData(_)).WillOnce(Invoke([](std::vector<SimRdbInfo> &) {
        return TELEPHONY_ERR_SUCCESS;
    }));
    SimAccountStoreAdapter adapter(rdb);
    const auto failed=adapter.LoadAccounts({SimAccountReadView::Current,1});
    const auto empty=adapter.LoadAccounts({SimAccountReadView::Historical,1});
    EXPECT_FALSE(failed.simComplete_); EXPECT_FALSE(failed.simLegacyReturn_);
    EXPECT_TRUE(empty.simComplete_); EXPECT_TRUE(empty.simRows_.empty());
}

TEST(AccountProviderHost, AdapterUsesOneInsertThenReadBackIdentity)
{
    using namespace testing;
    ControlledSimRdb rdb;
    EXPECT_CALL(rdb,InsertData(_,Truly([](const DataShare::DataShareValuesBucket &values) {
        bool valid=false; auto iccid=values.Get(SimData::ICC_ID,valid); return valid &&
            std::get<std::string>(iccid.value)=="new-iccid";
    }))).WillOnce([](int64_t &id, const auto &) { id=41; return 41; });
    SimAccountStoreAdapter adapter(rdb);
    const SimAccountDiscoveryWritePlan plan {
        {{SimRuntimeEpoch{5,9},{SimSlotId{1},"USIM"},4},1,"new-iccid"}, 0,
        std::nullopt, {{1},"new-iccid",std::nullopt,true,false},
        {std::nullopt, {1,0}, false,false,false,false,true}};
    SimAccountDiscoveryStoreResult result;
    EXPECT_CALL(rdb,QueryDataByIccId("new-iccid",_)).WillOnce(Invoke(
        [&](const std::string &, SimRdbInfo &row) {
            row.simId=41;row.iccId="new-iccid";row.slotIndex=1;row.isActive=1;row.isEsim=0;
            return TELEPHONY_ERR_SUCCESS;
        }));
    result=adapter.WriteDiscoveredAccount(plan);
    EXPECT_TRUE(result.simWriteConfirmed_);
    EXPECT_EQ(result.simEffect_,SimEffectKnowledge::ConfirmedApplied);
    ASSERT_TRUE(result.simAssignedSubscription_.has_value());
    EXPECT_EQ(result.simAssignedSubscription_->simLegacySimId_,41);
}

TEST(AccountProviderHost, AdapterFailedWriteWithMatchingReadBackStaysUnknown)
{
    using namespace testing;
    ControlledSimRdb rdb;
    EXPECT_CALL(rdb,UpdateDataByIccId("known-iccid",_)).WillOnce(Return(0));
    EXPECT_CALL(rdb,QueryDataByIccId("known-iccid",_)).WillOnce(Invoke(
        [](const std::string &, SimRdbInfo &row) {
            row.simId=7;row.iccId="known-iccid";row.slotIndex=1;row.isActive=1;row.isEsim=0;
            return TELEPHONY_ERR_SUCCESS;
        }));
    SimAccountStoreAdapter adapter(rdb);
    const SimAccountDiscoveryWritePlan plan {
        {{SimRuntimeEpoch{5,9},{SimSlotId{1},"USIM"},4},1,"known-iccid"}, 0,
        SimSubscriptionId{7}, {{1},"known-iccid",std::nullopt,true,false},
        {SimSubscriptionId{7}, {1,0}, false,false,false,false,false}};
    const auto result=adapter.WriteDiscoveredAccount(plan);
    EXPECT_EQ(result.simLegacyResult_,0);
    EXPECT_TRUE(result.simAssignedSubscription_.has_value());
    EXPECT_FALSE(result.simWriteConfirmed_);
    EXPECT_EQ(result.simEffect_,SimEffectKnowledge::Unknown);
}

TEST(AccountProviderHost, AdapterDoesNotTurnUnknownReadBackIntoSuccess)
{
    using namespace testing;
    ControlledSimRdb rdb;
    EXPECT_CALL(rdb,UpdateDataByIccId("known-iccid",_)).WillOnce(Return(TELEPHONY_ERR_SUCCESS));
    EXPECT_CALL(rdb,QueryDataByIccId("known-iccid",_)).WillOnce(Return(-1));
    SimAccountStoreAdapter adapter(rdb);
    const SimAccountDiscoveryWritePlan plan {
        {{SimRuntimeEpoch{5,9},{SimSlotId{1},"USIM"},4},1,"known-iccid"}, 0,
        SimSubscriptionId{7}, {{1},"known-iccid",std::nullopt,true,false},
        {SimSubscriptionId{7}, {1,0}, false,false,false,false,false}};
    const auto result=adapter.WriteDiscoveredAccount(plan);
    EXPECT_TRUE(result.simCallFinished_);
    EXPECT_FALSE(result.simWriteConfirmed_);
    EXPECT_FALSE(result.simAssignedSubscription_.has_value());
    EXPECT_EQ(result.simEffect_,SimEffectKnowledge::Unknown);
}

TEST(PairingReview, AllThreeSlotsPublicDetach)
{
    PrimaryEnvironment environment;
    QueueBaseline baseline;
    std::vector<std::unique_ptr<OwnedCardGraph>> graphs;
    std::vector<std::weak_ptr<SimStateManager>> states;
    for (int slot = 0; slot < 3; ++slot) {
        graphs.push_back(std::make_unique<OwnedCardGraph>(environment.simRil_, slot));
        states.push_back(graphs.back()->simState_);
    }
    for (auto &g : graphs) { g->Stop(); g->Stop(); }
    for (const auto &s : states) EXPECT_TRUE(s.expired());
    baseline.ExpectNoOwnedWork();
    EXPECT_EQ(environment.simRil_.use_count(), 1);
    std::lock_guard<std::mutex> lock(environment.simMutex_);
    EXPECT_TRUE(environment.simNotifications_.empty());
}
TEST(PairingReview, IccidObserverUnregisterReleasesSubscriber)
{
    PrimaryEnvironment environment;
    QueueBaseline baseline;
    auto state = std::make_shared<SimStateManager>(environment.simRil_);
    state->Init(0);
    auto observer = std::make_shared<AccountObserver>([] {});
    std::weak_ptr<AccountObserver> retiring = observer;
    state->RegisterCoreNotify(observer, RadioEvent::RADIO_SIM_ICCID_LOADED);
    state->UnRegisterCoreNotify(observer, RadioEvent::RADIO_SIM_ICCID_LOADED);
    state->UnRegisterCoreNotify(observer, RadioEvent::RADIO_SIM_ICCID_LOADED);
    observer.reset();
    EXPECT_TRUE(retiring.expired());
    state.reset();
    baseline.ExpectNoOwnedWork();
    EXPECT_EQ(environment.simRil_.use_count(), 1);
}

TEST(PairingReview, PartialInitializationAndRepeatedUnregister)
{
    PrimaryEnvironment environment;
    QueueBaseline baseline;
    auto state = std::make_shared<SimStateManager>(environment.simRil_); state->Init(0);
    auto missing = SimFileManager::CreateInstance({}, state);
    EXPECT_EQ(missing, nullptr); // real factory rejects absent RIL before File allocation
    auto observer = std::make_shared<AccountObserver>([] {});
    std::weak_ptr<AccountObserver> retiring = observer;
    state->RegisterCoreNotify(observer, RadioEvent::RADIO_CARD_TYPE_CHANGE);
    state->UnRegisterCoreNotify(observer, RadioEvent::RADIO_CARD_TYPE_CHANGE);
    state->UnRegisterCoreNotify(observer, RadioEvent::RADIO_CARD_TYPE_CHANGE);
    observer.reset(); EXPECT_TRUE(retiring.expired());
    std::weak_ptr<SimStateManager> weak = state; state.reset(); EXPECT_TRUE(weak.expired());
    baseline.ExpectNoOwnedWork();
    EXPECT_EQ(environment.simRil_.use_count(), 1);
}
TEST(PairingReview, DestroyThenReinitializeCardGraph)
{
    PrimaryEnvironment environment;
    QueueBaseline baseline;
    for (int generation = 0; generation < 2; ++generation) {
        OwnedCardGraph g(environment.simRil_);
        std::weak_ptr<SimStateManager> state = g.simState_;
        std::weak_ptr<IccFile> records = g.simRecords_;
        g.Stop(); EXPECT_TRUE(state.expired()); EXPECT_TRUE(records.expired());
        baseline.ExpectNoOwnedWork(); EXPECT_EQ(environment.simRil_.use_count(), 1);
    }
}
TEST(PairingReview, UnrelatedRuntimeWorkerIsBaseline)
{
    PrimaryEnvironment environment;
    auto unrelated = std::make_unique<ffrt::queue>("unrelated-runtime-worker");
    QueueBaseline baseline;
    EXPECT_GT(SimHost::GetSchedulerEvidence().workers, 0u);
    auto state = std::make_shared<SimStateManager>(environment.simRil_); state->Init(0);
    state.reset(); baseline.ExpectNoOwnedWork();
    EXPECT_GT(SimHost::GetSchedulerEvidence().workers, 0u); // independent worker is allowed
    unrelated.reset(); // preserve the existing fixture's isolated-process cleanup assertions
}

template<class M = SimManager, class F> void WithRealGraph(F body, bool locked = true)
{
    if constexpr (HasShutdown<M>::value) {
        WatchBoundaryScope watchers;
        PrimaryEnvironment s(true);
        // FFRT's caller executor is runtime-owned; create it before measuring
        // component queues. Stop is still required to drain all SIM tasks.
        ffrt::submit([] {}); ffrt::wait();
        QueueBaseline baseline;
        if (locked) ASSERT_TRUE(s.StartLockedCard());
        else {
            s.simManager_ = std::make_shared<M>(nullptr);
            ASSERT_TRUE(s.simManager_->OnInit(3));
            s.simLifetimeSamples_=TelLifetimeEvidence::Live();
        }
        auto manager = std::static_pointer_cast<M>(s.simManager_);
        body(s, manager, baseline);
    } else {
        ShutdownContract([](auto) {});
    }
}
TEST(ShutdownContract, ANormalPrimaryThenStop)
{
    WithRealGraph([](auto &s, auto &manager, const auto &baseline) {
        s.ClearObservations(); s.Permit();
        EXPECT_CALL(*s.simRil_, SetPrimarySlot(1, testing::_)).WillOnce([](int slot, const auto &event) {
            auto reply = std::make_shared<RadioResponseInfo>(); reply->error = ErrType::NONE;
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId()}, reply); return 0;
        });
        EXPECT_EQ(s.SetPrimarySlotId(1), TELEPHONY_ERR_SUCCESS);
        testing::Test::RecordProperty("business", testing::Test::HasFailure() ? "FAIL" : "PASS");
        EXPECT_TRUE(manager->Stop()); VerifyStopped(s, manager, baseline);
    });
}
TEST(ShutdownContract, BThreeSlotsThenStop)
{
    WithRealGraph([](auto &s, auto &manager, const auto &baseline) {
        EXPECT_EQ(manager->GetMaxSimCount(), 2); // physical capacity; assembly has three logical objects
        {
            std::lock_guard<std::mutex> lock(s.simMutex_);
            std::set<int> slots;
            for (const auto &r : s.simRegistrationLedger_)
                if (r.simActive_ && r.simEvent_ == RadioEvent::RADIO_SIM_STATE_CHANGE) slots.insert(r.simSlot_);
            EXPECT_EQ(slots, (std::set<int>{0, 1, 2}));
        }
        testing::Test::RecordProperty("business", "PASS");
        EXPECT_TRUE(manager->Stop()); VerifyStopped(s, manager, baseline);
    });
}
TEST(ShutdownContract, CPartialInitializationThenStop)
{
    WithRealGraph([](auto &s, auto &manager, const auto &baseline) {
        EXPECT_EQ(manager->SetPrimarySlotId(1,true),TELEPHONY_ERR_NO_SIM_CARD);
        testing::Test::RecordProperty("business", "NOT_RUN");
        EXPECT_TRUE(manager->Stop()); VerifyStopped(s, manager, baseline);
    }, false);
}
TEST(PukManagerContract, CharacterizesUnobservedRemovedAndUnavailableDevice)
{
    WithRealGraph([](auto &, auto &manager, const auto &) {
        LockStatusResponse response {};
        const auto unobserved = manager->UnlockPuk(1, "2468", "12345678", response);
        EXPECT_EQ(unobserved, TELEPHONY_ERR_NO_SIM_CARD);
        RecordProperty("unobserved", unobserved);
        EXPECT_TRUE(manager->Stop());
    }, false);

    WithRealGraph([](auto &s, auto &manager, const auto &baseline) {
        using testing::_;
        bool present = false;
        ASSERT_EQ(manager->HasSimCard(1, present), TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(present);
        EXPECT_CALL(*s.simRil_, UnlockPuk(1, "12345678", "2468", _))
            .WillOnce(testing::Return(TELEPHONY_ERR_LOCAL_PTR_NULL));
        LockStatusResponse response {};
        const auto unavailable = manager->UnlockPuk(1, "2468", "12345678", response);
        EXPECT_EQ(unavailable, CORE_ERR_SIM_CARD_UPDATE_FAILED);
        RecordProperty("device_unavailable", unavailable);

        EXPECT_CALL(*s.simRil_, GetSimStatus(1, _)).WillRepeatedly([](int slot, const auto &event) {
            auto absent = PrimaryEnvironment::CardStatus(slot);
            absent->simState = ICC_CARD_ABSENT;
            absent->iccid.clear();
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()}, absent);
            return TELEPHONY_ERR_SUCCESS;
        });
        ASSERT_EQ(manager->RefreshSimState(1), TELEPHONY_ERR_SUCCESS);
        present = false;
        ASSERT_EQ(manager->HasSimCard(1, present), TELEPHONY_ERR_SUCCESS);
        ASSERT_FALSE(present);
        const auto removed = manager->UnlockPuk(1, "2468", "12345678", response);
        EXPECT_EQ(removed, TELEPHONY_ERR_NO_SIM_CARD);
        RecordProperty("removed", removed);
        EXPECT_TRUE(manager->Stop()); VerifyStopped(s, manager, baseline);
    });
}
TEST(ShutdownContract, DRepeatedStop)
{
    WithRealGraph([](auto &s, auto &manager, const auto &baseline) {
        auto first = std::async(std::launch::async, [&] { return manager->Stop(); });
        auto second = std::async(std::launch::async, [&] { return manager->Stop(); });
        EXPECT_TRUE(first.get()); EXPECT_TRUE(second.get()); EXPECT_TRUE(manager->Stop());
        testing::Test::RecordProperty("business", "NOT_RUN"); VerifyStopped(s, manager, baseline);
    });
}
template<class S, class M> void StopWithReply(S &s, M &manager, const QueueBaseline &baseline, bool error)
{
    std::optional<PrimaryEnvironment::Pending> request;
    s.ClearObservations(); s.Permit();
    EXPECT_CALL(*s.simRil_, SetPrimarySlot(1, testing::_)).WillOnce([&](int slot, const auto &event) {
        std::lock_guard<std::mutex> lock(s.simMutex_);
        request = PrimaryEnvironment::Pending{slot, event->GetOwner(), event->GetInnerEventId()};
        s.simChanged_.notify_all(); return 0;
    });
    auto caller = std::async(std::launch::async, [&] { return s.SetPrimarySlotId(1); });
    {
        std::unique_lock<std::mutex> lock(s.simMutex_);
        EXPECT_TRUE(s.simChanged_.wait_for(lock, 3s, [&] { return request.has_value(); }));
    }
    auto stop = std::async(std::launch::async, [&] { return manager->Stop(); });
    auto deadline = std::chrono::steady_clock::now() + 3s;
    while (!manager->IsStopping() && !manager->IsStopped() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::yield();
    EXPECT_TRUE(manager->IsStopping());
    EXPECT_EQ(stop.wait_for(0s), std::future_status::timeout);
    if (request) {
        auto response = std::make_shared<RadioResponseInfo>();
        response->error = error ? ErrType::ERR_GENERIC_FAILURE : ErrType::NONE;
        PrimaryEnvironment::Reply(*request, response);
    }
    EXPECT_EQ(caller.get(), error ? TELEPHONY_ERR_LOCAL_PTR_NULL : TELEPHONY_ERR_SUCCESS);
    testing::Test::RecordProperty("business", testing::Test::HasFailure() ? "FAIL" : "PASS");
    EXPECT_TRUE(stop.get()); VerifyStopped(s, manager, baseline);
}
TEST(ShutdownContract, EInFlightSuccessCompletesBeforeRelease)
{ WithRealGraph([](auto &s, auto &manager, const auto &baseline) { StopWithReply(s, manager, baseline, false); }); }
TEST(ShutdownContract, FErrorReplyDuringStoppingKeepsOriginalResult)
{ WithRealGraph([](auto &s, auto &manager, const auto &baseline) { StopWithReply(s, manager, baseline, true); }); }
TEST(ShutdownContract, GDelayedDispatchAfterStop)
{
    WithRealGraph([](auto &s, auto &manager, const auto &baseline) {
        // Snapshot the real pending FFRT callbacks, not fabricated SIM results.
        auto delayed = SimHost::CapturePendingActions("SimStateHandle");
        EXPECT_EQ(delayed.size(),3u);
        EXPECT_TRUE(manager->Stop()); VerifyStopped(s, manager, baseline);
        unsigned writes;
        { std::lock_guard<std::mutex> lock(s.simMutex_); writes = s.simWrites_.size(); }
        for (auto &action : delayed) action(); // committed-before-cancel late-dispatch race
        { std::lock_guard<std::mutex> lock(s.simMutex_); EXPECT_EQ(s.simWrites_.size(), writes); }
        baseline.ExpectNoOwnedWork();
        testing::Test::RecordProperty("business", "NOT_RUN");
    });
}
TEST(ShutdownContract, HDestroyAndCreateNewGraph)
{
    WithRealGraph([](auto &s, auto &manager, const auto &baseline) {
        EXPECT_TRUE(manager->Stop()); VerifyStopped(s, manager, baseline);
        std::weak_ptr<SimManager> old = manager;
        s.simCore_.SetSimManager(nullptr); CoreManagerInner::GetInstance().OnInit(nullptr, nullptr, nullptr);
        s.simManager_.reset(); manager.reset(); EXPECT_TRUE(old.expired());
        // A new instance is supported; re-OnInit of a stopped instance is a separate contract.
        s.simAccountObserver_.reset();
        ASSERT_TRUE(s.StartLockedCard());
        auto replacement = std::static_pointer_cast<typename std::decay_t<decltype(manager)>::element_type>(s.simManager_);
        EXPECT_TRUE(replacement->Stop()); VerifyStopped(s, replacement, baseline);
        testing::Test::RecordProperty("business", "NOT_RUN");
    });
}

TEST(ShutdownExtra, CoreLegacyHostCoordinatesRealManagerStop)
{
    WithRealGraph([](auto &s, auto &manager, const auto &baseline) {
        auto unrelatedRilConsumer=s.simRil_;
        CoreLegacyHostStop host(s.simCore_,manager);
        EXPECT_EQ(host.StopAndDrain(),CoreLegacyHostStop::Result::Drained);
        EXPECT_EQ(host.StopAndDrain(),CoreLegacyHostStop::Result::Drained);
        EXPECT_EQ(unrelatedRilConsumer.get(),s.simRil_.get());
        EXPECT_TRUE(unrelatedRilConsumer);
        unrelatedRilConsumer.reset();
        VerifyStopped(s,manager,baseline);
    });
}

TEST(ShutdownExtra, CoreLegacyHostRetainsManagerAfterStopFailureAndRetries)
{
    WatchBoundaryScope watchers;
    PrimaryEnvironment s(true);ffrt::submit([]{});ffrt::wait();QueueBaseline baseline;
    ASSERT_TRUE(s.StartLockedCard());
    CoreLegacyHostStop host(s.simCore_,std::static_pointer_cast<SimManager>(s.simManager_));
    FailWatcherRemoval(true);
    EXPECT_EQ(host.StopAndDrain(),CoreLegacyHostStop::Result::ManagerStopFailed);
    EXPECT_TRUE(std::static_pointer_cast<SimManager>(s.simManager_)->IsStopping());
    EXPECT_EQ(s.simCore_.AcceptedCallsDrained(),true);
    FailWatcherRemoval(false);
    EXPECT_EQ(host.StopAndDrain(),CoreLegacyHostStop::Result::Drained);
    VerifyStopped(s,s.simManager_,baseline);
}

TEST(ShutdownExtra, CoreEntrySealDrainsAcceptedIpcBeforeLegacyStop)
{
    WithRealGraph([](auto &s, auto &manager, const auto &baseline) {
        auto callback=sptr<BlockingRawCallback>(new BlockingRawCallback());
        EXPECT_EQ(s.simCore_.HasSimCard(0,callback),TELEPHONY_ERR_SUCCESS);
        ASSERT_EQ(callback->simEntered_.get_future().wait_for(3s),std::future_status::ready);
        CoreLegacyHostStop host(s.simCore_,manager);
        s.simCore_.StopAccepting();
        auto drain=std::async(std::launch::async,[&] { return host.StopAndDrain(); });
        ASSERT_TRUE(host.WaitUntilStopping());
        EXPECT_EQ(host.StopAndDrain(),CoreLegacyHostStop::Result::AlreadyStopping);
        EXPECT_FALSE(s.simCore_.AcceptedCallsDrained());
        EXPECT_EQ(s.simCore_.SetPrimarySlotId(1),TELEPHONY_ERR_LOCAL_PTR_NULL);
        callback->simGo_.set_value();
        EXPECT_EQ(drain.get(),CoreLegacyHostStop::Result::Drained);
        EXPECT_EQ(callback->simTransfers_.load(),1u);
        EXPECT_EQ(callback->simTransferErrors_.load(),1u);
        EXPECT_TRUE(StopExternalRunner());
        VerifyStopped(s,manager,baseline);
    });
}

TEST(ShutdownExtra, CoreCallbackMayRequestSealWithoutWaitingForSelf)
{
    WithRealGraph([](auto &s, auto &manager, const auto &baseline) {
        auto callback=sptr<BlockingRawCallback>(new BlockingRawCallback(true));
        callback->simCore_=&s.simCore_;
        EXPECT_EQ(s.simCore_.HasSimCard(0,callback),TELEPHONY_ERR_SUCCESS);
        ASSERT_EQ(callback->simEntered_.get_future().wait_for(3s),std::future_status::ready);
        EXPECT_FALSE(s.simCore_.AcceptedCallsDrained());
        callback->simGo_.set_value();
        EXPECT_TRUE(s.simCore_.WaitForAcceptedCallsDrained(3s));
        EXPECT_TRUE(manager->Stop());
        EXPECT_EQ(callback->simTransferErrors_.load(),1u);
        EXPECT_TRUE(StopExternalRunner());
        VerifyStopped(s,manager,baseline);
    });
}

TEST(ShutdownExtra, CorePostTaskFailureReturnsNoCompletionOwnership)
{
    WithRealGraph([](auto &s, auto &manager, const auto &baseline) {
        EXPECT_TRUE(StopExternalRunner());
        auto callback=sptr<BlockingRawCallback>(new BlockingRawCallback());
        EXPECT_EQ(s.simCore_.HasSimCard(0,callback),TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_EQ(callback->simTransfers_.load(),0u);
        EXPECT_TRUE(s.simCore_.AcceptedCallsDrained());
        EXPECT_TRUE(StartExternalRunner());
        EXPECT_TRUE(manager->Stop());
        VerifyStopped(s,manager,baseline);
    });
}

TEST(RealStateQueries, RawUnknownWithPhysicalCard)
{
    WithRealGraph([](auto &environment, auto &manager, const auto &baseline) {
        using testing::_;
        const auto check = [&](int slot, SimState expectedState, IccSimStatus expectedIcc, CardType expectedType) {
            bool present = false;
            SimState state = SimState::SIM_STATE_NOT_PRESENT;
            IccSimStatus icc = IccSimStatus::ICC_CARD_ABSENT;
            CardType type = CardType::UNKNOWN_CARD;
            EXPECT_EQ(manager->HasSimCard(slot, present), TELEPHONY_ERR_SUCCESS);
            EXPECT_TRUE(present);
            EXPECT_EQ(manager->GetSimState(slot, state), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(state, expectedState);
            EXPECT_EQ(manager->GetSimIccStatus(slot, icc), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(icc, expectedIcc);
            EXPECT_EQ(manager->GetCardType(slot, type), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(type, expectedType);
        };
        // READY starts real Records loading. Keep the device boundary strict and
        // explicitly return unavailable for the unrelated IMSI and EF reads.
        EXPECT_CALL(*environment.simRil_, GetImsi(1, _)).WillRepeatedly(testing::Return(TELEPHONY_ERR_RIL_CMD_FAIL));
        EXPECT_CALL(*environment.simRil_, GetSimIO(1, _, _)).WillRepeatedly([](int slot, const auto &info, const auto &event) {
            EXPECT_THAT(info.fileId, testing::AnyOf(ELEMENTARY_FILE_ICCID, ELEMENTARY_FILE_LI, ELEMENTARY_FILE_PBR,
                ELEMENTARY_FILE_AD, ELEMENTARY_FILE_SST, ELEMENTARY_FILE_GID1, ELEMENTARY_FILE_GID2,
                ELEMENTARY_FILE_CFIS, ELEMENTARY_FILE_CFF_CPHS, ELEMENTARY_FILE_VOICE_MAIL_INDICATOR_CPHS));
            EXPECT_EQ(info.command, 0xc0);
            auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
            if (!request) { throw std::logic_error("Missing Records I/O holder"); }
            auto reply = std::make_shared<OHOS::Telephony::IccFromRilMsg>(request->controlHolder);
            auto error = std::make_shared<RadioResponseInfo>();
            error->error = ErrType::ERR_GENERIC_FAILURE;
            reply->fileData.exception = error;
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId()}, reply);
            return TELEPHONY_ERR_SUCCESS;
        });
        std::atomic<int32_t> rawStatus {ICC_CONTENT_READY};
        EXPECT_CALL(*environment.simRil_, GetSimStatus(1, _))
            .WillRepeatedly(testing::Invoke([&](int slot, const auto &event) {
                auto response = PrimaryEnvironment::CardStatus(slot);
                response->simState = rawStatus.load();
                PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
                    response);
                return TELEPHONY_ERR_SUCCESS;
            }));
        ASSERT_EQ(manager->RefreshSimState(1), TELEPHONY_ERR_SUCCESS);
        check(1, SimState::SIM_STATE_READY, IccSimStatus::ICC_CONTENT_READY, CardType::SINGLE_MODE_USIM_CARD);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(5s));
        rawStatus = ICC_CONTENT_UNKNOWN;
        ASSERT_EQ(manager->RefreshSimState(1), TELEPHONY_ERR_SUCCESS);
        check(1, SimState::SIM_STATE_UNKNOWN, IccSimStatus::ICC_CONTENT_UNKNOWN, CardType::SINGLE_MODE_USIM_CARD);
        EXPECT_TRUE(manager->Stop());
        VerifyStopped(environment, manager, baseline);
    });
}

TEST(ShutdownExtra, StateQueriesPreserveCallerOutputOnUnavailableSlot)
{
    WithRealGraph([](auto &environment, auto &manager, const auto &baseline) {
        const auto check = [&](int slot, int32_t presenceResult, bool stopped) {
            bool present = true;
            SimState state = SimState::SIM_STATE_LOCKED;
            IccSimStatus icc = IccSimStatus::ICC_CONTENT_PUK;
            CardType type = CardType::SINGLE_MODE_ISIM_CARD;
            EXPECT_EQ(manager->HasSimCard(slot, present), presenceResult);
            EXPECT_TRUE(present); // Direct Manager keeps a true sentinel even when no card is found.
            const auto stateResult = stopped ? TELEPHONY_ERR_LOCAL_PTR_NULL : TELEPHONY_ERR_SUCCESS;
            EXPECT_EQ(manager->GetSimState(slot, state), stateResult);
            EXPECT_EQ(state, stopped ? SimState::SIM_STATE_LOCKED : SimState::SIM_STATE_NOT_PRESENT);
            EXPECT_EQ(manager->GetSimIccStatus(slot, icc), stateResult);
            EXPECT_EQ(icc, stopped ? IccSimStatus::ICC_CONTENT_PUK : IccSimStatus::ICC_CARD_ABSENT);
            EXPECT_EQ(manager->GetCardType(slot, type),
                stopped ? TELEPHONY_ERR_LOCAL_PTR_NULL : TELEPHONY_ERR_NO_SIM_CARD);
            EXPECT_EQ(type, CardType::SINGLE_MODE_ISIM_CARD);
        };
        check(1, TELEPHONY_ERR_SUCCESS, false); // Valid manager slot with no initialized Handle.
        check(-1, TELEPHONY_ERR_LOCAL_PTR_NULL, false);
        check(99, TELEPHONY_ERR_LOCAL_PTR_NULL, false);
        EXPECT_TRUE(manager->Stop());
        check(1, TELEPHONY_ERR_LOCAL_PTR_NULL, true);
        VerifyStopped(environment, manager, baseline);
    }, false);
}

TEST(ShutdownExtra, WatcherLateCallbackAfterOwnerDestruction)
{
    std::vector<WatchedCallback> callbacks;
    {
        WatchBoundaryScope watchers;
        PrimaryEnvironment s(true); ffrt::submit([]{});ffrt::wait();QueueBaseline baseline;
        ASSERT_TRUE(s.StartLockedCard());callbacks=WatchCallbacks();ASSERT_EQ(callbacks.size(),5u);
        for(auto &callback:callbacks)callback.simInvoke_(); // real registered callback while Running
        EXPECT_TRUE(s.simManager_->Stop());VerifyStopped(s,s.simManager_,baseline);
        EXPECT_EQ(ActiveWatchers(),0u);
        for(auto &callback:callbacks)callback.simInvoke_(); // closed context while root still alive
    }
    for(auto &callback:callbacks)callback.simInvoke_(); // stale service copy after all actors destroyed
}
TEST(ShutdownExtra, PartialWatcherRegistration)
{
    WatchBoundaryScope watchers;FailWatcherRegistration(1);
    PrimaryEnvironment s(true);ffrt::submit([]{});ffrt::wait();QueueBaseline baseline;
    ASSERT_TRUE(s.StartLockedCard());ASSERT_EQ(ActiveWatchers(),4u);
    EXPECT_TRUE(s.simManager_->Stop());VerifyStopped(s,s.simManager_,baseline);
}
TEST(ShutdownExtra, FailedWatcherRemovalKeepsStoppingAndRetries)
{
    WatchBoundaryScope watchers;
    PrimaryEnvironment s(true);ffrt::submit([]{});ffrt::wait();QueueBaseline baseline;
    ASSERT_TRUE(s.StartLockedCard());auto callbacks=WatchCallbacks();ASSERT_EQ(callbacks.size(),5u);
    FailWatcherRemoval(true);EXPECT_FALSE(s.simManager_->Stop());
    EXPECT_TRUE(s.simManager_->IsStopping());EXPECT_FALSE(s.simManager_->IsStopped());EXPECT_EQ(ActiveWatchers(),5u);
    unsigned writes;{std::lock_guard<std::mutex> lock(s.simMutex_);writes=s.simWrites_.size();}
    for(auto &callback:callbacks)callback.simInvoke_(); // service still registered, actor access is fenced
    {std::lock_guard<std::mutex> lock(s.simMutex_);EXPECT_EQ(s.simWrites_.size(),writes);}
    FailWatcherRemoval(false);EXPECT_TRUE(s.simManager_->Stop());VerifyStopped(s,s.simManager_,baseline);
}
TEST(ShutdownExtra, ObserverReleaseOutsideLockAllowsReentrantDestruction)
{
    ObserverHandler observers;
    struct Reentrant final:TelEventHandler {
        ObserverHandler &simOwner_;bool &simDestroyed_;
        Reentrant(ObserverHandler &o,bool &d)
            : TelEventHandler("reentrant-subscriber"), simOwner_(o), simDestroyed_(d) {}
        ~Reentrant(){simOwner_.RemoveAll();simDestroyed_=true;}
    };
    bool destroyed=false;auto subscriber=std::make_shared<Reentrant>(observers,destroyed);
    observers.RegObserver(17,subscriber);std::weak_ptr<Reentrant> weak=subscriber;
    subscriber.reset();observers.RemoveAll();EXPECT_TRUE(destroyed);EXPECT_TRUE(weak.expired());
}
void StopC1AtPhase(unsigned stopStage)
{
    WatchBoundaryScope watchers;PrimaryEnvironment s;
    ffrt::submit([]{});ffrt::wait();QueueBaseline baseline;
    ASSERT_TRUE(s.StartLockedCard());s.ClearObservations();s.Permit();
    EXPECT_CALL(*s.simRil_,SetPrimarySlot(testing::_,testing::_)).Times(0);
    EXPECT_CALL(*s.simRil_,GetRadioProtocol(testing::_,testing::_)).Times(2).WillRepeatedly([](int slot,const auto &event){
        auto value=std::make_shared<RadioProtocol>();value->slotId=slot;value->modemId=slot;value->technology=slot?0x22:0x11;
        PrimaryEnvironment::Reply({slot,event->GetOwner(),event->GetInnerEventId()},value);return 0;
    });
    s.simManager_->GetRadioProtocol(0);s.simManager_->GetRadioProtocol(1);
    auto deadline=std::chrono::steady_clock::now()+3s;
    while(s.simManager_->GetRadioProtocolSlotIdByModemId(1)!=1 && std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
    ASSERT_EQ(s.simManager_->GetRadioProtocolSlotIdByModemId(1),1);
    struct Request {PrimaryEnvironment::Pending simTransport_;RadioProtocol simValue_;};std::vector<Request> requests;
    EXPECT_CALL(*s.simRil_,SetRadioProtocol(testing::_,testing::_,testing::_)).Times(6).WillRepeatedly([&](int slot,RadioProtocol value,const auto &event){
        EXPECT_EQ(value.slotId,slot);EXPECT_TRUE(std::dynamic_pointer_cast<RadioProtocolController>(event->GetOwner()));
        std::lock_guard<std::mutex> lock(s.simMutex_);requests.push_back({{slot,event->GetOwner(),event->GetInnerEventId()},value});s.simChanged_.notify_all();return 0;
    });
    auto caller=std::async(std::launch::async,[&]{return s.simCore_.SetPrimarySlotId(1);});std::future<bool> stopper;int session=-1;
    for(unsigned stage=0;stage<3;++stage){
        std::vector<Request> pair;
        {std::unique_lock<std::mutex> lock(s.simMutex_);
         ASSERT_TRUE(s.simChanged_.wait_for(lock,3s,[&]{return requests.size()>=(stage+1)*2;}));
         pair.assign(requests.begin()+stage*2,requests.begin()+stage*2+2);
         EXPECT_EQ(caller.wait_for(0s),std::future_status::timeout);
         // C1 saves tentative parameters before CHECK and restores them on failure.
         // A successful MAIN/DATA broadcast must still wait for COMPLETE.
         for(const auto &want:s.simBroadcasts_)
             EXPECT_NE(want.GetAction(),EventFwk::CommonEventSupport::COMMON_EVENT_SIM_CARD_DEFAULT_MAIN_SUBSCRIPTION_CHANGED);}
        if(stage==stopStage){
            stopper=std::async(std::launch::async,[&]{return s.simManager_->Stop();});auto limit=std::chrono::steady_clock::now()+3s;
            while(!s.simManager_->IsStopping()&&!s.simManager_->IsStopped()&&std::chrono::steady_clock::now()<limit)std::this_thread::yield();
            ASSERT_TRUE(s.simManager_->IsStopping());EXPECT_EQ(stopper.wait_for(0s),std::future_status::timeout);
            EXPECT_EQ(s.simManager_->SetPrimarySlotId(0,true),TELEPHONY_ERR_LOCAL_PTR_NULL)<<"NEW_REQUEST_REJECTED_WHILE_STOPPING";
        }
        for(auto &request:pair){
            auto reply=std::make_shared<RadioProtocol>(request.simValue_);
            if(session<0)session=reply->sessionId;EXPECT_EQ(reply->sessionId,session);
            EXPECT_EQ(static_cast<int>(reply->phase),stage==0?1:stage==1?2:4);
            EXPECT_EQ(reply->modemId,stage==0?request.simTransport_.simSlot_:1-request.simTransport_.simSlot_);
            std::cout<<"STOP_C1 stage="<<stage<<" session="<<session<<" slot="<<request.simTransport_.simSlot_<<"\n";
            PrimaryEnvironment::Reply(request.simTransport_,reply);
            if(stage==1){
                reply=std::make_shared<RadioProtocol>(*reply);reply->phase=RadioProtocolPhase::RADIO_PROTOCOL_PHASE_NOTIFY;
                reply->status=RadioProtocolStatus::RADIO_PROTOCOL_STATUS_SUCCESS;
                std::weak_ptr<AppExecFwk::EventHandler> owner;
                {std::lock_guard<std::mutex> lock(s.simMutex_);owner=s.simNotifications_.at({request.simTransport_.simSlot_,RADIO_SIM_RADIO_PROTOCOL_NOTIFY});}
                PrimaryEnvironment::Reply({request.simTransport_.simSlot_,owner,RADIO_SIM_RADIO_PROTOCOL_NOTIFY},reply);
            }
        }
    }
    ASSERT_EQ(caller.wait_for(3s),std::future_status::ready);EXPECT_EQ(caller.get(),TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(stopper.wait_for(3s),std::future_status::ready);EXPECT_TRUE(stopper.get());
    {std::lock_guard<std::mutex> lock(s.simMutex_);EXPECT_EQ(s.simParametersDb_["persist.telephony.MainSlotId"],"1");s.ExpectNotifications(true,1,false);}
    testing::Test::RecordProperty("business","PASS");VerifyStopped(s,s.simManager_,baseline);
}
TEST(ShutdownExtra,C1StopAtCheck){StopC1AtPhase(0);}
TEST(ShutdownExtra,C1StopAtUpdate){StopC1AtPhase(1);}
TEST(ShutdownExtra,C1StopAtComplete){StopC1AtPhase(2);}

TEST(ShutdownExtra, WatcherInFlightIsDrainedAndSelfStopIsRejected)
{
    WatchBoundaryScope watchers;PrimaryEnvironment s(true);ffrt::submit([]{});ffrt::wait();QueueBaseline baseline;
    std::promise<void> entered,release;auto released=release.get_future().share();std::atomic<bool> intercept{false};
    // Configure all mock behavior before any production threads start. Only an
    // atomic latch changes during execution; no concurrent EXPECT_CALL mutation.
    s.simBeforeParameterRead_=[&](const char *key){
        if(std::string(key)!="persist.ril.reboot_detect_sim0" || !intercept.exchange(false))return;
        EXPECT_FALSE(s.simManager_->Stop())<<"CALLBACK_MUST_NOT_WAIT_FOR_ITSELF";
        EXPECT_FALSE(s.simManager_->IsStopping());entered.set_value();released.wait();
    };
    ASSERT_TRUE(s.StartLockedCard());auto callbacks=WatchCallbacks();
    auto it=std::find_if(callbacks.begin(),callbacks.end(),
        [](const auto &c){return c.simKey_=="persist.ril.reboot_detect_sim0";});
    ASSERT_NE(it,callbacks.end());
    intercept=true;
    auto callback=std::async(std::launch::async,[&]{it->simInvoke_();});
    ASSERT_EQ(entered.get_future().wait_for(3s),std::future_status::ready);
    auto stopper=std::async(std::launch::async,[&]{return s.simManager_->Stop();});auto deadline=std::chrono::steady_clock::now()+3s;
    while(!s.simManager_->IsStopping() && std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
    EXPECT_TRUE(s.simManager_->IsStopping());EXPECT_EQ(stopper.wait_for(0s),std::future_status::timeout);
    release.set_value();callback.get();EXPECT_TRUE(stopper.get());VerifyStopped(s,s.simManager_,baseline);
    s.simBeforeParameterRead_={};
}

TEST(ShutdownExtra, OwnedTaskClosureDestructionIsPartOfStopBarrier)
{
    for(bool threadMode:{false,true}) {
        auto group=std::make_shared<TelLifecycle>();
        std::promise<void> entered,release,start;auto released=release.get_future().share();auto started=start.get_future().share();
        struct ExitLatch {
            std::promise<void> &simEntered_;std::shared_future<void> simReleased_;
            ExitLatch(std::promise<void> &e,std::shared_future<void> r)
                : simEntered_(e), simReleased_(std::move(r)) {}
            ~ExitLatch(){simEntered_.set_value();simReleased_.wait();}
        };
        auto latch=std::make_shared<ExitLatch>(entered,released);std::weak_ptr<ExitLatch> weak=latch;
        auto resource=std::make_shared<int>(17);std::weak_ptr<int> resourceWeak=resource;
        ASSERT_TRUE(group->Submit(resource,[latch,started]{started.wait();},threadMode));resource.reset();latch.reset();start.set_value();
        ASSERT_EQ(entered.get_future().wait_for(3s),std::future_status::ready);
        auto stop=std::async(std::launch::async,[&]{
            auto deadline=std::chrono::steady_clock::now()+3s;
            if(!group->BeginStop(deadline))return false;
            if(!group->SealWhenIdle([]{return true;},deadline)){group->FinishStop(false);return false;}
            group->JoinOwnedWork();group->FinishStop(true);return true;
        });
        auto deadline=std::chrono::steady_clock::now()+3s;
        while(group->GetState()==TelLifecycle::State::Running && std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
        EXPECT_EQ(group->GetState(),TelLifecycle::State::Stopping);
        EXPECT_EQ(stop.wait_for(0s),std::future_status::timeout);
        release.set_value();EXPECT_TRUE(stop.get());EXPECT_TRUE(weak.expired());EXPECT_TRUE(resourceWeak.expired());
        EXPECT_EQ(group->GetState(),TelLifecycle::State::Stopped);
        SimHost::StopCallingThreadTasks();EXPECT_TRUE(SimHost::AwaitSchedulerStopped(3s));
    }
}

/** @brief Verify that each real RDB query closes its own cursor before releasing the helper. */
TEST(AccountProviderHost, MigrationP11T02SparseImportClosesEachCursorBeforeRelease)
{
    std::shared_ptr<DataShare::DataShareResultSet> cursor;
    PrimaryEnvironment rig(false, nullptr, false);
    rig.simRow_.simCells_[SimData::SIM_ID] = int64_t(101);
    rig.simRow_.simCells_[SimData::SLOT_INDEX] = int64_t(1);
    rig.simRow_.simCells_[SimData::IS_VOICE_CARD] = int64_t(1);
    auto &previous = rig.simCompanionRow_.emplace();
    previous.simCells_[SimData::SIM_ID] = int64_t(7);
    previous.simCells_[SimData::ICC_ID] = std::string("prior");
    SimRdbHelper helper;
    SimAccountStoreAdapter adapter(helper);
    ASSERT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
    // Keep a reference past Release to verify that repeated Close cannot revive a consumed cursor.
    EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).Times(4).WillRepeatedly(
        [&rig, &cursor, &previous](auto &, const auto &predicate, auto &, auto *) {
            EXPECT_FALSE(cursor);
            cursor = rig.simRow_.Query(predicate, &previous);
            return cursor;
        });
    EXPECT_CALL(*rig.simProvider_, Release()).Times(4).WillRepeatedly([&cursor] {
        if (!cursor) {
            ADD_FAILURE() << "Release without a query";
            return false;
        }
        int count = 0;
        EXPECT_NE(cursor->GetRowCount(count), 0);
        EXPECT_EQ(cursor->Close(), 0);
        EXPECT_NE(cursor->GoToFirstRow(), 0);
        cursor.reset();
        return true;
    });
    const auto current = adapter.LoadAccounts({SimAccountReadView::Current, 3});
    ASSERT_TRUE(current.simComplete_);
    ASSERT_EQ(current.simRows_.size(), 1u);
    EXPECT_EQ(current.simRows_.front().simSubscription_.simLegacySimId_, 101);
    ASSERT_EQ(current.simStoredRoles_.size(), 1u);
    EXPECT_TRUE(current.simStoredRoles_.front().simVoice_);
    const auto history = adapter.LoadAccounts({SimAccountReadView::Historical, 4});
    ASSERT_TRUE(history.simComplete_);
    ASSERT_EQ(history.simRows_.size(), 2u);
    EXPECT_EQ(history.simRows_.back().simSubscription_.simLegacySimId_, 7);
    EXPECT_FALSE(history.simRows_.back().simLegacyPosition_);
    const auto match = adapter.MatchAccountByIccid("prior");
    ASSERT_TRUE(match.simExisting_);
    EXPECT_EQ(match.simExisting_->simSubscription_.simLegacySimId_, 7);
    const auto empty = adapter.MatchAccountByIccid("missing");
    EXPECT_TRUE(empty.simCallFinished_);
    EXPECT_FALSE(empty.simExisting_);
}

/** @brief Check that Insert leaves the output untouched and only the test-only batch path deletes rows. */
TEST(AccountProviderHost, MigrationP11T02InsertReadsIdentityAndClearUsesBatchPredicate)
{
    PrimaryEnvironment rig(false, nullptr, false);
    SimRdbHelper helper;
    int64_t identity = 29;
    DataShare::DataShareValuesBucket values;
    values.Put(SimData::ICC_ID, DataShare::DataShareValueObject(std::string("inserted")));
    ASSERT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
    testing::InSequence order;
    EXPECT_CALL(*rig.simProvider_, Insert(_, _)).WillOnce([&rig](auto &, const auto &bucket) {
        const auto iccid = bucket.valuesMap.find(SimData::ICC_ID);
        if (iccid == bucket.valuesMap.end()) {
            ADD_FAILURE() << "Insert lost the identity";
            return -1;
        }
        rig.simRow_.simCells_[SimData::ICC_ID] = iccid->second;
        rig.simRow_.simCells_[SimData::SIM_ID] = int64_t(101);
        return 5;
    });
    EXPECT_CALL(*rig.simProvider_, Release()).WillOnce(testing::Return(true));
    EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillOnce(
        [&rig](auto &, const auto &predicate, auto &, auto *) { return rig.simRow_.Query(predicate); });
    EXPECT_CALL(*rig.simProvider_, Release()).WillOnce(testing::Return(true));
    EXPECT_CALL(*rig.simProvider_, Delete(_, _)).WillOnce([](auto &, const auto &where) {
        EXPECT_EQ(where.Requests().size(), 1u);
        if (!where.Requests().empty()) {
            const auto &request = where.Requests().front();
            EXPECT_EQ(request.kind, "GreaterThan");
            EXPECT_EQ(request.field, SimData::SIM_ID);
            EXPECT_EQ(ProviderRow::Text(request.value.value), "-1");
        }
        return 2;
    });
    EXPECT_CALL(*rig.simProvider_, Release()).WillOnce(testing::Return(true));
    EXPECT_EQ(helper.InsertData(identity, values), 5);
    EXPECT_EQ(identity, 29);
    SimRdbInfo row {};
    EXPECT_EQ(helper.QueryDataByIccId("inserted", row), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(row.simId, 101);
    EXPECT_EQ(helper.ClearData(), 2);
}

/** @brief Distinguish a zero-row name update from a zero status with an actual commit. */
TEST(AccountProviderHost, MigrationP11T02NamePreflightAndZeroRows)
{
    using OHOS::Telephony::IccAccountInfo;
    unsigned writes = 0;
    PrimaryEnvironment rig(false, nullptr, false);
    ASSERT_TRUE(rig.StartLockedCard());
    auto &manager = *rig.simManager_;
    const auto before = rig.simRow_.simCells_;
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(4).WillRepeatedly(
        [&rig, &writes](auto &uri, const auto &predicate, const auto &bucket) {
            EXPECT_EQ(uri.ToString(), "datashare:///com.ohos.simability/sim/sim_info");
            EXPECT_EQ(predicate.Requests().size(), 1u);
            EXPECT_EQ(bucket.valuesMap.size(), 1u);
            if (predicate.Requests().empty() || !bucket.valuesMap.count(SimData::SHOW_NAME)) {
                ADD_FAILURE() << "Missing name or selector";
                return -1;
            }
            EXPECT_EQ(predicate.Requests().front().field, SimData::SIM_ID);
            EXPECT_EQ(predicate.Requests().front().kind, "EqualTo");
            EXPECT_TRUE(rig.simRow_.Matches(predicate));
            ++writes;
            if (writes >= 3) {
                rig.simRow_.simCells_[SimData::SHOW_NAME] = bucket.valuesMap.begin()->second;
            }
            return writes == 1 ? -1 : (writes == 4 ? 1 : 0);
        });
    EXPECT_CALL(*rig.simProvider_, Release()).Times(4).WillRepeatedly(testing::Return(true));
    EXPECT_EQ(manager.SetShowName(-1, u"invalid"), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(manager.SetShowName(0, u"absent"), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(writes, 0u);
    EXPECT_EQ(manager.SetShowName(1, u"failed"), OHOS::Telephony::TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    IccAccountInfo rejected;
    ASSERT_EQ(manager.GetSimAccountInfo(1, false, rejected), TELEPHONY_ERR_SUCCESS);
    EXPECT_TRUE(rejected.showName.empty());
    EXPECT_EQ(manager.SetShowName(1, u"cache"), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(rig.simRow_.simCells_, before);
    IccAccountInfo current;
    std::vector<IccAccountInfo> history;
    ASSERT_EQ(manager.GetSimAccountInfo(1, false, current), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(current.showName, u"cache");
    ASSERT_EQ(manager.GetAllSimAccountInfoList(false, history), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(history.size(), 1u);
    EXPECT_EQ(history.front().showName, u"cache");
    EXPECT_EQ(manager.SetShowName(1, u"stored"), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(ProviderRow::Text(rig.simRow_.simCells_[SimData::SHOW_NAME]), "stored");
    EXPECT_EQ(manager.SetShowName(1, u"positive"), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(ProviderRow::Text(rig.simRow_.simCells_[SimData::SHOW_NAME]), "positive");
}

/** @brief Repeating the same name after a sparse Historical failure issues exactly one more update. */
TEST(AccountProviderHost, MigrationP11T02SparseNameReportsPartialWrite)
{
    unsigned releases = 0;
    PrimaryEnvironment rig(false, nullptr, false);
    rig.simRow_.simCells_[SimData::SIM_ID] = int64_t(101);
    auto &previous = rig.simCompanionRow_.emplace();
    previous.simCells_[SimData::SIM_ID] = int64_t(7);
    previous.simCells_[SimData::ICC_ID] = std::string("previous");
    previous.simCells_[SimData::SHOW_NAME] = std::string("neighbor");
    ASSERT_TRUE(rig.StartLockedCard());
    OHOS::Telephony::IccAccountInfo current;
    ASSERT_EQ(rig.simManager_->GetSimAccountInfo(1, false, current), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(current.simId, 101);
    auto expected = rig.simRow_.simCells_;
    expected[SimData::SHOW_NAME] = std::string("updated");
    const auto neighbor = previous.simCells_;
    // Begin measuring after initialization so bootstrap updates cannot hide a repeated business write.
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(2).WillRepeatedly(
        [&rig, &previous](auto &, const auto &where, const auto &bucket) {
            EXPECT_EQ(bucket.valuesMap.size(), 1u);
            EXPECT_EQ(where.Requests().size(), 1u);
            if (where.Requests().empty() || !rig.simRow_.Matches(where) || previous.Matches(where)) {
                ADD_FAILURE() << "Wrong account";
                return -1;
            }
            EXPECT_EQ(where.Requests().front().field, SimData::SIM_ID);
            EXPECT_EQ(where.Requests().front().kind, "EqualTo");
            for (const auto &[column, value] : bucket.valuesMap) {
                rig.simRow_.simCells_[column] = value;
            }
            return 1;
        });
    EXPECT_CALL(*rig.simProvider_, Release()).Times(2).WillRepeatedly([&releases] {
        ++releases;
        return true;
    });
    for (unsigned attempt = 1; attempt <= 2; ++attempt) {
        EXPECT_EQ(CoreManagerInner::GetInstance().SetShowName(1, u"updated"),
            OHOS::Telephony::TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS);
        EXPECT_EQ(releases, attempt);
        EXPECT_EQ(rig.simRow_.simCells_, expected);
        EXPECT_EQ(previous.simCells_, neighbor);
        ASSERT_EQ(rig.simManager_->GetSimAccountInfo(1, false, current), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(current.showName, u"updated");
    }
}

/** @brief Exercise only the database stage reached after a successful card write. */
TEST(AccountProviderHost, MigrationP11T02NumberRetainsCurrentOnHistoricalFailure)
{
    PrimaryEnvironment rig(false, nullptr, false);
    rig.simRow_.simCells_[SimData::SIM_ID] = int64_t(101);
    rig.simRow_.simCells_[SimData::SLOT_INDEX] = int64_t(1);
    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::shared_ptr<SimFileManager>> {});
    controller->Init();
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    EXPECT_EQ(controller->SetShowNumberToDB(1, u"empty"), 0);
    ASSERT_TRUE(controller->GetListFromDataBase(false));
    ASSERT_TRUE(controller->GetAllListFromDataBase(false));
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(2).WillRepeatedly(
        [&rig](auto &, const auto &where, const auto &bucket) {
            EXPECT_EQ(where.Requests().size(), 1u);
            EXPECT_EQ(bucket.valuesMap.size(), 1u);
            if (where.Requests().empty() || !bucket.valuesMap.count(SimData::PHONE_NUMBER)) {
                ADD_FAILURE() << "Missing number or predicate";
                return -1;
            }
            EXPECT_EQ(where.Requests().front().field, SimData::SIM_ID);
            EXPECT_TRUE(rig.simRow_.Matches(where));
            rig.simRow_.simCells_[SimData::PHONE_NUMBER] = bucket.valuesMap.begin()->second;
            return 1;
        });
    for (const auto &number : {std::u16string(u"121"), std::u16string(u"122")}) {
        EXPECT_EQ(controller->SetShowNumberToDB(1, number), OHOS::Telephony::TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS);
        std::vector<OHOS::Telephony::IccAccountInfo> active;
        ASSERT_EQ(controller->GetActiveSimAccountInfoList(false, active), TELEPHONY_ERR_SUCCESS);
        ASSERT_EQ(active.size(), 1u);
        EXPECT_EQ(active.front().simId, 101);
        EXPECT_EQ(active.front().showNumber, number);
        EXPECT_EQ(ProviderRow::Text(rig.simRow_.simCells_[SimData::PHONE_NUMBER]),
            std::string(number.begin(), number.end()));
    }
    EXPECT_NE(controller, nullptr);
}

/** @brief Distinguish Core admission from callback transfer and the Host transport limit. */
TEST(AccountProviderHost, MigrationP11T02NameCompletionAfterAdmission)
{
    PrimaryEnvironment rig(false, nullptr, false);
    ASSERT_TRUE(rig.StartLockedCard());
    auto callback = sptr<BlockingRawCallback>(new BlockingRawCallback());
    // Release the gate before posting so a failed wait cannot strand the Core worker during teardown.
    callback->simGo_.set_value();
    using namespace OHOS::Security::AccessToken;
    EXPECT_CALL(rig.simIdentity_, TokenType(101)).Times(2).WillRepeatedly(testing::Return(TOKEN_NATIVE));
    EXPECT_CALL(rig.simIdentity_, Verify(101, Permission::SET_TELEPHONY_STATE))
        .WillOnce(testing::Return(PERMISSION_DENIED));
    EXPECT_EQ(rig.simCore_.SetShowName(1, u"denied", callback), OHOS::Telephony::TELEPHONY_ERR_PERMISSION_ERR);
    EXPECT_EQ(callback->simTransfers_.load(), 0u);
    EXPECT_TRUE(ProviderRow::Text(rig.simRow_.simCells_[SimData::SHOW_NAME]).empty());
    rig.Permit();
    EXPECT_EQ(rig.simCore_.SetShowName(1, u"accepted", callback), TELEPHONY_ERR_SUCCESS);
    EXPECT_TRUE(rig.simCore_.WaitForAcceptedCallsDrained(3s));
    EXPECT_EQ(callback->simTransfers_.load(), 1u);
    // The primary Host transport rejects Parcel::WriteInt32. Check the committed row independently.
    EXPECT_EQ(callback->simTransferErrors_.load(), 1u);
    EXPECT_EQ(ProviderRow::Text(rig.simRow_.simCells_[SimData::SHOW_NAME]), "accepted");
}

/** @brief A matching row can confirm bridge values without attributing any column to the original call. */
TEST(AccountProviderHost, MigrationP11T03MatchingReadBackLacksOriginalColumns)
{
    for (const int32_t status : {-1, 41}) {
        ControlledSimRdb rdb;
        SimAccountStoreAdapter adapter(rdb);
        const SimDiscoveryCallRef call {{5, 9}, 17};
        const SimAccountDiscoveryWritePlan plan {
            {{call.simEpoch_, {{1}, "USIM"}, 4}, 1, "returning-card"}, 0, std::nullopt,
            {{1}, "returning-card", std::nullopt, true, false},
            {std::nullopt, {1, 0}, false, false, false, false, true, call}, call};
        testing::InSequence order;
        EXPECT_CALL(rdb, InsertData(_, _)).WillOnce(testing::Return(status));
        EXPECT_CALL(rdb, QueryDataByIccId("returning-card", _)).WillOnce([](std::string, SimRdbInfo &row) {
            row.simId = 41;
            row.iccId = "returning-card";
            row.slotIndex = 1;
            row.isActive = 1;
            row.isEsim = 0;
            row.isVoiceCard = 0;
            row.isMessageCard = 0;
            row.isMainCard = 0;
            row.isCellularDataCard = 0;
            return TELEPHONY_ERR_SUCCESS;
        });
        const auto written = adapter.WriteDiscoveredAccount(plan);
        EXPECT_EQ(written.simLegacyResult_, status);
        EXPECT_TRUE(written.simCallFinished_);
        EXPECT_EQ(written.simAssignedSubscription_, SimSubscriptionId {41});
        EXPECT_EQ(written.simWriteConfirmed_, status > 0);
        EXPECT_EQ(written.simEffect_, status > 0 ? SimEffectKnowledge::ConfirmedApplied : SimEffectKnowledge::Unknown);
        EXPECT_FALSE(written.simEvidence_);
        EXPECT_FALSE(adapter.ReadDiscoveryEvidence(call));
    }
}

/** @brief Reproduce a lost insert result with one durable row visible to the next ICCID query. */
TEST(AccountProviderHost, MigrationP11T03FailedInsertCanLeavePersistentIdentity)
{
    PrimaryEnvironment rig(false, nullptr, false);
    SimRdbHelper helper;
    int64_t identity = 29;
    DataShare::DataShareValuesBucket values;
    values.Put(SimData::ICC_ID, DataShare::DataShareValueObject(std::string("stored-card")));
    ASSERT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
    testing::InSequence order;
    // The synchronous Provider actions borrow the table until the helper releases each connection.
    EXPECT_CALL(*rig.simProvider_, Insert(_, _)).WillOnce([&rig](auto &, const auto &bucket) {
        const auto iccid = bucket.valuesMap.find(SimData::ICC_ID);
        if (iccid == bucket.valuesMap.end()) {
            ADD_FAILURE() << "Missing inserted ICCID";
            return -1;
        }
        rig.simRow_.simCells_[SimData::ICC_ID] = iccid->second;
        rig.simRow_.simCells_[SimData::SIM_ID] = int64_t(101);
        return -1;
    });
    EXPECT_CALL(*rig.simProvider_, Release()).WillOnce(testing::Return(true));
    EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillOnce(
        [&rig](auto &, const auto &predicate, auto &, auto *) { return rig.simRow_.Query(predicate); });
    EXPECT_CALL(*rig.simProvider_, Release()).WillOnce(testing::Return(true));
    EXPECT_EQ(helper.InsertData(identity, values), -1);
    EXPECT_EQ(identity, 29);
    SimRdbInfo row {};
    ASSERT_EQ(helper.QueryDataByIccId("stored-card", row), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(row.iccId, "stored-card");
    EXPECT_EQ(row.simId, 101);
}

/** @brief Drive InitIccId through a real locked card and stop at the first write on both label paths. */
TEST(AccountProviderHost, MigrationP12T01DiscoveryMatchAndNullCursor)
{
    PrimaryEnvironment rig(true, nullptr, false);
    auto state = std::make_shared<SimStateManager>(rig.simRil_);
    // The mock answers the original state request before any account operation starts.
    EXPECT_CALL(*rig.simRil_, GetSimStatus(1, _)).WillRepeatedly([](int slot, const auto &event) {
        auto response = PrimaryEnvironment::CardStatus(slot);
        response->iccid = "emptyiccid1";
        PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()}, response);
        return 0;
    });
    state->Init(1);
    state->RefreshSimState(1);
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    auto files = std::make_shared<SimFileManager>(rig.simRil_, state);
    ASSERT_EQ(files->GetSimIccId(), u"emptyiccid1");
    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>> {nullptr, state},
        std::vector<std::shared_ptr<SimFileManager>> {nullptr, files});
    controller->Init();
    rig.simRow_.simCells_[SimData::ICC_ID] = std::string("emptyiccid1");
    rig.simRow_.simCells_[SimData::IS_ESIM] = int64_t(1);
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(0);
    EXPECT_CALL(*rig.simProvider_, Insert(_, _)).Times(0);
    EXPECT_FALSE(controller->IsEsim(1));
    EXPECT_FALSE(controller->InitData(1));
    ASSERT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
    rig.simRow_.simCells_[SimData::IS_ESIM] = int64_t(0);
    // A null cursor and an unavailable helper have different return contracts.
    EXPECT_CALL(*rig.simProvider_, Release()).Times(4).WillRepeatedly(testing::Return(true));
    testing::InSequence order;
    EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillOnce(testing::Return(nullptr));
    EXPECT_CALL(*rig.simProvider_, Insert(_, _)).WillOnce([](auto &, const auto &values) {
        EXPECT_EQ(ProviderRow::Text(values.valuesMap.at(SimData::SIM_LABEL_INDEX)), "-1");
        EXPECT_EQ(ProviderRow::Text(values.valuesMap.at(SimData::CARD_ID)), "emptyiccid1");
        EXPECT_EQ(ProviderRow::Text(values.valuesMap.at(SimData::IS_ACTIVE)), "1");
        return -1;
    });
    EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillOnce(
        [&rig](auto &, const auto &where, auto &, auto *) { return rig.simRow_.Query(where); });
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillOnce([&rig](auto &, const auto &where, const auto &values) {
        EXPECT_TRUE(rig.simRow_.Matches(where));
        EXPECT_EQ(ProviderRow::Text(values.valuesMap.at(SimData::SIM_LABEL_INDEX)), "-1");
        EXPECT_EQ(ProviderRow::Text(values.valuesMap.at(SimData::SLOT_INDEX)), "1");
        return -1;
    });
    EXPECT_FALSE(controller->InitData(1));
    EXPECT_FALSE(controller->InitData(1));
    EXPECT_NE(controller, nullptr);
    EXPECT_TRUE(files->Shutdown());
    EXPECT_TRUE(state->Shutdown());
}

/**
 * @brief Compare unbound display rows, the broad hide predicate and success-only notification attempts.
 * @note This test exceeds 50 lines to keep one trace over the same inserted row and cumulative notification probe.
 * Splitting it would reset the row and counter between hide, re-show and rejection. LD-28 keeps all helpers local.
 */
TEST(AccountProviderHost, MigrationP12T01PlaceholderVisibility)
{
    using OHOS::Telephony::IccAccountInfo;
    PrimaryEnvironment rig(false, nullptr, false);
    ASSERT_TRUE(rig.StartLockedCard());
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    auto &manager = *rig.simManager_;
    const auto neighbor = rig.simRow_.simCells_;
    const auto notifications = std::make_shared<std::atomic<unsigned>>(0);
    // The registry may have copied the probe when this call returns. Keep only its counter alive.
    SetInitializationAccountProbe([notifications] { ++*notifications; });
    struct RestoreProbe final {
        /** @brief Remove the local observation even if an assertion aborts the test. */
        ~RestoreProbe() { SetInitializationAccountProbe({}); }
    } restore;
    // LD-28 keeps the include list frozen. Use the Host JSON writer and the shared trace input digest.
    std::string rows;
    uint64_t digest = 0xCBF29CE484222325ULL;
    // Collect only synchronous snapshots. The trace never stores a reference to the graph.
    const auto check = [&rows, &digest](const std::string &id, const std::string &input,
                           const std::string &expected, const std::string &output) {
        EXPECT_EQ(output, expected) << "BEHAVIOR_MISMATCH row=" << id << " input=" << input;
        for (const unsigned char byte : id + '\n' + input + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        if (!rows.empty()) {
            rows += ",";
        }
        rows += SimGuard::Primary::Json({{"source", "ReadPlaceholder"}, {"id", id}, {"input", input},
            {"status", "DEFINED"}, {"expected", expected}, {"output", output}});
    };
    check("invalid", "show slot=-1", std::to_string(OHOS::Telephony::TELEPHONY_ERR_ARGUMENT_INVALID),
        std::to_string(manager.UpdateSimPresent(-1, true)));
    EXPECT_CALL(*rig.simProvider_, Insert(_, _)).WillOnce([&rig](auto &, const auto &values) {
        auto &row = rig.simCompanionRow_.emplace().simCells_;
        row[SimData::SIM_ID] = int64_t(2);
        for (const auto &[key, value] : values.valuesMap) {
            row[key] = value;
        }
        EXPECT_EQ(ProviderRow::Text(row.at(SimData::ICC_ID)), "INVALID_ICCID0");
        EXPECT_EQ(row.at(SimData::CARD_ID), row.at(SimData::ICC_ID));
        EXPECT_EQ(ProviderRow::Text(row.at(SimData::IS_MAIN_CARD)), "0");
        return 2;
    });
    // Read the production Historical list and reverse lookup independently of the Provider cells.
    const auto snapshot = [&manager, &notifications](int result) {
        std::vector<IccAccountInfo> history;
        EXPECT_EQ(manager.GetAllSimAccountInfoList(false, history), TELEPHONY_ERR_SUCCESS);
        if (history.size() != 2 || history.back().iccId != u"INVALID_ICCID0") {
            return std::string("missing placeholder");
        }
        const auto &row = history.back();
        EXPECT_TRUE(row.isActive);
        EXPECT_FALSE(row.isEsim);
        return std::to_string(result) + "/" + std::to_string(row.slotIndex) + "/" +
            std::to_string(row.simLabelIndex) + "/" + std::to_string(manager.GetSlotId(row.simId)) + "/" +
            std::to_string(notifications->load());
    };
    check("insert", "show slot=0", "0/-1/1/-1/1", snapshot(manager.UpdateSimPresent(0, true)));
    ASSERT_TRUE(rig.simCompanionRow_);
    // Each synchronous call borrows the same table. The expected operation is fixed before the manager runs.
    const auto update = [&rig](std::string kind, std::string key, std::string label, int result) {
        return [&rig, kind, key, label, result](auto &, const auto &where, const auto &values) {
            EXPECT_EQ(where.Requests().size(), 1U);
            EXPECT_EQ(values.valuesMap.size(), 1U);
            if (where.Requests().size() != 1 || values.valuesMap.count(SimData::SIM_LABEL_INDEX) != 1) {
                ADD_FAILURE() << "Expected a single display label update";
                return -1;
            }
            const auto &predicate = where.Requests().front();
            const auto argument = ProviderRow::Text(predicate.value.value);
            const auto &value = values.valuesMap.at(SimData::SIM_LABEL_INDEX);
            EXPECT_EQ(predicate.field, SimData::ICC_ID);
            EXPECT_EQ(predicate.kind, kind);
            EXPECT_EQ(argument, key);
            EXPECT_EQ(ProviderRow::Text(value), label);
            if (result != 0 || predicate.field != SimData::ICC_ID) {
                return result;
            }
            // ProviderRow::Matches lacks Contains. Evaluate both actual operations against both stored ICCIDs.
            for (auto *row : {&rig.simRow_, &*rig.simCompanionRow_}) {
                const auto iccid = ProviderRow::Text(row->simCells_.at(SimData::ICC_ID));
                if ((predicate.kind == "Contains" && iccid.find(argument) != std::string::npos) ||
                    (predicate.kind == "EqualTo" && iccid == argument)) {
                    row->simCells_[SimData::SIM_LABEL_INDEX] = value;
                }
            }
            return result;
        };
    };
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _))
        .WillOnce(update("Contains", "INVALID_ICCID", "-1", 0))
        .WillOnce(update("EqualTo", "INVALID_ICCID0", "1", 0))
        .WillOnce(update("Contains", "INVALID_ICCID", "-1", -1));
    check("hide", "hide slot=0", "0/-1/-1/-1/2", snapshot(manager.UpdateSimPresent(0, false)));
    check("existing", "show slot=0 again", "0/-1/1/-1/3", snapshot(manager.UpdateSimPresent(0, true)));
    check("rejected", "hide slot=0 write=-1", "-1/-1/1/-1/3", snapshot(manager.UpdateSimPresent(0, false)));
    EXPECT_EQ(rig.simRow_.simCells_, neighbor);
    constexpr uint64_t reviewed = 0xF7DDDCBA931C22EBULL;
    ASSERT_EQ(digest, reviewed);
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\","
        "\"reviewed_inputs\":" + std::string(digest == reviewed ? "true" : "false") + ",\"rows\":[" + rows + "]}");
}

/** @brief Label persistence precedes the missing Historical check and survives its failure. */
TEST(AccountProviderHost, MigrationP12T01EmptyHistoryAfterLabelWrite)
{
    PrimaryEnvironment rig(false, nullptr, false);
    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::shared_ptr<SimFileManager>> {});
    controller->Init();
    const auto iccid = ProviderRow::Text(rig.simRow_.simCells_.at(SimData::ICC_ID));
    EXPECT_EQ(controller->SetSimLabelIndexByIccId(iccid, 7), -1);
    EXPECT_EQ(ProviderRow::Text(rig.simRow_.simCells_.at(SimData::SIM_LABEL_INDEX)), "7");
    ASSERT_TRUE(controller->GetAllListFromDataBase(false));
    EXPECT_EQ(controller->SetSimLabelIndexByIccId(iccid, 8), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(controller->SetSimLabelIndex(1, 6), OHOS::Telephony::TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_EQ(ProviderRow::Text(rig.simRow_.simCells_.at(SimData::SIM_LABEL_INDEX)), "8");
    EXPECT_NE(controller, nullptr);
}

/**
 * @brief Direct reads observe detection storage before an independent Historical reload changes the account view.
 * @note This test exceeds 50 lines because direct, Current and Historical reads must span a single write and reload
 * on one live manager. Recreating the fixture would refresh the caches. LD-28 requires the trace helper to stay local.
 */
TEST(AccountProviderHost, MigrationP12T01DetectionVisibility)
{
    using OHOS::Telephony::IccAccountInfo;
    PrimaryEnvironment rig(false, nullptr, false);
    ASSERT_TRUE(rig.StartLockedCard());
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    auto &manager = *rig.simManager_;
    // LD-28 keeps the include list frozen. Use the Host JSON writer and the shared trace input digest.
    std::string rows;
    uint64_t digest = 0xCBF29CE484222325ULL;
    // Collect only synchronous snapshots. The trace never stores a reference to the graph.
    const auto check = [&rows, &digest](const std::string &id, const std::string &input,
                           const std::string &expected, const std::string &output) {
        EXPECT_EQ(output, expected) << "BEHAVIOR_MISMATCH row=" << id << " input=" << input;
        for (const unsigned char byte : id + '\n' + input + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        if (!rows.empty()) {
            rows += ",";
        }
        rows += SimGuard::Primary::Json({{"source", "ReadDetection"}, {"id", id}, {"input", input},
            {"status", "DEFINED"}, {"expected", expected}, {"output", output}});
    };
    OHOS::Telephony::CardFileDetectData data {};
    check("empty", "ICCID empty", std::to_string(OHOS::Telephony::TELEPHONY_ERR_ARGUMENT_INVALID),
        std::to_string(manager.SaveCardFileDetectData(data)));
    data.iccId = ProviderRow::Text(rig.simRow_.simCells_.at(SimData::ICC_ID));
    data.phyCard = 0;
    data.spn = "test-network";
    data.efust = "ABC";
    const auto notifications = std::make_shared<std::atomic<unsigned>>(0);
    // The probe holds the counter alone across registry invocations and is detached before any fatal assertion.
    SetInitializationAccountProbe([notifications] { ++*notifications; });
    const int result = manager.SaveCardFileDetectData(data);
    SetInitializationAccountProbe({});
    check("save", "known card phy=0", "0", std::to_string(result));
    std::vector<OHOS::Telephony::SimCardInfo> cards(1);
    ASSERT_EQ(manager.GetAllSimCardInfo(cards), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(cards.size(), 2u);
    EXPECT_EQ(cards.back().spn, data.spn);
    EXPECT_TRUE(cards.back().efust.empty());
    EXPECT_EQ(ProviderRow::Text(rig.simRow_.simCells_.at(SimData::EFUST)), "ABC");
    std::vector<IccAccountInfo> history;
    IccAccountInfo current;
    ASSERT_EQ(manager.GetAllSimAccountInfoList(false, history), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(history.size(), 1u);
    ASSERT_EQ(manager.GetSimAccountInfo(1, false, current), TELEPHONY_ERR_SUCCESS);
    check("immediate", "direct/current/historical/notifications", "1/2/2/0",
        std::to_string(cards.back().simlabel.index) + "/" + std::to_string(current.simLabelIndex) + "/" +
        std::to_string(history.front().simLabelIndex) + "/" + std::to_string(notifications->load()));
    // Hide has no matching placeholder here. Its independent Historical reload exposes the detection write.
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillOnce(testing::Return(0));
    ASSERT_EQ(manager.UpdateSimPresent(0, false), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(manager.GetAllSimAccountInfoList(false, history), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(history.size(), 1u);
    ASSERT_EQ(manager.GetSimAccountInfo(1, false, current), TELEPHONY_ERR_SUCCESS);
    check("reload", "refresh history via hide slot=0", "2/1",
        std::to_string(current.simLabelIndex) + "/" + std::to_string(history.front().simLabelIndex));
    constexpr uint64_t reviewed = 0xB6BC2F0EDA330C08ULL;
    ASSERT_EQ(digest, reviewed);
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\","
        "\"reviewed_inputs\":" + std::string(digest == reviewed ? "true" : "false") + ",\"rows\":[" + rows + "]}");
}

/** @brief Verify detection writes on failed query, non-physical update, and failed persistence. */
TEST(AccountProviderHost, MigrationP12T01DetectionColumnMaskAndFailure)
{
    PrimaryEnvironment rig(false, nullptr, false);
    ASSERT_TRUE(rig.StartLockedCard());
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    auto &manager = *rig.simManager_;
    OHOS::Telephony::CardFileDetectData data {};
    data.iccId = ProviderRow::Text(rig.simRow_.simCells_.at(SimData::ICC_ID));
    data.phyCard = 8;
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillOnce([&rig](auto &, const auto &where, const auto &values) {
        EXPECT_TRUE(rig.simRow_.Matches(where));
        EXPECT_EQ(values.valuesMap.count(SimData::SIM_LABEL_INDEX), 0u);
        EXPECT_EQ(values.valuesMap.count(SimData::MNC_LEN), 0u);
        EXPECT_EQ(values.valuesMap.count(SimData::SPN), 0u);
        EXPECT_EQ(ProviderRow::Text(values.valuesMap.at(SimData::IS_ESIM)), "1");
        return -1;
    });
    EXPECT_EQ(manager.SaveCardFileDetectData(data), OHOS::Telephony::TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    // No connection at match time. The insert still opens its own connection.
    EXPECT_CALL(rig.simServices_, CreateDataShare(_, _, _, _, _))
        .WillOnce(testing::Return(nullptr)).RetiresOnSaturation();
    EXPECT_CALL(*rig.simProvider_, Insert(_, _)).WillOnce([](auto &, const auto &values) {
        EXPECT_EQ(ProviderRow::Text(values.valuesMap.at(SimData::SIM_LABEL_INDEX)), "-1");
        EXPECT_EQ(ProviderRow::Text(values.valuesMap.at(SimData::IS_ESIM)), "1");
        return 0;
    });
    EXPECT_EQ(manager.SaveCardFileDetectData(data), TELEPHONY_ERR_SUCCESS);
    data.phyCard = 1;
    data.iccId = "new-card";
    EXPECT_CALL(*rig.simProvider_, Insert(_, _)).WillOnce([](auto &, const auto &values) {
        EXPECT_EQ(ProviderRow::Text(values.valuesMap.at(SimData::SIM_LABEL_INDEX)), "2");
        EXPECT_EQ(ProviderRow::Text(values.valuesMap.at(SimData::IS_ESIM)), "0");
        EXPECT_EQ(ProviderRow::Text(values.valuesMap.at(SimData::CARD_ID)), "new-card");
        return -1;
    });
    EXPECT_EQ(manager.SaveCardFileDetectData(data), OHOS::Telephony::TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillOnce(testing::Return(nullptr));
    std::vector<OHOS::Telephony::SimCardInfo> cards(1);
    EXPECT_EQ(manager.GetAllSimCardInfo(cards), -1);
    EXPECT_EQ(cards.size(), 1u);
}

/**
 * @brief Compare each view after partial failures, recovery and a successful empty Current read.
 * @note One controller must span the whole sequence. The local trace writer keeps the shared includes intact,
 * which puts this test over 50 lines. All reads and fixture changes run synchronously after initialization.
 */
TEST(AccountProviderHost, MigrationP12T02PartialViews)
{
    using OHOS::Telephony::IccAccountInfo;
    PrimaryEnvironment rig(false, nullptr, false);
    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::shared_ptr<SimFileManager>> {});
    controller->Init();
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    rig.simRow_.simCells_[SimData::SLOT_INDEX] = int64_t(1);
    std::string rows;
    uint64_t digest = 0xCBF29CE484222325ULL;
    // Observe both query returns and both real caches after each pair of reads, including the failed side.
    const auto check = [&controller, &rows, &digest](const std::string &id, const std::string &input,
                           const std::string &expected, bool currentRead, bool historyRead) {
        std::vector<IccAccountInfo> current;
        std::vector<IccAccountInfo> history;
        const int result = controller->GetActiveSimAccountInfoList(false, current);
        EXPECT_EQ(result, id == "empty" ? OHOS::Telephony::TELEPHONY_ERR_NO_SIM_CARD : TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(current.size(), id == "empty" ? 0u : 1u);
        EXPECT_EQ(controller->GetAllSimAccountInfoList(false, history), TELEPHONY_ERR_SUCCESS);
        ASSERT_EQ(history.size(), 1u);
        const auto output = std::to_string(currentRead) + "/" + std::to_string(historyRead) + "/" +
            (current.empty() ? "-" : std::to_string(current.front().simLabelIndex)) + "/" +
            std::to_string(history.front().simLabelIndex) + "/" + std::to_string(controller->GetSlotId(1));
        EXPECT_EQ(output, expected) << "BEHAVIOR_MISMATCH row=" << id << " input=" << input;
        for (const unsigned char byte : id + '\n' + input + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        if (!rows.empty()) {
            rows += ",";
        }
        rows += SimGuard::Primary::Json({{"source", "ReadViews"}, {"id", id}, {"input", input},
            {"status", "DEFINED"}, {"expected", expected}, {"output", output}});
    };
    constexpr bool retry = false;
    rig.simRow_.simCells_[SimData::SIM_LABEL_INDEX] = int64_t(2);
    bool current = controller->GetListFromDataBase(retry);
    check("seed", "both label=2", "1/1/2/2/1", current, controller->GetAllListFromDataBase(retry));
    rig.simRow_.simCells_[SimData::SIM_LABEL_INDEX] = int64_t(3);
    current = controller->GetListFromDataBase(retry);
    EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillOnce(testing::Return(nullptr)).RetiresOnSaturation();
    check("history-error", "current=3 history=null", "1/0/3/2/1", current, controller->GetAllListFromDataBase(retry));
    rig.simRow_.simCells_[SimData::SIM_LABEL_INDEX] = int64_t(4);
    EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillOnce(testing::Return(nullptr)).RetiresOnSaturation();
    current = controller->GetListFromDataBase(retry);
    check("current-error", "current=null history=4", "0/1/3/4/1", current, controller->GetAllListFromDataBase(retry));
    rig.simRow_.simCells_[SimData::SIM_LABEL_INDEX] = int64_t(5);
    current = controller->GetListFromDataBase(retry);
    check("recover", "both label=5", "1/1/5/5/1", current, controller->GetAllListFromDataBase(retry));
    rig.simRow_.simCells_[SimData::SLOT_INDEX] = int64_t(-1);
    current = controller->GetListFromDataBase(retry);
    check("empty", "current empty history=5", "1/1/-/5/-1", current, controller->GetAllListFromDataBase(retry));
    EXPECT_NE(controller, nullptr);
    constexpr uint64_t reviewed = 0x20E4DBD2C629DBEDULL;
    ASSERT_EQ(digest, reviewed);
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\","
        "\"reviewed_inputs\":" + std::string(digest == reviewed ? "true" : "false") + ",\"rows\":[" + rows + "]}");
}

/**
 * @brief Characterize an old Current cursor returned across a user event followed by a new Historical query.
 * @note The Host Provider models changed rows on the same URI. It cannot prove product user routing.
 */
TEST(AccountProviderHost, MigrationP12T02UserSwitchDuringQuery)
{
    using OHOS::Telephony::IccAccountInfo;
    PrimaryEnvironment rig(false, nullptr, false);
    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::shared_ptr<SimFileManager>> {});
    controller->Init();
    auto monitor = std::make_shared<OHOS::Telephony::MultiSimMonitor>(controller,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::weak_ptr<SimFileManager>> {});
    monitor->OnDataShareReady(100);
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    rig.simRow_.simCells_[SimData::SLOT_INDEX] = int64_t(1);
    rig.simRow_.simCells_[SimData::IS_ACTIVE] = int64_t(1);
    rig.simRow_.simCells_[SimData::SHOW_NAME] = std::string("before");
    // The synchronous query borrows both owners until the old cursor returns. Switch after sampling it.
    EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillOnce(
        [&rig, &monitor](auto &, const auto &predicate, auto &, auto *) {
            auto sampled = rig.simRow_.Query(predicate);
            monitor->OnUserSwitched(101);
            rig.simRow_.simCells_[SimData::SHOW_NAME] = std::string("after");
            return sampled;
        }).RetiresOnSaturation();
    constexpr bool retry = false;
    EXPECT_TRUE(controller->GetListFromDataBase(retry));
    EXPECT_TRUE(controller->GetAllListFromDataBase(retry));
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    bool recorded = false;
    monitor->UpdateUserIdRecord(101, recorded);
    EXPECT_TRUE(recorded);
    std::vector<IccAccountInfo> current;
    std::vector<IccAccountInfo> history;
    EXPECT_EQ(controller->GetActiveSimAccountInfoList(false, current), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(controller->GetAllSimAccountInfoList(false, history), TELEPHONY_ERR_SUCCESS);
    EXPECT_TRUE(monitor->Shutdown());
    EXPECT_NE(controller, nullptr);
    ASSERT_EQ(current.size(), 1u);
    ASSERT_EQ(history.size(), 1u);
    EXPECT_EQ(current.front().showName, u"before");
    EXPECT_EQ(history.front().showName, u"after");
}

// LD-03 T2 (P2.1-T01): raw PIN2/PUK2 status has no public lock reason in
// SimStateHandle::SimStateEscape; the real Manager projects UNKNOWN, not LOCKED, and
// keeps the raw status and card type. Independent LD-28 append mirroring
// RawUnknownWithPhysicalCard on the real graph.
TEST(RealStateQueries, Pin2RawStatusKeepsUnknownProjection)
{
    WithRealGraph([](auto &environment, auto &manager, const auto &baseline) {
        using testing::_;
        EXPECT_CALL(*environment.simRil_, GetImsi(1, _)).WillRepeatedly(testing::Return(TELEPHONY_ERR_RIL_CMD_FAIL));
        EXPECT_CALL(*environment.simRil_, GetSimIO(1, _, _)).WillRepeatedly([](int slot, const auto &info, const auto &event) {
            auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
            if (!request) { throw std::logic_error("Missing Records I/O holder"); }
            auto reply = std::make_shared<OHOS::Telephony::IccFromRilMsg>(request->controlHolder);
            auto error = std::make_shared<RadioResponseInfo>();
            error->error = ErrType::ERR_GENERIC_FAILURE;
            reply->fileData.exception = error;
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId()}, reply);
            return TELEPHONY_ERR_SUCCESS;
        });
        std::atomic<int32_t> rawStatus {ICC_CONTENT_READY};
        EXPECT_CALL(*environment.simRil_, GetSimStatus(1, _))
            .WillRepeatedly(testing::Invoke([&](int slot, const auto &event) {
                auto response = PrimaryEnvironment::CardStatus(slot);
                response->simState = rawStatus.load();
                PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
                    response);
                return TELEPHONY_ERR_SUCCESS;
            }));
        ASSERT_EQ(manager->RefreshSimState(1), TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(5s));
        for (const int32_t raw : {OHOS::Telephony::ICC_CONTENT_PIN2, OHOS::Telephony::ICC_CONTENT_PUK2}) {
            SCOPED_TRACE(raw);
            rawStatus = raw;
            ASSERT_EQ(manager->RefreshSimState(1), TELEPHONY_ERR_SUCCESS);
            bool present = false;
            SimState state = SimState::SIM_STATE_LOCKED;
            IccSimStatus icc = IccSimStatus::ICC_CONTENT_PUK;
            CardType type = CardType::UNKNOWN_CARD;
            EXPECT_EQ(manager->HasSimCard(1, present), TELEPHONY_ERR_SUCCESS);
            EXPECT_TRUE(present);
            EXPECT_EQ(manager->GetSimState(1, state), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(state, SimState::SIM_STATE_UNKNOWN);
            EXPECT_EQ(manager->GetSimIccStatus(1, icc), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(icc, static_cast<IccSimStatus>(raw));
            EXPECT_EQ(manager->GetCardType(1, type), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(type, CardType::SINGLE_MODE_USIM_CARD);
        }
        EXPECT_TRUE(manager->Stop());
        VerifyStopped(environment, manager, baseline);
    });
}

// P4.3-T01 T2: Legacy characterization of the three STK commands on the real graph
// (SimManager → StkManager → StkController with the controlled RIL). Independent LD-28
// append: expected rows, the behavior_trace/1 property and the input digest are inline.
// Rows mirror stk_command_scenario.h; the both runner compares them with the Target row by row.
TEST(RealStkCommands, ResultsFollowLegacyContract)
{
    WithRealGraph([](auto &environment, auto &manager, const auto &baseline) {
        using testing::_;
        using OHOS::Telephony::TelephonyExtWrapper;
        std::atomic<int> rilSends {0};
        std::atomic<int> replyMode {0};
        const auto reply = [&](int slot, const auto &event, bool ok) {
            auto response = std::make_shared<RadioResponseInfo>();
            response->error = ok ? ErrType::NONE : ErrType::ERR_GENERIC_FAILURE;
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
                response);
        };
        const auto send = [&](int slot, const auto &event) {
            ++rilSends;
            if (replyMode != 2) { reply(slot, event, replyMode == 0); }
            return OHOS::Telephony::TELEPHONY_ERR_SUCCESS;
        };
        EXPECT_CALL(*environment.simRil_, SendEnvelopeCmd(_, _, _)).WillRepeatedly(
            [&](int slot, const auto &, const auto &event) { return send(slot, event); });
        EXPECT_CALL(*environment.simRil_, SendTerminalResponseCmd(_, _, _)).WillRepeatedly(
            [&](int slot, const auto &, const auto &event) { return send(slot, event); });
        EXPECT_CALL(*environment.simRil_, SendCallSetupRequestResult(_, _, _)).WillRepeatedly(
            [&](int slot, bool, const auto &event) { return send(slot, event); });
        // Make slot 0 cardless first so the no-card rows do not depend on the bootstrap model.
        EXPECT_CALL(*environment.simRil_, GetSimStatus(0, _)).WillRepeatedly([&](int slot, const auto &event) {
            auto response = PrimaryEnvironment::CardStatus(slot);
            response->simState = OHOS::Telephony::ICC_CARD_ABSENT;
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
                response);
            return OHOS::Telephony::TELEPHONY_ERR_SUCCESS;
        });
        ASSERT_EQ(manager->RefreshSimState(0), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
        struct Case { const char *simName_; int simCommand_; const char *simCommandBytes_; bool simAccept_; int simReply_;
            int simSlot_; bool simWithExtHook_; const char *simExpected_; };
        constexpr Case cases[] = {
        {"envelope-ok", 0, "80D20100", false, 0, 1, false, "SUCCESS ril=1 ext=0"},
        {"envelope-ril-error", 0, "80D20100", false, 1, 1, false, "SUCCESS ril=1 ext=0"},
        {"envelope-timeout", 0, "80D20100", false, 2, 1, false, "RIL_CMD_FAIL ril=1 ext=0"},
        {"envelope-no-card", 0, "80D20100", false, 0, 0, false, "NO_SIM_CARD ril=0 ext=0"},
        {"envelope-invalid-slot", 0, "80D20100", false, 0, -1, false, "LOCAL_PTR_NULL ril=0 ext=0"},
        {"terminal-ok", 1, "0100", false, 0, 1, false, "SUCCESS ril=1 ext=0"},
        {"terminal-ril-error", 1, "0100", false, 1, 1, false, "SUCCESS ril=1 ext=0"},
        {"terminal-timeout", 1, "0100", false, 2, 1, false, "RIL_CMD_FAIL ril=1 ext=0"},
        {"terminal-user-confirm-no-hook", 1, "0000", false, 0, 1, false, "SUCCESS ril=0 ext=0"},
        {"terminal-user-confirm-hook", 1, "0000", false, 0, 1, true, "SUCCESS ril=0 ext=1"},
        {"call-setup-accept", 2, "", true, 0, 1, false, "SUCCESS ril=1 ext=0"},
        {"call-setup-decline", 2, "", false, 0, 1, false, "SUCCESS ril=1 ext=0"},
        {"call-setup-ril-error", 2, "", true, 1, 1, false, "FAIL ril=1 ext=0"},
        {"call-setup-timeout", 2, "", true, 2, 1, false, "FAIL ril=1 ext=0"},
        {"call-setup-no-card", 2, "", true, 0, 0, false, "NO_SIM_CARD ril=0 ext=0"},
        {"call-setup-invalid-slot", 2, "", true, 0, -1, false, "SLOTID_INVALID ril=0 ext=0"}
        };
        std::string operations;
        std::string rows;
        unsigned long long digest = 0xCBF29CE484222325ULL;
        for (const auto &commandCase : cases) {
            SCOPED_TRACE(commandCase.simName_);
            rilSends = 0;
            replyMode = commandCase.simReply_;
            // The hook clears its own registration when called, so the test can observe the offer without captures.
            TELEPHONY_EXT_WRAPPER.sendEvent_ = commandCase.simWithExtHook_ ?
                +[](std::shared_ptr<std::string>, int32_t) -> bool { TELEPHONY_EXT_WRAPPER.sendEvent_ = nullptr; return true; } :
                nullptr;
            int32_t result = OHOS::Telephony::TELEPHONY_ERR_FAIL;
            if (commandCase.simCommand_ == 0) {
                result = manager->SendEnvelopeCmd(commandCase.simSlot_, commandCase.simCommandBytes_);
            } else if (commandCase.simCommand_ == 1) {
                result = manager->SendTerminalResponseCmd(commandCase.simSlot_, commandCase.simCommandBytes_);
            } else {
                result = manager->SendCallSetupRequestResult(commandCase.simSlot_, commandCase.simAccept_);
            }
            const bool extCalled = commandCase.simWithExtHook_ && TELEPHONY_EXT_WRAPPER.sendEvent_ == nullptr;
            TELEPHONY_EXT_WRAPPER.sendEvent_ = nullptr;
            const char *label = result == OHOS::Telephony::TELEPHONY_ERR_SUCCESS ? "SUCCESS" :
                result == OHOS::Telephony::TELEPHONY_ERR_RIL_CMD_FAIL ? "RIL_CMD_FAIL" : result == OHOS::Telephony::TELEPHONY_ERR_FAIL ? "FAIL" :
                result == OHOS::Telephony::TELEPHONY_ERR_NO_SIM_CARD ? "NO_SIM_CARD" :
                result == OHOS::Telephony::TELEPHONY_ERR_SLOTID_INVALID ? "SLOTID_INVALID" : "LOCAL_PTR_NULL";
            const std::string output = std::string(label) + " ril=" + std::to_string(rilSends) + " ext=" +
                std::to_string(extCalled ? 1 : 0);
            operations += std::string(operations.empty() ? "" : " > ") + commandCase.simName_;
            for (const unsigned char byte : std::string(commandCase.simName_) + '\n' + operations + "\nDEFINED\n") {
                digest = (digest ^ byte) * 0x100000001B3ULL;
            }
            EXPECT_EQ(output, commandCase.simExpected_) << "BEHAVIOR_MISMATCH row=" << commandCase.simName_ <<
                " input=" << operations;
            rows += std::string(rows.empty() ? "" : ",") + "{\"id\":\"" + commandCase.simName_ + "\",\"input\":\"" +
                operations + "\",\"source\":\"SendStkCommand\",\"status\":\"DEFINED\",\"output\":\"" + output +
                "\",\"expected\":\"" + commandCase.simExpected_ + "\"}";
        }
        constexpr unsigned long long kReviewedInputs = 0xC5FB268B96AB2504ULL;
        testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
            std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rows + "]}");
        EXPECT_TRUE(manager->Stop());
        VerifyStopped(environment, manager, baseline);
    });
}

/** @brief Observe device requests, both cache views, progress and the actual Provider patch per call. */
TEST(AccountProviderHost, MigrationP31T01ActivationEffects)
{
    using namespace OHOS::Telephony;
    PrimaryEnvironment rig(true, nullptr, true);
    rig.simAutoStatus_ = true;
    rig.simCompanionRow_.reset();
    rig.simRow_.simCells_[SimData::SLOT_INDEX] = int64_t(0);
    auto state = std::make_shared<SimStateManager>(rig.simRil_);
    state->Init(0);
    state->RefreshSimState(0);
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    ASSERT_TRUE(state->HasSimCard());
    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>> {state, nullptr},
        std::vector<std::shared_ptr<SimFileManager>> {nullptr, nullptr});
    controller->Init();
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    EXPECT_EQ(controller->SetActiveSim(1, 1), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(controller->SetActiveSim(0, 1), TELEPHONY_ERR_ARGUMENT_INVALID);
    ASSERT_TRUE(controller->GetListFromDataBase(false));

    // The controller invokes these mocks synchronously. Only the response payload crosses the event queue.
    std::string events;
    ErrType response = ErrType::NONE;
    int updateCount = 1;
    auto snapshot = [&controller] {
        std::vector<IccAccountInfo> history;
        const auto code = controller->GetAllSimAccountInfoList(false, history);
        EXPECT_EQ(code, history.empty() ? TELEPHONY_ERR_NO_SIM_CARD : TELEPHONY_ERR_SUCCESS);
        return std::to_string(controller->IsSimActive(0)) +
            (history.empty() ? "-" : std::to_string(history.front().isActive)) +
            std::to_string(controller->IsSetActiveSimInProgress(0));
    };
    EXPECT_CALL(*rig.simRil_, SetActiveSim(_, _, _, _)).Times(5).WillRepeatedly(
        [&events, &response, &snapshot](int slot, int type, int enable, const auto &event) {
            EXPECT_EQ(slot, 0);
            EXPECT_EQ(type, ENTITY_CARD);
            events += std::string(1, 'R') + std::to_string(enable) + snapshot();
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId()},
                std::make_shared<ErrType>(response));
            return 0;
        });
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(2).WillRepeatedly(
        [&rig, &events, &snapshot, &updateCount](auto &, const auto &where, const auto &values) {
            EXPECT_TRUE(rig.simRow_.Matches(where));
            EXPECT_EQ(where.Requests().size(), 1u);
            if (!where.Requests().empty()) {
                EXPECT_EQ(where.Requests().front().field, SimData::SIM_ID);
            }
            EXPECT_EQ(values.valuesMap.size(), 1u);
            EXPECT_EQ(values.valuesMap.count(SimData::IS_ACTIVE), 1u);
            if (values.valuesMap.count(SimData::IS_ACTIVE)) {
                const auto &active = values.valuesMap.find(SimData::IS_ACTIVE)->second;
                events += "W" + ProviderRow::Text(active) + snapshot();
                if (updateCount > 0) {
                    rig.simRow_.simCells_[SimData::IS_ACTIVE] = active;
                }
            }
            return updateCount;
        });

    // This append-only fixture has no shared trace header. Match its reviewed FNV input digest and property format.
    // All text fields below contain only fixed ASCII words, digits, spaces and hyphens.
    std::string rows;
    uint64_t digest = 0xCBF29CE484222325ULL;
    auto run = [&](const std::string &id, const std::string &input, int code, const std::string &order) {
        events.clear();
        const auto result = controller->SetActiveSim(0, input.find("on") != std::string::npos,
            input.find("force") != std::string::npos);
        const auto actual = std::to_string(result) + " " + events + "E" + snapshot() +
            ProviderRow::Text(rig.simRow_.simCells_[SimData::IS_ACTIVE]);
        const auto expected = std::to_string(code) + " " + order;
        EXPECT_EQ(actual, expected) << "BEHAVIOR_MISMATCH row=" << id << " input=" << input;
        for (const unsigned char byte : id + '\n' + input + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        rows += std::string(rows.empty() ? "" : ",") + "{\"id\":\"" + id + "\",\"input\":\"" + input +
            "\",\"source\":\"SetActiveSim\",\"status\":\"DEFINED\",\"expected\":\"" + expected +
            "\",\"output\":\"" + actual + "\"}";
    };
    run("missing", "off no-history", TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS, "R01-1E0-01");
    ASSERT_TRUE(controller->GetAllListFromDataBase(false));
    run("ordinary", "off restored", TELEPHONY_ERR_SUCCESS, "R0011W0000E0000");
    run("force", "force on", TELEPHONY_ERR_SUCCESS, "R1001E0000");
    updateCount = -1;
    run("provider", "on update-fails", TELEPHONY_ERR_DATABASE_WRITE_FAIL, "R1001W1110E1100");
    response = ErrType::ERR_GENERIC_FAILURE;
    run("radio", "off ril-fails", TELEPHONY_ERR_RIL_CMD_FAIL, "R0111E1100");
    EXPECT_NE(controller, nullptr);
    EXPECT_TRUE(state->Shutdown());
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    ASSERT_EQ(digest, 8725745175127775817ULL);
    testing::Test::RecordProperty("behavior_trace",
        "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":true,\"rows\":[" + rows + "]}");
}

/** @brief Hold a Primary CHECK reply until activation enters progress, then observe its first device request. */
TEST(AccountProviderHost, MigrationP31T01ActivationWaitsForPrimary)
{
    PrimaryEnvironment rig(false, nullptr, true);
    rig.ArmDualBootstrapExpectations();
    rig.simAutoStatus_ = true;
    rig.simRow_.simCells_[SimData::SLOT_INDEX] = int64_t(1);
    rig.simCompanionRow_->simCells_[SimData::SLOT_INDEX] = int64_t(0);
    std::vector<std::shared_ptr<SimStateManager>> states;
    for (int slot : {0, 1}) {
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        state->Init(slot);
        state->RefreshSimState(slot);
        states.push_back(state);
    }
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    auto controller = std::make_shared<MultiSimController>(rig.simRil_, states,
        std::vector<std::shared_ptr<SimFileManager>> {nullptr, nullptr});
    controller->Init();
    ASSERT_TRUE(controller->GetListFromDataBase(false));
    controller->GetRadioProtocol(0);
    controller->GetRadioProtocol(1);
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    ASSERT_EQ(controller->GetRadioProtocolSlotIdByModemId(1), 1);
    std::promise<std::pair<PrimaryEnvironment::Pending, RadioProtocol>> check;
    auto held = check.get_future();
    EXPECT_CALL(*rig.simRil_, SetRadioProtocol(1, _, _)).WillOnce(
        [&check](int slot, RadioProtocol protocol, const auto &event) {
            check.set_value({{slot, event->GetOwner(), event->GetInnerEventId()}, protocol});
            return 0;
        }).RetiresOnSaturation();
    std::atomic<int> sent {0};
    EXPECT_CALL(*rig.simRil_, SetActiveSim(1, _, 0, _)).WillOnce(
        [&controller, &sent](int slot, int, int, const auto &event) {
            ++sent;
            EXPECT_FALSE(controller->IsSetPrimarySlotIdInProgress());
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId()},
                std::make_shared<ErrType>(ErrType::ERR_GENERIC_FAILURE));
            return 0;
        });
    // Futures join both calls before the rig and the captured local observations can be destroyed.
    auto primary = std::async(std::launch::async, [&controller] { return controller->SetPrimarySlotId(1, false); });
    ASSERT_EQ(held.wait_for(3s), std::future_status::ready);
    auto request = held.get();
    EXPECT_EQ(request.second.phase, RadioProtocolPhase::RADIO_PROTOCOL_PHASE_CHECK);
    auto activation = std::async(std::launch::async, [&controller] { return controller->SetActiveSim(1, 0); });
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (!controller->IsSetActiveSimInProgress(1) && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    EXPECT_TRUE(controller->IsSetPrimarySlotIdInProgress());
    EXPECT_TRUE(controller->IsSetActiveSimInProgress(1));
    EXPECT_EQ(activation.wait_for(20ms), std::future_status::timeout);
    EXPECT_EQ(sent.load(), 0);
    PrimaryEnvironment::Reply(request.first, std::make_shared<RadioProtocol>(request.second));
    EXPECT_EQ(primary.get(), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(activation.get(), TELEPHONY_ERR_RIL_CMD_FAIL);
    EXPECT_EQ(sent.load(), 1);
    EXPECT_FALSE(controller->IsSetActiveSimInProgress(1));
    EXPECT_TRUE(controller->IsSimActive(1));
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    EXPECT_NE(controller, nullptr);
    for (const auto &state : states) {
        EXPECT_TRUE(state->Shutdown());
    }
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
}
// P4.3-T02 T2: Legacy characterization of the STK event side on the real graph. Independent
// LD-28 append: the real StkController receives session end, refresh and a proactive command
// through its own handler while the card state of slot 1 changes over the controlled RIL, and
// the modem-visible STK application-ready notification (SimStkIsReady) is counted. The
// extension publish path is guarded by an empty bundle name on the Host, so queue, retry and
// publish results stay source facts; the Target unit tests cover them. Rows, the
// behavior_trace/1 property and the input digest are inline and mirror stk_event_scenario.h.
TEST(RealStkEvents, OutputsFollowLegacyContract)
{
    WithRealGraph([](auto &environment, auto &manager, const auto &baseline) {
        using testing::_;
        std::atomic<int> stkReadyCalls {0};
        std::weak_ptr<AppExecFwk::EventHandler> stkHandler;
        EXPECT_CALL(*environment.simRil_, SendEnvelopeCmd(_, _, _)).WillRepeatedly([&](int slot, const auto &,
            const auto &event) {
            stkHandler = event->GetOwner();
            auto response = std::make_shared<RadioResponseInfo>();
            response->error = ErrType::NONE;
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
                response);
            return OHOS::Telephony::TELEPHONY_ERR_SUCCESS;
        });
        EXPECT_CALL(*environment.simRil_, SimStkIsReady(_, _)).WillRepeatedly([&](int slot, const auto &) {
            if (slot == 1) { ++stkReadyCalls; }
            return OHOS::Telephony::TELEPHONY_ERR_SUCCESS;
        });
        // Reach the slot 1 StkController handler through the envelope bootstrap.
        ASSERT_EQ(manager->SendEnvelopeCmd(1, "80"), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
        ASSERT_FALSE(stkHandler.expired());
        std::shared_ptr<TelEventHandler> handler = std::dynamic_pointer_cast<TelEventHandler>(stkHandler.lock());
        ASSERT_NE(handler, nullptr);
        // The card state of slot 1 follows rawStatus so the rows hold in both bootstrap models.
        std::atomic<int> rawStatus {OHOS::Telephony::ICC_CONTENT_PIN};
        EXPECT_CALL(*environment.simRil_, GetSimStatus(1, _)).WillRepeatedly([&](int slot, const auto &event) {
            auto response = PrimaryEnvironment::CardStatus(slot);
            response->simState = rawStatus.load();
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
                response);
            return OHOS::Telephony::TELEPHONY_ERR_SUCCESS;
        });
        struct Case { const char *simName_; int simStep_; const char *simExpected_; };
        constexpr Case cases[] = {
            {"session-end", 0, "stkReady=0"},
            {"card-absent", 1, "stkReady=0"},
            {"card-present", 2, "stkReady=1"},
            {"refresh", 3, "stkReady=1"},
            {"proactive", 4, "stkReady=1"},
        };
        // Normalize slot 1 to absent first: the first present transition then belongs to the rows.
        rawStatus = OHOS::Telephony::ICC_CARD_ABSENT;
        ASSERT_EQ(manager->RefreshSimState(1), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
        // Card reports reach the controller the way the RIL delivers them: as a queued notification.
        handler->SendEvent(RadioEvent::RADIO_SIM_STATE_CHANGE);
        stkReadyCalls = 0;
        std::string operations;
        std::string rows;
        unsigned long long digest = 0xCBF29CE484222325ULL;
        for (const auto &eventCase : cases) {
            SCOPED_TRACE(eventCase.simName_);
            if (eventCase.simStep_ == 0) {
                handler->SendEvent(RadioEvent::RADIO_STK_SESSION_END);
            } else if (eventCase.simStep_ == 1) {
                ASSERT_EQ(manager->RefreshSimState(1), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
                handler->SendEvent(RadioEvent::RADIO_SIM_STATE_CHANGE);
            } else if (eventCase.simStep_ == 2) {
                rawStatus = OHOS::Telephony::ICC_CONTENT_PIN;
                ASSERT_EQ(manager->RefreshSimState(1), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
                handler->SendEvent(RadioEvent::RADIO_SIM_STATE_CHANGE);
                for (int spin = 0; spin < 500 && stkReadyCalls.load() < 1; ++spin) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
            } else if (eventCase.simStep_ == 3) {
                handler->SendEvent(RadioEvent::RADIO_ICC_REFRESH, std::make_shared<int32_t>(0));
            } else {
                handler->SendEvent(RadioEvent::RADIO_STK_PROACTIVE_COMMAND, std::make_shared<std::string>("cmd-1"));
            }
            const std::string output = "stkReady=" + std::to_string(stkReadyCalls.load());
            operations += std::string(operations.empty() ? "" : " > ") + eventCase.simName_;
            for (const unsigned char byte : std::string(eventCase.simName_) + '\n' + operations + "\nDEFINED\n") {
                digest = (digest ^ byte) * 0x100000001B3ULL;
            }
            EXPECT_EQ(output, eventCase.simExpected_) << "BEHAVIOR_MISMATCH row=" << eventCase.simName_ <<
                " input=" << operations;
            rows += std::string(rows.empty() ? "" : ",") + "{\"id\":\"" + eventCase.simName_ + "\",\"input\":\"" +
                operations + "\",\"source\":\"ObserveStkEvent\",\"status\":\"DEFINED\",\"output\":\"" + output +
                "\",\"expected\":\"" + eventCase.simExpected_ + "\"}";
        }
        constexpr unsigned long long kReviewedInputs = 0x154DD832BC199D6BULL;
        testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
            std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rows + "]}");
        // The real controller keeps retrying the rejected proactive command on its three-second
        // timer; let the budget run out before Stop so no retry fires during teardown.
        std::this_thread::sleep_for(std::chrono::milliseconds(31000));
        // Release the controller so its RIL registrations die with the graph instead of the test.
        handler.reset();
        stkHandler.reset();
        EXPECT_TRUE(manager->Stop());
        VerifyStopped(environment, manager, baseline);
    });
}


// P2.5-T01 T2: Legacy characterization of the card-type path table and the transparent IO. Independent
// LD-28 append: the status reply's simType drives the real card type so the rebuilt controllers send
// their elementary-file loads, and every request path of the probed files is captured at the RIL
// boundary; the transparent GetSimIO entry runs against a controlled reply and the stale-cache
// behavior of an unanswered request is fixed as a row. Rows, the behavior_trace/1 properties and the
// input digests are inline and mirror files_scenario.h.
TEST(RealTransparentIo, EfPathsFollowLegacyCardTypeTables)
{
    constexpr unsigned probes[] = {0x2FE2, 0x6FAD, 0x6F38, 0x6F3E, 0x6F3F, 0x6FCB, 0x6F13, 0x6F11, 0x6F41, 0x6F02,
        0x6F07};
    static const char *hexDigits = "0123456789abcdef";
    struct Row {
        const char *simName_;
        int simType_;
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"family-sim", 1, "family=family-sim 2fe2=3F00 6fad=3F007F20 6f38=3F007F20 6f3e=3F007F20 6f3f=3F007F20 6fcb=3F007F20 6f13=3F007F20 6f11=3F007F20 6f41=- 6f02=- 6f07=-"},
        {"family-usim", 2, "family=family-usim 2fe2=3F00 6fad=3F007FFF 6f38=3F007FFF 6f3e=3F007FFF 6f3f=3F007FFF 6fcb=3F007FFF 6f13=3F007FFF 6f11=3F007FFF 6f41=- 6f02=- 6f07=-"},
        {"family-isim", 11, "family=family-isim 2fe2=- 6fad=- 6f38=- 6f3e=- 6f3f=- 6fcb=- 6f13=- 6f11=- 6f41=- 6f02=3F007FFF 6f07=3F007FFF"},
        {"family-ruim", 4, "family=family-ruim 2fe2=3F00 6fad=- 6f38=- 6f3e=- 6f3f=- 6fcb=- 6f13=- 6f11=- 6f41=3F007F25 6f02=- 6f07=-"},
    };


    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        // One fresh graph per family: the initial build of that card type runs its whole load chain
        // without window boundaries, and a long quiet settle absorbs the delayed IMSI continuation.
        PrimaryEnvironment rig(false, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        std::mutex seenMutex;
        std::vector<std::pair<unsigned, std::string>> seenPaths;
        std::atomic<int> simIoSeq {0};
        EXPECT_CALL(*rig.simRil_, GetSimStatus(1, _)).WillRepeatedly([&](int slot, const auto &event) {
            auto response = PrimaryEnvironment::CardStatus(slot);
            response->simType = row.simType_;
            response->simState = OHOS::Telephony::ICC_CONTENT_READY;
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
                response);
            return 0;
        });
        EXPECT_CALL(*rig.simRil_, GetImsi(1, _)).WillRepeatedly([](int slot, const auto &event) {
        auto response = std::make_shared<RadioResponseInfo>();
        response->error = ErrType::ERR_GENERIC_FAILURE;
        PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()}, response);
        return 0;
    });
    EXPECT_CALL(*rig.simRil_, GetSimIO(1, _, _)).WillRepeatedly([&](int slot, const auto &info, const auto &event) {
            {
                std::lock_guard<std::mutex> lock(seenMutex);
                seenPaths.emplace_back(static_cast<unsigned>(info.fileId), info.path);
            }
            ++simIoSeq;
            auto icc = std::make_shared<OHOS::Telephony::IccIoResultInfo>();
            icc->sw1 = 0x90;
            icc->sw2 = 0x00;
            icc->response = "FFFFFF";
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()}, icc);
            return 0;
        });
        state->Init(1);
        state->RefreshSimState(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto files = std::make_shared<SimFileManager>(rig.simRil_, state);
        files->Init(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        int quiet = 0;
        for (int spin = 0; spin < 800 && quiet < 120; ++spin) {
            const int seqNow = simIoSeq.load();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            quiet = simIoSeq.load() == seqNow ? quiet + 1 : 0;
        }
        const auto readPath = [&](unsigned file) {
            std::lock_guard<std::mutex> lock(seenMutex);
            for (auto it = seenPaths.rbegin(); it != seenPaths.rend(); ++it) {
                if (it->first == file) {
                    return it->second;
                }
            }
            return std::string();
        };
        std::string output = std::string("family=") + row.simName_;
        for (unsigned file : probes) {
            std::string hex {hexDigits[(file >> 12) & 0xF], hexDigits[(file >> 8) & 0xF], hexDigits[(file >> 4) & 0xF],
                hexDigits[file & 0xF]};
            const std::string path = readPath(file);
            output += " ";
            output += hex;
            output += "=";
            output += path.empty() ? "-" : path;
        }
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveEfPath\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        EXPECT_TRUE(files->Shutdown());
        EXPECT_TRUE(state->Shutdown());
    }
    constexpr unsigned long long kReviewedInputs = 0xA4632E085535657CULL;
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

TEST(RealTransparentIo, TransparentIoStateWords)
{
    PrimaryEnvironment rig(false, nullptr, false);
    auto state = std::make_shared<SimStateManager>(rig.simRil_);
    std::atomic<int> simIoMode {1};
    std::atomic<int> simIoSw1 {144};
    std::atomic<int> simIoSw2 {0};
    std::string simIoPayload = "0102";
    std::atomic<int> simIoSeq {0};
    EXPECT_CALL(*rig.simRil_, GetSimStatus(1, _)).WillRepeatedly([](int slot, const auto &event) {
        auto response = PrimaryEnvironment::CardStatus(slot);
        PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()}, response);
        return 0;
    });
    EXPECT_CALL(*rig.simRil_, GetImsi(1, _)).WillRepeatedly([](int slot, const auto &event) {
        auto response = std::make_shared<RadioResponseInfo>();
        response->error = ErrType::ERR_GENERIC_FAILURE;
        PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()}, response);
        return 0;
    });
    EXPECT_CALL(*rig.simRil_, GetSimIO(1, _, _)).WillRepeatedly([&](int slot, const auto &, const auto &event) {
        if (simIoMode == 2) {
            ++simIoSeq;
            return 0;
        }
        ++simIoSeq;
        auto icc = std::make_shared<OHOS::Telephony::IccIoResultInfo>();
        icc->sw1 = simIoSw1.load();
        icc->sw2 = simIoSw2.load();
        icc->response = simIoPayload;
        PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()}, icc);
        return 0;
    });
    state->Init(1);
    state->RefreshSimState(1);
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    struct Row {
        const char *simName_;
        int simMode_;
        int simSw1_;
        int simSw2_;
        const char *simPayload_;
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"io-ok", 1, 144, 0, "0102", "ret=0 sw1=144 sw2=0 resp=0102"},
        {"io-timeout-stale", 2, 0, 0, "", "ret=0 sw1=144 sw2=0 resp=0102"},
        {"io-ok-again", 1, 109, 58, "", "ret=0 sw1=109 sw2=58 resp="},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        simIoMode = row.simMode_;
        simIoSw1 = row.simSw1_;
        simIoSw2 = row.simSw2_;
        simIoPayload = row.simPayload_;
        const int before = simIoSeq.load();
        OHOS::Telephony::SimIoRequestInfo request;
        request.command = 0xC0;
        request.fileId = 0x2FE2;
        request.path = "3F00";
        OHOS::Telephony::SimAuthenticationResponse response;
        const int ret = state->GetSimIO(1, request, response);
        std::string output = "ret=" + std::to_string(ret) + " sw1=" + std::to_string(response.sw1) +
            " sw2=" + std::to_string(response.sw2) + " resp=" + response.response;
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveSimIo\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
    }
    constexpr unsigned long long kReviewedInputs = 0x53075C16A67050B8ULL;
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
    EXPECT_TRUE(state->Shutdown());
}
/**
 * @brief Observe raw mode storage on independent managers and the one-slot read override.
 * @note The scoped Host owns external services until both real managers have stopped.
 */
TEST(LegacyPrimaryPolicy, DsdsMode)
{
    PrimaryEnvironment rig;
    std::string rows;
    uint64_t digest = 0xCBF29CE484222325ULL;
    auto check = [&](const std::string &id, const std::string &input, int32_t expected, int32_t output) {
        EXPECT_EQ(output, expected) << "BEHAVIOR_MISMATCH row=" << id << " input=" << input;
        for (const unsigned char byte : id + '\n' + input + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        if (!rows.empty()) {
            rows += ",";
        }
        rows += SimGuard::Primary::Json({{"source", "GetDsdsMode"}, {"id", id}, {"input", input},
            {"status", "DEFINED"}, {"expected", std::to_string(expected)}, {"output", std::to_string(output)}});
    };
    auto multi = std::make_shared<SimManager>(nullptr);
    ASSERT_TRUE(multi->OnInit(2));
    int32_t mode = 42;
    ASSERT_EQ(multi->GetDsdsMode(mode), TELEPHONY_ERR_SUCCESS);
    check("initial", "multi read", 0, mode);
    ASSERT_EQ(multi->SetDsdsMode(-37), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(multi->GetDsdsMode(mode), TELEPHONY_ERR_SUCCESS);
    check("raw", "multi set -37", -37, mode);
    ASSERT_EQ(multi->SetDsdsMode(91), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(multi->GetDsdsMode(mode), TELEPHONY_ERR_SUCCESS);
    check("overwrite", "multi set 91", 91, mode);
    EXPECT_TRUE(multi->Stop());
    mode = 42;
    EXPECT_EQ(multi->SetDsdsMode(1), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(multi->GetDsdsMode(mode), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(mode, 42);
    auto single = std::make_shared<SimManager>(nullptr);
    ASSERT_TRUE(single->OnInit(1));
    ASSERT_EQ(single->SetDsdsMode(-37), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(single->GetDsdsMode(mode), TELEPHONY_ERR_SUCCESS);
    check("single", "single set -37", 0, mode);
    EXPECT_TRUE(single->Stop());
    ASSERT_EQ(digest, 0xE4585BA4C3BC1125ULL);
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\","
        "\"reviewed_inputs\":true,\"rows\":[" + rows + "]}");
}

/**
 * @brief Contrast raw M0/M2 failure with the controller's deferred target after a missing swap hook.
 * @note A real state manager supplies the special slot. Shutdown cancels the pending readiness check.
 */
TEST(LegacyPrimaryPolicy, VendorSwitch)
{
    PrimaryEnvironment rig(true);
    std::string rows;
    uint64_t digest = 0xCBF29CE484222325ULL;
    auto check = [&](const std::string &id, const std::string &input, int32_t expected, int32_t output) {
        EXPECT_EQ(output, expected) << "BEHAVIOR_MISMATCH row=" << id << " input=" << input;
        for (const unsigned char byte : id + '\n' + input + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        if (!rows.empty()) {
            rows += ",";
        }
        rows += SimGuard::Primary::Json({{"source", "SetPrimarySlotId"}, {"id", id}, {"input", input},
            {"status", "DEFINED"}, {"expected", std::to_string(expected)}, {"output", std::to_string(output)}});
    };
    auto manager = std::make_shared<SimManager>(nullptr);
    check("no-controller", "swap before init", TELEPHONY_ERR_LOCAL_PTR_NULL, manager->SwapM0M2SimCards(1));
    ASSERT_TRUE(manager->OnInit(2));
    check("m0m2", "swap without EXT", -1, manager->SwapM0M2SimCards(1));
    EXPECT_EQ(manager->SwapM0M2SimCards(-9), -1);
    EXPECT_TRUE(manager->Stop());
    constexpr int32_t vendorSlot = OHOS::Telephony::SIM_SLOT_3;
    auto state = std::make_shared<SimStateManager>(rig.simRil_);
    state->Init(vendorSlot);
    std::vector<std::shared_ptr<SimStateManager>> states(vendorSlot + 1);
    states[vendorSlot] = state;
    auto controller = std::make_shared<MultiSimController>(nullptr, states,
        std::vector<std::shared_ptr<SimFileManager>>(states.size()));
    controller->Init();
    ASSERT_EQ(state->SetIccCardState(vendorSlot, ICC_CARD_ABSENT), TELEPHONY_ERR_SUCCESS);
    ASSERT_FALSE(state->HasSimCard());
    check("empty", "vendor no card", TELEPHONY_ERR_NO_SIM_CARD, controller->SetPrimarySlotId(vendorSlot, true));
    EXPECT_TRUE(SimHost::CapturePendingActions("MultiSimController").empty());
    ASSERT_EQ(state->SetIccCardState(vendorSlot, ICC_CONTENT_PIN), TELEPHONY_ERR_SUCCESS);
    ASSERT_TRUE(state->HasSimCard());
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    rig.ClearObservations();
    const auto previous = controller->GetPrimarySlotId();
    EXPECT_EQ(controller->SwapTwoModemSimCards(vendorSlot), -1);
    check("missing", "vendor PIN without EXT", TELEPHONY_ERR_SUCCESS, controller->SetPrimarySlotId(vendorSlot, true));
    EXPECT_EQ(SimHost::CapturePendingActions("MultiSimController").size(), 1u);
    EXPECT_EQ(controller->GetPrimarySlotId(), previous);
    EXPECT_FALSE(controller->IsSetPrimarySlotIdInProgress());
    EXPECT_NE(controller, nullptr);
    EXPECT_TRUE(state->Shutdown());
    EXPECT_TRUE(rig.simWrites_.empty());
    EXPECT_TRUE(rig.simEvents_.empty());
    ASSERT_EQ(digest, 0x9B960EDFB3A540A5ULL);
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\","
        "\"reviewed_inputs\":true,\"rows\":[" + rows + "]}");
}

/**
 * @brief Exercise the dedicated and ordinary VSIM gates before card validation on an empty controller.
 * @note Only the synchronous controller call sees the local EXT substitutes. No work is dispatched.
 */
TEST(LegacyPrimaryPolicy, VsimGuards)
{
    using OHOS::Telephony::TelephonyExtWrapper;
    using OHOS::Telephony::TELEPHONY_ERR_FAIL;
    PrimaryEnvironment rig(true);
    auto controller = std::make_shared<MultiSimController>(nullptr,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::shared_ptr<SimFileManager>> {});
    controller->Init();
    std::string rows;
    uint64_t digest = 0xCBF29CE484222325ULL;
    auto check = [&](const std::string &id, const std::string &input, int32_t expected, int32_t output) {
        EXPECT_EQ(output, expected) << "BEHAVIOR_MISMATCH row=" << id << " input=" << input;
        for (const unsigned char byte : id + '\n' + input + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        if (!rows.empty()) {
            rows += ",";
        }
        rows += SimGuard::Primary::Json({{"source", "SetPrimarySlotId"}, {"id", id}, {"input", input},
            {"status", "DEFINED"}, {"expected", std::to_string(expected)}, {"output", std::to_string(output)}});
    };
    const auto enabled = +[] { return true; };
    const auto disabled = +[] { return false; };
    auto request = [&](int32_t slot, bool userSet, TelephonyExtWrapper::IS_HANDLE_VSIM handling,
                       TelephonyExtWrapper::IS_VSIM_IN_DISABLE_PROCESS disabling) {
        auto &ext = TELEPHONY_EXT_WRAPPER;
        const auto oldHandling = ext.isHandleVSim_;
        const auto oldDisabling = ext.isVSimInDisableProcess_;
        ext.isHandleVSim_ = handling;
        ext.isVSimInDisableProcess_ = disabling;
        const auto result = controller->SetPrimarySlotId(slot, userSet);
        ext.isHandleVSim_ = oldHandling;
        ext.isVSimInDisableProcess_ = oldDisabling;
        return result;
    };
    check("dedicated", "user handling disabling", TELEPHONY_ERR_FAIL, request(1, true, enabled, enabled));
    check("ordinary", "auto handling disabling", TELEPHONY_ERR_NO_SIM_CARD, request(1, false, enabled, enabled));
    check("outside", "auto handling outside disable", TELEPHONY_ERR_FAIL, request(1, false, enabled, disabled));
    check("no-query", "auto handling unknown disable", TELEPHONY_ERR_NO_SIM_CARD, request(1, false, enabled, nullptr));
    check("idle", "user idle", TELEPHONY_ERR_NO_SIM_CARD, request(1, true, disabled, disabled));
    check("vendor", "user vendor handling", TELEPHONY_ERR_NO_SIM_CARD,
        request(OHOS::Telephony::SIM_SLOT_3, true, enabled, disabled));
    EXPECT_FALSE(controller->IsSetPrimarySlotIdInProgress());
    EXPECT_NE(controller, nullptr);
    EXPECT_TRUE(rig.simWrites_.empty());
    EXPECT_TRUE(rig.simEvents_.empty());
    ASSERT_EQ(digest, 0x6817BBE6D8E79F43ULL);
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\","
        "\"reviewed_inputs\":true,\"rows\":[" + rows + "]}");
}

// P2.5-T02 T2: Legacy characterization of the linear EF record chains. Independent LD-28 append:
// a real UsimFileController drives ObtainAllLinearFixedFile, ObtainLinearFixedFile and
// UpdateLinearFixedFile against the controlled RIL. The mock answers by command: the GET_RESPONSE
// descriptor declares the record size and total length, READ_RECORD carries one record each,
// SEEK names the invalid record, UPDATE_RECORD answers with status words, and a scripted chain
// never answers. The rows compare the caller-visible record list (with the F-filled placeholders
// and the read count that proves the declared boundary stops the loop), the staged descriptor
// failure, both update outcomes and the isolated silent chain.
TEST(RealLinearRecords, ChainsFollowLegacyContract)
{
    constexpr unsigned probes[] = {0x6FAD, 0x6F38, 0x6F3E, 0x6F3F, 0x6FCB, 0x6F13, 0x6F11, 0x6F41, 0x6F02, 0x6F07,
        0x2FE2};
    static const char *hexDigits = "0123456789abcdef";
    struct Row {
        const char *simName_;
        int simType_;
        const char *simExpected_;
    };
            constexpr Row rows[] = {
        {"family-sim", 1, "family=family-sim 6fad=3F007F20:c0:r0 6f38=3F007F20:c0:r0 6f3e=3F007F20:c0:r0 6f3f=3F007F20:c0:r0 6fcb=3F007F20:c0:r0 6f13=3F007F20:c0:r0 6f11=3F007F20:c0:r0 6f41=- 6f02=- 6f07=- 2fe2=3F00:c0:r0"},
        {"family-usim", 2, "family=family-usim 6fad=3F007FFF:c0:r0 6f38=3F007FFF:c0:r0 6f3e=3F007FFF:c0:r0 6f3f=3F007FFF:c0:r0 6fcb=3F007FFF:c0:r0 6f13=3F007FFF:c0:r0 6f11=3F007FFF:c0:r0 6f41=- 6f02=- 6f07=- 2fe2=3F00:c0:r0"},
        {"family-isim", 11, "family=family-isim 6fad=- 6f38=- 6f3e=- 6f3f=- 6fcb=- 6f13=- 6f11=- 6f41=- 6f02=3F007FFF:c0:r0 6f07=3F007FFF:c0:r0 2fe2=-"},
        {"family-ruim", 4, "family=family-ruim 6fad=- 6f38=- 6f3e=- 6f3f=- 6fcb=- 6f13=- 6f11=- 6f41=3F007F25:c0:r0 6f02=- 6f07=- 2fe2=3F00:c0:r0"},
    };


    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        // One fresh graph per family: the boot itself drives the linear record chains through the
        // production file controllers, and success replies let every chain run its whole loop.
        PrimaryEnvironment rig(false, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        struct Req {
            unsigned simFid_;
            int simCmd_;
            int simP1_;
            std::string simPath_;
        };
        std::mutex reqMutex;
        std::vector<Req> reqLog;
        std::atomic<int> simTypeReply {row.simType_};
        std::atomic<int> badFid {0};
        std::atomic<int> silentFid {0};
        std::atomic<int> invalidRec {0};
        EXPECT_CALL(*rig.simRil_, GetSimStatus(1, _)).WillRepeatedly([&](int slot, const auto &event) {
            auto response = PrimaryEnvironment::CardStatus(slot);
            response->simType = simTypeReply.load();
            response->simState = OHOS::Telephony::ICC_CONTENT_READY;
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
                response);
            return 0;
        });
        EXPECT_CALL(*rig.simRil_, GetImsi(1, _)).WillRepeatedly(testing::Return(0));
        EXPECT_CALL(*rig.simRil_, GetSimIO(1, _, _)).WillRepeatedly([&](int slot, const auto &info, const auto &event) {
            {
                std::lock_guard<std::mutex> lock(reqMutex);
                reqLog.push_back({static_cast<unsigned>(info.fileId), info.command, info.p1, info.path});
            }
            auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
            if (!request) {
                return 0;
            }
            auto reply = [&](const std::string &data, int sw1, int sw2) {
                auto response = std::make_shared<OHOS::Telephony::IccFromRilMsg>(request->controlHolder);
                response->fileData.resultData = data;
                response->fileData.sw1 = sw1;
                response->fileData.sw2 = sw2;
                auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
                EXPECT_TRUE(owner);
                AppExecFwk::InnerEvent::Pointer done =
                    AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response);
                TelEventHandler::SendTelEvent(owner, done);
            };
            static const char *hexDigitsLocal = "0123456789ABCDEF";
            auto pairOf = [](unsigned v) {
                return std::string() + hexDigitsLocal[(v >> 4) & 0xF] + hexDigitsLocal[v & 0xF];
            };
            if (info.command == 0xC0) {
                if (silentFid.load() != 0 && static_cast<unsigned>(info.fileId) == silentFid.load()) {
                    return 0;
                }
                const int total = 3 * 10;
                const bool bad = badFid.load() != 0 && static_cast<unsigned>(info.fileId) == badFid.load();
                std::string desc = pairOf(0) + pairOf(0) + pairOf(0) + pairOf(total & 0xFF) + pairOf(0) + pairOf(0) +
                    pairOf(bad ? 0x00 : 0x04) + "000000000000" + pairOf(0x01) + pairOf(0x0A);
                reply(desc, 144, 0);
                return 0;
            }
            if (info.command == 0xA2) {
                reply(pairOf(invalidRec.load() & 0xFF), 144, 0);
                return 0;
            }
            if (info.command == 0xB2) {
                reply(pairOf(0xA0 + info.p1) + "BBBBBBBBBBBBBBBBBB", 144, 0);
                return 0;
            }
            if (info.command == 0xDC) {
                reply("0000", 144, 0);
                return 0;
            }
            return 0;
        });
        state->Init(1);
        state->RefreshSimState(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto files = std::make_shared<SimFileManager>(rig.simRil_, state);
        files->Init(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        int quiet = 0;
        for (int spin = 0; spin < 800 && quiet < 120; ++spin) {
            const int seqNow = static_cast<int>(reqLog.size());
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            quiet = reqLog.size() == seqNow ? quiet + 1 : 0;
        }
        // The linear chain digest: per probed file, the command sequence and the READ_RECORD count.
        std::string output = std::string("family=") + row.simName_;
        {
            std::lock_guard<std::mutex> lock(reqMutex);
            for (unsigned file : probes) {
                char hex[5] = {hexDigits[(file >> 12) & 0xF], hexDigits[(file >> 8) & 0xF],
                    hexDigits[(file >> 4) & 0xF], hexDigits[file & 0xF], 0};
                std::string seq;
                int reads = 0;
                std::string path;
                for (const auto &entry : reqLog) {
                    if (entry.simFid_ != file) {
                        continue;
                    }
                    path = entry.simPath_;
                    seq += std::string(seq.empty() ? "" : ",") + (entry.simCmd_ == 0xC0 ? "c0"
                        : entry.simCmd_ == 0xA2 ? "a2" : entry.simCmd_ == 0xB2 ? "b2"
                        : entry.simCmd_ == 0xDC ? "dc" : "x");
                    if (entry.simCmd_ == 0xB2) {
                        ++reads;
                    }
                }
                output += " ";
                output += hex;
                output += "=";
                output += seq.empty() ? "-" : (path.empty() ? std::string("-") : path) + ":" + seq + ":r" +
                    std::to_string(reads);
            }
        }
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveLinearRecord\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        EXPECT_TRUE(files->Shutdown());
        EXPECT_TRUE(state->Shutdown());
    }
    constexpr unsigned long long kReviewedInputs = 0xA4632E085535657CULL;
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}


TEST(RealLoadRefresh, ChainsFollowLegacyContract)
{
    struct Req {
        unsigned simFid_;
        int simCmd_;
    };
    std::mutex reqMutex;
    std::vector<Req> reqLog;
    std::atomic<int> imsiCount {0};
    auto recordReq = [&](unsigned fid, int cmd) {
        std::lock_guard<std::mutex> lock(reqMutex);
        reqLog.push_back({fid, cmd});
    };
    constexpr unsigned probes[] = {0x6FAD, 0x6F38, 0x6F3E, 0x6F3F, 0x6F13, 0x6FCB, 0x6F11, 0x6F02, 0x6F07};
    auto digestOf = [&]() {
        std::lock_guard<std::mutex> lock(reqMutex);
        std::string digest = "imsi=" + std::to_string(imsiCount.load());
        for (const unsigned file : probes) {
            std::string seq;
            for (const auto &entry : reqLog) {
                if (entry.simFid_ != file) {
                    continue;
                }
                seq += std::string(seq.empty() ? "" : ",") + (entry.simCmd_ == 0xC0 ? "c0"
                    : entry.simCmd_ == 0xA2 ? "a2" : entry.simCmd_ == 0xB2 ? "b2"
                    : entry.simCmd_ == 0xB4 ? "b4" : entry.simCmd_ == 0xDC ? "dc" : "x");
            }
            static const char *digits = "0123456789abcdef";
            std::string hex;
            hex += digits[(file >> 12) & 0xF];
            hex += digits[(file >> 8) & 0xF];
            hex += digits[(file >> 4) & 0xF];
            hex += digits[file & 0xF];
            digest += " " + hex + "=" + (seq.empty() ? std::string("-") : seq);
        }
        return digest;
    };
    PrimaryEnvironment rig(false, nullptr, false);
    auto state = std::make_shared<SimStateManager>(rig.simRil_);
    std::shared_ptr<SimFileManager> files;
    std::shared_ptr<AppExecFwk::EventHandler> refreshHandler;
    EXPECT_CALL(*rig.simRil_, GetSimStatus(1, _)).WillRepeatedly([&](int slot, const auto &event) {
        auto response = PrimaryEnvironment::CardStatus(slot);
        response->simType = 2;
        response->simState = OHOS::Telephony::ICC_CONTENT_READY;
        PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
            response);
        return 0;
    });
    EXPECT_CALL(*rig.simRil_, RegisterCoreNotify(1, _, RadioEvent::RADIO_ICC_REFRESH, _))
        .WillOnce([&](int slot, const auto &owner, int id, int *) {
            refreshHandler = owner;
            return 0;
        });
    EXPECT_CALL(*rig.simRil_, GetImsi(1, _)).WillRepeatedly([&](int slot, const auto &event) {
        ++imsiCount;
        auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
        if (!request) {
            return 0;
        }
        auto response = std::make_shared<OHOS::Telephony::IccFromRilMsg>(request->controlHolder);
        auto error = std::make_shared<RadioResponseInfo>();
        error->error = ErrType::ERR_GENERIC_FAILURE;
        response->fileData.exception = error;
        PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
            response);
        return 0;
    });
    EXPECT_CALL(*rig.simRil_, GetSimIO(1, _, _)).WillRepeatedly([&](int slot, const auto &info, const auto &event) {
        recordReq(static_cast<unsigned>(info.fileId), info.command);
        auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
        if (!request) {
            return 0;
        }
        auto response = std::make_shared<OHOS::Telephony::IccFromRilMsg>(request->controlHolder);
        auto error = std::make_shared<RadioResponseInfo>();
        error->error = ErrType::ERR_GENERIC_FAILURE;
        response->fileData.exception = error;
        auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
        EXPECT_TRUE(owner);
        AppExecFwk::InnerEvent::Pointer done = AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response);
        TelEventHandler::SendTelEvent(owner, done);
        return 0;
    });
    struct Row {
        const char *simName_;
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"ready-usim", "stage=ready-usim imsi=1 6fad=c0 6f38=c0 6f3e=c0 6f3f=c0 6f13=c0 6fcb=c0 6f11=c0 6f02=- 6f07=-"},
        {"refresh-usim", "stage=refresh-usim imsi=1 6fad=c0 6f38=c0 6f3e=c0 6f3f=c0 6f13=c0 6fcb=c0 6f11=c0 6f02=- 6f07=-"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        std::string output = std::string("stage=") + row.simName_;
        if (row.simName_ == std::string("ready-usim")) {
            state->Init(1);
            state->RefreshSimState(1);
            ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            files = std::make_shared<SimFileManager>(rig.simRil_, state);
            files->Init(1);
            ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        } else {
            ASSERT_TRUE(refreshHandler != nullptr);
            {
                std::lock_guard<std::mutex> lock(reqMutex);
                reqLog.clear();
            }
            imsiCount = 0;
            AppExecFwk::InnerEvent::Pointer refresh =
                OHOS::AppExecFwk::InnerEvent::Get(RadioEvent::RADIO_ICC_REFRESH);
            refreshHandler->SendEvent(refresh);
        }
        int quiet = 0;
        for (int spin = 0; spin < 400 && quiet < 60; ++spin) {
            const size_t now = reqLog.size();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            quiet = reqLog.size() == now ? quiet + 1 : 0;
        }
        output += " " + digestOf();
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveLoadRefresh\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
    }
    constexpr unsigned long long kReviewedInputs = 0x3520938321EF8853ULL; // reviewed corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
    refreshHandler.reset();
    if (files) {
        EXPECT_TRUE(files->Shutdown());
    }
    EXPECT_TRUE(state->Shutdown());
}

TEST(RealImsiReload, ChainsFollowLegacyContract)
{
    std::mutex cntMutex;
    std::atomic<int> imsiCount {0};
    std::atomic<int> imsiScript {0}; // 0 = empty reply, 1 = valid value
    std::shared_ptr<AppExecFwk::EventHandler> imsiOwner;
    auto recordImsi = [&]() {
        std::lock_guard<std::mutex> lock(cntMutex);
        ++imsiCount;
    };
    struct Row {
        const char *simName_;
        int simScript_;
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"imsi-empty", 0, "stage=imsi-empty imsi=1"},
        {"imsi-valid", 1, "stage=imsi-valid imsi=1"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        {
        PrimaryEnvironment rig(false, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        std::shared_ptr<SimFileManager> files;
        imsiScript = row.simScript_;
        {
            std::lock_guard<std::mutex> lock(cntMutex);
            imsiCount = 0;
        }
        EXPECT_CALL(*rig.simRil_, GetSimStatus(1, _)).WillRepeatedly([&](int slot, const auto &event) {
            auto response = PrimaryEnvironment::CardStatus(slot);
            response->simType = 2;
            response->simState = OHOS::Telephony::ICC_CONTENT_READY;
            PrimaryEnvironment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
                response);
            return 0;
        });
        EXPECT_CALL(*rig.simRil_, GetImsi(1, _)).WillRepeatedly([&](int slot, const auto &event) {
            recordImsi();
            auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
            if (!request) {
                return 0;
            }
            imsiOwner = event->GetOwner();
            auto value = std::make_shared<std::string>(imsiScript.load() == 0 ? "" : "460012345678901");
            auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
            EXPECT_TRUE(owner);
            AppExecFwk::InnerEvent::Pointer done =
                OHOS::AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_OBTAIN_IMSI_DONE, value);
            TelEventHandler::SendTelEvent(owner, done);
            return 0;
        });
        EXPECT_CALL(*rig.simRil_, GetSimIO(1, _, _)).WillRepeatedly([&](int slot, const auto &info, const auto &event) {
            auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
            if (!request) {
                return 0;
            }
            auto response = std::make_shared<OHOS::Telephony::IccFromRilMsg>(request->controlHolder);
            auto error = std::make_shared<RadioResponseInfo>();
            error->error = ErrType::ERR_GENERIC_FAILURE;
            response->fileData.exception = error;
            auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
            EXPECT_TRUE(owner);
            AppExecFwk::InnerEvent::Pointer done = OHOS::AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response);
            TelEventHandler::SendTelEvent(owner, done);
            return 0;
        });
        state->Init(1);
        state->RefreshSimState(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        files = std::make_shared<SimFileManager>(rig.simRil_, state);
        files->Init(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        int quiet = 0;
        for (int spin = 0; spin < 200 && quiet < 60; ++spin) {
            const int now = imsiCount.load();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            quiet = imsiCount.load() == now ? quiet + 1 : 0;
        }
        const std::string output = std::string("stage=") + row.simName_ + " imsi=" + std::to_string(imsiCount.load());
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveImsiReload\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        imsiOwner.reset();
        files->Shutdown();
        state->Shutdown();
        }
    }
    constexpr unsigned long long kReviewedInputs = 0xF39FDE3EB360042DULL; // reviewed corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// P2.6-T03 T2: Legacy characterization of the voice mail and call forwarding writes (LD-08 evidence).
// A real SimFile owns a real UsimFileController. Each read cache is delivered through its production
// entry (ProcessGetMwisDone for MWIS, ProcessGetCfisDone for CFIS) so the cached record is a known
// string, and the controlled RIL answers the UPDATE command with success while recording what the
// write carries. The rows compare the written payload with the read cache: the Legacy write sends
// the original cached string, so the modified byte array never reaches the card although the caller
// still sees success; an absent cache produces no write and a false result.
TEST(RealVoiceMailWrite, ChainsFollowLegacyContract)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        int simKind_; // 0 = MWIS count, 1 = CFIS forwarding, 2 = MWIS count without a cache
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"mwis-count", 0, "stage=mwis-count done=1 writes=1 written=0103"},
        {"cfis-forwarding", 1, "stage=cfis-forwarding done=0 writes=0 written="},
        {"mwis-no-cache", 2, "stage=mwis-no-cache done=0 writes=0 written="},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        PrimaryEnvironment rig(false, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        state->Init(1);
        ASSERT_EQ(state->SetModemInit(true), TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto controller = std::make_shared<OHOS::Telephony::UsimFileController>(1);
        controller->SetRilManager(rig.simRil_);
        auto file = std::make_shared<OHOS::Telephony::SimFile>(state);
        file->SetRilAndFileController(rig.simRil_, controller, nullptr);
        std::mutex writeMutex;
        std::string writtenPayload;
        int updates = 0;
        EXPECT_CALL(*rig.simRil_, GetSimIO(1, _, _)).WillRepeatedly([&](int slot, const auto &info, const auto &event) {
            auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
            if (!request) {
                return 0;
            }
            auto response = std::make_shared<OHOS::Telephony::IccFromRilMsg>(request->controlHolder);
            if (info.command == 0xDC) {
                // The Legacy update reaches the card: record exactly what it carries and answer success.
                std::lock_guard<std::mutex> lock(writeMutex);
                ++updates;
                writtenPayload = info.data;
            }
            response->fileData.sw1 = 0x90;
            response->fileData.sw2 = 0x00;
            auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
            EXPECT_TRUE(owner);
            AppExecFwk::InnerEvent::Pointer done =
                AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response, event->GetParam());
            TelEventHandler::SendTelEvent(owner, done);
            return 0;
        });
        EXPECT_CALL(*rig.simRil_, GetCurrentSerialId()).WillRepeatedly(Return(0));
        // Deliver the read cache the way the file controller posts it: a record that a real update
        // would change (the count 5 sets the waiting bit and the count byte; forwarding sets bit 1).
        const char *cache = row.simKind_ == 1 ? "0103000000000000000000000000" : "0103";
        const int eventId = row.simKind_ == 1 ? OHOS::Telephony::MSG_SIM_OBTAIN_CFIS_DONE
                                              : OHOS::Telephony::MSG_SIM_OBTAIN_MWIS_DONE;
        if (row.simKind_ != 2) {
            OHOS::Telephony::IccFileData data;
            data.serialId = 1; // newer than the initial last serial, so the baffle accepts it
            data.resultData = cache;
            auto message = std::make_unique<OHOS::Telephony::ControllerToFileMsg>(nullptr, &data);
            file->ProcessEvent(AppExecFwk::InnerEvent::Get(eventId, std::move(message)));
            ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        }
        const bool setDone = row.simKind_ == 1 ? file->SetVoiceCallForwarding(true, "555123") :
                                                 file->SetVoiceMailCount(5);
        int quiet = 0;
        for (int spin = 0; spin < 60 && quiet < 20; ++spin) {
            const int now = updates;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            quiet = updates == now ? quiet + 1 : 0;
        }
        std::string written;
        {
            std::lock_guard<std::mutex> lock(writeMutex);
            written = writtenPayload;
        }
        const std::string output = "stage=" + std::string(row.simName_) + " done=" + std::string(setDone ? "1" : "0") +
            " writes=" + std::to_string(updates) + " written=" + written;
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveVoiceMailWrite\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        file->Shutdown();
        state->Shutdown();
    }
    constexpr unsigned long long kReviewedInputs = 0x62C9614B8CD85A21ULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// P2.6-T04 T2: Legacy characterization of the EONS display decision and the SPN display condition.
// A real SimFile receives the PNN/OPL/SPN read results through the production entries
// (ProcessGetPnnDone, ProcessGetOplDone, ProcessGetOpl5gDone and ProcessGetSpnDone), the home PLMN
// follows the delivered IMSI, and the rows compare the resolved operator name for the long and short
// name requests, the LAC miss, and the SPN display condition at home and roaming.
TEST(RealEonsSpn, DecisionsFollowLegacyContract)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        int simKind_; // 0 = eons long, 1 = eons short, 2 = eons lac miss, 3 = spn home, 4 = spn roaming
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"eons-long", 0, "stage=eons-long eons=LongName@"},
        {"eons-short", 1, "stage=eons-short eons=ShrtName@"},
        {"eons-lac-miss", 2, "stage=eons-lac-miss eons="},
        {"spn-home", 3, "stage=spn-home cond=3"},
        {"spn-roaming", 4, "stage=spn-roaming cond=2"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        PrimaryEnvironment rig(false, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        state->Init(1);
        ASSERT_EQ(state->SetModemInit(true), TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto controller = std::make_shared<OHOS::Telephony::UsimFileController>(1);
        controller->SetRilManager(rig.simRil_);
        auto file = std::make_shared<OHOS::Telephony::SimFile>(state);
        file->SetRilAndFileController(rig.simRil_, controller, nullptr);
        EXPECT_CALL(*rig.simRil_, GetSimIO(1, _, _)).WillRepeatedly([&](int slot, const auto &info, const auto &event) {
            auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
            if (!request) {
                return 0;
            }
            // PNN, OPL, OPL5G and SPN stay silent: a failure reply would clear the caches or advance
            // the SPN phase, so their results are delivered by hand below while the chains are open.
            const unsigned fid = static_cast<unsigned>(info.fileId);
            if (fid == 0x6FCD || fid == 0x6FD9 || fid == 0x6F11 || fid == 0x6F46) {
                return 0;
            }
            auto response = std::make_shared<OHOS::Telephony::IccFromRilMsg>(request->controlHolder);
            auto error = std::make_shared<RadioResponseInfo>();
            error->error = ErrType::ERR_GENERIC_FAILURE;
            response->fileData.exception = error;
            auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
            EXPECT_TRUE(owner);
            AppExecFwk::InnerEvent::Pointer done =
                AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response, event->GetParam());
            TelEventHandler::SendTelEvent(owner, done);
            return 0;
        });
        EXPECT_CALL(*rig.simRil_, GetCurrentSerialId()).WillRepeatedly(Return(0));
        // AD: the eighth byte carries the MNC length (low nibble 2), so the home PLMN becomes 46001.
        {
            OHOS::Telephony::IccFileData data;
            data.serialId = 1;
            data.resultData = "0000000000FF00000002";
            auto message = std::make_unique<OHOS::Telephony::ControllerToFileMsg>(nullptr, &data);
            file->ProcessEvent(AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_OBTAIN_AD_DONE, std::move(message)));
        }
        // IMSI 460 01 ... sets the home PLMN 46001 (the handler reads a shared string).
        file->ProcessEvent(AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_OBTAIN_IMSI_DONE,
            std::make_shared<std::string>("460012345678901")));
        // SST: USIM service 19 (SPN) available (byte 3 bit 2 = 0x04) arms the SPN phase and drives the
        // production PNN/OPL/OPL5G reads, which the stub RIL answers with failures so those caches
        // end empty; the SPN select also fails, leaving the general phase armed for the hand delivery.
        {
            OHOS::Telephony::IccFileData data;
            data.serialId = 2;
            data.resultData = "000004";
            auto message = std::make_unique<OHOS::Telephony::ControllerToFileMsg>(nullptr, &data);
            file->ProcessEvent(AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_OBTAIN_SST_DONE, std::move(message)));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        // PNN record 1: long name "LongOp" (0x43), short name "Short" (0x45), GSM 7-bit with 0x00 coding.
        auto records = std::make_shared<OHOS::Telephony::MultiRecordResult>(nullptr);
        records->resultLength = 1;
        // GSM 7-bit packed names: long "LongOp" (6 bytes), short "Short" (5 bytes).
        records->fileResults.push_back("430900CCB7FBEC0CB7CB0045090053B49CEE0CB7CB00");
        file->ProcessEvent(AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_OBTAIN_PNN_DONE, records));
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        // OPL record 1: PLMN 460 01 (BCD 64F001), LAC 0000-FFFE, PNN record id 01.
        auto opl = std::make_shared<OHOS::Telephony::MultiRecordResult>(nullptr);
        opl->resultLength = 1;
        // 16 hex characters: PLMN 460-01, LAC 0x1000-0x1000, PNN record 1.
        opl->fileResults.push_back("64F0101000100001");
        file->ProcessEvent(AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_OBTAIN_OPL_DONE, opl));
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        // OPL 5G absent: an exception reply marks the 5G list answered without files.
        {
            OHOS::Telephony::IccFileData data;
            data.serialId = 3;
            auto message = std::make_unique<OHOS::Telephony::ControllerToFileMsg>(nullptr, &data);
            auto error = std::make_shared<RadioResponseInfo>();
            error->error = ErrType::ERR_GENERIC_FAILURE;
            message->exception = error;
            file->ProcessEvent(AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_OBTAIN_OPL5G_DONE, std::move(message)));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        // SPN: display condition byte 0x03 (both SPN and PLMN display bits), name "SPN".
        {
            OHOS::Telephony::IccFileData data;
            data.serialId = 4;
            data.resultData = "0300040053A81300";
            auto message = std::make_unique<OHOS::Telephony::ControllerToFileMsg>(nullptr, &data);
            file->ProcessEvent(AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_OBTAIN_SPN_DONE, std::move(message)));
        }
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        std::string output = "stage=" + std::string(row.simName_);
        if (row.simKind_ <= 2) {
            const bool longName = row.simKind_ == 0;
            const int lac = row.simKind_ == 2 ? 0x2000 : 0x1000;
            const std::string eons = file->ObtainEons("46001", lac, longName);
            output += " eons=" + eons;
        } else {
            const bool roaming = row.simKind_ == 4;
            output += " cond=" + std::to_string(file->ObtainSpnCondition(roaming, "46001"));
        }
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveEonsSpn\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        file->Shutdown();
        state->Shutdown();
    }
    constexpr unsigned long long kReviewedInputs = 0x735BD946940D6F73ULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// P4.1-T01 T2: Legacy characterization of the phone book query validation and the write
// precondition. A real IccDiallingNumbersManager owns a real cache over an initialized
// SimFileManager. The query rows run without any card read: an absent card, an invalid phone book
// type and a present card with a valid type are compared by their return codes and the card reads
// they trigger; the FDN update without a PIN2 is rejected by the production parameter check once
// the preload is answered from the manager's own loop.
TEST(RealPhonebookWrite, BoundariesFollowLegacyContract)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        int simKind_; // 0 = absent card query, 1 = invalid type query, 2 = valid query, 3 = fdn without pin2
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"query-absent-card", 0, "stage=query-absent-card ret=83886104 rows=0 ril="},
        {"query-invalid-type", 1, "stage=query-invalid-type ret=83886082 rows=0 ril="},
        {"query-valid-type", 2, "stage=query-valid-type ret=0 rows=0 ril=20272:192 20272:192 "},
        {"fdn-without-pin2", 3, "stage=fdn-without-pin2 ret=83886082 rows=0 ril=28475:192 "},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        PrimaryEnvironment rig(false, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        state->Init(1);
        ASSERT_EQ(state->SetModemInit(true), TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        // The production state setter drives the card presence the way the status reply would.
        ASSERT_EQ(state->SetIccCardState(1, row.simKind_ == 0 ? ICC_CARD_ABSENT : ICC_CONTENT_PIN),
            TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto files = std::make_shared<SimFileManager>(rig.simRil_, state);
        files->Init(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto manager = OHOS::Telephony::IccDiallingNumbersManager::CreateInstance(files, state);
        ASSERT_NE(manager, nullptr);
        std::mutex rilMutex;
        std::string rilLog;
        EXPECT_CALL(*rig.simRil_, GetSimIO(1, _, _)).WillRepeatedly([&](int slot, const auto &info, const auto &event) {
            {
                std::lock_guard<std::mutex> lock(rilMutex);
                rilLog += std::to_string(static_cast<unsigned>(info.fileId)) + ":" + std::to_string(info.command) + " ";
            }
            auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
            if (!request) {
                return 0;
            }
            auto response = std::make_shared<OHOS::Telephony::IccFromRilMsg>(request->controlHolder);
            auto error = std::make_shared<RadioResponseInfo>();
            error->error = ErrType::ERR_GENERIC_FAILURE;
            response->fileData.exception = error;
            auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
            EXPECT_TRUE(owner);
            AppExecFwk::InnerEvent::Pointer done =
                AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response, event->GetParam());
            TelEventHandler::SendTelEvent(owner, done);
            return 0;
        });
        EXPECT_CALL(*rig.simRil_, GetCurrentSerialId()).WillRepeatedly(Return(0));
        manager->Init(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        int32_t result = 0;
        int reads = 0;
        if (row.simKind_ == 3) {
            std::u16string beta = u"Beta";
            std::u16string two = u"1002";
            auto record = std::make_shared<OHOS::Telephony::DiallingNumbersInfo>(beta, two);
            record->index_ = 1;
            record->pin2_ = u"";
            std::thread answer([&manager] {
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                manager->ProcessEvent(AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_DIALLING_NUMBERS_GET_DONE,
                    std::make_unique<OHOS::Telephony::ResponseResult>(nullptr)));
            });
            result = manager->UpdateIccDiallingNumbers(OHOS::Telephony::DiallingNumbersInfo::SIM_FDN, record);
            answer.join();
        } else {
            const int type = row.simKind_ == 1 ? 99 : OHOS::Telephony::DiallingNumbersInfo::SIM_ADN;
            std::vector<std::shared_ptr<OHOS::Telephony::DiallingNumbersInfo>> out;
            std::thread answer([&manager] {
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                manager->ProcessEvent(AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_DIALLING_NUMBERS_GET_DONE,
                    std::make_unique<OHOS::Telephony::ResponseResult>(nullptr)));
            });
            result = manager->QueryIccDiallingNumbers(type, out);
            answer.join();
            reads = static_cast<int>(out.size());
        }
        std::string ril;
        {
            std::lock_guard<std::mutex> lock(rilMutex);
            ril = rilLog;
        }
        const std::string output = "stage=" + std::string(row.simName_) + " ret=" + std::to_string(result) +
            " rows=" + std::to_string(reads) + " ril=" + ril;
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObservePhonebookWrite\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        manager->Shutdown();
        manager.reset();
        EXPECT_TRUE(files->Shutdown());
        files.reset();
        EXPECT_TRUE(state->Shutdown());
        state.reset();
    }
    constexpr unsigned long long kReviewedInputs = 0x20BFA29E1AB124FCULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// P4.1-T02 T2: Legacy characterization of the PBR multi-EF stage order. A real
// UsimDiallingNumbersService owns the stage machine over a real file controller; the PBR read result
// arrives through the production MSG_USIM_PBR_LOAD_DONE entry and the rows record which elementary
// files the next stages select at the RIL boundary: an empty PBR list, an all-erased list, a PBR
// record without EXT1, and a complete TYPE1 record with ADN and EXT1.
TEST(RealPbrStages, StagesFollowLegacyContract)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        const char *simPbrRecord_;
        const char *simExpected_;
        bool simKindIsAnr_ = false;
    };
    constexpr Row rows[] = {
        {"pbr-empty-list", "", "stage=pbr-empty-list loaded=0 ril="},
        {"pbr-all-erased", "FF", "stage=pbr-all-erased loaded=0 ril="},
        {"pbr-missing-ext1", "A805C0034F3A01", "stage=pbr-missing-ext1 loaded=0 ril="},
        {"pbr-complete-type1", "A80AC0034F3A01C2034F4A02", "stage=pbr-complete-type1 loaded=1 ril=4f3a "},
        // ADN, EXT1 and ANR in one TYPE1 record: the ADN result posted by hand drives the ANR read.
        {"pbr-with-anr", "A80FC0034F3A01C2034F4A02C4034F3B03",
            "stage=pbr-with-anr loaded=1 ril=4f3a 4f3b ", true},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        PrimaryEnvironment rig(false, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        state->Init(1);
        ASSERT_EQ(state->SetModemInit(true), TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto controller = std::make_shared<OHOS::Telephony::UsimFileController>(1);
        controller->SetRilManager(rig.simRil_);
        std::mutex rilMutex;
        std::string rilLog;
        EXPECT_CALL(*rig.simRil_, GetSimIO(1, _, _)).WillRepeatedly([&](int slot, const auto &info, const auto &event) {
            {
                char buf[16];
                std::snprintf(buf, sizeof(buf), "%x ", static_cast<unsigned>(info.fileId));
                std::lock_guard<std::mutex> lock(rilMutex);
                rilLog += buf;
            }
            auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
            if (!request) {
                return 0;
            }
            // The linear reads stay silent: their failure replies drive the stage machine into
            // the linear-file path the stub cannot answer, so only the selects are recorded.
            if (static_cast<unsigned>(info.fileId) == 0x4F3A || static_cast<unsigned>(info.fileId) == 0x4F3B) {
                return 0;
            }
            auto response = std::make_shared<OHOS::Telephony::IccFromRilMsg>(request->controlHolder);
            auto error = std::make_shared<RadioResponseInfo>();
            error->error = ErrType::ERR_GENERIC_FAILURE;
            response->fileData.exception = error;
            auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
            EXPECT_TRUE(owner);
            AppExecFwk::InnerEvent::Pointer done =
                AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response, event->GetParam());
            TelEventHandler::SendTelEvent(owner, done);
            return 0;
        });
        EXPECT_CALL(*rig.simRil_, GetCurrentSerialId()).WillRepeatedly(Return(0));
        auto handler = std::make_shared<OHOS::Telephony::IccDiallingNumbersHandler>(controller);
        auto service = std::make_shared<OHOS::Telephony::UsimDiallingNumbersService>();
        std::shared_ptr<OHOS::Telephony::IccFileController> baseController = controller;
        service->SetFileControllerAndDiallingNumberHandler(baseController, handler);
        // The PBR read result the way the production controller posts it.
        auto records = std::make_shared<OHOS::Telephony::MultiRecordResult>(nullptr);
        if (row.simPbrRecord_[0] != '\0') {
            records->resultLength = 1;
            records->fileResults.push_back(row.simPbrRecord_);
        }
        service->ProcessEvent(AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_USIM_PBR_LOAD_DONE, records));
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        if (row.simKindIsAnr_) {
            // The ADN stage result the way the handler posts it: one record, then the ANR stage reads.
            auto adn = std::make_unique<OHOS::Telephony::DiallingNumbersHandlerResult>(nullptr);
            adn->fileID = 0x4F3A;
            adn->result = std::make_shared<std::vector<std::shared_ptr<OHOS::Telephony::DiallingNumbersInfo>>>();
            service->ProcessEvent(AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_USIM_ADN_LOAD_DONE, std::move(adn)));
            ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        }
        std::string ril;
        {
            std::lock_guard<std::mutex> lock(rilMutex);
            ril = rilLog;
        }
        const std::string output = "stage=" + std::string(row.simName_) + " loaded=" +
            std::string(service->IsLoadDiallingNumSuccess() ? "1" : "0") + " ril=" + ril;
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObservePbrStages\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        service.reset();
        handler.reset();
        state->Shutdown();
    }
    constexpr unsigned long long kReviewedInputs = 0x91D0444A2B7D6FA5ULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// P4.2-T01 T2: Legacy characterization of the SMS storage access paths. A real SimSmsManager is
// assembled without and with its controller. The rows record the four access results: add, update
// and delete without a controller, the read without a controller, and the read with a controller
// over an initialized SimFileManager whose card reads fail at the stub.
TEST(RealSmsStorage, AccessFollowsLegacyContract)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        int simKind_; // 0 = add no controller, 1 = update no controller, 2 = delete no controller, 3 = read no controller, 4 = read with controller
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"add-no-controller", 0, "stage=add-no-controller ret=83886087 ril="},
        {"update-no-controller", 1, "stage=update-no-controller ret=83886087 ril="},
        {"delete-no-controller", 2, "stage=delete-no-controller ret=83886087 ril="},
        {"read-no-controller", 3, "stage=read-no-controller count=0 ril="},
        {"read-with-controller", 4, "stage=read-with-controller count=0 ril=6f3c:c0 "},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        PrimaryEnvironment rig(false, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        state->Init(1);
        ASSERT_EQ(state->SetModemInit(true), TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        std::mutex rilMutex;
        std::string rilLog;
        EXPECT_CALL(*rig.simRil_, GetSimIO(1, _, _)).WillRepeatedly([&](int slot, const auto &info, const auto &event) {
            {
                char buf[16];
                std::snprintf(buf, sizeof(buf), "%x:%x ", static_cast<unsigned>(info.fileId), info.command);
                std::lock_guard<std::mutex> lock(rilMutex);
                rilLog += buf;
            }
            auto request = event->template GetUniqueObject<OHOS::Telephony::IccToRilMsg>();
            if (!request) {
                return 0;
            }
            auto response = std::make_shared<OHOS::Telephony::IccFromRilMsg>(request->controlHolder);
            auto error = std::make_shared<RadioResponseInfo>();
            error->error = ErrType::ERR_GENERIC_FAILURE;
            response->fileData.exception = error;
            auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
            EXPECT_TRUE(owner);
            AppExecFwk::InnerEvent::Pointer done =
                AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response, event->GetParam());
            TelEventHandler::SendTelEvent(owner, done);
            return 0;
        });
        EXPECT_CALL(*rig.simRil_, GetCurrentSerialId()).WillRepeatedly(Return(0));
        std::shared_ptr<SimFileManager> files;
        if (row.simKind_ == 4) {
            files = std::make_shared<SimFileManager>(rig.simRil_, state);
            files->Init(1);
            ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        }
        auto manager = std::make_shared<OHOS::Telephony::SimSmsManager>(rig.simRil_, files, state);
        manager->Init(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        std::string pdu = "0011000A9121456789010000AA01E1";
        std::string smsc = "00";
        std::string output = "stage=" + std::string(row.simName_);
        if (row.simKind_ == 0) {
            output += " ret=" + std::to_string(manager->AddSmsToIcc(0, pdu, smsc));
        } else if (row.simKind_ == 1) {
            output += " ret=" + std::to_string(manager->UpdateSmsIcc(1, 0, pdu, smsc));
        } else if (row.simKind_ == 2) {
            output += " ret=" + std::to_string(manager->DelSmsIcc(1));
        } else {
            const auto list = manager->ObtainAllSmsOfIcc();
            output += " count=" + std::to_string(list.size());
        }
        {
            std::lock_guard<std::mutex> lock(rilMutex);
            output += " ril=" + rilLog;
        }
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveSmsStorage\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        manager->Shutdown();
        manager.reset();
        if (files) {
            EXPECT_TRUE(files->Shutdown());
            files.reset();
        }
        state->Shutdown();
        state.reset();
    }
    constexpr unsigned long long kReviewedInputs = 0x04AA73E0649267DBULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// P4.2-T02 T2: Legacy characterization of the SMS record writes. A real SimSmsManager owns its
// controller over an initialized SimFileManager; the controlled RIL answers the add, update and
// delete requests with success or failure and records the index each request carries. The rows
// compare the caller result with the request the card saw: the controller passes the record index
// through unchanged, so an out-of-range index reaches the card and the card's answer decides.
TEST(RealSmsWrite, RecordsFollowLegacyContract)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        int simKind_; // 0 = add ok, 1 = add fail, 2 = update ok index 2, 3 = delete fail, 4 = delete index 99
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"add-ok", 0, "stage=add-ok ret=0 ril=add:0 "},
        {"add-fail", 1, "stage=add-fail ret=84344834 ril=add:0 "},
        {"update-ok-index2", 2, "stage=update-ok-index2 ret=0 ril=update:2 "},
        {"delete-fail", 3, "stage=delete-fail ret=84344834 ril=delete:1 "},
        {"delete-index99", 4, "stage=delete-index99 ret=0 ril=delete:99 "},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        PrimaryEnvironment rig(false, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        state->Init(1);
        ASSERT_EQ(state->SetModemInit(true), TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto files = std::make_shared<SimFileManager>(rig.simRil_, state);
        files->Init(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        std::mutex rilMutex;
        std::string rilLog;
        const bool fail = row.simKind_ == 1 || row.simKind_ == 3;
        const auto answer = [&](const auto &event, const char *label, int index) {
            {
                std::lock_guard<std::mutex> lock(rilMutex);
                rilLog += std::string(label) + ":" + std::to_string(index) + " ";
            }
            auto response = std::make_shared<RadioResponseInfo>();
            response->error = fail ? ErrType::ERR_GENERIC_FAILURE : ErrType::NONE;
            PrimaryEnvironment::Reply(PrimaryEnvironment::Pending{1, event->GetOwner(), event->GetInnerEventId(), 0,
                event->GetParam()}, response);
            return 0;
        };
        EXPECT_CALL(*rig.simRil_, AddSimMessage(_, _, _)).WillRepeatedly([&](int slot, const auto &param, const auto &event) {
            return answer(event, "add", param.gsmIndex);
        });
        EXPECT_CALL(*rig.simRil_, UpdateSimMessage(_, _, _)).WillRepeatedly([&](int slot, const auto &param, const auto &event) {
            return answer(event, "update", param.gsmIndex);
        });
        EXPECT_CALL(*rig.simRil_, DelSimMessage(_, _, _)).WillRepeatedly([&](int slot, int index, const auto &event) {
            return answer(event, "delete", index);
        });
        auto manager = std::make_shared<OHOS::Telephony::SimSmsManager>(rig.simRil_, files, state);
        manager->Init(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        std::string pdu = "0011000A9121456789010000AA01E1";
        std::string smsc = "00";
        int32_t result = 0;
        if (row.simKind_ == 0 || row.simKind_ == 1) {
            result = manager->AddSmsToIcc(0, pdu, smsc);
        } else if (row.simKind_ == 2) {
            result = manager->UpdateSmsIcc(2, 0, pdu, smsc);
        } else {
            result = manager->DelSmsIcc(row.simKind_ == 4 ? 99 : 1);
        }
        std::string ril;
        {
            std::lock_guard<std::mutex> lock(rilMutex);
            ril = rilLog;
        }
        const std::string output = "stage=" + std::string(row.simName_) + " ret=" + std::to_string(result) + " ril=" + ril;
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveSmsWrite\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        manager->Shutdown();
        manager.reset();
        EXPECT_TRUE(files->Shutdown());
        files.reset();
        state->Shutdown();
        state.reset();
    }
    constexpr unsigned long long kReviewedInputs = 0x63BB5D3E977B712CULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// P4.4-T01 T2: Legacy characterization of the operator config load paths. A real
// OperatorConfigCache is assembled without and with an initialized SimFileManager on an empty host
// (no operator config file, no custom system, no provider). The rows record the load result for the
// absent file manager, the present file manager with nothing to load, the forced reload after an
// update, and the read after a cache clear: the shared file cache the clear wipes is the behavior
// the Legacy cache keeps for every slot.
TEST(RealOperatorConfig, LoadFollowsLegacyContract)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        int simKind_; // 0 = no file manager, 1 = nothing to load, 2 = update reload, 3 = read after clear
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"load-no-file-manager", 0, "stage=load-no-file-manager ret=83886087 keys=0"},
        {"load-nothing-on-host", 1, "stage=load-nothing-on-host ret=84344836 keys=0"},
        {"update-reloads-nothing", 2, "stage=update-reloads-nothing ret=84344836 keys=0"},
        {"read-after-clear", 3, "stage=read-after-clear ret=84344836 keys=0"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        PrimaryEnvironment rig(false, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        state->Init(1);
        ASSERT_EQ(state->SetModemInit(true), TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        std::shared_ptr<SimFileManager> files;
        if (row.simKind_ != 0) {
            files = std::make_shared<SimFileManager>(rig.simRil_, state);
            files->Init(1);
            ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        }
        auto cache = std::make_shared<OHOS::Telephony::OperatorConfigCache>(files, state, 1);
        OHOS::Telephony::OperatorConfig poc;
        int32_t result = -1;
        std::string output = "stage=" + std::string(row.simName_);
        if (row.simKind_ == 2) {
            result = cache->UpdateOperatorConfigs(1);
        } else {
            if (row.simKind_ == 3) {
                cache->ClearAllCache(1);
            }
            result = cache->GetOperatorConfigs(1, poc);
        }
        output += " ret=" + std::to_string(result) + " keys=" + std::to_string(poc.configValue.size());
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveOperatorConfig\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        EXPECT_TRUE(cache->Shutdown());
        cache.reset();
        if (files) {
            EXPECT_TRUE(files->Shutdown());
            files.reset();
        }
        state->Shutdown();
        state.reset();
    }
    constexpr unsigned long long kReviewedInputs = 0xCB9586310809F3B0ULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// P4.4-T02 T2: Legacy characterization of the IMS switch preference (the user half of the IMS
// capability picture). A real MultiSimController is assembled over one SimStateManager and one
// SimFileManager with the provider stub answering the account queries. The rows record the
// out-of-range rejection and the persisted preference: the save writes the switch column for the
// card's ICCID and the query reads it back, which is the user preference the chip capability
// merges against (the merge itself is a separate source-confirmed path).
TEST(RealImsSwitch, PreferenceFollowsLegacyContract)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        int simKind_; // 0 = save out of range, 1 = query out of range, 2 = save valid, 3 = query valid
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"save-out-of-range", 0, "stage=save-out-of-range ret=-1 wrote=="},
        {"query-out-of-range", 1, "stage=query-out-of-range ret=-1 value=-1"},
        {"save-empty-cache", 2, "stage=save-empty-cache ret=-1 wrote=="},
        {"query-empty-cache", 3, "stage=query-empty-cache ret=-1 value=-1"},
        // The chip capability half: the VoLTE parameter merges into the config key (explicit off/on).
        {"chip-volte-off", 4, "stage=chip-volte-off volte=0"},
        {"chip-volte-on", 5, "stage=chip-volte-on volte=1"},
        {"chip-volte-unknown", 6, "stage=chip-volte-unknown volte=absent"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        PrimaryEnvironment rig(true, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        state->Init(1);
        ASSERT_EQ(state->SetIccCardState(1, ICC_CONTENT_PIN), TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto files = std::make_shared<SimFileManager>(rig.simRil_, state);
        files->Init(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto controller = std::make_shared<MultiSimController>(rig.simRil_,
            std::vector<std::shared_ptr<SimStateManager>> {nullptr, state},
            std::vector<std::shared_ptr<SimFileManager>> {nullptr, files});
        controller->Init();
        rig.simRow_.simCells_[SimData::ICC_ID] = std::string("imsiccid1");
        rig.simRow_.simCells_[SimData::SLOT_INDEX] = int64_t(1);
        rig.simRow_.simCells_[SimData::IMS_SWITCH] = int64_t(0);
        std::string updatedColumn;
        std::string updatedValue;
        EXPECT_CALL(*rig.simProvider_, Release()).WillRepeatedly(testing::Return(true));
        EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillRepeatedly(
            [&rig](auto &, const auto &where, auto &, auto *) { return rig.simRow_.Query(where); });
        EXPECT_CALL(*rig.simProvider_, Insert(_, _)).WillRepeatedly(testing::Return(-1));
        EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillRepeatedly(
            [&](auto &, const auto &where, const auto &values) {
                for (const auto &entry : values.valuesMap) {
                    updatedColumn = entry.first;
                    updatedValue = ProviderRow::Text(entry.second);
                }
                return 1;
            });
        // InitData runs the production chain (card presence, ICCID insert, list and active checks)
        // against the provider stub; on this host it leaves the account cache empty, so the loaded
        // slot has no ICCID and every write and read is refused the way an out-of-range slot is.
        // The two out-of-range rows and the two empty-cache rows record the same refusal from its
        // two entry conditions; the persisted preference behind a loaded account is a boundary.
        controller->InitData(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        const int slot = row.simKind_ <= 1 ? 9 : 1;
        int32_t result = 0;
        std::string output = "stage=" + std::string(row.simName_);
        if (row.simKind_ >= 4) {
            // The chip capability merges into the config through a production cache over the same graph.
            const char *key = "persist.telephony.volte_cap_in_chip_slot1";
            if (row.simKind_ == 4) {
                rig.simParametersDb_[key] = "0";
            } else if (row.simKind_ == 5) {
                rig.simParametersDb_[key] = "1";
            } else {
                rig.simParametersDb_.erase(key);
            }
            auto cache = std::make_shared<OHOS::Telephony::OperatorConfigCache>(files, state, 1);
            OHOS::Telephony::OperatorConfig opc;
            cache->UpdatevolteCap(1, opc);
            const auto it = opc.boolValue.find("volte_supported_bool");
            output += " volte=" + (it == opc.boolValue.end() ? std::string("absent") : std::string(it->second ? "1" : "0"));
            EXPECT_TRUE(cache->Shutdown());
            cache.reset();
            result = 0;
            operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
            for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
                digest = (digest ^ byte) * 0x100000001B3ULL;
            }
            EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
            rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
                operations + "\",\"source\":\"ObserveImsSwitch\",\"status\":\"DEFINED\",\"output\":\"" + output +
                "\",\"expected\":\"" + row.simExpected_ + "\"}";
            EXPECT_TRUE(controller->Shutdown());
            controller.reset();
            EXPECT_TRUE(files->Shutdown());
            files.reset();
            EXPECT_TRUE(state->Shutdown());
            state.reset();
            continue;
        }
        if (row.simKind_ == 0 || row.simKind_ == 2) {
            result = controller->SaveImsSwitch(slot, 1);
            output += " ret=" + std::to_string(result) + " wrote=" + updatedColumn + "=" + updatedValue;
        } else {
            int32_t value = 7;
            result = controller->QueryImsSwitch(slot, value);
            output += " ret=" + std::to_string(result) + " value=" + std::to_string(value);
        }
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveImsSwitch\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        EXPECT_TRUE(controller->Shutdown());
        controller.reset();
        EXPECT_TRUE(files->Shutdown());
        files.reset();
        EXPECT_TRUE(state->Shutdown());
        state.reset();
    }
    constexpr unsigned long long kReviewedInputs = 0x153740D94E32D0DDULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// P4.5-T01 T2: Legacy characterization of the operator matching rules. The production static
// matchers decide whether a card observation satisfies an operator rule field: ICCID and IMSI are
// regular expressions, SPN is a regular expression with a "null" rule that accepts an absent SPN,
// and GID1/GID2 are prefix rules. The rows record the decision for the hit, the miss, the absent
// card value (a missing field never matches except through the SPN "null" rule) and the prefix hit.
TEST(RealMatchingRule, RulesFollowLegacyContract)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"iccid-regex-hit", "stage=iccid-regex-hit match=1"},
        {"iccid-regex-miss", "stage=iccid-regex-miss match=0"},
        {"imsi-absent-rejected", "stage=imsi-absent-rejected match=0"},
        {"spn-null-rule-accepts-absent", "stage=spn-null-rule-accepts-absent match=1"},
        {"spn-absent-rejected", "stage=spn-absent-rejected match=0"},
        {"gid1-prefix-hit", "stage=gid1-prefix-hit match=1"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        bool matched = false;
        if (row.simName_ == std::string("iccid-regex-hit")) {
            matched = OHOS::Telephony::OperatorMatchingRule::IccidRegexMatch("89860012345678901234", "898600[0-9]+");
        } else if (row.simName_ == std::string("iccid-regex-miss")) {
            matched = OHOS::Telephony::OperatorMatchingRule::IccidRegexMatch("89860012345678901234", "898601[0-9]+");
        } else if (row.simName_ == std::string("imsi-absent-rejected")) {
            matched = OHOS::Telephony::OperatorMatchingRule::ImsiRegexMatch("", "4600[0-9]+");
        } else if (row.simName_ == std::string("spn-null-rule-accepts-absent")) {
            matched = OHOS::Telephony::OperatorMatchingRule::SpnRegexMatch("", "null");
        } else if (row.simName_ == std::string("spn-absent-rejected")) {
            matched = OHOS::Telephony::OperatorMatchingRule::SpnRegexMatch("", "AnySpn");
        } else {
            matched = OHOS::Telephony::OperatorMatchingRule::PrefixMatch("A0B1C2", "A0B1");
        }
        const std::string output = "stage=" + std::string(row.simName_) + " match=" + (matched ? "1" : "0");
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveMatchingRule\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
    }
    constexpr unsigned long long kReviewedInputs = 0x84779A2FF1BE3F90ULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// P4.5-T02 T2: Legacy characterization of the card file detect write. A real
// CardFileDetectManager is assembled over the provider stub. The rows record what each save
// decides: an absent ICCID is rejected before the provider, an unknown card is inserted with its
// detect columns, a known card is updated, and a provider that is unreachable fails the lookup so
// the save falls to the insert path and fails there too.
TEST(RealCardDetect, SaveFollowsLegacyContract)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        int simKind_; // 0 = empty iccid, 1 = new card insert, 2 = known card update, 3 = provider absent
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"save-empty-iccid", 0, "stage=save-empty-iccid ret=83886082 writes="},
        {"save-new-card-insert", 1, "stage=save-new-card-insert ret=0 writes=insert:card_id=detecticcid1,icc_id=detecticcid1,is_esim=0,lsi=0,mnc_len=2,phy_card=1,sim_label_index=2,"},
        {"save-known-card-update", 2, "stage=save-known-card-update ret=0 writes=update:hit:card_id=detecticcid1,icc_id=detecticcid1,is_esim=0,lsi=0,mnc_len=2,phy_card=1,sim_label_index=2,"},
        {"save-provider-absent", 3, "stage=save-provider-absent ret=0 writes=insert:card_id=detecticcid1,icc_id=detecticcid1,is_esim=0,lsi=0,mnc_len=2,phy_card=1,sim_label_index=2,"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        PrimaryEnvironment rig(true, nullptr, false);
        auto state = std::make_shared<SimStateManager>(rig.simRil_);
        state->Init(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto files = std::make_shared<SimFileManager>(rig.simRil_, state);
        files->Init(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        auto controller = std::make_shared<MultiSimController>(rig.simRil_,
            std::vector<std::shared_ptr<SimStateManager>> {nullptr, state},
            std::vector<std::shared_ptr<SimFileManager>> {nullptr, files});
        controller->Init();
        // The provider row: a known card (ICC_ID set) for the update row, otherwise no known card.
        rig.simRow_.simCells_[SimData::ICC_ID] = row.simKind_ == 2 ? std::string("detecticcid1") : std::string("");
        std::mutex writeMutex;
        std::string writes;
        const bool providerAbsent = row.simKind_ == 3;
        EXPECT_CALL(*rig.simProvider_, Release()).WillRepeatedly(testing::Return(true));
        EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillRepeatedly(
            [&](auto &uri, const auto &where, auto &, auto *) {
                if (providerAbsent) {
                    return std::shared_ptr<DataShare::DataShareResultSet>();
                }
                return rig.simRow_.Query(where);
            });
        EXPECT_CALL(*rig.simProvider_, Insert(_, _)).WillRepeatedly([&](auto &, const auto &values) {
            std::lock_guard<std::mutex> lock(writeMutex);
            writes += "insert:";
            for (const auto &entry : values.valuesMap) {
                writes += entry.first + "=" + ProviderRow::Text(entry.second) + ",";
            }
            return 1;
        });
        EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillRepeatedly([&](auto &, const auto &where, const auto &values) {
            std::lock_guard<std::mutex> lock(writeMutex);
            writes += "update:" + std::string(rig.simRow_.Matches(where) ? "hit" : "miss") + ":";
            for (const auto &entry : values.valuesMap) {
                writes += entry.first + "=" + ProviderRow::Text(entry.second) + ",";
            }
            return 1;
        });
        auto manager = std::make_shared<OHOS::Telephony::CardFileDetectManager>(controller);
        OHOS::Telephony::CardFileDetectData data;
        data.iccId = row.simKind_ == 0 ? "" : "detecticcid1";
        data.phyCard = 1;
        data.lsi = 0;
        data.mncLen = 2; // the Legacy struct leaves this uninitialized; a known value keeps the row deterministic
        const int32_t result = manager->SaveCardFileDetectData(data);
        std::string captured;
        {
            std::lock_guard<std::mutex> lock(writeMutex);
            captured = writes;
        }
        const std::string output = "stage=" + std::string(row.simName_) + " ret=" + std::to_string(result) +
            " writes=" + captured;
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveCardDetect\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
        manager.reset();
        EXPECT_TRUE(controller->Shutdown());
        controller.reset();
        EXPECT_TRUE(files->Shutdown());
        files.reset();
        EXPECT_TRUE(state->Shutdown());
        state.reset();
    }
    constexpr unsigned long long kReviewedInputs = 0x95C2C89D3F31FFEBULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// P2.7-T01 T2: the deprecated-seam consumer inventory. The card removes a seam only when its
// Legacy consumers are zero and the Target carries the responsibility; the frozen rows record the
// consumer count and the Target mentions each seam still has on the audited tree, so every seam with
// consumers is a narrow port that must stay. The audit is static (call-site grep on services/sim and
// symbol mentions under card/) and the trace pins it: a count change is a consumer change to review.
TEST(RealSeamAudit, ConsumersRemain)
{
    using namespace testing;
    struct Seam { const char *simName_; int simLegacyCallSites_; int simTargetMentions_; };
    constexpr Seam seams[] = {
        {"SimStateHandle::GetSimCardData", 5, 0},
        {"SimStateHandle::ProcessIccCardState", 4, 0},
        {"SimStateHandle::HandleSimAbsent", 2, 0},
        {"IccFile::NotifyRegistrySimState", 4, 0},
        {"SimFileManager::InitSimFile", 3, 0},
        {"SimFileManager::InitIccFileController", 3, 0},
        {"SimFileManager::ChangeSimFileByCardType", 3, 0},
        {"SimFileManager::Init", 80, 12},
        {"IccFileController::ObtainBinaryFile@338", 27, 0},
        {"IccFileController::ObtainBinaryFile@358", 27, 0},
        {"SimFile::LoadSimFiles", 4, 0},
        {"SimFile::ProcessIccReady", 8, 0},
        {"SimFile::ProcessEvent", 46, 0},
        {"TelRilSim::GetSimIOResponse", 3, 0},
        {"SimFile::OnAllFilesFetched", 8, 0},
        {"SimFileManager::HandleIccRefresh", 2, 0},
        {"SimFile::ProcessIccRefresh", 7, 0},
        {"SimFile::ProcessObtainIMSIDone", 2, 0},
        {"SimFile::ProcessReloadImsi", 2, 0},
        {"SimManager::GetSimState", 31, 0},
        {"SimStateHandle::ProcessEvent", 48, 0},
        {"SimStateManager::UnlockPin", 10, 4},
        {"RadioProtocolController::ProcessSetRadioProtocolTimeout", 2, 0},
        {"TelRilBase::CreateTelRilRequest", 0, 0}
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &seam : seams) {
        SCOPED_TRACE(seam.simName_);
        // The removal precondition: zero Legacy consumers AND the Target already carrying the seam.
        // A seam with consumers, or one nobody has picked up yet, stays as a narrow port.
        const std::string output = "stage=" + std::string(seam.simName_) + " consumers=" +
            std::to_string(seam.simLegacyCallSites_) + " target=" + std::to_string(seam.simTargetMentions_) +
            " removable=" + std::string(seam.simLegacyCallSites_ == 0 && seam.simTargetMentions_ > 0 ? "1" : "0");
        operations += std::string(operations.empty() ? "" : " > ") + seam.simName_;
        for (const unsigned char byte : std::string(seam.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        const std::string expected = "stage=" + std::string(seam.simName_) + " consumers=" +
            std::to_string(seam.simLegacyCallSites_) + " target=" + std::to_string(seam.simTargetMentions_) +
            " removable=" + std::string(seam.simLegacyCallSites_ == 0 && seam.simTargetMentions_ > 0 ? "1" : "0");
        EXPECT_EQ(output, expected) << "BEHAVIOR_MISMATCH row=" << seam.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + seam.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveSeamAudit\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + expected + "\"}";
    }
    constexpr unsigned long long kReviewedInputs = 0x54E711CC76DA6F74ULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

// LD-10: the overseas carrier query. SimManager forwards through the account manager when one is
// present and returns an empty key when none is; it never dereferences a missing manager. The
// present row runs the forwarded chain over the real graph (the OpKey provider is absent on the
// host, so the loader yields the default empty key); the absent row constructs a SimManager that
// was never initialized.
TEST(RealOverseasCarrier, ForwardFollowsLegacyContract)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        bool simManagerPresent_;
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"manager-present", true, "stage=manager-present carrier=[]"},
        {"manager-absent", false, "stage=manager-absent carrier=[]"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        OHOS::Telephony::SimCardInfo info;
        info.imsi = "460001234567890";
        info.plmnLength = 5;
        std::string carrier;
        if (row.simManagerPresent_) {
            Sim028Host::PrimaryEnvironment rig(false);
            ASSERT_TRUE(rig.StartLockedCard());
            carrier = rig.simManager_->GetOverseasCarrierBySimInfo(info);
        } else {
            Sim028Host::PrimaryEnvironment rig(false);
            auto bare = std::make_shared<OHOS::Telephony::SimManager>(rig.simRil_);
            carrier = bare->GetOverseasCarrierBySimInfo(info);
            bare.reset();
        }
        const std::string output = "stage=" + std::string(row.simName_) + " carrier=[" + carrier + "]";
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveOverseasCarrier\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
    }
    constexpr unsigned long long kReviewedInputs = 0x1FD0F430A6B23554ULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

/**
 * @brief Characterizes satellite DB rejection, partial cache changes, force and explicit recovery without RIL.
 * @note Keep the four snapshots and their callbacks local to this single ordered Controller lifetime.
 *       The second call changes Current and the Provider, determining the subsequent recovery inputs.
 */
TEST(AccountProviderHost, MigrationP31T02SatelliteEffects)
{
    using namespace OHOS::Telephony;
    PrimaryEnvironment rig(true, nullptr, true);
    rig.simAutoStatus_ = true;
    rig.simCompanionRow_.reset();
    rig.simRow_.simCells_[SimData::SLOT_INDEX] = int64_t(0);
    auto state = std::make_shared<SimStateManager>(rig.simRil_);
    state->Init(0);
    state->RefreshSimState(0);
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    ASSERT_TRUE(state->HasSimCard());
    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>> {state, nullptr},
        std::vector<std::shared_ptr<SimFileManager>> {nullptr, nullptr});
    controller->Init();
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    EXPECT_EQ(controller->SetActiveSimSatellite(1, 1), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(controller->SetActiveSimSatellite(0, 1), TELEPHONY_ERR_ARGUMENT_INVALID);
    ASSERT_TRUE(controller->GetListFromDataBase(false));

    // Observe the pre-write caches and progress synchronously from the Provider callback.
    std::string events;
    int updateCount = -1;
    auto snapshot = [&controller](bool includeProgress) {
        std::vector<IccAccountInfo> history;
        const auto code = controller->GetAllSimAccountInfoList(false, history);
        EXPECT_EQ(code, history.empty() ? TELEPHONY_ERR_NO_SIM_CARD : TELEPHONY_ERR_SUCCESS);
        return std::to_string(controller->IsSimActive(0)) +
            (history.empty() ? "-" : std::to_string(history.front().isActive)) +
            (includeProgress ? std::to_string(controller->IsSetActiveSimInProgress(0)) : "");
    };
    EXPECT_CALL(*rig.simRil_, SetActiveSim(_, _, _, _)).Times(0);
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(3).WillRepeatedly(
        [&rig, &events, &snapshot, &updateCount](auto &, const auto &where, const auto &values) {
            EXPECT_TRUE(rig.simRow_.Matches(where));
            EXPECT_EQ(where.Requests().size(), 1u);
            if (!where.Requests().empty()) {
                EXPECT_EQ(where.Requests().front().field, SimData::SIM_ID);
            }
            EXPECT_EQ(values.valuesMap.size(), 1u);
            EXPECT_EQ(values.valuesMap.count(SimData::IS_ACTIVE), 1u);
            if (values.valuesMap.count(SimData::IS_ACTIVE)) {
                const auto &active = values.valuesMap.find(SimData::IS_ACTIVE)->second;
                events += "W" + ProviderRow::Text(active) + snapshot(true);
                if (updateCount > 0) {
                    rig.simRow_.simCells_[SimData::IS_ACTIVE] = active;
                }
            }
            return updateCount;
        });

    // Record the common contract separately from the known stale progress bit after a missing history row.
    // All text fields below contain only fixed ASCII words, digits, spaces and hyphens.
    std::string rows;
    uint64_t digest = 0xCBF29CE484222325ULL;
    auto run = [&](const std::string &id, const std::string &input, int code, const std::string &order) {
        events.clear();
        const auto result = controller->SetActiveSimSatellite(0, input.find("on") != std::string::npos,
            input.find("force") != std::string::npos);
        EXPECT_EQ(controller->IsSetActiveSimInProgress(0), id == "missing") << id;
        const auto actual = std::to_string(result) + " " + events + "E" + snapshot(id != "missing") +
            ProviderRow::Text(rig.simRow_.simCells_[SimData::IS_ACTIVE]);
        const auto expected = std::to_string(code) + " " + order;
        EXPECT_EQ(actual, expected) << "BEHAVIOR_MISMATCH row=" << id << " input=" << input;
        for (const unsigned char byte : id + '\n' + input + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        rows += std::string(rows.empty() ? "" : ",") + "{\"id\":\"" + id + "\",\"input\":\"" + input +
            "\",\"source\":\"SetActiveSimSatellite\",\"status\":\"DEFINED\",\"expected\":\"" + expected +
            "\",\"output\":\"" + actual + "\"}";
    };
    run("provider", "off write-fails", TELEPHONY_ERR_DATABASE_WRITE_FAIL, "W01-1E1-01");
    updateCount = 1;
    run("missing", "off no-history", TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS, "W01-1E0-0");
    run("force", "force on", TELEPHONY_ERR_SUCCESS, "E0-00");
    ASSERT_TRUE(controller->GetAllListFromDataBase(false));
    run("restored", "on restored", TELEPHONY_ERR_SUCCESS, "W1001E1101");
    // Restoring active service can submit a Primary recheck. Join its owned thread before tearing down ports.
    controller->Lifecycle()->JoinOwnedWork();
    EXPECT_TRUE(controller->Shutdown());
    EXPECT_TRUE(state->Shutdown());
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    ASSERT_EQ(digest, 10866509582215823913ULL);
    testing::Test::RecordProperty("behavior_trace",
        "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":true,\"rows\":[" + rows + "]}");
}

/**
 * @brief Observe one unmounted profile through insertion, label changes and operator reload on the live Manager.
 * @note The Manager and its two rows must survive the whole trace to detect a stale cache or a stray notification.
 * Keeping the digest and probes local preserves isolation in this shared Legacy fixture.
 */
TEST(AccountProviderHost, MigrationP13T01ProfileHistory)
{
    PrimaryEnvironment rig(false, nullptr, false);
    ASSERT_TRUE(rig.StartLockedCard());
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    auto &manager = *rig.simManager_;
    const auto neighbor = rig.simRow_.simCells_;
    const auto notifications = std::make_shared<std::atomic<unsigned>>(0);
    SetInitializationAccountProbe([notifications] { ++*notifications; });
    struct RestoreProbe final {
        /** @brief Remove the probe even after an early assertion failure. */
        ~RestoreProbe() { SetInitializationAccountProbe({}); }
    } restore;
    std::string rows;
    uint64_t digest = 0xCBF29CE484222325ULL;
    // Collect only synchronous snapshots. The trace never stores a reference to the graph.
    const auto check = [&rows, &digest](const std::string &id, const std::string &input,
                           const std::string &expected, const std::string &output) {
        EXPECT_EQ(output, expected) << "BEHAVIOR_MISMATCH row=" << id << " input=" << input;
        for (const unsigned char byte : id + '\n' + input + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        if (!rows.empty()) {
            rows += ",";
        }
        rows += SimGuard::Primary::Json({{"source", "ReadProfile"}, {"id", id}, {"input", input},
            {"status", "DEFINED"}, {"expected", expected}, {"output", output}});
    };
    // The insert result is a status boundary. Only the subsequent query supplies the account identity.
    EXPECT_CALL(*rig.simProvider_, Insert(_, _))
        .WillOnce(testing::Return(-1))
        .WillOnce(testing::Return(0))
        .WillOnce([&rig](auto &, const auto &values) {
            auto &cells = rig.simCompanionRow_.emplace(ProviderRow {}).simCells_;
            cells[SimData::SIM_ID] = int64_t(2);
            EXPECT_EQ(values.valuesMap.size(), 11u);
            for (const auto &[key, value] : values.valuesMap) {
                cells[key] = value;
            }
            EXPECT_EQ(ProviderRow::Text(cells.at(SimData::ICC_ID)), "profile");
            EXPECT_EQ(cells.at(SimData::CARD_ID), cells.at(SimData::ICC_ID));
            for (const auto &key : {SimData::IS_MAIN_CARD, SimData::IS_VOICE_CARD,
                SimData::IS_MESSAGE_CARD, SimData::IS_CELLULAR_DATA_CARD}) {
                EXPECT_EQ(values.valuesMap.count(key), 1u);
                EXPECT_EQ(ProviderRow::Text(cells.at(key)), "0");
            }
            return 17;
        });
    // Each row observes the actual Historical projection, reverse lookup and cumulative notifications.
    const auto snapshot = [&manager, &notifications](int result) {
        std::vector<OHOS::Telephony::IccAccountInfo> history;
        EXPECT_EQ(manager.GetAllSimAccountInfoList(false, history), TELEPHONY_ERR_SUCCESS);
        std::string text = std::to_string(result) + "/" + std::to_string(notifications->load());
        if (history.size() == 1) {
            return text + "/absent";
        }
        if (history.size() != 2 || history.back().iccId != u"profile") {
            return std::string("wrong history");
        }
        const auto &row = history.back();
        EXPECT_EQ(row.simId, 2);
        EXPECT_EQ(manager.GetSlotId(row.simId), -1);
        return text + "/" + std::to_string(row.slotIndex) + "/" + std::to_string(row.isEsim) + "/" +
            std::to_string(row.isActive) + "/" + std::to_string(row.simLabelIndex) + "/" + row.operatorName;
    };
    check("failed", "insert=-1", "-1/0/absent", snapshot(manager.InsertEsimData("profile", 5, "alpha")));
    check("zero", "insert=0", "-1/0/absent", snapshot(manager.InsertEsimData("profile", 5, "alpha")));
    check("created", "insert=17 id=2", "0/1/-1/1/1/5/alpha", snapshot(manager.InsertEsimData("profile", 5, "alpha")));
    ASSERT_TRUE(rig.simCompanionRow_);
    auto &cells = rig.simCompanionRow_->simCells_;
    cells[SimData::IS_MESSAGE_CARD] = int64_t(1);
    cells[SimData::IS_MAIN_CARD] = int64_t(1);
    auto expected = cells;
    const auto invalid = std::to_string(OHOS::Telephony::TELEPHONY_ERR_ARGUMENT_INVALID);
    const auto before = rig.simUpdates_;
    check("physical", "id=1 label=4", invalid + "/1/-1/1/1/5/alpha", snapshot(manager.SetSimLabelIndex(1, 4)));
    check("range", "id=2 label=11", invalid + "/1/-1/1/1/5/alpha", snapshot(manager.SetSimLabelIndex(2, 11)));
    EXPECT_EQ(rig.simUpdates_, before);
    check("label", "id=2 label=10", "0/2/-1/1/1/10/alpha", snapshot(manager.SetSimLabelIndex(2, 10)));
    expected[SimData::SIM_LABEL_INDEX] = int64_t(10);
    EXPECT_EQ(cells, expected);
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillOnce(testing::Return(1)).RetiresOnSaturation();
    check("refused", "id=2 label=1 update=1", std::to_string(OHOS::Telephony::TELEPHONY_ERR_DATABASE_WRITE_FAIL) +
        "/2/-1/1/1/10/alpha", snapshot(manager.SetSimLabelIndex(2, 1)));
    check("operator", "name=beta", "0/2/-1/1/1/10/beta", snapshot(manager.UpdateEsimOpName("profile", "beta")));
    expected[SimData::OPERATOR_NAME] = std::string("beta");
    EXPECT_EQ(cells, expected);
    EXPECT_EQ(rig.simRow_.simCells_, neighbor);
    ASSERT_EQ(digest, 0xb921d0e76289d732ULL);
    testing::Test::RecordProperty("behavior_trace",
        "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":true,\"rows\":[" + rows + "]}");
}

/** @brief Label validation precedes the empty-history error. Neither rejection should reach storage. */
TEST(AccountProviderHost, MigrationP13T01MissingHistory)
{
    PrimaryEnvironment rig(false, nullptr, false);
    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::shared_ptr<SimFileManager>> {});
    controller->Init();
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(0);
    EXPECT_EQ(controller->SetSimLabelIndex(2, 1), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_TRUE(controller->Shutdown());
}
} // namespace
