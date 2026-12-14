/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_PLMN_TLV_CODEC_H
#define OHOS_TELEPHONY_MULTISIM_PLMN_TLV_CODEC_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Decodes one 3-byte BCD PLMN field from a hexadecimal payload.
 *
 * Reproduces the Legacy SIMUtils::BcdPlmnConvertToString contract that Card
 * Records must preserve. One PLMN field occupies six hexadecimal characters
 * (three BCD bytes); the decoder reorders them into the Legacy digit order
 * [o+1, o+0, o+3, o+5, o+4] and appends the third MNC digit at o+2 only when
 * it is not the padding sentinel 'F'.
 *
 * @param[in] hex Hexadecimal payload holding one or more BCD PLMN fields.
 * @param[in] offset Starting character index of the six-character field.
 * @return The reordered MCC/MNC digit string, or an empty string when fewer
 *         than six characters remain or the leading character is 'F'.
 * @note This is a pure decode: it performs no I/O and holds no state. The
 *       digit order is a byte-level reproduction of Legacy, not a corrected
 *       semantic order.
 */
std::string DecodePlmn(const std::string &hex, size_t offset);

/**
 * @brief Iterates tag-length-value fields of a BER-TLV byte stream.
 *
 * Reproduces the Legacy TagService parsing contract that Card Records must
 * preserve: a one-byte tag (0x00 and 0xFF are invalid), a one-byte length
 * below 0x80 or the two-byte form 0x81 followed by one length byte, and the
 * value payload. The cursor advances one field per Next() call and reports
 * whether a complete field is available; a value that runs past the stream
 * ends the iteration without throwing.
 *
 * @note This class performs no I/O and owns only its decoded byte copy. It
 *       never throws: malformed or truncated input is reported through the
 *       Next()/ReadValue() return values, matching the Target no-exception rule.
 */
class SimTlvCursor {
public:
    /** @brief Tag value reported when no field has been parsed or the tag is invalid. */
    static constexpr int INVALID_TAG = -1;

    /** @brief Owns a copy of an already-decoded byte stream. */
    explicit SimTlvCursor(const std::vector<uint8_t> &data);

    /**
     * @brief Decodes a hexadecimal stream into bytes before iterating.
     *
     * An empty or odd-length hexadecimal string yields an empty byte stream,
     * matching the Legacy TagService string constructor. Each two hexadecimal
     * characters form one byte; invalid characters fall back to value 0.
     *
     * @param[in] hex Hexadecimal TLV payload.
     */
    explicit SimTlvCursor(const std::string &hex);

    /**
     * @brief Advances to the next tag-length-value field.
     *
     * @return True when a complete field is available; false when the stream
     *         is exhausted, the tag is 0x00/0xFF, the length form is
     *         unsupported, or the value runs past the stream end.
     */
    bool Next();

    /**
     * @brief Reads the current field's tag value.
     *
     * @return The one-byte tag value, or SimTlvCursor::INVALID_TAG when no
     *         valid field has been parsed.
     */
    int ReadTagCode() const;

    /**
     * @brief Reads the current field's value length in bytes.
     *
     * @return The value length, or 0 when no field has been parsed.
     */
    uint8_t ReadValueLength() const;

    /**
     * @brief Copies the current field's value into the output vector.
     *
     * @param[out] out Cleared, then filled with the field value bytes.
     * @return True when the whole value lies inside the stream; false when the
     *         value is truncated (the output is left empty).
     */
    bool ReadValue(std::vector<uint8_t> &out) const;

private:
    std::vector<uint8_t> simByteStream_;
    size_t simCursorOffset_ = 0;
    size_t simValueOffset_ = 0;
    uint8_t simValueLength_ = 0;
    int simTagCode_ = INVALID_TAG;
    bool simHasNext_ = true;
};
} // namespace OHOS::Telephony::MultiSim

#endif
