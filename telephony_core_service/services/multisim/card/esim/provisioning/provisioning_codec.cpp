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
/** @file Bounded ES10b encoding and response projection for the Card provisioning primitives. */

#include "card/esim/provisioning/provisioning_codec.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace OHOS::Telephony::MultiSim {
namespace {
// Match the original ASN.1 builder child limit and hexadecimal conversion limit, respectively.
constexpr size_t MAX_CHILD_BYTES = 10240;
// Both the matching ID and confirmation hash need a one-byte tag and three length bytes at the limit.
constexpr size_t MAX_CHILD_VALUE_BYTES = MAX_CHILD_BYTES - 4;
constexpr size_t MAX_BODY_BYTES = 245760;
constexpr std::string_view HEX = "0123456789ABCDEF";
constexpr std::string_view BASE64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr uint8_t ERROR_CONTEXT = 0xA1;
constexpr uint8_t TRANSACTION = 0x80;
constexpr uint8_t INTEGER = 2;

/** @brief Converts the card bytes to the uppercase spelling used by the authentication caller.
 * @param[in] bytes Borrowed bounded binary input.
 * @return Owned hexadecimal text.
 */
std::string ToHex(std::string_view bytes)
{
    std::string text;
    text.reserve(bytes.size() * 2);
    for (unsigned char byte : bytes) {
        text += HEX[byte >> 4];
        text += HEX[byte & 15];
    }
    return text;
}

/** @brief Checks pair boundaries before parsing a merged modem body.
 * @param[in] text Hexadecimal response.
 * @return Owned bytes or empty for malformed or oversized input.
 */
std::string FromHex(std::string_view text)
{
    if (text.size() % 2 != 0 || text.size() > MAX_BODY_BYTES * 2) {
        return {};
    }
    std::string bytes;
    uint32_t pair = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        const auto digit = HEX.find(ch >= 'a' && ch <= 'f' ? ch - 'a' + 'A' : ch);
        if (digit == HEX.npos) {
            return {};
        }
        pair = (pair << 4) | static_cast<uint32_t>(digit);
        if (i % 2 != 0) {
            bytes += static_cast<char>(pair);
            pair = 0;
        }
    }
    return bytes;
}

/** @brief Preserves binary zeros and standard padding without folding the response.
 * @param[in] bytes Validated card body.
 * @return Base64 for the entire input, including bytes after the first node.
 */
std::string ToBase64(std::string_view bytes)
{
    std::string text;
    uint32_t bits = 0;
    unsigned count = 0;
    for (unsigned char byte : bytes) {
        bits = (bits << 8) | byte;
        count += 8;
        while (count >= 6) {
            count -= 6;
            text += BASE64[(bits >> count) & 63];
        }
    }
    if (count != 0) {
        text += BASE64[(bits << (6 - count)) & 63];
        text.append(count == 2 ? "==" : "=");
    }
    return text;
}

/** @brief Decodes LF-wrapped input within the original byte limit.
 * @param[in] text Borrowed Base64 field.
 * @return Binary field or empty when the legacy decoder supplies no bytes.
 */
std::string FromBase64(std::string_view text)
{
    std::string bytes;
    uint32_t bits = 0;
    unsigned count = 0;
    unsigned padding = 0;
    for (char ch : text) {
        if (ch == '\n') {
            continue;
        }
        if (ch == '=') {
            if (++padding > 2) {
                return {};
            }
            continue;
        }
        const auto digit = BASE64.find(ch);
        if (padding || digit == BASE64.npos || bytes.size() == MAX_BODY_BYTES) {
            return {};
        }
        bits = (bits << 6) | static_cast<uint32_t>(digit);
        count += 6;
        if (count >= 8) {
            count -= 8;
            bytes += static_cast<char>((bits >> count) & 255);
        }
    }
    if (count != padding * 2) {
        return {};
    }
    return bytes;
}

/** @brief Node views borrow the original byte string only for the synchronous conversion. */
struct SimProvisioningNode {
    std::string_view simTag_;
    std::string_view simValue_;
};

/** @brief Consumes a definite-length BER node with at most four tag and length bytes.
 * @param[in,out] input Borrowed cursor. Stop traversal on an incomplete field.
 * @return Views into the same storage or no node when a declared range is unavailable.
 */
std::optional<SimProvisioningNode> ReadNode(std::string_view &input)
{
    if (input.size() < 2) {
        return std::nullopt;
    }
    size_t tags = 1;
    if ((input.front() & 31) == 31) {
        while (tags < input.size() && (input[tags] & 128) != 0) {
            ++tags;
        }
        ++tags;
    }
    if (tags >= input.size() || tags > 4 || (tags == 4 && (input.front() & 128) != 0)) {
        return std::nullopt;
    }
    const auto tag = input.substr(0, tags);
    size_t length = static_cast<uint8_t>(input[tags]);
    input.remove_prefix(tags + 1);
    if (length >= 128) {
        const size_t width = length & 127;
        if (width == 0 || width > 4 || width > input.size()) {
            return std::nullopt;
        }
        length = 0;
        for (unsigned char byte : input.substr(0, width)) {
            length = (length << 8) | byte;
        }
        input.remove_prefix(width);
    }
    if (length > input.size()) {
        return std::nullopt;
    }
    const auto value = input.substr(0, length);
    input.remove_prefix(length);
    return SimProvisioningNode {tag, value};
}

/** @brief Looks up the first direct child only, stopping at a malformed sibling.
 * @param[in] parent Borrowed root or error context.
 * @param[in] tag Single-byte field identifier.
 * @return Matching node or absence, distinct from an empty field.
 */
std::optional<SimProvisioningNode> FindChild(const SimProvisioningNode &parent, uint8_t tag)
{
    if ((parent.simTag_.front() & 32) != 0) {
        auto children = parent.simValue_;
        while (auto node = ReadNode(children)) {
            if (node->simTag_.size() == 1 && static_cast<uint8_t>(node->simTag_.front()) == tag) {
                return node;
            }
        }
    }
    return std::nullopt;
}

/** @brief Matches Asn1AsInteger's big-endian projection and invalid-width sentinel.
 * @param[in] node Borrowed INTEGER field.
 * @return Up to four bytes interpreted as the original result code, or -1 for invalid width.
 */
int32_t ReadCode(const SimProvisioningNode &node)
{
    if (node.simValue_.empty() || node.simValue_.size() > 4) {
        return -1;
    }
    uint32_t value = 0;
    for (unsigned char byte : node.simValue_) {
        value = (value << 8) | byte;
    }
    return static_cast<int32_t>(value);
}

/** @brief Emits a minimal definite-length field.
 * @param[in] tag Encoded tag bytes.
 * @param[in] bytes Value bounded to at most four builder children plus the small device context.
 * @return Complete node in binary form.
 */
std::string Wrap(std::string_view tag, std::string_view bytes)
{
    std::string result(tag);
    if (bytes.size() > 255) {
        result += static_cast<char>(0x82);
        result += static_cast<char>(bytes.size() >> 8);
    } else if (bytes.size() >= 128) {
        result += static_cast<char>(0x81);
    }
    result += static_cast<char>(bytes.size());
    result.append(bytes);
    return result;
}

/** @brief Adds only the first decoded node, matching the original builder's stop at a missing child.
 * @param[in] field Base64 node supplied by the caller.
 * @param[in,out] body Encoded siblings retained up to the first absent node. Cleared on builder failure.
 * @return True to continue adding children, false to finish the prefix or propagate a size error.
 */
bool AppendField(const std::string &field, std::optional<std::string> &body)
{
    const auto decoded = FromBase64(field);
    std::string_view cursor(decoded);
    const auto node = ReadNode(cursor);
    if (!node) {
        return false;
    }
    if (node->simValue_.size() > MAX_CHILD_BYTES) {
        body.reset();
        return false;
    }
    const auto encoded = Wrap(node->simTag_, node->simValue_);
    if (encoded.size() > MAX_CHILD_BYTES) {
        body.reset();
        return false;
    }
    *body += encoded;
    return true;
}

/** @brief Builds the matching identifier, TAC, capability versions and BCD device identifier.
 * @param[in] matchingId Literal UTF-8 matching ID.
 * @param[in] imei Validated 15 or 16 decimal digits.
 * @return Encoded context or empty on builder failure.
 */
std::string DeviceContext(const std::string &matchingId, const std::string &imei)
{
    if (matchingId.size() > MAX_CHILD_VALUE_BYTES || (imei.size() != 15 && imei.size() != 16) ||
        imei.find_first_not_of("0123456789") != std::string::npos) {
        return {};
    }
    std::string bcd;
    for (size_t i = 0; i + 1 < imei.size(); i += 2) {
        bcd += static_cast<char>(((imei[i + 1] - '0') << 4) | (imei[i] - '0'));
    }
    // The 15-digit path swaps the padded last byte back after normal pair reversal.
    if (imei.size() == 15) {
        bcd += static_cast<char>(((imei.back() - '0') << 4) | 15);
    }
    const std::string version("\x0B\0\0", 3);
    const auto capabilities = Wrap("\x80", version) + Wrap("\x81", version) + Wrap("\x85", version);
    const auto device = Wrap("\x80", bcd.substr(0, 4)) + Wrap("\xA1", capabilities) + Wrap("\x82", bcd);
    return Wrap("\xA0", Wrap("\x80", matchingId) + Wrap("\xA1", device));
}
} // namespace

std::optional<std::string> EncodeAuthentication(const SimAuthenticateConfig &config, const std::string &imei)
{
    // The context must build even when a missing server field ends the outer builder's prefix.
    const auto context = DeviceContext(config.simMatchingId_, imei);
    if (context.empty()) {
        return std::nullopt;
    }
    std::optional<std::string> body {std::in_place};
    if (AppendField(config.simServerSigned1_, body) && AppendField(config.simServerSignature1_, body) &&
        AppendField(config.simEuiccCiPkId_, body) && AppendField(config.simServerCertificate_, body)) {
        if (context.size() > MAX_CHILD_BYTES) {
            return std::string {};
        }
        *body += context;
    }
    return body ? ToHex(Wrap("\xBF\x38", *body)) : "";
}

std::string EncodePrepare(const SimPrepareConfig &config)
{
    std::optional<std::string> body {std::in_place};
    if (AppendField(config.simSmdpSigned2_, body) && AppendField(config.simSmdpSignature2_, body)) {
        if (!config.simHashCc_.empty()) {
            const auto hash = FromBase64(config.simHashCc_);
            if (hash.size() > MAX_CHILD_VALUE_BYTES) {
                return {};
            }
            *body += Wrap("\x04", hash);
        }
        AppendField(config.simSmdpCertificate_, body);
    }
    return body ? ToHex(Wrap("\xBF\x21", *body)) : "";
}

SimProvisioningBody DecodeAuthentication(const std::string &hex)
{
    const auto bytes = FromHex(hex);
    std::string_view cursor(bytes);
    const auto root = ReadNode(cursor);
    if (!root) {
        return {};
    }
    const auto error = FindChild(*root, ERROR_CONTEXT);
    if (!error) {
        return {0, ToHex(bytes)};
    }
    const auto transaction = FindChild(*error, TRANSACTION);
    const auto code = FindChild(*error, INTEGER);
    if (!transaction || transaction->simValue_.empty() || !code) {
        return {};
    }
    return {ReadCode(*code)};
}

SimProvisioningBody DecodePrepare(const std::string &hex)
{
    const auto bytes = FromHex(hex);
    std::string_view cursor(bytes);
    const auto root = ReadNode(cursor);
    if (!root) {
        return {};
    }
    const auto error = FindChild(*root, ERROR_CONTEXT);
    if (error) {
        const auto code = FindChild(*error, INTEGER);
        const auto errorCode = code ? ReadCode(*code) : -1;
        if (errorCode > 0) {
            return {errorCode};
        }
    }
    return {0, ToBase64(bytes)};
}
} // namespace OHOS::Telephony::MultiSim
