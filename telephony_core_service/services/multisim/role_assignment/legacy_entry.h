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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_LEGACY_ENTRY_H
#define OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_LEGACY_ENTRY_H

#include "role_assignment/assignment_requests.h"

namespace OHOS::Telephony::MultiSim {
class SimAssignmentService;
/**
 * @brief Starts a legacy Primary-switch request through the assignment owner.
 *
 * This adapter only forwards the compatibility entry. It does not introduce a
 * second owner, retry policy, completion route, or runtime wrapper.
 *
 * @param[in] entry Assignment service that owns the request.
 * @param[in] command Primary target, compatibility completion, and expected binding.
 * @return Request identity allocated by the assignment service.
 */
SimRequestId StartLegacyPrimarySwitch(SimAssignmentService &entry, const SimSwitchPrimaryCommand &command);
/**
 * @brief Forwards a legacy Voice or SMS role update to the assignment owner.
 *
 * @param[in] entry Assignment service that executes the role update.
 * @param[in] command Requested role, subscription, and legacy slot.
 * @param[in] binding Original binding required by the Provider-backed path, or
 *                    no value for the legacy "clear/default" path.
 * @param[in] completion Compatibility completion route.
 */
void SetLegacyDefaultCallMessage(SimAssignmentService &entry, const SimSetRoleCommand &command,
    const std::optional<SimBindingRef> &binding, const SimCompletionPlan &completion);
/**
 * @brief Forwards an internal ISimManager (CMI) Data, Voice or SMS role update to the assignment owner.
 *
 * @param[in] entry Assignment service that executes the role update.
 * @param[in] command Requested role, subscription, and legacy slot.
 * @param[in] binding Validated original binding, or no value for a clear or empty-slot route.
 * @param[in] completion Compatibility completion route.
 */
void SetLegacyManagerRole(SimAssignmentService &entry, const SimSetRoleCommand &command,
    const std::optional<SimBindingRef> &binding, const SimCompletionPlan &completion);
/**
 * @brief Constructs and forwards the legacy default-Data role update.
 *
 * @param[in] entry Assignment service that owns default-Data parameters.
 * @param[in] binding Original account/slot binding accepted at entry.
 * @param[in] completion Compatibility completion route.
 */
void SetLegacyDefaultData(SimAssignmentService &entry, const SimBindingRef &binding,
    const SimCompletionPlan &completion);
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_LEGACY_ENTRY_H
