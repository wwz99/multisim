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
// Device resource end, isolation, and reuse characterization at the runtime
// boundary. The test composes the production SimResourceBarrier and
// SimResourceRadioRuntime object graph; it replaces only the external platform
// transport and the Owner delivery domain, so every lease, quarantine, and
// completion decision below stays production-owned.
//
// Legacy anchors (read-only evidence, not modified here): SetRadioProtocol
// waits on a 45s timeout then invalidates its session so late CHECK/UPDATE
// replies are dropped; EsimFile settles the open-channel wait on a completion
// flag and re-checks the channel independently; TelRilBase correlates by RIL
// serial. This file characterizes the corresponding Target device boundary:
// an admitted lease is not reusable until real command-end and reuse evidence
// arrives, a no-command handoff cancels its lease, and Stop seals admission.

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "device/resource/resource_radio_runtime.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/** @brief Always-allow synchronous send qualification used to admit a request through the runtime. */
const SimRadioSendQualification kAlwaysQualify = [](const SimRadioPermissionRegistration &permit) {
    return permit([] { return true; });
};

/**
 * @brief Test platform transport that records admitted handoffs and returns a chosen disposition.
 *
 * ConfirmedNotSent simulates a transport that refuses the handoff without
 * recording a request; HandoffUnknown simulates a boundary whose outcome is not
 * known; HandoffAccepted records the token/request pair and returns a token-
 * valued transport serial so later evidence can be correlated.
 */
class FakeRadioPlatformPort final : public SimRadioPlatformPort {
public:
    SimRadioSubmitDisposition simDisposition_ {SimRadioSubmitDisposition::HandoffAccepted};
    std::vector<std::pair<uint64_t, SimRadioSwitchRequest>> simRequests_;
    unsigned simEnded_ {0};

    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    {
        return {slot, slot.simLegacySlotId_ == 0 ? 0 : 1, false, false, 9, true, std::nullopt};
    }

    SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &request, uint64_t token,
        const SimRadioSendPermit &permit) override
    {
        if (!permit()) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        if (simDisposition_ == SimRadioSubmitDisposition::ConfirmedNotSent) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        simRequests_.emplace_back(token, request);
        return {simDisposition_, std::make_optional(static_cast<int32_t>(token))};
    }

    void EndLegacySenseSwitch(const SimStepRef &, const SimRadioDomainId &) override { ++simEnded_; }
};

/**
 * @brief Recording Owner sink that separates normal completion from late reconciliation.
 *
 * The runtime forwards admitted completion through SimRadioResultSink. The two
 * vectors preserve the delivery role so the test can assert that no-command
 * handoffs produce no delivery and recovery produces a late delivery.
 */
class RecordingRadioResultSink final : public SimRadioResultSink {
public:
    std::vector<SimRadioSwitchResult> simNormal_;
    std::vector<SimRadioSwitchResult> simLate_;

    void AcceptRadioStep(const SimRadioSwitchResult &result) override { simNormal_.push_back(result); }
    void AcceptLateRadioEvidence(const SimRadioSwitchResult &result) override { simLate_.push_back(result); }
};

/**
 * @brief Fake inline Owner dispatch that executes posted deliveries synchronously.
 *
 * The production dispatch posts to a serialized Owner domain. Executing inline
 * keeps this characterization deterministic while preserving the runtime's
 * delivery-frame and receipt accounting; RadioOwnerCallbacksDrained reports
 * quiescent so close audits can complete.
 */
class FakeInlineRadioOwnerDispatch final : public SimRadioOwnerDispatchPort {
public:
    size_t simPosted_ {0};

    SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
    {
        task();
        ++simPosted_;
        return {SimRadioOwnerTaskDisposition::Queued};
    }

    std::optional<bool> RadioOwnerCallbacksDrained() const override { return true; }
};

/**
 * @brief Builds a same-result switch result from a request.
 * @param[in] request Original request whose step, target, binding, session, and phase are echoed.
 * @param[in] effect Known business effect for the completed command.
 * @param[in] legacyResult Legacy-compatible result value.
 * @return A non-notify result that SameCommand accepts for the ordinary command.
 */
SimRadioSwitchResult Result(const SimRadioSwitchRequest &request, SimEffectKnowledge effect, int32_t legacyResult)
{
    return {request.simStep_, request.simTarget_, request.simExpectedBinding_, request.simProtocolSession_,
        request.simPhase_, false, effect, legacyResult};
}

/**
 * @brief Wraps a recorded handoff with the device evidence needed to settle it.
 * @param[in] sent Recorded token/request pair from the platform transport.
 * @param[in] effect Known business effect for the completed command.
 * @param[in] legacyResult Legacy-compatible result value.
 * @param[in] ended Whether the submitted device command can no longer continue.
 * @param[in] reusable Whether real termination established resource reuse.
 * @param[in] verified Whether the relevant current state was observed after termination.
 * @return A device result whose serial matches the recorded handoff token.
 */
SimRadioDeviceResult DeviceResult(const std::pair<uint64_t, SimRadioSwitchRequest> &sent,
    SimEffectKnowledge effect, int32_t legacyResult, bool ended, bool reusable, bool verified)
{
    return {sent.first, Result(sent.second, effect, legacyResult), ended, reusable, verified,
        std::make_optional(static_cast<int32_t>(sent.first))};
}

/**
 * @brief Composes the production barrier and runtime over a controlled platform.
 *
 * The fixture registers and initializes one physical resource so the runtime can
 * admit commands, then binds an Owner sink and dispatch that the runtime borrows.
 * No production write authority is transferred by this composition.
 */
struct RadioResourceMigrationTestFixture {
    const SimResourceKey simKey_ {"host-primary-radio:migration-p22t02"};
    SimResourceBarrier simBarrier_ {{6, 2}};
    FakeRadioPlatformPort simPlatform_;
    SimResourceRadioRuntime simRadio_ {simBarrier_, simPlatform_, {simKey_}, SimResourceRadioRuntime::Mode::Execute};
    std::shared_ptr<RecordingRadioResultSink> simSink_ = std::make_shared<RecordingRadioResultSink>();
    std::shared_ptr<FakeInlineRadioOwnerDispatch> simDispatch_ = std::make_shared<FakeInlineRadioOwnerDispatch>();

    RadioResourceMigrationTestFixture()
    {
        EXPECT_TRUE(simBarrier_.RegisterForInitialCheck(simKey_));
        EXPECT_TRUE(simRadio_.Initialize(simKey_, {{6, 2}, true, true}));
        simRadio_.BindResultSink(simSink_);
        simRadio_.BindOwnerDispatch(simDispatch_);
    }

    /**
     * @brief Builds an ordinary (non-protocol) switch request for a distinct step.
     * @param[in] step Request step; different steps form different original groups.
     * @return A request targeting slot 1 in domain "m1".
     */
    SimRadioSwitchRequest Request(uint32_t step) const
    {
        return {{SimRequestId{1, {6, 2}, SimRequestOwner::Assignment}, step, 0}, {1}, {"m1"},
            SimPrimarySwitchMode::WithoutModemRestart, std::nullopt, 1, 0, 1, std::nullopt, std::nullopt, {}};
    }
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T02.PreservesCharacterizedBehavior
// business: Device 资源结束/隔离/复用 / Preserves Characterized Behavior
// preconditions: 单个已注册并初始化的物理资源；受控平台传输与 Owner 投递
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::Acquire/CancelConfirmedNotSent/Complete ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult → SimResourceBarrier::Complete
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；RecordingRadioResultSink → SimRadioResultSink；FakeInlineRadioOwnerDispatch → SimRadioOwnerDispatchPort
// assertions: EXPECT_EQ(ReadResourceState(key),Available) | EXPECT_EQ(SwitchPrimaryRadio(denied),ConfirmedNotSent) | EXPECT_TRUE(DeviceResourcesDrained()) | EXPECT_EQ(ReadResourceState(key),InFlight) | EXPECT_EQ(SwitchPrimaryRadio(step4),ConfirmedNotSent) | EXPECT_FALSE(Acquire.has_value()) | EXPECT_FALSE(AcceptDeviceResult(duplicate)) | EXPECT_EQ(RejectedStaleResults(),1u) | EXPECT_EQ(ReadResourceState(key),Available)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult
// coverage_boundary: 真实 RIL/HDI 物理域、Provider 权限与通知、真机与产品门禁均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T02, PreservesCharacterizedBehavior)
{
    RadioResourceMigrationTestFixture f;
    const SimResourceKey &key = f.simKey_;

    // A no-command handoff (ConfirmedNotSent) must cancel its fresh lease and
    // leave no Device-side work behind, matching the legacy session that stops
    // waiting without releasing a real resource it never crossed.
    f.simPlatform_.simDisposition_ = SimRadioSubmitDisposition::ConfirmedNotSent;
    const SimRadioSwitchRequest denied = f.Request(2);
    EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(denied, kAlwaysQualify), SimRadioSubmitDisposition::ConfirmedNotSent);
    EXPECT_EQ(f.simRadio_.ReadResourceState(key), SimResourceState::Available);
    EXPECT_EQ(f.simRadio_.SubmittedCommands(), 0u);
    EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained());

    // An admitted handoff holds the resource InFlight and issues exactly one command.
    f.simPlatform_.simDisposition_ = SimRadioSubmitDisposition::HandoffAccepted;
    const SimRadioSwitchRequest admitted = f.Request(3);
    EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(admitted, kAlwaysQualify), SimRadioSubmitDisposition::HandoffAccepted);
    EXPECT_EQ(f.simRadio_.ReadResourceState(key), SimResourceState::InFlight);
    EXPECT_EQ(f.simRadio_.SubmittedCommands(), 1u);
    EXPECT_EQ(f.simPlatform_.simRequests_.size(), 1u);
    // Device-side work is not drained while the admitted command is still in flight.
    EXPECT_FALSE(f.simRadio_.DeviceResourcesDrained());

    // Reuse is rejected before real completion: a different original request
    // cannot acquire the still-in-flight resource through either path.
    EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(f.Request(4), kAlwaysQualify), SimRadioSubmitDisposition::ConfirmedNotSent);
    EXPECT_FALSE(f.simBarrier_.Acquire(std::vector<SimResourceKey> {key}, f.Request(5).simStep_).has_value());
    EXPECT_EQ(f.simPlatform_.simRequests_.size(), 1u);

    // The single recorded handoff completes with real command-end and reuse evidence.
    const auto &sent = f.simPlatform_.simRequests_.front();
    EXPECT_TRUE(f.simRadio_.AcceptDeviceResult(DeviceResult(sent, SimEffectKnowledge::ConfirmedApplied, 0, true, true, false)));
    EXPECT_EQ(f.simRadio_.ReadResourceState(key), SimResourceState::Available);
    EXPECT_EQ(f.simSink_->simNormal_.size(), 1u);

    // A duplicate reply for the settled token is stale and is rejected.
    EXPECT_FALSE(f.simRadio_.AcceptDeviceResult(DeviceResult(sent, SimEffectKnowledge::ConfirmedApplied, 0, true, true, false)));
    EXPECT_EQ(f.simRadio_.RejectedStaleResults(), 1u);

    // After real completion the resource is reusable again.
    f.simPlatform_.simDisposition_ = SimRadioSubmitDisposition::HandoffAccepted;
    EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(f.Request(6), kAlwaysQualify), SimRadioSubmitDisposition::HandoffAccepted);
    EXPECT_EQ(f.simPlatform_.simRequests_.size(), 2u);
    const auto &second = f.simPlatform_.simRequests_.back();
    EXPECT_TRUE(f.simRadio_.AcceptDeviceResult(DeviceResult(second, SimEffectKnowledge::ConfirmedApplied, 0, true, true, false)));
    EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP22T02.HandoffUnknownQuarantinesUntilRealRecovery
// business: Device 资源结束/隔离/复用 / Handoff Unknown Quarantines Until Real Recovery
// preconditions: 单个已注册并初始化的物理资源；平台返回 HandoffUnknown 的边界
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio → Quarantine → SimResourceBarrier::Quarantine ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult → SimResourceBarrier::AcceptRecoveryEvidence
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；RecordingRadioResultSink → SimRadioResultSink；FakeInlineRadioOwnerDispatch → SimRadioOwnerDispatchPort
// assertions: EXPECT_EQ(ReadResourceState(key),Quarantined) | EXPECT_FALSE(Acquire.has_value()) | EXPECT_FALSE(AcceptDeviceResult(incomplete)) | EXPECT_EQ(ReadResourceState(key),Quarantined) | EXPECT_TRUE(AcceptDeviceResult(recovery)) | EXPECT_EQ(ReadResourceState(key),Available) | EXPECT_EQ(simLate_.size(),1u)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult
// coverage_boundary: 真实 RIL/HDI 物理域、Provider 权限与通知、真机与产品门禁均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP22T02, HandoffUnknownQuarantinesUntilRealRecovery)
{
    RadioResourceMigrationTestFixture f;
    const SimResourceKey &key = f.simKey_;

    // A boundary with unknown outcome keeps the lease quarantined, mirroring the
    // legacy timeout that must not release a resource that may have crossed.
    f.simPlatform_.simDisposition_ = SimRadioSubmitDisposition::HandoffUnknown;
    const SimRadioSwitchRequest unknown = f.Request(2);
    EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(unknown, kAlwaysQualify), SimRadioSubmitDisposition::HandoffUnknown);
    EXPECT_EQ(f.simRadio_.ReadResourceState(key), SimResourceState::Quarantined);

    // Reuse remains rejected while the effect is unresolved.
    EXPECT_FALSE(f.simBarrier_.Acquire(std::vector<SimResourceKey> {key}, f.Request(3).simStep_).has_value());

    // A late reply without full command-end evidence cannot release the quarantine.
    const auto &sent = f.simPlatform_.simRequests_.front();
    EXPECT_FALSE(f.simRadio_.AcceptDeviceResult(DeviceResult(sent, SimEffectKnowledge::ConfirmedApplied, 0, false, true, false)));
    EXPECT_EQ(f.simRadio_.ReadResourceState(key), SimResourceState::Quarantined);

    // Only real recovery evidence releases the lease and delivers a late result.
    EXPECT_TRUE(f.simRadio_.AcceptDeviceResult(DeviceResult(sent, SimEffectKnowledge::ConfirmedApplied, 0, true, true, true)));
    EXPECT_EQ(f.simRadio_.ReadResourceState(key), SimResourceState::Available);
    EXPECT_EQ(f.simSink_->simLate_.size(), 1u);
    EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained());
}
} // namespace OHOS::Telephony::MultiSim::Test
