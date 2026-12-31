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
 * Target-side counterpart of the P4.1-T01 Legacy characterization (RealPhonebookWrite). The family
 * rows replay the four measured decisions through SimPhonebookGuardView over the same card
 * presence and type inputs and must reproduce the digests; the semantics rows verify the guard
 * order, the PBR mapping and the PIN2 precondition directly.
 */
#include <string>

#include "../../shared/phonebook_guard_scenario.h"
#include "card/phonebook/sim_phonebook_guard_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief Formats a decimal id and the GET_RESPONSE command the way the Legacy row records it. */
std::string Read(int fileId)
{
    return std::to_string(fileId) + ":192 ";
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP41T01.PreservesCharacterizedBehavior
// business: 电话簿守卫对照 / Phone Book Guard
// preconditions: 卡在位、电话簿类型与 PIN2 按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimPhonebookGuardView::CheckQuery
// production_source: card/phonebook/sim_phonebook_guard_view.cpp
// call_chain: SimPhonebookGuardView::CheckQuery → SimPhonebookGuardView::QueryFileId → SimPhonebookGuardView::CheckUpdateParam
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结四行（无卡/无效类型拒绝、UICC ADN 读 PBR、FDN 无 PIN2 拒绝）
// breakpoints: card/phonebook/sim_phonebook_guard_view.cpp#SimPhonebookGuardView::CheckQuery
// coverage_boundary: 记录号边界（index 越界/空位）为源码确认边界（Legacy 缓存不可装配填充）；写后 PBR 缓存过期归 LD-21
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP41T01, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::PhonebookCase &item) -> std::string {
        using Kind = SimPhonebookType;
        std::string output = "stage=" + std::string(item.simName_);
        if (item.simName_ == std::string("query-absent-card")) {
            output += " ret=" + std::to_string(SimPhonebookGuardView::CheckQuery(true, false, Kind::SIM_ADN));
            output += " rows=0 ril=";
        } else if (item.simName_ == std::string("query-invalid-type")) {
            output += " ret=" + std::to_string(SimPhonebookGuardView::CheckQuery(true, true, Kind::SIM_UNKNOWN));
            output += " rows=0 ril=";
        } else if (item.simName_ == std::string("query-valid-type")) {
            // The Legacy row records two PBR reads (the query and the preload) on the UICC card.
            output += " ret=" + std::to_string(SimPhonebookGuardView::CheckQuery(true, true, Kind::SIM_ADN));
            output += " rows=0 ril=" + Read(SimPhonebookGuardView::QueryFileId(Kind::SIM_ADN, true)) +
                Read(SimPhonebookGuardView::QueryFileId(Kind::SIM_ADN, true));
        } else {
            // The FDN update preloads once, then the production parameter check rejects the missing PIN2.
            const bool allowed = SimPhonebookGuardView::CheckUpdateParam(Kind::SIM_FDN, u"");
            output += " ret=" + std::to_string(allowed ? SIM_PB_SUCCESS : SIM_PB_ERR_ARGUMENT_INVALID);
            output += " rows=0 ril=" + Read(SimPhonebookGuardView::QueryFileId(Kind::SIM_FDN, true));
        }
        return output;
    };
    SimGuard::ExercisePhonebookGuard(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP41T01.GuardSemantics
// business: 守卫顺序与映射语义 / Guard Order and Mapping Semantics
// preconditions: 卡在位、电话簿类型与 PIN2 按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimPhonebookGuardView::QueryFileId
// production_source: card/phonebook/sim_phonebook_guard_view.cpp
// call_chain: SimPhonebookGuardView::QueryFileId → SimPhonebookGuardView::CheckUpdateParam
// test_doubles: 无（纯决策视图）
// assertions: 守卫顺序 cache→card→type；UICC ADN→PBR，非 UICC ADN→ADN，FDN→FDN；仅 FDN 需 PIN2
// breakpoints: card/phonebook/sim_phonebook_guard_view.cpp#SimPhonebookGuardView::QueryFileId
// coverage_boundary: SDN 文件映射与记录号边界为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP41T01, GuardSemantics)
{
    using Kind = SimPhonebookType;
    EXPECT_EQ(SIM_PB_ERR_LOCAL_PTR_NULL, SimPhonebookGuardView::CheckQuery(false, false, Kind::SIM_UNKNOWN));
    EXPECT_EQ(SIM_PB_ERR_NO_SIM_CARD, SimPhonebookGuardView::CheckQuery(true, false, Kind::SIM_UNKNOWN));
    EXPECT_EQ(SIM_PB_ERR_ARGUMENT_INVALID, SimPhonebookGuardView::CheckQuery(true, true, Kind::SIM_UNKNOWN));
    EXPECT_EQ(SIM_PB_SUCCESS, SimPhonebookGuardView::CheckQuery(true, true, Kind::SIM_FDN));
    EXPECT_EQ(SIM_PB_FILE_PBR, SimPhonebookGuardView::QueryFileId(Kind::SIM_ADN, true));
    EXPECT_EQ(SIM_PB_FILE_ADN, SimPhonebookGuardView::QueryFileId(Kind::SIM_ADN, false));
    EXPECT_EQ(SIM_PB_FILE_FDN, SimPhonebookGuardView::QueryFileId(Kind::SIM_FDN, true));
    EXPECT_EQ(0, SimPhonebookGuardView::QueryFileId(Kind::SIM_UNKNOWN, true));
    EXPECT_FALSE(SimPhonebookGuardView::CheckUpdateParam(Kind::SIM_FDN, u""));
    EXPECT_TRUE(SimPhonebookGuardView::CheckUpdateParam(Kind::SIM_FDN, u"1234"));
    EXPECT_TRUE(SimPhonebookGuardView::CheckUpdateParam(Kind::SIM_ADN, u""));
}
} // namespace OHOS::Telephony::MultiSim::Test
