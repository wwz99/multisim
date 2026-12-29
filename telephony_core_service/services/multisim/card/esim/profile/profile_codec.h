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
/** @file Card-only encoding and bounded response parsing for the ISD-R profile operations. */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROFILE_CODEC_H
#define OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROFILE_CODEC_H

#include <string>
#include "card/esim/profile/euicc_profile.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Encodes the ordinary profile command using the original file's MEP policy.
 * @param[in] command Caller values, with text in UTF-8 and transaction identifiers in hex.
 * @param[in] access Product facts for this operation.
 * @return STORE DATA body in hex or empty for an unknown operation.
 */
std::string EncodeProfileCommand(const SimProfileCommand &command, const SimEuiccAccess &access);

/** @brief Projects the first response without filtering the modem status words.
 * @param[in] operation Original command.
 * @param[in] hex Card body, returned verbatim for cancellation.
 * @param[in,out] output Default result or same-generation address, preserved when a field is missing.
 */
void DecodeProfileResponse(SimProfileOperation operation, const std::string &hex, SimProfileChangeResult &output);

/** @brief Encodes a single STORE DATA body without treating the requested port as a device route.
 * @param[in] query Card operation, event mask or notification sequence.
 * @param[in] supportsMep Whether the card should also return profile ports.
 * @return Uppercase command hex, empty for an unknown operation.
 */
std::string EncodeEuiccQuery(const SimEuiccQuery &query, bool supportsMep);

/** @brief Parses the first response node using the operation's card contract.
 * @param[in] read Original operation.
 * @param[in] hex Merged response hex from the current generation.
 * @param[in,out] output Fresh result with operation-specific defaults. A malformed root leaves them unchanged.
 * @return True for a decoded body, including an empty success list. False preserves any prior list cache.
 */
bool DecodeEuiccBody(SimEuiccRead read, const std::string &hex, SimEuiccReadResult &output);
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROFILE_CODEC_H
