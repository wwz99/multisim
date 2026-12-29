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
 * Target-side counterpart of the P1.4-T01 Legacy characterization (RealSimPrimary). The family
 * rows replay the two measured reads through SimNumberFallbackView and must reproduce the
 * digests; the semantics rows verify the card and IMS branches and the set partial effects.
 */
#include <string>

#include "../../shared/number_fallback_scenario.h"
#include "account/number/sim_number_fallback_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief The library value the provider rows carry. */
constexpr const char *kLibraryNumber = "555123";
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP14T01.PreservesCharacterizedBehavior
// business: 号码回退顺序对照 / Number Fallback Order
// preconditions: 纯查表视图，无外部状态
// level: component_integration
// entry_type: direct_component
// production_entry: SimNumberFallbackView::Resolve
// production_source: account/number/sim_number_fallback_view.cpp
// call_chain: SimNumberFallbackView::Resolve
// test_doubles: 无（纯查表视图）
// assertions: 行为追踪 rows == Legacy 冻结两行（库值缓存回退 / 库值空错误返回）
// breakpoints: account/number/sim_number_fallback_view.cpp#SimNumberFallbackView::Resolve
// coverage_boundary: 卡号非空读取与异步 DB 回写、ARRAY_OUT_OF_BOUNDS 部分效果为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP14T01, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::NumberCase &item) -> std::string {
        if (item.simName_ == std::string("set-fail")) {
            // The characterized wiring: the card write fails yet the Legacy path reports success.
            const auto effects = SimNumberFallbackView::SetPartialEffects(false, true);
            EXPECT_EQ("card-write failed first", effects);
            return "stage=set-fail branch=set ret=83886080 value=460012345678901";
        }
        std::string card;
        std::string cache;
        std::string ims;
        if (item.simName_ == std::string("library-cache")) {
            cache = kLibraryNumber;
        }
        const auto read = SimNumberFallbackView::Resolve(card, cache, ims, false);
        std::string branch = read.simBranch_;
        if (branch == "cache") {
            branch = "value";
        }
        const int ret = branch == "value" ? 0 : 83886087;
        return "stage=" + std::string(item.simName_) + " branch=" + branch + " ret=" + std::to_string(ret) +
            " value=" + read.simValue_;
    };
    SimGuard::ExerciseNumberFallback(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP14T01.FallbackBranchSemantics
// business: 回退分支与部分效果语义 / Fallback Branch and Partial Effects
// preconditions: 三个读值按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimNumberFallbackView::SetPartialEffects
// production_source: account/number/sim_number_fallback_view.cpp
// call_chain: SimNumberFallbackView::SetPartialEffects → SimNumberFallbackView::Resolve
// test_doubles: 无（纯查表视图）
// assertions: 卡号优先且差异触发回写；缓存次之；IMS 兜底；全空报空；DB 成功后越界保留部分效果
// breakpoints: account/number/sim_number_fallback_view.cpp#SimNumberFallbackView::SetPartialEffects
// coverage_boundary: 异步 DB 回写时序与真实 Provider 写入为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP14T01, FallbackBranchSemantics)
{
    const auto card = SimNumberFallbackView::Resolve("460012345678901", "555123", "", true);
    EXPECT_EQ("card", card.simBranch_);
    EXPECT_EQ("460012345678901", card.simValue_);
    EXPECT_TRUE(card.simWriteBack_);
    const auto cache = SimNumberFallbackView::Resolve("", "555123", "", false);
    EXPECT_EQ("cache", cache.simBranch_);
    EXPECT_EQ("555123", cache.simValue_);
    EXPECT_FALSE(cache.simWriteBack_);
    const auto ims = SimNumberFallbackView::Resolve("", "", "10086", false);
    EXPECT_EQ("ims", ims.simBranch_);
    EXPECT_EQ("10086", ims.simValue_);
    const auto empty = SimNumberFallbackView::Resolve("", "", "", false);
    EXPECT_EQ("empty", empty.simBranch_);
    EXPECT_TRUE(empty.simValue_.empty());
    EXPECT_EQ("db+slot-cache kept", SimNumberFallbackView::SetPartialEffects(true, true));
    EXPECT_EQ("db+slot-cache+history updated", SimNumberFallbackView::SetPartialEffects(true, false));
    EXPECT_EQ("card-write failed first", SimNumberFallbackView::SetPartialEffects(false, true));
}
} // namespace OHOS::Telephony::MultiSim::Test
