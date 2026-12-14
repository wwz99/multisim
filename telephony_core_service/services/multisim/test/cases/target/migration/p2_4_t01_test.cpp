/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include <gtest/gtest.h>

#include <string>

#include "card/records/codec/cphs_codec.h"

namespace OHOS::Telephony::MultiSim::Test {
// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T01.PreservesCharacterizedBehavior
// business: CPHS 7-bit 网络名 / Preserves Characterized Behavior
// preconditions: 无会话与命令；纯函数对十六进制 CPHS 负载解码
// level: component_integration
// entry_type: direct_component
// production_entry: DecodeCphsName
// production_source: card/records/codec/cphs_codec.cpp
// call_chain: DecodeCphsName → DecodeCodeUnit → AppendUtf8
// test_doubles: 无（纯解码，无外部依赖）
// assertions: EXPECT_EQ(DecodeCphsName("41FF0042"), "A") | EXPECT_EQ(DecodeCphsName("1B6542"), "€B") | EXPECT_EQ(DecodeCphsName("1B1B42"), " B") | EXPECT_EQ(DecodeCphsName("410"), "A") | EXPECT_EQ(DecodeCphsName("FF41"), "")
// breakpoints: card/records/codec/cphs_codec.cpp#DecodeCphsName | card/records/codec/cphs_codec.cpp#DecodeCodeUnit
// coverage_boundary: 真实 SPN EF、产品 CPHS 读取；号码/UCS/GSM7 解码仍为 T3 缺口
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T01, PreservesCharacterizedBehavior)
{
    // The five frozen vectors are the byte-level Oracle carried over from the
    // Legacy SimRecordsCodec.CphsNameTerminatesAtFirstPaddingByte contract.
    // First 0xFF padding byte stops decoding and drops the remaining payload.
    EXPECT_EQ(DecodeCphsName("41FF0042"), "A");
    // Extended escape: 0x1B selects the extension table, 0x65 maps to €.
    EXPECT_EQ(DecodeCphsName("1B6542"), "€B");
    // Consecutive escape: the second 0x1B is the extension table space entry.
    EXPECT_EQ(DecodeCphsName("1B1B42"), " B");
    // Odd trailing nibble has no second hexadecimal character and is ignored.
    EXPECT_EQ(DecodeCphsName("410"), "A");
    // Padding as the very first byte yields an empty name.
    EXPECT_EQ(DecodeCphsName("FF41"), "");
    // Empty payload yields an empty name.
    EXPECT_EQ(DecodeCphsName(""), "");
    // Plain default-alphabet bytes decode without escape or padding handling.
    EXPECT_EQ(DecodeCphsName("436174"), "Cat");
    // Escape followed by a non-extension code unit keeps the default value.
    EXPECT_EQ(DecodeCphsName("1B6541"), "€A");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T01.Gsm7bitDecodeMatchesLegacy
// business: GSM 7-bit 解包 / Gsm7bitDecode Matches Legacy
// preconditions: 无会话与命令；纯函数对打包 septet 解包
// level: component_integration
// entry_type: direct_component
// production_entry: Gsm7bitDecode
// production_source: card/records/codec/cphs_codec.cpp
// call_chain: Gsm7bitDecode → kDefaultAlphabet → AppendUtf8
// test_doubles: 无（纯解码，无外部依赖）
// assertions: EXPECT_EQ(Gsm7bitDecode({0x41},1,0),"A") | EXPECT_EQ(Gsm7bitDecode({0x41,0xE1,0x10},3,0),"ABC") | EXPECT_EQ(Gsm7bitDecode({0x41,0x21},2,7),"A")
// breakpoints: card/records/codec/cphs_codec.cpp#Gsm7bitDecode
// coverage_boundary: 真实 SPN/PNN EF 与产品读取 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T01, Gsm7bitDecodeMatchesLegacy)
{
    // Legacy septet unpacking is least-significant-bit first.
    const uint8_t single[] = {0x41};
    EXPECT_EQ(Gsm7bitDecode(single, sizeof(single), 0x00), "A");
    const uint8_t abc[] = {0x41, 0xE1, 0x10};
    EXPECT_EQ(Gsm7bitDecode(abc, sizeof(abc), 0x00), "ABC");
    // state low four bits == 7 drops the trailing filler septet.
    const uint8_t padded[] = {0x41, 0x21};
    EXPECT_EQ(Gsm7bitDecode(padded, sizeof(padded), 0x07), "A");
    // Eight-septet payload locks the left == CHAR_GSM_7BIT branch, which must
    // read bits 1..7 rather than only bit 7 of the current byte.
    const uint8_t eightSeptets[] = {0xc1, 0x60, 0x30, 0x18, 0x0c, 0x06, 0x83};
    EXPECT_EQ(Gsm7bitDecode(eightSeptets, sizeof(eightSeptets), 0x00), "AAAAAAAA");
    EXPECT_EQ(Gsm7bitDecode(nullptr, 0, 0x00), "");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T01.NumberDecodeMatchesLegacy
// business: BCD 号码解码 / NumberDecode Matches Legacy
// preconditions: 无会话与命令；纯函数对 BCD 号码解码
// level: component_integration
// entry_type: direct_component
// production_entry: NumberDecode
// production_source: card/records/codec/cphs_codec.cpp
// call_chain: NumberDecode → DecodeBcdDigits → BcdNibbleToChar
// test_doubles: 无（纯解码，无外部依赖）
// assertions: EXPECT_EQ(NumberDecode({0x81,0x21,0x43},3,0,3,Adn),"1234") | EXPECT_EQ(NumberDecode({0x91,0x21,0x43},3,0,3,Adn),"+1234") | EXPECT_EQ(NumberDecode({0x81,0x1A,0x32,0xFB},4,0,4,Adn),"*123#")
// breakpoints: card/records/codec/cphs_codec.cpp#NumberDecode
// coverage_boundary: 真实电话簿/号码 EF 与产品读取 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T01, NumberDecodeMatchesLegacy)
{
    // 0x81 is the unknown/national flag; 0x91 is international and prepends '+'.
    const uint8_t national[] = {0x81, 0x21, 0x43};
    EXPECT_EQ(NumberDecode(national, sizeof(national), 0, sizeof(national), BcdNumberType::Adn), "1234");
    const uint8_t international[] = {0x91, 0x21, 0x43};
    EXPECT_EQ(NumberDecode(international, sizeof(international), 0, sizeof(international), BcdNumberType::Adn), "+1234");
    // 0x0A maps to '*' in the ADN extension alphabet, and 0xF padding stops.
    const uint8_t extension[] = {0x81, 0x1A, 0x32, 0xFB};
    EXPECT_EQ(NumberDecode(extension, sizeof(extension), 0, sizeof(extension), BcdNumberType::Adn), "*123#");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T01.ParseSpnMatchesLegacy
// business: SPN 解码 / ParseSpn Matches Legacy
// preconditions: 无会话与命令；纯函数对十六进制 SPN 负载解码
// level: component_integration
// entry_type: direct_component
// production_entry: ParseSpn
// production_source: card/records/codec/cphs_codec.cpp
// call_chain: ParseSpn → DecodeCphsName | HexStringToBytes
// test_doubles: 无（纯解码，无外部依赖）
// assertions: EXPECT_EQ(ParseSpn("41FF0042",OperatorName),"A") | EXPECT_EQ(ParseSpn("000041",General),"@A") | EXPECT_EQ(ParseSpn("008041",General),"")
// breakpoints: card/records/codec/cphs_codec.cpp#ParseSpn
// coverage_boundary: 真实 SPN EF、UCS2/Chinese 编码与产品读取 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T01, ParseSpnMatchesLegacy)
{
    // CPHS branches decode the raw hexadecimal payload through the 7-bit path.
    EXPECT_EQ(ParseSpn("41FF0042", SpnStatus::OperatorName), "A");
    EXPECT_EQ(ParseSpn("41FF0042", SpnStatus::OperatorNameShort), "A");
    // General branch: the skipped display byte is 0x00 and the coding-scheme
    // byte 0x00 is itself decoded as the default alphabet's '@' by Legacy.
    EXPECT_EQ(ParseSpn("000041", SpnStatus::General), "@A");
    // UCS coding scheme (0x81) dispatches through DecodeUcsName to "中".
    EXPECT_EQ(ParseSpn("0081019CAD", SpnStatus::General), "中");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T01.UcsDecodeMatchesLegacy
// business: UCS 中文解码 / UcsDecodeMatchesLegacy
// preconditions: 无会话与命令；纯函数对 UCS 编码字段解码
// level: component_integration
// entry_type: direct_component
// production_entry: DecodeUcsName
// production_source: card/records/codec/cphs_codec.cpp
// call_chain: DecodeUcsName → CharsToUtf16/DecodeUcs2/DecodeUcsWide → Utf16ToUtf8
// test_doubles: 无（纯解码，无外部依赖）
// assertions: EXPECT_EQ(DecodeUcsName({0x80,0x4E,0x2D},0,3),"中") | EXPECT_EQ(DecodeUcsName({0x81,0x01,0x9C,0xAD},0,4),"中") | EXPECT_EQ(DecodeUcsName({0x82,0x01,0x4E,0x00,0xAD},0,5),"中")
// breakpoints: card/records/codec/cphs_codec.cpp#DecodeUcsName | card/records/codec/cphs_codec.cpp#DecodeUcs2
// coverage_boundary: 真实 UCS2/UCS2-80/中文 SPN 与产品读取 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T01, UcsDecodeMatchesLegacy)
{
    // CHINESE_FLAG 0x80: raw UTF-16BE "中" (U+4E2D).
    const uint8_t chinese[] = {0x80, 0x4E, 0x2D};
    EXPECT_EQ(DecodeUcsName(chinese, 0, sizeof(chinese)), "中");
    // UCS_FLAG 0x81: UCS2 with base byte 0x9C and code unit 0xAD.
    const uint8_t ucs2[] = {0x81, 0x01, 0x9C, 0xAD};
    EXPECT_EQ(DecodeUcsName(ucs2, 0, sizeof(ucs2)), "中");
    // UCS_WIDE_FLAG 0x82: UCS2-80 with base 0x4E00 and code unit 0xAD.
    const uint8_t ucsWide[] = {0x82, 0x01, 0x4E, 0x00, 0xAD};
    EXPECT_EQ(DecodeUcsName(ucsWide, 0, sizeof(ucsWide)), "中");
    // Non-UCS coding scheme falls back to the CPHS 7-bit default alphabet.
    const uint8_t gsm[] = {0x00, 0x41};
    EXPECT_EQ(DecodeUcsName(gsm, 0, sizeof(gsm)), "@A");
}
} // namespace OHOS::Telephony::MultiSim::Test
