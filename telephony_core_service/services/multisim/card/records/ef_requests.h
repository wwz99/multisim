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
// This file declares requests only and supplies no false success or device execution path.

#ifndef OHOS_TELEPHONY_MULTISIM_RUNTIME_RECORDS_EF_REQUESTS_H
#define OHOS_TELEPHONY_MULTISIM_RUNTIME_RECORDS_EF_REQUESTS_H

#include <string>
#include "infrastructure/request/request_context.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief A bounded request to read one elementary file from an original card target.
 *
 * `simFileId_` and `simPath_` preserve the legacy request values; Card does not
 * derive account identity from either field.
 */
struct SimReadEfRequest {
    SimRequestContext simContext_;
    SimCardApplicationTarget simTarget_;
    int32_t simFileId_;
    std::string simPath_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_RUNTIME_RECORDS_EF_REQUESTS_H
