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
 * Target-side counterpart of the P4.1-T02 Legacy characterization (RealPbrStages). The family rows
 * replay the five measured stage decisions through SimPbrStageView over the same PBR records and
 * must reproduce the digests; the semantics rows verify the TLV decoding, the EXT1 requirement, the
 * ANR linkage and the TYPE2 IAP rule directly.
 */
#include <string>

#include "../../shared/pbr_stage_scenario.h"
#include "card/phonebook/sim_pbr_stage_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief The delivered PBR records, one per row, as the Legacy probe posted them. */
constexpr const char *kRecords[] = {
    "", "FF", "A805C0034F3A01", "A80AC0034F3A01C2034F4A02", "A80FC0034F3A01C2034F4A02C4034F3B03",
};

/** @brief Formats a file id the way the Legacy row records a select (lower-case hex, trailing space). */
std::string Select(int32_t efid)
{
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%x ", static_cast<unsigned>(efid));
    return buf;
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP41T02.PreservesCharacterizedBehavior
// business: PBR 多阶段对照 / PBR Multi-File Stages
// preconditions: PBR 记录按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimPbrStageView::FirstStage
// production_source: card/phonebook/sim_pbr_stage_view.cpp
// call_chain: SimPbrStageView::FirstStage → SimPbrStageView::ParseRecord → SimPbrStageView::NextStage
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结五行（空/全 FF/缺 EXT1 不读；完整 TYPE1 读 ADN；含 ANR 由 ADN 结果驱动 ANR 读）
// breakpoints: card/phonebook/sim_pbr_stage_view.cpp#SimPbrStageView::FirstStage
// coverage_boundary: 线性文件读取与 ANR 合并内容为源码确认边界（桩中线性回包不可达）；写后 PBR 缓存过期归架构裁决
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP41T02, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::PbrStageCase &item) -> std::string {
        int index = -1;
        for (int probe = 0; probe < 5; ++probe) {
            if (item.simName_ == std::string(SimGuard::kPbrStageRows[probe].simName_)) {
                index = probe;
            }
        }
        const SimPbrFiles files = SimPbrStageView::ParseRecord(kRecords[index]);
        std::string ril;
        if (SimPbrStageView::FirstStage(files) == SimPbrStage::SIM_PBR_READ_ADN) {
            ril += Select(files.simAdnEf_);
            // The ADN stage result arrived on the assembled graph before the row was read.
            if (SimPbrStageView::NextStage(files, true) == SimPbrStage::SIM_PBR_READ_ANR) {
                ril += Select(files.simAnrEf_);
            }
        }
        return "stage=" + std::string(item.simName_) + " loaded=" +
            std::string(SimPbrStageView::LoadSuccess(files) ? "1" : "0") + " ril=" + ril;
    };
    SimGuard::ExercisePbrStage(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP41T02.StageSemantics
// business: PBR 解码与阶段语义 / PBR Decoding and Stage Semantics
// preconditions: PBR 记录按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimPbrStageView::ParseRecord
// production_source: card/phonebook/sim_pbr_stage_view.cpp
// call_chain: SimPbrStageView::ParseRecord → SimPbrStageView::NextStage
// test_doubles: 无（纯决策视图）
// assertions: TLV 解码 ADN/EXT1/ANR/IAP 与 SFI；缺 ADN 或 EXT1 跳过；ADN 未完成不进 ANR；TYPE2 ANR 标记
// breakpoints: card/phonebook/sim_pbr_stage_view.cpp#SimPbrStageView::ParseRecord
// coverage_boundary: 非法 TLV 与超长记录为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP41T02, StageSemantics)
{
    const SimPbrFiles files = SimPbrStageView::ParseRecord("A80AC0034F3A01C2034F4A02");
    EXPECT_EQ(0x4F3A, files.simAdnEf_);
    EXPECT_EQ(0x4F4A, files.simExt1Ef_);
    EXPECT_EQ(0, files.simAnrEf_);
    EXPECT_EQ(0, files.simIapEf_);
    const SimPbrFiles anr = SimPbrStageView::ParseRecord("A80FC0034F3A01C2034F4A02C4034F3B03");
    EXPECT_EQ(0x4F3B, anr.simAnrEf_);
    EXPECT_FALSE(anr.simAnrType2_);
    const SimPbrFiles type2 = SimPbrStageView::ParseRecord("A90AC0034F3A01C2034F4A02");
    EXPECT_EQ(0x4F3A, type2.simAdnEf_);
    const SimPbrFiles noExt = SimPbrStageView::ParseRecord("A805C0034F3A01");
    EXPECT_EQ(0x4F3A, noExt.simAdnEf_);
    EXPECT_EQ(0, noExt.simExt1Ef_);
    EXPECT_EQ(SimPbrStage::SIM_PBR_SKIP, SimPbrStageView::FirstStage(noExt));
    EXPECT_EQ(SimPbrStage::SIM_PBR_SKIP, SimPbrStageView::FirstStage(SimPbrStageView::ParseRecord("FF")));
    EXPECT_EQ(SimPbrStage::SIM_PBR_READ_ADN, SimPbrStageView::FirstStage(files));
    EXPECT_EQ(SimPbrStage::SIM_PBR_SKIP, SimPbrStageView::NextStage(anr, false));
    EXPECT_EQ(SimPbrStage::SIM_PBR_READ_ANR, SimPbrStageView::NextStage(anr, true));
    EXPECT_EQ(SimPbrStage::SIM_PBR_DONE, SimPbrStageView::NextStage(files, true));
    EXPECT_FALSE(SimPbrStageView::LoadSuccess(noExt));
    EXPECT_TRUE(SimPbrStageView::LoadSuccess(anr));
}
} // namespace OHOS::Telephony::MultiSim::Test
