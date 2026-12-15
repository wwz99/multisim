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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_ASSIGNMENT_TYPES_H
#define OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_ASSIGNMENT_TYPES_H

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Identifies the business role whose default subscription can be selected.
 *
 * Voice and SMS are independently writable role-provider selections. Data is
 * projection-derived from the Primary/default-data path in the assignment owner.
 */
enum class SimDefaultRole { Voice, Sms, Data };
/** @brief Identifies the internal Manager contract versus the existing permission-bearing role entry. */
enum class SimRoleIngress { PERMISSION_CHECKED, CORE_MANAGER };
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_ASSIGNMENT_TYPES_H
