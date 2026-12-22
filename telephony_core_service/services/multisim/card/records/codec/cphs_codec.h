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
 * Pure CPHS 7-bit operator-name decoder for the Card Records boundary.
 * The packed GSM name decoder shares the default alphabet and UTF-8 encoder.
 * The CPHS entry reads unpacked hexadecimal text.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_CPHS_CODEC_H
#define OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_CPHS_CODEC_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace OHOS::Telephony::MultiSim {
namespace CardNameText {
// Shared by the packed GSM 7-bit and unpacked CPHS name decoders.
inline constexpr std::size_t GSM7_DEFAULT_ALPHABET_SIZE = 128;
inline constexpr uint32_t UTF8_ONE_BYTE_LIMIT = 0x0080U;
inline constexpr uint32_t UTF8_TWO_BYTE_LIMIT = 0x0800U;

// GSM 03.38 default 7-bit alphabet mapped to BMP Unicode code points.
inline constexpr std::array<char16_t, GSM7_DEFAULT_ALPHABET_SIZE> GSM7_DEFAULT_TABLE = {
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
 * @brief Appends one Unicode scalar value to a UTF-8 name buffer.
 * @param[in] codePoint Unicode scalar value in [0, 0x10FFFF] excluding surrogates.
 * @param[in,out] utf8Output Destination UTF-8 string appended in place.
 */
inline void AppendCodePointAsUtf8(uint32_t codePoint, std::string &utf8Output)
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
} // namespace CardNameText

/**
 * @brief Decodes a CPHS unpacked 7-bit hexadecimal name field into UTF-8 text.
 *
 * Reads consecutive hexadecimal character pairs up to the first NUL terminator,
 * ignoring any trailing unpaired nibble. Decoding stops immediately at the
 * first 0xFF padding byte and skips decoded byte values outside the 128-entry
 * GSM 03.38 default alphabet without clearing pending escape state. A single
 * 0x1B escape selects the GSM 03.38 extension table for the next valid byte
 * (falling back to the default table if unmapped), while two consecutive 0x1B
 * bytes emit a space.
 *
 * @param[in] rawHex Unpacked hexadecimal text supplied by Card EF read paths.
 * @return UTF-8 operator name decoded before the first 0xFF padding byte, or
 *         an empty string when @p rawHex is empty or begins with 0xFF.
 * @note Pure stateless function; safe to call concurrently without shared state.
 */
std::string DecodeCphs7BitName(const std::string &rawHex);
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_CPHS_CODEC_H
