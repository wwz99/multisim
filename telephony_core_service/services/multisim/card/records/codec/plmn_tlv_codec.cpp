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
 * Implements pure BCD PLMN decoding and SIM TLV stream iteration for Card Records.
 */
#include "card/records/codec/plmn_tlv_codec.h"

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr size_t PLMN_MCC_SECOND_OFFSET = 0;
constexpr size_t PLMN_MCC_FIRST_OFFSET = 1;
constexpr size_t PLMN_MNC_THIRD_OFFSET = 2;
constexpr size_t PLMN_MCC_THIRD_OFFSET = 3;
constexpr size_t PLMN_MNC_SECOND_OFFSET = 4;
constexpr size_t PLMN_MNC_FIRST_OFFSET = 5;
constexpr size_t PLMN_HEX_LENGTH = 6;
constexpr char PLMN_PADDING_CHAR = 'F';

constexpr size_t HEX_PAIR_LENGTH = 2;
constexpr int HEX_DECIMAL_BASE = 10;
constexpr unsigned int HEX_HIGH_NIBBLE_SHIFT = 4;
constexpr uint8_t TLV_END_TAG_ZERO = 0x00;
constexpr uint8_t TLV_END_TAG_FF = 0xFF;
constexpr uint8_t TLV_LONG_LENGTH_FLAG = 0x80;
constexpr uint8_t TLV_EXTENDED_ONE_BYTE_LENGTH = 0x81;

/**
 * @brief Converts one ASCII hexadecimal digit to its 4-bit numeric value.
 * @param[in] ch Candidate hexadecimal character.
 * @return Value in [0, 15] for '0'-'9', 'a'-'f', 'A'-'F'; -1 otherwise.
 */
int ParseHexDigit(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return HEX_DECIMAL_BASE + (ch - 'a');
    }
    if (ch >= 'A' && ch <= 'F') {
        return HEX_DECIMAL_BASE + (ch - 'A');
    }
    return -1;
}

/**
 * @brief Parses the longest valid base-16 prefix from a two-character pair.
 *
 * Matches Legacy TagService std::from_chars(..., 16) prefix conversion without
 * depending on <charconv>: invalid first digit yields 0, valid first digit
 * followed by invalid second digit yields that single nibble, and two valid
 * digits combine into one byte.
 *
 * @param[in] first High-nibble character of the pair.
 * @param[in] second Low-nibble character of the pair.
 * @return Parsed byte value in [0, 255].
 */
uint8_t ParseHexBytePrefix(char first, char second)
{
    const int firstDigit = ParseHexDigit(first);
    if (firstDigit < 0) {
        return 0;
    }
    const int secondDigit = ParseHexDigit(second);
    if (secondDigit < 0) {
        return static_cast<uint8_t>(firstDigit);
    }
    return static_cast<uint8_t>((static_cast<unsigned int>(firstDigit) << HEX_HIGH_NIBBLE_SHIFT) |
        static_cast<unsigned int>(secondDigit));
}
} // namespace

std::string DecodeBcdPlmn(const std::string &rawHex, int offset)
{
    if (offset < 0) {
        return {};
    }
    const size_t start = static_cast<size_t>(offset);
    if (start > rawHex.size() || (rawHex.size() - start) < PLMN_HEX_LENGTH) {
        return {};
    }
    if (rawHex[start] == PLMN_PADDING_CHAR) {
        return {};
    }
    std::string plmn;
    plmn.reserve(PLMN_HEX_LENGTH);
    plmn.push_back(rawHex[start + PLMN_MCC_FIRST_OFFSET]);
    plmn.push_back(rawHex[start + PLMN_MCC_SECOND_OFFSET]);
    plmn.push_back(rawHex[start + PLMN_MCC_THIRD_OFFSET]);
    plmn.push_back(rawHex[start + PLMN_MNC_FIRST_OFFSET]);
    plmn.push_back(rawHex[start + PLMN_MNC_SECOND_OFFSET]);
    if (rawHex[start + PLMN_MNC_THIRD_OFFSET] != PLMN_PADDING_CHAR) {
        plmn.push_back(rawHex[start + PLMN_MNC_THIRD_OFFSET]);
    }
    return plmn;
}

SimTlvCursor::SimTlvCursor(const std::string &rawHex)
{
    if (rawHex.empty() || (rawHex.size() % HEX_PAIR_LENGTH) != 0) {
        return;
    }
    simBytes_.reserve(rawHex.size() / HEX_PAIR_LENGTH);
    for (size_t index = 0; index < rawHex.size(); index += HEX_PAIR_LENGTH) {
        simBytes_.push_back(ParseHexBytePrefix(rawHex[index], rawHex[index + 1]));
    }
}

SimTlvCursor::SimTlvCursor(const std::vector<uint8_t> &rawBytes) : simBytes_(rawBytes) {}

bool SimTlvCursor::Next()
{
    const auto terminate = [this]() {
        simHasNext_ = false;
        simTagCode_ = INVALID_TAG_CODE;
        simValueOffset_ = 0;
        simValueLength_ = 0;
        return false;
    };

    if (!simHasNext_ || simOffset_ >= simBytes_.size()) {
        return terminate();
    }

    const uint8_t tagByte = simBytes_[simOffset_];
    if (tagByte == TLV_END_TAG_ZERO || tagByte == TLV_END_TAG_FF) {
        return terminate();
    }
    ++simOffset_;

    if (simOffset_ >= simBytes_.size()) {
        return terminate();
    }

    const uint8_t lengthByte = simBytes_[simOffset_];
    ++simOffset_;
    uint8_t parsedLength = 0;
    if (lengthByte < TLV_LONG_LENGTH_FLAG) {
        parsedLength = lengthByte;
    } else if (lengthByte == TLV_EXTENDED_ONE_BYTE_LENGTH) {
        if (simOffset_ < simBytes_.size()) {
            parsedLength = simBytes_[simOffset_];
            ++simOffset_;
        } else {
            parsedLength = 0;
        }
    } else {
        return terminate();
    }

    if (static_cast<size_t>(parsedLength) > (simBytes_.size() - simOffset_)) {
        simOffset_ = simBytes_.size();
        return terminate();
    }

    simTagCode_ = static_cast<int>(tagByte);
    simValueOffset_ = simOffset_;
    simValueLength_ = parsedLength;
    simOffset_ += static_cast<size_t>(parsedLength);
    return true;
}

int SimTlvCursor::GetTagCode() const
{
    return simTagCode_;
}

uint8_t SimTlvCursor::GetValueLength() const
{
    return simValueLength_;
}

void SimTlvCursor::GetValue(std::vector<uint8_t> &result) const
{
    result.clear();
    if (simValueOffset_ > simBytes_.size() ||
        static_cast<size_t>(simValueLength_) > (simBytes_.size() - simValueOffset_)) {
        return;
    }
    const auto beginIt = simBytes_.begin() + static_cast<std::ptrdiff_t>(simValueOffset_);
    result.assign(beginIt, beginIt + static_cast<std::ptrdiff_t>(simValueLength_));
}
} // namespace OHOS::Telephony::MultiSim
