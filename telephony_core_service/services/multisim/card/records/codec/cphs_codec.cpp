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

#include <array>
#include <cstddef>
#include <cstdint>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr size_t HEX_PAIR_LENGTH = 2;
constexpr unsigned int HIGH_NIBBLE_SHIFT = 4;
constexpr unsigned int HEX_LETTER_OFFSET = 10;
constexpr unsigned int CPHS_ESCAPE_BYTE = 0x1B;
constexpr unsigned int CPHS_PADDING_BYTE = 0xFF;
constexpr size_t GSM7_DEFAULT_ALPHABET_SIZE = 128;
constexpr char16_t UTF8_ONE_BYTE_LIMIT = 0x0080;
constexpr char16_t UTF8_TWO_BYTE_LIMIT = 0x0800;

// GSM 03.38 default 7-bit alphabet mapped to BMP Unicode code points.
constexpr std::array<char16_t, GSM7_DEFAULT_ALPHABET_SIZE> GSM7_DEFAULT_TABLE = {
    u'@', u'\u00A3', u'$', u'\u00A5', u'\u00E8', u'\u00E9', u'\u00F9', u'\u00EC', u'\u00F2', u'\u00C7',
    u'\n', u'\u00D8', u'\u00F8', u'\r', u'\u00C5', u'\u00E5', u'\u0394', u'_', u'\u03A6', u'\u0393',
    u'\u039B', u'\u03A9', u'\u03A0', u'\u03A8', u'\u03A3', u'\u0398', u'\u039E', u'\uFFFF', u'\u00C6', u'\u00E6',
    u'\u00DF', u'\u00C9', u' ', u'!', u'"', u'#', u'\u00A4', u'%', u'&', u'\'',
    u'(', u')', u'*', u'+', u',', u'-', u'.', u'/', u'0', u'1',
    u'2', u'3', u'4', u'5', u'6', u'7', u'8', u'9', u':', u';',
    u'<', u'=', u'>', u'?', u'\u00A1', u'A', u'B', u'C', u'D', u'E',
    u'F', u'G', u'H', u'I', u'J', u'K', u'L', u'M', u'N', u'O',
    u'P', u'Q', u'R', u'S', u'T', u'U', u'V', u'W', u'X', u'Y',
    u'Z', u'\u00C4', u'\u00D6', u'\u00D1', u'\u00DC', u'\u00A7', u'\u00BF', u'a', u'b', u'c',
    u'd', u'e', u'f', u'g', u'h', u'i', u'j', u'k', u'l', u'm',
    u'n', u'o', u'p', u'q', u'r', u's', u't', u'u', u'v', u'w',
    u'x', u'y', u'z', u'\u00E4', u'\u00F6', u'\u00F1', u'\u00FC', u'\u00E0',
};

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
    char16_t decoded = GSM7_DEFAULT_TABLE[gsmValue];
    if (isEscapeActive) {
        const char16_t extended = LookupGsm7ExtensionCodePoint(gsmValue);
        if (extended != u'\0') {
            decoded = extended;
        }
        isEscapeActive = false;
    }
    return decoded;
}

/**
 * @brief Appends one BMP Unicode code point to a UTF-8 output buffer.
 * @param[in] codePoint BMP code point produced by the GSM 03.38 tables.
 * @param[in,out] utf8Output Destination UTF-8 string appended in place.
 */
void AppendBmpCodePointAsUtf8(char16_t codePoint, std::string &utf8Output)
{
    if (codePoint < UTF8_ONE_BYTE_LIMIT) {
        utf8Output.push_back(static_cast<char>(codePoint));
        return;
    }
    if (codePoint < UTF8_TWO_BYTE_LIMIT) {
        utf8Output.push_back(static_cast<char>(0xC0U | (codePoint >> 6U)));
        utf8Output.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        return;
    }
    utf8Output.push_back(static_cast<char>(0xE0U | (codePoint >> 12U)));
    utf8Output.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
    utf8Output.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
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
        if (gsmValue >= GSM7_DEFAULT_ALPHABET_SIZE) {
            continue;
        }
        const char16_t codePoint = DecodeCphs7BitCodePoint(gsmValue, isEscapeActive);
        if (codePoint != u'\0') {
            AppendBmpCodePointAsUtf8(codePoint, decodedUtf8);
        }
    }
    return decodedUtf8;
}
} // namespace OHOS::Telephony::MultiSim
