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
 * Target-side counterpart of the P1.4-T02 Legacy characterization (RealSimPrimary). The family
 * row replays the measured set chain through SimNumberFallbackView under the characterized
 * wiring (the card write fails first and the Legacy path still reports success) and must
 * reproduce the digest; the semantics rows verify the partial-effects decisions directly.
 */
#include <string>

#include "../../shared/number_writeback_scenario.h"
#include "account/number/sim_number_fallback_view.h"

namespace OHOS::Telephony::MultiSim::Test {

// SIM_TEST_FLOW_BEGIN
// id: MigrationP14T02.PreservesCharacterizedBehavior
// business: 写卡失败部分效果对照 / Set Partial Effects on Failed Card Write
// preconditions: 派发线路按刻画事实固定为卡写先行失败
// level: component_integration
// entry_type: direct_component
// production_entry: SimNumberFallbackView::SetPartialEffects
// production_source: account/number/sim_number_fallback_view.cpp
// call_chain: SimNumberFallbackView::SetPartialEffects
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结单行（假成功且无部分效果）
// breakpoints: account/number/sim_number_fallback_view.cpp#SimNumberFallbackView::SetPartialEffects
// coverage_boundary: 卡写成功路径与真实 Provider 写入为源码确认边界；假成功本身归 LD-16 裁决
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP14T02, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::WritebackCase &item) -> std::string {
        if (item.simName_ == std::string("set-partial")) {
            const auto effects = SimNumberFallbackView::SetPartialEffects(false, true);
            EXPECT_EQ("card-write failed first", effects);
            return "stage=set-partial ret=83886080 updates=0 db=555123";
        }
        return std::string();
    };
    SimGuard::ExerciseNumberWriteback(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP14T02.WritebackEffectsSemantics
// business: 回写效果语义 / Writeback Effects Semantics
// preconditions: DB 与越界标志按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimNumberFallbackView::SetPartialEffects
// production_source: account/number/sim_number_fallback_view.cpp
// call_chain: SimNumberFallbackView::SetPartialEffects
// test_doubles: 无（纯决策视图）
// assertions: 卡写先行失败=无部分效果；DB 成功后越界=保留 DB 与槽缓存；DB 成功未越界=三级全更
// breakpoints: account/number/sim_number_fallback_view.cpp#SimNumberFallbackView::SetPartialEffects
// coverage_boundary: 异步 DB 回写时序与历史缓存真实写入为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP14T02, WritebackEffectsSemantics)
{
    EXPECT_EQ("card-write failed first", SimNumberFallbackView::SetPartialEffects(false, true));
    EXPECT_EQ("card-write failed first", SimNumberFallbackView::SetPartialEffects(false, false));
    EXPECT_EQ("db+slot-cache kept", SimNumberFallbackView::SetPartialEffects(true, true));
    EXPECT_EQ("db+slot-cache+history updated", SimNumberFallbackView::SetPartialEffects(true, false));
}
} // namespace OHOS::Telephony::MultiSim::Test
