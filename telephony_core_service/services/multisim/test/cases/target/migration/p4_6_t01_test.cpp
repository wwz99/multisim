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

/** @file Checks the Card rule snapshot independently of transport, using the common Legacy input tables. */
#include <gtest/gtest.h>

#include <future>
#include <string>
#include <string_view>

#include "../../shared/carrier_privilege_compatibility_scenario.h"
#include "card/carrier/privilege/carrier_privilege.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using Availability = SimCarrierCardAvailability;
using Status = SimCarrierPrivilegeStatus;

/** @brief Checks ARA-M envelope acceptance and ordered effective rules. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T01.CarrierRules
// business: Checks ARA-M envelope acceptance and ordered effective rules.
// preconditions: The shared table supplies valid, partial and malformed responses.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimCarrierPrivilegeRules::Decode
// production_source: card/carrier/privilege/carrier_privilege.cpp
// call_chain: SimCarrierPrivilegeRules::Decode → ReadGroup
// test_doubles: None
// assertions: Header status, certificate text and package bytes agree with Legacy.
// breakpoints: card/carrier/privilege/carrier_privilege.cpp#SimCarrierPrivilegeRules::Decode
// coverage_boundary: Card response only, excluding APDU assembly.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T01, CarrierRules)
{
    SimGuard::ExerciseCarrierRules(SimGuard::BehaviorSide::Target, [](const std::string &tlv) {
        auto snapshot = SimCarrierPrivilegeRules::Decode("FF400CE20AE103C101FFE303DB0101");
        snapshot = SimCarrierPrivilegeRules::Decode(tlv);
        std::string output = snapshot.IsEnvelopeAccepted() ? "ok" : "reject";
        for (const auto &rule : snapshot.ReadRules()) {
            output += " " + rule.simCertificateHash_ + "/" + SimGuard::BehaviorHex(rule.simPackageName_);
        }
        return output;
    });
}

/** @brief Checks availability and both caller identity paths. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T01.PreservesCharacterizedBehavior
// business: Checks availability and both caller identity paths.
// preconditions: Each row supplies an independent response and an explicit availability observation.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimCarrierPrivilegeRules::HasOperatorPrivileges
// production_source: card/carrier/privilege/carrier_privilege.cpp
// call_chain: SimCarrierPrivilegeRules::HasOperatorPrivileges → TrimCallerField
// test_doubles: None
// assertions: Both initial output values produce the same status and permission as the Legacy controller.
// breakpoints: card/carrier/privilege/carrier_privilege.cpp#SimCarrierPrivilegeRules::HasOperatorPrivileges
// coverage_boundary: Card lookup after load, excluding real caller authentication.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T01, PreservesCharacterizedBehavior)
{
    using Caller = SimGuard::PrivilegeCaller;
    SimGuard::ExerciseCarrierPrivileges(SimGuard::BehaviorSide::Target,
        [](const std::string &tlv, Caller caller, const std::string &hash, const std::string &package) {
            // Supply matching rules even on absence to verify that availability takes precedence.
            const auto snapshot = SimCarrierPrivilegeRules::Decode(tlv);
            const bool available = caller == Caller::CALLER || caller == Caller::DEFAULT_CALLER;
            const auto card = available ? Availability::AVAILABLE : Availability::UNAVAILABLE;
            auto query = [&](bool &granted) {
                if (caller == Caller::DEFAULT_CALLER || caller == Caller::ABSENT_DEFAULT) {
                    return snapshot.HasOperatorPrivileges(card, granted);
                }
                return snapshot.HasOperatorPrivileges(card, hash, package, granted);
            };
            bool granted = true;
            bool initiallyDenied = false;
            const auto status = query(granted);
            EXPECT_EQ(status, available ? Status::SUCCESS : Status::NO_SIM_CARD);
            EXPECT_EQ(query(initiallyDenied), status);
            EXPECT_EQ(initiallyDenied, granted);
            return std::string(status == Status::SUCCESS ? "ok/" : "no-card/") + std::to_string(granted);
        });
}

/** @brief Checks field bounds and complete-prefix retention. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T01.FieldBoundaries
// business: Checks field bounds and complete-prefix retention.
// preconditions: Responses include a maximum one-byte value length and truncated final fields.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimCarrierPrivilegeRules::Decode
// production_source: card/carrier/privilege/carrier_privilege.cpp
// call_chain: SimCarrierPrivilegeRules::Decode → ReadGroup
// test_doubles: None
// assertions: No incomplete value enters the snapshot. Complete fields retain their exact bytes.
// breakpoints: card/carrier/privilege/carrier_privilege.cpp#SimCarrierPrivilegeRules::Decode
// coverage_boundary: Bounded string views and signed numeric input, without a modem.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T01, FieldBoundaries)
{
    const std::string digest(510, 'D');
    const std::string maximum = "FF40FFE2FFE1FFC1FF" + digest + "E303DB0100";
    // Every shorter view shares the same backing string. The cursor must respect the view's actual bound.
    for (size_t size = 0; size < maximum.size(); ++size) {
        const auto prefix = SimCarrierPrivilegeRules::Decode(std::string_view(maximum).substr(0, size));
        EXPECT_TRUE(prefix.ReadRules().empty()) << size;
        EXPECT_EQ(prefix.IsEnvelopeAccepted(), size >= 6) << size;
    }
    const auto complete = SimCarrierPrivilegeRules::Decode(maximum);
    ASSERT_EQ(complete.ReadRules().size(), 1u);
    EXPECT_EQ(complete.ReadRules().front().simCertificateHash_, digest);
    EXPECT_EQ(complete.ReadRules().front().simAccessLimit_, "00");

    // An invalid simple length must never move the input cursor backwards.
    const auto malformed = SimCarrierPrivilegeRules::Decode("FF400CE20AE103C1-1AAE303DB0101");
    EXPECT_TRUE(malformed.IsEnvelopeAccepted());
    EXPECT_TRUE(malformed.ReadRules().empty());
    const auto invalidTail = SimCarrierPrivilegeRules::Decode(
        "FF4024E20AE103C101AAE303DB0101E20AE103C101BBE303DB-100E20AE103C101CCE303DB0101");
    ASSERT_EQ(invalidTail.ReadRules().size(), 1u);
    EXPECT_EQ(invalidTail.ReadRules().front().simCertificateHash_, "AA");
    const auto shortCount = SimCarrierPrivilegeRules::Decode("FF4004E201E103C101AAE303DB0101E20AE103C101BBE303DB0102");
    ASSERT_EQ(shortCount.ReadRules().size(), 2u);
    EXPECT_EQ(shortCount.ReadRules().back().simCertificateHash_, "BB");
    EXPECT_EQ(shortCount.ReadRules().back().simAccessLimit_, "02");
}

/** @brief Verifies a later package match for the same certificate and exact embedded byte comparisons. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T01.PackageBytes
// business: A caller must satisfy the certificate and package of one complete rule.
// preconditions: Two entries have the same digest and distinct packages, one with an embedded zero.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimCarrierPrivilegeRules::HasOperatorPrivileges
// production_source: card/carrier/privilege/carrier_privilege.cpp
// call_chain: SimCarrierPrivilegeRules::HasOperatorPrivileges → TrimCallerField
// test_doubles: None
// assertions: A mismatched package does not stop later matches. The full package length participates.
// breakpoints: card/carrier/privilege/carrier_privilege.cpp#SimCarrierPrivilegeRules::HasOperatorPrivileges
// coverage_boundary: Identity matching on one available card after response decoding.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T01, PackageBytes)
{
    const auto rules = SimCarrierPrivilegeRules::Decode(
        "FF4020E20DE106C101BBCA0162E303DB0101E20FE108C101BBCA03610063E303DB0100");
    ASSERT_EQ(rules.ReadRules().size(), 2u);
    bool granted = true;
    EXPECT_EQ(rules.HasOperatorPrivileges(Availability::AVAILABLE, "BB", "a", granted), Status::SUCCESS);
    EXPECT_FALSE(granted);
    const std::string_view fullName("a\0c", 3);
    EXPECT_EQ(rules.HasOperatorPrivileges(Availability::AVAILABLE, "BB", fullName, granted), Status::SUCCESS);
    EXPECT_TRUE(granted);
    EXPECT_EQ(rules.HasOperatorPrivileges(Availability::AVAILABLE, "BB", "a c", granted), Status::SUCCESS);
    EXPECT_FALSE(granted);
}

/** @brief Checks read isolation between successive card responses. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP46T01.IndependentSnapshots
// business: Checks read isolation between successive card responses.
// preconditions: Two readers share the first snapshot after the second response reused the input storage.
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimCarrierPrivilegeRules::HasOperatorPrivileges
// production_source: card/carrier/privilege/carrier_privilege.cpp
// call_chain: SimCarrierPrivilegeRules::HasOperatorPrivileges → TrimCallerField
// test_doubles: None
// assertions: Both readers match only the effective identity in the snapshot they hold.
// breakpoints: card/carrier/privilege/carrier_privilege.cpp#SimCarrierPrivilegeRules::HasOperatorPrivileges
// coverage_boundary: Read-only snapshots, excluding channel lifecycle and session admission.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP46T01, IndependentSnapshots)
{
    std::string response = "FF400FE20DE106C101BBCA0162E303DB0101";
    const auto original = SimCarrierPrivilegeRules::Decode(response);
    response.assign("FF400CE20AE103C101AAE303DB0101");
    const auto replacement = SimCarrierPrivilegeRules::Decode(response);
    response.clear();

    // Both futures join before their borrowed snapshots are destroyed. Output storage belongs to each reader.
    auto read = [](const SimCarrierPrivilegeRules &rules, std::string_view hash, std::string_view package) {
        bool granted = false;
        EXPECT_EQ(rules.HasOperatorPrivileges(Availability::AVAILABLE, hash, package, granted), Status::SUCCESS);
        return granted;
    };
    auto first = std::async(std::launch::async, [&original, read] { return read(original, "BB", "b"); });
    auto other = std::async(std::launch::async, [&original, read] { return read(original, "BB", "x"); });
    EXPECT_FALSE(read(replacement, "BB", "b"));
    EXPECT_TRUE(read(replacement, "AA", "x"));
    EXPECT_FALSE(read(original, "AA", "b"));
    EXPECT_TRUE(first.get());
    EXPECT_FALSE(other.get());
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
