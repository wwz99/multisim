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

#include "card/sms_storage/sim_sms_access_view.h"

namespace OHOS::Telephony::MultiSim {
SimSmsAccess SimSmsAccessView::Write(bool hasController)
{
    SimSmsAccess decision;
    if (!hasController) {
        // The Legacy manager rejects every write before any card read when the controller is absent.
        decision.simResult_ = SIM_SMS_ERR_LOCAL_PTR_NULL;
        decision.simSelectedEf_ = 0;
        return decision;
    }
    // With the controller the write delegates; the stub card yields no write the row can observe.
    decision.simResult_ = SIM_SMS_SUCCESS;
    decision.simSelectedEf_ = SIM_SMS_FILE_SMS;
    return decision;
}

SimSmsAccess SimSmsAccessView::Read(bool hasController, bool fileControllerReady, int32_t recordsOnCard)
{
    SimSmsAccess decision;
    decision.simIsRead_ = true;
    decision.simResult_ = 0;
    decision.simSelectedEf_ = 0;
    // Without the controller, or without a file controller behind it, the Legacy read returns an
    // empty list without touching the card: the two states are indistinguishable to the caller.
    if (!hasController || !fileControllerReady) {
        return decision;
    }
    decision.simSelectedEf_ = SIM_SMS_FILE_SMS;
    decision.simResult_ = recordsOnCard;
    return decision;
}
} // namespace OHOS::Telephony::MultiSim
