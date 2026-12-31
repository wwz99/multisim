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
 * Target-side counterpart of the P4.5-T01 Legacy characterization (RealMatchingRule). The family
 * rows replay the six measured rule decisions through SimMatchingRuleView over the same card
 * values and rules and must reproduce the digests; the semantics rows verify the regular
 * expressions, the "null" SPN rule, the prefix rule and the row order directly.
 */
#include <string>

#include "../../shared/matching_rule_scenario.h"
#include "card/carrier/matching/sim_matching_rule_view.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
/** @brief Formats a decision the way the Legacy row records it. */
std::string Row(const char *name, bool matched)
{
    return "stage=" + std::string(name) + " match=" + (matched ? "1" : "0");
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP45T01.PreservesCharacterizedBehavior
// business: 运营商匹配规则对照 / Operator Matching Rule
// preconditions: 卡值与规则字段按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimMatchingRuleView::SpnRegex
// production_source: card/carrier/matching/sim_matching_rule_view.cpp
// call_chain: SimMatchingRuleView::SpnRegex → SimMatchingRuleView::IccidRegex → SimMatchingRuleView::Prefix
// test_doubles: 无（纯决策视图）
// assertions: 行为追踪 rows == Legacy 冻结六行（正则命中/不命中、空值拒绝、SPN null 规则接受空 SPN、前缀命中）
// breakpoints: card/carrier/matching/sim_matching_rule_view.cpp#SimMatchingRuleView::SpnRegex
// coverage_boundary: OpKey 表查询（DataShare）与后行覆盖前行的多行行为为源码确认边界；海外查询空指针判断归架构裁决
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP45T01, PreservesCharacterizedBehavior)
{
    const auto act = [](const SimGuard::MatchingRuleCase &item) -> std::string {
        bool matched = false;
        if (item.simName_ == std::string("iccid-regex-hit")) {
            matched = SimMatchingRuleView::IccidRegex("89860012345678901234", "898600[0-9]+");
        } else if (item.simName_ == std::string("iccid-regex-miss")) {
            matched = SimMatchingRuleView::IccidRegex("89860012345678901234", "898601[0-9]+");
        } else if (item.simName_ == std::string("imsi-absent-rejected")) {
            matched = SimMatchingRuleView::ImsiRegex("", "4600[0-9]+");
        } else if (item.simName_ == std::string("spn-null-rule-accepts-absent")) {
            matched = SimMatchingRuleView::SpnRegex("", "null");
        } else if (item.simName_ == std::string("spn-absent-rejected")) {
            matched = SimMatchingRuleView::SpnRegex("", "AnySpn");
        } else {
            matched = SimMatchingRuleView::Prefix("A0B1C2", "A0B1");
        }
        return Row(item.simName_, matched);
    };
    SimGuard::ExerciseMatchingRule(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP45T01.RuleSemantics
// business: 规则与行匹配语义 / Rule and Row Semantics
// preconditions: 卡值与规则字段按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimMatchingRuleView::RowMatches
// production_source: card/carrier/matching/sim_matching_rule_view.cpp
// call_chain: SimMatchingRuleView::RowMatches → SimMatchingRuleView::SpnRegex
// test_doubles: 无（纯决策视图）
// assertions: 正则全匹配；"null" SPN 规则仅接受空 SPN；前缀比较；行按序跳过空字段、任一字段失败即不命中
// breakpoints: card/carrier/matching/sim_matching_rule_view.cpp#SimMatchingRuleView::RowMatches
// coverage_boundary: 非法正则的异常路径为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP45T01, RuleSemantics)
{
    EXPECT_TRUE(SimMatchingRuleView::IccidRegex("89860012345678901234", "898600[0-9]+"));
    EXPECT_FALSE(SimMatchingRuleView::IccidRegex("89860012345678901234", "898600")); // whole match only
    EXPECT_FALSE(SimMatchingRuleView::IccidRegex("", ".*")); // absent never matches
    EXPECT_FALSE(SimMatchingRuleView::ImsiRegex("", ".*"));
    EXPECT_TRUE(SimMatchingRuleView::SpnRegex("", "null"));
    EXPECT_FALSE(SimMatchingRuleView::SpnRegex("AnySpn", "null")); // "null" is not a regex for a present SPN
    EXPECT_TRUE(SimMatchingRuleView::SpnRegex("CMCC", "CM.*"));
    EXPECT_FALSE(SimMatchingRuleView::Prefix("", "A0"));
    EXPECT_TRUE(SimMatchingRuleView::Prefix("A0B1", "A0B1"));
    SimCardObservation card {"89860012345678901234", "460001234567890", "", "A0B1C2", ""};
    SimMatchingRuleRow row {"898600[0-9]+", "4600[0-9]+", "null", "A0B1", ""};
    EXPECT_TRUE(SimMatchingRuleView::RowMatches(card, row)); // every present field matches
    row.simGid2Rule_ = "FF"; // the card has no GID2: an absent value never matches a present rule
    EXPECT_FALSE(SimMatchingRuleView::RowMatches(card, row));
    row.simGid2Rule_ = "";
    row.simSpnRule_ = "CMCC"; // a present SPN rule rejects the absent SPN
    EXPECT_FALSE(SimMatchingRuleView::RowMatches(card, row));
    SimMatchingRuleRow empty {}; // no rule fields: the row matches on the Legacy skip semantics
    EXPECT_TRUE(SimMatchingRuleView::RowMatches(card, empty));
}
} // namespace OHOS::Telephony::MultiSim::Test
