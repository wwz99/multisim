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
 * Target-side counterpart of the P4.2-T02 Legacy characterization (RealSmsWrite). The family rows
 * replay the five measured write decisions through SimSmsWriteView over the same card answers and
 * must reproduce the digests; the semantics rows verify the index pass-through, the failure
 * branch sharing and the add index directly.
 */
#include <string>

#include "../../shared/sms_write_scenario.h"
#include "card/sms_storage/sim_sms_write_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief Formats the request the way the Legacy row records it (label:index, trailing space). */
std::string Request(const SimSmsWrite &decision)
{
    return decision.simRequest_ + ":" + std::to_string(decision.simIndex_) + " ";
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP42T02.PreservesCharacterizedBehavior
// business: 短信记录写入对照 / SMS Record Write
// preconditions: 卡应答与记录索引按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimSmsWriteView::Write
// production_source: card/sms_storage/sim_sms_write_view.cpp
// call_chain: SimSmsWriteView::Write
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结五行（成败分支、索引原样下发含越界 99）
// breakpoints: card/sms_storage/sim_sms_write_view.cpp#SimSmsWriteView::Write
// coverage_boundary: 满卡由卡应答裁决（Controller 无容量概念）；CDMA 分支与读回内容为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP42T02, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::SmsWriteCase &item) -> std::string {
        SimSmsWrite decision;
        if (item.simName_ == std::string("add-ok")) {
            decision = SimSmsWriteView::Write(SimSmsWriteKind::SIM_SMS_ADD, 0, true);
        } else if (item.simName_ == std::string("add-fail")) {
            decision = SimSmsWriteView::Write(SimSmsWriteKind::SIM_SMS_ADD, 0, false);
        } else if (item.simName_ == std::string("update-ok-index2")) {
            decision = SimSmsWriteView::Write(SimSmsWriteKind::SIM_SMS_UPDATE, 2, true);
        } else if (item.simName_ == std::string("delete-fail")) {
            decision = SimSmsWriteView::Write(SimSmsWriteKind::SIM_SMS_DELETE, 1, false);
        } else {
            decision = SimSmsWriteView::Write(SimSmsWriteKind::SIM_SMS_DELETE, 99, true);
        }
        return "stage=" + std::string(item.simName_) + " ret=" + std::to_string(decision.simResult_) +
            " ril=" + Request(decision);
    };
    SimGuard::ExerciseSmsWrite(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP42T02.WriteSemantics
// business: 写入决策语义 / Write Decision Semantics
// preconditions: 卡应答与记录索引按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimSmsWriteView::Write
// production_source: card/sms_storage/sim_sms_write_view.cpp
// call_chain: SimSmsWriteView::Write
// test_doubles: 无（纯决策视图）
// assertions: 索引原样下发（含越界）；add 携带 0；拒绝卡与接受卡分别返失败/成功；三种请求标签
// breakpoints: card/sms_storage/sim_sms_write_view.cpp#SimSmsWriteView::Write
// coverage_boundary: CDMA 分支与读回内容为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP42T02, WriteSemantics)
{
    using Kind = SimSmsWriteKind;
    const auto passThrough = SimSmsWriteView::Write(Kind::SIM_SMS_UPDATE, 99, true);
    EXPECT_EQ(99, passThrough.simIndex_);
    EXPECT_EQ("update", passThrough.simRequest_);
    EXPECT_EQ(SIM_SMS_WRITE_SUCCESS, passThrough.simResult_);
    const auto add = SimSmsWriteView::Write(Kind::SIM_SMS_ADD, 42, true);
    EXPECT_EQ(0, add.simIndex_);
    EXPECT_EQ("add", add.simRequest_);
    const auto rejected = SimSmsWriteView::Write(Kind::SIM_SMS_DELETE, 1, false);
    EXPECT_EQ(SIM_SMS_WRITE_UPDATE_FAILED, rejected.simResult_);
    EXPECT_EQ("delete", rejected.simRequest_);
    EXPECT_EQ(SIM_SMS_WRITE_UPDATE_FAILED, SimSmsWriteView::Write(Kind::SIM_SMS_ADD, 0, false).simResult_);
    EXPECT_EQ(SIM_SMS_WRITE_SUCCESS, SimSmsWriteView::Write(Kind::SIM_SMS_UPDATE, 1, true).simResult_);
}
} // namespace OHOS::Telephony::MultiSim::Test
