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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_CARD_OBSERVATION_PORT_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_CARD_OBSERVATION_PORT_H

#include "account/topology_requests.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Sink through which Card reports ordered observations to Account.
 *
 * Assembly binds the concrete TopologyService without exposing that type to
 * Card. Registration is intended to be short; provider calls run after Card
 * leaves its observation domain.
 */
class SimCardObservationSink {
public:
    /** @brief Destroys the borrowed observation sink. */
    virtual ~SimCardObservationSink() = default;
    // These registrations are short; the provider call runs after Card has left its observation lock.
    /**
     * @brief Records an ordered card observation without starting store I/O.
     * @param[in] observation Session, sequence and ICCID reported by Card.
     * @return False when it is older than the recorded one or discovery is closed.
     */
    virtual bool RegisterCardDiscoveryObservation(const SimCardDiscoveryObservation &observation) = 0;
    /**
     * @brief Reports ICCID equality for an exact registered session.
     * @param[in] session Exact Card source session.
     * @param[in] iccid Observed stable identity.
     * @return Equality, or nullopt when no exact session is registered.
     */
    virtual std::optional<bool> MatchesObservedIdentity(const SimSessionRef &session,
        const std::string &iccid) const = 0;
    /**
     * @brief Withdraws an observed identity that has not produced a binding yet.
     * @param[in] session Session that reported the identity.
     * @param[in] sequence Sequence of that observation.
     * @return True when the observation was current and is now withdrawn.
     */
    virtual bool RevokePendingIdentity(const SimSessionRef &session, uint64_t sequence) = 0;
    /**
     * @brief Finds or creates the account for a registered observation. Performs store I/O.
     * @param[in] observation Observation registered before.
     * @return Legacy result with separate facts for the stored row and the accepted binding.
     */
    virtual SimDiscoveryAcceptance DiscoverAccount(const SimCardDiscoveryObservation &observation) = 0;
    /** @brief Registers an observation and runs its discovery. */
    virtual void AcceptCardDiscoveryObservation(const SimCardDiscoveryObservation &observation) = 0;
    /**
     * @brief Removes the binding that came from a session which no longer exists.
     * @param[in] invalidation Ended session with its ordered sequence.
     */
    virtual void AcceptCardSessionInvalidation(const SimCardSessionInvalidation &invalidation) = 0;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_CARD_OBSERVATION_PORT_H
