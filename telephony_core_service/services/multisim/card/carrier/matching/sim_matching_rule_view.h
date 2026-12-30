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
 * Operator matching rule decision view (P4.5-T01). The view encodes the Legacy rule semantics
 * measured by the RealMatchingRule characterization: an ICCID or IMSI rule is a regular expression
 * that never matches an absent card value; an SPN rule is a regular expression whose explicit
 * "null" rule accepts an absent SPN while any other rule rejects it; a GID1 or GID2 rule is a
 * prefix test that never matches an absent value. A whole rule row matches when every present rule
 * field matches in the Legacy order (ICCID, IMSI, SPN, GID1, GID2), and an absent rule field is
 * skipped. The view decides on strings only; it reads no card and no table.
 */
#ifndef MULTISIM_CARD_CARRIER_MATCHING_SIM_MATCHING_RULE_VIEW_H
#define MULTISIM_CARD_CARRIER_MATCHING_SIM_MATCHING_RULE_VIEW_H

#include <cstdint>
#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief The card observation the rules are applied to. */
struct SimCardObservation {
    /** @brief The ICCID read from the card; empty when absent. */
    std::string simIccid_;
    /** @brief The IMSI read from the card; empty when absent. */
    std::string simImsi_;
    /** @brief The SPN read from the card; empty when absent. */
    std::string simSpn_;
    /** @brief The GID1 read from the card; empty when absent. */
    std::string simGid1_;
    /** @brief The GID2 read from the card; empty when absent. */
    std::string simGid2_;
};

/** @brief One operator rule row; an empty field is skipped by the Legacy matcher. */
struct SimMatchingRuleRow {
    /** @brief ICCID rule (regular expression); empty when the rule has no ICCID field. */
    std::string simIccidRule_;
    /** @brief IMSI rule (regular expression); empty when the rule has no IMSI field. */
    std::string simImsiRule_;
    /** @brief SPN rule (regular expression, or "null" to accept an absent SPN); empty when absent. */
    std::string simSpnRule_;
    /** @brief GID1 rule (prefix); empty when the rule has no GID1 field. */
    std::string simGid1Rule_;
    /** @brief GID2 rule (prefix); empty when the rule has no GID2 field. */
    std::string simGid2Rule_;
};

/** @brief Encodes the Legacy operator matching rule decisions. */
class SimMatchingRuleView {
public:
    SimMatchingRuleView() = default;

    /**
     * @brief The ICCID rule: a full regular-expression match that rejects an absent value.
     * @param[in] iccid The card ICCID.
     * @param[in] rule The regular expression.
     * @return True when the card value matches the whole expression.
     */
    static bool IccidRegex(const std::string &iccid, const std::string &rule);

    /**
     * @brief The IMSI rule: a full regular-expression match that rejects an absent value.
     * @param[in] imsi The card IMSI.
     * @param[in] rule The regular expression.
     * @return True when the card value matches the whole expression.
     */
    static bool ImsiRegex(const std::string &imsi, const std::string &rule);

    /**
     * @brief The SPN rule: the explicit "null" rule accepts an absent SPN; otherwise a full
     *     regular-expression match that rejects an absent value.
     * @param[in] spn The card SPN.
     * @param[in] rule The regular expression or "null".
     * @return True when the rule accepts the card SPN.
     */
    static bool SpnRegex(const std::string &spn, const std::string &rule);

    /**
     * @brief The GID prefix rule: rejects an absent value, then compares the prefix.
     * @param[in] value The card GID value.
     * @param[in] prefix The rule prefix.
     * @return True when the card value starts with the prefix.
     */
    static bool Prefix(const std::string &value, const std::string &prefix);

    /**
     * @brief Decides a whole rule row in the Legacy order, skipping absent rule fields.
     * @param[in] card The card observation.
     * @param[in] row The rule row.
     * @return True when every present rule field matches.
     */
    static bool RowMatches(const SimCardObservation &card, const SimMatchingRuleRow &row);
};
} // namespace OHOS::Telephony::MultiSim
#endif
