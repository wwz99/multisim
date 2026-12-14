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
// Radio handoff and real device-end characterization at the runtime boundary.
// It composes the production SimResourceBarrier and SimResourceRadioRuntime and
// replaces only the external platform transport and Owner delivery domain. The
// scenarios below prove the handoff runs outside the runtime lock (a synchronous
// reentrant reply is buffered, not deadlocked), late replies for a settled token
// are rejected, and the same original request is never executed twice.
//
// Partial submission and abnormal termination of a multi-member protocol round
// are exercised by the existing TargetPrimaryB.ResourceBarrierStopSeparatesOwnerAndDeviceDrain
// and MigrationP22T02.HandoffUnknownQuarantinesUntilRealRecovery regressions; this
// ordinary single-member case focuses on handoff admission and reply correlation.
//
// Legacy anchors (read-only, verified in P3.4-T02 T1): MultiSimController::
// SetActiveSimToRil sends the RIL command and waits on a condition variable that
// releases its mutex, so an early reply does not lose the result and a late
// timeout returns the default value; RadioProtocolController::SetRadioProtocol
// rejects a concurrent communication through isCommunicating_.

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
 * @brief Test platform transport with a configurable disposition and a reentrant reply hook.
 *
 * The hook runs inside SubmitPrimaryRadio before the handoff result returns, so
 * it models a platform that answers synchronously while the runtime-to-platform
 * handoff is still open (the Legacy condition-variable early-reply case).
 */
class FakeRadioPlatformPort final : public SimRadioPlatformPort {
public:
    SimRadioSubmitDisposition simDisposition_ {SimRadioSubmitDisposition::HandoffAccepted};
    std::function<void(uint64_t, const SimRadioSwitchRequest &)> simOnSynchronousResponse_;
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
        if (simOnSynchronousResponse_) {
            simOnSynchronousResponse_(token, request);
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
 */
struct RadioResourceMigrationTestFixture {
    const SimResourceKey simKey_ {"host-primary-radio:migration-p34t02"};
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
// id: MigrationP34T02.PreservesCharacterizedBehavior
// business: Radio 交接与真设备结束 / Preserves Characterized Behavior
// preconditions: 单个已注册并初始化的物理资源；受控平台传输（支持同步早回 hook）与 Owner 投递
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio → SimRadioPlatformPort::SubmitPrimaryRadio（锁外）→ 同步早回 AcceptDeviceResult（缓冲）→ SimResourceBarrier::Complete ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；RecordingRadioResultSink → SimRadioResultSink；FakeInlineRadioOwnerDispatch → SimRadioOwnerDispatchPort
// assertions: EXPECT_EQ(SwitchPrimaryRadio(early),HandoffAccepted) | EXPECT_EQ(ReadResourceState(key),Available) | EXPECT_EQ(simNormal_.size(),1u) | EXPECT_FALSE(AcceptDeviceResult(late)) | EXPECT_EQ(RejectedStaleResults(),1u) | EXPECT_EQ(SwitchPrimaryRadio(admitted),HandoffAccepted) | EXPECT_EQ(ReadResourceState(key),InFlight) | EXPECT_EQ(SwitchPrimaryRadio(admitted),HandoffUnknown) | EXPECT_EQ(SwitchPrimaryRadio(other),ConfirmedNotSent)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult
// coverage_boundary: 真实 RIL/HDI 路由与复用、产品门禁、真机均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP34T02, PreservesCharacterizedBehavior)
{
    RadioResourceMigrationTestFixture f;
    const SimResourceKey &key = f.simKey_;

    // 锁外接交 + 早回：平台在 SubmitPrimaryRadio 内同步回包，证明接交发生在运行时锁之外
    // （否则此重入会死锁），且早回被缓冲后在 Submit 返回后被结清，不丢结果。
    uint64_t earlyToken = 0;
    f.simPlatform_.simOnSynchronousResponse_ = [&](uint64_t token, const SimRadioSwitchRequest &request) {
        earlyToken = token;
        (void)f.simRadio_.AcceptDeviceResult({token, Result(request, SimEffectKnowledge::ConfirmedApplied, 0),
            true, true, false, std::make_optional(static_cast<int32_t>(token))});
    };
    const SimRadioSwitchRequest early = f.Request(2);
    EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(early, kAlwaysQualify), SimRadioSubmitDisposition::HandoffAccepted);
    EXPECT_EQ(f.simRadio_.ReadResourceState(key), SimResourceState::Available);
    EXPECT_EQ(f.simSink_->simNormal_.size(), 1u);
    f.simPlatform_.simOnSynchronousResponse_ = nullptr;

    // 晚回：已结清 token 的迟到回包被拒绝。
    EXPECT_FALSE(f.simRadio_.AcceptDeviceResult({earlyToken, Result(early, SimEffectKnowledge::ConfirmedApplied, 0),
        true, true, false, std::make_optional(static_cast<int32_t>(earlyToken))}));
    EXPECT_EQ(f.simRadio_.RejectedStaleResults(), 1u);

    // 拒绝重复执行：同一原请求的第二次提交（成员已准入）返回 HandoffUnknown；
    // 不同原请求在资源 InFlight 期间 Acquire 失败返回 ConfirmedNotSent。
    const SimRadioSwitchRequest admitted = f.Request(3);
    EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(admitted, kAlwaysQualify), SimRadioSubmitDisposition::HandoffAccepted);
    EXPECT_EQ(f.simRadio_.ReadResourceState(key), SimResourceState::InFlight);
    EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(admitted, kAlwaysQualify), SimRadioSubmitDisposition::HandoffUnknown);
    EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(f.Request(4), kAlwaysQualify), SimRadioSubmitDisposition::ConfirmedNotSent);
    // 早回已记录一次（step 2），admitted 记录一次（step 3）；重复与忙时提交不新增。
    EXPECT_EQ(f.simPlatform_.simRequests_.size(), 2u);

    // 真实命令结束 + 可复用证据后，资源恢复 Available，设备排空。
    const auto &sent = f.simPlatform_.simRequests_.back();
    EXPECT_TRUE(f.simRadio_.AcceptDeviceResult(DeviceResult(sent, SimEffectKnowledge::ConfirmedApplied, 0, true, true, false)));
    EXPECT_EQ(f.simRadio_.ReadResourceState(key), SimResourceState::Available);
    EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained());
}
} // namespace OHOS::Telephony::MultiSim::Test
