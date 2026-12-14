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
// Migration regression for the notification and callback-death compatibility
// layer. It characterizes the one-shot completion cell, the silent caller-death
// termination, and the module-role waiter consumption that the Legacy account
// callback list, DeathRecipient, and synchronous waiters must preserve. It does
// not exercise the six public Legacy notification outputs (Registry, common
// state observer, SIM state event, ICCID_LOADED, CARD_TYPE_CHANGE, and the
// READY/LOCKED/SIMLOCK observers): those remain Legacy-owned and their Target
// domain-event equivalents are tracked by the P6.4-T01 T3 implementation.

#include <gtest/gtest.h>

#include <optional>

#include "infrastructure/compatibility/api/legacy_boundary_ports.h"
#include "infrastructure/compatibility/events/completion_cell.h"
#include "infrastructure/compatibility/events/legacy_completion.h"
#include "infrastructure/compatibility/events/legacy_output_adapter.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/**
 * @brief Records the primary-host account notification and supplies neutral admission answers.
 *
 * The real host owns the account-changed publication; this fake only proves how
 * many times the completion adapter requested it and that no business state was
 * written by the compatibility layer itself.
 */
class RecordingLegacyPrimaryHostPort final : public SimLegacyPrimaryHostPort {
public:
    /** @brief Always reports a system caller so admission is not the subject of these cases. */
    bool IsSystemCaller(SimLegacyCallerRef) override { return true; }
    /** @brief Always allows telephony state changes for the same reason. */
    bool CanSetTelephonyState(SimLegacyCallerRef) override { return true; }
    /** @brief Treats every slot as supported by the Primary entry. */
    bool SupportsPrimarySlot(SimSlotId) override { return true; }
    /** @return A fixed original error code; these cases do not assert Primary failures. */
    int32_t PrimaryError(SimLegacyPrimaryError) const override { return -1; }
    /** @brief Counts the account-changed publication without forwarding to a real monitor. */
    void NotifyOriginalAccountChanged() override { ++simAccountNotifications_; }

    /** @brief Account-changed publications requested by the completion adapter. */
    unsigned simAccountNotifications_ {0};
};

/**
 * @brief Supplies the synchronous-wait port required by the completion adapter.
 *
 * The host owns the original thread and deadline policy. These cases do not
 * enter the synchronous wait path, so the port only records whether a wake-up
 * was requested; it remains a passive constructor dependency here.
 */
class RecordingLegacyPrimaryWaitPort final : public SimLegacyPrimaryWaitPort {
public:
    /** @return True when the readiness predicate already observes a delivered cell. */
    bool AwaitPrimaryResult(SimSynchronousWaitRef, std::optional<uint64_t>,
        const std::function<bool()> &ready) override { return ready(); }
    /** @brief Counts wake-up requests for a ready module-role waiter. */
    void NotifyPrimaryResult(SimSynchronousWaitRef) override { ++simWakeUps_; }

    /** @brief Waiter wake-up requests issued by the completion adapter. */
    unsigned simWakeUps_ {0};
};

/**
 * @brief Records the non-module completion fallback route.
 *
 * The fallback receives callback and internal routes that the compatibility
 * adapter does not own; recording it proves the adapter preserved the original
 * route instead of reinterpreting it as a module waiter.
 */
class RecordingLegacyIntCompletionPort final : public SimLegacyIntCompletionPort {
public:
    /** @brief Records one forwarded completion and its legacy result. */
    void CompleteLegacyInt(const SimCompletionPlan &plan, int32_t legacyResult) override
    {
        simForwarded_ = true;
        simAccountNotificationOnWholeSuccess_ = plan.simAccountNotificationOnWholeSuccess_;
        simLegacyResult_ = legacyResult;
    }

    /** @brief Whether a non-module completion was forwarded to the fallback. */
    bool simForwarded_ {false};
    /** @brief Whole-success notification policy recorded on the forwarded plan. */
    bool simAccountNotificationOnWholeSuccess_ {false};
    /** @brief Legacy result forwarded to the fallback. */
    int32_t simLegacyResult_ {0};
};

/**
 * @brief Records delivered public notifications in call/enqueue order.
 *
 * The compatibility layer emits the six public notification outputs through
 * this sink; recording them proves the preserved order and payload without
 * touching the real Registry, CES, or ObserverHandler transports.
 */
class RecordingPublicNotificationSink final : public SimPublicNotificationSink {
public:
    /** @brief Records one delivered public notification in arrival order. */
    void AcceptPublicNotification(const SimPublicNotification &notification) override
    {
        simNotifications_.push_back(notification);
    }

    /** @brief Delivered public notifications in arrival order. */
    std::vector<SimPublicNotification> simNotifications_;
};

/**
 * @brief Fake account callback whose stable address plays the Binder dedup identity.
 *
 * The optional changed hook lets one callback unregister another while Notify is
 * running, which proves the registry copies the record list before invoking any
 * callback outside the lock.
 */
class FakeAccountCallback final : public SimAccountCallbackPort {
public:
    explicit FakeAccountCallback(int32_t id) : simId_(id) {}
    /** @brief Invokes the optional hook, then counts the delivered notification. */
    void OnSimAccountChanged() override
    {
        if (simOnChanged_) { simOnChanged_(); }
        ++simNotifications_;
    }
    /** @return The fake's own address, mirroring AsObject().GetRefPtr() for dedup. */
    const void *Identity() const override { return this; }

    int32_t simId_;
    unsigned simNotifications_ {0};
    std::function<void()> simOnChanged_;
};

/**
 * @brief Fake host recording death-recipient allocation/attachment and account updates.
 *
 * Allocation and attachment failures are independently controllable so the test
 * can prove the early-return and log-only-and-register paths separately.
 */
class FakeAccountCallbackHost final : public SimAccountCallbackHostPort {
public:
    bool AllocateDeathRecipient(const SimAccountCallbackPort &) override
    {
        ++simAllocations_;
        return !simAllocateFail_;
    }
    bool AttachDeathRecipient() override
    {
        ++simAttachments_;
        return !simAttachFail_;
    }
    void UpdateIccAccount() override { ++simAccountUpdates_; }

    bool simAllocateFail_ {false};
    bool simAttachFail_ {false};
    unsigned simAllocations_ {0};
    unsigned simAttachments_ {0};
    unsigned simAccountUpdates_ {0};
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.PreservesCharacterizedBehavior
// business: 通知与回调死亡 / Preserves Characterized Behavior
// preconditions: 一个受控的兼容完成适配器，接入记录型 Primary 主机/等待端口和回退端口，并已通过 SimLegacyCompletion::RetainRoleWaiter 取得一个模块角色 waiter
// level: component_integration
// entry_type: direct_component
// production_entry: SimLegacyCompletion::CompleteLegacyInt
// production_source: infrastructure/compatibility/events/legacy_completion.cpp
// call_chain: SimLegacyCompletion::CompleteLegacyInt → SimCompletionCell::Deliver → SimLegacyPrimaryHostPort::NotifyOriginalAccountChanged → SimLegacyCompletion::TakeRoleResult ⇢ 后续输入/回执：SimLegacyCompletion::RetainRoleWaiter
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort；RecordingLegacyIntCompletionPort → SimLegacyIntCompletionPort
// assertions: EXPECT_TRUE(cell.Deliver(-23)) | EXPECT_FALSE(cell.Deliver(0)) | EXPECT_TRUE(ended.EndWait(reason)) | EXPECT_FALSE(ended.Deliver(0)) | EXPECT_EQ(host.simAccountNotifications_, 1u) | EXPECT_EQ(completion.TakeRoleResult(*waiter), std::optional<int32_t>{0}) | EXPECT_FALSE(completion.TakeRoleResult(*waiter))
// breakpoints: infrastructure/compatibility/events/legacy_completion.cpp#SimLegacyCompletion::CompleteLegacyInt | infrastructure/compatibility/events/completion_cell.h#SimCompletionCell::Deliver
// coverage_boundary: 六类公开通知输出、真实 Binder 死亡、Registry 重连与产品消费均 NOT_RUN；六类输出由 P6.4-T01 T3 领域事件实现后单独取证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, PreservesCharacterizedBehavior)
{
    using namespace OHOS::Telephony;
    // One-shot publication: a late or duplicate delivery cannot overwrite the
    // first stored result, matching the Legacy account callback list copy that
    // invokes each registered callback exactly once per notification.
    SimCompletionCell cell;
    EXPECT_TRUE(cell.Deliver(-23));
    EXPECT_EQ(cell.Result(), std::optional<int32_t> {-23});
    EXPECT_EQ(cell.State(), SimWaitState::Delivered);
    EXPECT_FALSE(cell.Deliver(0));
    EXPECT_EQ(cell.Result(), std::optional<int32_t> {-23});

    // Silent caller-death termination: once the cell ends for a terminal reason,
    // a late reply is dropped without a result, matching Legacy DeathRecipient
    // cleanup that silently unregisters the dead callback.
    for (const auto reason : {SimWaitState::CallerDied, SimWaitState::TimedOut, SimWaitState::CancelledWait}) {
        SimCompletionCell ended;
        EXPECT_TRUE(ended.EndWait(reason));
        EXPECT_FALSE(ended.Deliver(0));
        EXPECT_FALSE(ended.Result());
        EXPECT_EQ(ended.State(), reason);
        EXPECT_FALSE(ended.EndWait(SimWaitState::TimedOut)); // a second terminal transition is rejected
    }
    // A delivered or still-waiting cell cannot be terminated by an invalid reason.
    SimCompletionCell invalid;
    EXPECT_FALSE(invalid.EndWait(SimWaitState::Delivered));
    EXPECT_EQ(invalid.State(), SimWaitState::Waiting);

    // Module-role waiter is consumed exactly once and the account notification
    // fires only for the first whole-success completion, matching Legacy
    // NotifySimAccountChanged: one copy, one callback per subscriber, then the
    // account registry update.
    RecordingLegacyIntCompletionPort fallback;
    RecordingLegacyPrimaryHostPort host;
    RecordingLegacyPrimaryWaitPort wait;
    SimLegacyCompletion completion(fallback, &host, nullptr, nullptr, &wait);
    const auto waiter = completion.RetainRoleWaiter();
    ASSERT_TRUE(waiter);
    const SimCompletionPlan plan {SimSynchronousCompletionRoute {*waiter}, true};
    completion.CompleteLegacyInt(plan, 0);
    EXPECT_EQ(host.simAccountNotifications_, 1u);
    EXPECT_EQ(completion.TakeRoleResult(*waiter), std::optional<int32_t> {0});
    EXPECT_FALSE(completion.TakeRoleResult(*waiter)); // consumed once; no replay

    // A late duplicate completion for the already-consumed waiter is dropped and
    // must not publish a second account notification.
    completion.CompleteLegacyInt(plan, 0);
    EXPECT_EQ(host.simAccountNotifications_, 1u);

    // Non-module completion routes are forwarded to the configured fallback with
    // their original result and whole-success notification policy intact.
    const SimCompletionPlan callbackPlan {SimCallbackCompletionRoute {SimCompletionId {7}}, false};
    completion.CompleteLegacyInt(callbackPlan, -1);
    EXPECT_TRUE(fallback.simForwarded_);
    EXPECT_FALSE(fallback.simAccountNotificationOnWholeSuccess_);
    EXPECT_EQ(fallback.simLegacyResult_, -1);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.SixPublicNotificationOutputsPreserveOrderAndEnqueue
// business: 通知与回调死亡 / Six Public Notification Outputs Preserve Order And Enqueue
// preconditions: 一个记录型公开通知 sink 与一个公开通知时间线，输入受控的卡状态转换事实
// level: component_integration
// entry_type: direct_component
// production_entry: SimPublicNotificationTimeline::PublishStateTransition
// production_source: infrastructure/compatibility/events/legacy_output_adapter.h
// call_chain: SimPublicNotificationTimeline::PublishStateTransition → SimPublicNotificationSink::AcceptPublicNotification → SimPublicNotificationQueue::DispatchNext
// test_doubles: RecordingPublicNotificationSink → SimPublicNotificationSink
// assertions: EXPECT_EQ(sink.simNotifications_[0].simKind_, SimPublicNotificationKind::SimStateEvent) | EXPECT_EQ(sink.simNotifications_[1].simKind_, SimPublicNotificationKind::RegistryUpdate) | EXPECT_EQ(timeline.PendingCount(), 4u) | EXPECT_EQ(drained.simNotifications_[0].simKind_, SimPublicNotificationKind::CardTypeChanged)
// breakpoints: infrastructure/compatibility/events/legacy_output_adapter.h#SimPublicNotificationTimeline::PublishStateTransition
// coverage_boundary: 真实 Registry/CES/ObserverHandler 交付、Binder 死亡与产品消费均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, SixPublicNotificationOutputsPreserveOrderAndEnqueue)
{
    const SimSlotId slot {1};

    // A full transition (type changed, READY, ICCID present) publishes the two
    // synchronous outputs at call time and enqueues four observer-based outputs.
    RecordingPublicNotificationSink sink;
    SimPublicNotificationTimeline timeline;
    timeline.PublishStateTransition({slot, true, true, SimDedicatedStateKind::Ready, true}, sink);
    ASSERT_EQ(sink.simNotifications_.size(), 2u);
    EXPECT_EQ(sink.simNotifications_[0].simKind_, SimPublicNotificationKind::SimStateEvent);
    EXPECT_EQ(sink.simNotifications_[1].simKind_, SimPublicNotificationKind::RegistryUpdate);
    EXPECT_EQ(timeline.PendingCount(), 4u);

    // The observer-based notifications drain in the characterized order.
    RecordingPublicNotificationSink drained;
    while (timeline.HasPending()) {
        ASSERT_TRUE(timeline.DispatchNext(drained));
    }
    ASSERT_EQ(drained.simNotifications_.size(), 4u);
    EXPECT_EQ(drained.simNotifications_[0].simKind_, SimPublicNotificationKind::CardTypeChanged);
    EXPECT_EQ(drained.simNotifications_[1].simKind_, SimPublicNotificationKind::DedicatedState);
    EXPECT_EQ(drained.simNotifications_[1].simDedicated_, std::optional<SimDedicatedStateKind> {SimDedicatedStateKind::Ready});
    EXPECT_EQ(drained.simNotifications_[2].simKind_, SimPublicNotificationKind::StateChanged);
    EXPECT_EQ(drained.simNotifications_[3].simKind_, SimPublicNotificationKind::IccidLoaded);

    // A type-only change enqueues only the card-type output and publishes nothing synchronously.
    RecordingPublicNotificationSink typeOnlySink;
    SimPublicNotificationTimeline typeOnlyTimeline;
    typeOnlyTimeline.PublishStateTransition({slot, true, false, std::nullopt, false}, typeOnlySink);
    EXPECT_TRUE(typeOnlySink.simNotifications_.empty());
    EXPECT_EQ(typeOnlyTimeline.PendingCount(), 1u);
    RecordingPublicNotificationSink typeOnlyDrained;
    ASSERT_TRUE(typeOnlyTimeline.DispatchNext(typeOnlyDrained));
    ASSERT_EQ(typeOnlyDrained.simNotifications_.size(), 1u);
    EXPECT_EQ(typeOnlyDrained.simNotifications_[0].simKind_, SimPublicNotificationKind::CardTypeChanged);

    // A state change with no dedicated observer and no ICCID omits those two outputs.
    RecordingPublicNotificationSink absentSink;
    SimPublicNotificationTimeline absentTimeline;
    absentTimeline.PublishStateTransition({slot, false, true, std::nullopt, false}, absentSink);
    ASSERT_EQ(absentSink.simNotifications_.size(), 2u);
    EXPECT_EQ(absentTimeline.PendingCount(), 1u);
    RecordingPublicNotificationSink absentDrained;
    ASSERT_TRUE(absentTimeline.DispatchNext(absentDrained));
    ASSERT_EQ(absentDrained.simNotifications_.size(), 1u);
    EXPECT_EQ(absentDrained.simNotifications_[0].simKind_, SimPublicNotificationKind::StateChanged);

    // LOCKED and SIMLOCK select their own dedicated-observer discriminator.
    for (const auto kind : {SimDedicatedStateKind::Locked, SimDedicatedStateKind::SimLock}) {
        RecordingPublicNotificationSink lockedSink;
        SimPublicNotificationTimeline lockedTimeline;
        lockedTimeline.PublishStateTransition({slot, false, true, kind, false}, lockedSink);
        RecordingPublicNotificationSink lockedDrained;
        while (lockedTimeline.HasPending()) {
            ASSERT_TRUE(lockedTimeline.DispatchNext(lockedDrained));
        }
        ASSERT_EQ(lockedDrained.simNotifications_.size(), 2u);
        EXPECT_EQ(lockedDrained.simNotifications_[0].simKind_, SimPublicNotificationKind::DedicatedState);
        EXPECT_EQ(lockedDrained.simNotifications_[0].simDedicated_,
            std::optional<SimDedicatedStateKind> {kind});
        EXPECT_EQ(lockedDrained.simNotifications_[1].simKind_, SimPublicNotificationKind::StateChanged);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.AccountCallbackRegisterUnregisterNotifyAndDeath
// business: 通知与回调死亡 / Account Callback Register Unregister Notify And Death
// preconditions: 一个组件级账户回调注册器，接入记录型回调与死亡/账户更新主机
// level: component_integration
// entry_type: direct_component
// production_entry: SimAccountCallbackRegistry::Register
// production_source: infrastructure/compatibility/events/legacy_output_adapter.h
// call_chain: SimAccountCallbackRegistry::Register → SimAccountCallbackHostPort::AllocateDeathRecipient/AttachDeathRecipient → SimAccountCallbackRegistry::Notify → SimAccountCallbackPort::OnSimAccountChanged → SimAccountCallbackHostPort::UpdateIccAccount ⇢ 后续输入/回执：SimAccountCallbackRegistry::Unregister/OnRemoteDied
// test_doubles: FakeAccountCallback → SimAccountCallbackPort；FakeAccountCallbackHost → SimAccountCallbackHostPort
// assertions: EXPECT_EQ(Register(nullptr),ArgumentNull) | EXPECT_EQ(Register(cb1),Success) | EXPECT_EQ(RecordCount(),1u) | EXPECT_EQ(Register(cb1),Success) | EXPECT_EQ(Register(cb2),DeathRecipientAllocationFailed) | EXPECT_EQ(Register(cb3),Success) | EXPECT_EQ(Unregister(missing),MissingCallback) | EXPECT_EQ(cb3->simNotifications_,1u) | EXPECT_EQ(host.simAccountUpdates_,1u)
// breakpoints: infrastructure/compatibility/events/legacy_output_adapter.h#SimAccountCallbackRegistry::Register | infrastructure/compatibility/events/legacy_output_adapter.h#SimAccountCallbackRegistry::Notify
// coverage_boundary: 真实 Binder 对象去重、真实 DeathRecipient/AddDeathRecipient、Registry/CES/SA、产品消费均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, AccountCallbackRegisterUnregisterNotifyAndDeath)
{
    SimAccountCallbackRegistry registry;
    FakeAccountCallbackHost host;
    auto cb1 = std::make_shared<FakeAccountCallback>(1);
    auto cb2 = std::make_shared<FakeAccountCallback>(2);
    auto cb3 = std::make_shared<FakeAccountCallback>(3);

    // A null callback is rejected before any host interaction.
    EXPECT_EQ(registry.Register(100, nullptr, host), SimAccountCallbackResult::ArgumentNull);
    EXPECT_EQ(host.simAllocations_, 0u);

    // First registration allocates and attaches one death recipient.
    EXPECT_EQ(registry.Register(100, cb1, host), SimAccountCallbackResult::Success);
    EXPECT_EQ(registry.RecordCount(), 1u);
    EXPECT_EQ(host.simAllocations_, 1u);
    EXPECT_EQ(host.simAttachments_, 1u);

    // Duplicate registration by the same identity succeeds without another record.
    EXPECT_EQ(registry.Register(200, cb1, host), SimAccountCallbackResult::Success);
    EXPECT_EQ(registry.RecordCount(), 1u);
    EXPECT_EQ(host.simAllocations_, 1u);

    // Death-recipient allocation failure returns early and leaves no record.
    host.simAllocateFail_ = true;
    EXPECT_EQ(registry.Register(300, cb2, host), SimAccountCallbackResult::DeathRecipientAllocationFailed);
    EXPECT_EQ(registry.RecordCount(), 1u);
    host.simAllocateFail_ = false;

    // AddDeathRecipient failure is log-only: the record is still registered.
    host.simAttachFail_ = true;
    EXPECT_EQ(registry.Register(400, cb3, host), SimAccountCallbackResult::Success);
    EXPECT_EQ(registry.RecordCount(), 2u);
    host.simAttachFail_ = false;

    // Unregistering an absent callback reports MissingCallback.
    auto missing = std::make_shared<FakeAccountCallback>(9);
    EXPECT_EQ(registry.Unregister(missing), SimAccountCallbackResult::MissingCallback);
    EXPECT_EQ(registry.RecordCount(), 2u);

    // Notify invokes each registered callback exactly once, then updates the account once.
    registry.Notify(host);
    EXPECT_EQ(cb1->simNotifications_, 1u);
    EXPECT_EQ(cb3->simNotifications_, 1u);
    EXPECT_EQ(host.simAccountUpdates_, 1u);

    // Death cleanup silently removes the dead callback through the unregister path.
    registry.OnRemoteDied(cb1);
    EXPECT_EQ(registry.RecordCount(), 1u);
    registry.OnRemoteDied(cb3);
    EXPECT_EQ(registry.RecordCount(), 0u);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T01.AccountCallbackNotifyUsesSnapshotOutsideLock
// business: 通知与回调死亡 / Account Callback Notify Uses Snapshot Outside Lock
// preconditions: 两个已注册回调，其中一个在其回调内反注册另一个
// level: component_integration
// entry_type: direct_component
// production_entry: SimAccountCallbackRegistry::Notify
// production_source: infrastructure/compatibility/events/legacy_output_adapter.h
// call_chain: SimAccountCallbackRegistry::Notify → SimAccountCallbackPort::OnSimAccountChanged ⇢ 后续输入/回执：SimAccountCallbackRegistry::Unregister
// test_doubles: FakeAccountCallback → SimAccountCallbackPort；FakeAccountCallbackHost → SimAccountCallbackHostPort
// assertions: EXPECT_EQ(cb1->simNotifications_,1u) | EXPECT_EQ(cb2->simNotifications_,1u) | EXPECT_EQ(registry.RecordCount(),1u)
// breakpoints: infrastructure/compatibility/events/legacy_output_adapter.h#SimAccountCallbackRegistry::Notify
// coverage_boundary: 真实 Binder 死亡、Registry/CES/SA、产品消费均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T01, AccountCallbackNotifyUsesSnapshotOutsideLock)
{
    SimAccountCallbackRegistry registry;
    FakeAccountCallbackHost host;
    auto cb1 = std::make_shared<FakeAccountCallback>(1);
    auto cb2 = std::make_shared<FakeAccountCallback>(2);
    // cb1 removes cb2 while Notify is running; the pre-copied snapshot still invokes cb2.
    cb1->simOnChanged_ = [&] { (void)registry.Unregister(cb2); };
    ASSERT_EQ(registry.Register(1, cb1, host), SimAccountCallbackResult::Success);
    ASSERT_EQ(registry.Register(2, cb2, host), SimAccountCallbackResult::Success);

    registry.Notify(host);
    EXPECT_EQ(cb1->simNotifications_, 1u);
    EXPECT_EQ(cb2->simNotifications_, 1u); // snapshot retained cb2 for this round.
    EXPECT_EQ(registry.RecordCount(), 1u); // cb2 was removed during notify.
    EXPECT_EQ(host.simAccountUpdates_, 1u);
}
} // namespace OHOS::Telephony::MultiSim::Test
