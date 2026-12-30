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
 * Target-side counterpart of the P2.3-T01 Legacy characterization (RealSimPrimary). The family
 * rows replay the three measured PIN2 replies through SimPin2UnlockView and must reproduce the
 * digests; the semantics rows verify the mapping table and the wiring boundary constants.
 */
#include <string>

#include "../../shared/pin2_unlock_scenario.h"
#include "card/security/sim_pin2_unlock_view.h"

namespace OHOS::Telephony::MultiSim::Test {

// SIM_TEST_FLOW_BEGIN
// id: MigrationP23T01.PreservesCharacterizedBehavior
// business: PIN2 解锁错误映射对照 / PIN2 Unlock Error Mapping
// preconditions: 回包结果按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimPin2UnlockView::MapOutcome
// production_source: card/security/sim_pin2_unlock_view.cpp
// call_chain: SimPin2UnlockView::MapOutcome
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结三行（密码错=INCORRECT 外层成功；其他错=FAIL+RIL_CMD_FAIL；成功=OK）
// breakpoints: card/security/sim_pin2_unlock_view.cpp#SimPin2UnlockView::MapOutcome
// coverage_boundary: 无会话句柄与超时分支为源码确认边界；FFRT 锁时序由 P6.5-T01 刻画
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP23T01, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::Pin2Case &item) {
        const int script = item.simName_ == std::string("pin2-incorrect") ? 1 :
            (item.simName_ == std::string("pin2-fail") ? 2 : 0);
        const int remain = script == 1 ? 5 : 0;
        const auto outcome = SimPin2UnlockView::MapOutcome(script, remain);
        return "stage=" + std::string(item.simName_) + " ret=" + std::to_string(outcome.simReturn_) +
            " result=" + std::to_string(outcome.simResult_) + " remain=" + std::to_string(outcome.simRemain_);
    };
    SimGuard::ExercisePin2Unlock(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP23T01.MappingSemantics
// business: 映射表与边界常量语义 / Mapping Table and Boundary Constants
// preconditions: 回包结果按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimPin2UnlockView::MapOutcome
// production_source: card/security/sim_pin2_unlock_view.cpp
// call_chain: SimPin2UnlockView::MapOutcome → SimPin2UnlockView::LocalPtrNullReturn
// test_doubles: 无（纯决策视图）
// assertions: 三态映射逐项正确且 remain 透传；无句柄与超时常量等于刻画观测
// breakpoints: card/security/sim_pin2_unlock_view.cpp#SimPin2UnlockView::MapOutcome
// coverage_boundary: FFRT 锁时序与真实 RIL 回包为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP23T01, MappingSemantics)
{
    const auto incorrect = SimPin2UnlockView::MapOutcome(1, 5);
    EXPECT_EQ(-1, incorrect.simResult_);
    EXPECT_EQ(5, incorrect.simRemain_);
    EXPECT_EQ(0, incorrect.simReturn_);
    const auto fail = SimPin2UnlockView::MapOutcome(2, 0);
    EXPECT_EQ(-2, fail.simResult_);
    EXPECT_EQ(0, fail.simRemain_);
    EXPECT_EQ(83886107, fail.simReturn_);
    const auto ok = SimPin2UnlockView::MapOutcome(0, 0);
    EXPECT_EQ(0, ok.simResult_);
    EXPECT_EQ(0, ok.simReturn_);
    EXPECT_EQ(83886082, SimPin2UnlockView::LocalPtrNullReturn());
    EXPECT_EQ(83886093, SimPin2UnlockView::TimeoutReturn());
}
} // namespace OHOS::Telephony::MultiSim::Test
