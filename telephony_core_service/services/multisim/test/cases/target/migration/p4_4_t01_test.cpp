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
 * Target-side counterpart of the P4.4-T01 Legacy characterization (RealOperatorConfig). The family
 * rows replay the four measured load decisions through SimOperatorConfigLoadView over the same
 * empty host and must reproduce the digests; the semantics rows verify the resolution order, the
 * forced reload and the shared clear directly.
 */
#include <string>

#include "../../shared/operator_config_load_scenario.h"
#include "card/carrier/config/sim_operator_config_load_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief Formats a decision the way the Legacy row records it. */
std::string Row(const char *name, const SimOperatorConfigLoad &decision)
{
    return "stage=" + std::string(name) + " ret=" + std::to_string(decision.simResult_) +
        " keys=" + std::to_string(decision.simKeys_);
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP44T01.PreservesCharacterizedBehavior
// business: 运营商配置装载对照 / Operator Config Load
// preconditions: 主机源与内存缓存按行受控（空主机）
// level: component_integration
// entry_type: direct_component
// production_entry: SimOperatorConfigLoadView::Resolve
// production_source: card/carrier/config/sim_operator_config_load_view.cpp
// call_chain: SimOperatorConfigLoadView::Resolve → SimOperatorConfigLoadView::Update
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结四行（无 file-manager NULL；空主机/强制重载/清后读均 NOT_EXIT 且 0 键）
// breakpoints: card/carrier/config/sim_operator_config_load_view.cpp#SimOperatorConfigLoadView::Resolve
// coverage_boundary: 内存命中经 Provider 回包链与阻止参数（触发层）为源码确认边界；APN 重试归 P7.3 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP44T01, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::OperatorConfigLoadCase &item) -> std::string {
        SimOperatorConfigHost host; // the empty host: no file, no custom system, no memory keys
        if (item.simName_ == std::string("load-no-file-manager")) {
            host.simHasFileManager_ = false;
            return Row(item.simName_, SimOperatorConfigLoadView::Resolve(host));
        }
        host.simHasFileManager_ = true;
        if (item.simName_ == std::string("update-reloads-nothing")) {
            return Row(item.simName_, SimOperatorConfigLoadView::Update(host));
        }
        if (item.simName_ == std::string("read-after-clear")) {
            SimOperatorConfigLoadView::ClearTouchesEverySlot();
            return Row(item.simName_, SimOperatorConfigLoadView::Resolve(host));
        }
        return Row(item.simName_, SimOperatorConfigLoadView::Resolve(host));
    };
    SimGuard::ExerciseOperatorConfigLoad(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP44T01.LoadSemantics
// business: 装载决策语义 / Load Decision Semantics
// preconditions: 主机源与内存缓存按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimOperatorConfigLoadView::Update
// production_source: card/carrier/config/sim_operator_config_load_view.cpp
// call_chain: SimOperatorConfigLoadView::Update → SimOperatorConfigLoadView::Resolve
// test_doubles: 无（纯决策视图）
// assertions: 解析顺序 file-manager→memory→file→custom→failure；更新清内存后重载；清除触及所有槽
// breakpoints: card/carrier/config/sim_operator_config_load_view.cpp#SimOperatorConfigLoadView::Update
// coverage_boundary: Provider 回包链与阻止参数为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP44T01, LoadSemantics)
{
    SimOperatorConfigHost host;
    EXPECT_EQ(SIM_OPC_ERR_LOCAL_PTR_NULL, SimOperatorConfigLoadView::Resolve(host).simResult_);
    host.simHasFileManager_ = true;
    EXPECT_EQ(SIM_OPC_ERR_CONF_NOT_EXIT, SimOperatorConfigLoadView::Resolve(host).simResult_);
    host.simMemoryKeys_ = 7;
    EXPECT_EQ(SIM_OPC_SUCCESS, SimOperatorConfigLoadView::Resolve(host).simResult_);
    EXPECT_EQ(7, SimOperatorConfigLoadView::Resolve(host).simKeys_);
    EXPECT_EQ(SIM_OPC_ERR_CONF_NOT_EXIT, SimOperatorConfigLoadView::Update(host).simResult_);
    host.simMemoryKeys_ = 0;
    host.simConfigFilePresent_ = true;
    EXPECT_EQ(SIM_OPC_SUCCESS, SimOperatorConfigLoadView::Resolve(host).simResult_);
    host.simConfigFilePresent_ = false;
    host.simCustomSystemPresent_ = true;
    EXPECT_EQ(SIM_OPC_SUCCESS, SimOperatorConfigLoadView::Resolve(host).simResult_);
    EXPECT_TRUE(SimOperatorConfigLoadView::ClearTouchesEverySlot());
}
} // namespace OHOS::Telephony::MultiSim::Test
