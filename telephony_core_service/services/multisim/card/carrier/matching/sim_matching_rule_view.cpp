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

#include "card/carrier/matching/sim_matching_rule_view.h"

#include <regex>

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief A full regular-expression match; the Legacy matchers reject an absent card value first. */
bool RegexOverValue(const std::string &value, const std::string &rule)
{
    if (value.empty()) {
        return false;
    }
    return std::regex_match(value, std::regex(rule));
}
} // namespace

bool SimMatchingRuleView::IccidRegex(const std::string &iccid, const std::string &rule)
{
    return RegexOverValue(iccid, rule);
}

bool SimMatchingRuleView::ImsiRegex(const std::string &imsi, const std::string &rule)
{
    return RegexOverValue(imsi, rule);
}

bool SimMatchingRuleView::SpnRegex(const std::string &spn, const std::string &rule)
{
    // The Legacy SPN matcher honours the explicit "null" rule for an absent SPN before anything else.
    if (rule == "null" && spn.empty()) {
        return true;
    }
    return RegexOverValue(spn, rule);
}

bool SimMatchingRuleView::Prefix(const std::string &value, const std::string &prefix)
{
    if (value.empty()) {
        return false;
    }
    return value.compare(0, prefix.size(), prefix) == 0;
}

bool SimMatchingRuleView::RowMatches(const SimCardObservation &card, const SimMatchingRuleRow &row)
{
    // The Legacy order: ICCID, IMSI, SPN, GID1, GID2; an absent rule field is skipped.
    if (!row.simIccidRule_.empty() && !IccidRegex(card.simIccid_, row.simIccidRule_)) {
        return false;
    }
    if (!row.simImsiRule_.empty() && !ImsiRegex(card.simImsi_, row.simImsiRule_)) {
        return false;
    }
    if (!row.simSpnRule_.empty() && !SpnRegex(card.simSpn_, row.simSpnRule_)) {
        return false;
    }
    if (!row.simGid1Rule_.empty() && !Prefix(card.simGid1_, row.simGid1Rule_)) {
        return false;
    }
    if (!row.simGid2Rule_.empty() && !Prefix(card.simGid2_, row.simGid2Rule_)) {
        return false;
    }
    return true;
}
} // namespace OHOS::Telephony::MultiSim
