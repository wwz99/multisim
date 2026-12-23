/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include <condition_variable>
#include <future>
#include <gtest/gtest.h>
#include "device/resource/resource_radio_runtime.h"
namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch epoch{6,2};
const SimResourceKey key{"same-physical-modem"};
const SimRadioSendQualification kOnlyRadioQualification = [](const SimRadioPermissionRegistration &permit) {
    const std::atomic<bool> ownerStopping {false};
    return permit(ownerStopping);
};
/** @brief Records owner-delivered original radio receipts without duplicating policy. */
struct RecordingRadioResultSink : SimRadioResultSink {
    std::vector<uint64_t> simDeliveries_;
    std::function<void()> simOnDelivery_;
    void AcceptRadioStep(const SimRadioSwitchResult &r) override
    {
        simDeliveries_.push_back(r.simStep_.simRequest_.simValue_);
        if (simOnDelivery_) { simOnDelivery_(); }
    }
    void AcceptLateRadioEvidence(const SimRadioSwitchResult &) override {}
};
/**
 * @brief Owner dispatcher that blocks the first post and retains the second.
 *
 * It creates a deterministic queue/post race; it does not stand in for production
 * thread safety or prove task destruction on a real host executor.
 */
struct FakeRadioOwnerDispatchPort : SimRadioOwnerDispatchPort {
    mutable std::mutex simMutex_;
    std::condition_variable simChanged_;
    unsigned simPosts_ = 0;
    bool simReleaseFirst_ = false;
    std::function<void()> simSecond_;
    SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> f) override
    {
        std::unique_lock<std::mutex> lock(simMutex_);
        if (++simPosts_ == 1) {
            simChanged_.notify_all();
            simChanged_.wait(lock,[&] { return simReleaseFirst_; });
            return {SimRadioOwnerTaskDisposition::ConfirmedNotQueued};
        }
        if (simPosts_ == 2) {
            simSecond_ = std::move(f);
            return {SimRadioOwnerTaskDisposition::Queued};
        }
        lock.unlock();
        f();
        return {SimRadioOwnerTaskDisposition::Queued};
    }
    std::optional<bool> RadioOwnerCallbacksDrained() const override
    {
        std::lock_guard<std::mutex> lock(simMutex_);
        return !simSecond_;
    }
};
/** @brief Radio platform fake with configurable submit evidence and permit checks. */
struct FakeRadioPlatformPort : SimRadioPlatformPort {
    std::function<SimRadioSubmitResult(const SimRadioSwitchRequest &, uint64_t)> simOnSubmit_;
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override { return {slot}; }
    SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &request, uint64_t token,
        const SimRadioSendPermit &permit) override
    {
        if (!permit()) { return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt}; }
        if (simOnSubmit_) { return simOnSubmit_(request, token); }
        return {SimRadioSubmitDisposition::HandoffAccepted, static_cast<int32_t>(token)};
    }
    void EndLegacySenseSwitch(const SimStepRef &, const SimRadioDomainId &) override {}
};
/** @brief Owner dispatcher that executes inline unless a test selects another hook. */
struct FakeInlineRadioOwnerDispatchPort final : SimRadioOwnerDispatchPort {
    std::function<void(std::function<void()>)> simOnPost_;
    std::function<bool()> simOnAudit_;
    SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
    {
        if (simOnPost_) { simOnPost_(std::move(task)); } else { task(); }
        return {SimRadioOwnerTaskDisposition::Queued};
    }
    std::optional<bool> RadioOwnerCallbacksDrained() const override
    { return !simOnAudit_ || simOnAudit_(); }
};
SimRadioSwitchRequest Request(uint64_t id)
{
    return {{{id, epoch, SimRequestOwner::Assignment}, 1, 1}, SimSlotId{0}, SimRadioDomainId{"same-domain"},
        SimPrimarySwitchMode::WithoutModemRestart, std::nullopt, 1, 0, 1};
}
SimRadioDeviceResult Reply(uint64_t id)
{
    auto req = Request(id);
    return {id, {req.simStep_, req.simTarget_, req.simExpectedBinding_, req.simProtocolSession_, req.simPhase_, false,
        SimEffectKnowledge::ConfirmedApplied, 0}, true, true, true, static_cast<int32_t>(id)};
}
/** @brief Selects the Oracle path used to observe owner-task drain. */
enum class OwnerDrainObservationPath { OBSERVE_CALLBACKS, FLUSH_DELIVERIES, STOP_AND_OBSERVE };
const char *OwnerDrainObservationPathName(OwnerDrainObservationPath path)
{
    switch (path) {
        case OwnerDrainObservationPath::OBSERVE_CALLBACKS:
            return "observe_owner_callbacks";
        case OwnerDrainObservationPath::FLUSH_DELIVERIES:
            return "flush_owner_deliveries";
        case OwnerDrainObservationPath::STOP_AND_OBSERVE:
            return "stop_admission_and_observe_drain";
    }
    return "unknown";
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: TargetRadioReceipt.OwnerAuditLetsAnotherThreadReadTheOriginalResource
// business: Radio 回执及 Owner 交付 / Owner Audit Lets Another Thread Read The Original Resource
// preconditions: 受控 Submit 回执和 Owner 队列
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::OwnerCallbacksDrained
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::OwnerCallbacksDrained
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: EXPECT_TRUE(drained) | EXPECT_TRUE(readBeforeReturning) | EXPECT_EQ(caller.get(), SimResourceState::Available)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::OwnerCallbacksDrained
// coverage_boundary: 完整 SimModule、真实 Radio/RIL 和宿主调度
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetRadioReceipt, OwnerAuditLetsAnotherThreadReadTheOriginalResource)
{
    for (const auto path : {OwnerDrainObservationPath::OBSERVE_CALLBACKS,
        OwnerDrainObservationPath::FLUSH_DELIVERIES, OwnerDrainObservationPath::STOP_AND_OBSERVE}) {
        SCOPED_TRACE(OwnerDrainObservationPathName(path));
        SimResourceBarrier barrier{epoch};
        FakeRadioPlatformPort device;
        auto sink = std::make_shared<RecordingRadioResultSink>();
        auto dispatch = std::make_shared<FakeInlineRadioOwnerDispatchPort>();
        SimResourceRadioRuntime runtime{barrier, device, {key}, SimResourceRadioRuntime::Mode::Execute};
        ASSERT_TRUE(barrier.RegisterForInitialCheck(key));
        ASSERT_TRUE(runtime.Initialize(key, {epoch, true, true}));
        runtime.BindResultSink(sink);
        runtime.BindOwnerDispatch(dispatch);
        std::promise<void> read;
        auto start = read.get_future();
        auto caller = std::async(std::launch::async, [&] {
            start.wait();
            return runtime.ReadResourceState(key);
        });
        bool readBeforeReturning = false;
        dispatch->simOnAudit_ = [&] {
            read.set_value();
            readBeforeReturning = caller.wait_for(std::chrono::seconds(2)) == std::future_status::ready;
            return true;
        };

        const bool drained = path == OwnerDrainObservationPath::OBSERVE_CALLBACKS ?
            runtime.OwnerCallbacksDrained() :
            path == OwnerDrainObservationPath::FLUSH_DELIVERIES ? runtime.FlushOwnerDeliveries() :
            runtime.StopAcceptingAndObserveDrained();
        EXPECT_TRUE(drained);
        EXPECT_TRUE(readBeforeReturning);
        EXPECT_EQ(caller.get(), SimResourceState::Available);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetRadioReceipt.NewDeliveryDuringOwnerAuditPreventsDrainAndRepost
// business: Radio 回执及 Owner 交付 / New Delivery During Owner Audit Prevents Drain And Repost
// preconditions: 受控 Submit 回执和 Owner 队列
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: EXPECT_TRUE(sink->deliveries.empty()) | EXPECT_TRUE(runtime.OwnerCallbacksDrained()) | EXPECT_EQ(sink->deliveries, std::vector<uint64_t> {1})
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: 完整 SimModule、真实 Radio/RIL 和宿主调度
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetRadioReceipt, NewDeliveryDuringOwnerAuditPreventsDrainAndRepost)
{
    for (const bool flush : {false, true}) {
        SCOPED_TRACE(flush);
        SimResourceBarrier barrier{epoch};
        FakeRadioPlatformPort device;
        auto sink = std::make_shared<RecordingRadioResultSink>();
        auto dispatch = std::make_shared<FakeInlineRadioOwnerDispatchPort>();
        SimResourceRadioRuntime runtime{barrier, device, {key}, SimResourceRadioRuntime::Mode::Execute};
        ASSERT_TRUE(barrier.RegisterForInitialCheck(key));
        ASSERT_TRUE(runtime.Initialize(key, {epoch, true, true}));
        runtime.BindResultSink(sink);
        runtime.BindOwnerDispatch(dispatch);
        ASSERT_EQ(runtime.SwitchPrimaryRadio(Request(1), kOnlyRadioQualification),
            SimRadioSubmitDisposition::HandoffAccepted);
        std::vector<std::function<void()>> posted;
        dispatch->simOnPost_ = [&](std::function<void()> task) { posted.push_back(std::move(task)); };
        std::promise<void> entered;
        auto auditing = entered.get_future();
        std::promise<void> release;
        auto mayReturn = release.get_future();
        dispatch->simOnAudit_ = [&] {
            entered.set_value();
            mayReturn.wait();
            return true;
        };
        auto audit = std::async(std::launch::async, [&] {
            return flush ? runtime.FlushOwnerDeliveries() : runtime.OwnerCallbacksDrained();
        });
        if (auditing.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
            release.set_value();
            FAIL() << "The runtime did not query the Owner";
        }
        auto incoming = std::async(std::launch::async, [&] { return runtime.AcceptDeviceResult(Reply(1)); });
        const auto receivedBeforeAuditReturned = incoming.wait_for(std::chrono::seconds(2));
        release.set_value();
        EXPECT_EQ(receivedBeforeAuditReturned, std::future_status::ready);
        EXPECT_TRUE(incoming.get());
        EXPECT_FALSE(audit.get());
        EXPECT_TRUE(runtime.DeviceResourcesDrained());
        ASSERT_EQ(posted.size(), 1u);
        EXPECT_TRUE(sink->simDeliveries_.empty());
        posted.front()();
        dispatch->simOnAudit_ = {};
        EXPECT_TRUE(runtime.OwnerCallbacksDrained());
        EXPECT_EQ(sink->simDeliveries_, std::vector<uint64_t> {1});
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetRadioReceipt.FinishedDeliveryDuringOwnerAuditInvalidatesTheOriginalObservation
// business: Radio 回执及 Owner 交付 / Finished Delivery During Owner Audit Invalidates The Original Observation
// preconditions: 受控 Submit 回执和 Owner 队列
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: EXPECT_TRUE(runtime.AcceptDeviceResult(Reply(1))) | EXPECT_EQ(runtime.ReadCloseReceipt().ownerActivity, observed)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: 完整 SimModule、真实 Radio/RIL 和宿主调度
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetRadioReceipt, FinishedDeliveryDuringOwnerAuditInvalidatesTheOriginalObservation)
{
    SimResourceBarrier barrier {epoch};
    FakeRadioPlatformPort device;
    const auto sink = std::make_shared<RecordingRadioResultSink>();
    const auto dispatch = std::make_shared<FakeInlineRadioOwnerDispatchPort>();
    SimResourceRadioRuntime runtime {barrier, device, {key}, SimResourceRadioRuntime::Mode::Execute};
    ASSERT_TRUE(barrier.RegisterForInitialCheck(key));
    ASSERT_TRUE(runtime.Initialize(key, {epoch, true, true}));
    runtime.BindResultSink(sink);
    runtime.BindOwnerDispatch(dispatch);
    ASSERT_EQ(runtime.SwitchPrimaryRadio(Request(1), kOnlyRadioQualification),
        SimRadioSubmitDisposition::HandoffAccepted);
    const auto earlier = runtime.ReadCloseReceipt().simOwnerActivity_;
    dispatch->simOnAudit_ = [&] {
        EXPECT_TRUE(runtime.AcceptDeviceResult(Reply(1)));
        EXPECT_EQ(sink->simDeliveries_, std::vector<uint64_t> {1});
        return true;
    };
    uint64_t observed = earlier;
    EXPECT_FALSE(runtime.OwnerCallbacksDrained(&observed));
    EXPECT_EQ(observed, earlier);
    dispatch->simOnAudit_ = {};
    ASSERT_TRUE(runtime.OwnerCallbacksDrained(&observed));
    EXPECT_GT(observed, earlier);
    EXPECT_EQ(runtime.ReadCloseReceipt().simOwnerActivity_, observed);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetRadioReceipt.RefusedPostDoesNotRemoveAnotherRequestsReceipt
// business: Radio 回执及 Owner 交付 / Refused Post Does Not Remove Another Requests Receipt
// preconditions: 受控 Submit 回执和 Owner 队列
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: EXPECT_TRUE(acceptedSecond) | EXPECT_TRUE(runtime.FlushOwnerDeliveries()) | EXPECT_EQ(sink->deliveries, (std::vector<uint64_t> {2, 1}))
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: 完整 SimModule、真实 Radio/RIL 和宿主调度
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetRadioReceipt, RefusedPostDoesNotRemoveAnotherRequestsReceipt)
{
    SimResourceBarrier barrier{epoch};
    FakeRadioPlatformPort device;
    auto sink = std::make_shared<RecordingRadioResultSink>();
    auto dispatch = std::make_shared<FakeRadioOwnerDispatchPort>();
    SimResourceRadioRuntime runtime{barrier, device, {key}, SimResourceRadioRuntime::Mode::Execute};
    ASSERT_TRUE(barrier.RegisterForInitialCheck(key));
    ASSERT_TRUE(runtime.Initialize(key, {epoch, true, true}));
    runtime.BindResultSink(sink);
    runtime.BindOwnerDispatch(dispatch);
    runtime.SwitchPrimaryRadio(Request(1), kOnlyRadioQualification);
    auto first = std::async(std::launch::async, [&]{ return runtime.AcceptDeviceResult(Reply(1)); });
    {
        std::unique_lock<std::mutex> lock(dispatch->simMutex_);
        if (!dispatch->simChanged_.wait_for(lock,std::chrono::seconds(5),[&]{ return dispatch->simPosts_ == 1; })) {
            dispatch->simReleaseFirst_ = true;
            dispatch->simChanged_.notify_all();
            FAIL() << "The first completion did not reach the dispatch boundary";
        }
    }
    runtime.SwitchPrimaryRadio(Request(2), kOnlyRadioQualification);
    const bool acceptedSecond = runtime.AcceptDeviceResult(Reply(2));
    std::function<void()> postedSecond;
    {
        std::lock_guard<std::mutex> lock(dispatch->simMutex_);
        dispatch->simReleaseFirst_ = true;
        postedSecond = std::move(dispatch->simSecond_);
    }
    dispatch->simChanged_.notify_all();
    EXPECT_FALSE(first.get());
    ASSERT_TRUE(postedSecond);
    EXPECT_TRUE(acceptedSecond);
    postedSecond();
    EXPECT_TRUE(runtime.FlushOwnerDeliveries());
    EXPECT_EQ(sink->simDeliveries_, (std::vector<uint64_t> {2, 1}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetRadioReceipt.FlushCannotRepostWhileOriginalPostIsStillInFlight
// business: Radio 回执及 Owner 交付 / Flush Cannot Repost While Original Post Is Still In Flight
// preconditions: 受控 Submit 回执和 Owner 队列
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: EXPECT_EQ(sink->deliveries, std::vector<uint64_t> {1}) | EXPECT_TRUE(runtime.OwnerCallbacksDrained()) | EXPECT_TRUE(runtime.StopAcceptingAndObserveDrained())
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: 完整 SimModule、真实 Radio/RIL 和宿主调度
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetRadioReceipt, FlushCannotRepostWhileOriginalPostIsStillInFlight)
{
    SimResourceBarrier barrier{epoch};
    FakeRadioPlatformPort device;
    auto sink = std::make_shared<RecordingRadioResultSink>();
    auto dispatch = std::make_shared<FakeRadioOwnerDispatchPort>();
    SimResourceRadioRuntime runtime{barrier, device, {key}, SimResourceRadioRuntime::Mode::Execute};
    ASSERT_TRUE(barrier.RegisterForInitialCheck(key));
    ASSERT_TRUE(runtime.Initialize(key, {epoch, true, true}));
    runtime.BindResultSink(sink);
    runtime.BindOwnerDispatch(dispatch);
    ASSERT_EQ(runtime.SwitchPrimaryRadio(Request(1), kOnlyRadioQualification), SimRadioSubmitDisposition::HandoffAccepted);

    auto accept = std::async(std::launch::async, [&] { return runtime.AcceptDeviceResult(Reply(1)); });
    {
        std::unique_lock<std::mutex> lock(dispatch->simMutex_);
        if (!dispatch->simChanged_.wait_for(lock, std::chrono::seconds(5), [&] { return dispatch->simPosts_ == 1; })) {
            dispatch->simReleaseFirst_ = true;
            dispatch->simChanged_.notify_all();
            FAIL() << "Original completion did not reach the dispatch boundary";
        }
    }
    EXPECT_TRUE(runtime.DeviceResourcesDrained());
    EXPECT_FALSE(runtime.OwnerCallbacksDrained());
    EXPECT_FALSE(runtime.FlushOwnerDeliveries()) << "A second thread reposted an in-flight Owner receipt";
    std::function<void()> reposted;
    {
        std::lock_guard<std::mutex> lock(dispatch->simMutex_);
        EXPECT_EQ(dispatch->simPosts_, 1u);
        reposted = std::move(dispatch->simSecond_);
        dispatch->simReleaseFirst_ = true;
    }
    dispatch->simChanged_.notify_all();
    EXPECT_FALSE(accept.get());
    if (reposted) { reposted(); }

    EXPECT_TRUE(runtime.FlushOwnerDeliveries());
    std::function<void()> retry;
    {
        std::lock_guard<std::mutex> lock(dispatch->simMutex_);
        retry = std::move(dispatch->simSecond_);
    }
    if (retry) { retry(); }
    EXPECT_EQ(sink->simDeliveries_, std::vector<uint64_t> {1});
    EXPECT_TRUE(runtime.OwnerCallbacksDrained());
    EXPECT_TRUE(runtime.StopAcceptingAndObserveDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetRadioReceipt.EarlyDeliveryCannotOverwriteOriginalSubmitResult
// business: Radio 回执及 Owner 交付 / Early Delivery Cannot Overwrite Original Submit Result
// preconditions: 受控 Submit 回执和 Owner 队列
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
// assertions: EXPECT_TRUE(runtime.AcceptDeviceResult(Reply(1))) | EXPECT_EQ(runtime.SubmittedCommands(), 1u) | EXPECT_EQ(runtime.ReadResourceState(key), SimResourceState::Available)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: 完整 SimModule、真实 Radio/RIL 和宿主调度
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetRadioReceipt, EarlyDeliveryCannotOverwriteOriginalSubmitResult)
{
    SimResourceBarrier barrier{epoch};
    FakeRadioPlatformPort device;
    auto sink = std::make_shared<RecordingRadioResultSink>();
    auto dispatch = std::make_shared<FakeInlineRadioOwnerDispatchPort>();
    SimResourceRadioRuntime runtime{barrier, device, {key}, SimResourceRadioRuntime::Mode::Execute};
    ASSERT_TRUE(barrier.RegisterForInitialCheck(key));
    ASSERT_TRUE(runtime.Initialize(key, {epoch, true, true}));
    runtime.BindResultSink(sink);
    runtime.BindOwnerDispatch(dispatch);
    device.simOnSubmit_ = [&](const SimRadioSwitchRequest &request, uint64_t token) -> SimRadioSubmitResult {
        if (request.simStep_.simRequest_.simValue_ == 2) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        EXPECT_EQ(token, 1u);
        EXPECT_TRUE(runtime.AcceptDeviceResult(Reply(1)));
        return {SimRadioSubmitDisposition::HandoffAccepted, static_cast<int32_t>(token)};
    };
    sink->simOnDelivery_ = [&] {
        EXPECT_EQ(runtime.SwitchPrimaryRadio(Request(2), kOnlyRadioQualification),
            SimRadioSubmitDisposition::ConfirmedNotSent);
    };

    EXPECT_EQ(runtime.SwitchPrimaryRadio(Request(1), kOnlyRadioQualification), SimRadioSubmitDisposition::HandoffAccepted);
    EXPECT_EQ(sink->simDeliveries_, (std::vector<uint64_t>{1}));
    EXPECT_EQ(runtime.SubmittedCommands(), 1u);
    EXPECT_EQ(runtime.ReadResourceState(key), SimResourceState::Available);
}
} // namespace OHOS::Telephony::MultiSim
