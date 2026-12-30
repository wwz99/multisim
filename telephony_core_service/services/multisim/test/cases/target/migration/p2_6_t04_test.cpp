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
 * Target-side counterpart of the P2.6-T04 Legacy characterization (RealEonsSpn). The family rows
 * replay the five measured decisions through SimEonsSpnView over the same caches and must
 * reproduce the digests; the semantics rows verify the LAC range rule, the empty-list fallback
 * and the SPN condition table directly.
 */
#include <string>
#include <vector>

#include "../../shared/eons_spn_scenario.h"
#include "card/records/sim_eons_spn_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief The delivered caches: one OPL record for 460-01 at LAC 0x1000 and one PNN record. */
std::vector<SimOplRecord> DeliveredOpl()
{
    return {{"46001", 0x1000, 0x1000, 1}};
}

std::vector<SimPnnName> DeliveredPnn()
{
    return {{"LongName@", "ShrtName@"}};
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP26T04.PreservesCharacterizedBehavior
// business: EONS 显示与 SPN 条件对照 / EONS Display and SPN Condition
// preconditions: OPL/PNN 缓存与 SPN 显示字节按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimEonsSpnView::ResolveEons
// production_source: card/records/sim_eons_spn_view.cpp
// call_chain: SimEonsSpnView::ResolveEons → SimEonsSpnView::SpnCondition
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结五行（长/短名命中、LAC 落空、SPN 本地/漫游条件）
// breakpoints: card/records/sim_eons_spn_view.cpp#SimEonsSpnView::ResolveEons
// coverage_boundary: codec 未定义输入（LD-34）为源码确认边界；PNN/OPL 解码由 SIM-014 场景覆盖
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP26T04, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::EonsCase &item) -> std::string {
        std::string output = "stage=" + std::string(item.simName_);
        if (item.simName_ == std::string("eons-long")) {
            output += " eons=" + SimEonsSpnView::ResolveEons(DeliveredOpl(), DeliveredPnn(), "46001", 0x1000, true);
        } else if (item.simName_ == std::string("eons-short")) {
            output += " eons=" + SimEonsSpnView::ResolveEons(DeliveredOpl(), DeliveredPnn(), "46001", 0x1000, false);
        } else if (item.simName_ == std::string("eons-lac-miss")) {
            output += " eons=" + SimEonsSpnView::ResolveEons(DeliveredOpl(), DeliveredPnn(), "46001", 0x2000, true);
        } else if (item.simName_ == std::string("spn-home")) {
            output += " cond=" + std::to_string(SimEonsSpnView::SpnCondition(3, false));
        } else {
            output += " cond=" + std::to_string(SimEonsSpnView::SpnCondition(3, true));
        }
        return output;
    };
    SimGuard::ExerciseEonsSpn(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP26T04.ResolutionSemantics
// business: EONS 解析与条件语义 / EONS Resolution and Condition Semantics
// preconditions: OPL/PNN 缓存与 SPN 显示字节按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimEonsSpnView::SpnCondition
// production_source: card/records/sim_eons_spn_view.cpp
// call_chain: SimEonsSpnView::SpnCondition → SimEonsSpnView::ResolveEons
// test_doubles: 无（纯决策视图）
// assertions: 全范围记录匹配任意 LAC；空 OPL 列表回退首条 PNN（LD-22）；PLMN 不匹配空；SPN 条件表四象限
// breakpoints: card/records/sim_eons_spn_view.cpp#SimEonsSpnView::SpnCondition
// coverage_boundary: 5G OPL 列表切换与 ext 规则为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP26T04, ResolutionSemantics)
{
    const std::vector<SimOplRecord> fullRange = {{"46001", 0, 0xFFFE, 1}};
    EXPECT_EQ("LongName@", SimEonsSpnView::ResolveEons(fullRange, DeliveredPnn(), "46001", 0x2000, true));
    EXPECT_EQ("LongName@", SimEonsSpnView::ResolveEons({}, DeliveredPnn(), "46001", 0x2000, true));
    EXPECT_EQ("", SimEonsSpnView::ResolveEons(DeliveredOpl(), DeliveredPnn(), "46002", 0x1000, true));
    EXPECT_EQ("", SimEonsSpnView::ResolveEons(DeliveredOpl(), {}, "46001", 0x1000, true));
    EXPECT_EQ(3, SimEonsSpnView::SpnCondition(3, false));
    EXPECT_EQ(1, SimEonsSpnView::SpnCondition(2, false));
    EXPECT_EQ(2, SimEonsSpnView::SpnCondition(3, true));
    EXPECT_EQ(3, SimEonsSpnView::SpnCondition(1, true));
    EXPECT_EQ(0, SimEonsSpnView::SpnCondition(-1, false));
    EXPECT_EQ(0, SimEonsSpnView::SpnCondition(-5, true));
}
} // namespace OHOS::Telephony::MultiSim::Test
