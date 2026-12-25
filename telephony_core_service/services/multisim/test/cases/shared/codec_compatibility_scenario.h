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
 * Shared inputs of the SIM codec compatibility scenarios. Each scenario takes
 * the production decoder of one backend as a callback. Expected values were
 * recorded by executing the Legacy production functions and are re-checked by
 * every Legacy run. The scenarios contain no decoding algorithm.
 *
 * Inputs excluded because Legacy has no defined result:
 * - number 0x91 followed by exactly one '*' or '#': dereferences the end iterator;
 * - name 0x80 with fewer than two payload bytes: constructs a string from null;
 * - name 0x82 with a non-zero offset and fewer than four bytes left: reads past the field;
 * - name 0x80 or 0x82 producing UTF-16 surrogates: the conversion reports by exception.
 */
#ifndef SIM_TEST_CODEC_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_CODEC_COMPATIBILITY_SCENARIO_H

#include <string>
#include <utility>
#include <vector>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Extension alphabet requested by the original number decoding call. */
enum class NumberAlphabet { Adn, Caller };

/** @brief One call of the number decoder with the original signed bounds. */
struct NumberDecodeInput {
    std::string simBytes_;
    int simOffset_;
    int simLength_;
    NumberAlphabet simAlphabet_;
};

/** @brief Original name decoding entry selected by a row. */
enum class NameEncoding {
    /** Packed GSM 7-bit network name with its coding byte. */
    Packed7Bit,
    /** Dialling-number or SPN field whose first byte selects UCS2 0x80, 0x81, 0x82 or CPHS. */
    Field,
};

/** @brief One call of a name decoder. */
struct NameDecodeInput {
    NameEncoding simEncoding_;
    std::string simData_;
    /** Coding byte for Packed7Bit, field offset for Field. */
    int simParameter_;
};

/** @brief One call of the PLMN decoder over a hexadecimal payload. */
struct PlmnDecodeInput {
    std::string simHex_;
    int simOffset_;
};

/**
 * @brief Converts literal hexadecimal test data into bytes.
 * @param[in] hex Upper-case hexadecimal pairs written in this file.
 * @return Decoded bytes; generated and literal inputs never contain other characters.
 */
inline std::string CodecBytes(const std::string &hex)
{
    const auto nibble = [](char digit) { return digit <= '9' ? digit - '0' : digit - 'A' + 10; };
    std::string bytes;
    for (size_t index = 0; index + 1 < hex.size(); index += 2) {
        bytes += static_cast<char>(nibble(hex[index]) * 16 + nibble(hex[index + 1]));
    }
    return bytes;
}

/**
 * @brief Detects the international number form whose Legacy branch reads the end iterator.
 * @param[in] input Number decoding call.
 * @return True when the decoded text would be exactly one '*' or '#' after 0x91.
 */
inline bool HasUndefinedLegacyPlusBranch(const NumberDecodeInput &input)
{
    const auto begin = static_cast<size_t>(input.simOffset_);
    if (input.simLength_ < 2 || begin + 1 >= input.simBytes_.size()) {
        return false;
    }
    const auto first = static_cast<unsigned char>(input.simBytes_[begin + 1]);
    const bool symbol = (first & 0x0F) == 0x0A || (first & 0x0F) == 0x0B;
    return static_cast<unsigned char>(input.simBytes_[begin]) == 0x91 && symbol && (first >> 4) == 0x0F;
}

/**
 * @brief Generates one number call: digits with FF padding, raw nibbles, or an overrun.
 * @param[in,out] random Reproducible source advanced by this call.
 * @return Input inside the defined Legacy domain.
 */
inline NumberDecodeInput GenerateNumberInput(BehaviorRandom &random)
{
    for (;;) {
        const int kind = random.Next(0, 3);
        std::string bytes(1, static_cast<char>(random.Next(0, 1) == 0 ? 0x81 : 0x91));
        for (int count = random.Next(0, 14); count > 0; --count) {
            // Separate statements keep the sequence independent of the compiler's evaluation order.
            const int high = kind == 0 ? 0 : random.Next(0, 9);
            const int low = kind == 0 ? random.Next(0, 0xFF) : random.Next(0, 9);
            bytes += static_cast<char>(high * 16 + low);
        }
        for (int padding = kind == 1 ? random.Next(1, 4) : 0; padding > 0; --padding) {
            bytes += static_cast<char>(0xFF);
        }
        const int offset = kind == 2 ? random.Next(0, static_cast<int>(bytes.size()) - 1) : 0;
        const int length = static_cast<int>(bytes.size()) - offset + (kind == 3 ? random.Next(-1, 1) : 0);
        const auto alphabet = random.Next(0, 1) == 0 ? NumberAlphabet::Adn : NumberAlphabet::Caller;
        NumberDecodeInput input {bytes, offset, length, alphabet};
        if (!HasUndefinedLegacyPlusBranch(input)) {
            return input;
        }
    }
}

/** @brief Fixed number row; a negative length means the rest of the bytes. */
struct NumberDecodeRow {
    const char *simId_;
    const char *simHex_;
    int simOffset_;
    int simLength_;
    NumberAlphabet simAlphabet_;
    const char *simExpected_;
};

inline constexpr int REST_OF_BYTES = -1;

/**
 * @brief Fixed numbers: digits, odd length, padding, illegal nibbles, bounds and '+', '*', '#' rules.
 *
 * "ff-padded-record" is the historical counterexample: a Target that returns an
 * empty string for trailing FF bytes loses a number Legacy still reads.
 */
inline constexpr NumberDecodeRow g_simNumberDecodeRows[] = {
    {"even-digits", "812143658709", 0, REST_OF_BYTES, NumberAlphabet::Adn, "1234567890"},
    {"odd-digits", "812143F5", 0, REST_OF_BYTES, NumberAlphabet::Adn, "12345"},
    {"international", "9168214365F7", 0, REST_OF_BYTES, NumberAlphabet::Adn, "+861234567"},
    {"ff-padded-record", "818061088285539301FF", 0, REST_OF_BYTES, NumberAlphabet::Adn, "0816802858353910"},
    {"ff-padded-record-caller", "818061088285539301FF", 0, REST_OF_BYTES, NumberAlphabet::Caller, "0816802858353910"},
    {"ff-padded-twice", "8121436587FFFF", 0, REST_OF_BYTES, NumberAlphabet::Adn, "12345678"},
    {"ff-padded-odd-digits", "812143F5FFFF", 0, REST_OF_BYTES, NumberAlphabet::Adn, "12345"},
    {"ff-padded-international", "9168214365FFFFFF", 0, REST_OF_BYTES, NumberAlphabet::Adn, "+86123456"},
    {"ff-in-the-middle", "8121FF4365", 0, REST_OF_BYTES, NumberAlphabet::Adn, "12"},
    {"half-byte-padding-in-the-middle", "8121F34365", 0, REST_OF_BYTES, NumberAlphabet::Adn, "123"},
    {"illegal-low-nibble", "81214F65", 0, REST_OF_BYTES, NumberAlphabet::Adn, "12"},
    {"illegal-first-nibble", "812F43", 0, REST_OF_BYTES, NumberAlphabet::Adn, ""},
    {"adn-extension", "81BADCFE", 0, REST_OF_BYTES, NumberAlphabet::Adn, "*#,N;"},
    {"caller-extension", "81BADCFE", 0, REST_OF_BYTES, NumberAlphabet::Caller, "*#abc"},
    {"unknown-type-byte", "A12143", 0, REST_OF_BYTES, NumberAlphabet::Adn, "1234"},
    {"plus-after-service-prefix", "913BB121F3", 0, REST_OF_BYTES, NumberAlphabet::Adn, "#31#+123"},
    {"plus-after-double-symbol", "91BA12FB", 0, REST_OF_BYTES, NumberAlphabet::Adn, "*#21#+"},
    {"plus-with-single-symbol", "911A32", 0, REST_OF_BYTES, NumberAlphabet::Adn, "*123"},
    {"plus-with-pause-character", "9121C3", 0, REST_OF_BYTES, NumberAlphabet::Adn, "123,"},
    {"type-byte-only", "81", 0, REST_OF_BYTES, NumberAlphabet::Adn, ""},
    {"international-without-digits", "91", 0, REST_OF_BYTES, NumberAlphabet::Adn, ""},
    {"international-ff-only", "91FFFF", 0, REST_OF_BYTES, NumberAlphabet::Adn, ""},
    {"ff-only", "FFFFFF", 0, REST_OF_BYTES, NumberAlphabet::Adn, ""},
    {"zero-length", "812143", 0, 0, NumberAlphabet::Adn, ""},
    {"truncated-record", "812143", 0, 4, NumberAlphabet::Adn, ""},
    {"exact-record-end", "FFFF812143", 2, 3, NumberAlphabet::Adn, "1234"},
    {"truncated-after-offset", "FFFF812143", 2, 4, NumberAlphabet::Adn, ""},
    {"eleven-byte-field", "8121436587092143658709FF", 0, 11, NumberAlphabet::Adn, "12345678901234567890"},
    {"longer-than-sim-field", "81214365870921436587092143658709", 0, REST_OF_BYTES, NumberAlphabet::Adn,
        "123456789012345678901234567890"},
};

/**
 * @brief Runs the fixed and generated numbers through one production decoder.
 *
 * Fixed rows are asserted on both backends. Generated rows carry no expected
 * value; compare_backends.py judges them by the real Legacy output.
 *
 * @param[in] side Backend that owns @p decode.
 * @param[in] decode Production decoder; takes NumberDecodeInput and returns the raw string.
 */
template<class Decode>
void ExerciseNumberDecodeCompatibility(BehaviorSide side, Decode decode)
{
    BehaviorTrace trace(side);
    const auto describe = [](const NumberDecodeInput &input) {
        return BehaviorHex(input.simBytes_) + " offset=" + std::to_string(input.simOffset_) + " length=" +
            std::to_string(input.simLength_) + (input.simAlphabet_ == NumberAlphabet::Adn ? " adn" : " caller");
    };
    for (const auto &row : g_simNumberDecodeRows) {
        NumberDecodeInput input {CodecBytes(row.simHex_), row.simOffset_, row.simLength_, row.simAlphabet_};
        if (input.simLength_ == REST_OF_BYTES) {
            input.simLength_ = static_cast<int>(input.simBytes_.size()) - input.simOffset_;
        }
        trace.Check("decodeNumber", row.simId_, describe(input), row.simExpected_, BehaviorText(decode(input)));
    }
    const BehaviorCampaign campaign;
    BehaviorRandom random(campaign.simSeed_);
    for (size_t index = 0; index < campaign.simSamples_; ++index) {
        const auto input = GenerateNumberInput(random);
        trace.Observe("decodeNumber", "generated-" + std::to_string(index),
            describe(input), BehaviorText(decode(input)));
    }
    campaign.Finish(trace, 16725214981127221361ULL);
}

/** @brief Fixed CPHS name row over an unpacked hexadecimal field. */
struct CphsNameDecodeRow {
    const char *simId_;
    const char *simHex_;
    const char *simExpected_;
    BehaviorStatus simStatus_ {BehaviorStatus::Defined};
};

/** @brief CPHS names with the 0xFF terminator, escapes, an unpaired nibble and values outside the alphabet. */
inline constexpr CphsNameDecodeRow g_simCphsNameDecodeRows[] = {
    {"cphs-text", "4F7065726174", "Operat"},
    {"cphs-stops-at-ff", "4142FF43", "AB"},
    {"cphs-first-ff", "FF4142", ""},
    {"cphs-extension", "411B6542", "A<E2><82><AC>B"},
    {"cphs-double-escape", "411B1B42", "A B"},
    {"cphs-unpaired-nibble", "41424", "AB"},
    {"cphs-outside-alphabet", "41904280", "AB"},
    {"cphs-empty", "", ""},
    {"cphs-invalid-hex", "4G41", "<C2><A1>A", BehaviorStatus::ReachabilityUnproven},
};

/**
 * @brief Runs the fixed and generated CPHS names through one production decoder.
 *
 * This scenario is separate from the other name encodings, because the CPHS
 * decoder can be delivered alone.
 *
 * @param[in] side Backend that owns @p decode.
 * @param[in] decode Production decoder; takes the hexadecimal field and returns its raw string.
 */
template<class Decode>
void ExerciseCphsNameDecodeCompatibility(BehaviorSide side, Decode decode)
{
    BehaviorTrace trace(side);
    for (const auto &row : g_simCphsNameDecodeRows) {
        const std::string hex = row.simHex_;
        trace.Check("decodeCphs", row.simId_,
            "cphs " + hex, row.simExpected_, BehaviorText(decode(hex)), row.simStatus_);
    }
    const BehaviorCampaign campaign;
    BehaviorRandom random(campaign.simSeed_);
    for (size_t index = 0; index < campaign.simSamples_; ++index) {
        const int high = random.Next(0, 1) == 0 ? 0x7F : 0xFF;
        std::string bytes;
        for (int count = random.Next(0, 16); count > 0; --count) {
            bytes += static_cast<char>(random.Next(0, high));
        }
        auto hex = BehaviorHex(bytes);
        hex.resize(hex.size() - (hex.empty() ? 0 : random.Next(0, 1)));
        trace.Observe("decodeCphs", "generated-" + std::to_string(index), "cphs " + hex, BehaviorText(decode(hex)));
    }
    campaign.Finish(trace, 7779912457973615916ULL);
}

/** @brief Fixed name row; the parameter follows NameDecodeInput. */
struct NameDecodeRow {
    const char *simId_;
    NameEncoding simEncoding_;
    const char *simHex_;
    int simParameter_;
    const char *simExpected_;
    BehaviorStatus simStatus_ {BehaviorStatus::Defined};
};

/**
 * @brief Fixed names for packed GSM 7-bit and the 0x80, 0x81 and 0x82 field forms.
 *
 * Card records reach the field decoder without a content filter, so an embedded
 * U+0000 is defined input: Legacy ends the text there. Both production callers,
 * the SPN parser and the dialling-number record parser, pass offset zero, so
 * non-zero offsets are recorded as facts without a reachability proof.
 *
 * Legacy sizes its compressed-name buffer from the whole field and tests the
 * payload position before it reads the base. A counted 0x81 or 0x82 prefix with
 * no payload left therefore yields one U+FF00, even when 0x81 has no base byte.
 */
inline constexpr NameDecodeRow g_simNameDecodeRows[] = {
    {"gsm7-text", NameEncoding::Packed7Bit, "E8329BFD06", 3, "hello"},
    {"gsm7-eight-characters", NameEncoding::Packed7Bit, "E8329BFD4697D9", 0, "hellohel"},
    {"gsm7-filler-dropped", NameEncoding::Packed7Bit, "E8329BFD469701", 7, "hellohe"},
    {"gsm7-empty", NameEncoding::Packed7Bit, "", 0, ""},
    {"field-cphs-fallback", NameEncoding::Field, "4D6F62696C65FFFF", 0, "Mobile"},
    {"field-all-padding", NameEncoding::Field, "FFFFFFFF", 0, ""},
    {"field-80-text", NameEncoding::Field, "804F60597DFFFFFFFF", 0, "<E4><BD><A0><E5><A5><BD>"},
    {"field-80-unpaired-byte", NameEncoding::Field, "804F60597DFF", 0, "<E4><BD><A0><E5><A5><BD>"},
    {"field-80-padding-only", NameEncoding::Field, "80FFFFFFFF", 0, ""},
    {"field-80-embedded-nul", NameEncoding::Field, "80004100000042", 0, "A"},
    {"field-80-leading-nul", NameEncoding::Field, "8000000042", 0, "@@@B"},
    {"field-81-text", NameEncoding::Field, "810308908182FFFF", 0, "<D0><90><D0><81><D0><82>"},
    {"field-81-mixed-alphabet", NameEncoding::Field, "81040841904291", 0, "A<D0><90>B<D0><91>"},
    {"field-81-count-beyond-field", NameEncoding::Field, "8109089081", 0, "<D0><90><D0><81>"},
    {"field-81-count-zero", NameEncoding::Field, "8100084142", 0, "@<C3><B2>AB"},
    {"field-81-header-only", NameEncoding::Field, "810108", 0, "<C2><A3><C3><B2>"},
    {"field-81-embedded-nul", NameEncoding::Field, "8103089000914142", 0, "<D0><90>"},
    {"field-82-text", NameEncoding::Field, "82034E0080418102", 0, "<E4><B8><80>A<E4><B8><81>"},
    {"field-82-count-beyond-field", NameEncoding::Field, "82094E008081", 0, "<E4><B8><80><E4><B8><81>"},
    {"field-82-header-only", NameEncoding::Field, "82014E00", 0, "<C2><A3>N@"},
    {"field-82-embedded-nul", NameEncoding::Field, "82034E0080008142", 0, "<E4><B8><80>"},
    {"field-offset-at-end", NameEncoding::Field, "8041", 2, ""},
    {"field-80-with-offset", NameEncoding::Field, "41804F60597DFFFF", 1,
        "<E8><81><8F><E6><81><99><E7><B7><BF>", BehaviorStatus::ReachabilityUnproven},
    {"field-81-with-offset", NameEncoding::Field, "4181040890818283", 1,
        "<D0><90><D0><81><D0><82><D0><83>", BehaviorStatus::ReachabilityUnproven},
    {"field-82-with-offset", NameEncoding::Field, "4182044E0080818283", 1,
        "<E4><B8><80><E4><B8><81><E4><B8><82><E4><B8><83>",
        BehaviorStatus::ReachabilityUnproven},
    {"field-81-missing-base-with-offset", NameEncoding::Field, "41428101", 2,
        "<EF><BC><80>", BehaviorStatus::ReachabilityUnproven},
    {"field-81-header-only-with-offset", NameEncoding::Field, "41810104", 1,
        "<EF><BC><80>", BehaviorStatus::ReachabilityUnproven},
    {"field-82-header-only-with-offset", NameEncoding::Field, "4182010400", 1,
        "<EF><BC><80>", BehaviorStatus::ReachabilityUnproven},
};

/**
 * @brief Generates one name call without NUL characters or surrogates, which are fixed rows or excluded.
 * @param[in,out] random Reproducible source advanced by this call.
 * @return Input inside the defined and reachable Legacy domain.
 */
inline NameDecodeInput GenerateNameInput(BehaviorRandom &random)
{
    const auto append = [&random](std::string &bytes, int count, int low, int high) {
        for (; count > 0; --count) {
            bytes += static_cast<char>(random.Next(low, high));
        }
    };
    const int kind = random.Next(1, 4);
    std::string bytes;
    if (kind == 1) {
        append(bytes, random.Next(0, 16), 0, 0xFF);
        return {NameEncoding::Packed7Bit, bytes, random.Next(0, 0xFF)};
    }
    bytes += static_cast<char>(0x7E + kind);
    if (kind == 2) {
        for (int count = random.Next(1, 10); count > 0; --count) {
            append(bytes, 1, 0x01, 0xD7);
            append(bytes, 1, 0, 0xFF);
        }
        append(bytes, random.Next(0, 4), 0xFF, 0xFF);
        return {NameEncoding::Field, bytes, 0};
    }
    append(bytes, 1, 0, 14);
    append(bytes, 1, 0x01, kind == 4 ? 0xD6 : 0xFF);
    append(bytes, kind == 4 ? 1 : 0, 0, 0xFF);
    append(bytes, random.Next(0, 12), 1, 0xFF);
    return {NameEncoding::Field, bytes, 0};
}

/**
 * @brief Runs the fixed and generated names through the production decoders of one backend.
 * @param[in] side Backend that owns @p decode.
 * @param[in] decode Dispatches NameDecodeInput to the matching production entry and returns its raw string.
 */
template<class Decode>
void ExerciseNameDecodeCompatibility(BehaviorSide side, Decode decode)
{
    BehaviorTrace trace(side);
    const auto describe = [](const NameDecodeInput &input) {
        return (input.simEncoding_ == NameEncoding::Packed7Bit ? "gsm7 " : "field ") + BehaviorHex(input.simData_) +
            " parameter=" + std::to_string(input.simParameter_);
    };
    for (const auto &row : g_simNameDecodeRows) {
        const NameDecodeInput input {row.simEncoding_, CodecBytes(row.simHex_), row.simParameter_};
        trace.Check("decodeName", row.simId_,
            describe(input), row.simExpected_, BehaviorText(decode(input)), row.simStatus_);
    }
    const BehaviorCampaign campaign;
    BehaviorRandom random(campaign.simSeed_);
    for (size_t index = 0; index < campaign.simSamples_; ++index) {
        const auto input = GenerateNameInput(random);
        trace.Observe("decodeName", "generated-" + std::to_string(index), describe(input), BehaviorText(decode(input)));
    }
    campaign.Finish(trace, 6445385641887398793ULL);
}

/** @brief Fixed PLMN or TLV row over a hexadecimal payload. */
struct RecordDecodeRow {
    const char *simId_;
    const char *simHex_;
    int simOffset_;
    const char *simExpected_;
    BehaviorStatus simStatus_ {BehaviorStatus::Defined};
};

/** @brief Fixed PLMN fields, including the three-digit MNC, padding and a truncated field. */
inline constexpr RecordDecodeRow g_simPlmnDecodeRows[] = {
    {"plmn-two-digit-mnc", "64F010", 0, "46001"},
    {"plmn-three-digit-mnc", "130014", 0, "310410"},
    {"plmn-second-field", "64F01064F070", 6, "46007"},
    {"plmn-padding", "FFFFFF", 0, ""},
    {"plmn-truncated", "64F01", 0, ""},
    {"plmn-truncated-second-field", "64F01064F0", 6, ""},
    {"plmn-empty", "", 0, ""},
};

/**
 * @brief Fixed TLV streams: unknown tags, both length forms, stop tags and truncated data.
 *
 * Non-hexadecimal characters are facts only. Records arrive as hexadecimal text
 * from the RIL service, and no producer of other characters has been proven.
 */
inline constexpr RecordDecodeRow g_simTlvDecodeRows[] = {
    {"tlv-single-field", "800364F010", 0, "128:3:64F010;"},
    {"tlv-several-fields", "A3028000C00155DA00", 0, "163:2:8000;192:1:55;218:0:;"},
    {"tlv-unknown-tag", "7E021234", 0, "126:2:1234;"},
    {"tlv-zero-length-value", "8000810111", 0, "128:0:;129:1:11;"},
    {"tlv-two-byte-length", "C08103A1B2C3", 0, "192:3:A1B2C3;"},
    {"tlv-longest-single-length", "C07F01", 0, ""},
    {"tlv-unsupported-length-form", "C0820001AA", 0, ""},
    {"tlv-indefinite-length", "C080AA", 0, ""},
    {"tlv-stop-at-zero-tag", "80011100008001AA", 0, "128:1:11;"},
    {"tlv-stop-at-ff-tag", "800111FF8001AA", 0, "128:1:11;"},
    {"tlv-ff-tag-before-legal-length", "800111FF0155", 0, "128:1:11;"},
    {"tlv-value-truncated", "80011181AA", 0, "128:1:11;"},
    {"tlv-length-missing", "80", 0, ""},
    {"tlv-long-length-missing", "8081", 0, "128:0:;"},
    {"tlv-odd-text", "80011", 0, ""},
    {"tlv-empty", "", 0, ""},
    {"tlv-invalid-value-digit", "80021G22", 0, "128:2:0122;", BehaviorStatus::ReachabilityUnproven},
    {"tlv-invalid-tag-digit", "8G0111", 0, "8:1:11;", BehaviorStatus::ReachabilityUnproven},
    {"tlv-invalid-first-digit", "8001G1", 0, "128:1:00;", BehaviorStatus::ReachabilityUnproven},
};

/**
 * @brief Generates one TLV stream with legal and truncated fields.
 * @param[in,out] random Reproducible source advanced by this call.
 * @return Upper-case hexadecimal text.
 */
inline std::string GenerateTlvStream(BehaviorRandom &random)
{
    std::string bytes;
    for (int fields = random.Next(1, 4); fields > 0; --fields) {
        bytes += static_cast<char>(random.Next(0, 30) == 0 ? random.Next(0, 1) * 0xFF : random.Next(1, 0xFE));
        const int length = random.Next(0, 6);
        const int form = random.Next(0, 9);
        if (form == 0) {
            bytes += static_cast<char>(random.Next(0, 0xFF));
        } else {
            bytes += form == 1 ? "\x81" : "";
            bytes += static_cast<char>(length);
        }
        for (int count = length; count > 0; --count) {
            bytes += static_cast<char>(random.Next(0, 0xFF));
        }
    }
    bytes.resize(bytes.size() - (random.Next(0, 3) == 0 ? random.Next(0, static_cast<int>(bytes.size()) - 1) : 0));
    return BehaviorHex(bytes);
}

/**
 * @brief Runs PLMN fields and TLV streams through the production decoders of one backend.
 * @param[in] side Backend that owns both callbacks.
 * @param[in] decodePlmn Production PLMN decoder; takes PlmnDecodeInput and returns the raw string.
 * @param[in] readTlv Walks the production TLV reader until it stops and returns
 *            "tag:length:value;" for each field, tag in decimal and value in upper-case hexadecimal.
 */
template<class DecodePlmn, class ReadTlv>
void ExercisePlmnTlvDecodeCompatibility(BehaviorSide side, DecodePlmn decodePlmn, ReadTlv readTlv)
{
    BehaviorTrace trace(side);
    const auto describe = [](const PlmnDecodeInput &input) {
        return "plmn " + input.simHex_ + " offset=" + std::to_string(input.simOffset_);
    };
    for (const auto &row : g_simPlmnDecodeRows) {
        const PlmnDecodeInput input {row.simHex_, row.simOffset_};
        trace.Check("decodePlmn", row.simId_, describe(input), row.simExpected_, decodePlmn(input), row.simStatus_);
    }
    for (const auto &row : g_simTlvDecodeRows) {
        trace.Check("readTlv", row.simId_, "tlv " + std::string(row.simHex_), row.simExpected_, readTlv(row.simHex_),
            row.simStatus_);
    }
    const BehaviorCampaign campaign;
    BehaviorRandom random(campaign.simSeed_);
    for (size_t index = 0; index < campaign.simSamples_; ++index) {
        const auto id = "generated-" + std::to_string(index);
        if (random.Next(0, 1) == 0) {
            PlmnDecodeInput input {"", 0};
            for (int digits = random.Next(0, 14); digits > 0; --digits) {
                input.simHex_ += "0123456789ABCDEF"[random.Next(0, 15)];
            }
            input.simOffset_ = random.Next(0, 8);
            trace.Observe("decodePlmn", id, describe(input), decodePlmn(input));
        } else {
            const auto stream = GenerateTlvStream(random);
            trace.Observe("readTlv", id, "tlv " + stream, readTlv(stream));
        }
    }
    campaign.Finish(trace, 13934096650050022939ULL);
}
} // namespace SimGuard
#endif // SIM_TEST_CODEC_COMPATIBILITY_SCENARIO_H
