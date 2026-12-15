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
// Request and result types do not provide a false success or a device execution path.

#ifndef OHOS_TELEPHONY_MULTISIM_RUNTIME_STATE_PIN_REQUESTS_H
#define OHOS_TELEPHONY_MULTISIM_RUNTIME_STATE_PIN_REQUESTS_H

#include <string>
#include "infrastructure/request/request_context.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Compatibility request to verify a PIN for an original card target. */
struct SimVerifyPinRequest {
    SimRequestContext simContext_;
    SimCardApplicationTarget simTarget_;
    std::string simPin_;
};
/**
 * @brief Card PIN/PUK completion classification preserved by the completion port.
 *
 * Unlocked and Incorrect are reconciled terminal device facts; TimedOut retains
 * wait expiration; Failed is the generic unreconciled failure; Unavailable and
 * NoCard are route-level failures before command submission.
 */
enum class SimPinReplyStatus { Unlocked, Incorrect, Failed, TimedOut, Unavailable, NoCard };
/**
 * @brief Selects which successful credential may be republished after unlock.
 *
 * PinEnable identifies the regular PIN unlock credential path; PinAlter identifies
 * the PUK-driven replacement-PIN credential path.
 */
enum class SimPinCredentialKind { PinEnable, PinAlter };
/** @brief Device reply plus the remaining-attempt value supplied by the platform. */
struct SimPinReply {
    SimPinReplyStatus simStatus_;
    int32_t simRemaining_;
    /**
     * @brief Compares the externally observable reply status and remaining count.
     * @param[in] other Reply to compare.
     * @return Whether status and remaining count both match.
     */
    bool operator==(const SimPinReply &other) const
    {
        return simStatus_ == other.simStatus_ && simRemaining_ == other.simRemaining_;
    }
};
/** @brief Consumer port for PIN completion and confirmed credential side effects. */
class SimPinCompletionPort {
public:
    /** @brief Allows polymorphic completion ports to be destroyed through this interface. */
    virtual ~SimPinCompletionPort() = default;
    /**
     * @brief Completes the original callback with the reconciled reply.
     * @param[in] callback Original completion identity.
     * @param[in] result Reconciled PIN/PUK reply.
     */
    virtual void CompletePin(SimCompletionId callback, const SimPinReply &result) = 0;
    /**
     * @brief Publishes a lock-state change for the exact session that unlocked.
     * @param[in] session Original session whose state changed.
     */
    virtual void PublishPinStateChange(const SimSessionRef &session) = 0;
    /**
     * @brief Publishes a successful credential after Card accepts the unlock.
     * @param[in] session Original session that accepted the unlock.
     * @param[in] kind Credential operation to publish.
     * @param[in] credential Credential value retained for this completion path.
     * @note The credential is provided only for the confirmed original session;
     *       this interface must not broaden retention beyond its completion path.
     */
    virtual void PublishSuccessfulPinCredential(
        const SimSessionRef &session, SimPinCredentialKind kind, const std::u16string &credential) = 0;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_RUNTIME_STATE_PIN_REQUESTS_H
