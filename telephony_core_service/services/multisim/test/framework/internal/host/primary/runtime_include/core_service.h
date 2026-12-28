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
class CoreService final {
public:
    /**
     * @brief Read the fixture startup clock.
     * @return Synthetic bind timestamp in milliseconds.
     */
    int64_t GetBindTime() const { return 20; }
    /**
     * @brief Read the fixture startup clock.
     * @return Synthetic end timestamp in milliseconds.
     */
    int64_t GetEndTime() const { return 32; }
    /**
     * @brief Read the fixture startup clock.
     * @return Elapsed startup time in milliseconds.
     */
    int64_t GetSpendTime() const { return 12; }
    /**
     * @brief All fixture slots have NR support.
     * @param[in] slotId Requested slot. The fixture uses the same sample for every slot.
     * @return True for every fixture slot.
     */
    bool IsNrSupported([[maybe_unused]] int32_t slotId) const { return true; }
    /**
     * @brief Models an unavailable signal sample and leaves the empty output intact.
     * @param[in] slotId Requested slot. The fixture uses the same sample for every slot.
     * @param[out] signals Unchanged on failure, borrowed for this call.
     * @return -1 to simulate an unavailable signal sample.
     */
    int32_t GetSignalInfoList([[maybe_unused]] int32_t slotId,
        [[maybe_unused]] std::vector<sptr<SignalInformation>> &signals) const
    {
        return -1;
    }
    /**
     * @brief Supplies a USIM for the locked card scenario.
     * @param[in] slotId Requested slot. The fixture uses the same sample for every slot.
     * @param[out] type Replaced with the fixture USIM type.
     * @return Zero on success.
     */
    int32_t GetCardType([[maybe_unused]] int32_t slotId, CardType &type) const
    {
        type = CardType::SINGLE_MODE_USIM_CARD;
        return 0;
    }
    /**
     * @brief Provides a non-ASCII fixture name for UTF-8 conversion.
     * @param[in] slotId Requested slot. The fixture uses the same sample for every slot.
     * @param[out] name Replaced with the fixture service provider name.
     * @return Zero on success.
     */
    int32_t GetSimSpn([[maybe_unused]] int32_t slotId, std::u16string &name) const
    {
        name = u"测试";
        return 0;
    }
    /**
     * @brief Supplies the synthetic serving operator.
     * @param[in] slotId Requested slot. The fixture uses the same sample for every slot.
     * @param[out] name Replaced with the serving operator.
     * @return Zero on success.
     */
    int32_t GetOperatorName([[maybe_unused]] int32_t slotId, std::u16string &name) const
    {
        name = u"TestNet";
        return 0;
    }
    /**
     * @brief Reports LTE packet service.
     * @param[in] slotId Requested slot. The fixture uses the same sample for every slot.
     * @param[out] tech Replaced with the packet radio type.
     * @return Zero on success.
     */
    int32_t GetPsRadioTech([[maybe_unused]] int32_t slotId, int32_t &tech) const
    {
        tech = 9;
        return 0;
    }
    /**
     * @brief Reports GSM circuit service.
     * @param[in] slotId Requested slot. The fixture uses the same sample for every slot.
     * @param[out] tech Replaced with the circuit radio type.
     * @return Zero on success.
     */
    int32_t GetCsRadioTech([[maybe_unused]] int32_t slotId, int32_t &tech) const
    {
        tech = 1;
        return 0;
    }
};
} // namespace OHOS::Telephony

namespace OHOS {
/**
 * @brief Construct the stateless Host query source for the dump formatter.
 * @return A new non-null source owned by the caller.
 */
template<> inline std::shared_ptr<Telephony::CoreService> DelayedSingleton<Telephony::CoreService>::GetInstance()
{
    return std::make_shared<Telephony::CoreService>();
}
} // namespace OHOS
#endif
