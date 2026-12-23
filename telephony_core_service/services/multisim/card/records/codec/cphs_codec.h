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
 * Pure CPHS 7-bit operator-name decoder for the Card Records boundary.
 * Operates on unpacked hexadecimal text without touching Legacy utilities,
 * Account state, or device resources.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_CPHS_CODEC_H
#define OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_CPHS_CODEC_H

#include <string>

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Decodes a CPHS unpacked 7-bit hexadecimal name field into UTF-8 text.
 *
 * Reads consecutive hexadecimal character pairs up to the first NUL terminator,
 * ignoring any trailing unpaired nibble. Decoding stops immediately at the
 * first 0xFF padding byte and skips decoded byte values outside the 128-entry
 * GSM 03.38 default alphabet without clearing pending escape state. A single
 * 0x1B escape selects the GSM 03.38 extension table for the next valid byte
 * (falling back to the default table if unmapped), while two consecutive 0x1B
 * bytes emit a space.
 *
 * @param[in] rawHex Unpacked hexadecimal text supplied by Card EF read paths.
 * @return UTF-8 operator name decoded before the first 0xFF padding byte, or
 *         an empty string when @p rawHex is empty or begins with 0xFF.
 * @note Pure stateless function; safe to call concurrently without shared state.
 */
std::string DecodeCphs7BitName(const std::string &rawHex);
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_RECORDS_CODEC_CPHS_CODEC_H
