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
// Characterizes Device resource-key and group admission. A radio command that
// never crosses the platform boundary must return the shared-domain lease it
// acquired and leave no residual reservation, and a fully observed graph must
// stop cleanly. The test drives the production SimResourceBarrier and
// SimResourceRadioRuntime over controlled external ports; it grants no
// additional production write authority.

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include "device/resource/resource_radio_runtime.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch kTestEpoch {6, 2};
const SimResourceKey kSharedPhysicalDomain {"same-physical-modem"};

const SimRadioSendQualification kOnlyRadioQualification = [](const SimRadioPermissionRegistration &registerPermission) {
    return registerPermission([] { return true; });
};

/** @brief Records the original request ids of normal Owner deliveries without duplicating policy. */
struct RecordingRadioResultSink : SimRadioResultSink {
    /** Normal results in delivery order, one entry per completed radio step. */
    std::vector<uint64_t> simDeliveries_;

    /** @brief Captures the request identity of a normal result for later assertion. */
    void AcceptRadioStep(const SimRadioSwitchResult &result) override
    {
        simDeliveries_.push_back(result.simStep_.simRequest_.simValue_);
    }
    void AcceptLateRadioEvidence(const SimRadioSwitchResult &) override {}
};

/** @brief Owner dispatcher that executes deliveries inline so completion is synchronously observable. */
struct FakeInlineRadioOwnerDispatchPort final : SimRadioOwnerDispatchPort {
    /** @brief Runs the queued task in place and reports it as proven queued. */
    SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
    {
        task();
        return {SimRadioOwnerTaskDisposition::Queued};
    }
    /** @brief Reports a stable, drained owner-queue observation. */
    std::optional<bool> RadioOwnerCallbacksDrained() const override { return true; }
};

/** @brief Platform fake that configures the transport-boundary submission disposition. */
struct FakeRadioPlatformPort : SimRadioPlatformPort {
    /** Optional disposition override; absent means a normal HandoffAccepted handoff. */
    std::function<SimRadioSubmitResult(const SimRadioSwitchRequest &, uint64_t)> simOnSubmit_;
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override { return {slot}; }
    /** @brief Evaluates the permit once, then returns the configured or default handoff result. */
    SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &request, uint64_t token,
        const SimRadioSendPermit &permit) override
    {
        if (!permit()) { return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt}; }
        if (simOnSubmit_) { return simOnSubmit_(request, token); }
        return {SimRadioSubmitDisposition::HandoffAccepted, static_cast<int32_t>(token)};
    }
    void EndLegacySenseSwitch(const SimStepRef &, const SimRadioDomainId &) override {}
};

/** @brief Builds an ordinary single-member switch request with a distinct original request id. */
SimRadioSwitchRequest Request(uint64_t id)
{
    return {{{id, kTestEpoch, SimRequestOwner::Assignment}, 1, 1}, SimSlotId {0}, SimRadioDomainId {"same-domain"},
        SimPrimarySwitchMode::WithoutModemRestart, std::nullopt, 1, 0, 1};
}

/** @brief Builds fully settled command-end, reuse, and effect evidence for the matching request id. */
SimRadioDeviceResult Reply(uint64_t id)
{
    auto request = Request(id);
    return {id, {request.simStep_, request.simTarget_, request.simExpectedBinding_, request.simProtocolSession_,
        request.simPhase_, false, SimEffectKnowledge::ConfirmedApplied, 0}, true, true, true, static_cast<int32_t>(id)};
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T01.PreservesCharacterizedBehavior
// business: 设备资源键与组申请 / Preserves Characterized Behavior
// preconditions: 单共享物理域已注册并初始化；受控提交回执与 Owner 队列
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::Acquire/CancelConfirmedNotSent/MarkSent/Complete ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: EXPECT_EQ(disposition, ConfirmedNotSent) | EXPECT_EQ(ReadResourceState, Available) | EXPECT_TRUE(DeviceResourcesDrained) | EXPECT_EQ(disposition2, HandoffAccepted) | EXPECT_TRUE(AcceptDeviceResult) | EXPECT_TRUE(StopAcceptingAndObserveDrained)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_barrier.cpp#SimResourceBarrier::CancelConfirmedNotSent
// coverage_boundary: 完整 SimModule、真实 RIL/HDI 物理域与产品门禁均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T01, PreservesCharacterizedBehavior)
{
    SimResourceBarrier barrier {kTestEpoch};
    FakeRadioPlatformPort device;
    auto sink = std::make_shared<RecordingRadioResultSink>();
    auto dispatch = std::make_shared<FakeInlineRadioOwnerDispatchPort>();
    SimResourceRadioRuntime runtime {barrier, device, {kSharedPhysicalDomain}, SimResourceRadioRuntime::Mode::Execute};
    ASSERT_TRUE(barrier.RegisterForInitialCheck(kSharedPhysicalDomain));
    ASSERT_TRUE(runtime.Initialize(kSharedPhysicalDomain, {kTestEpoch, true, true}));
    runtime.BindResultSink(sink);
    runtime.BindOwnerDispatch(dispatch);

    // A submission that never crosses the boundary must return the InFlight
    // lease acquired before group registration, leaving no residual reservation.
    device.simOnSubmit_ = [&](const SimRadioSwitchRequest &, uint64_t) {
        return SimRadioSubmitResult {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
    };
    EXPECT_EQ(runtime.SwitchPrimaryRadio(Request(1), kOnlyRadioQualification),
        SimRadioSubmitDisposition::ConfirmedNotSent);
    EXPECT_EQ(runtime.SubmittedCommands(), 0u);
    EXPECT_EQ(runtime.ReadResourceState(kSharedPhysicalDomain), SimResourceState::Available);
    EXPECT_TRUE(runtime.DeviceResourcesDrained());

    // The recovered domain is reusable: a later qualified command acquires it
    // again, completes, and returns it to Available with no residual work.
    device.simOnSubmit_ = {};
    EXPECT_EQ(runtime.SwitchPrimaryRadio(Request(2), kOnlyRadioQualification),
        SimRadioSubmitDisposition::HandoffAccepted);
    EXPECT_EQ(runtime.ReadResourceState(kSharedPhysicalDomain), SimResourceState::InFlight);
    EXPECT_TRUE(runtime.AcceptDeviceResult(Reply(2)));
    EXPECT_EQ(runtime.ReadResourceState(kSharedPhysicalDomain), SimResourceState::Available);
    EXPECT_TRUE(runtime.DeviceResourcesDrained());

    // Stop settles the fully observed graph with no residual command, buffer, or Owner work.
    EXPECT_TRUE(runtime.StopAcceptingAndObserveDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T01.RejectsDuplicateAndOverLimitSubmission
// business: 设备资源键与组申请 / Rejects Duplicate And Over Limit Submission
// preconditions: 单共享物理域已注册并初始化；受控提交回执与 Owner 队列
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::Acquire/MarkSent/Complete ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: EXPECT_EQ(SwitchPrimaryRadio(Request(1)), HandoffAccepted) | EXPECT_EQ(duplicate, HandoffUnknown) | EXPECT_EQ(overLimit, HandoffUnknown) | EXPECT_EQ(SubmittedCommands, 1u) | EXPECT_TRUE(AcceptDeviceResult(Reply(1)))
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: 完整 SimModule、真实 RIL/HDI 物理域与产品门禁均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T01, RejectsDuplicateAndOverLimitSubmission)
{
    SimResourceBarrier barrier {kTestEpoch};
    FakeRadioPlatformPort device;
    auto sink = std::make_shared<RecordingRadioResultSink>();
    auto dispatch = std::make_shared<FakeInlineRadioOwnerDispatchPort>();
    SimResourceRadioRuntime runtime {barrier, device, {kSharedPhysicalDomain}, SimResourceRadioRuntime::Mode::Execute};
    ASSERT_TRUE(barrier.RegisterForInitialCheck(kSharedPhysicalDomain));
    ASSERT_TRUE(runtime.Initialize(kSharedPhysicalDomain, {kTestEpoch, true, true}));
    runtime.BindResultSink(sink);
    runtime.BindOwnerDispatch(dispatch);

    // The first submission crosses the boundary and holds the shared physical domain.
    EXPECT_EQ(runtime.SwitchPrimaryRadio(Request(1), kOnlyRadioQualification),
        SimRadioSubmitDisposition::HandoffAccepted);
    EXPECT_EQ(runtime.SubmittedCommands(), 1u);
    EXPECT_EQ(runtime.ReadResourceState(kSharedPhysicalDomain), SimResourceState::InFlight);

    // A duplicate submission of the same original member is rejected without issuing a command.
    EXPECT_EQ(runtime.SwitchPrimaryRadio(Request(1), kOnlyRadioQualification),
        SimRadioSubmitDisposition::HandoffUnknown);
    EXPECT_EQ(runtime.SubmittedCommands(), 1u);

    // A member beyond the group's declared count is rejected the same way, so no forged
    // exclusivity is admitted for an unproven extra endpoint.
    auto overLimit = Request(1);
    overLimit.simTarget_ = SimSlotId {1};
    EXPECT_EQ(runtime.SwitchPrimaryRadio(overLimit, kOnlyRadioQualification),
        SimRadioSubmitDisposition::HandoffUnknown);
    EXPECT_EQ(runtime.SubmittedCommands(), 1u);

    // Completing the original command returns the shared domain with no residual submission.
    EXPECT_TRUE(runtime.AcceptDeviceResult(Reply(1)));
    EXPECT_EQ(runtime.ReadResourceState(kSharedPhysicalDomain), SimResourceState::Available);
    EXPECT_TRUE(runtime.DeviceResourcesDrained());
}
} // namespace OHOS::Telephony::MultiSim::Test
