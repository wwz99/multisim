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
#include <memory>

#include "sim_number_decode.h"
#include "sim_utils.h"
#include "tag_service.h"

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
} // namespace
