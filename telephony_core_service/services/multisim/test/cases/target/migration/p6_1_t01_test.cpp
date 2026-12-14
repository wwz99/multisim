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
// P6.1-T01 startup-publication, partial-ready, and extra-slot characterization
// at the assembly/catalog boundary. The test composes the production
// SimRealCountQuery and SimSlotCatalog value objects; it replaces only the
// legacy real-count read source, so every visibility and catalog decision below
// stays production-owned. It does not exercise the Core/SA/RIL lifecycle or the
// product CommonEvent/DataShare wiring.

#include <gtest/gtest.h>

#include <optional>

#include "infrastructure/assembly/slot_catalog.h"
#include "infrastructure/compatibility/api/real_sim_count_query.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/**
 * @brief Records legacy host reads while returning a test-controlled raw count.
 *
 * The host remains the source of the raw real-SIM count; the fake only proves how
 * many times the query consulted it and that no cache was introduced.
 */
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
// id: MigrationP61T01.PreservesCharacterizedBehavior
// business: 启动发布/部分就绪/额外槽 / Preserves Characterized Behavior
// preconditions: 一个受控的 raw 实数卡计数源；一个两槽不可变槽目录（槽0 普通、槽2 受限物理，含独立容量度量）
// level: component_integration
// entry_type: direct_component
// production_entry: SimRealCountQuery::ReadForCaller
// production_source: infrastructure/compatibility/api/real_sim_count_query.cpp
// call_chain: SimRealCountQuery::ReadForCaller → SimRealCountHostPort::ReadLegacyRealSimCount ⇢ 后续输入/回执：SimSlotCatalog::Find
// test_doubles: RecordingRealSimCountHostPort → SimRealCountHostPort
// assertions: EXPECT_EQ(query.Read(),3) | EXPECT_EQ(query.ReadForCaller(true),3) | EXPECT_EQ(query.ReadForCaller(false),2) | EXPECT_NE(catalog.Find({2}),nullptr) | EXPECT_EQ(catalog.Find({1}),nullptr) | EXPECT_EQ(catalog.Capacities().simRoutable_,2u)
// breakpoints: infrastructure/compatibility/api/real_sim_count_query.cpp#SimRealCountQuery::ReadForCaller | infrastructure/assembly/slot_catalog.h#SimSlotCatalog::Find
// coverage_boundary: 真实 Core/SA/RIL 生命周期、CommonEvent/DataShare 接线、产品门禁均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP61T01, PreservesCharacterizedBehavior)
{
    // Extra-slot visibility: a raw three-slot count is trimmed to two only when
    // the caller lacks third-slot access, matching CoreServiceSim::GetRealSimCount.
    RecordingRealSimCountHostPort source;
    SimRealCountQuery query(source);
    source.simCount_ = 3;
    EXPECT_EQ(query.Read(), 3);                 // raw count is forwarded unmodified.
    EXPECT_EQ(query.ReadForCaller(true), 3);    // privileged caller sees all three.
    EXPECT_EQ(query.ReadForCaller(false), 2);   // ordinary caller sees two.
    EXPECT_EQ(source.simReads_, 3u);            // every query re-reads; no cache.
    source.simCount_ = 2;
    EXPECT_EQ(query.ReadForCaller(false), 2);   // non-three counts are never adjusted.

    // Sparse slot catalog: slots are found by exact identity, not by dense index.
    SimSlotCatalog catalog({
        {SimSlotId {0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false},
        {SimSlotId {2}, SimEndpointKind::RestrictedPhysical, std::nullopt, SimRadioDomainId {"m1"},
            SimVisibilityClass::CallerCapabilityRequired, true},
    }, {2, 2, 2, 2, 2});

    const auto *ordinary = catalog.Find(SimSlotId {0});
    ASSERT_NE(ordinary, nullptr);
    EXPECT_EQ(ordinary->simKind_, SimEndpointKind::Physical);
    EXPECT_EQ(ordinary->simVisibility_, SimVisibilityClass::Ordinary);

    const auto *restricted = catalog.Find(SimSlotId {2});
    ASSERT_NE(restricted, nullptr);
    EXPECT_EQ(restricted->simKind_, SimEndpointKind::RestrictedPhysical);
    EXPECT_EQ(restricted->simVisibility_, SimVisibilityClass::CallerCapabilityRequired);
    EXPECT_TRUE(restricted->simMayJoinAtRuntime_);

    // Absent slots resolve to null rather than a dense-array fallback.
    EXPECT_EQ(catalog.Find(SimSlotId {1}), nullptr);
    EXPECT_EQ(catalog.Find(SimSlotId {3}), nullptr);
    EXPECT_EQ(catalog.Slots().size(), 2u);

    // Independent legacy capacity measures stay distinct and host-authored.
    EXPECT_EQ(catalog.Capacities().simConfigured_, std::optional<uint32_t> {2});
    EXPECT_EQ(catalog.Capacities().simRoutable_, std::optional<uint32_t> {2});
    EXPECT_EQ(catalog.Capacities().simAssembled_, std::optional<uint32_t> {2});
}
} // namespace OHOS::Telephony::MultiSim::Test
