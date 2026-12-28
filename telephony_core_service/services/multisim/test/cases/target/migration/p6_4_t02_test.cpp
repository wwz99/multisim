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

/** @file Exercise Monitor compatibility, the Account read boundary and public diagnostic projections. */
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>
#include <future>
#include <string>
#include <thread>

#include "../../shared/behavior_trace.h"
#include "../account/discovery/topology_test_ports.h"
#include "infrastructure/compatibility/events/service_events.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using Action = SimServiceAction;
using Change = SimServiceChange;
using Table = SimProviderTable;
using Stage = SimMatchStage;

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.Subscriptions
// business: P6.4-T02 双 SA 订阅、重复就绪、Registry 移除及 CES 撤销与恢复后的存量监听
// preconditions: 独立对象图，使用受控平台输入与返回时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimServiceEvents::OnAbility
// production_source: infrastructure/compatibility/events/service_events.cpp
// call_chain: SimServiceEvents::OnAbility → 检查输出及后继事件
// test_doubles: Host 提供受控事件和观测值
// assertions: 无 ready 时延迟重查，移除后双撤销且不补发通知
// breakpoints: infrastructure/compatibility/events/service_events.cpp#SimServiceEvents::OnAbility
// coverage_boundary: 仅 Host，真实平台重启、设备和外部消费者另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, Subscriptions)
{
    SimServiceEvents events;
    int watchers = 0;
    int subscriptions = 0;
    int added = 0;
    int replays = 0;
    const auto apply = [&](const SimServiceActions &actions) {
        for (auto action : actions) {
            watchers += action == Action::WATCH_CES || action == Action::WATCH_REGISTRY;
            watchers -= action == Action::UNWATCH_CES || action == Action::UNWATCH_REGISTRY;
            const bool adding = action == Action::SUBSCRIBE_READY || action == Action::SUBSCRIBE_SWITCH;
            added += adding;
            subscriptions += adding;
            subscriptions -= action == Action::UNSUBSCRIBE_READY || action == Action::UNSUBSCRIBE_SWITCH;
            replays += action == Action::REPLAY_REGISTRY;
        }
        return std::to_string(watchers) + "/" + std::to_string(added) + "/" + std::to_string(subscriptions);
    };
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    const auto initial = events.Init();
    trace.Check("Subscribe", "init", "init", "2/0/0", apply(initial));
    int attempts = std::count(initial.begin(), initial.end(), Action::REGISTER_NOTIFICATIONS);
    SimRegistrationRetry boot;
    ASSERT_EQ(events.FinishRegistration(false, boot), SimServiceActions {Action::RETRY_REGISTRATION});
    EXPECT_TRUE(events.Init().empty());
    apply(events.OnAbility(Change::REGISTRY_ADDED));
    auto subscriptionsAdded = events.OnAbility(Change::CES_ADDED);
    EXPECT_EQ(subscriptionsAdded, (SimServiceActions {Action::SUBSCRIBE_READY, Action::SCHEDULE_OPKEY_CHECK,
        Action::SUBSCRIBE_SWITCH}));
    apply(subscriptionsAdded);
    trace.Check("Subscribe", "repeat", "registry+ ces+ ces+", "2/2/2", apply(events.OnAbility(Change::CES_ADDED)));
    const auto timeout = events.OnDelayedOpKeyCheck();
    EXPECT_EQ(timeout, (SimServiceActions {Action::CANCEL_OPKEY_CHECK, Action::CHECK_DATA_SHARE_ERROR,
        Action::CANCEL_REGISTRATION_RETRY, Action::REGISTER_NOTIFICATIONS}));
    attempts += std::count(timeout.begin(), timeout.end(), Action::REGISTER_NOTIFICATIONS);
    SimRegistrationRetry next;
    EXPECT_TRUE(events.FinishRegistration(true, next).empty());
    trace.Check("Subscribe", "timeout", "delayed check before ready", "2/0/0",
        std::to_string(attempts) + "/" + std::to_string(!events.OnDelayedOpKeyCheck().empty()) + "/" +
        std::to_string(!events.OnRegistrationRetry(boot).empty()));
    trace.Check("Subscribe", "registry-down", "registry-", "2/2/2", apply(events.OnAbility(Change::REGISTRY_REMOVED)));
    trace.Check("Subscribe", "removed", "ces-", "0/2/0", apply(events.OnAbility(Change::CES_REMOVED)));
    apply(events.OnAbility(Change::CES_ADDED));
    trace.Check("Subscribe", "restarted", "ces+ registry+", "0/2/0", apply(events.OnAbility(Change::REGISTRY_ADDED)));
    EXPECT_EQ(replays, 1);
    EXPECT_TRUE(events.Stop().empty());
    trace.Publish(0, 748959862723453663ULL);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.Users
// business: P6.4-T02 就绪前用户、失败重试替换、用户 0、100、-1 及非主用户轮换的实际重载次数
// preconditions: 独立对象图，使用受控平台输入与返回时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimServiceEvents::OnUserSwitched
// production_source: infrastructure/compatibility/events/service_events.cpp
// call_chain: SimServiceEvents::OnUserSwitched → 检查输出及后继事件
// test_doubles: Host 提供受控事件和观测值
// assertions: 区分检查条件和用户记录条件，核对重试对卡状态的影响
// breakpoints: infrastructure/compatibility/events/service_events.cpp#SimServiceEvents::OnUserSwitched
// coverage_boundary: 仅 Host，真实平台重启、设备和外部消费者另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, Users)
{
    SimServiceEvents events;
    int attempts = 0;
    int resets = 0;
    bool retry = false;
    SimRegistrationRetry ticket;
    const auto observe = [&](const SimServiceActions &actions) {
        for (auto action : actions) {
            if (action == Action::CANCEL_REGISTRATION_RETRY) {
                retry = false;
            } else if (action == Action::REGISTER_NOTIFICATIONS) {
                SimRegistrationRetry scheduled;
                const auto outcome = events.FinishRegistration(++attempts > 1, scheduled);
                if (scheduled.simSequence_ != 0) {
                    ticket = scheduled;
                }
                retry = outcome == SimServiceActions {Action::RETRY_REGISTRATION};
            } else if (action == Action::RESET_OPKEY) {
                ++resets;
            }
        }
        return std::to_string(attempts) + "/" + std::to_string(resets) + "/" + std::to_string(retry);
    };
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    trace.Check("Switch", "early", "switch 101", "0/0/0", observe(events.OnUserSwitched(101)));
    trace.Check("Switch", "retry", "ready -1 after 101", "1/0/1",
        observe(events.OnDataShareReady(-1, SimReadyPublisher::SYSTEM)));
    trace.Check("Switch", "zero", "switch 0", "2/0/0", observe(events.OnUserSwitched(0)));
    EXPECT_TRUE(events.OnRegistrationRetry(ticket).empty());
    observe(events.OnDataShareReady(100, SimReadyPublisher::SYSTEM));
    trace.Check("Switch", "normal", "ready 100 switch 100", "2/0/0", observe(events.OnUserSwitched(100)));
    trace.Check("Switch", "negative", "switch -1", "2/1/0", observe(events.OnUserSwitched(-1)));
    for (int user : {101, 101, 102, 103, 101}) {
        observe(events.OnUserSwitched(user));
    }
    trace.Check("Switch", "evicted", "101 101 102 103 101", "2/5/0", observe({}));
    events.ClearUserRecords();
    trace.Check("Switch", "cleared", "clear 101", "2/6/0", observe(events.OnUserSwitched(101)));
    trace.Publish(0, 3963478606192343065ULL);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.Provider
// business: P6.4-T02 创建 URI、等待参数、业务 URI 与 OPKEY 创建失败标志
// preconditions: 独立对象图，使用受控平台输入与返回时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimServiceEvents::ProviderRoute
// production_source: infrastructure/compatibility/events/service_events.cpp
// call_chain: SimServiceEvents::ProviderRoute → 检查输出及后继事件
// test_doubles: Host 提供受控事件和观测值
// assertions: 用户切换不得改写创建 URI 或污染业务路径
// breakpoints: infrastructure/compatibility/events/service_events.cpp#SimServiceEvents::ProviderRoute
// coverage_boundary: 仅 Host，真实平台重启、设备和外部消费者另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, Provider)
{
    SimServiceEvents events;
    const auto sim = events.ProviderRoute(Table::SIM);
    std::string requests;
    for (const auto &route : {sim, events.ProviderRoute(Table::SIM, 7)}) {
        requests += std::string(route.simCreateUri_) + ":" + std::to_string(route.simWaitSeconds_) + "/";
        events.OnCreatorFailure(Table::SIM);
        EXPECT_FALSE(events.HasProviderError());
    }
    events.OnUserSwitched(202);
    const auto opkey = events.ProviderRoute(Table::OPKEY, 8);
    requests += std::string(opkey.simCreateUri_) + ":" +
        std::to_string(opkey.simWaitSeconds_) + "/";
    events.OnCreatorFailure(Table::OPKEY);
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    trace.Check("Create", "routes", "sim default sim 7 opkey 8",
        "datashare:///com.ohos.simability?user=100:2/datashare:///com.ohos.simability?user=100:7/"
        "datashare:///com.ohos.opkeyability?user=100:8/", requests);
    trace.Check("Create", "failure", "creator null", "1", std::to_string(events.HasProviderError()));
    trace.Check("Create", "queries", "sim opkey query",
        "datashare:///com.ohos.simability/sim/sim_info datashare:///com.ohos.opkeyability/opkey/opkey_info",
        std::string(sim.simQueryUri_) + " " + std::string(opkey.simQueryUri_));
    trace.Publish(0, 10057780264107770340ULL);
}

/**
 * @brief Format the same seven observed statistic fields as the Legacy diagnostic sink.
 * @param[in] statistics Real accumulator for this scenario.
 * @param[in] slot Catalog slot named in the report.
 * @return Masks, reason and four match fields, or an explicit missing marker.
 */
std::string ReadMatchReport(const SimMatchStatistics &statistics, SimSlotId slot)
{
    const auto row = statistics.Read(slot);
    if (!row) {
        return "missing";
    }
    return std::to_string(row->simFiles_) + ":" + std::to_string(static_cast<int>(row->simReason_)) + ":" +
        std::to_string(row->simStages_) + ":" + std::to_string(row->simFailures_) + ":" + row->simSpn_ +
        "/" + row->simGid1_ + "/" + row->simGid2_ + "/" + row->simMccMnc_;
}

/** @brief Parameter snapshots for two trackers receiving the same slot-one update. */
struct SwitchObservation final {
    SimConfigInput simSlot_ {{1}, {1}, SimConfigEvent::CONFIG_UPDATE, true, false};
    SimConfigInput simNeighbor_ {{0}, {1}, SimConfigEvent::CONFIG_UPDATE, true, false};
    unsigned simResets_ = 0;
};

/**
 * @brief Deliver to the wrong tracker first so a premature error clear is observable.
 * @param[in,out] events Live Monitor with an outstanding OpKey Creator failure.
 * @param[in,out] statistics Slot reports shared with the two trackers.
 * @param[in,out] state Parameter values updated only by returned Owner instructions.
 * @return Effects from the matching tracker.
 */
SimConfigEffects DispatchUpdate(SimServiceEvents &events, SimMatchStatistics &statistics, SwitchObservation &state)
{
    auto &neighbor = state.simNeighbor_;
    const auto foreign = events.OnConfigEvent(neighbor, statistics);
    if (foreign.simClearBlockBeforeLoad_) {
        neighbor.simBlocked_ = false;
    }
    EXPECT_TRUE(neighbor.simBlocked_);
    EXPECT_EQ(foreign.simLoad_, SimConfigLoad::NONE);
    EXPECT_FALSE(foreign.simResetCacheAndError_);
    EXPECT_FALSE(foreign.simClearUpdateAfterLoad_);
    EXPECT_TRUE(events.HasProviderError());
    EXPECT_EQ(ReadMatchReport(statistics, {0}), "0:0:0:0:///");
    EXPECT_EQ(ReadMatchReport(statistics, {1}), "0:0:6400:0:///");
    const auto update = events.OnConfigEvent(state.simSlot_, statistics);
    if (update.simClearBlockBeforeLoad_) {
        state.simSlot_.simBlocked_ = false;
    }
    return update;
}

/**
 * @brief Relay only reset requests issued by a real switch and notifications from a loaded file.
 * @param[in,out] events Monitor receiving the user event.
 * @param[in,out] statistics Catalog and tracker reports.
 * @param[in,out] state Reset count and both trackers' parameter snapshots.
 * @param[in] user Active user at dispatch.
 * @param[in] subscribed Whether the existing observer list has a tracker subscriber.
 * @return Loader effects if a notification reached that subscriber.
 */
SimConfigEffects DispatchSwitch(SimServiceEvents &events, SimMatchStatistics &statistics, SwitchObservation &state,
    int user, bool subscribed)
{
    SimConfigEffects load;
    for (const auto action : events.OnUserSwitched(user)) {
        if (action != Action::RESET_OPKEY) {
            continue;
        }
        const auto reset = events.OnOpKeyReset();
        EXPECT_EQ(reset, (SimServiceActions {Action::CANCEL_OPKEY_CHECK, Action::UPDATE_ALL_OPKEY_CONFIGS,
            Action::RECORD_DATA_SHARE_RESET}));
        for (const auto effect : reset) {
            if (effect == Action::RECORD_DATA_SHARE_RESET) {
                ++state.simResets_;
            } else if (effect == Action::UPDATE_ALL_OPKEY_CONFIGS) {
                const auto file = events.OnFileReset({{1}, true, false, true, state.simSlot_.simBlocked_}, statistics);
                EXPECT_TRUE(file.simNotifyTracker_);
                EXPECT_FALSE(file.simWriteUpdate_);
                EXPECT_FALSE(file.simClearBlock_);
                EXPECT_FALSE(file.simResetDataShareError_);
                if (file.simNotifyTracker_ && subscribed) {
                    load = DispatchUpdate(events, statistics, state);
                }
            }
        }
    }
    return load;
}

/**
 * @brief Verify blocked events followed by the first subscribed switch and Records load.
 * @param[in,out] events Initialized Monitor borrowing the current Host lifetime.
 * @param[in,out] statistics Reports for both slots.
 * @param[in,out] trace Target observations for the configuration scenario.
 */
void CheckSwitchedLoad(SimServiceEvents &events, SimMatchStatistics &statistics, SimGuard::BehaviorTrace &trace)
{
    SwitchObservation state;
    EXPECT_EQ(DispatchSwitch(events, statistics, state, 101, false).simLoad_, SimConfigLoad::NONE);
    SimConfigInput records {{1}, {0}, SimConfigEvent::RECORDS_LOADED, true, false};
    EXPECT_EQ(events.OnConfigEvent(records, statistics).simLoad_, SimConfigLoad::NONE);
    trace.Check("Tracker", "neighbor", "slot 1 receives slot 0", "0:0:0:0:///", ReadMatchReport(statistics, {1}));
    records.simEventSlot_ = {1};
    EXPECT_EQ(events.OnConfigEvent(records, statistics).simLoad_, SimConfigLoad::NONE);
    const auto blocked = events.OnConfigEvent({{1}, {1}, SimConfigEvent::OPKEY_LOADED, true, false}, statistics);
    EXPECT_EQ(blocked.simLoad_, SimConfigLoad::NONE);
    trace.Check("Tracker", "blocked", "block 1 switch 101 records opkey", "0:0:6400:0:///",
        ReadMatchReport(statistics, {1}));
    events.OnCreatorFailure(Table::OPKEY);
    EXPECT_TRUE(events.NeedsOpKeyRecovery(false, false));
    trace.Check("Tracker", "cancel", "switch before delayed check", "1/0",
        std::to_string(state.simResets_) + "/" + std::to_string(!events.OnDelayedOpKeyCheck().empty()));
    const auto update = DispatchSwitch(events, statistics, state, 102, true);
    const auto &slot = state.simSlot_;
    const auto &neighbor = state.simNeighbor_;
    trace.Check("Tracker", "switched-load", "switch 102 loaded slot 1", "2/1/false/true/0:3:6400:0:///",
        std::to_string(state.simResets_) + "/" + std::to_string(update.simResetCacheAndError_) + "/" +
        (slot.simBlocked_ ? "true" : "false") + "/" + (neighbor.simBlocked_ ? "true" : "false") + "/" +
        ReadMatchReport(statistics, {1}));
    EXPECT_TRUE(update.simResetCacheAndError_);
    EXPECT_TRUE(update.simClearBlockBeforeLoad_);
    EXPECT_FALSE(events.HasProviderError());
    EXPECT_FALSE(events.NeedsOpKeyRecovery(false, false));
    EXPECT_TRUE(events.NeedsOpKeyRecovery(true, false));
    EXPECT_TRUE(events.NeedsOpKeyRecovery(false, true));
    EXPECT_EQ(update.simLoad_, SimConfigLoad::UPDATE);
    records.simBlocked_ = !update.simClearBlockBeforeLoad_;
    EXPECT_EQ(events.OnConfigEvent(records, statistics).simLoad_, SimConfigLoad::LOADED);
    trace.Check("Tracker", "update", "config update then records", "0:3:6400:0:///", ReadMatchReport(statistics, {1}));
    records.simUpdatePending_ = true;
    const auto pending = events.OnConfigEvent(records, statistics);
    EXPECT_EQ(pending.simLoad_, SimConfigLoad::UPDATE);
    EXPECT_TRUE(pending.simClearUpdateAfterLoad_);
    EXPECT_EQ(ReadMatchReport(statistics, {0}), "0:0:0:0:///");
}

/**
 * @brief Check the cache, ordinary loader and absent-card branches.
 * @param[in,out] events Live configuration dispatcher.
 * @param[in,out] statistics Reports from the switch and OpKey events.
 * @param[in,out] trace Target observations for the configuration scenario.
 */
void CheckOpKeyResults(SimServiceEvents &events, SimMatchStatistics &statistics, SimGuard::BehaviorTrace &trace)
{
    statistics.Reset({1}, 2);
    SimConfigInput opkey {{1}, {1}, SimConfigEvent::OPKEY_LOADED, false, true, {"test", "net"}, true};
    const auto valid = events.OnConfigEvent(opkey, statistics);
    ASSERT_TRUE(valid.simWriteMatch_);
    EXPECT_EQ(valid.simRoute_, SimConfigRoute::CACHE);
    EXPECT_EQ(valid.simLoad_, SimConfigLoad::UPDATE);
    trace.Check("Tracker", "valid", "key and name cache update", "test/net/false/0:1:512:0:///",
        valid.simWriteMatch_->simKey_ + "/" + valid.simWriteMatch_->simName_ + "/" +
        (valid.simClearUpdateAfterLoad_ ? "false" : "true") + "/" + ReadMatchReport(statistics, {1}));
    opkey.simMatch_.simName_.clear();
    const auto invalid = events.OnConfigEvent(opkey, statistics);
    ASSERT_TRUE(invalid.simWriteMatch_);
    EXPECT_EQ(invalid.simRoute_, SimConfigRoute::LOADER);
    EXPECT_EQ(invalid.simLoad_, SimConfigLoad::UPDATE);
    trace.Check("Tracker", "invalid", "missing name card present", "1/1/false/0:1:1536:0:///",
        std::to_string(invalid.simWriteMatch_->simKey_.empty()) + "/" +
        std::to_string(invalid.simWriteMatch_->simName_.empty()) + "/" +
        (invalid.simClearUpdateAfterLoad_ ? "false" : "true") + "/" + ReadMatchReport(statistics, {1}));
    const auto absent = events.OnConfigEvent(
        {{0}, {0}, SimConfigEvent::OPKEY_LOADED, false, true, {"", "net"}, false}, statistics);
    ASSERT_TRUE(absent.simWriteMatch_);
    EXPECT_EQ(absent.simLoad_, SimConfigLoad::NONE);
    trace.Check("Tracker", "absent", "missing key card absent", "1/1/true/0:1:0:0:///",
        std::to_string(absent.simWriteMatch_->simKey_.empty()) + "/" +
        std::to_string(absent.simWriteMatch_->simName_.empty()) + "/" +
        (absent.simClearUpdateAfterLoad_ ? "false" : "true") + "/" + ReadMatchReport(statistics, {0}));
}

/**
 * @brief Apply file instructions and carry their resulting parameters into the next Records event.
 * @param[in,out] events Live Monitor receiving the file result and subsequent tracker event.
 * @param[in,out] statistics Slot reports used to detect premature tracker dispatch.
 * @param[in] blocked Initial block state. The previous update value is its opposite.
 * @param[in,out] trace Target observations for the configuration scenario.
 */
void CheckUnloadedReset(SimServiceEvents &events, SimMatchStatistics &statistics, bool blocked,
    SimGuard::BehaviorTrace &trace)
{
    statistics.Reset({1}, 2);
    events.OnCreatorFailure(Table::OPKEY);
    EXPECT_TRUE(events.HasProviderError());
    const auto reset = events.OnFileReset({{1}, true, false, false, blocked}, statistics);
    EXPECT_FALSE(reset.simNotifyTracker_);
    EXPECT_EQ(reset.simWriteUpdate_, blocked);
    EXPECT_EQ(reset.simClearBlock_, blocked);
    EXPECT_TRUE(reset.simResetDataShareError_);
    EXPECT_FALSE(events.HasProviderError());
    EXPECT_FALSE(events.NeedsOpKeyRecovery(false, false));
    SimConfigInput records {{1}, {1}, SimConfigEvent::RECORDS_LOADED, blocked && !reset.simClearBlock_,
        reset.simWriteUpdate_.value_or(!blocked)};
    const auto before = std::string(records.simUpdatePending_ ? "true" : "false") + "/" +
        (records.simBlocked_ ? "true" : "false") + "/" + std::to_string(events.HasProviderError()) + "/" +
        ReadMatchReport(statistics, {1});
    const auto loaded = events.OnConfigEvent(records, statistics);
    EXPECT_EQ(loaded.simLoad_, blocked ? SimConfigLoad::UPDATE : SimConfigLoad::LOADED);
    EXPECT_EQ(loaded.simClearUpdateAfterLoad_, blocked);
    if (loaded.simClearUpdateAfterLoad_) {
        records.simUpdatePending_ = false;
    }
    const auto result = before + "/" + (records.simUpdatePending_ ? "true" : "false") + "/" +
        ReadMatchReport(statistics, {1});
    if (blocked) {
        trace.Check("Tracker", "unloaded-blocked", "blocked file reset then records",
            "true/false/0/0:0:0:0:////false/0:2:2048:0:///", result);
    } else {
        trace.Check("Tracker", "unloaded-open", "open file reset then records",
            "false/false/0/0:0:0:0:////false/0:2:2048:0:///", result);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.Config
// business: P6.4-T02 用户切换期间逐槽参数阻塞、更新解锁及统计原因
// preconditions: 独立对象图，使用受控平台输入与返回时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimServiceEvents::OnConfigEvent
// production_source: infrastructure/compatibility/events/service_events.cpp
// call_chain: SimServiceEvents::OnConfigEvent → 检查输出及后继事件
// test_doubles: Host 提供受控事件和观测值
// assertions: 用户切换经已订阅文件触发加载，区分缓存、普通加载、无卡、错槽事件和未加载文件的参数与错误清理
// breakpoints: infrastructure/compatibility/events/service_events.cpp#SimServiceEvents::OnConfigEvent
// coverage_boundary: 仅 Host，真实平台重启、设备和外部消费者另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, Config)
{
    TopologyDiscoveryTestFixture rig;
    SimMatchStatistics statistics(rig.simCatalog_);
    SimServiceEvents events;
    events.Init();
    events.OnAbility(Change::CES_ADDED);
    SimRegistrationRetry boot;
    EXPECT_TRUE(events.FinishRegistration(true, boot).empty());
    events.OnDataShareReady(100, SimReadyPublisher::SYSTEM);
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    CheckSwitchedLoad(events, statistics, trace);
    ASSERT_NO_FATAL_FAILURE(CheckOpKeyResults(events, statistics, trace));
    CheckUnloadedReset(events, statistics, true, trace);
    CheckUnloadedReset(events, statistics, false, trace);
    trace.Publish(0, 13778688941050746037ULL);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.FileResetIsolation
// business: P6.4-T02 文件复位与配置通知的边界
// preconditions: 独立对象图，使用受控平台输入与返回时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimServiceEvents::OnFileReset
// production_source: infrastructure/compatibility/events/service_events.cpp
// call_chain: SimServiceEvents::OnFileReset → 检查输出及后继事件
// test_doubles: Host 提供受控事件和观测值
// assertions: 无观察者、未知槽和停止后无回执，错槽不清除错误，合法同槽更新才解除阻塞
// breakpoints: infrastructure/compatibility/events/service_events.cpp#SimServiceEvents::OnFileReset
// coverage_boundary: 仅 Host，真实平台重启、设备和外部消费者另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, FileResetIsolation)
{
    TopologyDiscoveryTestFixture rig;
    SimMatchStatistics statistics(rig.simCatalog_);
    SimServiceEvents events;
    events.Init();
    events.OnCreatorFailure(Table::OPKEY);
    const auto expectIgnored = [&](const SimFileResetInput &input) {
        const auto effect = events.OnFileReset(input, statistics);
        EXPECT_FALSE(effect.simNotifyTracker_);
        EXPECT_FALSE(effect.simWriteUpdate_);
        EXPECT_FALSE(effect.simClearBlock_);
        EXPECT_FALSE(effect.simResetDataShareError_);
        EXPECT_TRUE(events.HasProviderError());
    };
    expectIgnored({{0}, false, false, false, true});
    expectIgnored({{99}, true, false, false, true});
    const auto opkey = events.OnFileReset({{0}, true, true, false, true}, statistics);
    EXPECT_TRUE(opkey.simNotifyTracker_);
    EXPECT_FALSE(opkey.simResetDataShareError_);
    EXPECT_FALSE(opkey.simWriteUpdate_);
    EXPECT_FALSE(opkey.simClearBlock_);
    SimConfigInput update {{1}, {0}, SimConfigEvent::CONFIG_UPDATE, true, false};
    const auto foreign = events.OnConfigEvent(update, statistics);
    EXPECT_FALSE(foreign.simClearBlockBeforeLoad_);
    EXPECT_FALSE(foreign.simResetCacheAndError_);
    EXPECT_EQ(foreign.simLoad_, SimConfigLoad::NONE);
    EXPECT_TRUE(events.HasProviderError());
    update.simTrackerSlot_ = {0};
    const auto own = events.OnConfigEvent(update, statistics);
    EXPECT_TRUE(own.simClearBlockBeforeLoad_);
    EXPECT_TRUE(own.simResetCacheAndError_);
    EXPECT_EQ(own.simLoad_, SimConfigLoad::UPDATE);
    EXPECT_FALSE(events.HasProviderError());
    events.OnCreatorFailure(Table::OPKEY);
    events.Stop();
    expectIgnored({{1}, true, false, false, true});
    expectIgnored({{1}, true, true, true, false});
    update.simEventSlot_ = {1};
    update.simTrackerSlot_ = {1};
    const auto late = events.OnConfigEvent(update, statistics);
    EXPECT_EQ(late.simLoad_, SimConfigLoad::NONE);
    EXPECT_FALSE(late.simResetCacheAndError_);
    EXPECT_FALSE(late.simClearBlockBeforeLoad_);
    EXPECT_TRUE(events.HasProviderError());
    EXPECT_EQ(ReadMatchReport(statistics, {1}), "0:0:0:0:///");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.Match
// business: P6.4-T02 SIM_MATCH 文件、阶段和失败位图、发送 OPC 后失败掩码及邻槽
// preconditions: 独立对象图，使用受控平台输入与返回时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimMatchStatistics::RecordStage
// production_source: infrastructure/compatibility/events/legacy_diagnostics.cpp
// call_chain: SimMatchStatistics::RecordStage → 检查输出及后继事件
// test_doubles: Host 提供受控事件和观测值
// assertions: 核对成功和失败两种发送及掩码上界
// breakpoints: infrastructure/compatibility/events/legacy_diagnostics.cpp#SimMatchStatistics::RecordStage
// coverage_boundary: 仅 Host，真实平台重启、设备和外部消费者另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, Match)
{
    TopologyDiscoveryTestFixture rig;
    SimMatchStatistics statistics(rig.simCatalog_);
    statistics.RecordFile({1}, SimMatchField::SPN, "test");
    statistics.RecordFile({1}, SimMatchField::GID1, "a");
    statistics.RecordFile({1}, SimMatchField::GID2, "b");
    statistics.RecordFile({1}, SimMatchField::MCCMNC, "00101");
    statistics.RecordStage({1}, Stage::SIM_HELPER_FAILED);
    statistics.RecordStage({1}, Stage::SIM_QUERY_FAILED);
    statistics.RecordStage({0}, Stage::OPC_SEND_FAILED);
    statistics.RecordStage({1}, static_cast<Stage>(32));
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    trace.Check("Report", "failures", "slot 1 spn gid1 gid2 mccmnc stages 1 3 32",
        "60:0:10:10:test/a/b/00101", ReadMatchReport(statistics, {1}));
    statistics.RecordStage({1}, Stage::OPC_SEND_FAILED);
    trace.Check("Report", "send-failed", "send failed 1", "60:0:2097162:2097152:test/a/b/00101",
        ReadMatchReport(statistics, {1}));
    statistics.RecordStage({1}, Stage::OPC_SENT);
    trace.Check("Report", "sent", "send success 1", "60:0:3145738:0:test/a/b/00101", ReadMatchReport(statistics, {1}));
    trace.Check("Report", "other", "read slot 0", "0:0:2097152:2097152:///", ReadMatchReport(statistics, {0}));
    trace.Publish(0, 3983821326645107968ULL);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.Dump
// business: P6.4-T02 帮助、耗时、有卡槽逐字段输出、空信号及标识省略
// preconditions: 独立对象图，使用受控平台输入与返回时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimLegacyDiagnostics::Dump
// production_source: infrastructure/compatibility/events/legacy_diagnostics.cpp
// call_chain: SimLegacyDiagnostics::Dump → 检查输出及后继事件
// test_doubles: Host 提供受控事件和观测值
// assertions: 核对无卡槽、UTF-8 名称和输出字段白名单
// breakpoints: infrastructure/compatibility/events/legacy_diagnostics.cpp#SimLegacyDiagnostics::Dump
// coverage_boundary: 仅 Host，真实平台重启、设备和外部消费者另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, Dump)
{
    const auto result = SimLegacyDiagnostics::Dump({20, 32, 12},
        {{{0}, false, false, false, 5, -1, 1, "hidden", "absent", 0, 0},
            {{1}, true, true, true, {}, 20, 2, "测试", "TestNet", 9, 1}});
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    const auto time = result.find("Ohos core_service");
    ASSERT_NE(time, std::string::npos);
    trace.Observe("Dump", "help", "core info", result.substr(0, time));
    trace.Check("Dump", "fields", "absent 0 locked 1 empty signal",
        "Ohos core_service service:\nBindTime = 20\nEndTime = 32\nSpendTime = 12\n"
        "SlotId = 1\nIsSimActive = TRUE\nIsNrSupported = TRUE\nSignalLevel = \nCardType = SINGLE_MODE_USIM_CARD\n"
        "SimState = SIM_STATE_LOCKED\nSpn = 测试\nOperatorName = TestNet\nPsRadioTech = RADIO_TECHNOLOGY_LTE\n"
        "CsRadioTech = RADIO_TECHNOLOGY_GSM\n\n", result.substr(time));
    for (const auto *hidden : {"ICCID", "IMSI", "MSISDN", "Number", "hidden", "SlotId = 0"}) {
        EXPECT_EQ(result.find(hidden), std::string::npos);
    }
    trace.Publish(0, 1975518351883368787ULL);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.RecheckBudgetAndPermission
// business: P6.4-T02 校验发布方权限与注册重试上限
// preconditions: 独立对象图，使用受控平台输入与返回时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimServiceEvents::OnDataShareReady
// production_source: infrastructure/compatibility/events/service_events.cpp
// call_chain: SimServiceEvents::OnDataShareReady → 检查输出及后继事件
// test_doubles: Host 提供受控事件和观测值
// assertions: 拒绝未授权事件，三次失败后等新的合法事件再尝试
// breakpoints: infrastructure/compatibility/events/service_events.cpp#SimServiceEvents::OnDataShareReady
// coverage_boundary: 仅 Host，真实平台重启、设备和外部消费者另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, RecheckBudgetAndPermission)
{
    SimServiceEvents events;
    EXPECT_TRUE(events.OnDataShareReady(100, SimReadyPublisher::DENIED).empty());
    EXPECT_TRUE(events.OnUserSwitched(-1).empty());
    EXPECT_TRUE(events.OnDataShareReady(-1, SimReadyPublisher::SYSTEM).empty());
    EXPECT_EQ(events.OnDataShareReady(0, SimReadyPublisher::SYSTEM),
        (SimServiceActions {Action::CHECK_DATA_SHARE_ERROR, Action::CANCEL_REGISTRATION_RETRY,
            Action::REGISTER_NOTIFICATIONS, Action::CHECK_REBOOT_PRESENCE}));
    SimRegistrationRetry retry;
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        EXPECT_EQ(events.FinishRegistration(false, retry), SimServiceActions {Action::RETRY_REGISTRATION});
        EXPECT_EQ(events.OnRegistrationRetry(retry), SimServiceActions {Action::REGISTER_NOTIFICATIONS});
        EXPECT_TRUE(events.OnRegistrationRetry(retry).empty());
    }
    EXPECT_TRUE(events.FinishRegistration(false, retry).empty());
    EXPECT_TRUE(events.OnRegistrationRetry(retry).empty());
    EXPECT_EQ(events.OnUserSwitched(100, SimNormalUserChange::CHANGED),
        (SimServiceActions {Action::CHECK_DATA_SHARE_ERROR, Action::CANCEL_REGISTRATION_RETRY,
            Action::REGISTER_NOTIFICATIONS, Action::RESET_OPKEY}));
    EXPECT_TRUE(events.FinishRegistration(true, retry).empty());
    EXPECT_EQ(events.OnDataShareReady(100, SimReadyPublisher::SYSTEM),
        (SimServiceActions {Action::CHECK_DATA_SHARE_ERROR, Action::CANCEL_REGISTRATION_RETRY,
            Action::CHECK_REBOOT_PRESENCE}));
}

/**
 * @brief Prepare one complete image with an observable Account name and a Role Assignment fragment.
 * @param[in] request View and original Owner ticket.
 * @param[in] name Controlled name representing the sampled source.
 * @return Sparse account image including its original ticket and role columns.
 */
SimAccountLoadResult MakeUserImage(const SimReloadRequest &request, const std::u16string &name)
{
    const auto &ticket = request.simStoreRequest_;
    return {ticket, 0, true, true, {{{41}, kRaw1, SimSlotId {1}, name, u"", true, 2, {}}},
        {{{41}, true, false, false, true}}, SimAccountLoadImage {ticket, {1, 2}, ReloadAllFields, true, true}};
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.SwitchRetiresBothViewsAndRoles
// business: P6.4-T02 双视图取票后切换来源并返回原用户
// preconditions: 独立对象图，使用受控平台输入与返回时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimServiceEvents::FilterRead
// production_source: infrastructure/compatibility/events/service_events.cpp
// call_chain: SimServiceEvents::FilterRead → 检查输出及后继事件
// test_doubles: Host 提供受控事件和观测值
// assertions: 原读失效且角色不变，另一视图保持新值
// breakpoints: infrastructure/compatibility/events/service_events.cpp#SimServiceEvents::FilterRead
// coverage_boundary: 仅 Host，真实平台重启、设备和外部消费者另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, SwitchRetiresBothViewsAndRoles)
{
    for (auto stale : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        TopologyDiscoveryTestFixture rig;
        auto &topology = rig.simTopology_;
        SimServiceEvents events;
        const bool historical = stale == SimAccountReadView::Historical;
        const auto other = historical ? SimAccountReadView::Current : SimAccountReadView::Historical;
        events.OnUserSwitched(101);
        const auto old = topology.PrepareAccountReload(stale);
        const auto original = events.BeginRead(old.simStoreRequest_);
        ASSERT_TRUE(original);
        // Sample the old Provider before switching. No newer ticket is issued for its view.
        auto delayed = MakeUserImage(old, u"stale");
        const auto replay = delayed;
        events.OnUserSwitched(102);
        const auto current = topology.PrepareAccountReload(other);
        const auto source = events.BeginRead(current.simStoreRequest_);
        ASSERT_TRUE(source);
        auto image = MakeUserImage(current, u"new");
        events.FilterRead(*source, image);
        ASSERT_EQ(topology.AcceptAccountReload(current, image).simRoles_, SimRoleReloadDisposition::Accepted);
        const auto revision = rig.simService_.ReadRoleProjectionRevision(historical);
        // Returning to the same numeric user must not revive the earlier source.
        events.OnUserSwitched(101);
        events.FilterRead(*original, delayed);
        EXPECT_FALSE(delayed.simComplete_);
        EXPECT_FALSE(delayed.simRoleColumnsValid_);
        const auto result = topology.AcceptAccountReload(old, delayed);
        EXPECT_FALSE(result.simAccounts_.simAcceptedAttempt_);
        EXPECT_EQ(result.simRoles_, SimRoleReloadDisposition::Rejected);
        EXPECT_FALSE(topology.AcceptAccountReload(old, replay).simAccounts_.simAcceptedAttempt_);
        EXPECT_FALSE(topology.ReadAccount({41}, stale));
        EXPECT_EQ(rig.simService_.ReadRoleProjectionRevision(historical), revision);
        ASSERT_TRUE(topology.ReadAccount({41}, other));
        EXPECT_EQ(topology.ReadAccount({41}, other)->simDisplayName_, u"new");
        EXPECT_EQ(rig.simService_.ReadStoredAccountRoles({41}, !historical), image.simStoredRoles_.front());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.ReplacedTimers
// business: P6.4-T02 延迟检查与注册重试交错
// preconditions: 独立的 Monitor 实例与可控的配置输入
// level: service_integration
// entry_type: direct_service
// production_entry: SimServiceEvents::OnDelayedOpKeyCheck
// production_source: infrastructure/compatibility/events/service_events.cpp
// call_chain: SimServiceEvents::OnDelayedOpKeyCheck → 核对事件顺序及状态
// test_doubles: Host 按给定顺序交付事件
// assertions: 同一实例的旧定时器不得消费替换后的重试，CES 移除保留已排队检查
// breakpoints: infrastructure/compatibility/events/service_events.cpp#SimServiceEvents::OnDelayedOpKeyCheck
// coverage_boundary: 仅 Host，实际系统时间与产品 Owner 接线另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, ReplacedTimers)
{
    SimServiceEvents events;
    SimRegistrationRetry initial;
    EXPECT_TRUE(events.OnDelayedOpKeyCheck().empty());
    events.Init();
    events.OnAbility(Change::CES_ADDED);
    EXPECT_EQ(events.FinishRegistration(false, initial), SimServiceActions {Action::RETRY_REGISTRATION});
    events.OnAbility(Change::CES_REMOVED);
    EXPECT_EQ(events.OnDelayedOpKeyCheck(), (SimServiceActions {Action::CANCEL_OPKEY_CHECK,
        Action::CHECK_DATA_SHARE_ERROR, Action::CANCEL_REGISTRATION_RETRY, Action::REGISTER_NOTIFICATIONS}));
    SimRegistrationRetry replacement;
    EXPECT_EQ(events.FinishRegistration(false, replacement), SimServiceActions {Action::RETRY_REGISTRATION});
    EXPECT_NE(initial.simSequence_, replacement.simSequence_);
    EXPECT_TRUE(events.OnRegistrationRetry(initial).empty());
    EXPECT_TRUE(events.OnDelayedOpKeyCheck().empty());
    EXPECT_EQ(events.OnRegistrationRetry(replacement), SimServiceActions {Action::REGISTER_NOTIFICATIONS});
    EXPECT_TRUE(events.OnRegistrationRetry(replacement).empty());
    EXPECT_TRUE(events.FinishRegistration(true, replacement).empty());
    EXPECT_TRUE(events.OnUserSwitched(101).empty());

    SimServiceEvents ready;
    ready.Init();
    ready.OnAbility(Change::CES_ADDED);
    EXPECT_TRUE(ready.FinishRegistration(true, initial).empty());
    ready.OnDataShareReady(100, SimReadyPublisher::SYSTEM);
    EXPECT_EQ(ready.OnDelayedOpKeyCheck(), (SimServiceActions {Action::CANCEL_OPKEY_CHECK,
        Action::CHECK_DATA_SHARE_ERROR, Action::CANCEL_REGISTRATION_RETRY}));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.OpKeyRoutes
// business: P6.4-T02 逐槽普通加载和缓存分支的失败边界
// preconditions: 独立的 Monitor 实例与可控的配置输入
// level: service_integration
// entry_type: direct_service
// production_entry: SimServiceEvents::OnConfigEvent
// production_source: infrastructure/compatibility/events/service_events.cpp
// call_chain: SimServiceEvents::OnConfigEvent → 核对事件顺序及状态
// test_doubles: Host 按给定顺序交付事件
// assertions: 缺少依赖保留更新参数，阻塞和错槽不写入，合法键值不依赖有卡检查
// breakpoints: infrastructure/compatibility/events/service_events.cpp#SimServiceEvents::OnConfigEvent
// coverage_boundary: 仅 Host，实际系统时间与产品 Owner 接线另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, OpKeyRoutes)
{
    TopologyDiscoveryTestFixture rig;
    SimMatchStatistics statistics(rig.simCatalog_);
    SimServiceEvents events;
    SimConfigInput opkey {{1}, {1}, SimConfigEvent::OPKEY_LOADED, false, false, {"key", "network"}, false};
    const auto cached = events.OnConfigEvent(opkey, statistics);
    EXPECT_EQ(cached.simRoute_, SimConfigRoute::CACHE);
    EXPECT_EQ(cached.simLoad_, SimConfigLoad::LOADED);
    EXPECT_FALSE(cached.simClearUpdateAfterLoad_);

    opkey.simUpdatePending_ = true;
    opkey.simCacheAvailable_ = false;
    const auto noCache = events.OnConfigEvent(opkey, statistics);
    EXPECT_TRUE(noCache.simWriteMatch_);
    EXPECT_EQ(noCache.simLoad_, SimConfigLoad::NONE);
    EXPECT_FALSE(noCache.simClearUpdateAfterLoad_);

    opkey.simCacheAvailable_ = true;
    opkey.simCardPresent_ = true;
    opkey.simMatch_.simKey_.clear();
    opkey.simLoaderAvailable_ = false;
    const auto noLoader = events.OnConfigEvent(opkey, statistics);
    ASSERT_TRUE(noLoader.simWriteMatch_);
    EXPECT_TRUE(noLoader.simWriteMatch_->simName_.empty());
    EXPECT_EQ(noLoader.simLoad_, SimConfigLoad::NONE);
    EXPECT_FALSE(noLoader.simClearUpdateAfterLoad_);

    opkey.simUpdatePending_ = false;
    opkey.simLoaderAvailable_ = true;
    const auto normal = events.OnConfigEvent(opkey, statistics);
    EXPECT_EQ(normal.simRoute_, SimConfigRoute::LOADER);
    EXPECT_EQ(normal.simLoad_, SimConfigLoad::LOADED);
    EXPECT_FALSE(normal.simClearUpdateAfterLoad_);
    opkey.simBlocked_ = true;
    EXPECT_FALSE(events.OnConfigEvent(opkey, statistics).simWriteMatch_);
    opkey.simBlocked_ = false;
    opkey.simEventSlot_ = {0};
    EXPECT_FALSE(events.OnConfigEvent(opkey, statistics).simWriteMatch_);
    EXPECT_EQ(ReadMatchReport(statistics, {0}), "0:0:0:0:///");
    events.Stop();
    opkey.simEventSlot_ = {1};
    EXPECT_FALSE(events.OnConfigEvent(opkey, statistics).simWriteMatch_);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.SparseDiagnosticsAndConcurrentStop
// business: P6.4-T02 六个稀疏槽中并发上报并在关闭后返回旧读
// preconditions: 独立对象图，使用受控平台输入与返回时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimServiceEvents::Stop
// production_source: infrastructure/compatibility/events/service_events.cpp
// call_chain: SimServiceEvents::Stop → 检查输出及后继事件
// test_doubles: Host 提供受控事件和观测值
// assertions: 封口后无重新订阅，原读不可发布，位图只影响指定槽
// breakpoints: infrastructure/compatibility/events/service_events.cpp#SimServiceEvents::Stop
// coverage_boundary: 仅 Host，真实平台重启、设备和外部消费者另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, SparseDiagnosticsAndConcurrentStop)
{
    std::vector<SimSlotDescriptor> slots;
    for (int id : {7, 19, 42, 81, 97, 116}) {
        slots.push_back({{id}, SimEndpointKind::EuiccCapable, {}, {}, SimVisibilityClass::Ordinary, true});
    }
    SimSlotCatalog catalog(std::move(slots), {});
    SimMatchStatistics statistics(catalog);
    SimServiceEvents events;
    events.Init();
    events.OnAbility(Change::CES_ADDED);
    SimRegistrationRetry retry;
    events.FinishRegistration(false, retry);
    const SimAccountLoadRequest original {SimAccountReadView::Historical, 1, {5, 9}};
    const auto ticket = events.BeginRead(original);
    ASSERT_TRUE(ticket);
    std::promise<void> resume;
    auto release = resume.get_future();
    // The worker owns its ticket and joins before any borrowed service or statistic can be destroyed.
    std::thread late([&events, &statistics, &release, ticket] {
        release.wait();
        SimAccountLoadResult reply {ticket->simRequest_, 0, true, true, {}, {}};
        events.FilterRead(*ticket, reply);
        EXPECT_FALSE(reply.simComplete_);
        EXPECT_TRUE(events.OnUserSwitched(105).empty());
        statistics.RecordStage({116}, Stage::SIM_QUERY_FAILED);
    });
    EXPECT_EQ(events.Stop(), (SimServiceActions {Action::UNSUBSCRIBE_READY, Action::UNSUBSCRIBE_SWITCH,
        Action::UNWATCH_CES, Action::UNWATCH_REGISTRY}));
    resume.set_value();
    statistics.RecordStage({116}, Stage::SIM_HELPER_FAILED);
    late.join();
    EXPECT_TRUE(events.Stop().empty());
    EXPECT_TRUE(events.Init().empty());
    EXPECT_TRUE(events.OnAbility(Change::REGISTRY_ADDED).empty());
    EXPECT_TRUE(events.OnRegistrationRetry(retry).empty());
    EXPECT_TRUE(events.OnDataShareReady(100, SimReadyPublisher::SYSTEM).empty());
    EXPECT_TRUE(events.OnDelayedOpKeyCheck().empty());
    EXPECT_TRUE(events.OnOpKeyReset().empty());
    EXPECT_FALSE(events.BeginRead(original));
    EXPECT_FALSE(statistics.Read({1}));
    statistics.RecordMonitorStage({{7}, {116}}, Stage::OPC_SENT);
    EXPECT_EQ(ReadMatchReport(statistics, {116}), "0:0:1048586:10:///");
    EXPECT_EQ(ReadMatchReport(statistics, {7}), "0:0:1048576:0:///");
    EXPECT_EQ(ReadMatchReport(statistics, {19}), "0:0:0:0:///");
    statistics.Reset({116}, 2);
    EXPECT_EQ(ReadMatchReport(statistics, {116}), "0:0:0:0:///");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.PrivateFilesAndUnknownDumpEnums
// business: P6.4-T02 私有字段、长名称、空信号与未知枚举
// preconditions: 独立对象图，使用受控平台输入与返回时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimMatchStatistics::RecordFile
// production_source: infrastructure/compatibility/events/legacy_diagnostics.cpp
// call_chain: SimMatchStatistics::RecordFile → 检查输出及后继事件
// test_doubles: Host 提供受控事件和观测值
// assertions: 只记私有字段位，未知枚举文本为空，零信号保留
// breakpoints: infrastructure/compatibility/events/legacy_diagnostics.cpp#SimMatchStatistics::RecordFile
// coverage_boundary: 仅 Host，真实平台重启、设备和外部消费者另验
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, PrivateFilesAndUnknownDumpEnums)
{
    TopologyDiscoveryTestFixture rig;
    SimMatchStatistics statistics(rig.simCatalog_);
    statistics.RecordResult({1}, "old", "old-net", 1);
    statistics.Reset({1}, 2);
    // A timer firing before the next match returns a snapshot with no previous success.
    const auto timeout = statistics.Read({1});
    ASSERT_TRUE(timeout);
    EXPECT_EQ(timeout->simCardState_, 2);
    EXPECT_EQ(timeout->simMatchState_, 0);
    EXPECT_TRUE(timeout->simOperatorKey_.empty());
    EXPECT_TRUE(timeout->simOperatorName_.empty());
    statistics.RecordResult({1}, "key", "net", 3);
    EXPECT_EQ(statistics.Read({1})->simMatchState_, 3);
    EXPECT_EQ(timeout->simMatchState_, 0);
    statistics.RecordFile({1}, SimMatchField::IMSI, "private-imsi");
    statistics.RecordFile({1}, SimMatchField::ICCID, "private-iccid");
    statistics.RecordFile({1}, static_cast<SimMatchField>(8), "invalid");
    statistics.RecordFile({1}, SimMatchField::SPN, std::string(40, 'x'));
    statistics.RecordStage({1}, static_cast<Stage>(-1));
    EXPECT_EQ(ReadMatchReport(statistics, {1}), "7:0:0:0:" + std::string(31, 'x') + "///");
    const auto text = SimLegacyDiagnostics::Dump({10, 22, 13},
        {{{31}, true, false, false, 0, 999, 999, "", "", -1, 99}});
    EXPECT_NE(text.find("SpendTime = 13\nSlotId = 31\nIsSimActive = FALSE\nIsNrSupported = FALSE\n"
        "SignalLevel = 0\nCardType = \nSimState = \nSpn = \nOperatorName = \nPsRadioTech = \nCsRadioTech = \n\n"),
        std::string::npos);
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
