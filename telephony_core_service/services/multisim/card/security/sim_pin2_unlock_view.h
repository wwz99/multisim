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
 * PIN2 unlock decision view (P2.3-T01). The view encodes the Legacy UnlockPin2 reply mapping
 * measured by the RealSimPrimary characterization: the password error maps to UNLOCK_INCORRECT
 * with the reply remain under an outer success, any other error maps to UNLOCK_FAIL with the
 * RIL command failure, and the success maps to UNLOCK_OK; the missing session handle and the
 * reply timeout stay as the boundary constants of the characterized wiring.
 */
#ifndef MULTISIM_CARD_SECURITY_SIM_PIN2_UNLOCK_VIEW_H
#define MULTISIM_CARD_SECURITY_SIM_PIN2_UNLOCK_VIEW_H

#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief One PIN2 reply decision: the response result, the remain and the outer return code. */
struct SimPin2Outcome {
    /** @brief UNLOCK_OK, UNLOCK_INCORRECT or UNLOCK_FAIL. */
    int simResult_ = 0;
    /** @brief The reply remain carried through. */
    int simRemain_ = 0;
    /** @brief TELEPHONY_SUCCESS or TELEPHONY_ERR_RIL_CMD_FAIL. */
    int simReturn_ = 0;
};

/** @brief Encodes the Legacy PIN2 unlock mapping and the wiring boundary constants. */
class SimPin2UnlockView {
public:
    SimPin2UnlockView() = default;

    /**
     * @brief Maps one card reply result through the Legacy decision table.
     * @param[in] cardResult The reply result value (0 success, 1 password error, other errors).
     * @param[in] remain The reply remain carried to the caller.
     */
    static SimPin2Outcome MapOutcome(int cardResult, int remain);

    /** @brief The missing session handle boundary: TELEPHONY_ERR_LOCAL_PTR_NULL. */
    static int LocalPtrNullReturn();

    /** @brief The reply timeout boundary: CORE_ERR_SIM_CARD_UPDATE_FAILED. */
    static int TimeoutReturn();
};
} // namespace OHOS::Telephony::MultiSim
#endif
