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

#ifndef SIM_HOST_DUMP_CORE_SERVICE_H
#define SIM_HOST_DUMP_CORE_SERVICE_H

#include <codecvt>
#include <locale>
#include <memory>
#include <string>
#include <vector>

#include "signal_information.h"
#include "sim_state_type.h"
#include "singleton.h"
#include "telephony_types.h"

namespace OHOS::Telephony {
/** @brief Supplies deterministic platform measurements to the real dump formatter. */
class CoreService {
public:
    /** @brief Returns the synthetic bind timestamp in milliseconds. */
    int64_t GetBindTime() const { return 20; }
    /** @brief Returns the synthetic end timestamp in milliseconds. */
    int64_t GetEndTime() const { return 32; }
    /** @brief Returns the elapsed startup time in milliseconds. */
    int64_t GetSpendTime() const { return 12; }
    /** @brief All fixture slots have NR support. */
    bool IsNrSupported(int32_t) const { return true; }
    /** @brief Models an unavailable signal sample and leaves the empty output intact. */
    int32_t GetSignalInfoList(int32_t, std::vector<sptr<SignalInformation>> &) const { return -1; }
    /** @brief Supplies a USIM for the locked card scenario. */
    int32_t GetCardType(int32_t, CardType &type) const
    {
        type = CardType::SINGLE_MODE_USIM_CARD;
        return 0;
    }
    /** @brief Provides a non-ASCII fixture name for UTF-8 conversion. */
    int32_t GetSimSpn(int32_t, std::u16string &name) const
    {
        name = u"测试";
        return 0;
    }
    /** @brief Supplies the synthetic serving operator. */
    int32_t GetOperatorName(int32_t, std::u16string &name) const
    {
        name = u"TestNet";
        return 0;
    }
    /** @brief Reports LTE packet service. */
    int32_t GetPsRadioTech(int32_t, int32_t &tech) const
    {
        tech = 9;
        return 0;
    }
    /** @brief Reports GSM circuit service. */
    int32_t GetCsRadioTech(int32_t, int32_t &tech) const
    {
        tech = 1;
        return 0;
    }
};
} // namespace OHOS::Telephony

namespace OHOS {
/** @brief Returns a stateless Host query source for the duration of one call. */
template<> inline std::shared_ptr<Telephony::CoreService> DelayedSingleton<Telephony::CoreService>::GetInstance()
{
    return std::make_shared<Telephony::CoreService>();
}
} // namespace OHOS
#endif
