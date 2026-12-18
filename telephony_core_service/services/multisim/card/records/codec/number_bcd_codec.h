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
 * Pure BCD dialling-number encoder and decoder for the Card Records boundary.
 * Preserves Legacy ADN/Caller nibble alphabets, partial-prefix retention on
 * 0xFF or illegal nibbles, and international '+' placement rules.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_NUMBER_BCD_CODEC_H
#define OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_NUMBER_BCD_CODEC_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Selects the 0xA..0xE extension character table for SIM BCD numbers.
 *
 * `ADN` maps 0xA..0xE to `"*#,N;"` for dialling-number records; `CALLER` maps
 * 0xA..0xE to `"*#abc"` for caller-identification fields.
 */
enum class SimNumberAlphabet {
    ADN,
    CALLER,
};

/**
 * @brief Decodes a TON/NPI-prefixed SIM BCD number slice into a text string.
 *
 * Reads @p length bytes starting at @p offset inside @p bytes. The first byte
 * selects international `'+'` formatting when equal to 0x91. Remaining bytes
 * are unpacked low-nibble first, stopping at a trailing 0xF padding nibble or
 * any illegal nibble while retaining every character decoded before the stop.
 *
 * @param[in] bytes Raw record buffer; may be null, in which case empty string is returned.
 * @param[in] dataLength Total number of accessible bytes in @p bytes.
 * @param[in] offset Starting byte offset of the TON/NPI byte within @p bytes.
 * @param[in] length Number of bytes in the number slice including TON/NPI.
 * @param[in] alphabet Selects ADN or Caller extension mapping for nibbles 0xA..0xE.
 * @return Decoded number prefix, or empty string when bounds are invalid or no digits decode.
 * @note Pure stateless function; safe to call concurrently without shared state.
 */
std::string DecodeBcdNumber(const uint8_t *bytes, size_t dataLength, int offset, int length,
    SimNumberAlphabet alphabet = SimNumberAlphabet::ADN);

/**
 * @brief Encodes a dialling-number string into TON/NPI-prefixed SIM BCD bytes.
 *
 * Any `'+'` character in @p number sets the international TON/NPI byte (0x91)
 * and is omitted from the BCD nibble payload; otherwise TON/NPI is 0x81.
 * Nibbles are packed low-nibble first with 0xF padding on an odd nibble count.
 * On failure, already-appended prefix bytes remain in @p bcdCodes to match the
 * Legacy encoder contract.
 *
 * @param[in] number Input dialling number containing digits, optional `'+'`, and extension symbols.
 * @param[in,out] bcdCodes Destination byte vector appended with optional length, TON/NPI, and BCD octets.
 * @param[in] includeLength When true, prepends a 1-byte character count (decremented by 1 if `'+'` appears).
 * @param[in] alphabet Selects ADN or Caller extension mapping for symbols beyond `'0'`..`'9'`.
 * @return `true` when all characters encode cleanly, or `false` upon encountering an unmapped character.
 * @note Pure stateless function; safe to call concurrently without shared state.
 */
bool EncodeNumberToBcd(const std::string &number, std::vector<uint8_t> &bcdCodes, bool includeLength = false,
    SimNumberAlphabet alphabet = SimNumberAlphabet::ADN);
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_NUMBER_BCD_CODEC_H
