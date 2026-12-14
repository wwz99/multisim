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
// P6.4-T02 user-switch, reconnect, and diagnostics characterization at the
// compatibility/events boundary. The Target account callback registry models the
// Legacy monitor's silent-death cleanup and notification snapshot; after a dead
// callback is removed, a freshly registered callback (the reconnected caller)
// receives the next notification while the retired callback no longer does.

#include <gtest/gtest.h>

#include <functional>
#include <memory>

#include "infrastructure/compatibility/events/legacy_output_adapter.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/** @brief Fake account callback whose address plays the Binder dedup identity. */
class FakeAccountCallback final : public SimAccountCallbackPort {
public:
    void OnSimAccountChanged() override { ++simNotifications_; }
    const void *Identity() const override { return this; }

    unsigned simNotifications_ {0};
};

/** @brief Fake host recording death-recipient allocation and account updates. */
class FakeAccountCallbackHost final : public SimAccountCallbackHostPort {
public:
    bool AllocateDeathRecipient(const SimAccountCallbackPort &) override { return true; }
    bool AttachDeathRecipient() override { return true; }
    void UpdateIccAccount() override { ++simAccountUpdates_; }

    unsigned simAccountUpdates_ {0};
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP64T02.PreservesCharacterizedBehavior
// business: 用户切换/重连/诊断 / Preserves Characterized Behavior
// preconditions: 两个已注册回调；一个死亡回调被清理后新回调重连
// level: component_integration
// entry_type: direct_component
// production_entry: SimAccountCallbackRegistry::Notify
// production_source: infrastructure/compatibility/events/legacy_output_adapter.h
// call_chain: SimAccountCallbackRegistry::Notify → SimAccountCallbackPort::OnSimAccountChanged → SimAccountCallbackHostPort::UpdateIccAccount ⇢ 后续输入/回执：SimAccountCallbackRegistry::OnRemoteDied
// test_doubles: FakeAccountCallback → SimAccountCallbackPort；FakeAccountCallbackHost → SimAccountCallbackHostPort
// assertions: EXPECT_EQ(cb1->simNotifications_,1u) | EXPECT_EQ(cb2->simNotifications_,1u) | EXPECT_EQ(registry.RecordCount(),1u) | EXPECT_EQ(cb3->simNotifications_,1u) | EXPECT_EQ(cb1->simNotifications_,1u)
// breakpoints: infrastructure/compatibility/events/legacy_output_adapter.h#SimAccountCallbackRegistry::Notify | infrastructure/compatibility/events/legacy_output_adapter.h#SimAccountCallbackRegistry::OnRemoteDied
// coverage_boundary: 真实 DataShare ready、用户切换、Registry/CES/Hub/SA 重连、诊断匿名化均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP64T02, PreservesCharacterizedBehavior)
{
    SimAccountCallbackRegistry registry;
    FakeAccountCallbackHost host;
    auto cb1 = std::make_shared<FakeAccountCallback>();
    auto cb2 = std::make_shared<FakeAccountCallback>();
    ASSERT_EQ(registry.Register(1, cb1, host), SimAccountCallbackResult::Success);
    ASSERT_EQ(registry.Register(2, cb2, host), SimAccountCallbackResult::Success);

    // Notify copies the record list and invokes both callbacks, then updates once.
    registry.Notify(host);
    EXPECT_EQ(cb1->simNotifications_, 1u);
    EXPECT_EQ(cb2->simNotifications_, 1u);
    EXPECT_EQ(host.simAccountUpdates_, 1u);

    // The first callback dies and is silently removed.
    registry.OnRemoteDied(cb1);
    EXPECT_EQ(registry.RecordCount(), 1u);

    // A reconnected caller registers a fresh callback and receives the next round.
    auto cb3 = std::make_shared<FakeAccountCallback>();
    ASSERT_EQ(registry.Register(3, cb3, host), SimAccountCallbackResult::Success);
    EXPECT_EQ(registry.RecordCount(), 2u);

    registry.Notify(host);
    EXPECT_EQ(cb1->simNotifications_, 1u); // retired callback is not invoked again.
    EXPECT_EQ(cb2->simNotifications_, 2u);
    EXPECT_EQ(cb3->simNotifications_, 1u);
    EXPECT_EQ(host.simAccountUpdates_, 2u);
}
} // namespace OHOS::Telephony::MultiSim::Test
