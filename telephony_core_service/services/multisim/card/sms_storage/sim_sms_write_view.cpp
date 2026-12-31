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

#include "card/sms_storage/sim_sms_write_view.h"

namespace OHOS::Telephony::MultiSim {
SimSmsWrite SimSmsWriteView::Write(SimSmsWriteKind kind, int32_t index, bool cardAccepts)
{
    SimSmsWrite decision;
    // The Legacy controller validates no index: whatever the caller supplied reaches the card.
    decision.simIndex_ = kind == SimSmsWriteKind::SIM_SMS_ADD ? 0 : index;
    switch (kind) {
        case SimSmsWriteKind::SIM_SMS_ADD:
            decision.simRequest_ = "add";
            break;
        case SimSmsWriteKind::SIM_SMS_UPDATE:
            decision.simRequest_ = "update";
            break;
        case SimSmsWriteKind::SIM_SMS_DELETE:
            decision.simRequest_ = "delete";
            break;
    }
    // A rejecting card (full, bad index on the card side, or a reply that never comes) fails the
    // write the same way; the controller holds no capacity of its own.
    decision.simResult_ = cardAccepts ? SIM_SMS_WRITE_SUCCESS : SIM_SMS_WRITE_UPDATE_FAILED;
    return decision;
}
} // namespace OHOS::Telephony::MultiSim
