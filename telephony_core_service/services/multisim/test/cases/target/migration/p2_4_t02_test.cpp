/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "card/records/codec/plmn_tlv_codec.h"

namespace OHOS::Telephony::MultiSim::Test {
// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T02.PreservesCharacterizedBehavior
// business: PLMN 网络标识纯解析 / Preserves Characterized Behavior
// preconditions: 无会话与命令；纯函数对 hex BCD PLMN 字段解码
// level: component_integration
// entry_type: direct_component
// production_entry: DecodePlmn
// production_source: card/records/codec/plmn_tlv_codec.cpp
// call_chain: DecodePlmn → 字节级置换
// test_doubles: 无（纯解码，无外部依赖）
// assertions: EXPECT_EQ(DecodePlmn("64F001",0),"46010") | EXPECT_EQ(DecodePlmn("641000",0),"460001") | EXPECT_EQ(DecodePlmn("64F0",0),"") | EXPECT_EQ(DecodePlmn("F64001",0),"") | EXPECT_EQ(DecodePlmn("",0),"")
// breakpoints: card/records/codec/plmn_tlv_codec.cpp#DecodePlmn
// coverage_boundary: 真实 PLMN/SPDI/OPL/EHPLMN EF 与产品读取 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T02, PreservesCharacterizedBehavior)
{
    // Two-digit MNC: the third MNC digit 'F' is padding and is skipped.
    EXPECT_EQ(DecodePlmn("64F001", 0), "46010");
    // Three-digit MNC: the third MNC digit is not 'F' and is appended.
    EXPECT_EQ(DecodePlmn("641000", 0), "460001");
    // Truncation: fewer than six characters remain.
    EXPECT_EQ(DecodePlmn("64F0", 0), "");
    // Leading 'F' marks an unused field.
    EXPECT_EQ(DecodePlmn("F64001", 0), "");
    // Empty payload.
    EXPECT_EQ(DecodePlmn("", 0), "");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T02.TlvCursorMatchesLegacy
// business: TLV 带长度结构化数据纯解析 / SimTlvCursor Matches Legacy
// preconditions: 无会话与命令；无状态游标对 BER-TLV 字节流解析
// level: component_integration
// entry_type: direct_component
// production_entry: SimTlvCursor::Next
// production_source: card/records/codec/plmn_tlv_codec.cpp
// call_chain: SimTlvCursor::Next → ReadTagCode/ReadValueLength/ReadValue
// test_doubles: 无（纯解析，无外部依赖）
// assertions: 未知 tag 0x00/0xFF、length 越界、length 形式 0x80/0x82 均 Next()==false；正常/0x81 两字节/连续字段逐字段校验
// breakpoints: card/records/codec/plmn_tlv_codec.cpp#SimTlvCursor::Next
// coverage_boundary: 真实 SPDI/USIM EF 与产品读取 NOT_RUN；ASN.1 复用 utils/codec
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T02, TlvCursorMatchesLegacy)
{
    // Unknown tags 0x00 and 0xFF stop the iteration.
    EXPECT_FALSE(SimTlvCursor(std::vector<uint8_t> {0x00, 0x01, 0x41}).Next());
    EXPECT_FALSE(SimTlvCursor(std::vector<uint8_t> {0xFF, 0x01, 0x41}).Next());
    // Length exceeding the remaining bytes is truncated.
    EXPECT_FALSE(SimTlvCursor(std::vector<uint8_t> {0x12, 0x34, 0x56}).Next());
    // Unsupported length forms 0x80 and 0x82..0xFF stop the iteration.
    EXPECT_FALSE(SimTlvCursor(std::vector<uint8_t> {0x01, 0x80, 0x41}).Next());
    EXPECT_FALSE(SimTlvCursor(std::vector<uint8_t> {0x01, 0x82, 0x41}).Next());

    // One-byte tag with a short-form length.
    SimTlvCursor shortField(std::vector<uint8_t> {0x01, 0x02, 0x41, 0x42});
    ASSERT_TRUE(shortField.Next());
    EXPECT_EQ(shortField.ReadTagCode(), 1);
    EXPECT_EQ(shortField.ReadValueLength(), 2);
    std::vector<uint8_t> value;
    ASSERT_TRUE(shortField.ReadValue(value));
    EXPECT_EQ(value, (std::vector<uint8_t> {0x41, 0x42}));

    // Two-byte length form 0x81 followed by one length byte.
    SimTlvCursor longField(std::vector<uint8_t> {0x01, 0x81, 0x02, 0x41, 0x42});
    ASSERT_TRUE(longField.Next());
    EXPECT_EQ(longField.ReadValueLength(), 2);
    ASSERT_TRUE(longField.ReadValue(value));
    EXPECT_EQ(value, (std::vector<uint8_t> {0x41, 0x42}));

    // Consecutive fields advance one tag-length-value each call.
    SimTlvCursor multiField(std::vector<uint8_t> {0x01, 0x01, 0x41, 0x02, 0x01, 0x42});
    ASSERT_TRUE(multiField.Next());
    EXPECT_EQ(multiField.ReadTagCode(), 1);
    ASSERT_TRUE(multiField.ReadValue(value));
    EXPECT_EQ(value, (std::vector<uint8_t> {0x41}));
    ASSERT_TRUE(multiField.Next());
    EXPECT_EQ(multiField.ReadTagCode(), 2);
    ASSERT_TRUE(multiField.ReadValue(value));
    EXPECT_EQ(value, (std::vector<uint8_t> {0x42}));
    EXPECT_FALSE(multiField.Next());

    // Empty and odd-length hexadecimal streams yield no bytes.
    EXPECT_FALSE(SimTlvCursor(std::string("")).Next());
    EXPECT_FALSE(SimTlvCursor(std::string("12345")).Next());
}
} // namespace OHOS::Telephony::MultiSim::Test
