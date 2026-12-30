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

#ifndef SIM_TEST_CARRIER_PRIVILEGE_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_CARRIER_PRIVILEGE_COMPATIBILITY_SCENARIO_H

#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/**
 * @brief Compares envelope acceptance and every decoded certificate/package pair in wire order.
 * @param[in] side Backend under test.
 * @param[in] decode Synchronously replaces a pre-populated result with the parsed rules.
 */
template<class Decoder>
void ExerciseCarrierRules(BehaviorSide side, Decoder decode)
{
    BehaviorTrace trace(side);
    auto check = [&](const char *id, const std::string &tlv, const char *expected) {
        trace.Check("CreateFromTLV", id, tlv, expected, decode(tlv));
    };
    check("empty", "", "reject");
    check("prefix", "ff4000", "reject");
    check("short", "FF40F", "reject");
    check("length", "FF40G1", "reject");
    check("zero", "FF4000", "ok");
    check("end", "FF4012", "ok");
    check("trailing", "FF4000E20AE103C101AAE303DB0101", "ok");
    check("wrong-tag", "FF400EFF00E20AE103C101AAE303DB0101", "ok");
    check("bad-e1", "FF4004E202E300", "ok");
    check("missing-certificate", "FF400BE209E103CA0162E302DB00", "ok");
    check("missing-limit", "FF4017E209E103C101EEE302D000E20AE103C101AAE303DB0101", "ok");
    check("bad-limit", "FF400BE209E103C101AAE302DB03", "ok");
    check("bad-package", "FF400FE20DE106C101BBCA01GGE303DB0101", "ok");
    check("partial-byte", "FF400FE20DE106C101BBCA016ZE303DB0101", "ok BB/06");
    check("short-value", "FF4007E205E103C104AA", "ok");
    check("short-header", "FF4002E2F", "ok");
    check("order",
        "FF4039E20DE106C101BBCA0162E303DB0101E20AE103C101AAE303DB0101E20EE107C101CcCA02"
        "6300E303DB0101E20CE105C101DDCA00E303DB0101",
        "ok BB/62 AA/62 Cc/6300 DD/");
    check("broken-tail",
        "FF4026E20DE106C101BBCA0162E303DB0101E209E103C101EEE302D000E20AE103C101AAE303DB"
        "0101",
        "ok BB/62");
    check("zero-fields", "FF400CE20AE104C100CA00E302DB00", "ok /");
    check("unknown-and-repeat", "FF401CE21AE10FCA0163D001FFC101AAC101BBCA0162E307DC00DB0100DB00", "ok BB/62");
    check("outer-count", "FF4001E20AE103C101AAE303DB0101E20DE106C101BBCA0162E303DB0101", "ok AA/");
    check("declared-rule-size", "FF401BE201E103C101AAE303DB0101E20DE106C101BBCA0162E303DB0101", "ok AA/ BB/62");
    check("inner-count", "FF400CE20AE101C101AAE303DB0101", "ok AA/");
    check("truncated-limit", "FF400CE20AE103C101AAE305DB0101", "ok AA/");
    check("nonhex-cert", "FF400CE20AE103C101AzE303DB0101", "ok Az/");
    check("literal-tag", "FF400CE20AE103c101AAE303DB0101", "ok");
    check("short-limit", "FF400CE20AE103C101AAE303DB01F", "ok");
    check("bad-secondary-length", "FF400CE20AE103C101AAE3GGDB0101", "ok");
    trace.Publish(0, 0xe914b272b9cc8891ULL);
}

/** @brief Selects the explicit or built-in identity and whether the card can supply rules. */
enum class PrivilegeCaller { CALLER, DEFAULT_CALLER, ABSENT, ABSENT_DEFAULT };

/**
 * @brief Checks caller identity and both outputs against a fresh card observation for each row.
 * @param[in] side Backend under test.
 * @param[in] query Synchronous production query with controlled availability and card response.
 */
template<class Query>
void ExerciseCarrierPrivileges(BehaviorSide side, Query query)
{
    BehaviorTrace trace(side);
    using Caller = PrivilegeCaller;
    auto check = [&](const char *id, const std::string &tlv, Caller caller, const std::string &hash,
                     const std::string &package, const char *expected) {
        const auto input = tlv + "/" + std::to_string(static_cast<int>(caller)) + "/" + BehaviorHex(hash) +
            "/" + BehaviorHex(package);
        trace.Check("HasOperatorPrivileges", id, input, expected, query(tlv, caller, hash, package));
    };
    check("absent", "FF400CE20AE103C101AAE303DB0101", Caller::ABSENT, "AA", "x", "no-card/0");
    check("absent-default",
        "FF401FE21DE116C114ABCD92CBB156B280FA4E1429A6ECEEB6E5C1BFE4E303DB0101",
        Caller::ABSENT_DEFAULT, "", "", "no-card/0");
    check("empty-rules", "FF4000", Caller::CALLER, "AA", "b", "ok/0");
    check("invalid-header", "FFFF00", Caller::CALLER, "AA", "b", "ok/0");
    check("wildcard", "FF400CE20AE103C101AAE303DB0101", Caller::CALLER, "AA", "anything", "ok/1");
    check("wrong-cert", "FF400CE20AE103C101AAE303DB0101", Caller::CALLER, "AB", "anything", "ok/0");
    check("wrong-package", "FF400FE20DE106C101BBCA0162E303DB0101", Caller::CALLER, "BB", "B", "ok/0");
    check("hash-case", "FF400CE20AE103C101AAE303DB0101", Caller::CALLER, "aa", "", "ok/0");
    check("trim", "FF400FE20DE106C101BBCA0162E303DB0101", Caller::CALLER, " \tBB\r", "\nb\v ", "ok/1");
    check("blank", "FF400BE209E102C100E303DB0101", Caller::CALLER, "  ", "", "ok/1");
    check("later", "FF401BE20AE103C101AAE303DB0101E20DE106C101BBCA0162E303DB0101", Caller::CALLER, "BB", "b", "ok/1");
    check("inherited",
        "FF401BE20DE106C101BBCA0162E303DB0101E20AE103C101AAE303DB0101",
        Caller::CALLER, "AA", "x", "ok/0");
    check("inherited-hit",
        "FF401BE20DE106C101BBCA0162E303DB0101E20AE103C101AAE303DB0101",
        Caller::CALLER, "AA", "b", "ok/1");
    check("explicit-empty",
        "FF401DE20DE106C101BBCA0162E303DB0101E20CE105C101DDCA00E303DB0101",
        Caller::CALLER, "DD", "x", "ok/1");
    check("prefix-match",
        "FF401AE20DE106C101BBCA0162E303DB0101E209E103C101EEE302D000",
        Caller::CALLER, "BB", "b", "ok/1");
    check("stop", "FF4017E209E103C101EEE302D000E20AE103C101AAE303DB0101", Caller::CALLER, "AA", "x", "ok/0");
    check("limit-value", "FF400FE20DE106C101CCCA0162E303DB0100", Caller::CALLER, "CC", "b", "ok/1");
    check("default-match",
        "FF4035E233E12CC114ABCD92CBB156B280FA4E1429A6ECEEB6E5C1BFE4CA14636F6D2E6F686F73"
        "2E6F70656E6861726D6F6E79E303DB0101",
        Caller::DEFAULT_CALLER, "", "", "ok/1");
    check("default-package",
        "FF4022E220E119C114ABCD92CBB156B280FA4E1429A6ECEEB6E5C1BFE4CA0178E303DB0101",
        Caller::DEFAULT_CALLER, "", "", "ok/0");
    check("default-cert",
        "FF4022E220E119C101AACA14636F6D2E6F686F732E6F70656E6861726D6F6E79E303DB0101",
        Caller::DEFAULT_CALLER, "", "", "ok/0");
    trace.Publish(0, 0x4040279fea0b91d8ULL);
}
} // namespace SimGuard
#endif // SIM_TEST_CARRIER_PRIVILEGE_COMPATIBILITY_SCENARIO_H
