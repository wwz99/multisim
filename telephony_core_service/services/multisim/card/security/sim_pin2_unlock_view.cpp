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

#include "card/security/sim_pin2_unlock_view.h"

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief UNLOCK_OK from the characterized response table. */
constexpr int kUnlockOk = 0;
/** @brief UNLOCK_INCORRECT from the characterized response table. */
constexpr int kUnlockIncorrect = -1;
/** @brief UNLOCK_FAIL from the characterized response table. */
constexpr int kUnlockFail = -2;
/** @brief TELEPHONY_SUCCESS. */
constexpr int kSuccess = 0;
/** @brief TELEPHONY_ERR_RIL_CMD_FAIL. */
constexpr int kRilCmdFail = 83886107;
/** @brief TELEPHONY_ERR_LOCAL_PTR_NULL. */
constexpr int kLocalPtrNull = 83886082;
/** @brief CORE_ERR_SIM_CARD_UPDATE_FAILED. */
constexpr int kTimeout = 83886093;
} // namespace

SimPin2Outcome SimPin2UnlockView::MapOutcome(int cardResult, int remain)
{
    SimPin2Outcome outcome;
    outcome.simRemain_ = remain;
    if (cardResult == 0) {
        outcome.simResult_ = kUnlockOk;
        outcome.simReturn_ = kSuccess;
        return outcome;
    }
    if (cardResult == 1) {
        outcome.simResult_ = kUnlockIncorrect;
        outcome.simReturn_ = kSuccess;
        return outcome;
    }
    outcome.simResult_ = kUnlockFail;
    outcome.simReturn_ = kRilCmdFail;
    return outcome;
}

int SimPin2UnlockView::LocalPtrNullReturn()
{
    return kLocalPtrNull;
}

int SimPin2UnlockView::TimeoutReturn()
{
    return kTimeout;
}
} // namespace OHOS::Telephony::MultiSim
