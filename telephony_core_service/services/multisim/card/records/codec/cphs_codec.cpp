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

#include "card/records/codec/cphs_codec.h"

#include <cstddef>
#include <cstdint>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr size_t HEX_PAIR_LENGTH = 2;
constexpr unsigned int HIGH_NIBBLE_SHIFT = 4;
constexpr unsigned int HEX_LETTER_OFFSET = 10;
constexpr unsigned int CPHS_ESCAPE_BYTE = 0x1B;
constexpr unsigned int CPHS_PADDING_BYTE = 0xFF;

/**
 * @brief Parses one hexadecimal character into its 4-bit nibble value.
 * @param[in] hexDigit Single character from the unpacked hexadecimal stream.
 * @return Nibble value in [0, 15], or 0 for characters outside hexadecimal digits.
 */
unsigned int DecodeHexNibble(char hexDigit)
{
    if (hexDigit >= '0' && hexDigit <= '9') {
        return static_cast<unsigned int>(hexDigit - '0');
    }
    if (hexDigit >= 'A' && hexDigit <= 'F') {
        return static_cast<unsigned int>(hexDigit - 'A') + HEX_LETTER_OFFSET;
    }
    if (hexDigit >= 'a' && hexDigit <= 'f') {
        return static_cast<unsigned int>(hexDigit - 'a') + HEX_LETTER_OFFSET;
    }
    return 0;
}

/**
 * @brief Looks up a GSM 03.38 extension code point following an escape byte.
 * @param[in] gsmValue Validated 7-bit byte value in [0, 127].
 * @return Extension BMP code point when mapped, or 0 when unmapped.
 */
char16_t LookupGsm7ExtensionCodePoint(unsigned int gsmValue)
{
    switch (gsmValue) {
        case 0x0A:
            return u'\u000C';
        case 0x14:
            return u'^';
        case 0x28:
            return u'{';
        case 0x29:
            return u'}';
        case 0x2F:
            return u'\\';
        case 0x3C:
            return u'[';
        case 0x3D:
            return u'~';
        case 0x3E:
            return u']';
        case 0x40:
            return u'|';
        case 0x65:
            return u'\u20AC';
        default:
            return u'\0';
    }
}

/**
 * @brief Decodes one GSM 7-bit code value while updating the escape flag.
 *
 * Follows 3GPP TS 23.038 Table 6.2.1 Note 1: a first 0x1B enters escape mode
 * without emitting a character, a second consecutive 0x1B emits a space, and an
 * unmapped escaped value falls back to the default alphabet entry.
 *
 * @param[in] gsmValue Validated 7-bit byte value in [0, 127].
 * @param[in,out] isEscapeActive Tracks whether the previous valid byte was 0x1B.
 * @return Decoded BMP code point, or U+0000 when entering escape mode.
 */
char16_t DecodeCphs7BitCodePoint(unsigned int gsmValue, bool &isEscapeActive)
{
    if (gsmValue == CPHS_ESCAPE_BYTE) {
        if (!isEscapeActive) {
            isEscapeActive = true;
            return u'\0';
        }
        isEscapeActive = false;
        return u' ';
    }
    char16_t decoded = CardNameText::GSM7_DEFAULT_TABLE[gsmValue];
    if (isEscapeActive) {
        const char16_t extended = LookupGsm7ExtensionCodePoint(gsmValue);
        if (extended != u'\0') {
            decoded = extended;
        }
        isEscapeActive = false;
    }
    return decoded;
}

} // namespace

std::string DecodeCphs7BitName(const std::string &rawHex)
{
    if (rawHex.empty()) {
        return "";
    }
    // Preserve C-string termination semantics for embedded NUL bytes.
    const char *hexBytes = rawHex.c_str();
    const size_t hexLength = std::char_traits<char>::length(hexBytes);
    std::string decodedUtf8;
    bool isEscapeActive = false;
    for (size_t index = 0; index + 1 < hexLength; index += HEX_PAIR_LENGTH) {
        const unsigned int highNibble = DecodeHexNibble(hexBytes[index]);
        const unsigned int lowNibble = DecodeHexNibble(hexBytes[index + 1]);
        const unsigned int gsmValue = (highNibble << HIGH_NIBBLE_SHIFT) | lowNibble;
        // Stop at the first 0xFF padding byte per TS 23.038 CPHS convention.
        if (gsmValue == CPHS_PADDING_BYTE) {
            break;
        }
        // Values in [0x80, 0xFE] are ignored without resetting escape state.
        if (gsmValue >= CardNameText::GSM7_DEFAULT_ALPHABET_SIZE) {
            continue;
        }
        const char16_t codePoint = DecodeCphs7BitCodePoint(gsmValue, isEscapeActive);
        if (codePoint != u'\0') {
            CardNameText::AppendCodePointAsUtf8(codePoint, decodedUtf8);
        }
    }
    return decodedUtf8;
}
} // namespace OHOS::Telephony::MultiSim
