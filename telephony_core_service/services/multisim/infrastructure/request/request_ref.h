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

#ifndef OHOS_TELEPHONY_MULTISIM_FOUNDATION_REQUEST_REF_H
#define OHOS_TELEPHONY_MULTISIM_FOUNDATION_REQUEST_REF_H

#include <tuple>
#include "infrastructure/sim_identity.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Correlates one account-discovery admission with the module epoch that issued it. */
struct SimDiscoveryCallRef {
    SimRuntimeEpoch simEpoch_;
    uint64_t simAdmission_;
    /** @param[in] other Reference compared with this admission. @return True for the same epoch and admission. */
    bool operator==(const SimDiscoveryCallRef &other) const
    { return simEpoch_ == other.simEpoch_ && simAdmission_ == other.simAdmission_; }
    /** @param[in] other Reference compared with this admission. @return True when the admissions differ. */
    bool operator!=(const SimDiscoveryCallRef &other) const { return !(*this == other); }
};
/** @brief Selects the business Owner whose request namespace contains an operation. */
enum class SimRequestOwner {
    Unspecified,
    ShowNumber,
    Activation,
    Assignment,
    LocalCard,
    LegacyBridge,
    AccountMetadata
};
/**
 * @brief Identifies a runtime request by value, module epoch, and business owner.
 *
 * Every Owner numbers its own requests, so two Owners can hold the same value at the same time. Shared mechanisms such
 * as the resource barrier compare the whole identity and never the number alone.
 */
struct SimRequestId {
    uint64_t simValue_;
    SimRuntimeEpoch simEpoch_ {};
    SimRequestOwner simOwner_ {SimRequestOwner::Unspecified};
    /** @param[in] other Identifier to compare. @return True for the same value, epoch, and owner. */
    bool operator==(const SimRequestId &other) const
    {
        return simValue_ == other.simValue_ && simEpoch_ == other.simEpoch_ && simOwner_ == other.simOwner_;
    }
    /** @param[in] other Identifier to order. @return True when this identifier sorts before @p other. */
    bool operator<(const SimRequestId &other) const
    {
        return std::tie(simEpoch_, simOwner_, simValue_) < std::tie(other.simEpoch_, other.simOwner_, other.simValue_);
    }
};
/**
 * @brief Identifies one step and attempt of an already-issued request.
 *
 * A device reply is accepted only for the exact step and attempt that sent it. A reply to a timed-out attempt is
 * therefore never mistaken for the answer to its retry.
 */
struct SimStepRef {
    SimRequestId simRequest_;
    uint32_t simStep_;
    uint32_t simAttempt_;
    /** @param[in] other Step reference to compare. @return True for the same request, step, and attempt. */
    bool operator==(const SimStepRef &other) const
    {
        return simRequest_ == other.simRequest_ && simStep_ == other.simStep_ && simAttempt_ == other.simAttempt_;
    }
};
/**
 * @brief Describes what is currently known about an external side effect.
 *
 * - NotSent: nothing left the module, so the work can be retried or released at once.
 * - Rejected: the receiver refused the command. A resource may be released only once the command has also ended.
 * - ConfirmedApplied, ConfirmedNotApplied: the outcome is proven.
 * - Unknown: the command may have taken effect. The resource stays held until original evidence proves the outcome.
 */
enum class SimEffectKnowledge { NotSent, Rejected, ConfirmedApplied, ConfirmedNotApplied, Unknown };
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_FOUNDATION_REQUEST_REF_H
