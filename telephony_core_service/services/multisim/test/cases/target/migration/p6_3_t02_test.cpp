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
// P6.3-T02 SA/IPC/ANI/EXT compatibility-bridge characterization. The Legacy
// slot/simId mapping indexes a dense local cache and returns INVALID_VALUE for a
// missing identity; the Target catalog must find slots by exact sparse identity
// and the real-count query must trim a visible three-slot result only for callers
// without third-slot access.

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
// id: MigrationP63T02.PreservesCharacterizedBehavior
// business: 真实 SA/IPC/ANI/EXT 兼容桥 / Preserves Characterized Behavior
// preconditions: 一个受控 raw 计数源；一个三槽稀疏目录（槽0 普通、槽1 缺席、槽2 需调用者能力）
// level: component_integration
// entry_type: direct_component
// production_entry: SimRealCountQuery::ReadForCaller
// production_source: infrastructure/compatibility/api/real_sim_count_query.cpp
// call_chain: SimRealCountQuery::ReadForCaller → SimRealCountHostPort::ReadLegacyRealSimCount ⇢ 后续输入/回执：SimSlotCatalog::Find
// test_doubles: RecordingRealSimCountHostPort → SimRealCountHostPort
// assertions: EXPECT_EQ(query.ReadForCaller(false),2) | EXPECT_EQ(query.ReadForCaller(true),3) | EXPECT_EQ(catalog.Find({1}),nullptr) | EXPECT_EQ(catalog.Find({2})->simVisibility_,CallerCapabilityRequired)
// breakpoints: infrastructure/compatibility/api/real_sim_count_query.cpp#SimRealCountQuery::ReadForCaller | infrastructure/assembly/slot_catalog.h#SimSlotCatalog::Find
// coverage_boundary: 真实 Stub/Proxy parcel、App UID、ArkTS isSupported、工厂重置搜网均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP63T02, PreservesCharacterizedBehavior)
{
    // Third-slot caller visibility: ordinary callers never see slot 3.
    RecordingRealSimCountHostPort source;
    source.simCount_ = 3;
    SimRealCountQuery query(source);
    EXPECT_EQ(query.ReadForCaller(false), 2);
    EXPECT_EQ(query.ReadForCaller(true), 3);

    // Sparse slot lookup: absent slot 1 resolves to nullptr rather than a dense fallback,
    // and slot 2 is found only through its explicit descriptor.
    SimSlotCatalog catalog({
        {SimSlotId {0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false},
        {SimSlotId {2}, SimEndpointKind::RestrictedPhysical, std::nullopt, SimRadioDomainId {"m2"},
            SimVisibilityClass::CallerCapabilityRequired, true},
    }, {2, 2, 2, 2, 2});
    EXPECT_EQ(catalog.Find(SimSlotId {1}), nullptr);
    const auto *restricted = catalog.Find(SimSlotId {2});
    ASSERT_NE(restricted, nullptr);
    EXPECT_EQ(restricted->simVisibility_, SimVisibilityClass::CallerCapabilityRequired);
    EXPECT_EQ(catalog.Slots().size(), 2u);
}
} // namespace OHOS::Telephony::MultiSim::Test
