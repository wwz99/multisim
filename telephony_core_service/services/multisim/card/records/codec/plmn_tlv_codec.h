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
 * Pure BCD PLMN decoder and SIM TLV cursor for the Card Records boundary.
 * Operates solely on caller-supplied buffers without touching Legacy utilities,
 * shared utils/codec ASN.1 ownership, Account state, or device resources.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_PLMN_TLV_CODEC_H
#define OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_PLMN_TLV_CODEC_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Decodes one 3-byte (6-hex-character) BCD PLMN entry into an MCC+MNC string.
 *
 * Reads six hexadecimal characters starting at @p offset in nibble order
 * (MCC2, MCC1, MNC3, MCC3, MNC2, MNC1). Returns an empty string when @p offset
 * is negative, fewer than six characters remain at @p offset, or the first
 * character at @p offset is uppercase 'F'. When MNC3 is uppercase 'F', a
 * five-character MCC+MNC string is returned; otherwise all six characters are
 * emitted.
 *
 * @param[in] rawHex Hexadecimal PLMN record text.
 * @param[in] offset Zero-based character offset of the target PLMN entry.
 * @return Decoded 5- or 6-character PLMN string, or an empty string on padding
 *         or out-of-range offset/length.
 * @note Pure stateless function; safe to call concurrently without shared state.
 */
std::string DecodeBcdPlmn(const std::string &rawHex, int offset = 0);

/**
 * @brief Forward-only cursor over SIM BER-TLV streams matching TagService semantics.
 *
 * Accepts either even-length hexadecimal text (parsed pair-by-pair via base-16
 * prefix conversion without throwing) or a raw byte vector. Stops on tag 0x00
 * or 0xFF, accepts single-byte lengths (< 0x80) and two-byte 0x81 lengths
 * (yielding length 0 if 0x81 is the final byte), and stops on unsupported
 * length encodings or truncated values.
 */
class SimTlvCursor final {
public:
    /** @brief Sentinel tag code returned before the first field or after termination. */
    static constexpr int INVALID_TAG_CODE = -1;

    /**
     * @brief Constructs a TLV cursor from unpacked hexadecimal text.
     *
     * Empty or odd-length text initializes an empty byte buffer so Next()
     * immediately returns false.
     *
     * @param[in] rawHex Even-length hexadecimal TLV stream text.
     */
    explicit SimTlvCursor(const std::string &rawHex);

    /**
     * @brief Constructs a TLV cursor directly from raw TLV bytes.
     * @param[in] rawBytes Contiguous TLV byte stream.
     */
    explicit SimTlvCursor(const std::vector<uint8_t> &rawBytes);

    /**
     * @brief Advances the cursor to the next valid TLV field.
     *
     * On failure (end of input, 0x00/0xFF stop tag, unsupported length byte, or
     * value extending past the buffer end), latches termination and resets the
     * current field accessors to empty/INVALID_TAG_CODE.
     *
     * @return True if a field was parsed and is ready for inspection; false otherwise.
     */
    bool Next();

    /**
     * @brief Returns the numeric tag code (1..254) of the current TLV field.
     * @return Current tag code, or INVALID_TAG_CODE when no field is active.
     */
    int GetTagCode() const;

    /**
     * @brief Returns the byte length of the current TLV field value.
     * @return Current value length in bytes, or 0 when no field is active.
     */
    uint8_t GetValueLength() const;

    /**
     * @brief Copies the current TLV field value bytes into @p result.
     * @param[out] result Destination vector cleared and populated with the field value.
     */
    void GetValue(std::vector<uint8_t> &result) const;

private:
    std::vector<uint8_t> simBytes_;
    size_t simOffset_ = 0;
    size_t simValueOffset_ = 0;
    uint8_t simValueLength_ = 0;
    int simTagCode_ = INVALID_TAG_CODE;
    bool simHasNext_ = true;
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_PLMN_TLV_CODEC_H
