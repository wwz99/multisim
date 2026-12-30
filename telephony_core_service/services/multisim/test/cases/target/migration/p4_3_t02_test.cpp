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

/** @file Drives the Card STK event runtime against the shared scenario and the retry/restart contract. */
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../../shared/stk_event_scenario.h"
#include "card/stk/stk_event_runtime.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using namespace SimGuard;
using Dispatch = SimStkDispatch;
using Kind = SimStkEventKind;

/**
 * @brief Controlled extension publish path and modem readiness notification.
 *
 * Publishes fail unless simAcceptPublish_ is set, matching the Legacy Host where no bundle
 * manager answers. Attempts are recorded under the Legacy action names for diagnosis.
 */
class FakeStkEventPort final : public SimStkEventPort {
public:
    bool Publish(SimSlotId, Kind kind, const std::string &payload) override
    {
        simAttempts_.push_back(Label(kind, payload));
        if (simAcceptPublish_) {
            ++simAccepted_;
            return true;
        }
        return false;
    }

    void NotifyCardReady(SimSlotId) override
    {
        ++simReadyCalls_;
    }

    /** @brief Formats an attempt the way the Legacy observer names the published Want. */
    static std::string Label(Kind kind, const std::string &payload)
    {
        switch (kind) {
            case Kind::PROACTIVE_COMMAND:
                return "PROACTIVE_COMMAND:" + payload;
            case Kind::SESSION_END:
                return "SESSION_END:-";
            case Kind::CARD_STATE_CHANGED:
                return "CARD_STATE_CHANGED:" + payload;
            case Kind::REFRESH:
                return "REFRESH:" + payload;
        }
        return "UNKNOWN";
    }

    bool simAcceptPublish_ {false};
    int simAccepted_ {0};
    int simReadyCalls_ {0};
    std::vector<std::string> simAttempts_;
};

/** @brief Runs one scenario step on the runtime the way the module ingress will. */
void RunStep(SimStkEventRuntime &runtime, StkEventStep step)
{
    constexpr SimSlotId slot {1};
    switch (step) {
        case StkEventStep::SessionEnd:
            runtime.OnSessionEnd(slot);
            return;
        case StkEventStep::CardAbsent:
            runtime.OnCardStateChanged(slot, false);
            return;
        case StkEventStep::CardPresent:
            runtime.OnCardStateChanged(slot, true);
            return;
        case StkEventStep::Refresh:
            runtime.OnRefresh(slot, 0);
            return;
        case StkEventStep::Proactive:
            runtime.OnProactiveCommand(slot, "cmd-1");
            return;
    }
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP43T02.StkEventOutputs
// business: STK 事件调制解调器可见效果 / STK Event Modem Visibility
// preconditions: 拒绝发布的扩展通道与可控卡态
// level: component_integration
// entry_type: direct_component
// production_entry: SimStkEventRuntime::OnCardStateChanged
// production_source: card/stk/stk_event_runtime.cpp
// call_chain: SimStkEventRuntime::OnCardStateChanged → SimStkEventRuntime::OnSessionEnd → SimStkEventRuntime::OnRefresh
// test_doubles: FakeStkEventPort（拒绝发布、记录尝试、计数就绪通知）
// assertions: trace.Check(card-present) == "stkReady=1" | trace.Check(session-end) == "stkReady=0" | EXPECT_EQ(port.simAttempts_.size(), 4u)
// breakpoints: card/stk/stk_event_runtime.cpp#SimStkEventRuntime::OnCardStateChanged
// coverage_boundary: 真实扩展与 BMS 事件、3 秒调度器、发布次数与队列节律（Legacy Host 不可观察）、厂商 EXT
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP43T02, StkEventOutputs)
{
    FakeStkEventPort port;
    SimStkEventRuntime runtime(port);
    constexpr SimSlotId slot {1};
    ExerciseStkEvents(BehaviorSide::Target, [&](StkEventStep step) { RunStep(runtime, step); }, [&] {
        return "stkReady=" + std::to_string(port.simReadyCalls_);
    });
    EXPECT_EQ(port.simReadyCalls_, 1);
    EXPECT_EQ(port.simAttempts_.size(), 4u); // session end, removal, refresh and the command all tried the extension
    EXPECT_EQ(runtime.Queued(), 1u);
    EXPECT_FALSE(runtime.ProactiveSucceeded());
    EXPECT_EQ(runtime.Drain(), 1u);
    EXPECT_EQ(runtime.RetryTick(), Dispatch::IDLE);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP43T02.RetryBudgetRestartsOnApplicationReadyAndDrains
// business: STK 重试耗尽后的重启与 Drain / STK Retry Restart on Application Ready and Drain
// preconditions: 发布先失败后接受；预算耗尽后应用就绪
// level: component_integration
// entry_type: direct_component
// production_entry: SimStkEventRuntime::OnApplicationReady
// production_source: card/stk/stk_event_runtime.cpp
// call_chain: SimStkEventRuntime::OnApplicationReady → SimStkEventRuntime::RetryTick → SimStkEventRuntime::Drain
// test_doubles: FakeStkEventPort（可控接受）
// assertions: EXPECT_EQ(runtime.RetryTick(), Dispatch::EXHAUSTED) | EXPECT_EQ(runtime.OnApplicationReady(), Dispatch::RESTART_SCHEDULED) | EXPECT_EQ(runtime.Drain(), 2u)
// breakpoints: card/stk/stk_event_runtime.cpp#SimStkEventRuntime::OnApplicationReady
// coverage_boundary: 真实 BMS 事件与调度器
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP43T02, RetryBudgetRestartsOnApplicationReadyAndDrains)
{
    FakeStkEventPort port;
    SimStkEventRuntime runtime(port);
    constexpr SimSlotId slot {1};
    // The first command fails and gets the full budget; the tenth tick exhausts it.
    EXPECT_EQ(runtime.OnProactiveCommand(slot, "cmd-1"), Dispatch::RETRY_SCHEDULED);
    EXPECT_EQ(runtime.OnProactiveCommand(slot, "cmd-2"), Dispatch::ENQUEUED);
    for (int tick = 0; tick < 9; ++tick) {
        EXPECT_EQ(runtime.RetryTick(), Dispatch::RETRY_SCHEDULED);
    }
    EXPECT_EQ(runtime.RetryTick(), Dispatch::EXHAUSTED);
    EXPECT_EQ(runtime.RetryTick(), Dispatch::EXHAUSTED);
    EXPECT_EQ(port.simAttempts_.size(), 10u);
    // Application ready restarts an exhausted budget; a pending retry only gets its budget back.
    EXPECT_EQ(runtime.OnApplicationReady(), Dispatch::RESTART_SCHEDULED);
    EXPECT_EQ(runtime.OnApplicationReady(), Dispatch::ALREADY_RETRYING);
    // Once the extension accepts, the front command is delivered and the next gets a fresh budget.
    port.simAcceptPublish_ = true;
    EXPECT_EQ(runtime.RetryTick(), Dispatch::RETRY_SCHEDULED);
    EXPECT_EQ(port.simAttempts_.back(), "PROACTIVE_COMMAND:cmd-1");
    EXPECT_EQ(runtime.Queued(), 1u);
    EXPECT_EQ(runtime.RetryTick(), Dispatch::PUBLISHED);
    EXPECT_EQ(port.simAttempts_.back(), "PROACTIVE_COMMAND:cmd-2");
    EXPECT_TRUE(runtime.ProactiveSucceeded());
    EXPECT_EQ(runtime.Queued(), 0u);
    EXPECT_EQ(runtime.RetryTick(), Dispatch::IDLE);
    EXPECT_EQ(runtime.OnApplicationReady(), Dispatch::IDLE);
    // A published latch is never reset by a later failure; Drain drops what is still queued.
    port.simAcceptPublish_ = false;
    EXPECT_EQ(runtime.OnProactiveCommand(slot, "cmd-3"), Dispatch::RETRY_SCHEDULED);
    EXPECT_EQ(runtime.OnProactiveCommand(slot, "cmd-4"), Dispatch::ENQUEUED);
    EXPECT_TRUE(runtime.ProactiveSucceeded());
    EXPECT_EQ(runtime.OnApplicationReady(), Dispatch::IDLE);
    EXPECT_EQ(runtime.Drain(), 2u);
    EXPECT_EQ(runtime.Queued(), 0u);
    EXPECT_EQ(runtime.RetryTick(), Dispatch::IDLE);
}
} // namespace OHOS::Telephony::MultiSim