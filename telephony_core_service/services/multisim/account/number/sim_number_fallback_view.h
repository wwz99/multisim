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

/*
 * Number fallback decision view (P1.4-T01). The view encodes the Legacy GetShowNumber fallback
 * order measured by the RealSimPrimary characterization: the card number wins, the account
 * cache follows, the IMS number is the last resort and the all-empty case returns the observed
 * error with an empty value; the set path keeps the DB and slot-cache effects when the
 * historical-cache bounds check fails afterwards.
 */
#ifndef MULTISIM_ACCOUNT_NUMBER_SIM_NUMBER_FALLBACK_VIEW_H
#define MULTISIM_ACCOUNT_NUMBER_SIM_NUMBER_FALLBACK_VIEW_H

#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief One read decision: the branch that answered and the value it produced. */
struct SimNumberRead {
    /** @brief "card", "cache", "ims" or "empty". */
    std::string simBranch_;
    /** @brief The value the read produced; empty for the all-empty case. */
    std::string simValue_;
    /** @brief True when the async DB write-back is scheduled (the card branch with a differing cache). */
    bool simWriteBack_ = false;
};

/** @brief Encodes the Legacy show-number fallback order and the set partial effects. */
class SimNumberFallbackView {
public:
    SimNumberFallbackView() = default;

    /**
     * @brief Resolves one read through the fallback order: the card number wins, the account
     *     cache follows, the IMS number is the last resort and the all-empty case reports empty.
     * @param[in] cardNumber MSISDN value read from the card.
     * @param[in] cacheNumber Account cache value for the slot.
     * @param[in] imsNumber IMS phone number, the last resort.
     * @param[in] cacheDiffers True when the card value differs from the cached one.
     */
    static SimNumberRead Resolve(const std::string &cardNumber, const std::string &cacheNumber,
        const std::string &imsNumber, bool cacheDiffers);

    /**
     * @brief The set-path partial effects: "db+slot-cache kept" when the DB write succeeded and
     *     the historical-cache bounds check failed afterwards.
     * @param[in] dbWritten True when the DB update succeeded.
     * @param[in] boundsExceeded True when the historical-cache index check failed afterwards.
     */
    static std::string SetPartialEffects(bool dbWritten, bool boundsExceeded);
};
} // namespace OHOS::Telephony::MultiSim
#endif
