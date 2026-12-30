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
 * Perso unlock and authentication decision view (P2.3-T02). The view encodes the Legacy
 * UnlockSimLock reply mapping measured by the RealSimPrimary characterization: the incorrect
 * reply maps to UNLOCK_INCORRECT with the reply remain under an outer success, any other error
 * maps to UNLOCK_FAIL with the RIL command failure, and the success maps to UNLOCK_OK; the
 * authentication passthrough preserves sw1, sw2 and the response bytes with the handle return.
 */
#ifndef MULTISIM_CARD_SECURITY_SIM_PERSO_AUTH_VIEW_H
#define MULTISIM_CARD_SECURITY_SIM_PERSO_AUTH_VIEW_H

#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief One perso reply decision: the response result, the remain and the outer return code. */
struct SimPersoOutcome {
    /** @brief UNLOCK_OK, UNLOCK_INCORRECT or UNLOCK_FAIL. */
    int simResult_ = 0;
    /** @brief The reply remain carried through. */
    int simRemain_ = 0;
    /** @brief TELEPHONY_SUCCESS or TELEPHONY_ERR_RIL_CMD_FAIL. */
    int simReturn_ = 0;
};

/** @brief One authentication passthrough: the status words, the bytes and the handle return. */
struct SimAuthOutcome {
    /** @brief sw1 preserved from the reply. */
    int simSw1_ = 0;
    /** @brief sw2 preserved from the reply. */
    int simSw2_ = 0;
    /** @brief Response bytes preserved from the reply. */
    std::string simResponse_;
    /** @brief The handle return code passed through unchanged. */
    int simReturn_ = 0;
};

/** @brief Encodes the Legacy perso mapping and the authentication passthrough. */
class SimPersoAuthView {
public:
    SimPersoAuthView() = default;

    /**
     * @brief Maps one perso lock reply through the Legacy decision table.
     * @param[in] cardResult The reply result value (0 success, incorrect marker otherwise).
     * @param[in] incorrectMarker The reply value that means pin/puk incorrect.
     * @param[in] remain The reply remain carried to the caller.
     */
    static SimPersoOutcome MapSimlockOutcome(int cardResult, int incorrectMarker, int remain);

    /**
     * @brief Passes one authentication reply through unchanged with the handle return code.
     * @param[in] sw1 Status word 1 from the reply.
     * @param[in] sw2 Status word 2 from the reply.
     * @param[in] response Response bytes from the reply.
     * @param[in] handleReturn The handle return code to preserve.
     */
    static SimAuthOutcome AuthPassthrough(int sw1, int sw2, const std::string &response, int handleReturn);
};
} // namespace OHOS::Telephony::MultiSim
#endif
