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
 * Target-side counterpart of the P2.3-T02 Legacy characterization (RealSimPrimary). The family
 * rows replay the measured perso and authentication replies through SimPersoAuthView and must
 * reproduce the digests; the semantics rows verify the mapping table and the passthrough.
 */
#include <string>

#include "../../shared/perso_auth_scenario.h"
#include "card/security/sim_perso_auth_view.h"

namespace OHOS::Telephony::MultiSim::Test {

// SIM_TEST_FLOW_BEGIN
// id: MigrationP23T02.PreservesCharacterizedBehavior
// business: 个性化锁与认证透传对照 / Perso Lock and Auth Passthrough
// preconditions: 回包结果按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimPersoAuthView::MapSimlockOutcome
// production_source: card/security/sim_perso_auth_view.cpp
// call_chain: SimPersoAuthView::MapSimlockOutcome → SimPersoAuthView::AuthPassthrough
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结三行（incorrect 外层成功 remain=3；成功=OK；auth 透传 sw1/sw2/resp）
// breakpoints: card/security/sim_perso_auth_view.cpp#SimPersoAuthView::MapSimlockOutcome
// coverage_boundary: 无会话句柄与超时分支为源码确认边界；诊断不持久化认证数据
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP23T02, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::PersoCase &item) -> std::string {
        if (item.simName_ == std::string("simlock-incorrect")) {
            const auto outcome = SimPersoAuthView::MapSimlockOutcome(1, 1, 3);
            return "stage=simlock-incorrect ret=" + std::to_string(outcome.simReturn_) +
                " result=" + std::to_string(outcome.simResult_) + " remain=" +
                std::to_string(outcome.simRemain_);
        }
        if (item.simName_ == std::string("simlock-ok")) {
            const auto outcome = SimPersoAuthView::MapSimlockOutcome(0, 1, 0);
            return "stage=simlock-ok ret=" + std::to_string(outcome.simReturn_) +
                " result=" + std::to_string(outcome.simResult_) + " remain=" +
                std::to_string(outcome.simRemain_);
        }
        const auto auth = SimPersoAuthView::AuthPassthrough(0x90, 0x00, "aabb", 0);
        return "stage=auth-sw ret=" + std::to_string(auth.simReturn_) + " sw1=" +
            std::to_string(auth.simSw1_) + " sw2=" + std::to_string(auth.simSw2_) +
            " resp=" + auth.simResponse_;
    };
    SimGuard::ExercisePersoAuth(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP23T02.MappingAndPassthroughSemantics
// business: 映射表与透传语义 / Mapping and Passthrough Semantics
// preconditions: 回包结果与状态字按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimPersoAuthView::AuthPassthrough
// production_source: card/security/sim_perso_auth_view.cpp
// call_chain: SimPersoAuthView::AuthPassthrough
// test_doubles: 无（纯决策视图）
// assertions: incorrect 非零错误=FAIL+RIL_CMD_FAIL；incorrect 标记=INCORRECT 外层成功；成功=OK；透传保留 sw1/sw2/resp/返回码
// breakpoints: card/security/sim_perso_auth_view.cpp#SimPersoAuthView::AuthPassthrough
// coverage_boundary: 真实 RIL 回包与 FFRT 锁时序为源码确认边界；禁止诊断持久化认证数据
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP23T02, MappingAndPassthroughSemantics)
{
    const auto incorrect = SimPersoAuthView::MapSimlockOutcome(1, 1, 3);
    EXPECT_EQ(-1, incorrect.simResult_);
    EXPECT_EQ(3, incorrect.simRemain_);
    EXPECT_EQ(0, incorrect.simReturn_);
    const auto fail = SimPersoAuthView::MapSimlockOutcome(2, 1, 0);
    EXPECT_EQ(-2, fail.simResult_);
    EXPECT_EQ(83886107, fail.simReturn_);
    const auto ok = SimPersoAuthView::MapSimlockOutcome(0, 1, 0);
    EXPECT_EQ(0, ok.simResult_);
    EXPECT_EQ(0, ok.simReturn_);
    const auto auth = SimPersoAuthView::AuthPassthrough(0x90, 0x00, "aabb", 0);
    EXPECT_EQ(144, auth.simSw1_);
    EXPECT_EQ(0, auth.simSw2_);
    EXPECT_EQ("aabb", auth.simResponse_);
    EXPECT_EQ(0, auth.simReturn_);
    const auto err = SimPersoAuthView::AuthPassthrough(0x63, 0x10, "", 83886107);
    EXPECT_EQ(99, err.simSw1_);
    EXPECT_EQ(16, err.simSw2_);
    EXPECT_EQ(83886107, err.simReturn_);
}
} // namespace OHOS::Telephony::MultiSim::Test
