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

/** @file Compares the Primary policy with Legacy observations and checks sparse mapped identities. */

#include <gtest/gtest.h>
#include <atomic>
#include <thread>
#include "../../shared/behavior_trace.h"
#include "role_assignment/primary/vendor_switch_policy.h"
#include "telephony_errors.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using SimGuard::BehaviorSide;
using SimGuard::BehaviorTrace;
using Action = SimPrimaryAction;

/**
 * @brief Builds a sparse product directory with more endpoints than protocol members.
 * @return Two physical and three eUICC-capable endpoints, with independent capacity measures.
 */
SimSlotCatalog MakeVendorCatalog()
{
    return SimSlotCatalog({
        {{7}, SimEndpointKind::Physical, 0, SimRadioDomainId {"a"}, SimVisibilityClass::Ordinary, false},
        {{12}, SimEndpointKind::Physical, 1, SimRadioDomainId {"b"}, SimVisibilityClass::Ordinary, false},
        {{28}, SimEndpointKind::EuiccCapable, 2, SimRadioDomainId {"c"}, SimVisibilityClass::Ordinary, false},
        {{41}, SimEndpointKind::EuiccCapable, 3, SimRadioDomainId {"d"}, SimVisibilityClass::Ordinary, false},
        {{95}, SimEndpointKind::EuiccCapable, 4, SimRadioDomainId {"e"}, SimVisibilityClass::Ordinary, false}},
        {5, 5, 5, 4, 2});
}

/**
 * @brief Reads the controller rejection from a negative test without accepting a missing decision.
 * @param[in] decision Policy result expected to contain an error code.
 * @return Legacy error code, or success after failing the test on a missing rejection.
 */
int32_t ReadRejection(const std::optional<SimPrimaryGuardResult> &decision)
{
    if (decision) {
        if (const auto *code = std::get_if<int32_t>(&*decision)) {
            return *code;
        }
    }
    ADD_FAILURE() << "Expected a Primary rejection";
    return TELEPHONY_ERR_SUCCESS;
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP33T02.DsdsMode
// business: DSDS 内存存取和单槽读投影
// preconditions: 独立的单槽与多槽 Manager 视图
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimDsdsModeState::ReadDsdsMode
// production_source: role_assignment/primary/vendor_switch_policy.cpp
// call_chain: SimDsdsModeState::ReadDsdsMode
// test_doubles: 显式产品与账户观察输入
// assertions: 原样保存整数，单槽固定 V2，实例隔离
// breakpoints: role_assignment/primary/vendor_switch_policy.cpp#SimDsdsModeState::ReadDsdsMode
// coverage_boundary: Role Assignment 策略，不调用真实厂商库或切换设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP33T02, DsdsMode)
{
    BehaviorTrace trace(BehaviorSide::Target);
    SimDsdsModeState multi(SimDsdsReadMode::STORED_VALUE);
    SimDsdsModeState single(SimDsdsReadMode::SINGLE_SLOT);
    trace.Check("GetDsdsMode", "initial", "multi read", "0", std::to_string(multi.ReadDsdsMode()));
    ASSERT_EQ(multi.SetDsdsMode(-37), TELEPHONY_ERR_SUCCESS);
    trace.Check("GetDsdsMode", "raw", "multi set -37", "-37", std::to_string(multi.ReadDsdsMode()));
    ASSERT_EQ(multi.SetDsdsMode(91), TELEPHONY_ERR_SUCCESS);
    trace.Check("GetDsdsMode", "overwrite", "multi set 91", "91", std::to_string(multi.ReadDsdsMode()));
    ASSERT_EQ(single.SetDsdsMode(-37), TELEPHONY_ERR_SUCCESS);
    trace.Check("GetDsdsMode", "single", "single set -37", "0", std::to_string(single.ReadDsdsMode()));
    EXPECT_EQ(multi.ReadDsdsMode(), 91);
    trace.Publish(0, 0xE4585BA4C3BC1125ULL);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP33T02.PreservesCharacterizedBehavior
// business: M0/M2 与双调制解调器换槽返回
// preconditions: 无 Controller、无 EXT、缺卡和有卡
// level: production_function_unit
// entry_type: direct_function
// production_entry: PlanVendorSwitch
// production_source: role_assignment/primary/vendor_switch_policy.cpp
// call_chain: PlanVendorSwitch
// test_doubles: 显式产品与账户观察输入
// assertions: 缺失 EXT 返回 -1 或延后成功，换槽不发布主卡或默认 Data
// breakpoints: role_assignment/primary/vendor_switch_policy.cpp#PlanVendorSwitch
// coverage_boundary: Role Assignment 策略，不调用真实厂商库或切换设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP33T02, PreservesCharacterizedBehavior)
{
    BehaviorTrace trace(BehaviorSide::Target);
    const auto absent = PlanM0M2Swap({1}, SimM0M2Availability::NO_CONTROLLER);
    const auto missing = PlanM0M2Swap({1}, SimM0M2Availability::NO_EXTENSION);
    ASSERT_TRUE(std::holds_alternative<int32_t>(absent));
    ASSERT_TRUE(std::holds_alternative<int32_t>(missing));
    trace.Check("SetPrimarySlotId", "no-controller", "swap before init", std::to_string(TELEPHONY_ERR_LOCAL_PTR_NULL),
        std::to_string(std::get<int32_t>(absent)));
    trace.Check("SetPrimarySlotId", "m0m2", "swap without EXT", "-1", std::to_string(std::get<int32_t>(missing)));
    for (int32_t slot : {-9, 0, 95}) {
        const auto forward = PlanM0M2Swap({slot}, SimM0M2Availability::AVAILABLE);
        ASSERT_TRUE(std::holds_alternative<SimSlotId>(forward));
        EXPECT_EQ(std::get<SimSlotId>(forward).simLegacySlotId_, slot);
    }

    const auto catalog = MakeVendorCatalog();
    const SimPrimaryDecisionFacts facts {*catalog.Find({95}), true, true, true, true};
    SimPrimaryGuardFacts guards {false, false, false, std::nullopt};
    trace.Check("SetPrimarySlotId", "empty", "vendor no card", std::to_string(TELEPHONY_ERR_NO_SIM_CARD),
        std::to_string(ReadRejection(PlanGuardedPrimarySwitch(facts, guards))));
    guards.simCardPresent_ = true;
    const auto decision = PlanGuardedPrimarySwitch(facts, guards);
    ASSERT_TRUE(decision && std::holds_alternative<SimPrimarySwitchPlan>(*decision));
    const auto &plan = std::get<SimPrimarySwitchPlan>(*decision);
    ASSERT_EQ(plan.simMode_, SimPrimarySwitchMode::VendorRouteMapping);
    EXPECT_FALSE(plan.simFollowWithDefaultData_);
    EXPECT_EQ(plan.simBeforeDevice_, std::vector<Action> {Action::RequestThirdCardRoute});
    EXPECT_EQ(plan.simOnDeviceSuccess_, std::vector<Action> {Action::ReturnOriginalResult});
    EXPECT_EQ(plan.simOnDeviceFailure_, std::vector<Action> {Action::ReturnOriginalResult});
    const auto pending = PlanVendorSwitch(plan, std::nullopt);
    ASSERT_TRUE(pending);
    trace.Check("SetPrimarySlotId", "missing", "vendor PIN without EXT", "0",
        std::to_string(pending->simLegacyResult_));
    EXPECT_EQ(pending->simPendingTarget_, -1);
    EXPECT_EQ(pending->simReadyWaitMs_, 10000u);
    trace.Publish(0, 0x9B960EDFB3A540A5ULL);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP33T02.VsimGuards
// business: VSIM 处理态与禁用查询门禁
// preconditions: 缺卡且产品支持免重启，切换请求来源和禁用观察
// level: production_function_unit
// entry_type: direct_function
// production_entry: PlanGuardedPrimarySwitch
// production_source: role_assignment/primary/vendor_switch_policy.cpp
// call_chain: PlanGuardedPrimarySwitch → PlanPrimarySwitch
// test_doubles: 显式产品与账户观察输入
// assertions: 特殊槽优先，免重启与普通门禁独立，拒绝时无设备动作
// breakpoints: role_assignment/primary/vendor_switch_policy.cpp#PlanGuardedPrimarySwitch
// coverage_boundary: Role Assignment 策略，不调用真实厂商库或切换设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP33T02, VsimGuards)
{
    BehaviorTrace trace(BehaviorSide::Target);
    const auto catalog = MakeVendorCatalog();
    SimPrimaryDecisionFacts facts {*catalog.Find({12}), true, true, false, false};
    SimPrimaryGuardFacts guards {false, true, false, true};
    auto reject = [&](const char *id, const char *input, int32_t code) {
        trace.Check("SetPrimarySlotId", id, input, std::to_string(code),
            std::to_string(ReadRejection(PlanGuardedPrimarySwitch(facts, guards))));
    };
    reject("dedicated", "user handling disabling", TELEPHONY_ERR_FAIL);
    facts.simUserSet_ = false;
    reject("ordinary", "auto handling disabling", TELEPHONY_ERR_NO_SIM_CARD);
    guards.simVsimDisabling_ = false;
    reject("outside", "auto handling outside disable", TELEPHONY_ERR_FAIL);
    guards.simVsimDisabling_.reset();
    reject("no-query", "auto handling unknown disable", TELEPHONY_ERR_NO_SIM_CARD);
    guards.simHandlingVsim_ = false;
    guards.simVsimDisabling_ = false;
    facts.simUserSet_ = true;
    reject("idle", "user idle", TELEPHONY_ERR_NO_SIM_CARD);
    guards.simHandlingVsim_ = true;
    facts.simVendorMappingRequired_ = true;
    reject("vendor", "user vendor handling", TELEPHONY_ERR_NO_SIM_CARD);
    trace.Publish(0, 0x6817BBE6D8E79F43ULL);

    guards.simCardPresent_ = true;
    guards.simThreeModemVsim_ = true;
    guards.simVsimDisabling_ = true;
    const auto vendor = PlanGuardedPrimarySwitch(facts, guards);
    ASSERT_TRUE(vendor && std::holds_alternative<SimPrimarySwitchPlan>(*vendor));
    EXPECT_EQ(std::get<SimPrimarySwitchPlan>(*vendor).simMode_, SimPrimarySwitchMode::VendorRouteMapping);
    facts.simVendorMappingRequired_ = false;
    facts.simUserSet_ = false;
    EXPECT_EQ(ReadRejection(PlanGuardedPrimarySwitch(facts, guards)), TELEPHONY_ERR_FAIL);
    guards.simVsimDisabling_.reset();
    EXPECT_EQ(ReadRejection(PlanGuardedPrimarySwitch(facts, guards)), TELEPHONY_ERR_FAIL);
    facts.simTarget_.simRadioDomain_.reset();
    EXPECT_FALSE(PlanGuardedPrimarySwitch(facts, guards));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP33T02.DeferredPrimaryCheck
// business: 换槽后自动选主复查
// preconditions: 待选目标、卫星能力、映射状态和请求来源
// level: production_function_unit
// entry_type: direct_function
// production_entry: PlanMappedPrimaryCheck
// production_source: role_assignment/primary/vendor_switch_policy.cpp
// call_chain: PlanMappedPrimaryCheck
// test_doubles: 显式产品与账户观察输入
// assertions: 复查延时独立于协议重试，手动请求不消费目标，负值回落普通选择
// breakpoints: role_assignment/primary/vendor_switch_policy.cpp#PlanMappedPrimaryCheck
// coverage_boundary: Role Assignment 策略，不调用真实厂商库或切换设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP33T02, DeferredPrimaryCheck)
{
    using Recheck = SimPrimaryRecheckAction;
    const auto catalog = MakeVendorCatalog();
    const auto plan = PlanPrimarySwitch({*catalog.Find({95}), true, true, false, true});
    ASSERT_TRUE(plan);
    const auto pending = PlanVendorSwitch(*plan, 41);
    ASSERT_TRUE(pending);
    EXPECT_EQ(pending->simReadyWaitMs_, 10000u);
    SimPrimaryRecheckFacts facts {true, true, false, false};
    const auto satellite = PlanMappedPrimaryCheck(pending, facts);
    EXPECT_EQ(satellite.simAction_, Recheck::DEFER);
    EXPECT_EQ(satellite.simDelayMs_, 5000u);
    facts.simSatelliteSupported_ = false;
    EXPECT_EQ(PlanMappedPrimaryCheck(pending, facts).simAction_, Recheck::CONSUME_AS_USER_REQUEST);
    facts.simSlotMappingInProgress_ = true;
    facts.simUserSet_ = true;
    const auto mapping = PlanMappedPrimaryCheck(pending, facts);
    EXPECT_EQ(mapping.simAction_, Recheck::DEFER);
    EXPECT_EQ(mapping.simDelayMs_, 5000u);
    facts.simSlotMappingInProgress_ = false;
    EXPECT_EQ(PlanMappedPrimaryCheck(pending, facts).simAction_, Recheck::CONTINUE_DEFAULT_SELECTION);
    facts.simUserSet_ = false;
    EXPECT_EQ(PlanMappedPrimaryCheck(std::nullopt, facts).simAction_, Recheck::CONTINUE_DEFAULT_SELECTION);
    EXPECT_EQ(PlanMappedPrimaryCheck(PlanVendorSwitch(*plan, 0), facts).simAction_,
        Recheck::CONSUME_AS_USER_REQUEST);
    EXPECT_EQ(PlanMappedPrimaryCheck(PlanVendorSwitch(*plan, std::nullopt), facts).simAction_,
        Recheck::CONTINUE_DEFAULT_SELECTION);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP33T02.SparseMappedTarget
// business: 稀疏槽与原始映射身份复核
// preconditions: 五端点、两协议成员和已核验映射
// level: production_function_unit
// entry_type: direct_function
// production_entry: SelectMappedPrimaryTarget
// production_source: role_assignment/primary/vendor_switch_policy.cpp
// call_chain: SelectMappedPrimaryTarget
// test_doubles: 显式产品与账户观察输入
// assertions: 拒绝哨兵、失活、同卡重插、非成员、旧路由与重复成员
// breakpoints: role_assignment/primary/vendor_switch_policy.cpp#SelectMappedPrimaryTarget
// coverage_boundary: Role Assignment 策略，不调用真实厂商库或切换设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP33T02, SparseMappedTarget)
{
    const auto catalog = MakeVendorCatalog();
    const auto plan = PlanPrimarySwitch({*catalog.Find({95}), false, true, false, true});
    ASSERT_TRUE(plan);
    const SimMappedPrimaryTarget expected {{{607}, {41}, 17}, {72, {7}, 9}};
    SimPrimaryTargetFacts current {expected.simBinding_, "fixture", true};
    SimPrimaryRadioObservation radio {{41}, 1, true, false, 13, true,
        SimPrimaryProtocolRouting {72, {{33, {28}, 8}, expected.simRoute_}}};
    auto select = [&](int32_t mappedSlot) {
        const auto pending = PlanVendorSwitch(*plan, mappedSlot);
        EXPECT_TRUE(pending);
        return pending ? SelectMappedPrimaryTarget(*pending, catalog, expected, current, radio) : std::nullopt;
    };
    EXPECT_EQ(select(41), expected.simBinding_);
    EXPECT_FALSE(select(-1));
    EXPECT_FALSE(select(-37));
    EXPECT_FALSE(select(2));
    EXPECT_FALSE(select(28));
    current.simActive_ = false;
    EXPECT_FALSE(select(41));
    current.simActive_ = true;
    ++current.simBinding_.simBindingRevision_;
    EXPECT_FALSE(select(41));
    current.simBinding_ = expected.simBinding_;
    current.simBinding_.simSubscription_ = {811};
    EXPECT_FALSE(select(41));
    current.simBinding_ = expected.simBinding_;
    radio.simVendorMappingRequired_ = true;
    EXPECT_FALSE(select(41));
    radio.simVendorMappingRequired_ = false;
    radio.simRouting_->simTargetMember_ = 33;
    EXPECT_FALSE(select(41));
    radio.simRouting_->simTargetMember_ = 72;
    ++radio.simRouting_->simMembers_.back().simRouteRevision_;
    EXPECT_FALSE(select(41));
    radio.simRouting_->simMembers_.back() = expected.simRoute_;
    radio.simRouting_->simMembers_.push_back(expected.simRoute_);
    EXPECT_FALSE(select(41));
    radio.simRouting_->simMembers_.pop_back();
    radio.simRouting_->simMembers_.front().simRoute_ = {7};
    EXPECT_FALSE(select(41));
    radio.simRouting_->simMembers_.front().simRoute_ = {2};
    EXPECT_FALSE(select(41));
    radio.simRouting_.reset();
    EXPECT_FALSE(select(41));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP33T02.RecoveryOrder
// business: 主卡切换写入、恢复与重试
// preconditions: 同一目标选择免重启、三阶段和已主卡分支
// level: production_function_unit
// entry_type: direct_function
// production_entry: PlanGuardedPrimarySwitch
// production_source: role_assignment/primary/vendor_switch_policy.cpp
// call_chain: PlanGuardedPrimarySwitch → PlanPrimarySwitch
// test_doubles: 显式产品与账户观察输入
// assertions: 仅普通失败恢复和重试，成功后再联动默认 Data
// breakpoints: role_assignment/primary/vendor_switch_policy.cpp#PlanGuardedPrimarySwitch
// coverage_boundary: Role Assignment 策略，不调用真实厂商库或切换设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP33T02, RecoveryOrder)
{
    const auto catalog = MakeVendorCatalog();
    SimPrimaryDecisionFacts facts {*catalog.Find({28}), true, true, false, false};
    const SimPrimaryGuardFacts present {true, false, false, std::nullopt};
    const auto dedicated = PlanGuardedPrimarySwitch(facts, present);
    ASSERT_TRUE(dedicated && std::holds_alternative<SimPrimarySwitchPlan>(*dedicated));
    const auto &direct = std::get<SimPrimarySwitchPlan>(*dedicated);
    EXPECT_FALSE(PlanVendorSwitch(direct, 7));
    EXPECT_EQ(direct.simParameterWrite_, SimParameterWritePosition::AfterDevice);
    EXPECT_EQ(direct.simOnDeviceSuccess_, (std::vector<Action> {Action::WritePrimaryParameters,
        Action::PublishMainCard, Action::SaveDefaultData, Action::FinishDedicated, Action::RemoveDedicatedTimeout,
        Action::ClearDedicatedTarget, Action::ReturnOriginalResult}));
    EXPECT_EQ(direct.simOnDeviceFailure_,
        (std::vector<Action> {Action::FinishDedicated, Action::ReturnOriginalResult}));
    facts.simUserSet_ = false;
    const auto ordinary = PlanGuardedPrimarySwitch(facts, present);
    ASSERT_TRUE(ordinary && std::holds_alternative<SimPrimarySwitchPlan>(*ordinary));
    const auto &protocol = std::get<SimPrimarySwitchPlan>(*ordinary);
    EXPECT_EQ(protocol.simParameterWrite_, SimParameterWritePosition::BeforeDevice);
    EXPECT_EQ(protocol.simOnDeviceFailure_, (std::vector<Action> {Action::RestoreValidOldParameters,
        Action::FinishOrdinary, Action::ScheduleLegacyRetry, Action::ReturnOriginalResult}));
    EXPECT_EQ(LEGACY_PRIMARY_PROTOCOL_RETRY_MS, 1000u);
    EXPECT_EQ(LEGACY_PRIMARY_PROTOCOL_MAX_RETRIES, 5u);
    facts.simAlreadyOnPrimaryModem_ = true;
    const auto saved = PlanGuardedPrimarySwitch(facts, present);
    ASSERT_TRUE(saved && std::holds_alternative<SimPrimarySwitchPlan>(*saved));
    EXPECT_EQ(std::get<SimPrimarySwitchPlan>(*saved).simOnDeviceSuccess_,
        (std::vector<Action> {Action::WritePrimaryParameters, Action::PublishMainCard, Action::SaveDefaultData,
            Action::ResetRetry, Action::ReturnOriginalResult}));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP33T02.ConcurrentModeReads
// business: DSDS 并发读写
// preconditions: 同一实例跨线程设置，读取两种投影
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimDsdsModeState::SetDsdsMode
// production_source: role_assignment/primary/vendor_switch_policy.cpp
// call_chain: SimDsdsModeState::SetDsdsMode
// test_doubles: 显式产品与账户观察输入
// assertions: 读值仅来自该实例，单槽掩码不变，线程在销毁前退出
// breakpoints: role_assignment/primary/vendor_switch_policy.cpp#SimDsdsModeState::SetDsdsMode
// coverage_boundary: Role Assignment 策略，不调用真实厂商库或切换设备
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP33T02, ConcurrentModeReads)
{
    SimDsdsModeState multi(SimDsdsReadMode::STORED_VALUE);
    SimDsdsModeState single(SimDsdsReadMode::SINGLE_SLOT);
    std::atomic<bool> start {false};
    // All captured cells remain alive until the writer joins.
    std::thread writer([&multi, &single, &start] {
        while (!start.load()) {
            std::this_thread::yield();
        }
        for (int32_t i = 1; i <= 1000; ++i) {
            EXPECT_EQ(multi.SetDsdsMode(-i), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(single.SetDsdsMode(i), TELEPHONY_ERR_SUCCESS);
        }
    });
    start.store(true);
    for (int32_t i = 0; i < 1000; ++i) {
        const auto mode = multi.ReadDsdsMode();
        EXPECT_LE(mode, 0);
        EXPECT_GE(mode, -1000);
        EXPECT_EQ(single.ReadDsdsMode(), 0);
    }
    writer.join();
    EXPECT_EQ(multi.ReadDsdsMode(), -1000);
}
} // namespace OHOS::Telephony::MultiSim::Test
