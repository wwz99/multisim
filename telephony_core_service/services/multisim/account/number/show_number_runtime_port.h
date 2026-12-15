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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_SHOW_NUMBER_RUNTIME_PORT_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_SHOW_NUMBER_RUNTIME_PORT_H

#include <optional>
#include <string>
#include "infrastructure/request/request_ref.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Card-number write request retaining the original step and session. */
struct SimMsisdnWriteRequest {
    SimStepRef simStep_;
    SimSessionRef simSession_; // Captured at start; the result is valid for this card access only.
    std::u16string simAlphaTag_;
    std::u16string simNumber_;
};
/**
 * @brief Card-number result retaining sent-session and effect evidence.
 *
 * A false legacy wait result may be an error or timeout; with Unknown effect it
 * does not prove that the Card write was not applied.
 */
struct SimMsisdnWriteResult {
    SimStepRef simStep_;
    SimSessionRef simSentSession_;
    SimEffectKnowledge simEffect_;
    bool simLegacyWaitSucceeded_; // False covers both an error and a timeout; only simEffect_ says what the card did.
};
/** @brief Narrow Card runtime sink that separates ordinary and late results. */
class SimMsisdnResultSink {
public:
    /** @brief Destroys the borrowed result sink. */
    virtual ~SimMsisdnResultSink() = default;
    /** @brief Accepts ordinary Card @p result for its original request step. */
    virtual void AcceptMsisdnResult(const SimMsisdnWriteResult &result) = 0;
    /** @brief Accepts retained late @p result without replaying Account write/completion. */
    virtual void AcceptLateEvidence(const SimMsisdnWriteResult &result) = 0;
};
/** @brief Current Card MSISDN cache and alpha tag for an exact source session. */
struct SimCardNumberView {
    SimSessionRef simSession_;
    std::u16string simNumber_;
    std::u16string simAlphaTag_;
};
/**
 * @brief Account number use cases' narrow Card runtime port.
 *
 * Cache reads issue no extra RIL operation. Writes follow the original
 * card-specific protocol while retaining the supplied step/session correlation.
 */
class SimShowNumberRuntimePort {
public:
    /** @brief Destroys the borrowed runtime port. */
    virtual ~SimShowNumberRuntimePort() = default;
    /**
     * @brief Returns the number that was last read from or written to the card of this session.
     * @param[in] session Card session captured by the caller.
     * @return No value when the session was replaced or nothing is cached.
     */
    virtual std::optional<SimCardNumberView> ReadMsisdnCache(const SimSessionRef &session) const = 0;
    /** @brief Submits correlated Card MSISDN @p request. */
    virtual void WriteMsisdn(const SimMsisdnWriteRequest &request) = 0;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_SHOW_NUMBER_RUNTIME_PORT_H
