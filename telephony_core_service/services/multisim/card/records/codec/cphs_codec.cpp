/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include "card/records/codec/cphs_codec.h"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

namespace OHOS::Telephony::MultiSim {
namespace {
// GSM 03.38 default alphabet, code units 0x00..0x7F (TS 23.038 table 6.2.1).
// The entry at index 0x1B is never read because 0x1B is intercepted as escape.
constexpr char32_t kDefaultAlphabet[] = {
    U'@', U'\u00a3', U'$', U'\u00a5', U'\u00e8', U'\u00e9', U'\u00f9', U'\u00ec', U'\u00f2', U'\u00c7',
    U'\n', U'\u00d8', U'\u00f8', U'\r', U'\u00c5', U'\u00e5', U'\u0394', U'_', U'\u03a6', U'\u0393',
    U'\u039b', U'\u03a9', U'\u03a0', U'\u03a8', U'\u03a3', U'\u0398', U'\u039e', U'\uffff', U'\u00c6',
    U'\u00e6', U'\u00df', U'\u00c9', U' ', U'!', U'"', U'#', U'\u00a4', U'%', U'&', U'\'', U'(',
    U')', U'*', U'+', U',', U'-', U'.', U'/', U'0', U'1', U'2', U'3', U'4', U'5', U'6', U'7', U'8', U'9', U':',
    U';', U'<', U'=', U'>', U'?', U'\u00a1', U'A', U'B', U'C', U'D', U'E', U'F', U'G', U'H', U'I',
    U'J', U'K', U'L', U'M', U'N', U'O', U'P', U'Q', U'R', U'S', U'T', U'U', U'V', U'W', U'X', U'Y', U'Z',
    U'\u00c4', U'\u00d6', U'\u00d1', U'\u00dc', U'\u00a7', U'\u00bf', U'a', U'b', U'c', U'd', U'e',
    U'f', U'g', U'h', U'i', U'j', U'k', U'l', U'm', U'n', U'o', U'p', U'q', U'r', U's', U't', U'u',
    U'v', U'w', U'x', U'y', U'z', U'\u00e4', U'\u00f6', U'\u00f1', U'\u00fc', U'\u00e0',
};

// GSM 03.38 extension table (TS 23.038 table 6.2.1.2.1), ordered by code unit.
// Selected after a preceding 0x1B escape code unit.
constexpr std::pair<char32_t, char32_t> kExtensionAlphabet[] = {
    {0x0A, U'\u000c'}, {0x14, U'^'}, {0x28, U'{'}, {0x29, U'}'}, {0x2F, U'\\'},
    {0x3C, U'['}, {0x3D, U'~'}, {0x3E, U']'}, {0x40, U'|'}, {0x65, U'\u20ac'},
};

constexpr char32_t kEscapeCodeUnit = 0x1B;
constexpr char32_t kPaddingCodeUnit = 0xFF;
constexpr size_t kDefaultAlphabetSize = sizeof(kDefaultAlphabet) / sizeof(kDefaultAlphabet[0]);
constexpr size_t kExtensionAlphabetSize = sizeof(kExtensionAlphabet) / sizeof(kExtensionAlphabet[0]);

// BCD extension alphabets selected by BcdNumberType, mirroring Legacy
// BCD_ADN_EXTENTION ("*#,N;") and BCD_CALLER_EXTENTION ("*#abc").
constexpr std::string_view kBcdAdnExtension = "*#,N;";
constexpr std::string_view kBcdCallerExtension = "*#abc";
constexpr uint8_t kBcdCharStart = 0x0A;
constexpr uint8_t kBcdNumberFlagInternational = 0x91;

/** @brief Converts one hexadecimal character to its 0..15 value, or 0 when invalid. */
unsigned int HexNibble(char value)
{
    if (value >= '0' && value <= '9') { return static_cast<unsigned int>(value - '0'); }
    if (value >= 'A' && value <= 'F') { return static_cast<unsigned int>(value - 'A' + 10); }
    if (value >= 'a' && value <= 'f') { return static_cast<unsigned int>(value - 'a' + 10); }
    // Invalid transport characters fall back to zero, matching the Legacy path.
    return 0;
}

/** @brief Appends one Unicode code point encoded as UTF-8 to the output buffer. */
void AppendUtf8(char32_t codePoint, std::string &output)
{
    if (codePoint <= 0x7F) {
        output += static_cast<char>(codePoint);
    } else if (codePoint <= 0x7FF) {
        output += static_cast<char>(0xC0 | (codePoint >> 6));
        output += static_cast<char>(0x80 | (codePoint & 0x3F));
    } else if (codePoint <= 0xFFFF) {
        output += static_cast<char>(0xE0 | (codePoint >> 12));
        output += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
        output += static_cast<char>(0x80 | (codePoint & 0x3F));
    } else {
        output += static_cast<char>(0xF0 | (codePoint >> 18));
        output += static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F));
        output += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
        output += static_cast<char>(0x80 | (codePoint & 0x3F));
    }
}

/**
 * @brief Maps one default-alphabet code unit to its Unicode code point.
 *
 * @param[in] codeUnit Default-alphabet code unit in 0x00..0x7F.
 * @param[in,out] escapeActive Whether the previous code unit was a pending escape.
 * @return The mapped code point, or U'\0' when the escape is consumed without output.
 */
char32_t DecodeCodeUnit(char32_t codeUnit, bool &escapeActive)
{
    if (codeUnit == kEscapeCodeUnit) {
        // First escape starts the extension selection; a second consecutive
        // escape is the extension table's own space entry.
        if (!escapeActive) {
            escapeActive = true;
            return U'\0';
        }
        escapeActive = false;
        return U' ';
    }
    char32_t codePoint = kDefaultAlphabet[codeUnit];
    if (escapeActive) {
        const auto entry = std::find_if(kExtensionAlphabet, kExtensionAlphabet + kExtensionAlphabetSize,
            [codeUnit](const auto &candidate) { return candidate.first == codeUnit; });
        if (entry != kExtensionAlphabet + kExtensionAlphabetSize) {
            codePoint = entry->second;
        }
        escapeActive = false;
    }
    return codePoint;
}

/**
 * @brief Converts a hexadecimal string into bytes, or empty for invalid input.
 *
 * An empty or odd-length string returns empty, matching Legacy
 * HexStringConvertToBytes, which rejects non-even payloads.
 */
std::vector<uint8_t> HexStringToBytes(const std::string &hex)
{
    if (hex.empty() || (hex.size() % 2) != 0) {
        return {};
    }
    std::vector<uint8_t> bytes;
    bytes.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        bytes.push_back(static_cast<uint8_t>((HexNibble(hex[i]) << 4) | HexNibble(hex[i + 1])));
    }
    return bytes;
}

/** @brief Converts bytes to an uppercase hexadecimal string, matching Legacy BytesConvertToHexString. */
std::string BytesToHexString(const uint8_t *bytes, size_t byteLen)
{
    static constexpr char kHexChars[] = "0123456789ABCDEF";
    if (bytes == nullptr) {
        return "";
    }
    std::string result;
    result.reserve(byteLen * 2);
    for (size_t i = 0; i < byteLen; ++i) {
        result += kHexChars[(bytes[i] >> 4) & 0x0F];
        result += kHexChars[bytes[i] & 0x0F];
    }
    return result;
}

/**
 * @brief Maps one BCD nibble to its character using the selected extension alphabet.
 *
 * @param[in] nibble BCD nibble in 0x00..0x0F.
 * @param[out] result Decoded character.
 * @param[in] type Extension alphabet for values at or beyond 0x0A.
 * @return False when the nibble has no mapping in the selected alphabet.
 */
bool BcdNibbleToChar(uint8_t nibble, char &result, BcdNumberType type)
{
    if (nibble < kBcdCharStart) {
        result = static_cast<char>('0' + nibble);
        return true;
    }
    const std::string_view extension = (type == BcdNumberType::Adn) ? kBcdAdnExtension : kBcdCallerExtension;
    const size_t index = static_cast<size_t>(nibble - kBcdCharStart);
    if (index >= extension.size()) {
        return false;
    }
    result = extension[index];
    return true;
}

/**
 * @brief Decodes low-nibble-first BCD bytes into a number string.
 *
 * @param[in] bytes BCD byte section excluding the number flag.
 * @param[in] length Number of BCD bytes.
 * @param[out] number Decoded digit/extension string.
 * @param[in] type Extension alphabet.
 * @return False when any nibble cannot be mapped.
 */
bool DecodeBcdDigits(const uint8_t *bytes, size_t length, std::string &number, BcdNumberType type)
{
    for (size_t i = 0; i < length; ++i) {
        char low = 0;
        if (!BcdNibbleToChar(bytes[i] & 0x0F, low, type)) {
            return false;
        }
        number += low;
        const uint8_t high = (bytes[i] >> 4) & 0x0F;
        // A 0xF high nibble on the final byte is the BCD padding sentinel.
        if (high == 0x0F && (i + 1) == length) {
            break;
        }
        char hi = 0;
        if (!BcdNibbleToChar(high, hi, type)) {
            return false;
        }
        number += hi;
    }
    return true;
}

bool IsNumberChar(char value) { return value >= '0' && value <= '9'; }
bool IsPlusChar(char value) { return value == '+'; }
bool IsSharpStar(char value) { return value == '#' || value == '*'; }
bool IsPlusNumberChar(char value) { return IsNumberChar(value) || IsPlusChar(value); }
bool IsValidNumberChar(char value) { return IsPlusNumberChar(value) || IsSharpStar(value); }

/**
 * @brief Converts big-endian byte pairs into a UTF-16 string.
 *
 * Reproduces Legacy CharsConvertToChar16 with bigEndian=true: two bytes form one
 * char16_t as (high << 8) | low. Odd-length input yields an empty result.
 */
std::u16string CharsToUtf16(const uint8_t *bytes, int byteLen)
{
    if (bytes == nullptr || byteLen <= 0 || (byteLen % 2) != 0) {
        return {};
    }
    std::u16string result;
    result.reserve(static_cast<size_t>(byteLen) / 2);
    for (int i = 0; i < byteLen; i += 2) {
        const char16_t high = bytes[i];
        const char16_t low = bytes[i + 1];
        result.push_back(static_cast<char16_t>((high << 8) | low));
    }
    return result;
}

/** @brief Encodes one UTF-16 code unit (BMP) as UTF-8, matching Legacy Str16ToStr8. */
void AppendUtf16CodeUnit(char16_t unit, std::string &output)
{
    AppendUtf8(static_cast<char32_t>(unit), output);
}

/**
 * @brief Converts a UTF-16 string to UTF-8, handling BMP code units and
 *        surrogate pairs.
 */
std::string Utf16ToUtf8(const std::u16string &input)
{
    std::string output;
    for (size_t i = 0; i < input.size(); ++i) {
        char32_t codePoint = input[i];
        if (codePoint >= 0xD800 && codePoint <= 0xDBFF && (i + 1) < input.size()) {
            const char32_t low = input[i + 1];
            if (low >= 0xDC00 && low <= 0xDFFF) {
                codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
                ++i;
            }
        }
        AppendUtf8(codePoint, output);
    }
    return output;
}

/**
 * @brief Decodes a UCS2 field with an optional base prefix.
 *
 * Reproduces Legacy UcsConvertToString. The second byte is the length; the third
 * byte, when it has the high bit set, contributes its low seven bits shifted
 * left by seven as a base for every code unit. Each following byte's low seven
 * bits are added to that base to form a big-endian UTF-16 code unit.
 */
std::u16string DecodeUcs2(const uint8_t *data, int length, int offset)
{
    constexpr int kStartPos = 3;
    if (data == nullptr || length <= offset + 1) {
        return {};
    }
    int len = data[offset + 1] & 0xFF;
    if (len > length - kStartPos) {
        len = length - kStartPos;
    }
    if (len <= 0) {
        return {};
    }
    std::vector<uint8_t> dataUsc(static_cast<size_t>(len) * 2, 0xFF);
    int base = 0;
    int dataOffset = 3;
    int index = 0;
    while (index < len * 2 && offset + dataOffset < length) {
        if ((data[offset + dataOffset] & 0x80) > 0) {
            base = (data[offset + 2] & 0xFF) << 7;
        } else {
            base = 0;
        }
        const int dataDouble = base + (data[offset + dataOffset] & 0x7F);
        dataUsc[index] = static_cast<uint8_t>(dataDouble / 0x100);
        dataUsc[index + 1] = static_cast<uint8_t>(dataDouble % 0x100);
        ++dataOffset;
        index += 2;
    }
    return CharsToUtf16(dataUsc.data(), static_cast<int>(dataUsc.size()));
}

/**
 * @brief Decodes a UCS2-80 field with a fixed two-byte base.
 *
 * Reproduces Legacy UcsWideConvertToString. The fourth and fifth bytes form a
 * big-endian base; a following byte with the high bit set contributes its low
 * seven bits added to that base, otherwise it is a plain byte.
 */
std::u16string DecodeUcsWide(const uint8_t *data, int length, int offset)
{
    constexpr int kEndPos = 4;
    if (data == nullptr || length <= offset + 3) {
        return {};
    }
    int len = data[offset + 1] & 0xFF;
    if (len > length - kEndPos) {
        len = length - kEndPos;
    }
    if (len <= 0) {
        return {};
    }
    const int base = (data[offset + 2] << 8) + data[offset + 3];
    std::vector<uint8_t> dataUsc(static_cast<size_t>(len) * 2, 0xFF);
    int dataOffset = 4;
    int index = 0;
    while (index < len * 2 && offset + dataOffset < length) {
        if ((data[offset + dataOffset] & 0x80) > 0) {
            const int dataDouble = base + (data[offset + dataOffset] & 0x7F);
            dataUsc[index] = static_cast<uint8_t>(dataDouble / 0x100);
            dataUsc[index + 1] = static_cast<uint8_t>(dataDouble % 0x100);
        } else {
            dataUsc[index] = 0;
            dataUsc[index + 1] = data[offset + dataOffset];
        }
        index += 2;
        ++dataOffset;
    }
    return CharsToUtf16(dataUsc.data(), static_cast<int>(dataUsc.size()));
}
} // namespace

std::string DecodeCphsName(const std::string &rawHex)
{
    if (rawHex.empty()) {
        return "";
    }
    std::string result;
    bool escapeActive = false;
    // Each code unit is two hexadecimal characters; a trailing odd nibble has no pair.
    for (size_t i = 0; i + 1 < rawHex.size(); i += 2) {
        const unsigned int codeUnit = (HexNibble(rawHex[i]) << 4) | HexNibble(rawHex[i + 1]);
        // 0xFF is the RFU/padding sentinel: stop without emitting anything further.
        if (codeUnit == kPaddingCodeUnit) {
            break;
        }
        // Code units beyond the default alphabet have no CPHS mapping here.
        if (codeUnit >= kDefaultAlphabetSize) {
            continue;
        }
        const char32_t codePoint = DecodeCodeUnit(codeUnit, escapeActive);
        if (codePoint != U'\0') {
            AppendUtf8(codePoint, result);
        }
    }
    return result;
}

std::string Gsm7bitDecode(const uint8_t *bytes, size_t byteLen, uint8_t state)
{
    if (bytes == nullptr || byteLen == 0) {
        return "";
    }
    std::vector<char32_t> codePoints;
    codePoints.reserve((byteLen * 8) / 7);
    size_t pos = 0;
    int left = 8;
    const size_t septetCount = (byteLen * 8) / 7;
    for (size_t i = 0; i < septetCount; ++i) {
        uint8_t gsmVal = 0;
        if (left == 8) {
            gsmVal = bytes[pos] & 0x7F;
            left = 1;
        } else if (left == 7) {
            // Legacy `left == CHAR_GSM_7BIT` branch extracts the seven unpacked
            // bits from bits 1..7 of the current byte, dropping bit 0.
            gsmVal = static_cast<uint8_t>((bytes[pos] & 0xFE) >> 1);
            left = 8;
            ++pos;
        } else {
            const uint8_t low = (bytes[pos] & static_cast<uint8_t>(0xFF << (8 - left))) >> (8 - left);
            const uint8_t high = (bytes[pos + 1] & static_cast<uint8_t>(~(0xFF << (7 - left)))) << left;
            gsmVal = static_cast<uint8_t>(low | high);
            left = 8 - (7 - left);
            ++pos;
        }
        // Every 7-bit unpacked value fits the 128-entry default alphabet;
        // values at or beyond it have no GSM 03.38 mapping and are skipped.
        if (gsmVal < kDefaultAlphabetSize) {
            codePoints.push_back(kDefaultAlphabet[gsmVal]);
        }
    }
    // The low four bits of the coding-scheme byte are the filler count; seven
    // means the final septet is padding and must be dropped.
    if ((state & 0x0F) == 7 && !codePoints.empty()) {
        codePoints.pop_back();
    }
    std::string result;
    for (char32_t codePoint : codePoints) {
        AppendUtf8(codePoint, result);
    }
    return result;
}

std::string NumberDecode(const uint8_t *bytes, size_t dataLength, size_t offset, size_t length, BcdNumberType type)
{
    if (bytes == nullptr || length == 0 || offset + length > dataLength) {
        return "";
    }
    const bool prependPlus = (bytes[offset] == kBcdNumberFlagInternational);
    std::string number;
    if (!DecodeBcdDigits(bytes + offset + 1, length - 1, number, type)) {
        return "";
    }
    if (!prependPlus) {
        return number;
    }
    if (number.empty()) {
        return "";
    }
    for (char value : number) {
        if (!IsValidNumberChar(value)) {
            return "";
        }
    }
    // Legacy '+' placement: a leading digit gets a plain prefix.
    if (!IsSharpStar(number.front())) {
        number.insert(number.begin(), '+');
        return number;
    }
    size_t index = 1;
    if (index < number.size() && IsSharpStar(number[index]) && number.back() == '#') {
        number += '+';
        return number;
    }
    while (index < number.size() && IsPlusNumberChar(number[index])) {
        ++index;
    }
    if (index < number.size() && (index + 1) < number.size() && IsSharpStar(number[index])) {
        number.insert(index + 1, 1, '+');
    }
    return number;
}

std::string DecodeUcsName(const uint8_t *data, size_t offset, size_t length)
{
    if (data == nullptr || offset >= length) {
        return "";
    }
    const uint8_t flag = data[offset];
    std::u16string decoded;
    if (flag == 0x80) {
        // CHINESE_FLAG: raw UTF-16BE payload right after the flag byte.
        const int byteLen = static_cast<int>((length - 1) / 2) * 2;
        decoded = CharsToUtf16(data + 1, byteLen);
    } else if (length >= 3 && flag == 0x81) {
        // UCS_FLAG: UCS2 with an optional 0x80 base prefix.
        decoded = DecodeUcs2(data, static_cast<int>(length), static_cast<int>(offset));
    } else if (length >= 4 && flag == 0x82) {
        // UCS_WIDE_FLAG: UCS2-80 with a fixed two-byte base.
        decoded = DecodeUcsWide(data, static_cast<int>(length), static_cast<int>(offset));
    }
    if (!decoded.empty()) {
        // Incomplete UCS decode leaves 0xFFFF fillers; trim them from the tail.
        size_t end = decoded.size();
        while (end > 0 && decoded[end - 1] == 0xFFFF) {
            --end;
        }
        return Utf16ToUtf8(decoded.substr(0, end));
    }
    // Default-alphabet coding scheme falls back to CPHS 7-bit over the whole field.
    return DecodeCphsName(BytesToHexString(data, length));
}

std::string ParseSpn(const std::string &rawHex, SpnStatus status)
{
    if (status == SpnStatus::OperatorName || status == SpnStatus::OperatorNameShort) {
        return DecodeCphsName(rawHex);
    }
    if (status != SpnStatus::General) {
        return "";
    }
    const std::vector<uint8_t> bytes = HexStringToBytes(rawHex);
    if (bytes.size() < 1) {
        return "";
    }
    // Legacy skips the leading display-condition byte before decoding the record.
    const size_t length = bytes.size() - 1;
    const uint8_t *data = bytes.data() + 1;
    if (length == 0) {
        return "";
    }
    // DecodeUcsName dispatches the coding scheme and falls back to CPHS 7-bit.
    return DecodeUcsName(data, 0, length);
}
} // namespace OHOS::Telephony::MultiSim
