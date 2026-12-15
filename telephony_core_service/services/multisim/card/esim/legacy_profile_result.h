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

#ifndef OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_PROFILE_RESULT_H
#define OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_PROFILE_RESULT_H

#include "card/esim/local_card_requests.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Projects the eSIM primitive's dual result into the legacy output shape.
 *
 * The enum output is changed only when the card primitive supplied one. The
 * outer legacy result is always returned for the existing API contract.
 *
 * @param[in] result Original primitive dual-result payload.
 * @param[out] enumResult Existing card-enum output; unchanged when no value was supplied.
 * @return Outer legacy result from the primitive.
 */
inline int32_t AssignLocalProfileLegacyResult(const SimEuiccPrimitiveResult &result, int32_t &enumResult)
{
    if (result.simCardEnumResult_) {
        enumResult = *result.simCardEnumResult_;
    }
    return result.simOuterLegacyResult_;
}
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_PROFILE_RESULT_H
