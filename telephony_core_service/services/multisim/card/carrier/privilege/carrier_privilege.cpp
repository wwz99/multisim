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

#include "card/carrier/privilege/carrier_privilege.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr size_t HEX_PAIR = 2;
constexpr size_t FIELD_HEADER_BYTES = 2;
constexpr std::string_view IDENTITY_TAG = "E1";
constexpr std::string_view LIMITS_TAG = "E3";

/**
 * @brief Converts one hexadecimal digit without changing the spelling of tags or digests.
 * @param[in] digit One character from the card response.
 * @return Numeric digit or -1 for a non-hexadecimal character.
 */
int HexDigit(char digit)
{
    if (digit >= '0' && digit <= '9') {
        return digit - '0';
    }
    if (digit >= 'A' && digit <= 'F') {
        return digit - 'A' + 10;
    }
    if (digit >= 'a' && digit <= 'f') {
        return digit - 'a' + 10;
    }
    return -1;
}

/**
 * @brief Consumes a two-character numeric field with the controller's base-16 prefix semantics.
 * @param[in,out] text Borrowed cursor, advanced by one complete pair if present.
 * @return The signed parsed prefix, or no value for a short pair or missing numeric prefix.
 */
std::optional<int> ReadNumber(std::string_view &text)
{
    if (text.size() < HEX_PAIR) {
        return std::nullopt;
    }
    const char first = text.front();
    const int high = HexDigit(first);
    const int low = HexDigit(text[1]);
    text.remove_prefix(HEX_PAIR);
    if (first == '-' && low >= 0) {
        return -low;
    }
    if (high < 0) {
        return std::nullopt;
    }
    // Legacy consumes both characters even when conversion stopped after the first digit.
    return low < 0 ? high : high * 16 + low;
}

/**
 * @brief Reads the count that controls iteration over a constructed ARA-M tag.
 * @param[in,out] text Remaining response, consumed through the matched tag and length.
 * @param[in] tag Expected literal spelling, including both bytes for FF40.
 * @return Declared byte count, or no value if the tag or count could not be read.
 */
std::optional<int> ReadHeader(std::string_view &text, std::string_view tag)
{
    if (text.substr(0, tag.size()) != tag) {
        return std::nullopt;
    }
    text.remove_prefix(tag.size());
    return ReadNumber(text);
}

/**
 * @brief Decodes CA in byte pairs, preserving embedded zero bytes and explicit empty package names.
 * @param[in] encoded Bounded field value borrowed for the duration of decoding.
 * @param[out] package Replaced with decoded bytes. A partial result is discarded with a failed rule.
 * @return False on a missing numeric prefix.
 */
bool DecodePackage(std::string_view encoded, std::string &package)
{
    package.clear();
    while (!encoded.empty()) {
        const auto byte = ReadNumber(encoded);
        if (!byte) {
            return false;
        }
        package.push_back(static_cast<char>(*byte));
    }
    return true;
}

/**
 * @brief Reads E1 identity fields or E3 access fields in the order supplied by the card.
 * @param[in,out] text Remaining response. A field may finish past the group count but never past the input.
 * @param[in] group IDENTITY_TAG requires C1 and LIMITS_TAG requires DB. Unknown fields still consume bytes.
 * @param[in,out] rule Current entry, retaining the preceding package unless CA replaces it.
 * @return True if all visited fields were readable and the mandatory field was present.
 */
bool ReadGroup(std::string_view &text, std::string_view group, SimCarrierPrivilegeRule &rule)
{
    const auto declared = ReadHeader(text, group);
    if (!declared || *declared <= 0) {
        return false;
    }
    size_t consumed = 0;
    bool hasRequiredField = false;
    while (!text.empty() && consumed < static_cast<size_t>(*declared)) {
        if (text.size() < HEX_PAIR) {
            return false;
        }
        const auto tag = text.substr(0, HEX_PAIR);
        text.remove_prefix(HEX_PAIR);
        const auto length = ReadNumber(text);
        if (!length || *length < 0 || static_cast<size_t>(*length) > text.size() / HEX_PAIR) {
            return false;
        }
        const auto value = text.substr(0, static_cast<size_t>(*length) * HEX_PAIR);
        text.remove_prefix(value.size());
        consumed += FIELD_HEADER_BYTES + static_cast<size_t>(*length);
        if (group == IDENTITY_TAG && tag == "C1") {
            rule.simCertificateHash_ = value;
            hasRequiredField = true;
        } else if (group == IDENTITY_TAG && tag == "CA") {
            if (!DecodePackage(value, rule.simPackageName_)) {
                return false;
            }
        } else if (group == LIMITS_TAG && tag == "DB") {
            rule.simAccessLimit_ = value;
            hasRequiredField = true;
        }
    }
    return hasRequiredField;
}

/**
 * @brief Applies the controller's whitespace trimming to caller input only.
 * @param[in] field Digest or package borrowed from the caller.
 * @return Trimmed subview with the same lifetime, empty for an all-whitespace field.
 */
std::string_view TrimCallerField(std::string_view field)
{
    constexpr std::string_view spaces = " \t\n\v\f\r";
    const auto first = field.find_first_not_of(spaces);
    if (first == std::string_view::npos) {
        return {};
    }
    return field.substr(first, field.find_last_not_of(spaces) - first + 1);
}
} // namespace

SimCarrierPrivilegeRules SimCarrierPrivilegeRules::Decode(std::string_view response)
{
    SimCarrierPrivilegeRules snapshot;
    const auto declared = ReadHeader(response, "FF40");
    if (!declared) {
        return snapshot;
    }
    snapshot.simEnvelopeAccepted_ = true;

    // One working entry per response preserves an omitted CA. Each completed rule owns a separate copy.
    SimCarrierPrivilegeRule rule;
    int64_t remaining = *declared;
    while (remaining > 0 && !response.empty()) {
        const auto length = ReadHeader(response, "E2");
        if (!length || !ReadGroup(response, IDENTITY_TAG, rule) ||
            !ReadGroup(response, LIMITS_TAG, rule)) {
            break;
        }
        // The outer count uses the E2 declaration, independently of the two groups' actual cursor movement.
        // Keep this as signed accounting only. Even a signed prefix never indexes or rewinds the input.
        remaining -= static_cast<int64_t>(FIELD_HEADER_BYTES) + *length;
        snapshot.simRules_.push_back(rule);
    }
    return snapshot;
}

SimCarrierPrivilegeStatus SimCarrierPrivilegeRules::HasOperatorPrivileges(
    SimCarrierCardAvailability availability, bool &granted) const
{
    constexpr std::string_view legacyHash = "ABCD92CBB156B280FA4E" "1429A6ECEEB6E5C1BFE4";
    return HasOperatorPrivileges(availability, legacyHash, "com.ohos.openharmony", granted);
}

SimCarrierPrivilegeStatus SimCarrierPrivilegeRules::HasOperatorPrivileges(SimCarrierCardAvailability availability,
    std::string_view certificateHash, std::string_view packageName, bool &granted) const
{
    granted = false;
    if (availability != SimCarrierCardAvailability::AVAILABLE) {
        return SimCarrierPrivilegeStatus::NO_SIM_CARD;
    }
    certificateHash = TrimCallerField(certificateHash);
    packageName = TrimCallerField(packageName);
    for (const auto &rule : simRules_) {
        if (rule.simCertificateHash_ == certificateHash &&
            (rule.simPackageName_.empty() || rule.simPackageName_ == packageName)) {
            granted = true;
            break;
        }
    }
    return SimCarrierPrivilegeStatus::SUCCESS;
}
} // namespace OHOS::Telephony::MultiSim
