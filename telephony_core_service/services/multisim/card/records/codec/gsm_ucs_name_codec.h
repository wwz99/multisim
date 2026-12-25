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
 * Pure packed GSM 7-bit and UCS2/CPHS dialling-name decoders for the Card
 * Records boundary. Preserves Legacy coding-scheme dispatch (0x80, 0x81, 0x82
 * and CPHS fallback), embedded U+0000 termination, and trailing U+FFFF trimming.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_GSM_UCS_NAME_CODEC_H
#define OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_GSM_UCS_NAME_CODEC_H

#include <cstdint>
#include <optional>
#include <string>

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Decodes a packed GSM 7-bit network-name payload into UTF-8 text.
 *
 * Expands `(byteLength * 8) / 7` septets using the GSM 03.38 default alphabet
 * and drops the trailing character when the low 4 bits of @p codingState equal 7
 * (7 spare bits per 3GPP TS 24.008).
 *
 * @param[in] bytes Packed GSM 7-bit byte buffer; may be null when @p byteLength <= 0.
 * @param[in] byteLength Number of accessible bytes in @p bytes.
 * @param[in] codingState Coding-scheme byte whose low nibble gives the spare bit count.
 * @return Decoded UTF-8 network name, or empty string when @p bytes is null or @p byteLength <= 0.
 * @note Pure stateless function; safe to call concurrently without shared state.
 */
std::string DecodeGsm7BitName(const uint8_t *bytes, int byteLength, uint8_t codingState);

/**
 * @brief Decodes a SIM dialling-number or SPN alpha-identifier field into UTF-8 text.
 *
 * Inspects `bytes[offset]` for UCS2 coding prefixes:
 * - `0x80`: big-endian UTF-16 code units starting at `bytes + 1`;
 * - `0x81` (`length >= 3`): 1-byte half-page base (`bytes[offset + 2] << 7`);
 * - `0x82` (`length >= 4`): 2-byte big-endian base (`bytes[offset + 2..3]`).
 *
 * UCS decoding terminates at the first embedded U+0000 code unit and strips
 * trailing U+FFFF padding from non-empty UCS results. Valid UTF-16 surrogate
 * pairs encode to 4-byte UTF-8. An unpaired surrogate, a `0x80` field shorter
 * than three bytes, or a `0x82` prefix at a nonzero offset with fewer than
 * four bytes remaining produces an empty name without CPHS fallback.
 * A complete `0x81` or `0x82` header at a nonzero offset with a positive
 * declared count and no payload preserves the Legacy U+FF00 result without
 * reading beyond the field. The same result applies to a `0x81` prefix whose
 * base byte is also missing, provided @p length is at least four bytes.
 * For other inputs, an empty initial UCS result falls back to
 * `DecodeCphs7BitName` over the entire `[0, length)` byte slice.
 *
 * @param[in] bytes Raw EF alpha-identifier bytes; may be null.
 * @param[in] offset Starting byte offset of the coding-prefix check within @p bytes.
 * @param[in] length Total accessible length of @p bytes.
 * @return Decoded UTF-8 name, or an empty string for invalid bounds, the malformed UCS cases above,
 * or a field that decodes to no name.
 * @note Pure stateless function; safe to call concurrently without shared state.
 * @see DecodeCphs7BitName
 */
std::string DecodeUcsOrCphsNameField(const uint8_t *bytes, int offset, int length);

/**
 * @brief Decodes an alpha identifier while distinguishing an invalid field from a valid empty name.
 * @return The decoded name, or no value when the input range or UCS sequence is invalid.
 */
std::optional<std::string> TryDecodeUcsOrCphsNameField(const uint8_t *bytes, int offset, int length);
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_GSM_UCS_NAME_CODEC_H
