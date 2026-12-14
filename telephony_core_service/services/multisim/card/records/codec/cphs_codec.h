/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_CPHS_CODEC_H
#define OHOS_TELEPHONY_MULTISIM_CPHS_CODEC_H

#include <cstddef>
#include <cstdint>
#include <string>

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Identifies the SPN decoding branch matching Legacy SpnStatus.
 *
 * The general branch decodes an EF-SPN record whose first text byte is the
 * coding scheme; the two CPHS branches decode the CPHS operator-name payload
 * directly as 7-bit default-alphabet text.
 */
enum class SpnStatus {
    /** EF-SPN general record: coding scheme selects GSM 7-bit or UCS. */
    General = 0,
    /** CPHS operator name string (CPHS 7-bit default alphabet). */
    OperatorName = 1,
    /** CPHS short-form operator name (CPHS 7-bit default alphabet). */
    OperatorNameShort = 2,
};

/**
 * @brief Identifies the BCD number extension alphabet matching Legacy bcdExtType.
 *
 * Each type extends the ten decimal digits with a distinct trailing character
 * set that encodes '#', '*', and control characters used in dial strings.
 */
enum class BcdNumberType {
    /** Abbreviated Dialling Number extension set "*#,N;". */
    Adn = 1,
    /** Caller-number extension set "*#abc". */
    Caller = 2,
};

/**
 * @brief Decodes a CPHS 7-bit packed network name from its hexadecimal payload.
 *
 * Two hexadecimal characters form one GSM 03.38 default-alphabet code unit,
 * matching the Legacy SIMUtils::Cphs7bitConvertToString contract that Card
 * Records must preserve. The RFU/padding value 0xFF terminates decoding at the
 * first occurrence and an unpaired trailing nibble is ignored. A 0x1B escape
 * code unit selects the extension table for the following code unit; two
 * consecutive escape code units produce a single space (TS 23.038 note 1 in
 * table 6.2.1).
 *
 * @param[in] rawHex Hexadecimal CPHS 7-bit payload read from a transparent EF.
 * @return UTF-8 decoded text, or an empty string when rawHex is empty.
 * @note Invalid hexadecimal characters are treated as value 0, preserving the
 *       Legacy HexCharConvertToInt fallback. This function is a pure decode:
 *       it performs no I/O and holds no state.
 */
std::string DecodeCphsName(const std::string &rawHex);

/**
 * @brief Unpacks a GSM 7-bit packed text field into a UTF-8 string.
 *
 * Reproduces Legacy SIMUtils::Gsm7bitConvertToString: septets are unpacked
 * least-significant-bit first across packed bytes, each 7-bit code unit is
 * mapped through the GSM 03.38 default alphabet, and code units at or beyond
 * the 128-entry alphabet are skipped. The low four bits of the coding-scheme
 * byte are the padding-bit count; when it equals seven the trailing filler
 * septet is dropped, preserving the Legacy unpaired-septet behavior.
 *
 * @param[in] bytes Packed 7-bit payload.
 * @param[in] byteLen Number of packed payload bytes.
 * @param[in] state Coding-scheme byte whose low four bits carry the filler count.
 * @return UTF-8 decoded text, or an empty string when bytes is null or empty.
 * @note This is a pure decode with no I/O or retained state.
 */
std::string Gsm7bitDecode(const uint8_t *bytes, size_t byteLen, uint8_t state);

/**
 * @brief Decodes a BCD dialling number with its type-of-number flag.
 *
 * Reproduces Legacy SimNumberDecode::BCDConvertToString. The first byte selects
 * the number flag: 0x91 prepends '+' (international), 0x81 leaves the digits
 * as-is (unknown/national). Following bytes are low-nibble-first BCD digits
 * extended by the selected BcdNumberType alphabet; a final 0xF high nibble is
 * padding and stops the section.
 *
 * @param[in] bytes Source byte array.
 * @param[in] dataLength Total source length used for the bounds check.
 * @param[in] offset First BCD byte index.
 * @param[in] length Number of BCD bytes to decode.
 * @param[in] type Extension alphabet selecting BcdNumberType::Adn or Caller.
 * @return Decoded number string, or an empty string for invalid bounds or data.
 */
std::string NumberDecode(const uint8_t *bytes, size_t dataLength, size_t offset, size_t length, BcdNumberType type);

/**
 * @brief Decodes a UCS/Chinese-coded name field into a UTF-8 string.
 *
 * Reproduces Legacy SIMUtils::DiallingNumberStringFieldConvertToString. The
 * first byte at offset selects the coding scheme: 0x80 is a raw UTF-16BE
 * Chinese payload, 0x81 is UCS2 with an optional base prefix, and 0x82 is
 * UCS2-80 with a fixed two-byte base. A trailing 0xFFFF filler produced by an
 * incomplete UCS decode is trimmed. Any other coding scheme falls back to the
 * CPHS 7-bit default alphabet over the whole field.
 *
 * @param[in] data Source byte array.
 * @param[in] offset Index of the coding-scheme byte.
 * @param[in] length Total source length used for the bounds checks.
 * @return UTF-8 decoded text, or an empty string for invalid/empty input.
 * @note This is a pure decode with no I/O, allocation of unbounded buffers, or
 *       retained state.
 */
std::string DecodeUcsName(const uint8_t *data, size_t offset, size_t length);

/**
 * @brief Decodes a Service Provider Name payload by its Legacy SpnStatus branch.
 *
 * Reproduces Legacy SimFileParse::ParseSpn. The CPHS branches decode the raw
 * hexadecimal payload through the CPHS 7-bit default alphabet. The general
 * branch skips the Legacy leading byte and decodes the remaining record through
 * DecodeUcsName, which handles UCS/Chinese coding schemes and falls back to the
 * CPHS 7-bit default alphabet.
 *
 * @param[in] rawHex Hexadecimal SPN payload.
 * @param[in] status SpnStatus selecting the general or CPHS branch.
 * @return UTF-8 decoded SPN text, or an empty string for invalid input.
 */
std::string ParseSpn(const std::string &rawHex, SpnStatus status);
} // namespace OHOS::Telephony::MultiSim

#endif
