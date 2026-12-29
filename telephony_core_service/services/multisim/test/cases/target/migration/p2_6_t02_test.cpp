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
 * Target-side counterpart of the P2.6-T02 Legacy characterization (RealImsiReload). The family
 * rows replay the empty and valid IMSI replies through SimImsiReloadView under the characterized
 * dispatcher wiring (the armed timer stays undispatched) and must reproduce the measured request
 * counts; the semantics rows verify the reply decisions and the notify flags directly.
 */
#include <string>

#include "../../shared/imsi_reload_scenario.h"
#include "card/records/sim_imsi_reload_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief The characterized dispatcher wiring: the armed reload timer stays undispatched. */
constexpr bool kReloadDispatched = false;

/** @brief The value the row scripts for its IMSI reply. */
std::string ValueOf(int script)
{
    return script == 0 ? "" : "460012345678901";
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP26T02.PreservesCharacterizedBehavior
// business: IMSI 回包请求计数对照 / IMSI Reply Request Count
// preconditions: 派发线路按刻画事实固定为不派发
// level: component_integration
// entry_type: direct_component
// production_entry: SimImsiReloadView::RequestCount
// production_source: card/records/sim_imsi_reload_view.cpp
// call_chain: SimImsiReloadView::RequestCount → SimImsiReloadView::OnImsiReply
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结两行（空/有值均一次请求）
// breakpoints: card/records/sim_imsi_reload_view.cpp#SimImsiReloadView::RequestCount
// coverage_boundary: 装弹重取的派发死路径与串号挡板为源码确认边界；通知次序为源码确认
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP26T02, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::ImsiCase &item) {
        const auto decision = SimImsiReloadView::OnImsiReply(ValueOf(item.simScript_), false);
        const int requests = SimImsiReloadView::RequestCount(decision, kReloadDispatched);
        return "stage=" + std::string(item.simName_) + " imsi=" + std::to_string(requests);
    };
    SimGuard::ExerciseImsiReload(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP26T02.ReplyDecisionSemantics
// business: IMSI 回包决策语义 / IMSI Reply Decision Semantics
// preconditions: 回包值与已重取标志按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimImsiReloadView::OnImsiReply
// production_source: card/records/sim_imsi_reload_view.cpp
// call_chain: SimImsiReloadView::OnImsiReply
// test_doubles: 无（纯决策视图）
// assertions: 有值=按旧序通知并保存国家码；空值首回=延迟重取装弹；重复空值=静默；派发后计数 +1
// breakpoints: card/records/sim_imsi_reload_view.cpp#SimImsiReloadView::OnImsiReply
// coverage_boundary: EF IMSI 样板与 MSISDN 桥不替代 RIL 重取；通知次序为源码确认
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP26T02, ReplyDecisionSemantics)
{
    const auto valid = SimImsiReloadView::OnImsiReply("460012345678901", false);
    EXPECT_EQ("notify", valid.simAction_);
    EXPECT_TRUE(valid.simNotifyReady_);
    EXPECT_TRUE(valid.simSaveCountry_);
    EXPECT_EQ(0, valid.simRequestDelta_);
    const auto firstEmpty = SimImsiReloadView::OnImsiReply("", false);
    EXPECT_EQ("retry-delayed", firstEmpty.simAction_);
    EXPECT_FALSE(firstEmpty.simNotifyReady_);
    EXPECT_FALSE(firstEmpty.simSaveCountry_);
    EXPECT_EQ(1, firstEmpty.simRequestDelta_);
    const auto secondEmpty = SimImsiReloadView::OnImsiReply("", true);
    EXPECT_EQ("silent", secondEmpty.simAction_);
    EXPECT_EQ(0, secondEmpty.simRequestDelta_);
    // With the timer dispatched the armed retry costs exactly one more request.
    EXPECT_EQ(2, SimImsiReloadView::RequestCount(firstEmpty, true));
    EXPECT_EQ(1, SimImsiReloadView::RequestCount(firstEmpty, false));
}
} // namespace OHOS::Telephony::MultiSim::Test
