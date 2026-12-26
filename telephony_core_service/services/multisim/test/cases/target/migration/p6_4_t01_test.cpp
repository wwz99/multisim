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

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <string>
#include <tuple>
#include <utility>

#include "../../shared/output_compatibility_scenario.h"
#include "infrastructure/compatibility/events/legacy_notifications.h"
#include "infrastructure/compatibility/events/legacy_output_adapter.h"
#include "radio_event.h"
#include "sim_state_type.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using namespace std::chrono_literals;

constexpr SimSlotId OBSERVED_SLOT {21};
constexpr SimSlotId NEIGHBOR_SLOT {39};
constexpr SimSlotId VIRTUAL_SLOT {70};
constexpr SimSlotId INVALID_SLOT {22};
constexpr int32_t CARD_USIM = static_cast<int32_t>(CardType::SINGLE_MODE_USIM_CARD);
constexpr int32_t STATUS_READY = 1;
constexpr int32_t STATUS_ABSENT = 0;
constexpr int32_t PUBLIC_READY = static_cast<int32_t>(SimState::SIM_STATE_READY);
constexpr int32_t PUBLIC_ABSENT = static_cast<int32_t>(SimState::SIM_STATE_NOT_PRESENT);
constexpr int32_t CES_READY = 3;
constexpr int32_t CES_ABSENT = 2;
constexpr SimLegacyInitialCardOutput INITIAL_STATE {-1, static_cast<int32_t>(CardType::UNKNOWN_CARD)};

/** @brief Provides the unchanged platform numbers at the Legacy adapter boundary. */
SimLegacyNotificationEvents LegacyEvents()
{
    return {RADIO_CARD_TYPE_CHANGE, RADIO_SIM_STATE_CHANGE, RADIO_SIM_STATE_READY, RADIO_SIM_STATE_LOCKED,
        RADIO_SIM_STATE_SIMLOCK, RADIO_SIM_ICCID_LOADED, RADIO_SIM_ACCOUNT_LOADED,
        {RADIO_IMSI_LOADED_READY, RADIO_SIM_RECORDS_LOADED},
        {{RADIO_ESIM_SWITCH_CIRCUIT_BEGIN, RADIO_ESIM_SWITCH_END}}};
}

/** @brief Models host capability with sparse slot IDs, including a virtual endpoint. */
SimSlotCatalog MakeCatalog()
{
    return SimSlotCatalog({
        {OBSERVED_SLOT, SimEndpointKind::Physical, {}, {}, SimVisibilityClass::Ordinary, false},
        {NEIGHBOR_SLOT, SimEndpointKind::Physical, {}, {}, SimVisibilityClass::Ordinary, false},
        {VIRTUAL_SLOT, SimEndpointKind::Virtual, {}, {}, SimVisibilityClass::Ordinary, false},
    }, {});
}

/** @brief Supplies the Card Owner's status values for the reports used by the comparison. */
SimLegacyCardStatusReport ReportFor(SimSlotId slot, bool ready)
{
    return {slot, ready ? STATUS_READY : STATUS_ABSENT, CARD_USIM, ready ? PUBLIC_READY : PUBLIC_ABSENT, 0,
        ready ? CES_READY : CES_ABSENT,
        ready ? std::make_optional<int32_t>(RADIO_SIM_STATE_READY) : std::nullopt, ready};
}

/** @brief Records synchronous outputs and allows one controlled Registry failure. */
class RecordingNotificationHost final : public SimLegacyNotificationHost {
public:
    /** @brief Records the full Registry input and consumes the next reply override. */
    SimRegistryPublicationResult UpdateSimState(const SimLegacyCardStatusReport &report) override
    {
        simRegistry_.push_back(report);
        simOrder_.push_back("registry");
        return std::exchange(simNextReply_, SimRegistryPublicationResult::Delivered);
    }
    /** @brief Records the original CES code and its position relative to Registry. */
    void PublishSimStateEvent(const SimLegacyStateBroadcast &event) override
    {
        simCes_.push_back(event);
        simOrder_.push_back("ces");
    }
    /** @brief Records original EXT event IDs exercised by subscription and removal. */
    void ChangeEsimSwitchObserver(SimLegacyObserverChange change, SimSlotId slot, int32_t what,
        const std::shared_ptr<SimLegacyEventObserver> &) override
    {
        simExt_.emplace_back(change, slot.simLegacySlotId_, what);
    }

    SimRegistryPublicationResult simNextReply_ {SimRegistryPublicationResult::Delivered};
    std::vector<SimLegacyCardStatusReport> simRegistry_;
    std::vector<SimLegacyStateBroadcast> simCes_;
    std::vector<std::string> simOrder_;
    std::vector<std::tuple<SimLegacyObserverChange, int32_t, int32_t>> simExt_;
};

/** @brief Captures the original event numbers and integer payloads when the host dequeues the delivery. */
class RecordingLegacyEventObserver final : public SimLegacyEventObserver {
public:
    /** @brief Appends one observed event to the delivery log. */
    void OnLegacyEvent(int32_t what, int64_t parameter) override { simFrames_.emplace_back(what, parameter); }
    std::vector<std::pair<int32_t, int64_t>> simFrames_;
};

/** @brief Drives real Target publication and observes only the three external output counts. */
class StatePublicationTestDriver {
public:
    /** @brief Subscribes to the original general state observation stream. */
    StatePublicationTestDriver()
    {
        EXPECT_TRUE(simNotifications_.RegisterObserver(OBSERVED_SLOT, RADIO_SIM_STATE_CHANGE, simObserver_));
    }
    /** @brief Reports one card state and counts only the outputs caused by that report. */
    std::string Report(bool ready, bool registryFails)
    {
        const auto registry = simHost_.simRegistry_.size();
        const auto ces = simHost_.simCes_.size();
        const auto observer = simObserver_->simFrames_.size();
        if (registryFails) {
            simHost_.simNextReply_ = SimRegistryPublicationResult::ConnectionFailed;
        }
        EXPECT_TRUE(simNotifications_.PublishStateTransition(ReportFor(OBSERVED_SLOT, ready)));
        while (simNotifications_.DispatchNext()) {}
        return "registry=" + std::to_string(simHost_.simRegistry_.size() - registry) +
            " event=" + std::to_string(simHost_.simCes_.size() - ces) +
            " observer=" + std::to_string(simObserver_->simFrames_.size() - observer);
    }

private:
    const SimSlotCatalog simCatalog_ {MakeCatalog()};
    RecordingNotificationHost simHost_;
    SimLegacyNotifications simNotifications_ {simCatalog_, simHost_, LegacyEvents(), INITIAL_STATE};
    const std::shared_ptr<RecordingLegacyEventObserver> simObserver_ {std::make_shared<RecordingLegacyEventObserver>()};
};

/** @brief Callback wrapper for one stable fake remote identity and an optional reentrant action. */
class FakeRemoteAccountCallback final : public SimAccountChangeCallback {
public:
    /** @brief Wraps the supplied remote identity, which can be shared with another wrapper. */
    explicit FakeRemoteAccountCallback(uintptr_t identity) : simIdentity_(identity) {}
    /** @return Original Binder identity for deduplication. */
    uintptr_t RemoteIdentity() const override { return simIdentity_; }
    /** @brief Records an invocation and executes the optional reentrant test action. */
    void OnSimAccountChanged() override
    {
        ++simCalls_;
        if (simOnChange_) {
            simOnChange_();
        }
    }

    std::atomic<unsigned> simCalls_ {0};
    std::function<void()> simOnChange_;
private:
    const uintptr_t simIdentity_;
};

/** @brief Fake Binder death handle that releases the registered handler when detached. */
class FakeAccountDeathRegistration final : public SimAccountDeathRegistration {
public:
    /** @brief Keeps the handler alive for exactly the lifetime of the active platform registration. */
    FakeAccountDeathRegistration(std::shared_ptr<std::function<void()>> handler, std::function<void()> attach)
        : simHandler_(std::move(handler)), simAttach_(std::move(attach)) {}
    /** @brief Runs the controlled Binder attachment at the production call site. */
    void Attach() override { simAttach_(); }
private:
    const std::shared_ptr<std::function<void()>> simHandler_;
    const std::function<void()> simAttach_;
};

/** @brief Controls allocation and attachment and forwards simulated death to the real registry. */
class FakeAccountNotificationHost final : public SimAccountNotificationHost {
public:
    /** @brief Attaches a controllable listener unless the test configured a platform failure. */
    std::unique_ptr<SimAccountDeathRegistration> AllocateDeathRegistration(
        const SimAccountChangeCallback &callback, std::function<void()> onDeath) override
    {
        ++simAttempts_;
        if (simRejectAllocation_) {
            return nullptr;
        }
        const auto identity = callback.RemoteIdentity();
        auto handler = std::make_shared<std::function<void()>>(std::move(onDeath));
        return std::make_unique<FakeAccountDeathRegistration>(handler,
            [this, identity, tracked = std::weak_ptr<std::function<void()>>(handler)] {
                if (simDuringAttach_) {
                    simDuringAttach_();
                }
                if (!simRejectAttachment_) {
                    std::lock_guard<std::mutex> lock(simMutex_);
                    simHandlers_[identity] = tracked;
                }
            });
    }

    /** @brief Counts Registry updates after callback delivery finishes. */
    void UpdateIccAccount() override { ++simUpdates_; }

    /** @brief Delivers the previously installed death listener for a Binder object, if still attached. */
    void Die(uintptr_t identity)
    {
        std::shared_ptr<std::function<void()>> handler;
        {
            std::lock_guard<std::mutex> lock(simMutex_);
            const auto found = simHandlers_.find(identity);
            if (found != simHandlers_.end()) {
                handler = found->second.lock();
            }
        }
        if (handler) {
            (*handler)();
        }
    }

    bool simRejectAllocation_ {false};
    bool simRejectAttachment_ {false};
    std::function<void()> simDuringAttach_;
    std::atomic<unsigned> simAttempts_ {0};
    std::atomic<unsigned> simUpdates_ {0};
private:
    std::mutex simMutex_;
    std::map<uintptr_t, std::weak_ptr<std::function<void()>>> simHandlers_;
};

/** @brief Provides only the result-port dependency of the production output adapter. */
class StubCallbackHost final : public SimCallbackHostPort {
public:
    /** @return Unused callback token for this notification-only driver. */
    SimCompletionId RetainCallback(SimLegacyCallbackRef) override { return {}; }
    /** @brief Rejects any unexpected integer completion in a notification-only test. */
    void TransferOriginalIntResult(SimCompletionId, int32_t) override { ADD_FAILURE() << "Unexpected callback result"; }
    /** @return Unused wait token for this notification-only driver. */
    SimSynchronousWaitRef RetainSynchronousWaiter(SimLegacySynchronousCall) override { return {}; }
    /** @return Failure if a notification test unexpectedly tries to await completion. */
    int32_t AwaitOriginalIntResult(SimSynchronousWaitRef) override { return -1; }
    /** @brief Rejects any unexpected routed completion in the notification-only test. */
    void DeliverOriginalInt(const SimCompletionRoute &, int32_t) override { ADD_FAILURE() << "Unexpected result"; }
};

/** @brief Drives the production callback registry and sealed notification admission for the shared Both scenario. */
class AccountCallbackTestDriver {
public:
    /** @brief Performs the given callback operation on the real registry and names the Legacy result. */
    std::string Operate(SimGuard::CallbackAction action, int index)
    {
        const auto &callback = simCallbacks_.at(index);
        switch (action) {
            case SimGuard::CallbackAction::RegisterNull:
                return Name(simRegistry_.Register(0, nullptr));
            case SimGuard::CallbackAction::Register:
                return Name(simRegistry_.Register(0, callback));
            case SimGuard::CallbackAction::Unregister:
                return Name(simRegistry_.Unregister(callback));
            case SimGuard::CallbackAction::Die:
                simHost_.Die(callback->RemoteIdentity());
                return "died";
            case SimGuard::CallbackAction::Stop:
                return simRegistry_.StopAcceptingAndDrain() && simNotifications_.StopAcceptingAndDrain() ?
                    "stopped" : "stop-failed";
        }
        return "unknown action";
    }

    /** @brief Sends an account notification through the production compatibility output adapter. */
    void ChangeAccounts() { simOutput_.NotifyOriginalAccountChanged(); }

    /** @brief Submits a late card report to the actual sealed production ingress. */
    std::string SendLateReport()
    {
        return simNotifications_.PublishStateTransition(ReportFor(OBSERVED_SLOT, true)) ? "accepted" : "refused";
    }

    /** @return Cumulative invocation count for one original callback. */
    unsigned CallCount(int index) const { return simCallbacks_.at(index)->simCalls_.load(); }

private:
    /** @brief Converts component outcomes to the words in the frozen shared observations. */
    static const char *Name(SimAccountCallbackResult result)
    {
        switch (result) {
            case SimAccountCallbackResult::Success: return "success";
            case SimAccountCallbackResult::ArgumentNull: return "argument-null";
            case SimAccountCallbackResult::MissingCallback: return "missing";
            case SimAccountCallbackResult::RecipientAllocationFailed: return "allocation-failed";
            case SimAccountCallbackResult::Stopped: return "stopped";
        }
        return "unknown result";
    }

    const std::array<std::shared_ptr<FakeRemoteAccountCallback>, 2> simCallbacks_ {
        std::make_shared<FakeRemoteAccountCallback>(1), std::make_shared<FakeRemoteAccountCallback>(2)};
    const SimSlotCatalog simCatalog_ {MakeCatalog()};
    RecordingNotificationHost simNotificationHost_;
    SimLegacyNotifications simNotifications_ {simCatalog_, simNotificationHost_, LegacyEvents(), INITIAL_STATE};
    FakeAccountNotificationHost simHost_;
    SimAccountCallbackRegistry simRegistry_ {simHost_};
    StubCallbackHost simCallbackHost_;
    SimLegacyOutputAdapter simOutput_ {simRegistry_, simCallbackHost_};
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.StatePublication
// business: Same-state Registry retry after an IPC connection error
// preconditions: Sparse provisioned slot, one state observer and a controlled Registry connection error
// level: component_integration
// entry_type: direct_component
// production_entry: SimLegacyNotifications::PublishStateTransition
// production_source: infrastructure/compatibility/events/legacy_notifications.cpp
// call_chain: SimLegacyNotifications::PublishStateTransition → SimLegacyNotifications::UpdateRegistry → SimLegacyNotifications::DispatchNext
// test_doubles: StatePublicationTestDriver → RecordingNotificationHost
// assertions: Both trace counts Registry, CES and state-observer effects for every original report
// breakpoints: infrastructure/compatibility/events/legacy_notifications.cpp#SimLegacyNotifications::PublishStateTransition
// coverage_boundary: Host Registry and CES outputs, with platform delivery gated separately
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, StatePublication)
{
    StatePublicationTestDriver driver;
    SimGuard::ExerciseStatePublicationCompatibility(SimGuard::BehaviorSide::Target, driver);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.AccountCallbacks
// business: Binder deduplication, remote death, repeated unregister and event admission after Stop
// preconditions: Two independent remote callback objects and a controlled platform death listener
// level: component_integration
// entry_type: direct_component
// production_entry: SimAccountCallbackRegistry::Register
// production_source: infrastructure/compatibility/events/account_callback_registry.cpp
// call_chain: SimAccountCallbackRegistry::Register → SimLegacyOutputAdapter::NotifyOriginalAccountChanged → SimAccountCallbackRegistry::NotifySimAccountChanged → SimAccountCallbackRegistry::StopAcceptingAndDrain
// test_doubles: AccountCallbackTestDriver → FakeAccountNotificationHost
// assertions: Both trace observes matching operation results, callback counts and late report rejection
// breakpoints: infrastructure/compatibility/events/account_callback_registry.cpp#SimAccountCallbackRegistry::Register
// coverage_boundary: Host delivery with controlled Binder death
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, AccountCallbacks)
{
    AccountCallbackTestDriver driver;
    SimGuard::ExerciseAccountCallbackCompatibility(SimGuard::BehaviorSide::Target, driver);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.RoutesReplaysAndOrdersStateOutputs
// business: Legacy radio routing, sparse slot boundaries, observer first frames and Registry reconnect
// preconditions: Two physical endpoints, a virtual endpoint and independently subscribed observers
// level: component_integration
// entry_type: direct_component
// production_entry: SimLegacyNotifications::RegisterObserver
// production_source: infrastructure/compatibility/events/legacy_notifications.cpp
// call_chain: SimLegacyNotifications::RegisterObserver → SimLegacyNotifications::PublishStateTransition → SimLegacyNotifications::QueueRegistryReconnect → SimLegacyNotifications::DispatchNext
// test_doubles: RecordingNotificationHost; RecordingLegacyEventObserver
// assertions: Separate original event IDs, slot payloads, first frames and reconnect effects
// breakpoints: infrastructure/compatibility/events/legacy_notifications.cpp#SimLegacyNotifications::RegisterObserver
// coverage_boundary: Observer enqueue and delivery with controlled Registry and EXT ports
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, RoutesReplaysAndOrdersStateOutputs)
{
    const auto catalog = MakeCatalog();
    RecordingNotificationHost host;
    SimLegacyNotifications notifications(catalog, host, LegacyEvents(), INITIAL_STATE);
    const auto first = std::make_shared<RecordingLegacyEventObserver>();
    const auto neighbor = std::make_shared<RecordingLegacyEventObserver>();
    for (auto what : {RADIO_CARD_TYPE_CHANGE, RADIO_SIM_STATE_CHANGE, RADIO_SIM_STATE_READY,
             RADIO_SIM_ICCID_LOADED, RADIO_IMSI_LOADED_READY, RADIO_SIM_ACCOUNT_LOADED}) {
        ASSERT_TRUE(notifications.RegisterObserver(OBSERVED_SLOT, what, first));
    }
    ASSERT_TRUE(notifications.RegisterObserver(OBSERVED_SLOT, RADIO_SIM_STATE_CHANGE, first));
    ASSERT_TRUE(notifications.RegisterObserver(NEIGHBOR_SLOT, RADIO_SIM_STATE_CHANGE, neighbor));
    EXPECT_FALSE(notifications.RegisterObserver(INVALID_SLOT, RADIO_SIM_ACCOUNT_LOADED, neighbor));
    EXPECT_FALSE(notifications.RegisterObserver(INVALID_SLOT, RADIO_SIM_STATE_CHANGE, neighbor));
    EXPECT_FALSE(notifications.RegisterObserver(OBSERVED_SLOT, RADIO_GET_STATUS, first));
    ASSERT_TRUE(notifications.RegisterObserver(VIRTUAL_SLOT, RADIO_SIM_ACCOUNT_LOADED, neighbor));
    ASSERT_TRUE(notifications.RegisterObserver(OBSERVED_SLOT, RADIO_ESIM_SWITCH_END, first));
    notifications.UnregisterObserver(OBSERVED_SLOT, RADIO_ESIM_SWITCH_END, first);

    ASSERT_TRUE(notifications.PublishStateTransition({OBSERVED_SLOT, INITIAL_STATE.simRawStatus_,
        INITIAL_STATE.simCardType_, static_cast<int32_t>(SimState::SIM_STATE_UNKNOWN), 0, 0, std::nullopt, false}));
    EXPECT_TRUE(host.simOrder_.empty());
    ASSERT_TRUE(notifications.PublishStateTransition(ReportFor(OBSERVED_SLOT, true)));
    notifications.ReportRecordsEvent(OBSERVED_SLOT, RADIO_IMSI_LOADED_READY, 0, 0);
    notifications.ReportAccountLoaded(OBSERVED_SLOT, true);
    ASSERT_TRUE(notifications.RegisterObserver(OBSERVED_SLOT, RADIO_SIM_STATE_READY, first));
    ASSERT_TRUE(notifications.RegisterObserver(OBSERVED_SLOT, RADIO_SIM_ACCOUNT_LOADED, first));
    ASSERT_TRUE(notifications.RegisterObserver(OBSERVED_SLOT, RADIO_IMSI_LOADED_READY, first));
    ASSERT_TRUE(notifications.QueueRegistryReconnect());
    ASSERT_TRUE(notifications.QueueRegistryReconnect());
    while (notifications.DispatchNext()) {}

    const auto slot = OBSERVED_SLOT.simLegacySlotId_;
    const auto virtualSlot = VIRTUAL_SLOT.simLegacySlotId_;
    const std::vector<std::pair<int32_t, int64_t>> expected {
        {RADIO_CARD_TYPE_CHANGE, 0}, {RADIO_SIM_STATE_READY, slot}, {RADIO_SIM_STATE_CHANGE, slot},
        {RADIO_SIM_ICCID_LOADED, slot}, {RADIO_IMSI_LOADED_READY, 0}, {RADIO_SIM_ACCOUNT_LOADED, slot},
        {RADIO_SIM_STATE_READY, slot}, {RADIO_SIM_ACCOUNT_LOADED, slot}, {RADIO_IMSI_LOADED_READY, 0}};
    EXPECT_EQ(first->simFrames_, expected);
    const std::vector<std::pair<int32_t, int64_t>> globalFrames {
        {RADIO_SIM_ACCOUNT_LOADED, virtualSlot}, {RADIO_SIM_ACCOUNT_LOADED, slot}};
    EXPECT_EQ(neighbor->simFrames_, globalFrames);
    EXPECT_EQ(host.simOrder_, (std::vector<std::string> {"ces", "registry", "registry"}));
    ASSERT_EQ(host.simCes_.size(), 1u);
    EXPECT_EQ(host.simCes_.front().simAction_, "usual.event.SIM_STATE_CHANGED");
    EXPECT_EQ(host.simCes_.front().simCode_, CES_READY);
    EXPECT_TRUE(host.simCes_.front().simData_.empty());
    EXPECT_FALSE(host.simCes_.front().simOrdered_);
    EXPECT_TRUE(host.simCes_.front().simSticky_);
    ASSERT_EQ(host.simRegistry_.size(), 2u);
    EXPECT_EQ(host.simRegistry_.back().simSlot_, OBSERVED_SLOT);
    EXPECT_EQ(host.simRegistry_.back().simCardType_, CARD_USIM);
    EXPECT_EQ(host.simRegistry_.back().simPublicState_, PUBLIC_READY);
    ASSERT_EQ(host.simExt_.size(), 2u);
    EXPECT_EQ(std::get<2>(host.simExt_.front()), RADIO_ESIM_SWITCH_END);

    host.simNextReply_ = SimRegistryPublicationResult::Rejected;
    ASSERT_TRUE(notifications.PublishStateTransition(ReportFor(OBSERVED_SLOT, false)));
    ASSERT_TRUE(notifications.PublishStateTransition(ReportFor(OBSERVED_SLOT, false)));
    ASSERT_TRUE(notifications.QueueRegistryReconnect());
    ASSERT_TRUE(notifications.StopAcceptingAndDrain());
    EXPECT_FALSE(notifications.DispatchNext());
    EXPECT_FALSE(notifications.QueueRegistryReconnect());
    EXPECT_EQ(host.simRegistry_.size(), 3u);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.SimLockReplaysLockedUntilStateChanges
// business: Legacy SIMLOCK delivery and locked-state first-frame lifetime
// preconditions: A known physical slot and one SIMLOCK observer registered before the transition
// level: component_integration
// entry_type: direct_component
// production_entry: SimLegacyNotifications::PublishStateTransition
// production_source: infrastructure/compatibility/events/legacy_notifications.cpp
// call_chain: SimLegacyNotifications::PublishStateTransition → SimLegacyNotifications::RegisterObserver → SimLegacyNotifications::DispatchNext
// test_doubles: RecordingNotificationHost; RecordingLegacyEventObserver
// assertions: SIMLOCK delivers zero once, late LOCKED receives the slot until the next unlocked state
// breakpoints: infrastructure/compatibility/events/legacy_notifications.cpp#SimLegacyNotifications::PublishStateTransition
// coverage_boundary: Owner-supplied SIMLOCK transition and first-frame delivery on the Legacy observer routes
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, SimLockReplaysLockedUntilStateChanges)
{
    const auto catalog = MakeCatalog();
    RecordingNotificationHost host;
    SimLegacyNotifications notifications(catalog, host, LegacyEvents(), INITIAL_STATE);
    const auto liveSimLock = std::make_shared<RecordingLegacyEventObserver>();
    ASSERT_TRUE(notifications.RegisterObserver(OBSERVED_SLOT, RADIO_SIM_STATE_SIMLOCK, liveSimLock));

    constexpr int32_t CES_SIMLOCK = 8;
    ASSERT_TRUE(notifications.PublishStateTransition({OBSERVED_SLOT,
        static_cast<int32_t>(IccSimStatus::ICC_CONTENT_PH_NET_PIN), CARD_USIM,
        static_cast<int32_t>(SimState::SIM_STATE_LOCKED), static_cast<int32_t>(LockReason::SIM_PN_PIN),
        CES_SIMLOCK, RADIO_SIM_STATE_SIMLOCK, false}));
    ASSERT_TRUE(notifications.DispatchNext());
    EXPECT_EQ(liveSimLock->simFrames_, (std::vector<std::pair<int32_t, int64_t>> {{RADIO_SIM_STATE_SIMLOCK, 0}}));
    EXPECT_FALSE(notifications.DispatchNext());

    const auto lateSimLock = std::make_shared<RecordingLegacyEventObserver>();
    ASSERT_TRUE(notifications.RegisterObserver(OBSERVED_SLOT, RADIO_SIM_STATE_SIMLOCK, lateSimLock));
    EXPECT_FALSE(notifications.DispatchNext());
    EXPECT_TRUE(lateSimLock->simFrames_.empty());

    const auto lateLocked = std::make_shared<RecordingLegacyEventObserver>();
    ASSERT_TRUE(notifications.RegisterObserver(OBSERVED_SLOT, RADIO_SIM_STATE_LOCKED, lateLocked));
    EXPECT_TRUE(notifications.DispatchNext());
    EXPECT_EQ(lateLocked->simFrames_,
        (std::vector<std::pair<int32_t, int64_t>> {{RADIO_SIM_STATE_LOCKED, OBSERVED_SLOT.simLegacySlotId_}}));

    ASSERT_TRUE(notifications.PublishStateTransition(ReportFor(OBSERVED_SLOT, true)));
    const auto afterReady = std::make_shared<RecordingLegacyEventObserver>();
    ASSERT_TRUE(notifications.RegisterObserver(OBSERVED_SLOT, RADIO_SIM_STATE_LOCKED, afterReady));
    EXPECT_FALSE(notifications.DispatchNext());
    EXPECT_TRUE(afterReady->simFrames_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.UnregistersGlobalAccountLoadedWithUncatalogedSlot
// business: Legacy account-loaded observers unsubscribe from a global route regardless of slot
// preconditions: Two observers subscribe from distinct known physical slots
// level: component_integration
// entry_type: direct_component
// production_entry: SimLegacyNotifications::UnregisterObserver
// production_source: infrastructure/compatibility/events/legacy_notifications.cpp
// call_chain: SimLegacyNotifications::UnregisterObserver → SimLegacyNotifications::ReportAccountLoaded → SimLegacyNotifications::DispatchNext
// test_doubles: RecordingNotificationHost; RecordingLegacyEventObserver
// assertions: Unregister with an uncataloged slot removes only the specified observer from global delivery
// breakpoints: infrastructure/compatibility/events/legacy_notifications.cpp#SimLegacyNotifications::UnregisterObserver
// coverage_boundary: Global subscription identity and subsequent account-loaded observer delivery
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, UnregistersGlobalAccountLoadedWithUncatalogedSlot)
{
    const auto catalog = MakeCatalog();
    RecordingNotificationHost host;
    SimLegacyNotifications notifications(catalog, host, LegacyEvents(), INITIAL_STATE);
    const auto removed = std::make_shared<RecordingLegacyEventObserver>();
    const auto retained = std::make_shared<RecordingLegacyEventObserver>();
    ASSERT_TRUE(notifications.RegisterObserver(OBSERVED_SLOT, RADIO_SIM_ACCOUNT_LOADED, removed));
    ASSERT_TRUE(notifications.RegisterObserver(NEIGHBOR_SLOT, RADIO_SIM_ACCOUNT_LOADED, retained));

    notifications.UnregisterObserver(INVALID_SLOT, RADIO_SIM_ACCOUNT_LOADED, removed);
    notifications.ReportAccountLoaded(NEIGHBOR_SLOT, true);
    while (notifications.DispatchNext()) {}

    EXPECT_TRUE(removed->simFrames_.empty());
    EXPECT_EQ(retained->simFrames_,
        (std::vector<std::pair<int32_t, int64_t>> {{RADIO_SIM_ACCOUNT_LOADED, NEIGHBOR_SLOT.simLegacySlotId_}}));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.RegistrationFailureAndSnapshot
// business: Binder allocation and attachment failures with snapshot-preserving unregister
// preconditions: Three wrappers for two Binder identities, with ordered injected platform failures
// level: component_integration
// entry_type: direct_component
// production_entry: SimAccountCallbackRegistry::NotifySimAccountChanged
// production_source: infrastructure/compatibility/events/account_callback_registry.cpp
// call_chain: SimAccountCallbackRegistry::NotifySimAccountChanged → SimAccountCallbackRegistry::Unregister
// test_doubles: FakeAccountNotificationHost; FakeRemoteAccountCallback
// assertions: Allocation failure leaves no record, attachment failure notifies, and unregister affects only later rounds
// breakpoints: infrastructure/compatibility/events/account_callback_registry.cpp#SimAccountCallbackRegistry::NotifySimAccountChanged
// coverage_boundary: Host attachment faults and reentrant callback delivery
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, RegistrationFailureAndSnapshot)
{
    FakeAccountNotificationHost host;
    SimAccountCallbackRegistry registry(host);
    const auto first = std::make_shared<FakeRemoteAccountCallback>(1);
    const auto duplicate = std::make_shared<FakeRemoteAccountCallback>(1);
    const auto second = std::make_shared<FakeRemoteAccountCallback>(2);
    host.simRejectAllocation_ = true;
    EXPECT_EQ(registry.Register(0, first), SimAccountCallbackResult::RecipientAllocationFailed);
    EXPECT_EQ(registry.Unregister(first), SimAccountCallbackResult::MissingCallback);
    host.simRejectAllocation_ = false;
    host.simRejectAttachment_ = true;
    ASSERT_EQ(registry.Register(0, first), SimAccountCallbackResult::Success);
    ASSERT_EQ(registry.Register(0, duplicate), SimAccountCallbackResult::Success);
    host.simRejectAttachment_ = false;
    ASSERT_EQ(registry.Register(0, second), SimAccountCallbackResult::Success);
    first->simOnChange_ = [&] {
        EXPECT_EQ(host.simUpdates_.load(), 0u);
        EXPECT_EQ(registry.Unregister(second), SimAccountCallbackResult::Success);
    };
    registry.NotifySimAccountChanged();
    EXPECT_EQ(host.simAttempts_.load(), 3u);
    EXPECT_EQ(host.simUpdates_.load(), 1u);
    EXPECT_EQ(first->simCalls_.load(), 1u);
    EXPECT_EQ(second->simCalls_.load(), 1u);
    EXPECT_EQ(duplicate->simCalls_.load(), 0u);
    EXPECT_EQ(registry.Unregister(first), SimAccountCallbackResult::Success);
    registry.NotifySimAccountChanged();
    EXPECT_EQ(second->simCalls_.load(), 1u);
    EXPECT_TRUE(registry.StopAcceptingAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.StopDuringRegistration
// business: Stop closes admission while an original death registration is still attaching
// preconditions: A deterministic platform attachment gate and a concurrent duplicate registration
// level: component_integration
// entry_type: direct_component
// production_entry: SimAccountCallbackRegistry::StopAcceptingAndDrain
// production_source: infrastructure/compatibility/events/account_callback_registry.cpp
// call_chain: SimAccountCallbackRegistry::StopAcceptingAndDrain → SimAccountCallbackRegistry::Register
// test_doubles: FakeAccountNotificationHost; FakeRemoteAccountCallback
// assertions: Stop observes the attachment still active, denies racing registration and drains after attachment returns
// breakpoints: infrastructure/compatibility/events/account_callback_registry.cpp#SimAccountCallbackRegistry::StopAcceptingAndDrain
// coverage_boundary: Deterministic Host interleaving with real registry mutex and platform handle ownership
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, StopDuringRegistration)
{
    FakeAccountNotificationHost host;
    SimAccountCallbackRegistry registry(host);
    const auto callback = std::make_shared<FakeRemoteAccountCallback>(1);
    std::promise<void> entered;
    std::promise<void> release;
    auto enteredFuture = entered.get_future();
    auto released = release.get_future();
    // Hold the platform attachment outside the registry mutex so Stop and the duplicate can enter.
    host.simDuringAttach_ = [&] {
        entered.set_value();
        EXPECT_EQ(released.wait_for(5s), std::future_status::ready);
    };
    auto pending = std::async(std::launch::async, [&] { return registry.Register(0, callback); });
    EXPECT_EQ(enteredFuture.wait_for(5s), std::future_status::ready);
    auto duplicate = std::async(std::launch::async, [&] { return registry.Register(7, callback); });
    EXPECT_EQ(duplicate.get(), SimAccountCallbackResult::Success);
    EXPECT_FALSE(registry.StopAcceptingAndDrain());
    EXPECT_EQ(registry.Register(7, callback), SimAccountCallbackResult::Stopped);
    release.set_value();
    EXPECT_EQ(pending.get(), SimAccountCallbackResult::Stopped);
    EXPECT_TRUE(registry.StopAcceptingAndDrain());
    EXPECT_EQ(host.simAttempts_.load(), 1u);
    host.Die(1);
    registry.NotifySimAccountChanged();
    EXPECT_EQ(callback->simCalls_.load(), 0u);
    EXPECT_EQ(host.simUpdates_.load(), 0u);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.DeathAndUnregisterDuringSnapshot
// business: Binder death and explicit removal during an admitted callback snapshot
// preconditions: Three registered callbacks with delivery paused in the first callback
// level: component_integration
// entry_type: direct_component
// production_entry: SimAccountCallbackRegistry::NotifySimAccountChanged
// production_source: infrastructure/compatibility/events/account_callback_registry.cpp
// call_chain: SimAccountCallbackRegistry::NotifySimAccountChanged → SimAccountCallbackRegistry::Unregister → SimAccountCallbackRegistry::StopAcceptingAndDrain
// test_doubles: FakeAccountNotificationHost; FakeRemoteAccountCallback
// assertions: Both removals complete during delivery and Stop waits for snapshot and Registry work to drain
// breakpoints: infrastructure/compatibility/events/account_callback_registry.cpp#SimAccountCallbackRegistry::NotifySimAccountChanged
// coverage_boundary: Host concurrency with controlled death delivery and a held callback
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, DeathAndUnregisterDuringSnapshot)
{
    FakeAccountNotificationHost host;
    SimAccountCallbackRegistry registry(host);
    const auto first = std::make_shared<FakeRemoteAccountCallback>(1);
    const auto second = std::make_shared<FakeRemoteAccountCallback>(2);
    const auto third = std::make_shared<FakeRemoteAccountCallback>(3);
    std::promise<void> entered;
    std::promise<void> release;
    auto enteredFuture = entered.get_future();
    auto released = release.get_future();
    // Pause after the registry copied every callback but before it reaches the two being removed.
    first->simOnChange_ = [&] {
        entered.set_value();
        EXPECT_EQ(released.wait_for(5s), std::future_status::ready);
    };
    ASSERT_EQ(registry.Register(0, first), SimAccountCallbackResult::Success);
    ASSERT_EQ(registry.Register(0, second), SimAccountCallbackResult::Success);
    ASSERT_EQ(registry.Register(0, third), SimAccountCallbackResult::Success);
    auto delivery = std::async(std::launch::async, [&] { registry.NotifySimAccountChanged(); });
    EXPECT_EQ(enteredFuture.wait_for(5s), std::future_status::ready);
    host.Die(second->RemoteIdentity());
    EXPECT_EQ(registry.Unregister(second), SimAccountCallbackResult::MissingCallback);
    EXPECT_EQ(registry.Unregister(third), SimAccountCallbackResult::Success);
    EXPECT_EQ(second->simCalls_.load(), 0u);
    EXPECT_EQ(third->simCalls_.load(), 0u);
    EXPECT_EQ(host.simUpdates_.load(), 0u);
    EXPECT_FALSE(registry.StopAcceptingAndDrain());

    release.set_value();
    delivery.get();
    EXPECT_TRUE(registry.StopAcceptingAndDrain());
    EXPECT_EQ(second->simCalls_.load(), 1u);
    EXPECT_EQ(third->simCalls_.load(), 1u);
    EXPECT_EQ(host.simUpdates_.load(), 1u);
    registry.NotifySimAccountChanged();
    EXPECT_EQ(host.simUpdates_.load(), 1u);
}
} // namespace OHOS::Telephony::MultiSim::Test
