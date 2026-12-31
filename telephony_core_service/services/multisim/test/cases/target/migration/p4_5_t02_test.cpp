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
 * Target-side counterpart of the P4.5-T02 Legacy characterization (RealCardDetect). The family rows
 * replay the four measured save decisions through SimCardDetectView over the same observation and
 * provider states and must reproduce the digests; the semantics rows verify the rejection, the
 * path selection and the column bucket directly.
 */
#include <string>

#include "../../shared/card_detect_scenario.h"
#include "card/carrier/matching/sim_card_detect_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief The measured observation: ICCID detecticcid1 on physical card 1 with a two-digit MNC. */
SimCardDetectData Measured()
{
    SimCardDetectData data;
    data.simIccid_ = "detecticcid1";
    data.simPhyCard_ = 1;
    data.simLsi_ = 0;
    data.simMncLen_ = 2;
    return data;
}

/** @brief Formats a decision the way the Legacy row records it. */
std::string Row(const char *name, const SimCardDetectSave &decision)
{
    return "stage=" + std::string(name) + " ret=" + std::to_string(decision.simResult_) + " writes=" + decision.simWrites_;
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP45T02.PreservesCharacterizedBehavior
// business: 卡探测写入对照 / Card File Detect Save
// preconditions: 观测与 Provider 状态按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimCardDetectView::Save
// production_source: card/carrier/matching/sim_card_detect_view.cpp
// call_chain: SimCardDetectView::Save
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结四行（空 ICCID 拒绝；新卡 insert / 已知卡 update:hit / Provider 缺失走 insert，列集一致）
// breakpoints: card/carrier/matching/sim_card_detect_view.cpp#SimCardDetectView::Save
// coverage_boundary: 用户切换与旧观察交错、成功后的账户列表刷新、未初始化字段写列为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP45T02, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::CardDetectCase &item) -> std::string {
        SimCardDetectData data;
        bool known = false;
        bool reachable = true;
        if (item.simName_ == std::string("save-empty-iccid")) {
            data = Measured();
            data.simIccid_ = "";
        } else if (item.simName_ == std::string("save-known-card-update")) {
            data = Measured();
            known = true;
        } else if (item.simName_ == std::string("save-provider-absent")) {
            data = Measured();
            reachable = false;
        } else {
            data = Measured();
        }
        return Row(item.simName_, SimCardDetectView::Save(data, known, reachable));
    };
    SimGuard::ExerciseCardDetect(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP45T02.SaveSemantics
// business: 保存决策语义 / Save Decision Semantics
// preconditions: 观测与 Provider 状态按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimCardDetectView::Save
// production_source: card/carrier/matching/sim_card_detect_view.cpp
// call_chain: SimCardDetectView::Save
// test_doubles: 无（纯决策视图）
// assertions: 空 ICCID 拒绝且无写；已知且可达→update:hit；未知或不可达→insert；列集含 card_id/icc_id/is_esim=0/sim_label_index=phyCard+1
// breakpoints: card/carrier/matching/sim_card_detect_view.cpp#SimCardDetectView::Save
// coverage_boundary: 列值来自显式入参，未初始化字段为 Legacy 边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP45T02, SaveSemantics)
{
    const auto rejected = SimCardDetectView::Save(SimCardDetectData {}, true, true);
    EXPECT_EQ(SIM_DETECT_ERR_ARGUMENT_INVALID, rejected.simResult_);
    EXPECT_EQ(SimDetectPath::SIM_DETECT_REJECT, rejected.simPath_);
    EXPECT_TRUE(rejected.simWrites_.empty());
    const auto updated = SimCardDetectView::Save(Measured(), true, true);
    EXPECT_EQ(SIM_DETECT_SUCCESS, updated.simResult_);
    EXPECT_EQ(SimDetectPath::SIM_DETECT_UPDATE, updated.simPath_);
    EXPECT_EQ(0u, updated.simWrites_.rfind("update:hit:", 0));
    const auto inserted = SimCardDetectView::Save(Measured(), false, true);
    EXPECT_EQ(SimDetectPath::SIM_DETECT_INSERT, inserted.simPath_);
    EXPECT_EQ(SimGuard::CARD_DETECT_COLUMNS, inserted.simWrites_.substr(std::string("insert:").size()));
    // Known but unreachable: the Legacy lookup cannot confirm, so the save inserts.
    EXPECT_EQ(SimDetectPath::SIM_DETECT_INSERT, SimCardDetectView::Save(Measured(), true, false).simPath_);
    SimCardDetectData other = Measured();
    other.simPhyCard_ = 3;
    EXPECT_NE(std::string::npos, SimCardDetectView::Save(other, false, true).simWrites_.find("sim_label_index=4,"));
}
} // namespace OHOS::Telephony::MultiSim::Test
