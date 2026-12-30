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

#include "account/number/sim_number_fallback_view.h"

namespace OHOS::Telephony::MultiSim {
SimNumberRead SimNumberFallbackView::Resolve(const std::string &cardNumber, const std::string &cacheNumber,
    const std::string &imsNumber, bool cacheDiffers)
{
    SimNumberRead read;
    if (!cardNumber.empty()) {
        read.simBranch_ = "card";
        read.simValue_ = cardNumber;
        read.simWriteBack_ = cacheDiffers;
        return read;
    }
    if (!cacheNumber.empty()) {
        read.simBranch_ = "cache";
        read.simValue_ = cacheNumber;
        return read;
    }
    if (!imsNumber.empty()) {
        read.simBranch_ = "ims";
        read.simValue_ = imsNumber;
        return read;
    }
    read.simBranch_ = "empty";
    return read;
}

std::string SimNumberFallbackView::SetPartialEffects(bool dbWritten, bool boundsExceeded)
{
    if (dbWritten && boundsExceeded) {
        return "db+slot-cache kept";
    }
    if (dbWritten) {
        return "db+slot-cache+history updated";
    }
    return "card-write failed first";
}
} // namespace OHOS::Telephony::MultiSim
