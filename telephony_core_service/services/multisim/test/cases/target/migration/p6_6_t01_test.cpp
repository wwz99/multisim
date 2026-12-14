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
// P6.6-T01 pure identity type and ABI consumer characterization. The Legacy
// slot/simId chain indexes a dense local cache and rejects negative slots; the
// Target identity types are sparse value objects, and an absent slot (including a
// negative or high sparse one) resolves to nullptr rather than a dense fallback.

#include <gtest/gtest.h>

#include <optional>

#include "infrastructure/assembly/slot_catalog.h"
#include "infrastructure/compatibility/api/real_sim_count_query.h"
#include "infrastructure/sim_identity.h"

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
// id: MigrationP66T01.PreservesCharacterizedBehavior
// business: 纯身份类型及 ABI 消费者 / Preserves Characterized Behavior
// preconditions: 稀疏身份值对象与一个两槽稀疏目录；一个受控 raw 计数源
// level: component_integration
// entry_type: direct_component
// production_entry: SimSlotCatalog::Find
// production_source: infrastructure/assembly/slot_catalog.h
// call_chain: SimSlotCatalog::Find ⇢ 后续输入/回执：SimRealCountQuery::ReadForCaller → SimRealCountHostPort::ReadLegacyRealSimCount
// test_doubles: RecordingRealSimCountHostPort → SimRealCountHostPort
// assertions: EXPECT_EQ(SimSubscriptionId{101},SimSubscriptionId{101}) | EXPECT_LT(SimSlotId{-1},SimSlotId{0}) | EXPECT_EQ(catalog.Find({1}),nullptr) | EXPECT_EQ(query.ReadForCaller(false),2)
// breakpoints: infrastructure/assembly/slot_catalog.h#SimSlotCatalog::Find
// coverage_boundary: 真实 ABI、包含方向、跨进程身份均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP66T01, PreservesCharacterizedBehavior)
{
    // Sparse identity values compare by their legacy scalar, not by dense position.
    EXPECT_EQ(SimSubscriptionId {101}, SimSubscriptionId {101});
    EXPECT_FALSE(SimSubscriptionId {101} == SimSubscriptionId {7});
    EXPECT_LT(SimSubscriptionId {7}, SimSubscriptionId {101});

    // Negative and sparse slots remain valid value objects with scalar ordering.
    EXPECT_EQ(SimSlotId {-1}, SimSlotId {-1});
    EXPECT_LT(SimSlotId {-1}, SimSlotId {0});

    // A sparse catalog finds only explicit slots; negative and absent slots yield nullptr.
    SimSlotCatalog catalog({
        {SimSlotId {0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false},
        {SimSlotId {2}, SimEndpointKind::RestrictedPhysical, std::nullopt, SimRadioDomainId {"m2"},
            SimVisibilityClass::CallerCapabilityRequired, true},
    }, {2, 2, 2, 2, 2});
    EXPECT_NE(catalog.Find(SimSlotId {0}), nullptr);
    EXPECT_EQ(catalog.Find(SimSlotId {1}), nullptr);
    EXPECT_EQ(catalog.Find(SimSlotId {-1}), nullptr);
    EXPECT_EQ(catalog.Find(SimSlotId {3}), nullptr);

    // Third-slot caller visibility stays at the compatibility boundary.
    RecordingRealSimCountHostPort source;
    source.simCount_ = 3;
    SimRealCountQuery query(source);
    EXPECT_EQ(query.ReadForCaller(false), 2);
    EXPECT_EQ(query.ReadForCaller(true), 3);
}
} // namespace OHOS::Telephony::MultiSim::Test
