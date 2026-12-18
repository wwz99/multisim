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

#include "card/records/codec/gsm_ucs_name_codec.h"

#include <algorithm>
#include <array>
#include <cstddef>

#include "card/records/codec/cphs_codec.h"

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr int BITS_PER_BYTE = 8;
constexpr int BITS_PER_GSM7_CHAR = 7;
constexpr uint8_t SPARE_BITS_MASK = 0x0F;
constexpr uint8_t SPARE_SEVEN_BITS = 7;
constexpr size_t GSM7_ALPHABET_SIZE = 128;
constexpr uint8_t UCS2_DIRECT_PREFIX = 0x80;
constexpr uint8_t UCS2_BASE_81_PREFIX = 0x81;
constexpr uint8_t UCS2_BASE_82_PREFIX = 0x82;
constexpr int UCS2_81_HEADER_BYTES = 3;
constexpr int UCS2_82_HEADER_BYTES = 4;
constexpr uint8_t UCS2_HIGH_BIT_MASK = 0x80;
constexpr uint8_t UCS2_LOW_SEVEN_BITS = 0x7F;
constexpr char16_t UCS2_PADDING_CODE_UNIT = u'\uFFFF';
constexpr char16_t UTF8_ONE_BYTE_LIMIT = 0x0080;
constexpr char16_t UTF8_TWO_BYTE_LIMIT = 0x0800;
constexpr char16_t UTF16_HIGH_SURROGATE_START = 0xD800;
constexpr char16_t UTF16_HIGH_SURROGATE_END = 0xDBFF;
constexpr char16_t UTF16_LOW_SURROGATE_START = 0xDC00;
constexpr char16_t UTF16_LOW_SURROGATE_END = 0xDFFF;
constexpr char HEX_DIGITS[] = "0123456789ABCDEF";

// GSM 03.38 default 7-bit alphabet mapped to BMP Unicode code points.
constexpr std::array<char16_t, GSM7_ALPHABET_SIZE> GSM7_DEFAULT_TABLE = {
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
 * @brief Appends one Unicode scalar value to a UTF-8 output buffer without throwing.
 * @param[in] codePoint Unicode scalar value in [0, 0x10FFFF].
 * @param[in,out] utf8Output Destination UTF-8 string appended in place.
 */
void AppendCodePointAsUtf8(uint32_t codePoint, std::string &utf8Output)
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
    if (codePoint <= 0xFFFFU) {
        utf8Output.push_back(static_cast<char>(0xE0U | (codePoint >> 12U)));
        utf8Output.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
        utf8Output.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        return;
    }
    utf8Output.push_back(static_cast<char>(0xF0U | (codePoint >> 18U)));
    utf8Output.push_back(static_cast<char>(0x80U | ((codePoint >> 12U) & 0x3FU)));
    utf8Output.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
    utf8Output.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
}

/**
 * @brief Converts a UTF-16 string into UTF-8 without relying on throwing standard converters.
 * @param[in] utf16Text Input UTF-16 sequence.
 * @return Encoded UTF-8 text.
 */
std::string EncodeUtf16ToUtf8(const std::u16string &utf16Text)
{
    std::string utf8Output;
    utf8Output.reserve(utf16Text.size());
    for (size_t index = 0; index < utf16Text.size(); ++index) {
        const char16_t unit = utf16Text[index];
        if (unit >= UTF16_HIGH_SURROGATE_START && unit <= UTF16_HIGH_SURROGATE_END &&
            index + 1 < utf16Text.size()) {
            const char16_t low = utf16Text[index + 1];
            if (low >= UTF16_LOW_SURROGATE_START && low <= UTF16_LOW_SURROGATE_END) {
                const uint32_t scalar = 0x10000U +
                    ((static_cast<uint32_t>(unit - UTF16_HIGH_SURROGATE_START) << 10U) |
                        static_cast<uint32_t>(low - UTF16_LOW_SURROGATE_START));
                AppendCodePointAsUtf8(scalar, utf8Output);
                ++index;
                continue;
            }
        }
        AppendCodePointAsUtf8(static_cast<uint32_t>(unit), utf8Output);
    }
    return utf8Output;
}

/**
 * @brief Converts raw bytes to uppercase hexadecimal text for CPHS fallback decoding.
 * @param[in] bytes Source byte buffer.
 * @param[in] length Number of bytes to format.
 * @return Uppercase hexadecimal string of length `2 * length`.
 */
std::string FormatBytesAsUpperHex(const uint8_t *bytes, int length)
{
    std::string hex;
    hex.reserve(static_cast<size_t>(length) * 2U);
    for (int index = 0; index < length; ++index) {
        hex.push_back(HEX_DIGITS[(bytes[index] >> 4U) & 0x0FU]);
        hex.push_back(HEX_DIGITS[bytes[index] & 0x0FU]);
    }
    return hex;
}

/**
 * @brief Decodes a 0x80 big-endian UCS2 field, stopping at the first U+0000 code unit.
 *
 * Matches Legacy SIMUtils by reading `(length - 1) / 2` big-endian code units from `bytes + 1`
 * and returning an empty string safely when fewer than two payload bytes follow.
 *
 * @param[in] bytes Raw EF alpha-identifier bytes.
 * @param[in] length Total accessible length of @p bytes.
 * @return UTF-16 prefix decoded before U+0000.
 */
std::u16string DecodeDirectUcs2(const uint8_t *bytes, int length)
{
    const int codeUnitCount = (length - 1) / 2;
    if (codeUnitCount <= 0) {
        return u"";
    }
    std::u16string result;
    result.reserve(static_cast<size_t>(codeUnitCount));
    for (int index = 0; index < codeUnitCount; ++index) {
        const uint8_t high = bytes[1 + index * 2];
        const uint8_t low = bytes[2 + index * 2];
        const char16_t unit = static_cast<char16_t>((static_cast<uint16_t>(high) << 8U) | low);
        // Legacy constructs u16string from a C-style char16_t pointer, truncating at U+0000.
        if (unit == u'\0') {
            break;
        }
        result.push_back(unit);
    }
    return result;
}

/**
 * @brief Decodes a 0x81 half-page compressed UCS2 field, stopping at the first U+0000 code unit.
 * @param[in] bytes Raw EF alpha-identifier bytes.
 * @param[in] length Total accessible length of @p bytes.
 * @param[in] offset Byte offset of the 0x81 prefix byte.
 * @return UTF-16 prefix decoded before U+0000.
 */
std::u16string DecodeHalfPageUcs2(const uint8_t *bytes, int length, int offset)
{
    if (length <= offset + 2) {
        return u"";
    }
    const int declaredCount = static_cast<int>(bytes[offset + 1]);
    const int maxCount = std::min(declaredCount, length - UCS2_81_HEADER_BYTES);
    if (maxCount <= 0) {
        return u"";
    }
    const uint16_t base = static_cast<uint16_t>(static_cast<uint16_t>(bytes[offset + 2]) << 7U);
    std::u16string result;
    result.reserve(static_cast<size_t>(maxCount));
    for (int index = 0; index < maxCount && offset + UCS2_81_HEADER_BYTES + index < length; ++index) {
        const uint8_t raw = bytes[offset + UCS2_81_HEADER_BYTES + index];
        const uint16_t codeUnit = ((raw & UCS2_HIGH_BIT_MASK) != 0) ?
            static_cast<uint16_t>(base + (raw & UCS2_LOW_SEVEN_BITS)) :
            static_cast<uint16_t>(raw & UCS2_LOW_SEVEN_BITS);
        if (codeUnit == 0) {
            break;
        }
        result.push_back(static_cast<char16_t>(codeUnit));
    }
    return result;
}

/**
 * @brief Decodes a 0x82 full-base compressed UCS2 field, stopping at the first U+0000 code unit.
 * @param[in] bytes Raw EF alpha-identifier bytes.
 * @param[in] length Total accessible length of @p bytes.
 * @param[in] offset Byte offset of the 0x82 prefix byte.
 * @return UTF-16 prefix decoded before U+0000.
 */
std::u16string DecodeWideBaseUcs2(const uint8_t *bytes, int length, int offset)
{
    if (length <= offset + 3) {
        return u"";
    }
    const int declaredCount = static_cast<int>(bytes[offset + 1]);
    const int maxCount = std::min(declaredCount, length - UCS2_82_HEADER_BYTES);
    if (maxCount <= 0) {
        return u"";
    }
    const uint16_t base = static_cast<uint16_t>(
        (static_cast<uint16_t>(bytes[offset + 2]) << 8U) + bytes[offset + 3]);
    std::u16string result;
    result.reserve(static_cast<size_t>(maxCount));
    for (int index = 0; index < maxCount && offset + UCS2_82_HEADER_BYTES + index < length; ++index) {
        const uint8_t raw = bytes[offset + UCS2_82_HEADER_BYTES + index];
        const uint16_t codeUnit = ((raw & UCS2_HIGH_BIT_MASK) != 0) ?
            static_cast<uint16_t>(base + (raw & UCS2_LOW_SEVEN_BITS)) :
            static_cast<uint16_t>(raw);
        if (codeUnit == 0) {
            break;
        }
        result.push_back(static_cast<char16_t>(codeUnit));
    }
    return result;
}
} // namespace

std::string DecodeGsm7BitName(const uint8_t *bytes, int byteLength, uint8_t codingState)
{
    if (bytes == nullptr || byteLength <= 0) {
        return "";
    }
    const int septetCount = (byteLength * BITS_PER_BYTE) / BITS_PER_GSM7_CHAR;
    std::u16string decoded;
    decoded.reserve(static_cast<size_t>(septetCount));
    int byteIndex = 0;
    int bitsLeft = BITS_PER_BYTE;
    for (int septet = 0; septet < septetCount; ++septet) {
        uint8_t gsmValue = 0;
        if (bitsLeft == BITS_PER_BYTE) {
            gsmValue = static_cast<uint8_t>(bytes[byteIndex] & 0x7FU);
            bitsLeft -= BITS_PER_GSM7_CHAR;
        } else if (bitsLeft == BITS_PER_GSM7_CHAR) {
            gsmValue = static_cast<uint8_t>(bytes[byteIndex] >> (BITS_PER_BYTE - bitsLeft));
            bitsLeft = BITS_PER_BYTE;
            ++byteIndex;
        } else {
            const uint8_t lowPart = static_cast<uint8_t>(bytes[byteIndex] >> (BITS_PER_BYTE - bitsLeft));
            const uint8_t highMask = static_cast<uint8_t>((1U << (BITS_PER_GSM7_CHAR - bitsLeft)) - 1U);
            const uint8_t highPart = static_cast<uint8_t>((bytes[byteIndex + 1] & highMask) << bitsLeft);
            gsmValue = static_cast<uint8_t>(lowPart | highPart);
            bitsLeft = BITS_PER_BYTE - (BITS_PER_GSM7_CHAR - bitsLeft);
            ++byteIndex;
        }
        if (gsmValue < GSM7_ALPHABET_SIZE) {
            decoded.push_back(GSM7_DEFAULT_TABLE[gsmValue]);
        }
    }
    // TS 24.008 spare-bits count of 7 indicates the final septet is padding.
    if ((codingState & SPARE_BITS_MASK) == SPARE_SEVEN_BITS && !decoded.empty()) {
        decoded.pop_back();
    }
    return EncodeUtf16ToUtf8(decoded);
}

std::string DecodeUcsOrCphsNameField(const uint8_t *bytes, int offset, int length)
{
    if (bytes == nullptr || offset < 0 || offset >= length) {
        return "";
    }
    std::u16string ucsText;
    const uint8_t prefix = bytes[offset];
    if (prefix == UCS2_DIRECT_PREFIX) {
        ucsText = DecodeDirectUcs2(bytes, length);
    } else if (length >= UCS2_81_HEADER_BYTES && prefix == UCS2_BASE_81_PREFIX) {
        ucsText = DecodeHalfPageUcs2(bytes, length, offset);
    } else if (length >= UCS2_82_HEADER_BYTES && prefix == UCS2_BASE_82_PREFIX) {
        ucsText = DecodeWideBaseUcs2(bytes, length, offset);
    }
    if (!ucsText.empty()) {
        // Trim trailing U+FFFF padding; all-padding UCS still returns empty without CPHS fallback.
        while (!ucsText.empty() && ucsText.back() == UCS2_PADDING_CODE_UNIT) {
            ucsText.pop_back();
        }
        return EncodeUtf16ToUtf8(ucsText);
    }
    // Fall back to CPHS over the full byte array when UCS prefix is absent or yields empty text.
    return DecodeCphs7BitName(FormatBytesAsUpperHex(bytes, length));
}
} // namespace OHOS::Telephony::MultiSim
