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

#ifndef SIM_HOST_ESIM_TEL_RIL_MANAGER_H
#define SIM_HOST_ESIM_TEL_RIL_MANAGER_H

// EsimFile uses only the injected RIL interface. The concrete manager imports device HDI headers.
#include "i_tel_ril_manager.h"
#include "telephony_types.h"

namespace OHOS::Telephony {
inline constexpr int32_t SLOT_ID_0 = SIM_SLOT_0;
inline constexpr int32_t SLOT_ID_1 = SIM_SLOT_1;
} // namespace OHOS::Telephony

#endif // SIM_HOST_ESIM_TEL_RIL_MANAGER_H
