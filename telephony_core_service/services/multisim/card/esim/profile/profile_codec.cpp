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
/** @file Card profile BER-TLV fields. All views borrow one checked response until projection into owning values. */
#include "card/esim/profile/profile_codec.h"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <utility>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr char HEX[] = "0123456789ABCDEF";
constexpr size_t RESPONSE_BYTES = 245760; // Asn1Utils::HexStrToBytes limit.
constexpr uint32_t METADATA = 0xBF2F;
constexpr uint32_t SIGNED_NOTICE = 0x30;
constexpr uint32_t INSTALL_RESULT = 0xBF37;
constexpr uint32_t CONTAINER = 0xA0;

std::string ToHex(std::string_view bytes)
{
    std::string hex;
    for (unsigned char value : bytes) {
        hex += HEX[value >> 4];
        hex += HEX[value & 15];
    }
    return hex;
}

int32_t Digit(char value)
{
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    return value >= 'A' && value <= 'F' ? value - 'A' + 10 : -1;
}

/** @brief Bounds the entire card response before decoding pairs of hex digits.
 * @param[in] hex Original modem payload.
 * @return Owned bytes, empty for invalid, empty or oversized input.
 */
std::string FromHex(const std::string &hex)
{
    if (hex.size() > RESPONSE_BYTES * 2 || hex.size() % 2 != 0) {
        return {};
    }
    std::string bytes;
    for (size_t i = 0; i < hex.size(); i += 2) {
        const int32_t high = Digit(hex[i]);
        const int32_t low = Digit(hex[i + 1]);
        if (high < 0 || low < 0) {
            return {};
        }
        bytes += static_cast<char>(high * 16 + low);
    }
    return bytes;
}

/** @brief Reads an octet only after the caller has checked the available byte count.
 * @param[in,out] bytes Nonempty borrowed span advanced by one octet.
 * @return Unsigned wire value.
 */
uint8_t Take(std::string_view &bytes)
{
    const auto value = static_cast<uint8_t>(bytes.front());
    bytes.remove_prefix(1);
    return value;
}

/** @brief A response slice, including the original encoding required by signed notifications. */
struct SimCardNode {
    uint32_t simTag_ = 0;
    std::string_view simValue_;
    std::string_view simEncoded_;
};

/** @brief Reads a definite-length TLV within its parent, without recursively walking unknown tags.
 * @param[in,out] bytes Unconsumed parent bytes. Stop parsing this parent on failure.
 * @param[out] node Borrowed child with tag, content and full encoding, valid only on success.
 * @return False for truncation, indefinite length or a field wider than the legacy integer representation.
 */
bool Next(std::string_view &bytes, SimCardNode &node)
{
    if (bytes.empty()) {
        return false;
    }
    const auto start = bytes;
    uint32_t tag = Take(bytes);
    if ((tag & 0x1F) == 0x1F) {
        do {
            if (bytes.empty() || tag > (UINT32_MAX >> 8)) {
                return false;
            }
            tag = (tag << 8) | Take(bytes);
        } while ((tag & 0x80) != 0);
    }
    if (bytes.empty()) {
        return false;
    }
    uint32_t length = Take(bytes);
    if (length >= 0x80) {
        const auto width = length & 0x7F;
        if (width == 0 || width > sizeof(length) || width > bytes.size()) {
            return false;
        }
        length = 0;
        for (uint32_t i = 0; i < width; ++i) {
            length = (length << 8) | Take(bytes);
        }
    }
    if (length > bytes.size()) {
        return false;
    }
    node = {tag, bytes.substr(0, length), start.substr(0, start.size() - bytes.size() + length)};
    bytes.remove_prefix(length);
    return true;
}

/** @brief Selects the first matching child as the legacy ASN.1 accessor does.
 * @param[in] parent Borrowed containing node.
 * @param[in] tag Encoded tag number.
 * @return Borrowed node. Empty encoding denotes absence, distinct from a zero-length value.
 */
SimCardNode Child(const SimCardNode &parent, uint32_t tag)
{
    auto bytes = parent.simValue_;
    SimCardNode node;
    while (Next(bytes, node)) {
        if (node.simTag_ == tag) {
            return node;
        }
    }
    return {};
}

/** @brief Reads an unsigned card integer in the signed legacy output representation.
 * @param[in] node Primitive field, possibly absent.
 * @param[in] absent Operation-specific default for an omitted tag.
 * @return Decoded integer, the supplied default or -1 for malformed values.
 */
int32_t Integer(const SimCardNode &node, int32_t absent = -1)
{
    if (node.simEncoded_.empty()) {
        return absent;
    }
    if (node.simValue_.empty() || node.simValue_.size() > sizeof(uint32_t)) {
        return -1;
    }
    uint32_t number = 0;
    for (unsigned char value : node.simValue_) {
        number = (number << 8) | value;
    }
    return static_cast<int32_t>(number);
}

uint8_t ReverseOctet(uint8_t value)
{
    uint8_t reversed = 0;
    for (unsigned i = 0; i < 8; ++i) {
        reversed = static_cast<uint8_t>((reversed << 1) | (value & 1));
        value >>= 1;
    }
    return reversed;
}

/** @brief Restores the least-significant-first event and policy bits after the unused-bit count.
 * @param[in] node Borrowed bit string.
 * @return Legacy mask or zero for absent or out-of-range contents.
 */
int32_t Bits(const SimCardNode &node)
{
    const auto bytes = node.simValue_;
    if (bytes.empty() || bytes.size() > 4) {
        return 0;
    }
    int32_t mask = 0;
    for (size_t i = 1; i < bytes.size(); ++i) {
        mask |= ReverseOctet(static_cast<uint8_t>(bytes[i])) << (8 * (i - 1));
    }
    return mask;
}

/** @brief Encodes a signed sequence using its original big-endian positive sign padding.
 * @param[in] sequence Caller-supplied signed number.
 * @return Context zero field including tag and length.
 */
std::string Sequence(int32_t sequence)
{
    auto value = static_cast<uint32_t>(sequence);
    std::string bytes;
    do {
        bytes.insert(bytes.begin(), static_cast<char>(value & 0xFF));
        value >>= 8;
    } while (value || (bytes.size() < 4 && static_cast<uint8_t>(bytes.front()) >= 0x80));
    return "800" + std::to_string(bytes.size()) + ToHex(bytes);
}

/** @brief Encodes event flags in the card bit order, including the legacy zero-mask representation.
 * @param[in] events Caller event mask.
 * @return Context one field with unused-bit count.
 */
std::string Events(int32_t events)
{
    std::string bytes(1, '\0');
    for (auto bits = static_cast<uint32_t>(events); bits != 0; bits >>= 8) {
        bytes += static_cast<char>(ReverseOctet(static_cast<uint8_t>(bits)));
    }
    const auto last = static_cast<uint8_t>(bytes.back());
    while (bytes[0] < 8 && ((last >> bytes[0]) & 1) == 0) {
        ++bytes[0];
    }
    return "810" + std::to_string(bytes.size()) + ToHex(bytes);
}

/** @brief Encodes a short request with a two-byte ISD-R command tag.
 * @param[in] tag Four hex characters from the operation table.
 * @param[in] field Short encoded TLV, at most 15 bytes before wrapping.
 * @param[in] wrapper Optional tag for the enclosing context or the requested tag list.
 * @return Complete STORE DATA command body.
 */
std::string RequestBody(const std::string &tag, std::string field, const std::string &wrapper = {})
{
    if (!wrapper.empty()) {
        field = wrapper + ToHex(std::string(1, static_cast<char>(field.size() / 2))) + field;
    }
    return tag + ToHex(std::string(1, static_cast<char>(field.size() / 2))) + field;
}

/** @brief Projects operator identifiers from the encoded PLMN and optional group fields.
 * @param[in] node Operator identity node, possibly absent.
 * @param[in,out] item Result profile receiving only the available carrier fields.
 */
void DecodeOperator(const SimCardNode &node, SimEuiccInventoryItem &item)
{
    const auto digits = ToHex(Child(node, 0x80).simValue_);
    if (digits.size() >= 6) {
        item.simMcc_ = {digits[1], digits[0], digits[3]};
        item.simMnc_ = {digits[5], digits[4]};
        if (digits[2] != 'F') {
            item.simMnc_ += digits[2];
        }
    }
    item.simGid1_ = ToHex(Child(node, 0x81).simValue_);
    item.simGid2_ = ToHex(Child(node, 0x82).simValue_);
}

/** @brief Collects ICCID-bearing profiles in wire order while retaining each card-reported port.
 * @param[in] container Inventory context zero.
 * @param[in,out] output Fresh result. Missing context preserves the default error.
 * @return True even for a successfully decoded empty inventory.
 */
bool DecodeInventory(const SimCardNode &container, SimEuiccReadResult &output)
{
    if (container.simEncoded_.empty()) {
        return false;
    }
    auto bytes = container.simValue_;
    SimCardNode node;
    while (Next(bytes, node)) {
        if (node.simTag_ != 0xE3) {
            continue;
        }
        const auto iccid = Child(node, 0x5A);
        if (iccid.simEncoded_.empty()) {
            continue;
        }
        SimEuiccInventoryItem item;
        if (iccid.simValue_.size() <= UINT8_MAX) {
            item.simIccid_ = ToHex(iccid.simValue_);
            for (size_t i = 0; i < item.simIccid_.size(); i += 2) {
                std::swap(item.simIccid_[i], item.simIccid_[i + 1]);
            }
        }
        item.simNickname_ = Child(node, 0x90).simValue_;
        item.simProvider_ = Child(node, 0x91).simValue_;
        item.simName_ = Child(node, 0x92).simValue_;
        item.simState_ = std::max(0, Integer(Child(node, 0x9F70)));
        item.simClass_ = Integer(Child(node, 0x95), item.simClass_);
        item.simPolicy_ = Bits(Child(node, 0x99));
        item.simPort_ = Integer(Child(node, 0x9F24), 0);
        DecodeOperator(Child(node, 0xB7), item);
        output.simInventory_.push_back(std::move(item));
    }
    output.simCardCode_ = 0;
    return true;
}

/** @brief Preserves fields decoded before an incomplete metadata node and the full signed body on success.
 * @param[in] node Metadata, signed sequence or installation result.
 * @return Owned card notification in legacy extraction order.
 */
SimEuiccNotice Notice(const SimCardNode &node)
{
    auto metadata = node;
    if (node.simTag_ == INSTALL_RESULT) {
        metadata = Child(Child(node, 0xBF27), METADATA);
    } else if (node.simTag_ != METADATA) {
        metadata = Child(node, METADATA);
    }
    SimEuiccNotice notice;
    const auto sequence = Child(metadata, 0x80);
    if (sequence.simEncoded_.empty()) {
        return notice;
    }
    notice.simSequence_ = Integer(sequence);
    const auto address = Child(metadata, 0x0C);
    if (address.simEncoded_.empty()) {
        return notice;
    }
    notice.simAddress_ = address.simValue_;
    const auto event = Child(metadata, 0x81);
    if (!event.simEncoded_.empty()) {
        notice.simEvent_ = Bits(event);
        notice.simData_ = ToHex(node.simEncoded_);
    }
    return notice;
}

/** @brief Separates metadata lists, signed lists and the single-item installation fallback.
 * @param[in] read Original notification request.
 * @param[in] root First response node.
 * @param[in,out] output Fresh output receiving notices in card order.
 * @return True for a decoded list or a matching single node.
 */
bool DecodeNotices(SimEuiccRead read, const SimCardNode &root, SimEuiccReadResult &output)
{
    const auto container = Child(root, CONTAINER);
    if (container.simEncoded_.empty() || (read == SimEuiccRead::LIST && !Child(root, 0x81).simEncoded_.empty())) {
        return false;
    }
    if (read == SimEuiccRead::RETRIEVE) {
        auto node = Child(container, SIGNED_NOTICE);
        if (node.simEncoded_.empty()) {
            node = Child(container, INSTALL_RESULT);
        }
        output.simNotice_ = Notice(node);
        return !node.simEncoded_.empty();
    }
    auto bytes = container.simValue_;
    SimCardNode node;
    while (Next(bytes, node)) {
        if (node.simTag_ == (read == SimEuiccRead::LIST ? METADATA : SIGNED_NOTICE)) {
            output.simNotices_.push_back(Notice(node));
        }
    }
    return true;
}
/** @brief Emits the minimum unsigned width used for the MEP port, cancel reason and long BER lengths.
 * @param[in] value Original unsigned representation.
 * @return One to four octets in network order.
 */
std::string UnsignedBytes(uint32_t value)
{
    std::string bytes;
    do {
        bytes.insert(bytes.begin(), static_cast<char>(value & 0xFF));
        value >>= 8;
    } while (value != 0);
    return bytes;
}

/** @brief Wraps a bounded, already encoded primitive or container with a definite BER length.
 * @param[in] tag ISD-R tag in hex.
 * @param[in] hex Complete pairs from the command encoder, bounded by the file payload limit.
 * @return Encoded field, including the length of an empty value.
 */
std::string Field(const std::string &tag, const std::string &hex)
{
    const auto size = static_cast<uint32_t>(hex.size() / 2);
    auto length = UnsignedBytes(size);
    if (size >= 0x80) {
        length.insert(length.begin(), static_cast<char>(0x80 | length.size()));
    }
    return tag + ToHex(length) + hex;
}

/** @brief Matches the original byte-pair conversion including odd BCD padding and partial hex pairs.
 * @param[in] input ICCID digits or hexadecimal transaction identifier.
 * @param[in] swapDigits True only for the legacy BCD conversion.
 * @return Uppercase hex of the resulting bytes. Overlong or unpaired hex becomes an empty field.
 */
std::string Identifier(std::string input, bool swapDigits)
{
    if (swapDigits) {
        if (input.size() > UINT8_MAX * 2) {
            return {};
        }
        if (input.size() % 2 != 0) {
            input += '0';
        }
    } else if (input.size() % 2 != 0 || input.size() > RESPONSE_BYTES * 2) {
        return {};
    }
    std::string output;
    for (size_t i = 0; i < input.size(); i += 2) {
        const auto high = Digit(input[i + (swapDigits ? 1 : 0)]);
        const auto low = Digit(input[i + (swapDigits ? 0 : 1)]);
        // The old hex conversion stops at the first non-digit within each pair.
        output += HEX[high < 0 || low < 0 ? 0 : high];
        output += HEX[high < 0 ? 0 : (low < 0 ? high : low)];
    }
    return output;
}

} // namespace

std::string EncodeProfileCommand(const SimProfileCommand &command, const SimEuiccAccess &access)
{
    const auto operation = command.simOperation_;
    const auto iccid = Field("5A", Identifier(command.simIccid_, /* swapDigits = */ true));
    const auto &text = command.simText_;
    switch (operation) {
        case SimProfileOperation::SWITCH:
        case SimProfileOperation::DISABLE: {
            const bool enable = operation == SimProfileOperation::SWITCH;
            const bool mep = access.simSupportsMep_ || (enable && access.simMepParameterAbsent_);
            // Neither caller flag selects refresh. Only enable carries a port in the MEP branch.
            auto body = Field("A0", iccid) + (mep && !access.simMepRefresh_ ? "810100" : "8101FF");
            if (enable && mep) {
                body += Field("82", ToHex(UnsignedBytes(static_cast<uint32_t>(command.simPort_))));
            }
            return Field(enable ? "BF31" : "BF32", body);
        }
        case SimProfileOperation::DELETE_PROFILE:
            return Field("BF33", iccid);
        case SimProfileOperation::NICKNAME:
            return Field("BF29", iccid + Field("90", text.size() <= RESPONSE_BYTES ? ToHex(text) : ""));
        case SimProfileOperation::RESET_MEMORY:
            return "BF3404820205A0";
        case SimProfileOperation::GET_SMDP:
        case SimProfileOperation::GET_SMDS:
            return Field("BF3C", {});
        case SimProfileOperation::SET_SMDP:
            return Field("BF3F", Field("0C", text.size() <= RESPONSE_BYTES ? ToHex(text) : ""));
        case SimProfileOperation::CANCEL_SESSION:
            return Field("BF41", Field("80", Identifier(text, /* swapDigits = */ false)) +
                Field("81", ToHex(UnsignedBytes(static_cast<uint32_t>(command.simOption_)))));
        default:
            return {};
    }
}

void DecodeProfileResponse(SimProfileOperation operation, const std::string &hex, SimProfileChangeResult &output)
{
    if (operation == SimProfileOperation::CANCEL_SESSION) {
        output.simResponse_ = hex;
        return;
    }
    const auto bytes = FromHex(hex);
    std::string_view remaining(bytes);
    SimCardNode root;
    if (!Next(remaining, root)) {
        return;
    }
    const auto field = Child(root, operation == SimProfileOperation::GET_SMDS ? 0x81 : 0x80);
    if (field.simEncoded_.empty()) {
        return;
    }
    if (operation == SimProfileOperation::GET_SMDS) {
        output.simResponse_ = std::string(field.simValue_);
    } else if (operation == SimProfileOperation::GET_SMDP) {
        if (!field.simValue_.empty()) {
            output.simResponse_ = ToHex(field.simValue_);
        }
    } else {
        output.simLegacy_.simCardEnumResult_ = Integer(field);
    }
}

std::string EncodeEuiccQuery(const SimEuiccQuery &query, bool supportsMep)
{
    switch (query.simRead_) {
        case SimEuiccRead::EID:
            return RequestBody("BF3E", "5A", "5C");
        case SimEuiccRead::INVENTORY:
            return RequestBody("BF2D", supportsMep ? "5A909192B79F709599BF769F24" : "5A909192B79F709599BF76", "5C");
        case SimEuiccRead::INFO2:
            return "BF2200";
        case SimEuiccRead::LIST:
            return RequestBody("BF28", Events(query.simArgument_));
        case SimEuiccRead::RETRIEVE_LIST:
            return RequestBody("BF2B", Events(query.simArgument_), "A0");
        case SimEuiccRead::RETRIEVE:
            return RequestBody("BF2B", Sequence(query.simArgument_), "A0");
        case SimEuiccRead::REMOVE:
            return RequestBody("BF30", Sequence(query.simArgument_));
        default:
            return {};
    }
}

bool DecodeEuiccBody(SimEuiccRead read, const std::string &hex, SimEuiccReadResult &output)
{
    const auto bytes = FromHex(hex);
    std::string_view remaining(bytes);
    SimCardNode root;
    if (!Next(remaining, root)) {
        return false;
    }
    switch (read) {
        case SimEuiccRead::EID:
            output.simEid_ = ToHex(Child(root, 0x5A).simValue_);
            return !output.simEid_.empty();
        case SimEuiccRead::INVENTORY:
            return DecodeInventory(Child(root, CONTAINER), output);
        case SimEuiccRead::INFO2:
            output.simInfo2_ = hex;
            return true;
        case SimEuiccRead::LIST:
        case SimEuiccRead::RETRIEVE_LIST:
        case SimEuiccRead::RETRIEVE:
            return DecodeNotices(read, root, output);
        case SimEuiccRead::REMOVE: {
            const auto code = Child(root, 0x80);
            if (code.simEncoded_.empty()) {
                return false;
            }
            output.simCardCode_ = Integer(code);
            return true;
        }
        default:
            return false;
    }
}
} // namespace OHOS::Telephony::MultiSim
