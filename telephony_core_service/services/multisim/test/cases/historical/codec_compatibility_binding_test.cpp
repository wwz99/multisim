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
 * Binds the codec scenarios to the Target codec of commit a9bef0350. This file
 * is outside every build list of the current tree; behavior_guardrail.py copies
 * it into an isolated checkout of that commit. It only converts argument types.
 */
#include <gtest/gtest.h>

#include "../../shared/codec_compatibility_scenario.h"
#include "card/records/codec/cphs_codec.h"
#include "card/records/codec/plmn_tlv_codec.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
const uint8_t *BytesOf(const std::string &field) { return reinterpret_cast<const uint8_t *>(field.data()); }
} // namespace

TEST(RecordedCodecCompatibility, NumberDecode)
{
    SimGuard::ExerciseNumberDecodeCompatibility(SimGuard::BehaviorSide::Target,
        [](const SimGuard::NumberDecodeInput &input) {
            return NumberDecode(BytesOf(input.simBytes_), input.simBytes_.size(),
                static_cast<size_t>(input.simOffset_), static_cast<size_t>(input.simLength_),
                input.simAlphabet_ == SimGuard::NumberAlphabet::Adn ? BcdNumberType::Adn : BcdNumberType::Caller);
        });
}

TEST(RecordedCodecCompatibility, NameDecode)
{
    SimGuard::ExerciseNameDecodeCompatibility(SimGuard::BehaviorSide::Target,
        [](const SimGuard::NameDecodeInput &input) -> std::string {
            if (input.simEncoding_ == SimGuard::NameEncoding::Cphs) {
                return DecodeCphsName(input.simData_);
            }
            if (input.simEncoding_ == SimGuard::NameEncoding::Packed7Bit) {
                return Gsm7bitDecode(BytesOf(input.simData_), input.simData_.size(),
                    static_cast<uint8_t>(input.simParameter_));
            }
            return DecodeUcsName(BytesOf(input.simData_), static_cast<size_t>(input.simParameter_),
                input.simData_.size());
        });
}

TEST(RecordedCodecCompatibility, PlmnTlvDecode)
{
    SimGuard::ExercisePlmnTlvDecodeCompatibility(SimGuard::BehaviorSide::Target,
        [](const SimGuard::PlmnDecodeInput &input) {
            return DecodePlmn(input.simHex_, static_cast<size_t>(input.simOffset_));
        },
        [](const std::string &hex) {
            SimTlvCursor reader(hex);
            std::string fields;
            while (reader.Next()) {
                std::vector<uint8_t> value;
                reader.ReadValue(value);
                fields += std::to_string(reader.ReadTagCode()) + ":" + std::to_string(reader.ReadValueLength()) + ":" +
                    SimGuard::BehaviorHex(std::string(value.begin(), value.end())) + ";";
            }
            return fields;
        });
}
} // namespace OHOS::Telephony::MultiSim::Test
