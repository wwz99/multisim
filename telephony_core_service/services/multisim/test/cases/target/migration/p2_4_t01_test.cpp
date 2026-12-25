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
 * Target compatibility and characterization tests for P2.4-T01 (CPHS 7-bit,
 * packed GSM 7-bit, UCS2 0x80/0x81/0x82, and BCD dialling-number codecs).
 * Exercises the production decoders directly with shared Legacy-recorded
 * inputs and boundary cases.
 */
#include <gtest/gtest.h>

#include <climits>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../../shared/codec_compatibility_scenario.h"
#include "card/records/codec/cphs_codec.h"
#include "card/records/codec/gsm_ucs_name_codec.h"
#include "card/records/codec/number_bcd_codec.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/**
 * @brief Views a byte string as an unsigned byte pointer for pure codec entry points.
 * @param[in] rawBytes Contiguous raw byte storage.
 * @return Pointer to the first byte, or null when @p rawBytes is empty.
 */
const uint8_t *BytePointerOf(const std::string &rawBytes)
{
    return rawBytes.empty() ? nullptr : reinterpret_cast<const uint8_t *>(rawBytes.data());
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: TargetCodecCompatibility.NumberDecode
// business: 号码 BCD 解码 / 与 Legacy 同输入逐行比对
// preconditions: 无外部状态；直接传入共享场景的固定向量（含 FF 填充、非法半字节、越界与加号规则）和 600 组固定种子输入
// level: production_function_unit
// entry_type: direct_function
// production_entry: DecodeBcdNumber
// production_source: card/records/codec/number_bcd_codec.cpp
// call_chain: DecodeBcdNumber
// test_doubles: 无；纯函数直测，期望值取自同场景真实 Legacy 执行
// assertions: 逐行核对 ADN/Caller 字符表、FF 填充保留前缀、越界空返回及国际加号插入规则
// breakpoints: card/records/codec/number_bcd_codec.cpp#DecodeBcdNumber
// coverage_boundary: 仅覆盖 BCD 号码纯解码；消费者接入与原生编译分别归对应后续任务
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetCodecCompatibility, NumberDecode)
{
    SimGuard::ExerciseNumberDecodeCompatibility(SimGuard::BehaviorSide::Target,
        [](const SimGuard::NumberDecodeInput &input) {
            const auto alphabet = input.simAlphabet_ == SimGuard::NumberAlphabet::Adn ?
                SimNumberAlphabet::ADN : SimNumberAlphabet::CALLER;
            return DecodeBcdNumber(BytePointerOf(input.simBytes_), input.simBytes_.size(),
                input.simOffset_, input.simLength_, alphabet);
        });
}

// SIM_TEST_FLOW_BEGIN
// id: TargetCodecCompatibility.CphsNameDecode
// business: CPHS 七位名称解码 / 与 Legacy 同输入逐行比对
// preconditions: 无外部状态；直接传入共享场景固定向量与固定种子生成的十六进制文本
// level: production_function_unit
// entry_type: direct_function
// production_entry: DecodeCphs7BitName
// production_source: card/records/codec/cphs_codec.cpp
// call_chain: DecodeCphs7BitName
// test_doubles: 无；纯函数直测，期望值取自同场景真实 Legacy 执行
// assertions: 逐行核对 UTF-8 文本、首 FF 停止、扩展 ESC、连续 ESC、未配对半字节与超表跳过
// breakpoints: card/records/codec/cphs_codec.cpp#DecodeCphs7BitName
// coverage_boundary: 仅覆盖 CPHS 七位纯解码；SimFile 消费者联验归 P2.6-T04，原生编译归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetCodecCompatibility, CphsNameDecode)
{
    SimGuard::ExerciseCphsNameDecodeCompatibility(SimGuard::BehaviorSide::Target,
        [](const std::string &hex) { return DecodeCphs7BitName(hex); });
}

// SIM_TEST_FLOW_BEGIN
// id: TargetCodecCompatibility.NameDecode
// business: GSM7 压缩与 UCS2(0x80/0x81/0x82)/CPHS 拨号名解码 / 与 Legacy 同输入逐行比对
// preconditions: 无外部状态；直接传入共享场景的 GSM7 与 80/81/82/CPHS 固定向量及 600 组固定种子输入
// level: production_function_unit
// entry_type: direct_function
// production_entry: DecodeUcsOrCphsNameField
// production_source: card/records/codec/gsm_ucs_name_codec.cpp
// call_chain: DecodeUcsOrCphsNameField → DecodeCphs7BitName → DecodeGsm7BitName
// test_doubles: 无；纯函数直测，期望值取自同场景真实 Legacy 执行
// assertions: 逐行核对 GSM7 7 比特余位裁剪、80/81/82 内嵌 U+0000 截断、尾部 U+FFFF 裁剪及空结果回退 CPHS
// breakpoints: card/records/codec/gsm_ucs_name_codec.cpp#DecodeUcsOrCphsNameField | card/records/codec/gsm_ucs_name_codec.cpp#DecodeGsm7BitName
// coverage_boundary: 仅覆盖 GSM7/UCS/CPHS 纯解码；SPN/ADN 消费者联验分别归 P2.6-T04 与 P4.1
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetCodecCompatibility, NameDecode)
{
    SimGuard::ExerciseNameDecodeCompatibility(SimGuard::BehaviorSide::Target,
        [](const SimGuard::NameDecodeInput &input) -> std::string {
            const int size = static_cast<int>(input.simData_.size());
            const uint8_t *bytes = BytePointerOf(input.simData_);
            if (input.simEncoding_ == SimGuard::NameEncoding::Packed7Bit) {
                return DecodeGsm7BitName(bytes, size, static_cast<uint8_t>(input.simParameter_));
            }
            return DecodeUcsOrCphsNameField(bytes, input.simParameter_, size);
        });
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T01.PreservesCharacterizedBehavior
// business: P2.4-T01 CPHS 七位解码核心契约回归
// preconditions: 无外部状态；覆盖空串、首 FF、中段 FF、扩展 ESC、未映射 ESC、连续 ESC、未配对半字节与超表值
// level: production_function_unit
// entry_type: direct_function
// production_entry: DecodeCphs7BitName
// production_source: card/records/codec/cphs_codec.cpp
// call_chain: DecodeCphs7BitName
// test_doubles: 无；纯函数直测
// assertions: 验证五个既定 Legacy 向量以及未映射 ESC 退回基本表、跳过超表值保留 ESC、末尾孤立 ESC 与空输入
// breakpoints: card/records/codec/cphs_codec.cpp#DecodeCphs7BitName
// coverage_boundary: 仅覆盖 CPHS 七位解码契约回归；号码编码回归见同文件独立用例
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T01, PreservesCharacterizedBehavior)
{
    // Established Legacy vectors from SimRecordsCodec.CphsNameTerminatesAtFirstPaddingByte.
    EXPECT_EQ(DecodeCphs7BitName("41FF0042"), "A");
    EXPECT_EQ(DecodeCphs7BitName("FF41"), "");
    EXPECT_EQ(DecodeCphs7BitName("1B6542"), "\xE2\x82\xAC" "B");
    EXPECT_EQ(DecodeCphs7BitName("1B1B42"), " B");
    EXPECT_EQ(DecodeCphs7BitName("410"), "A");

    // Boundary cases: empty input, trailing lone ESC, unmapped ESC fallback,
    // out-of-alphabet skip preserving escape state, and lowercase hex digits.
    EXPECT_EQ(DecodeCphs7BitName(""), "");
    EXPECT_EQ(DecodeCphs7BitName("411B"), "A");
    EXPECT_EQ(DecodeCphs7BitName("1B41"), "A");
    EXPECT_EQ(DecodeCphs7BitName("1B9065"), "\xE2\x82\xAC");
    EXPECT_EQ(DecodeCphs7BitName("411b65ff42"), "A\xE2\x82\xAC");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T01.EncodesNumbersToBcdConsistently
// business: P2.4-T01 号码 BCD 编码与解码往返及边界验证
// preconditions: 无外部状态；覆盖偶/奇位数、国际加号、includeLength、ADN/Caller 扩展表与非法字符失败保留前缀
// level: production_function_unit
// entry_type: direct_function
// production_entry: EncodeNumberToBcd
// production_source: card/records/codec/number_bcd_codec.cpp
// call_chain: EncodeNumberToBcd → DecodeBcdNumber
// test_doubles: 无；纯函数直测，与 LegacyCodecCompatibility.NumberEncode 对齐
// assertions: 验证字节编码结果、失败返回及保留前缀，并核对单字符 0x91+* 等安全边界不越界
// breakpoints: card/records/codec/number_bcd_codec.cpp#EncodeNumberToBcd | card/records/codec/number_bcd_codec.cpp#DecodeBcdNumber
// coverage_boundary: 仅覆盖 Host 纯编解码契约；ADN/语音邮箱写入消费者分别归 P4.1 与 P2.6-T03
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T01, EncodesNumbersToBcdConsistently)
{
    auto encode = [](const std::string &number, bool includeLength, SimNumberAlphabet alphabet) {
        std::vector<uint8_t> encoded;
        const bool ok = EncodeNumberToBcd(number, encoded, includeLength, alphabet);
        return std::pair<bool, std::vector<uint8_t>> {ok, encoded};
    };

    EXPECT_EQ(encode("1234567890", false, SimNumberAlphabet::ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x81, 0x21, 0x43, 0x65, 0x87, 0x09}}));
    EXPECT_EQ(encode("12345", false, SimNumberAlphabet::ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x81, 0x21, 0x43, 0xF5}}));
    EXPECT_EQ(encode("+861234567", false, SimNumberAlphabet::ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x91, 0x68, 0x21, 0x43, 0x65, 0xF7}}));
    EXPECT_EQ(encode("#31#+123", false, SimNumberAlphabet::ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x91, 0x3B, 0xB1, 0x21, 0xF3}}));
    EXPECT_EQ(encode("+86123", true, SimNumberAlphabet::ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x05, 0x91, 0x68, 0x21, 0xF3}}));
    EXPECT_EQ(encode("", true, SimNumberAlphabet::ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x00, 0x81}}));
    EXPECT_EQ(encode("", false, SimNumberAlphabet::ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x81}}));
    EXPECT_EQ(encode("*#,N;", false, SimNumberAlphabet::ADN),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x81, 0xBA, 0xDC, 0xFE}}));
    EXPECT_EQ(encode("*#abc", false, SimNumberAlphabet::CALLER),
        (std::pair<bool, std::vector<uint8_t>> {true, {0x81, 0xBA, 0xDC, 0xFE}}));

    const auto invalidChar = encode("12X4", false, SimNumberAlphabet::ADN);
    EXPECT_FALSE(invalidChar.first);
    EXPECT_EQ(invalidChar.second, (std::vector<uint8_t> {0x81, 0x21}));

    // Deterministic guard against Legacy end-iterator UB on 0x91 + single '*' or '#'.
    const uint8_t singleStar[] = {0x91, 0xFA};
    EXPECT_EQ(DecodeBcdNumber(singleStar, sizeof(singleStar), 0, 2, SimNumberAlphabet::ADN), "*");
    const uint8_t singleSharp[] = {0x91, 0xFB};
    EXPECT_EQ(DecodeBcdNumber(singleSharp, sizeof(singleSharp), 0, 2, SimNumberAlphabet::ADN), "#");
    const uint8_t internationalServiceCode[] = {0x91, 0x3B, 0xB1};
    EXPECT_EQ(DecodeBcdNumber(internationalServiceCode, sizeof(internationalServiceCode), 0, 3,
        SimNumberAlphabet::ADN), "#31#");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T01.HandlesSurrogatesOverflowAndEdgeBounds
// business: P2.4-T01 未配对 UTF-16 代理码元、极端有符号边界与嵌入式 NUL 专项验证
// preconditions: 无外部状态；构造未配对高/低代理、合法代理对、INT_MAX/INT_MIN 边界、截断名称字段与嵌入式 NUL
// level: production_function_unit
// entry_type: direct_function
// production_entry: DecodeUcsOrCphsNameField
// production_source: card/records/codec/gsm_ucs_name_codec.cpp
// call_chain: DecodeUcsOrCphsNameField → DecodeCphs7BitName → DecodeGsm7BitName → DecodeBcdNumber
// test_doubles: 无；纯函数直测
// assertions: 未配对代理、短 0x80 和非零偏移的截断 0x82 返回空串；完整压缩头缺负载时保留旧字节结果；合法代理对输出 4 字节 UTF-8；无效整数边界返回空串；CPHS 遇嵌入式 NUL 截止
// breakpoints: card/records/codec/gsm_ucs_name_codec.cpp#DecodeUcsOrCphsNameField | card/records/codec/gsm_ucs_name_codec.cpp#DecodeGsm7BitName | card/records/codec/number_bcd_codec.cpp#DecodeBcdNumber
// coverage_boundary: 仅覆盖 Host 纯编解码安全边界；原生产品编译与平台差异归 P7.3
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T01, HandlesSurrogatesOverflowAndEdgeBounds)
{
    // A malformed surrogate invalidates the entire name, including any valid prefix.
    const uint8_t unpairedHighBeforeAscii[] = {0x80, 0xD8, 0x00, 0x00, 0x41};
    EXPECT_EQ(DecodeUcsOrCphsNameField(unpairedHighBeforeAscii, 0, sizeof(unpairedHighBeforeAscii)), "");
    const uint8_t trailingUnpairedHigh[] = {0x80, 0x00, 0x41, 0xD8, 0x00};
    EXPECT_EQ(DecodeUcsOrCphsNameField(trailingUnpairedHigh, 0, sizeof(trailingUnpairedHigh)), "");
    const uint8_t unpairedLowBeforeAscii[] = {0x80, 0xDC, 0x00, 0x00, 0x42};
    EXPECT_EQ(DecodeUcsOrCphsNameField(unpairedLowBeforeAscii, 0, sizeof(unpairedLowBeforeAscii)), "");
    const uint8_t validSurrogatePair[] = {0x80, 0xD8, 0x3D, 0xDE, 0x00};
    EXPECT_EQ(DecodeUcsOrCphsNameField(validSurrogatePair, 0, sizeof(validSurrogatePair)),
        "\xF0\x9F\x98\x80");
    const uint8_t wideBaseUnpairedSurrogate[] = {0x82, 0x01, 0xD8, 0x00, 0x80};
    EXPECT_EQ(DecodeUcsOrCphsNameField(wideBaseUnpairedSurrogate, 0, sizeof(wideBaseUnpairedSurrogate)), "");

    // F2: Extreme signed int bounds never trigger signed addition/multiplication overflow.
    const uint8_t sample81[] = {0x81, 0x01, 0x08, 0x90};
    EXPECT_EQ(DecodeUcsOrCphsNameField(nullptr, 0, 4), "");
    EXPECT_EQ(DecodeUcsOrCphsNameField(sample81, -1, 4), "");
    EXPECT_EQ(DecodeUcsOrCphsNameField(sample81, INT_MIN, 4), "");
    EXPECT_EQ(DecodeUcsOrCphsNameField(sample81, INT_MAX, INT_MAX), "");
    EXPECT_EQ(DecodeUcsOrCphsNameField(sample81, 0, INT_MIN), "");
    EXPECT_EQ(DecodeUcsOrCphsNameField(sample81, 0, 0), "");
    EXPECT_EQ(DecodeGsm7BitName(nullptr, 5, 0), "");
    EXPECT_EQ(DecodeGsm7BitName(sample81, 0, 0), "");
    EXPECT_EQ(DecodeGsm7BitName(sample81, INT_MIN, 0), "");

    // Truncated UCS headers must not turn the surrounding bytes into a CPHS name.
    const uint8_t short80OneByte[] = {0x80};
    EXPECT_EQ(DecodeUcsOrCphsNameField(short80OneByte, 0, sizeof(short80OneByte)), "");
    const uint8_t short80TwoBytes[] = {0x80, 0x41};
    EXPECT_EQ(DecodeUcsOrCphsNameField(short80TwoBytes, 0, sizeof(short80TwoBytes)), "");
    const uint8_t short80Nul[] = {0x80, 0x00};
    EXPECT_EQ(DecodeUcsOrCphsNameField(short80Nul, 0, sizeof(short80Nul)), "");
    const uint8_t truncated82ThreeBytes[] = {0x41, 0x82, 0x01, 0x4E};
    EXPECT_EQ(DecodeUcsOrCphsNameField(truncated82ThreeBytes, 1, sizeof(truncated82ThreeBytes)), "");
    const uint8_t truncated82TwoBytes[] = {0x41, 0x42, 0x82, 0x01};
    EXPECT_EQ(DecodeUcsOrCphsNameField(truncated82TwoBytes, 2, sizeof(truncated82TwoBytes)), "");
    const uint8_t truncated82OneByte[] = {0x41, 0x42, 0x43, 0x82};
    EXPECT_EQ(DecodeUcsOrCphsNameField(truncated82OneByte, 3, sizeof(truncated82OneByte)), "");

    // A complete header and a positive count reproduce the old initialized bytes when no payload follows.
    const uint8_t headerOnly81[] = {0x41, 0x81, 0x01, 0x04};
    const uint8_t headerOnly82[] = {0x41, 0x82, 0x01, 0x04, 0x00};
    const uint8_t headerOnly82WithTwoCodeUnits[] = {0x41, 0x42, 0x82, 0x02, 0x04, 0x00};
    EXPECT_EQ(DecodeUcsOrCphsNameField(headerOnly81, 1, sizeof(headerOnly81)), "\xEF\xBC\x80");
    EXPECT_EQ(DecodeUcsOrCphsNameField(headerOnly82, 1, sizeof(headerOnly82)), "\xEF\xBC\x80");
    EXPECT_EQ(DecodeUcsOrCphsNameField(headerOnly82WithTwoCodeUnits, 2, sizeof(headerOnly82WithTwoCodeUnits)),
        "\xEF\xBC\x80");

    const uint8_t bcdBytes[] = {0x81, 0x21, 0x43};
    EXPECT_EQ(DecodeBcdNumber(nullptr, 3, 0, 3), "");
    EXPECT_EQ(DecodeBcdNumber(bcdBytes, sizeof(bcdBytes), -1, 2), "");
    EXPECT_EQ(DecodeBcdNumber(bcdBytes, sizeof(bcdBytes), 0, -1), "");
    EXPECT_EQ(DecodeBcdNumber(bcdBytes, sizeof(bcdBytes), INT_MAX, 1), "");
    EXPECT_EQ(DecodeBcdNumber(bcdBytes, sizeof(bcdBytes), 1, INT_MAX), "");

    const std::string cphsWithEmbeddedNul("41\0" "42", 5);
    EXPECT_EQ(DecodeCphs7BitName(cphsWithEmbeddedNul), "A");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP24T01.PreservesUcs81ResultWhenBaseByteIsMissing
// business: P2.4-T01 非零偏移处 0x81 名称缺少基址字节时保持 Legacy 结果
// preconditions: 无外部状态；直接传入只含前缀和计数的 0x81 字段，改变偏移、计数和字段总长
// level: production_function_unit
// entry_type: direct_function
// production_entry: DecodeUcsOrCphsNameField
// production_source: card/records/codec/gsm_ucs_name_codec.cpp
// call_chain: DecodeUcsOrCphsNameField → DecodeCphs7BitName
// test_doubles: 无；纯函数直测，期望值取自共享场景的 Legacy 实测
// assertions: 计数非零且总长不少于 4 时返回 U+FF00；计数为零、总长为 3 或只剩前缀时仍按 CPHS 解整段；同长度的 0x82 仍为空
// breakpoints: card/records/codec/gsm_ucs_name_codec.cpp#DecodeUcsOrCphsNameField | card/records/codec/gsm_ucs_name_codec.cpp#TryDecodeUcsOrCphsNameField
// coverage_boundary: 仅覆盖防御性非零偏移；当前两个生产调用方都传偏移零
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP24T01, PreservesUcs81ResultWhenBaseByteIsMissing)
{
    // Legacy tests the payload position before it reads the base, so the missing base byte is never accessed.
    const uint8_t countedPrefix[] = {0x41, 0x42, 0x81, 0x01};
    EXPECT_EQ(DecodeUcsOrCphsNameField(countedPrefix, 2, sizeof(countedPrefix)), "\xEF\xBC\x80");
    const uint8_t countBeyondField[] = {0x41, 0x42, 0x43, 0x44, 0x81, 0xFF};
    EXPECT_EQ(DecodeUcsOrCphsNameField(countBeyondField, 4, sizeof(countBeyondField)), "\xEF\xBC\x80");

    // Without a usable count Legacy has no compressed name and decodes the whole field as CPHS.
    const uint8_t zeroCount[] = {0x41, 0x42, 0x81, 0x00};
    EXPECT_EQ(DecodeUcsOrCphsNameField(zeroCount, 2, sizeof(zeroCount)), "AB@");
    const uint8_t threeByteField[] = {0x41, 0x81, 0x01};
    EXPECT_EQ(DecodeUcsOrCphsNameField(threeByteField, 1, sizeof(threeByteField)), "A\xC2\xA3");
    const uint8_t prefixOnly[] = {0x41, 0x42, 0x43, 0x81};
    EXPECT_EQ(DecodeUcsOrCphsNameField(prefixOnly, 3, sizeof(prefixOnly)), "ABC");

    // The 0x82 reader would access its base here, so the safe empty result still applies.
    const uint8_t countedWidePrefix[] = {0x41, 0x42, 0x82, 0x01};
    EXPECT_EQ(DecodeUcsOrCphsNameField(countedWidePrefix, 2, sizeof(countedWidePrefix)), "");
}
} // namespace OHOS::Telephony::MultiSim::Test
