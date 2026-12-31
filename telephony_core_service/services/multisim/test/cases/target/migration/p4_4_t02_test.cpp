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
 * Target-side counterpart of the P4.4-T02 Legacy characterization (RealImsSwitch). The family rows
 * replay the four measured refusals through SimImsSwitchView over the same slot and cache states
 * and must reproduce the digests; the semantics rows verify the write boundary, the delegation and
 * the chip capability mapping directly.
 */
#include <string>

#include "../../shared/ims_switch_scenario.h"
#include "card/carrier/config/sim_ims_switch_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief Formats a save the way the Legacy row records it. */
std::string SaveRow(const char *name, const SimImsSwitch &decision)
{
    // The Legacy row records "<column>=<value>"; a refusal leaves both empty ("==").
    return "stage=" + std::string(name) + " ret=" + std::to_string(decision.simResult_) +
        (decision.simWritesProvider_ ? std::string(" wrote=ims_switch=1") : std::string(" wrote=="));
}

/** @brief Formats a query the way the Legacy row records it. */
std::string QueryRow(const char *name, const SimImsSwitch &decision)
{
    return "stage=" + std::string(name) + " ret=" + std::to_string(decision.simResult_) +
        " value=" + std::to_string(decision.simValue_);
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP44T02.PreservesCharacterizedBehavior
// business: IMS 开关写权对照 / IMS Switch Write Boundary
// preconditions: 槽位与账户缓存大小按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimImsSwitchView::Save
// production_source: card/carrier/config/sim_ims_switch_view.cpp
// call_chain: SimImsSwitchView::Save → SimImsSwitchView::Query
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结七行（越界/空缓存均拒绝且无 Provider 写；芯片参数 0/1/未知合并配置键）
// breakpoints: card/carrier/config/sim_ims_switch_view.cpp#SimImsSwitchView::Save
// coverage_boundary: 已装载账户的偏好持久化（Provider 链）与芯片能力合并（系统参数）为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP44T02, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::ImsSwitchCase &item) -> std::string {
        // The assembled graph: the account cache is empty (InitData leaves no account), so the
        // loaded slot 1 is out of range exactly like the explicit slot 9.
        if (item.simName_ == std::string("save-out-of-range")) {
            return SaveRow(item.simName_, SimImsSwitchView::Save(9, 0));
        }
        if (item.simName_ == std::string("query-out-of-range")) {
            return QueryRow(item.simName_, SimImsSwitchView::Query(9, 0, 1));
        }
        if (item.simName_ == std::string("save-empty-cache")) {
            return SaveRow(item.simName_, SimImsSwitchView::Save(1, 0));
        }
        if (item.simName_ == std::string("query-empty-cache")) {
            return QueryRow(item.simName_, SimImsSwitchView::Query(1, 0, 1));
        }
        // The chip capability rows: the parameter merges into the config key the same way.
        const int parameter = item.simName_ == std::string("chip-volte-off") ? 0 :
            item.simName_ == std::string("chip-volte-on") ? 1 : -1;
        const int merged = SimImsSwitchView::ChipVolteCapToConfig(parameter);
        return "stage=" + std::string(item.simName_) + " volte=" +
            (merged < 0 ? std::string("absent") : std::to_string(merged));
    };
    SimGuard::ExerciseImsSwitch(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP44T02.WriteRightSemantics
// business: 写权与能力映射语义 / Write Right and Capability Semantics
// preconditions: 槽位、缓存大小与芯片参数按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimImsSwitchView::SlotHasWriteRight
// production_source: card/carrier/config/sim_ims_switch_view.cpp
// call_chain: SimImsSwitchView::SlotHasWriteRight → SimImsSwitchView::ChipVolteCapToConfig
// test_doubles: 无（纯决策视图）
// assertions: 槽位仅在缓存范围内有写权；有写权的保存委托 Provider；查询返回存储值；芯片参数 0/1 映射配置键、未知不动
// breakpoints: card/carrier/config/sim_ims_switch_view.cpp#SimImsSwitchView::SlotHasWriteRight
// coverage_boundary: Provider 实际写入与系统参数读取为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP44T02, WriteRightSemantics)
{
    EXPECT_FALSE(SimImsSwitchView::SlotHasWriteRight(9, 0));
    EXPECT_FALSE(SimImsSwitchView::SlotHasWriteRight(1, 0));
    EXPECT_FALSE(SimImsSwitchView::SlotHasWriteRight(-1, 2));
    EXPECT_TRUE(SimImsSwitchView::SlotHasWriteRight(1, 2));
    const auto delegated = SimImsSwitchView::Save(1, 2);
    EXPECT_EQ(0, delegated.simResult_);
    EXPECT_TRUE(delegated.simWritesProvider_);
    EXPECT_EQ(1, SimImsSwitchView::Query(1, 2, 1).simValue_);
    EXPECT_EQ(0, SimImsSwitchView::ChipVolteCapToConfig(0));
    EXPECT_EQ(1, SimImsSwitchView::ChipVolteCapToConfig(1));
    EXPECT_EQ(-1, SimImsSwitchView::ChipVolteCapToConfig(-1));
}
} // namespace OHOS::Telephony::MultiSim::Test
