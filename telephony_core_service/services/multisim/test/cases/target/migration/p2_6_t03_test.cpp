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
 * Target-side counterpart of the P2.6-T03 Legacy characterization (RealVoiceMailWrite). The family
 * rows replay the three measured write decisions through SimVoiceMailWriteView and must reproduce
 * the digests; the semantics rows verify the write decision and the CFIS availability rule.
 */
#include <string>

#include "../../shared/voice_mail_write_scenario.h"
#include "card/records/sim_voice_mail_write_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief The MWIS read cache the characterized row delivers. */
constexpr const char *kMwisCache = "0103";
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP26T03.PreservesCharacterizedBehavior
// business: 语音邮箱写卡决策对照 / Voice Mail Write Decision
// preconditions: 读缓存与可用性按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimVoiceMailWriteView::WritePayload
// production_source: card/records/sim_voice_mail_write_view.cpp
// call_chain: SimVoiceMailWriteView::WritePayload → SimVoiceMailWriteView::CfisAvailable
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结三行（计数写原串且成功；CFIS 与无缓存不写且失败）
// breakpoints: card/records/sim_voice_mail_write_view.cpp#SimVoiceMailWriteView::WritePayload
// coverage_boundary: 真实卡写入与 CPHS 邮箱镜像（LD-09）为源码确认边界；LD-08 裁决归架构负责人
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP26T03, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::VoiceMailCase &item) -> std::string {
        SimVoiceMailWrite decision;
        if (item.simName_ == std::string("mwis-count")) {
            decision = SimVoiceMailWriteView::WritePayload(kMwisCache, true);
        } else if (item.simName_ == std::string("cfis-forwarding")) {
            // The delivered CFIS cache does not pass the availability rule, so nothing reaches the card.
            decision = SimVoiceMailWriteView::WritePayload("", SimVoiceMailWriteView::CfisAvailable(""));
        } else {
            decision = SimVoiceMailWriteView::WritePayload("", false);
        }
        return "stage=" + std::string(item.simName_) + " done=" + std::string(decision.simDone_ ? "1" : "0") +
            " writes=" + std::to_string(decision.simWrites_) + " written=" + decision.simWritten_;
    };
    SimGuard::ExerciseVoiceMailWrite(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP26T03.WriteDecisionSemantics
// business: 写卡决策与可用性语义 / Write Decision and Availability Semantics
// preconditions: 读缓存与可用性按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimVoiceMailWriteView::CfisAvailable
// production_source: card/records/sim_voice_mail_write_view.cpp
// call_chain: SimVoiceMailWriteView::CfisAvailable → SimVoiceMailWriteView::WritePayload
// test_doubles: 无（纯决策视图）
// assertions: 可用缓存=写原串且成功；不可用=不写且失败；CFIS 要求长度>1 且非全 FF
// breakpoints: card/records/sim_voice_mail_write_view.cpp#SimVoiceMailWriteView::CfisAvailable
// coverage_boundary: 真实卡写入与部分写效果为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP26T03, WriteDecisionSemantics)
{
    const auto written = SimVoiceMailWriteView::WritePayload("0103", true);
    EXPECT_TRUE(written.simDone_);
    EXPECT_EQ(1, written.simWrites_);
    EXPECT_EQ("0103", written.simWritten_);
    const auto absent = SimVoiceMailWriteView::WritePayload("0103", false);
    EXPECT_FALSE(absent.simDone_);
    EXPECT_EQ(0, absent.simWrites_);
    EXPECT_TRUE(absent.simWritten_.empty());
    EXPECT_TRUE(SimVoiceMailWriteView::CfisAvailable("0103000000000000000000000000"));
    EXPECT_FALSE(SimVoiceMailWriteView::CfisAvailable(""));
    EXPECT_FALSE(SimVoiceMailWriteView::CfisAvailable("FFFF"));
    EXPECT_TRUE(SimVoiceMailWriteView::CfisAvailable("01FF"));
}
} // namespace OHOS::Telephony::MultiSim::Test
