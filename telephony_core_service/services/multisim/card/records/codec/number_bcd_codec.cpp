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

#include "card/records/codec/number_bcd_codec.h"

#include <string_view>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr uint8_t TON_INTERNATIONAL = 0x91;
constexpr uint8_t TON_UNKNOWN = 0x81;
constexpr uint8_t BCD_EXTENSION_START = 0x0A;
constexpr uint8_t BCD_LOW_NIBBLE_MASK = 0x0F;
constexpr uint8_t BCD_HIGH_PADDING_NIBBLE = 0xF0;
constexpr uint8_t BCD_PADDING_NIBBLE = 0x0F;
constexpr uint8_t BCD_HIGH_NIBBLE_SHIFT = 4;
constexpr size_t BCD_NIBBLES_PER_BYTE = 2;
constexpr std::string_view BCD_ADN_EXTENSION = "*#,N;";
constexpr std::string_view BCD_CALLER_EXTENSION = "*#abc";

/**
 * @brief Returns the 5-character extension table for the chosen BCD alphabet.
 * @param[in] alphabet ADN or Caller alphabet selector.
 * @return Extension table covering nibble values 0xA through 0xE.
 */
std::string_view ExtensionAlphabet(SimNumberAlphabet alphabet)
{
    return alphabet == SimNumberAlphabet::CALLER ? BCD_CALLER_EXTENSION : BCD_ADN_EXTENSION;
}

/**
 * @brief Checks whether a decoded character belongs to the `'#'`/`'*'` service-prefix set.
 * @param[in] character Decoded character to test.
 * @return `true` when @p character is `'#'` or `'*'`.
 */
bool IsSharpOrStar(char character)
{
    return character == '#' || character == '*';
}

/**
 * @brief Checks whether a decoded string contains only characters permitted for international `'+'` insertion.
 * @param[in] decodedNumber Candidate decoded number string.
 * @return `true` when every character is `'0'`..`'9'`, `'+'`, `'#'`, or `'*'`.
 */
bool IsValidInternationalNumber(const std::string &decodedNumber)
{
    for (char ch : decodedNumber) {
        const bool isDigitOrPlus = (ch >= '0' && ch <= '9') || ch == '+';
        if (!isDigitOrPlus && !IsSharpOrStar(ch)) {
            return false;
        }
    }
    return true;
}

/**
 * @brief Converts a single 4-bit BCD nibble into its character representation.
 * @param[in] nibble 4-bit BCD value in [0, 15].
 * @param[out] decodedChar Decoded character when conversion succeeds.
 * @param[in] alphabet Selects ADN or Caller extension mapping.
 * @return `true` if @p nibble maps to a valid character, `false` for 0xF or out-of-range values.
 */
bool DecodeBcdNibble(uint8_t nibble, char &decodedChar, SimNumberAlphabet alphabet)
{
    if (nibble < BCD_EXTENSION_START) {
        decodedChar = static_cast<char>('0' + nibble);
        return true;
    }
    const std::string_view extension = ExtensionAlphabet(alphabet);
    const size_t extensionIndex = static_cast<size_t>(nibble - BCD_EXTENSION_START);
    if (extensionIndex >= extension.size()) {
        return false;
    }
    decodedChar = extension[extensionIndex];
    return true;
}

/**
 * @brief Converts one input character into its 4-bit BCD nibble code.
 * @param[in] inputChar Character from the source dialling number.
 * @param[out] nibble Encoded 4-bit BCD value when conversion succeeds.
 * @param[in] alphabet Selects ADN or Caller extension mapping.
 * @return `true` if @p inputChar is valid for @p alphabet, `false` otherwise.
 */
bool EncodeCharToBcdNibble(char inputChar, uint8_t &nibble, SimNumberAlphabet alphabet)
{
    if (inputChar >= '0' && inputChar <= '9') {
        nibble = static_cast<uint8_t>(inputChar - '0');
        return true;
    }
    const std::string_view extension = ExtensionAlphabet(alphabet);
    const size_t found = extension.find(inputChar);
    if (found == std::string_view::npos) {
        return false;
    }
    nibble = static_cast<uint8_t>(found + BCD_EXTENSION_START);
    return true;
}

/**
 * @brief Unpacks BCD payload bytes after TON/NPI, retaining any prefix decoded before an invalid nibble.
 * @param[in] payload Start of BCD digit bytes immediately after TON/NPI.
 * @param[in] payloadLength Number of bytes in @p payload.
 * @param[in,out] number Output string appended with decoded characters.
 * @param[in] alphabet Selects ADN or Caller extension mapping.
 */
void DecodeBcdPayload(const uint8_t *payload, size_t payloadLength, std::string &number, SimNumberAlphabet alphabet)
{
    for (size_t index = 0; index < payloadLength; ++index) {
        const uint8_t lowNibble = payload[index] & BCD_LOW_NIBBLE_MASK;
        char decodedChar = '\0';
        // Stop on the first invalid/padding nibble while preserving all previously decoded digits.
        if (!DecodeBcdNibble(lowNibble, decodedChar, alphabet)) {
            return;
        }
        number.push_back(decodedChar);
        const uint8_t highNibble = (payload[index] >> BCD_HIGH_NIBBLE_SHIFT) & BCD_LOW_NIBBLE_MASK;
        if (highNibble == BCD_PADDING_NIBBLE && index + 1 == payloadLength) {
            return;
        }
        if (!DecodeBcdNibble(highNibble, decodedChar, alphabet)) {
            return;
        }
        number.push_back(decodedChar);
    }
}

/**
 * @brief Applies Legacy international `'+'` placement rules for TON/NPI 0x91 numbers.
 *
 * Inserts `'+'` at the start for plain numbers, appends `'+'` for numbers starting
 * with two `#`/`*` symbols and ending with `#`, or inserts `'+'` after the closing
 * `#`/`*` of a single service prefix when digits follow. Guards single-character
 * `#`/`*` inputs deterministically instead of dereferencing the end iterator.
 *
 * @param[in,out] number Decoded digit string modified in place when eligible.
 */
void ApplyInternationalPlusPrefix(std::string &number)
{
    if (number.empty() || !IsValidInternationalNumber(number)) {
        return;
    }
    if (!IsSharpOrStar(number.front())) {
        number.insert(number.begin(), '+');
        return;
    }
    if (number.size() < 2) {
        return;
    }
    if (IsSharpOrStar(number[1]) && number.back() == '#') {
        number.push_back('+');
        return;
    }
    size_t scanIndex = 1;
    while (scanIndex < number.size() && ((number[scanIndex] >= '0' && number[scanIndex] <= '9') ||
        number[scanIndex] == '+')) {
        ++scanIndex;
    }
    if (scanIndex + 1 < number.size() && IsSharpOrStar(number[scanIndex])) {
        number.insert(number.begin() + static_cast<std::ptrdiff_t>(scanIndex + 1), '+');
    }
}
} // namespace

std::string DecodeBcdNumber(const uint8_t *bytes, size_t dataLength, int offset, int length,
    SimNumberAlphabet alphabet)
{
    if (bytes == nullptr || offset < 0 || length <= 0) {
        return "";
    }
    const size_t startOffset = static_cast<size_t>(offset);
    const size_t sliceLength = static_cast<size_t>(length);
    if (startOffset > dataLength || sliceLength > dataLength - startOffset) {
        return "";
    }
    const bool isInternational = (bytes[startOffset] == TON_INTERNATIONAL);
    std::string decodedNumber;
    DecodeBcdPayload(bytes + startOffset + 1, sliceLength - 1, decodedNumber, alphabet);
    if (isInternational) {
        ApplyInternationalPlusPrefix(decodedNumber);
    }
    return decodedNumber;
}

bool EncodeNumberToBcd(const std::string &number, std::vector<uint8_t> &bcdCodes, bool includeLength,
    SimNumberAlphabet alphabet)
{
    const bool hasPlus = (number.find('+') != std::string::npos);
    uint8_t encodedCharCount = static_cast<uint8_t>(number.size());
    if (hasPlus) {
        --encodedCharCount;
    }
    if (includeLength) {
        bcdCodes.push_back(encodedCharCount);
    }
    bcdCodes.push_back(hasPlus ? TON_INTERNATIONAL : TON_UNKNOWN);

    size_t nibbleCount = 0;
    for (char ch : number) {
        if (ch == '+') {
            continue;
        }
        uint8_t nibble = 0;
        if (!EncodeCharToBcdNibble(ch, nibble, alphabet)) {
            return false;
        }
        if (nibbleCount % BCD_NIBBLES_PER_BYTE == 1) {
            bcdCodes.back() |= static_cast<uint8_t>(nibble << BCD_HIGH_NIBBLE_SHIFT);
        } else {
            bcdCodes.push_back(nibble);
        }
        ++nibbleCount;
    }
    if (nibbleCount % BCD_NIBBLES_PER_BYTE == 1) {
        bcdCodes.back() |= BCD_HIGH_PADDING_NIBBLE;
    }
    return true;
}
} // namespace OHOS::Telephony::MultiSim
