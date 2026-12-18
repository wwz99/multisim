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
 * Target compatibility and characterization tests for P2.4-T02 (BCD PLMN
 * decoding and SIM TLV stream parsing). Exercises the production decoders
 * directly with shared Legacy-recorded inputs and edge-case boundaries.
 */
#include <gtest/gtest.h>

#include <climits>
#include <cstdint>
#include <string>
#include <vector>

#include "../../shared/codec_compatibility_scenario.h"
#include "card/records/codec/plmn_tlv_codec.h"

namespace OHOS::Telephony::MultiSim::Test {
// SIM_TEST_FLOW_BEGIN
// id: TargetCodecCompatibility.PlmnTlvDecode
// business: PLMN 与 TLV 纯解析 / 与 Legacy 同输入逐行比对
// preconditions: 无外部状态；直接传入共享场景固定向量（含 5/6 位 PLMN、未知 tag、单/双字节长度、00/FF 停止、截断及非法十六进制事实行）和 600 组固定种子输入
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimTlvCursor::Next
// production_source: card/records/codec/plmn_tlv_codec.cpp
// call_chain: SimTlvCursor::Next → DecodeBcdPlmn → SimTlvCursor::GetTagCode → SimTlvCursor::GetValueLength → SimTlvCursor::GetValue
// test_doubles: 无；纯函数与值对象直测，期望值取自同场景真实 Legacy 执行
// assertions: 逐行核对 PLMN 文本、TLV 标签、长度、值及在截断与结束标签处的停止位置
// breakpoints: card/records/codec/plmn_tlv_codec.cpp#SimTlvCursor::Next
// coverage_boundary: 仅覆盖 Target PLMN/TLV 纯解析；共享 ASN.1 维持 utils/codec 原归属，消费者接入与原生编译归后续任务
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetCodecCompatibility, PlmnTlvDecode)
{
    SimGuard::ExercisePlmnTlvDecodeCompatibility(SimGuard::BehaviorSide::Target,
        [](const SimGuard::PlmnDecodeInput &input) {
            return DecodeBcdPlmn(input.simHex_, input.simOffset_);
        },
        [](const std::string &hex) {
            SimTlvCursor cursor(hex);
            std::string fields;
            while (cursor.Next()) {
                std::vector<uint8_t> value;
                cursor.GetValue(value);
                fields += std::to_string(cursor.GetTagCode()) + ":" + std::to_string(cursor.GetValueLength()) + ":" +
                    SimGuard::BehaviorHex(std::string(value.begin(), value.end())) + ";";
            }
            return fields;
        });
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T02.DecodesPlmnBoundariesAndOverflowOffsets
// business: P2.4-T02 PLMN 偏移边界、填充与有符号溢出防护专项验证
// preconditions: 无外部状态；构造合法 5/6 位 PLMN、首字节 F 填充、小写 f、截断、负偏移与 INT_MAX 偏移输入
// level: production_function_unit
// entry_type: direct_function
// production_entry: DecodeBcdPlmn
// production_source: card/records/codec/plmn_tlv_codec.cpp
// call_chain: DecodeBcdPlmn
// test_doubles: 无；直接调用 Target PLMN 解码函数
// assertions: 核对 5/6 位解码结果、首字节 F 空返、截断空返、负偏移与 INT_MAX/INT_MIN 偏移不溢出且返回空串
// breakpoints: card/records/codec/plmn_tlv_codec.cpp#DecodeBcdPlmn
// coverage_boundary: 仅覆盖 DecodeBcdPlmn 边界与防溢出语义；不含 EF_PLMN 记录表读取与产品编译
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T02, DecodesPlmnBoundariesAndOverflowOffsets)
{
    EXPECT_EQ(DecodeBcdPlmn("64F010", 0), "46001");
    EXPECT_EQ(DecodeBcdPlmn("130014", 0), "310410");
    EXPECT_EQ(DecodeBcdPlmn("64F01064F070", 6), "46007");
    EXPECT_EQ(DecodeBcdPlmn("FFFFFF", 0), "");
    EXPECT_EQ(DecodeBcdPlmn("F4F010", 0), "");
    EXPECT_EQ(DecodeBcdPlmn("64F01", 0), "");
    EXPECT_EQ(DecodeBcdPlmn("", 0), "");

    // Lowercase 'f' is not treated as uppercase 'F' padding in Legacy SIMUtils::BcdPlmnConvertToString.
    EXPECT_EQ(DecodeBcdPlmn("64f010", 0), "46001f");

    // Negative and extreme signed int offsets must never overflow or throw.
    EXPECT_EQ(DecodeBcdPlmn("64F010", -1), "");
    EXPECT_EQ(DecodeBcdPlmn("64F010", INT_MIN), "");
    EXPECT_EQ(DecodeBcdPlmn("64F010", INT_MAX), "");
    EXPECT_EQ(DecodeBcdPlmn("64F010", INT_MAX - 2), "");
    EXPECT_EQ(DecodeBcdPlmn("64F010", 1), "");
    EXPECT_EQ(DecodeBcdPlmn("64F010", 6), "");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T02.ParsesTlvBinaryAndBoundaryStreams
// business: P2.4-T02 TLV 字节流构造、最大双字节长度、未知标签及终止后访问器安全验证
// preconditions: 无外部状态；构造二进制向量 TLV、255 字节 0x81 扩展长度、0x80/0x82 非法长度、00/FF 停止标签、截断与奇数十六进制流
// level: production_function_unit
// entry_type: direct_function
// production_entry: SimTlvCursor::Next
// production_source: card/records/codec/plmn_tlv_codec.cpp
// call_chain: SimTlvCursor::Next → SimTlvCursor::GetTagCode → SimTlvCursor::GetValueLength → SimTlvCursor::GetValue
// test_doubles: 无；直接调用 Target SimTlvCursor
// assertions: 核对字节流构造、0x01/0xFE 未知标签、255 字节长载荷、非法长度与截断终止以及终止前后访问器返回安全值
// breakpoints: card/records/codec/plmn_tlv_codec.cpp#SimTlvCursor::Next
// coverage_boundary: 仅覆盖 Target SimTlvCursor 边界；共享 ASN.1 维持 utils/codec 原归属，消费者联验与原生编译归后续任务
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T02, ParsesTlvBinaryAndBoundaryStreams)
{
    // Accessors are safe before the first Next().
    SimTlvCursor emptyCursor(std::vector<uint8_t> {});
    EXPECT_EQ(emptyCursor.GetTagCode(), SimTlvCursor::INVALID_TAG_CODE);
    EXPECT_EQ(emptyCursor.GetValueLength(), 0U);
    std::vector<uint8_t> value = {0xAA};
    emptyCursor.GetValue(value);
    EXPECT_TRUE(value.empty());
    EXPECT_FALSE(emptyCursor.Next());

    // Binary stream with boundary unknown tags (0x01, 0xFE), a 255-byte 0x81 extended length field, and 0x00 stop tag.
    std::vector<uint8_t> stream = {0x01, 0x02, 0x11, 0x22, 0xFE, 0x81, 0xFF};
    for (uint16_t index = 0; index < 255U; ++index) {
        stream.push_back(static_cast<uint8_t>(index & 0xFFU));
    }
    stream.push_back(0x00);
    stream.push_back(0x01);
    stream.push_back(0xAA);

    SimTlvCursor binaryCursor(stream);
    ASSERT_TRUE(binaryCursor.Next());
    EXPECT_EQ(binaryCursor.GetTagCode(), 0x01);
    EXPECT_EQ(binaryCursor.GetValueLength(), 2U);
    binaryCursor.GetValue(value);
    EXPECT_EQ(value, (std::vector<uint8_t> {0x11, 0x22}));

    ASSERT_TRUE(binaryCursor.Next());
    EXPECT_EQ(binaryCursor.GetTagCode(), 0xFE);
    EXPECT_EQ(binaryCursor.GetValueLength(), 255U);
    binaryCursor.GetValue(value);
    ASSERT_EQ(value.size(), 255U);
    EXPECT_EQ(value.front(), 0x00U);
    EXPECT_EQ(value.back(), 0xFEU);

    // 0x00 stops iteration and resets accessors safely; repeated Next() remains false.
    EXPECT_FALSE(binaryCursor.Next());
    EXPECT_EQ(binaryCursor.GetTagCode(), SimTlvCursor::INVALID_TAG_CODE);
    EXPECT_EQ(binaryCursor.GetValueLength(), 0U);
    binaryCursor.GetValue(value);
    EXPECT_TRUE(value.empty());
    EXPECT_FALSE(binaryCursor.Next());

    // Unsupported length encodings (0x80, 0x82) and truncated payload terminate cleanly.
    SimTlvCursor unsupportedLen(std::vector<uint8_t> {0xA0, 0x82, 0x00, 0x01, 0x55});
    EXPECT_FALSE(unsupportedLen.Next());
    EXPECT_EQ(unsupportedLen.GetTagCode(), SimTlvCursor::INVALID_TAG_CODE);

    SimTlvCursor truncatedValue(std::vector<uint8_t> {0xA0, 0x81, 0x05, 0x01, 0x02});
    EXPECT_FALSE(truncatedValue.Next());
    EXPECT_EQ(truncatedValue.GetTagCode(), SimTlvCursor::INVALID_TAG_CODE);
    truncatedValue.GetValue(value);
    EXPECT_TRUE(value.empty());

    // Trailing 0x81 with no subsequent byte matches TagService::Next() zero-length behavior.
    SimTlvCursor trailingExtendedLen(std::vector<uint8_t> {0x80, 0x81});
    ASSERT_TRUE(trailingExtendedLen.Next());
    EXPECT_EQ(trailingExtendedLen.GetTagCode(), 0x80);
    EXPECT_EQ(trailingExtendedLen.GetValueLength(), 0U);
    trailingExtendedLen.GetValue(value);
    EXPECT_TRUE(value.empty());
    EXPECT_FALSE(trailingExtendedLen.Next());

    // Odd-length hex text yields no fields.
    SimTlvCursor oddHex("80011");
    EXPECT_FALSE(oddHex.Next());
}
} // namespace OHOS::Telephony::MultiSim::Test
