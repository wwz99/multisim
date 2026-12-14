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
// P6.1-T02 Stop/Drain/rebuild characterization at the assembly/catalog boundary.
// The legacy Stop path clears and resets every manager and then the Core Init
// rebuilds the object graph; the Target value objects (SimRealCountQuery and
// SimSlotCatalog) are immutable and reconstructible, so a same-process rebuild
// cannot leak a stale instance's visibility or slot facts into the new instance.

#include <gtest/gtest.h>

#include <optional>

#include "infrastructure/assembly/slot_catalog.h"
#include "infrastructure/compatibility/api/real_sim_count_query.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/** @brief Records legacy host reads while returning a test-controlled raw count. */
class RecordingRealSimCountHostPort final : public SimRealCountHostPort {
public:
    int32_t ReadLegacyRealSimCount() override
    {
        ++simReads_;
        return simCount_;
    }

    int32_t simCount_ {0};
    unsigned simReads_ {0};
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP61T02.PreservesCharacterizedBehavior
// business: 生产 Stop/Drain/重建 / Preserves Characterized Behavior
// preconditions: 一个受控 raw 计数源；两个先后构造的不可变槽目录（先双槽后三槽）
// level: component_integration
// entry_type: direct_component
// production_entry: SimRealCountQuery::ReadForCaller
// production_source: infrastructure/compatibility/api/real_sim_count_query.cpp
// call_chain: SimRealCountQuery::ReadForCaller → SimRealCountHostPort::ReadLegacyRealSimCount ⇢ 后续输入/回执：SimSlotCatalog::Find
// test_doubles: RecordingRealSimCountHostPort → SimRealCountHostPort
// assertions: EXPECT_EQ(query.ReadForCaller(false),2) | EXPECT_EQ(rebuiltQuery.ReadForCaller(true),3) | EXPECT_NE(rebuiltCatalog.Find({2}),nullptr) | EXPECT_EQ(rebuiltCatalog.Slots().size(),3u)
// breakpoints: infrastructure/compatibility/api/real_sim_count_query.cpp#SimRealCountQuery::ReadForCaller | infrastructure/assembly/slot_catalog.h#SimSlotCatalog::Find
// coverage_boundary: 真实 Core/SA 重建、旧回调跨实例写入、产品门禁均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP61T02, PreservesCharacterizedBehavior)
{
    // A same-process rebuild must not reuse a stale visibility source: the first
    // query borrows a two-slot host, the second borrows an independent three-slot host.
    RecordingRealSimCountHostPort first;
    first.simCount_ = 3;
    {
        SimRealCountQuery query(first);
        EXPECT_EQ(query.ReadForCaller(false), 2); // ordinary caller sees two.
    }
    RecordingRealSimCountHostPort rebuilt;
    rebuilt.simCount_ = 3;
    SimRealCountQuery rebuiltQuery(rebuilt);
    EXPECT_EQ(rebuiltQuery.ReadForCaller(true), 3); // privileged caller sees three.

    // The catalog is immutable and reconstructible: a later three-slot catalog
    // does not inherit the earlier two-slot catalog's descriptors.
    {
        SimSlotCatalog two({
            {SimSlotId {0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false},
            {SimSlotId {2}, SimEndpointKind::RestrictedPhysical, std::nullopt, SimRadioDomainId {"m1"},
                SimVisibilityClass::CallerCapabilityRequired, true},
        }, {2, 2, 2, 2, 2});
        EXPECT_EQ(two.Find(SimSlotId {1}), nullptr);
        EXPECT_EQ(two.Slots().size(), 2u);
    }
    SimSlotCatalog rebuiltCatalog({
        {SimSlotId {0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false},
        {SimSlotId {1}, SimEndpointKind::EuiccCapable, 1, SimRadioDomainId {"m1"}, SimVisibilityClass::Ordinary, false},
        {SimSlotId {2}, SimEndpointKind::RestrictedPhysical, std::nullopt, SimRadioDomainId {"m2"},
            SimVisibilityClass::CallerCapabilityRequired, true},
    }, {3, 3, 3, 3, 3});
    ASSERT_NE(rebuiltCatalog.Find(SimSlotId {1}), nullptr);
    EXPECT_EQ(rebuiltCatalog.Find(SimSlotId {1})->simKind_, SimEndpointKind::EuiccCapable);
    EXPECT_EQ(rebuiltCatalog.Slots().size(), 3u);
    EXPECT_EQ(rebuiltCatalog.Capacities().simAssembled_, std::optional<uint32_t> {3});
}
} // namespace OHOS::Telephony::MultiSim::Test
