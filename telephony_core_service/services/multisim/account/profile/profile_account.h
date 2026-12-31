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

/** @file Account storage columns and the two parameter observations surrounding an eUICC disable operation. */

#ifndef OHOS_TELEPHONY_MULTISIM_PROFILE_ACCOUNT_H
#define OHOS_TELEPHONY_MULTISIM_PROFILE_ACCOUNT_H

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "account/account_store.h"
#include "account/legacy_entry.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Values supplied for an unmounted profile. Its port is a card route and never a Provider slot. */
struct SimProfileData {
    std::string simIccid_;
    int32_t simLabel_;
    std::string simOperatorName_;
};

/** @brief One insert combining Account data and the exact fragment reserved by Role Assignment. */
struct SimProfileInsert {
    SimAccountDiscoveryFields simFields_;
    std::string simCardId_;
    std::string simOperatorName_;
    SimAccountRoleFragment simRoles_;
};

/** @brief Synchronous operations on the same Provider as the account reload. Arguments expire at return. */
class SimProfileProvider {
public:
    /** @brief Release the Provider after the host has drained synchronous calls. */
    virtual ~SimProfileProvider() = default;
    /**
     * @brief Insert all columns once, without issuing an update on failure.
     * @param[in] row Unmounted account and the reserved initial roles.
     * @return Positive status on success or a nonpositive rejection. Never use the result as a subscription.
     */
    virtual int32_t InsertProfile(const SimProfileInsert &row) = 0;
    /**
     * @brief Replace only the operator name on rows with the exact ICCID.
     * @param[in] iccid Original equality predicate.
     * @param[in] name New Provider text, including an empty value.
     * @return Unmodified Provider update result.
     */
    virtual int32_t UpdateOperatorName(const std::string &iccid, const std::string &name) = 0;

protected:
    /** @brief Only the host constructs the concrete storage endpoint. */
    SimProfileProvider() = default;
    SimProfileProvider(const SimProfileProvider &) = delete;
    SimProfileProvider &operator=(const SimProfileProvider &) = delete;
    SimProfileProvider(SimProfileProvider &&) = delete;
    SimProfileProvider &operator=(SimProfileProvider &&) = delete;
};

/** @brief Host error mapping for the subscription-based label setter. */
struct SimProfileErrors {
    int32_t simInvalidArgument_;
    int32_t simNoCard_;
    int32_t simDatabaseWriteFailed_;
    int32_t simFailed_;
};

/** @brief Caller-visible display type and label. Neither value authorizes a binding. */
struct SimProfileLabel {
    bool simIsEsim_;
    int32_t simIndex_;
};

/** @brief Synchronous parameter reader. Missing keys return empty text. */
using SimProfileParameterRead = std::function<std::string(std::string_view)>;

/**
 * @brief Resolve the current simId independently at each Card disable observation.
 * @param[in] accounts Borrowed query for the current subscription, including the missing-account sentinel.
 * @param[in] slot Original logical endpoint.
 * @param[in] key Exact key delivered by Card. Only the two original slot keys may precede open.
 * @param[in] cardCode Present after file return, including a failed operation.
 * @param[in] write Borrowed synchronous output to the host parameter service.
 * @return Whether the expected output was delivered. This status never changes the Card result.
 */
bool WriteProfileDisableHint(const SimLegacyAccountQuery &accounts, SimSlotId slot, std::string_view key,
    std::optional<int32_t> cardCode, const std::function<bool(std::string_view, const std::string &)> &write);
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_PROFILE_ACCOUNT_H
