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
// Golden regression for native-member and route freezing. The production
// FreezePrimaryRouting keeps the observed routing only when every native
// member maps to one route with a positive revision, the declared target is
// present, and no two members contradict each other; otherwise the routing is
// discarded. These byte-level expectations are frozen from the T1/T2 Legacy
// characterization and must not be relaxed.

#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include "device/radio/routing_freezer.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/** @brief Builds one native member with a slot route and route revision. */
SimRadioProtocolMember Member(uint32_t native, int32_t slot, uint64_t revision)
{
    return {native, SimSlotId {slot}, revision};
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP34T01.PreservesCharacterizedBehavior
// business: 原生成员和路由冻结 / Preserves Characterized Behavior
// preconditions: 受控协议路由；无会话与命令
// level: component_integration
// entry_type: direct_component
// production_entry: FreezePrimaryRouting
// production_source: device/radio/routing_freezer.h
// call_chain: FreezePrimaryRouting → SimRadioProtocolMember 成员/路由校验
// test_doubles: 无（纯校验，无外部依赖）
// assertions: EXPECT_EQ(valid.simMembers_.size(), 2u) | EXPECT_FALSE(contradictory) | EXPECT_FALSE(duplicateRoute) | EXPECT_FALSE(zeroRevision) | EXPECT_FALSE(missingTarget) | EXPECT_EQ(exactDuplicate.simMembers_.size(), 1u)
// breakpoints: device/radio/routing_freezer.h#FreezePrimaryRouting
// coverage_boundary: 完整 SimModule、真实 RIL/HDI 路由与复用、产品读取均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP34T01, PreservesCharacterizedBehavior)
{
    // A self-consistent routing image is frozen: two native members on two unique routes.
    const auto valid = FreezePrimaryRouting(SimPrimaryProtocolRouting {0, {Member(0, 0, 1), Member(1, 1, 1)}});
    ASSERT_TRUE(valid);
    EXPECT_EQ(valid->simMembers_.size(), 2u);
    EXPECT_EQ(valid->simTargetMember_, 0u);

    // The same native member claimed on two routes is contradictory and must be discarded.
    EXPECT_FALSE(FreezePrimaryRouting(SimPrimaryProtocolRouting {0, {Member(0, 0, 1), Member(0, 1, 1)}}));

    // Two distinct native members on the same route cannot both own it.
    EXPECT_FALSE(FreezePrimaryRouting(SimPrimaryProtocolRouting {0, {Member(0, 0, 1), Member(1, 0, 1)}}));

    // A zero route revision has no verified routing evidence.
    EXPECT_FALSE(FreezePrimaryRouting(SimPrimaryProtocolRouting {0, {Member(0, 0, 0)}}));

    // A target member absent from the member set cannot be executed.
    EXPECT_FALSE(FreezePrimaryRouting(SimPrimaryProtocolRouting {5, {Member(0, 0, 1)}}));

    // An exact duplicate of the same native member is deduplicated rather than rejected.
    const auto exactDuplicate = FreezePrimaryRouting(
        SimPrimaryProtocolRouting {0, {Member(0, 0, 1), Member(0, 0, 1)}});
    ASSERT_TRUE(exactDuplicate);
    EXPECT_EQ(exactDuplicate->simMembers_.size(), 1u);
}
} // namespace OHOS::Telephony::MultiSim::Test
