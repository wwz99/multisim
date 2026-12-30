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

/*
 * Target-side counterpart of the P2.7-T01 Legacy characterization (RealSeamAudit). The family rows
 * replay the frozen inventory through SimSeamAuditView and must reproduce the digests; the
 * semantics rows verify the removal precondition and the inventory size directly.
 */
#include <string>
#include <vector>

#include "../../shared/seam_audit_scenario.h"
#include "card/runtime/sim_seam_audit_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief Formats a seam the way the Legacy row records it. */
std::string Row(const SimSeamConsumers &seam)
{
    const bool removable = SimSeamAuditView::Judge(seam) == SimSeamVerdict::SIM_SEAM_REMOVABLE;
    return "stage=" + seam.simSeam_ + " consumers=" + std::to_string(seam.simLegacyCallSites_) +
        " target=" + std::to_string(seam.simTargetMentions_) + " removable=" + (removable ? "1" : "0");
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP27T01.PreservesCharacterizedBehavior
// business: 废弃接缝消费者对照 / Deprecated Seam Consumer Audit
// preconditions: 冻结的 24 接缝消费者清单
// level: component_integration
// entry_type: direct_component
// production_entry: SimSeamAuditView::Judge
// production_source: card/runtime/sim_seam_audit_view.cpp
// call_chain: SimSeamAuditView::Judge → SimSeamAuditView::Inventory
// test_doubles: 无（纯数据视图）
// assertions: 行为追踪 rows == Legacy 冻结 24 行（每接缝消费者计数与 stays 判定一致）
// breakpoints: card/runtime/sim_seam_audit_view.cpp#SimSeamAuditView::Judge
// coverage_boundary: GN 产物登记与运行时可达性为审计前置（card/runtime 14 处登记）；接缝实际移除归架构决策
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP27T01, PreservesCharacterizedBehavior)
{
    const std::vector<SimSeamConsumers> inventory = SimSeamAuditView::Inventory();
    const auto act = [&inventory](const SimGuard::SeamAuditCase &item) -> std::string {
        for (const auto &seam : inventory) {
            if (seam.simSeam_ == item.simName_) {
                return Row(seam);
            }
        }
        return "stage=" + std::string(item.simName_) + " consumers=? target=? removable=?";
    };
    SimGuard::ExerciseSeamAudit(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP27T01.RemovalPrecondition
// business: 移除前置条件 / Removal Precondition
// preconditions: 冻结的 24 接缝消费者清单
// level: component_integration
// entry_type: direct_component
// production_entry: SimSeamAuditView::Judge
// production_source: card/runtime/sim_seam_audit_view.cpp
// call_chain: SimSeamAuditView::Judge → SimSeamAuditView::Inventory
// test_doubles: 无（纯数据视图）
// assertions: 清单 24 项；有消费者→stays；零消费者且 Target 已承接→removable；零消费者但 Target 未承接→stays；审计树上无接缝可删
// breakpoints: card/runtime/sim_seam_audit_view.cpp#SimSeamAuditView::Judge
// coverage_boundary: 实际删除与端口重分配归架构决策
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP27T01, RemovalPrecondition)
{
    const std::vector<SimSeamConsumers> inventory = SimSeamAuditView::Inventory();
    EXPECT_EQ(24u, inventory.size());
    EXPECT_EQ(SimSeamVerdict::SIM_SEAM_STAYS, SimSeamAuditView::Judge({"Any::Seam", 3, 0}));
    EXPECT_EQ(SimSeamVerdict::SIM_SEAM_STAYS, SimSeamAuditView::Judge({"Any::Seam", 3, 2}));
    EXPECT_EQ(SimSeamVerdict::SIM_SEAM_REMOVABLE, SimSeamAuditView::Judge({"Any::Seam", 0, 1}));
    EXPECT_EQ(SimSeamVerdict::SIM_SEAM_STAYS, SimSeamAuditView::Judge({"Any::Seam", 0, 0}));
    int removable = 0;
    for (const auto &seam : inventory) {
        if (SimSeamAuditView::Judge(seam) == SimSeamVerdict::SIM_SEAM_REMOVABLE) {
            ++removable;
        }
    }
    EXPECT_EQ(0, removable); // no seam on the audited tree meets the removal precondition
}
} // namespace OHOS::Telephony::MultiSim::Test
