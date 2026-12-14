/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include "card/records/codec/plmn_tlv_codec.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr size_t kPlmnFieldLength = 6; // Three BCD PLMN bytes as six hexadecimal characters.
constexpr uint8_t kLongLengthForm = 0x81; // BER-TLV two-byte length marker.
constexpr uint8_t kLengthShortFormLimit = 0x80; // Below this is short form; 0x81 two-byte, 0x80/0x82..0xFF unsupported.

/**
 * @brief Converts one hexadecimal character to its 0..15 value, or 0 when invalid.
 *
 * Mirrors the Legacy HexCharConvertToInt fallback: an invalid transport
 * character decodes as value 0 rather than failing the whole field.
 */
unsigned int HexNibble(char value)
{
    if (value >= '0' && value <= '9') { return static_cast<unsigned int>(value - '0'); }
    if (value >= 'A' && value <= 'F') { return static_cast<unsigned int>(value - 'A' + 10); }
    if (value >= 'a' && value <= 'f') { return static_cast<unsigned int>(value - 'a' + 10); }
    return 0;
}
} // namespace

std::string DecodePlmn(const std::string &hex, size_t offset)
{
    // Truncation: fewer than six characters remain, so no complete field exists.
    if (offset > hex.size() || hex.size() - offset < kPlmnFieldLength) {
        return "";
    }
    // Padding: a leading 'F' marks an unused field and yields no PLMN string.
    if (hex[offset] == 'F') {
        return "";
    }
    std::string result;
    result.reserve(kPlmnFieldLength);
    // Byte-level Legacy order: [o+1, o+0, o+3] carry the MCC digits and
    // [o+5, o+4] carry the two mandatory MNC digits, reproducing Legacy's
    // byte order rather than a corrected semantic digit order.
    result += hex[offset + 1];
    result += hex[offset + 0];
    result += hex[offset + 3];
    result += hex[offset + 5];
    result += hex[offset + 4];
    // The third MNC digit at o+2 is only present when it is not 'F' padding.
    if (hex[offset + 2] != 'F') {
        result += hex[offset + 2];
    }
    return result;
}

SimTlvCursor::SimTlvCursor(const std::vector<uint8_t> &data) : simByteStream_(data) {}

SimTlvCursor::SimTlvCursor(const std::string &hex)
{
    if (hex.empty() || (hex.size() % 2) != 0) {
        return; // Empty or odd-length input yields an empty byte stream.
    }
    simByteStream_.reserve(hex.size() / 2);
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        simByteStream_.push_back(static_cast<uint8_t>((HexNibble(hex[i]) << 4) | HexNibble(hex[i + 1])));
    }
}

bool SimTlvCursor::Next()
{
    if (!simHasNext_ || simCursorOffset_ >= simByteStream_.size()) {
        simHasNext_ = false;
        return false;
    }
    // Parse tag: one byte, with 0x00 and 0xFF reserved and therefore invalid.
    const uint8_t tagByte = simByteStream_[simCursorOffset_];
    ++simCursorOffset_;
    if (tagByte == 0x00 || tagByte == 0xFF) {
        simTagCode_ = INVALID_TAG;
        simHasNext_ = false;
        return false;
    }
    simTagCode_ = static_cast<int>(tagByte);

    // Parse length: short form below 0x80, two-byte form 0x81 + one byte.
    if (simCursorOffset_ >= simByteStream_.size()) {
        simHasNext_ = false;
        return false;
    }
    simValueLength_ = 0;
    const uint8_t lengthByte = simByteStream_[simCursorOffset_];
    ++simCursorOffset_;
    if (lengthByte < kLengthShortFormLimit) {
        simValueLength_ = lengthByte;
    } else if (lengthByte == kLongLengthForm) {
        // Legacy treats a missing second length byte as an empty value.
        if (simCursorOffset_ < simByteStream_.size()) {
            simValueLength_ = simByteStream_[simCursorOffset_];
            ++simCursorOffset_;
        }
    } else {
        // 0x80 and 0x82..0xFF are unsupported length forms in Legacy.
        simHasNext_ = false;
        return false;
    }

    // Parse value: record its start, then advance past its length. A value
    // that runs past the stream ends the iteration but keeps the start valid.
    simValueOffset_ = simCursorOffset_;
    simCursorOffset_ += simValueLength_;
    if (simCursorOffset_ > simByteStream_.size()) {
        simHasNext_ = false;
    }
    return simHasNext_;
}

int SimTlvCursor::ReadTagCode() const
{
    return simTagCode_;
}

uint8_t SimTlvCursor::ReadValueLength() const
{
    return simValueLength_;
}

bool SimTlvCursor::ReadValue(std::vector<uint8_t> &out) const
{
    out.clear();
    if (simValueOffset_ + simValueLength_ > simByteStream_.size()) {
        return false; // Truncated value: the caller must honor the Next() result.
    }
    out.assign(simByteStream_.begin() + static_cast<ptrdiff_t>(simValueOffset_),
        simByteStream_.begin() + static_cast<ptrdiff_t>(simValueOffset_ + simValueLength_));
    return true;
}
} // namespace OHOS::Telephony::MultiSim
