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
 * Legacy side of the codec compatibility scenarios. Every callback calls the
 * original production function with the original platform string helpers.
 */
#include "../shared/codec_compatibility_scenario.h"

#include <algorithm>
#include <cstdint>
#include <list>
#include <memory>
#include <vector>

#include "asn1_builder.h"
#include "asn1_decoder.h"
#include "asn1_node.h"
#include "sim_number_decode.h"
#include "sim_utils.h"
#include "tag_service.h"
#include "telephony_errors.h"

namespace {
using namespace OHOS::Telephony;

/**
 * @brief Copies test bytes into the shared buffer type used by the original entries.
 * @param[in] bytes Field content; an empty field still yields a non-null buffer.
 * @return Buffer of exactly the field size, or one byte for an empty field.
 */
std::shared_ptr<unsigned char> LegacyBuffer(const std::string &bytes)
{
    std::shared_ptr<unsigned char> buffer(new unsigned char[std::max<size_t>(bytes.size(), 1)](),
        std::default_delete<unsigned char[]>());
    std::copy(bytes.begin(), bytes.end(), buffer.get());
    return buffer;
}

TEST(LegacyCodecCompatibility, NumberDecode)
{
    SimGuard::ExerciseNumberDecodeCompatibility(SimGuard::BehaviorSide::Legacy,
        [](const SimGuard::NumberDecodeInput &input) {
            return SimNumberDecode::BCDConvertToString(LegacyBuffer(input.simBytes_),
                static_cast<int>(input.simBytes_.size()), input.simOffset_, input.simLength_,
                input.simAlphabet_ == SimGuard::NumberAlphabet::Adn ? SimNumberDecode::BCD_TYPE_ADN :
                SimNumberDecode::BCD_TYPE_CALLER);
        });
}

/**
 * @brief Characterizes Legacy SimNumberDecode::NumberConvertToBCD across ADN, Caller, length prefix, and error paths.
 */
TEST(LegacyCodecCompatibility, NumberEncode)
{
    auto encode = [](const std::string &number, bool includeLength, int extType) {
        std::vector<uint8_t> encoded;
        const bool ok = SimNumberDecode::NumberConvertToBCD(number, encoded, includeLength, extType);
        return std::pair<bool, std::vector<uint8_t>> {ok, encoded};
    };

    // Even and odd digit counts with default ADN extension and no length byte.
    EXPECT_EQ(encode("1234567890", false, SimNumberDecode::BCD_TYPE_ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x81, 0x21, 0x43, 0x65, 0x87, 0x09}}));
    EXPECT_EQ(encode("12345", false, SimNumberDecode::BCD_TYPE_ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x81, 0x21, 0x43, 0xF5}}));

    // Leading or embedded '+' sets the international TON/NPI flag (0x91) and omits '+' from nibbles.
    EXPECT_EQ(encode("+861234567", false, SimNumberDecode::BCD_TYPE_ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x91, 0x68, 0x21, 0x43, 0x65, 0xF7}}));
    EXPECT_EQ(encode("#31#+123", false, SimNumberDecode::BCD_TYPE_ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x91, 0x3B, 0xB1, 0x21, 0xF3}}));

    // includeLen prepends raw character count minus one when '+' is present.
    EXPECT_EQ(encode("+86123", true, SimNumberDecode::BCD_TYPE_ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x05, 0x91, 0x68, 0x21, 0xF3}}));
    EXPECT_EQ(encode("", true, SimNumberDecode::BCD_TYPE_ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x00, 0x81}}));
    EXPECT_EQ(encode("", false, SimNumberDecode::BCD_TYPE_ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x81}}));

    // ADN ("*#,N;") vs Caller ("*#abc") extension nibbles 0xA..0xE.
    EXPECT_EQ(encode("*#,N;", false, SimNumberDecode::BCD_TYPE_ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x81, 0xBA, 0xDC, 0xFE}}));
    EXPECT_EQ(encode("*#abc", false, SimNumberDecode::BCD_TYPE_CALLER),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x81, 0xBA, 0xDC, 0xFE}}));

    // Illegal character and unknown extension type fail while keeping already-pushed prefix bytes.
    const auto invalidChar = encode("12X4", false, SimNumberDecode::BCD_TYPE_ADN);
    EXPECT_FALSE(invalidChar.first);
    EXPECT_EQ(invalidChar.second, (std::vector<uint8_t> {0x81, 0x21}));

    const auto unknownExt = encode("12*", false, 99);
    EXPECT_FALSE(unknownExt.first);
    EXPECT_EQ(unknownExt.second, (std::vector<uint8_t> {0x81, 0x21}));
}

TEST(LegacyCodecCompatibility, CphsNameDecode)
{
    SimGuard::ExerciseCphsNameDecodeCompatibility(SimGuard::BehaviorSide::Legacy,
        [](const std::string &hex) { return SIMUtils::Cphs7bitConvertToString(hex); });
}

TEST(LegacyCodecCompatibility, NameDecode)
{
    SimGuard::ExerciseNameDecodeCompatibility(SimGuard::BehaviorSide::Legacy,
        [](const SimGuard::NameDecodeInput &input) -> std::string {
            const int size = static_cast<int>(input.simData_.size());
            const auto buffer = LegacyBuffer(input.simData_);
            if (input.simEncoding_ == SimGuard::NameEncoding::Packed7Bit) {
                return SIMUtils::Gsm7bitConvertToString(buffer.get(), size,
                    static_cast<unsigned char>(input.simParameter_));
            }
            return SIMUtils::DiallingNumberStringFieldConvertToString(buffer, input.simParameter_, size, 0);
        });
}

TEST(LegacyCodecCompatibility, PlmnTlvDecode)
{
    SimGuard::ExercisePlmnTlvDecodeCompatibility(SimGuard::BehaviorSide::Legacy,
        [](const SimGuard::PlmnDecodeInput &input) {
            return SIMUtils::BcdPlmnConvertToString(input.simHex_, input.simOffset_);
        },
        [](const std::string &hex) {
            TagService reader(hex);
            std::string fields;
            while (reader.Next()) {
                std::vector<uint8_t> value;
                reader.GetValue(value);
                fields += std::to_string(reader.GetTagCode()) + ":" + std::to_string(reader.GetLength()) + ":" +
                    SimGuard::BehaviorHex(std::string(value.begin(), value.end())) + ";";
            }
            return fields;
        });
}

TEST(LegacyCodecCompatibility, Asn1MalformedAndPartialData)
{
    // Long-form tag (0xBF20) with multi-byte length (0x81 0x06) containing one valid child (0x80 0x01 0x2A)
    // followed by a truncated bad child (0x80 0x04 0x99).
    const std::vector<uint8_t> constructedWithBadTail = {0xBF, 0x20, 0x81, 0x06, 0x80, 0x01, 0x2A, 0x80, 0x04, 0x99};
    Asn1Decoder decoder(constructedWithBadTail, 0, static_cast<uint32_t>(constructedWithBadTail.size()));
    ASSERT_TRUE(decoder.Asn1HasNextNode());
    auto root = decoder.Asn1NextNode();
    ASSERT_NE(root, nullptr);
    EXPECT_EQ(root->GetNodeTag(), 0xBF20U);

    // Child parsing stops at the malformed node, preserves already parsed children, and still returns success.
    std::list<std::shared_ptr<Asn1Node>> children;
    EXPECT_EQ(root->Asn1GetChildren(0x80U, children), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(children.size(), 1U);
    EXPECT_EQ(children.front()->Asn1AsInteger(), 0x2A);

    // Asn1AsInteger returns -1 on constructed nodes, empty primitive nodes, or integers wider than 4 bytes.
    EXPECT_EQ(root->Asn1AsInteger(), -1);
    const std::vector<uint8_t> emptyPrimitive = {0x81, 0x00};
    Asn1Decoder emptyPrimDecoder(emptyPrimitive, 0, static_cast<uint32_t>(emptyPrimitive.size()));
    auto emptyPrimNode = emptyPrimDecoder.Asn1NextNode();
    ASSERT_NE(emptyPrimNode, nullptr);
    EXPECT_EQ(emptyPrimNode->Asn1AsInteger(), -1);
    const std::vector<uint8_t> wideInteger = {0x81, 0x05, 0x01, 0x02, 0x03, 0x04, 0x05};
    Asn1Decoder wideIntDecoder(wideInteger, 0, static_cast<uint32_t>(wideInteger.size()));
    auto wideIntNode = wideIntDecoder.Asn1NextNode();
    ASSERT_NE(wideIntNode, nullptr);
    EXPECT_EQ(wideIntNode->Asn1AsInteger(), -1);

    // Out-of-bounds length and truncated 4-byte length headers return nullptr.
    const std::vector<uint8_t> truncatedPayload = {0x80, 0x05, 0x01, 0x02};
    Asn1Decoder truncDecoder(truncatedPayload, 0, static_cast<uint32_t>(truncatedPayload.size()));
    EXPECT_EQ(truncDecoder.Asn1NextNode(), nullptr);

    const std::vector<uint8_t> truncatedLongLength = {0x80, 0x84, 0x00, 0x01};
    Asn1Decoder truncLenDecoder(truncatedLongLength, 0, static_cast<uint32_t>(truncatedLongLength.size()));
    EXPECT_EQ(truncLenDecoder.Asn1NextNode(), nullptr);

    const std::vector<uint8_t> fourByteZeroLength = {0x80, 0x84, 0x00, 0x00, 0x00, 0x01, 0x5A};
    Asn1Decoder fourByteLenDecoder(fourByteZeroLength, 0, static_cast<uint32_t>(fourByteZeroLength.size()));
    auto fourByteLenNode = fourByteLenDecoder.Asn1NextNode();
    ASSERT_NE(fourByteLenNode, nullptr);
    EXPECT_EQ(fourByteLenNode->Asn1AsInteger(), 0x5A);

    // Out-of-bounds decoder range yields no nodes.
    Asn1Decoder outOfRangeDecoder(fourByteZeroLength, 0, static_cast<uint32_t>(fourByteZeroLength.size() + 1));
    EXPECT_FALSE(outOfRangeDecoder.Asn1HasNextNode());
    EXPECT_EQ(outOfRangeDecoder.Asn1NextNode(), nullptr);

    // Asn1Builder rejects >255 children and any child whose encoded length exceeds 10240 bytes.
    Asn1Builder validBuilder(0xBF20U);
    EXPECT_EQ(validBuilder.Asn1AddChildAsInteger(0x80U, 7U), TELEPHONY_ERR_SUCCESS);
    auto builtValid = validBuilder.Asn1Build();
    ASSERT_NE(builtValid, nullptr);

    Asn1Builder tooManyChildren(0xBF20U);
    for (uint32_t index = 0; index < 256U; ++index) {
        EXPECT_EQ(tooManyChildren.Asn1AddChildAsInteger(0x80U, index), TELEPHONY_ERR_SUCCESS);
    }
    EXPECT_EQ(tooManyChildren.Asn1Build(), nullptr);

    Asn1Builder oversizedChild(0xBF20U);
    const std::vector<uint8_t> largePayload(10241U, 0xAB);
    EXPECT_EQ(oversizedChild.Asn1AddChildAsBytes(0x80U, largePayload, static_cast<uint32_t>(largePayload.size())),
        TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(oversizedChild.Asn1Build(), nullptr);
}
} // namespace
