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
#include <cstddef>

#include "card/records/codec/cphs_codec.h"

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr size_t BITS_PER_BYTE = 8;
constexpr size_t BITS_PER_GSM7_CHAR = 7;
constexpr uint8_t SPARE_BITS_MASK = 0x0F;
constexpr uint8_t SPARE_SEVEN_BITS = 7;
constexpr uint8_t UCS2_DIRECT_PREFIX = 0x80;
constexpr uint8_t UCS2_BASE_81_PREFIX = 0x81;
constexpr uint8_t UCS2_BASE_82_PREFIX = 0x82;
constexpr size_t UCS2_DIRECT_MIN_BYTES = 3;
constexpr size_t UCS2_COUNTED_PREFIX_BYTES = 2;
constexpr size_t UCS2_81_HEADER_BYTES = 3;
constexpr size_t UCS2_82_HEADER_BYTES = 4;
constexpr uint8_t UCS2_HIGH_BIT_MASK = 0x80;
constexpr uint8_t UCS2_LOW_SEVEN_BITS = 0x7F;
constexpr char16_t UCS2_PADDING_CODE_UNIT = u'\uFFFF';
constexpr char16_t LEGACY_EMPTY_COMPRESSED_UCS2_CODE_UNIT = u'\uFF00';
constexpr char16_t UTF16_HIGH_SURROGATE_START = 0xD800;
constexpr char16_t UTF16_HIGH_SURROGATE_END = 0xDBFF;
constexpr char16_t UTF16_LOW_SURROGATE_START = 0xDC00;
constexpr char16_t UTF16_LOW_SURROGATE_END = 0xDFFF;
constexpr char HEX_DIGITS[] = "0123456789ABCDEF";

/**
 * @brief Converts a UTF-16 name into UTF-8.
 *
 * A valid surrogate pair encodes a supplementary Unicode scalar value.
 * An unpaired surrogate invalidates the complete name.
 *
 * @param[in] utf16Text Input UTF-16 code-unit sequence.
 * @return The name in UTF-8, or an empty string if UTF-16 is ill-formed.
 */
std::string EncodeUtf16ToUtf8(const std::u16string &utf16Text)
{
    std::string utf8Output;
    utf8Output.reserve(utf16Text.size());
    for (size_t index = 0; index < utf16Text.size(); ++index) {
        const char16_t unit = utf16Text[index];
        if (unit >= UTF16_HIGH_SURROGATE_START && unit <= UTF16_HIGH_SURROGATE_END) {
            if (index + 1 >= utf16Text.size()) {
                return "";
            }
            const char16_t low = utf16Text[index + 1];
            if (low < UTF16_LOW_SURROGATE_START || low > UTF16_LOW_SURROGATE_END) {
                return "";
            }
            const uint32_t scalar = 0x10000U +
                ((static_cast<uint32_t>(unit - UTF16_HIGH_SURROGATE_START) << 10U) |
                    static_cast<uint32_t>(low - UTF16_LOW_SURROGATE_START));
            CardNameText::AppendCodePointAsUtf8(scalar, utf8Output);
            ++index;
            continue;
        }
        if (unit >= UTF16_LOW_SURROGATE_START && unit <= UTF16_LOW_SURROGATE_END) {
            return "";
        }
        CardNameText::AppendCodePointAsUtf8(static_cast<uint32_t>(unit), utf8Output);
    }
    return utf8Output;
}

/**
 * @brief Converts raw bytes to uppercase hexadecimal text for CPHS fallback decoding.
 * @param[in] bytes Source byte buffer.
 * @param[in] totalLength Number of bytes to format.
 * @return Uppercase hexadecimal string of length `2 * totalLength`.
 */
std::string FormatBytesAsUpperHex(const uint8_t *bytes, size_t totalLength)
{
    std::string hex;
    hex.reserve(totalLength * 2U);
    for (size_t index = 0; index < totalLength; ++index) {
        hex.push_back(HEX_DIGITS[(bytes[index] >> 4U) & 0x0FU]);
        hex.push_back(HEX_DIGITS[bytes[index] & 0x0FU]);
    }
    return hex;
}

/**
 * @brief Decodes a 0x80 big-endian UCS2 field, stopping at the first U+0000 code unit.
 *
 * Matches Legacy SIMUtils by reading `(totalLength - 1) / 2` big-endian code
 * units from `bytes + 1`.
 *
 * @param[in] bytes Raw EF alpha-identifier bytes.
 * @param[in] totalLength Total accessible length of @p bytes.
 * @pre @p bytes contains the prefix byte and at least one complete code unit.
 * @return UTF-16 prefix decoded before U+0000.
 */
std::u16string DecodeDirectUcs2(const uint8_t *bytes, size_t totalLength)
{
    const size_t codeUnitCount = (totalLength - 1U) / 2U;
    std::u16string result;
    result.reserve(codeUnitCount);
    for (size_t index = 0; index < codeUnitCount; ++index) {
        const uint8_t high = bytes[1U + index * 2U];
        const uint8_t low = bytes[2U + index * 2U];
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
 * @param[in] totalLength Total accessible length of @p bytes.
 * @param[in] startOffset Byte offset of the 0x81 prefix byte.
 * @return UTF-16 prefix decoded before U+0000.
 */
std::u16string DecodeHalfPageUcs2(const uint8_t *bytes, size_t totalLength, size_t startOffset)
{
    if (startOffset >= totalLength || totalLength - startOffset <= UCS2_81_HEADER_BYTES) {
        return u"";
    }
    const size_t declaredCount = static_cast<size_t>(bytes[startOffset + 1U]);
    const size_t remainingAfterOffset = totalLength - startOffset - UCS2_81_HEADER_BYTES;
    const size_t limit = std::min(declaredCount, remainingAfterOffset);
    if (limit == 0U) {
        return u"";
    }
    const uint32_t base = static_cast<uint32_t>(bytes[startOffset + 2U]) << 7U;
    std::u16string result;
    result.reserve(limit);
    for (size_t index = 0; index < limit; ++index) {
        const uint8_t raw = bytes[startOffset + UCS2_81_HEADER_BYTES + index];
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
 * @param[in] totalLength Total accessible length of @p bytes.
 * @param[in] startOffset Byte offset of the 0x82 prefix byte.
 * @return UTF-16 prefix decoded before U+0000.
 */
std::u16string DecodeWideBaseUcs2(const uint8_t *bytes, size_t totalLength, size_t startOffset)
{
    if (startOffset >= totalLength || totalLength - startOffset <= UCS2_82_HEADER_BYTES) {
        return u"";
    }
    const size_t declaredCount = static_cast<size_t>(bytes[startOffset + 1U]);
    const size_t remainingAfterOffset = totalLength - startOffset - UCS2_82_HEADER_BYTES;
    const size_t limit = std::min(declaredCount, remainingAfterOffset);
    if (limit == 0U) {
        return u"";
    }
    const uint32_t base = (static_cast<uint32_t>(bytes[startOffset + 2U]) << 8U) |
        static_cast<uint32_t>(bytes[startOffset + 3U]);
    std::u16string result;
    result.reserve(limit);
    for (size_t index = 0; index < limit; ++index) {
        const uint8_t raw = bytes[startOffset + UCS2_82_HEADER_BYTES + index];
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
    // Compute floor(8 * totalBytes / 7) as totalBytes + totalBytes / 7 without overflow.
    const size_t totalBytes = static_cast<size_t>(byteLength);
    const size_t septetCount = totalBytes + (totalBytes / BITS_PER_GSM7_CHAR);
    std::u16string decoded;
    decoded.reserve(septetCount);
    size_t byteIndex = 0;
    size_t bitsLeft = BITS_PER_BYTE;
    for (size_t septet = 0; septet < septetCount; ++septet) {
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
            const uint8_t highPart = static_cast<uint8_t>((bytes[byteIndex + 1U] & highMask) << bitsLeft);
            gsmValue = static_cast<uint8_t>(lowPart | highPart);
            bitsLeft = BITS_PER_BYTE - (BITS_PER_GSM7_CHAR - bitsLeft);
            ++byteIndex;
        }
        if (gsmValue < CardNameText::GSM7_DEFAULT_ALPHABET_SIZE) {
            decoded.push_back(CardNameText::GSM7_DEFAULT_TABLE[gsmValue]);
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
    return TryDecodeUcsOrCphsNameField(bytes, offset, length).value_or("");
}

std::optional<std::string> TryDecodeUcsOrCphsNameField(const uint8_t *bytes, int offset, int length)
{
    if (bytes == nullptr || offset < 0 || length <= 0 || offset >= length) {
        return std::nullopt;
    }
    const size_t startOffset = static_cast<size_t>(offset);
    const size_t totalLength = static_cast<size_t>(length);
    const uint8_t prefix = bytes[startOffset];
    const size_t remaining = totalLength - startOffset;
    // Reject truncated fields whose name is unknown before CPHS can reinterpret their bytes.
    if ((prefix == UCS2_DIRECT_PREFIX && totalLength < UCS2_DIRECT_MIN_BYTES) ||
        (prefix == UCS2_BASE_82_PREFIX && startOffset != 0U && remaining < UCS2_82_HEADER_BYTES)) {
        return std::nullopt;
    }
    // Legacy sized its conversion buffer from the whole slice, then read from the prefix offset.
    // A counted prefix with no payload left leaves the first code unit of that buffer at U+FF00.
    // Only 0x82 needs its base bytes for that result. 0x81 reads its base together with the payload.
    const bool isHalfPageWithoutPayload = prefix == UCS2_BASE_81_PREFIX && totalLength > UCS2_81_HEADER_BYTES &&
        remaining >= UCS2_COUNTED_PREFIX_BYTES && remaining <= UCS2_81_HEADER_BYTES;
    const bool isWideBaseWithoutPayload = prefix == UCS2_BASE_82_PREFIX && totalLength > UCS2_82_HEADER_BYTES &&
        remaining == UCS2_82_HEADER_BYTES;
    if ((isHalfPageWithoutPayload || isWideBaseWithoutPayload) && bytes[startOffset + 1U] != 0) {
        return EncodeUtf16ToUtf8(std::u16string(1U, LEGACY_EMPTY_COMPRESSED_UCS2_CODE_UNIT));
    }
    std::u16string ucsText;
    if (prefix == UCS2_DIRECT_PREFIX) {
        ucsText = DecodeDirectUcs2(bytes, totalLength);
    } else if (totalLength >= UCS2_81_HEADER_BYTES && prefix == UCS2_BASE_81_PREFIX) {
        ucsText = DecodeHalfPageUcs2(bytes, totalLength, startOffset);
    } else if (totalLength >= UCS2_82_HEADER_BYTES && prefix == UCS2_BASE_82_PREFIX) {
        ucsText = DecodeWideBaseUcs2(bytes, totalLength, startOffset);
    }
    if (!ucsText.empty()) {
        // Trim trailing U+FFFF padding; all-padding UCS still returns empty without CPHS fallback.
        while (!ucsText.empty() && ucsText.back() == UCS2_PADDING_CODE_UNIT) {
            ucsText.pop_back();
        }
        auto encoded = EncodeUtf16ToUtf8(ucsText);
        if (!ucsText.empty() && encoded.empty()) {
            return std::nullopt;
        }
        return encoded;
    }
    // Fall back to CPHS over the full byte array when UCS prefix is absent or yields empty text.
    return DecodeCphs7BitName(FormatBytesAsUpperHex(bytes, totalLength));
}
} // namespace OHOS::Telephony::MultiSim
