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
 * Target-side counterpart of the P4.2-T01 Legacy characterization (RealSmsStorage). The family rows
 * replay the five measured access decisions through SimSmsAccessView over the same controller
 * states and must reproduce the digests; the semantics rows verify the write rejection, the read
 * fallback and the EF_SMS selection directly.
 */
#include <string>

#include "../../shared/sms_access_scenario.h"
#include "card/sms_storage/sim_sms_access_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief Formats a select the way the Legacy row records it (EF:GET_RESPONSE, trailing space). */
std::string Select(int32_t efid)
{
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%x:c0 ", static_cast<unsigned>(efid));
    return buf;
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP42T01.PreservesCharacterizedBehavior
// business: 短信存储访问对照 / SMS Storage Access
// preconditions: 控制器与文件控制器状态按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimSmsAccessView::Read
// production_source: card/sms_storage/sim_sms_access_view.cpp
// call_chain: SimSmsAccessView::Read → SimSmsAccessView::Write
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结五行（无控制器写 LOCAL_PTR_NULL、读空列表；有控制器读 EF_SMS 一次）
// breakpoints: card/sms_storage/sim_sms_access_view.cpp#SimSmsAccessView::Read
// coverage_boundary: 卡型、记录内容解析与容量计数为源码确认边界（桩中线性读不可达）；应答标志共用归架构裁决
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP42T01, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::SmsAccessCase &item) -> std::string {
        std::string output = "stage=" + std::string(item.simName_);
        if (item.simName_ == std::string("read-no-controller")) {
            const auto read = SimSmsAccessView::Read(false, false, 0);
            output += " count=" + std::to_string(read.simResult_) + " ril=";
        } else if (item.simName_ == std::string("read-with-controller")) {
            const auto read = SimSmsAccessView::Read(true, true, 0);
            output += " count=" + std::to_string(read.simResult_) + " ril=" +
                (read.simSelectedEf_ != 0 ? Select(read.simSelectedEf_) : std::string());
        } else {
            const auto write = SimSmsAccessView::Write(false);
            output += " ret=" + std::to_string(write.simResult_) + " ril=";
        }
        return output;
    };
    SimGuard::ExerciseSmsAccess(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP42T01.AccessSemantics
// business: 访问决策语义 / Access Decision Semantics
// preconditions: 控制器与文件控制器状态按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimSmsAccessView::Write
// production_source: card/sms_storage/sim_sms_access_view.cpp
// call_chain: SimSmsAccessView::Write → SimSmsAccessView::Read
// test_doubles: 无（纯决策视图）
// assertions: 无控制器写 LOCAL_PTR_NULL 且不选 EF；有控制器写委托；无控制器或无文件控制器读空且不选 EF；有控制器读选 EF_SMS 并返回卡记录数
// breakpoints: card/sms_storage/sim_sms_access_view.cpp#SimSmsAccessView::Write
// coverage_boundary: 委托写的实际结果与容量计数为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP42T01, AccessSemantics)
{
    const auto rejected = SimSmsAccessView::Write(false);
    EXPECT_EQ(SIM_SMS_ERR_LOCAL_PTR_NULL, rejected.simResult_);
    EXPECT_FALSE(rejected.simIsRead_);
    EXPECT_EQ(0, rejected.simSelectedEf_);
    const auto delegated = SimSmsAccessView::Write(true);
    EXPECT_EQ(SIM_SMS_SUCCESS, delegated.simResult_);
    EXPECT_EQ(SIM_SMS_FILE_SMS, delegated.simSelectedEf_);
    const auto noController = SimSmsAccessView::Read(false, true, 3);
    EXPECT_TRUE(noController.simIsRead_);
    EXPECT_EQ(0, noController.simResult_);
    EXPECT_EQ(0, noController.simSelectedEf_);
    const auto noFileController = SimSmsAccessView::Read(true, false, 3);
    EXPECT_EQ(0, noFileController.simResult_);
    EXPECT_EQ(0, noFileController.simSelectedEf_);
    const auto reading = SimSmsAccessView::Read(true, true, 3);
    EXPECT_EQ(3, reading.simResult_);
    EXPECT_EQ(SIM_SMS_FILE_SMS, reading.simSelectedEf_);
}
} // namespace OHOS::Telephony::MultiSim::Test
